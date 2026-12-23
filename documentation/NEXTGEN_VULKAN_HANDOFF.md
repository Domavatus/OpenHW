# Next-generation Vulkan renderer: handoff

This report closes the six stages of [the plan](../NextGen-vulkan-plan.md) on the
`nextgen-vulkan` branch. It compares the measurement-only revision `bf4d756` (reference)
with `ffce7d1` plus the percentile and timestamp fixes committed with this report
(candidate). Both were built the same way and run on the same machine, driver, resolution
and settings.

## Test setup

| Item | Value |
| --- | --- |
| Hardware | Intel Core i7-1185G7, Intel Iris Xe Graphics (TGL GT2), 32 GB RAM |
| Driver | Mesa 26.2.4 (ANV), Vulkan 1.4, Linux 7.0 |
| Build | `RelWithDebInfo`, `HW_ENABLE_DIAGNOSTICS=ON` |
| Display | 1280×800 windowed, `HW_VULKAN_HEADLESS=1` under Xvfb, no VSync effect, no frame cap |
| Settings | Default configuration, path tracing off (no ray tracing on this GPU), dust quality High |
| Game data | Homeworld Remastered Classic data |

## Commands

```sh
cmake --build out/linux --target homeworld vulkan_raster_benchmark vulkan_renderer_smoke
HW_VULKAN_STATS=1 HW_VULKAN_HEADLESS=1 out/linux/openhw /window /width 1280 /height 800
out/linux/vulkan_raster_benchmark <revision> all
VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation out/linux/vulkan_renderer_smoke
```

The in-game scenarios ran in one scripted session of the first story mission. Each value
is the mean of the 120-frame `[VulkanFrame]` reports in a 15 to 30 second window.

- **Start:** the mission view after the opening.
- **Sensors:** the sensors manager.
- **Loaded:** after Shift+F6 quick save and Shift+F7 quick load.
- **Small / Restored:** the window resized to 1024×640 and back to 1280×800.
- **Dense:** 90,000 RU added through the console and about 90 ships queued; measured 150 seconds later.

The dense scene is a fleet build-up, not a battle against the AI.

## In-game results

GPU and frame columns are milliseconds per frame. Each cell gives reference → candidate.

| Scenario | Draws | CPU prepare + record | GPU p50 | GPU p95 | Frame p50 | Frame p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Start | 580 | 3.4 → 3.2 | 35.8 → 23.0 | 37.5 → 23.7 | 30.6 → 18.1 | 72.0 → 45.3 |
| Sensors | 1951 | 4.3 → 3.2 | 3.8 → 3.0 | 4.9 → 4.0 | 5.3 → 4.1 | 6.2 → 4.6 |
| Loaded | 580 | 3.2 → 3.2 | 34.8 → 23.1 | 36.4 → 23.4 | 30.1 → 18.0 | 69.8 → 45.0 |
| Small (1024×640) | 578 | 4.4 → 3.2 | 24.1 → 16.4 | 27.6 → 16.7 | 19.3 → 11.7 | 49.7 → 32.6 |
| Restored | 578 | 3.2 → 3.4 | 34.9 → 23.3 | 38.5 → 26.0 | 30.1 → 18.2 | 72.1 → 48.2 |
| Dense | 1012 | 31.0 → 5.6 | 33.4 → 28.3 | 34.5 → 29.1 | 36.9 → 20.5 | 69.4 → 56.7 |

Where the GPU time went at the start of the mission:

| Pass | Reference | Candidate |
| --- | ---: | ---: |
| Screen-space dust | 14.4 ms | 12.5 ms |
| Final composite | 20.5 ms | 8.9 ms |
| Raster | 0.8 ms | 1.1 ms |

In the dense scene the reference waited for the GPU 67 times per report window to upload
textures; this took its CPU preparation to 28 ms. The candidate submits uploads with the
next frame and did not wait.

Three changes took the final composite from 20.5 to 8.9 ms with the same image:

- bloom taps skip the sky on opaque pixels;
- the cloud scan stops at the first hit when no harvestable dust is present;
- one native dust march call site, without register spills.

The raster pass grew by about 0.3 ms, most likely because ship hulls are now lit by the
mission lights like on DirectX 12; this was not measured separately.

## Synthetic benchmark (candidate)

`vulkan_raster_benchmark ffce7d1 all`, CPU milliseconds per frame:

| Scene | Variant | Median | p95 |
| --- | --- | ---: | ---: |
| 200 ships, fixed camera | streamed, no binding cache | 2.98 | 3.37 |
| 200 ships, fixed camera | streamed, binding cache | 2.81 | 3.60 |
| 200 ships, fixed camera | resident geometry | 0.92 | 1.16 |
| 200 ships, fixed camera | resident and instanced | 0.95 | 1.09 |
| 200 ships, moving camera | resident geometry | 0.93 | 1.11 |
| 4096 points, 2 px | separate draws | 3.26 | 4.43 |
| 4096 points, 2 px | batched (`HW_BATCH_POINTS=1`) | 0.45 | 0.56 |
| 36 texture uploads per frame | waited | 29.88 | 35.16 |
| 36 texture uploads per frame | deferred | 11.33 | 12.11 |

## Image comparisons

All comparisons are byte-exact readbacks of the same frame.

- **Points:** every point variant matches the reference.
- **Binding cache:** images with and without the cache are identical.
- **Resident hulls:** streamed, re-uploaded, resident and instanced hulls give identical images.
- **Uploads:** deferred and waited uploads give identical images.
- **Dust changes:** the cloud-scan shortcut and the single march call site were checked
  logically and with screenshots in the game.

## Memory

| Item | Reference | Candidate |
| --- | ---: | ---: |
| Process RSS at mission start | 500 MiB | 499 MiB |
| Process RSS after quick load | 456 MiB | 456 MiB |
| Tracked image memory (peak) | 185 MiB (204 MiB) | 185 MiB (204 MiB) |
| Resident hull geometry | none | 352 KiB |

## Correctness

- **Validation layer:** every scenario ran under `VK_LAYER_KHRONOS_validation` with no
  errors and no Vulkan failures.
- **Smoke test:** `vulkan_renderer_smoke` passed on llvmpipe under validation.
- **Benchmark:** every suite ran under validation without errors when its stage was added.
- **Scenarios:** the quick save file was written, and the quick load reloaded the mission
  (RSS dropped from 501 to 456 MiB). Resizing changed the rendered resolution and back.

## Fallback switches

Each switch restores the earlier behaviour.

| Switch | Effect |
| --- | --- |
| `HW_VULKAN_BIND_CACHE=0` | Rebind every pipeline and buffer |
| `HW_VULKAN_PERSISTENT_GEOMETRY=0` | Stream ship hulls each frame |
| `HW_VULKAN_DEFERRED_UPLOADS=0` | Wait for each texture upload |
| `HW_VULKAN_INSTANCING=1` | Enable hull instancing (off by default) |
| `HW_BATCH_POINTS=1` | Enable batched sensor points (off by default) |
| `HW_DUST_FULL_CANDIDATE_SCAN=1` | Scan every cloud candidate in the final composite |
| Video → Post effects → DUST QUALITY | High keeps the full dust image; Medium and Low are cheaper |

## Remaining gaps

- **Windows and DirectX 12 not run.** The shared shader and the C++ were only syntax-checked
  with a MinGW cross compiler. That check stops at the known MSVC-only syntax in
  `LegacyD3D11Renderer.inc` and does not reach the Vulkan sources.
- **No AI battle.** The dense scene is a fleet build-up. The project rules require notifying
  the owner before real AI matches.
- **Ray tracing.** Path tracing, reflections and their reconstruction were not measured;
  this GPU has no Vulkan ray tracing. The smoke test covered them on llvmpipe.
- **Frame pacing.** The intervals between presents are uneven: p95 is about 2.5 times p50 in
  both revisions. The headless surface has no display, so pacing must be measured on a real
  monitor.
- **Thick dust.** Dust quality levels and the harvestable-dust path were not compared in a
  mission with thick or harvestable dust.
- **GPU-bound frame.** The remaining frame is bound by the screen-space dust pass: 64
  ray-march steps for every cloud a ray crosses. Further savings change the image and are
  offered through DUST QUALITY.
- **Not implemented.** GPU visibility and parallel preparation were evaluated and not
  implemented; the game's CPU work is under 1 ms per frame. Indirect drawing was not
  implemented either.
