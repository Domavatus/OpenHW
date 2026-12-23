# Building OpenHW on Linux

The Linux build runs the shared engine with the native Vulkan renderer. It is a
preview: see the limits below.

## Requirements

- x86-64 Linux, a Vulkan 1.2 driver, SDL2 development files
- `sudo apt install build-essential cmake ninja-build bison flex python3 git curl libsdl2-dev libssl-dev`
- `Homeworld.big` and the other data files of your own Homeworld 1 Classic copy
- A TrueType font such as DejaVu Sans (`OPENHW_FONT` and `OPENHW_FONT_BOLD` select another file)

## Build and run

```sh
Linux/bootstrap.sh
cmake -G Ninja -B out/linux
cmake --build out/linux
HW_Data="/path/to/Homeworld1Classic/Data" out/linux/openhw /window /width 1280 /height 800
```

CMake downloads the pinned `stb_truetype.h` (v1.26) on first configuration and
verifies its SHA-256 checksum. Settings, saves and crash logs are kept in `~/.homeworld`.

## Verification

`cmake --build out/linux --target vulkan_renderer_smoke && out/linux/vulkan_renderer_smoke`
checks rendered pixels on synthetic scenes. It needs a device with ray tracing;
Mesa's software driver (llvmpipe) qualifies. `-DHW_ENABLE_ASAN=ON` builds with
AddressSanitizer.

`cmake --build out/linux --target vulkan_raster_benchmark && out/linux/vulkan_raster_benchmark [revision] [all|points|fleet|uploads]`
runs synthetic scenes through the production recorder and Vulkan replay. It needs
neither ray tracing, game data nor a display; it renders through
`VK_EXT_headless_surface` on the device the game would choose
(`VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json` selects llvmpipe).

- `points` draws two-pixel `GL_POINTS` on a 64 × 64 grid in a 128 × 128 image: 128,
  512, 2,048 and 4,096 points one per draw, in groups of 32, in one draw, and one per
  call with the opt-in `HW_BATCH_POINTS=1` batching that merges up to 32 compatible
  points into one draw. Every variant must reproduce the reference image byte for
  byte, and a mixed scene (sizes, blending, a translucent quad, matrix changes,
  overlap and clipping) must render identically with batching on and off.
- `fleet` draws 20 and 200 textured 240-triangle hulls at 640 × 360, four material
  runs each, with a fixed and a turning camera. Variants `cache_off` and `cache_on`
  issue every vertex like `Mesh.c`'s immediate path with the replay's binding cache
  off and on, and must give identical images. `resident` records the same hulls from
  a registered mesh like the game's hull path; it must cover the same pixels (its
  mission lighting differs, as on D3D12), and its image must not change when device
  memory is refused or the mesh is forgotten and uploaded again.
- `uploads` replaces 4 and 36 textures of 256 × 256 every frame and draws each once,
  as when new materials stream in, with uploads `waited` (each submitted alone and
  waited for) and `deferred`. Both must give identical images.

The CSV on stdout has a `sample` row per measured frame (three runs of 25 after five
warm-up frames, variant order rotated) with the scene, variant, `items` (points or
ships), draws, pipeline binds that repeated the bound pipeline, `geometry_ms` (GL
calls), `prepare_ms` (work before image acquisition), `record_ms` (vertex upload and
raster command recording), their sum `cpu_ms`, and the end-to-end `frame_ms`;
`summary` rows give the median and p95 of `cpu_ms`. The exit status is non-zero on
any mismatch or missing sample.

Within each raster pass the replay skips re-binding an unchanged pipeline, vertex or
index buffer, viewport or scissor, and forgets that state at clears, snapshots and
background draws. `HW_VULKAN_BIND_CACHE=0` binds everything for every draw as before.

Registered hull runs (the game's ship hull path) are drawn from device-local buffers.
Each run is uploaded once through the frame's staging buffer and belongs to its mesh
entry; frames that draw it keep it until their fence, so forgetting a mesh never waits
for the GPU, and shutdown releases all of them. A run refused device memory is
streamed with the frame's vertices instead. `HW_VULKAN_PERSISTENT_GEOMETRY=0` keeps
hulls on the immediate path. As on D3D12, these hulls receive mission lighting and
shadows when ray tracing is off; immediate Vulkan hulls kept their CPU shading.

Repeated resident hulls are drawn as instances, grouped by the same rules as D3D12
(`src/Modern/ShipRasterBatches.inc`): same mesh, material, lights and opaque state, no
snapshot copy in between, and moved only past draws they cannot overlap on screen. The
grouping is one pass over the frame's commands. It is off by default;
`HW_VULKAN_INSTANCING=1` turns it on. In the raster benchmark the image is byte-identical
either way. On Iris Xe, at the start of the first story mission 72 of about 580 draws became
instances; grouping added 0.22 ms of preparation and saved 0.20 ms of recording. With 200
benchmark ships, 533 of 800 hull draws became instances, which also left the CPU time
unchanged. In the same mission with about 80 more ships, instancing cut the draws from 1404
to 1026 but grouping took about 1 ms, so preparation and recording rose from 5.8 to 6.1 ms;
the frame time did not change. Indirect drawing is not ported to Vulkan.

Texture and material uploads are recorded into one batch that the next frame submits
ahead of its own commands. Their staging buffers and images are released after that
frame's fence, so an upload no longer waits for the frames in flight; unregistering a
material does not wait either, since every frame holds the material images it draws.
`HW_VULKAN_DEFERRED_UPLOADS=0` submits each upload alone and waits for the queue.

For profiling the game itself, `HW_VULKAN_STATS=1` prints a `[VulkanFrame]` line to
stderr for every 120 presented frames: their wall time, mean draws and hulls drawn as
instances, redundant pipeline
and vertex-buffer binds, streamed KiB, CPU preparation and recording time, image
uploads, hull-run uploads, streamed hull runs and resident hull KiB, idle waits, and mean GPU time per pass (rays, shadows, raster, dust volume,
god rays, dust screen, reconstruction, final composite, tail) from timestamp queries
read after the normal frame fence. The line ends with the median and 95th percentile of
the per-frame GPU total and of the interval between presents (`gpu_p50`, `gpu_p95`,
`frame_p50`, `frame_p95`). Without the variable no query pools are created
and no timestamps are written; with it, the raster benchmark's smallest point frame grows by
about 7 µs on Iris Xe. `HW_VULKAN_HEADLESS=1` renders through
`VK_EXT_headless_surface` while the SDL window still takes input, so a GPU that cannot
present to the current X server (for example under Xvfb) can still be measured.

With `HW_VULKAN_STATS=1` a `[RenderCPU]` line follows for the same frames. It gives the
main thread's mean milliseconds per frame: `frame` from one frame's start to the next,
`outside` for the time the renderer does not see (simulation, input), and the phases of
`src/Modern/RenderCpuTimings.h` that ran. `LegacyFrame` includes waiting for a free frame
in flight; `RasterReplay` is the whole of `hwvulkan::present`, including waits for the GPU.

### Where the frame time goes

Measured on Iris Xe at 1280×800 in the first story mission, without ray tracing. At the
start, the game's own work (scene walk, visibility, LOD and the legacy GL calls) took about
0.75 ms per frame; frustum tests and LOD selection (`WorldObjects`) took 0.006 ms. Vulkan
preparation and recording took 3.2 ms, and the GPU about 30 ms, of which the screen-space dust
pass took 12.5 ms and the final composite 16 ms. With about 80 more ships, the game's ship
phases took about 0.7 ms, Vulkan preparation and recording 6 ms (preparation: instance grouping
when enabled 1 ms, lighting 0.5 ms, composite 0.5 ms, texture residency about 0.8 ms) and the
GPU 35 to 40 ms. The frame is bound by the GPU. Moving visibility or LOD to compute shaders,
or splitting preparation into parallel jobs, would not shorten it, so neither is implemented.
The full-screen dust and final passes are where frame time can be gained.

In the final composite, each pixel looked for harvestable dust among all the clouds its
screen tile can contain, even when the scene had none. It now stops at the first cloud on its
ray when no harvestable dust is present; the result is the same. At the mission start this took
the final pass from 16 ms to 11.8 ms. `HW_DUST_FULL_CANDIDATE_SCAN=1` restores the full scan.
The final pass also contained two copies of the native dust march (for harvestable dust
and for cloud edges); the Intel compiler then spilled registers inside its loops. With one
call site the shader shrank from 14,885 to 9,262 instructions without spills, and the final
pass from 11.8 to 8.6 ms with the same image.
Most of the remaining dust time is the ray march itself: 64 steps for every cloud a ray
crosses, and the first mission's large clouds overlap. Skipping the noise functions saves only
about 0.2 ms of the 12 ms screen-space pass; the step count sets the cost. Reducing it means fewer steps or lower resolution, which
changes the image. Video → Post effects → DUST QUALITY offers that choice (`dustQuality` in
`Homeworld.cfg` or `/dustQuality 0-2`; High, the default, keeps the full image). Medium filters
cloud edges from the quarter-resolution field instead of re-marching them; Low also halves the
ray-march steps and drops the native-resolution detail of harvestable dust. At the same mission
start the screen-space and final passes took 13.7 + 13.1 ms on High, 14.6 + 7.5 ms on Medium
and 6.9 + 6.5 ms on Low (one run each, with some thermal variation).

## Not available on Linux

- DLSS, XeSS, FSR and frame generation; anti-aliasing resolves to FXAA
- Movie playback, the HOD workshop, file pickers
- The launcher, installer, updater and Remastered asset importer

Saves have not been exchanged with the Windows build.

## Online multiplayer

The client uses the same protocol and lobby as Windows. Every participant and
the server need the same source revision (`out/linux/server-fingerprint.txt`)
and the same game data. `openhw --dedicated-worker` also runs natively; with
`HW_Data` set it can use an original `Homeworld.big` instead of
`OpenHW-HW1.obig`. See `server/README.md` for the gateway.

`OPENHW_MULTIPLAYER_URL=http://127.0.0.1:8767/multiplayer/v1` selects a local
server.

Every computer calculates the whole battle, so results must be bit-identical.
`src/Game/Deterministic.h` therefore replaces the C library's math and sorting
in the game code. `server/probe_cross_platform.py` compares two builds; a GCC
Linux build and a Clang Windows build (run in Wine, without a renderer) gave
identical ship states in AI battles of up to 57,600 frames (30 minutes).

Not verified: the regular MSVC build, a real Windows computer, matches with the
official server (which accepts only its own source revision), and players using
data imported from Homeworld Remastered together with players using the
original `Homeworld.big`.
