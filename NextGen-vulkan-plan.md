# Next-generation Vulkan renderer for OpenHW

**Branch** `nextgen-vulkan` · **Baseline** `origin/linux-vulkan` at `d88841c` · **Status** Proposed

Reduce the CPU time required to render dense fleets and sensor views while preserving the image, the original simulation and multiplayer determinism. Keep the existing Vulkan path available as a reference and fallback throughout the migration.

## First assignment for the coding agent

Deliver two independently reviewable commits. The first adds a repeatable Vulkan benchmark. The second batches compatible sensor points behind an opt-in switch. Report the results before starting the fleet renderer. Leave gameplay, saves, networking and the default rendering path unchanged in this first iteration.

Read [AGENTS.md](AGENTS.md), [CONTRIBUTING.md](CONTRIBUTING.md) and [the Linux build notes](Linux/BUILD.md) first. Use synthetic scenes and automated readback. Keep retail assets, personal settings, local paths, captures and binaries out of Git.

### 1. Establish a repeatable baseline

Start from [the Vulkan smoke test](tools/vulkan_renderer_smoke.cpp). Add a raster-only benchmark mode or a separate target in [the Linux build](cmake/Linux.cmake). Keep the existing smoke test intact. The new benchmark must run without ray tracing or game data. Support an offscreen surface where available and report the actual adapter, driver and surface type.

Reproduce the following experiment before changing production code.

1. Use a 128 × 128 target, identity transforms and a black clear. Disable lighting, texturing, blending, culling and depth testing. Draw two-pixel `GL_POINTS` with varying vertex colors at the centers of cells on a 64 × 64 grid.
2. Test 128, 512, 2,048 and 4,096 points. Preserve input order. Compare one draw per point, groups of 32 and one draw for the entire set. Exercise the real point expansion and Vulkan command recording code.
3. Rotate variant order each iteration. For each of three runs, discard five warm-up iterations and measure 25 iterations per variant. Emit machine-readable rows with the revision, build flags, scene, variant, counts and timings.
4. Time CPU geometry preparation and raster command recording separately. Compute the median of their per-sample sum. Keep acquisition, presentation, GPU waits and image readback outside those two intervals. Report end-to-end frame time separately.
5. Compare every RGBA byte against the reference on the same device. Check that the reference covers exactly four pixels per point in this grid. Fail explicitly on an empty image, mismatched pixels or missing samples.

An exploratory Linux run used an i7-1185G7, Intel Iris Xe, Mesa 26.2.4 and a headless Vulkan surface. Each cell below is the median CPU time in milliseconds over 75 measured samples. The temporary harness produced identical images across all three variants.

| Points | Separate draws | Groups of 32 | Single draw |
|---:|---:|---:|---:|
| 128 | 0.142 | 0.029 | 0.027 |
| 512 | 0.469 | 0.052 | 0.048 |
| 2,048 | 1.813 | 0.151 | 0.140 |
| 4,096 | 3.555 | 0.282 | 0.291 |

These numbers describe a synthetic workload. Use a fresh baseline on the test machine for every comparison. The experiment gives no estimate of whole-game FPS. [Historical Mission 14 measurements](docs/PERFORMANCE_PASS_2026_11_03.md) also suggest investigating CPU rendering cost, but predate this Vulkan build.

### 2. Batch sensor points

Trace the point path from [Sensors.c](src/Game/Sensors.c) through [primPoint3](src/SDL/prim3d.c) and [recordSizedPoints](src/Modern/LegacyD3D12GL.cpp) to [Vulkan raster replay](src/Modern/NativeVulkanRenderer.inc). Each individual call can build a temporary triangle list and record a separate draw.

- Start with one loop that emits consecutive points of the same size and render state. Preserve each vertex color and the original draw order. Try groups of 32 first. Reuse bounded scratch storage and flush the final partial group.
- Flush before any incompatible state change, intervening draw, clear, snapshot or pass boundary. Preserve clipping, viewport, scissor, depth, blending, matrices and the point-size reset. Fall back to the existing call for unsupported cases.
- Keep the rectangle path in `smResourceDotsFlush` separate. It uses `primRectSolid2` and needs its own coverage. Evaluate particles and other UI primitives only after the point path passes.
- Exercise the production batching code in the benchmark. A benchmark that only groups calls inside the test harness cannot verify this change.

**Acceptance criteria**

- Compare both paths for 0, 1, 31, 32, 33 and 4,096 points, mixed colors and sizes, clipped points, overlap, state changes and an intervening transparent draw. Require exact pixel equality for deterministic scenes.
- A compatible run of 4,096 points in groups of 32 should issue 128 point draws. Count clears and unrelated passes separately. Verify that every point survives a full buffer and a partial flush.
- Show a repeatable reduction in median CPU preparation plus recording time at 2,048 and 4,096 points. Report p95 and small-scene costs. Investigate regressions before enabling the path by default.
- Run the existing smoke test on a suitable device. Exercise resize, shutdown and reinitialization. Report validation errors and explicitly list untested platforms.

## Renderer migration after the first assignment

The target architecture passes a read-only snapshot of render data to Vulkan each frame. Keep immutable mesh data resident on the GPU. Stream transforms, animation state and material changes through per-frame buffers. Let the legacy command path handle draws that have not migrated yet. A draw must have exactly one owner.

### 3. Measure fleet rendering and remove redundant work

Instrument [Vulkan replay](src/Modern/NativeVulkanRenderer.inc) and [raster bindings](src/Modern/NativeVulkanRasterLighting.inc). Count draws, pipeline and descriptor binds, uploaded bytes, material uploads, visible instances and waits. Reuse the reporting conventions in [Benchmark mode](docs/BENCHMARK_MODE.md). Check which metrics Vulkan actually supplies. Mark missing values unavailable.

Build synthetic scenes with repeated hulls, mixed materials and distinct transforms. Include a small fleet and a dense fleet. Compare fixed and moving cameras. Cache redundant bindings only within a valid command buffer and invalidate cached state at pass changes and custom draws. Use the measured costs to order the next two stages.

### 4. Keep geometry resident and schedule uploads

Cache immutable vertex and index buffers by stable mesh identity, generation and LOD. Track residency and bytes per frame. Test address reuse, destruction, reload, eviction and allocation failure. Bound memory and retain a direct upload fallback.

Inspect `uploadImage` and `unregisterMaterial` in the Vulkan renderer. Batch texture copies into a staging buffer and retire resources after the last referencing submission completes. Use per-frame fences or supported timeline semaphores. Establish transfer-to-shader visibility before sampling. Remove each queue or device idle wait only after its lifetime guarantee has a tested replacement.

Test a burst of new materials, repeated replacement, memory pressure and shutdown with frames in flight. Compare upload stalls, peak GPU memory and frame-time spikes.

### 5. Instance opaque hulls and test indirect drawing

Study [the D3D12 ship batching rules](src/Modern/ShipRasterBatches.inc) and [indirect draw implementation](src/Modern/ShipIndirect.inc). Port the eligibility checks to Vulkan. Begin with adjacent opaque hulls that share geometry, LOD, material, pipeline and compatible depth and raster state.

Store per-instance transforms and appearance data in a per-frame buffer. Verify team colors, damage, animated parts, attachments, shadows and selection overlays. Keep transparent effects, trails, UI and unsupported draws on their existing paths. Compare direct instancing against indirect drawing on devices that support the required features. Retain direct draws when the extra setup costs more.

### 6. Evaluate GPU visibility and parallel preparation

Move frustum tests and LOD selection to compute only if profiling shows a meaningful CPU cost. Match [existing ship LOD selection](src/Game/LOD.c) and preserve fog-of-war, forced visibility, shadow casters and sensor behavior. Keep per-pass visibility separate. Test camera cuts and objects crossing the viewport before exploring occlusion culling.

If preparation remains CPU-bound, split the immutable render snapshot into independent jobs with private scratch buffers and deterministic output ordering. Keep all simulation writes on the existing simulation path. Consider contiguous arrays and SIMD for measured hot loops. Any change to simulation layout, update order or arithmetic belongs in a separate proposal with replay and cross-platform determinism tests.

## Verification and handoff

For a configured Linux build, the existing targets can be checked with these commands.

```sh
cmake --build out/linux --target homeworld vulkan_renderer_smoke --parallel
out/linux/vulkan_renderer_smoke
```

The full smoke test needs ray tracing support. A compatible software driver can establish correctness. Use physical hardware for performance conclusions. Document the new benchmark command, options and output schema when implementing it.

For each stage, compare the reference and candidate on the same build configuration, hardware, driver, resolution, camera and quality settings. Record VSync and frame caps. Use GPU timestamps where available and read them after normal fence completion. Keep synchronized image checks separate from throughput runs. Report CPU and GPU intervals independently because they can overlap.

Before changing defaults, verify a representative mission, dense battle, sensor view, save/load and resize on supported systems. Follow the project rules for automated testing and owner notification before real AI matches. Verify Windows and Linux when shared renderer code changes. Compile affected shader variants and check the existing DirectX path. Preserve the fixed simulation clock, AI, collision behavior, network protocol and save format.

Each handoff should include the tested revisions, commands, hardware, draw counts, median and p95 timings, image comparison results, memory impact, fallback switch and remaining gaps. Update [graphics feature status](documentation/GRAPHICS_FEATURE_STATUS.md) when implementation status changes. Keep each stage independently reversible.
