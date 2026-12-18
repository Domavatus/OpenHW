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

Settings, saves and crash logs are kept in `~/.homeworld`.

## Verification

`cmake --build out/linux --target vulkan_renderer_smoke && out/linux/vulkan_renderer_smoke`
checks rendered pixels on synthetic scenes. It needs a device with ray tracing;
Mesa's software driver (llvmpipe) qualifies. `-DHW_ENABLE_ASAN=ON` builds with
AddressSanitizer.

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
server. **Matches between Windows and Linux are not verified.** The simulation
uses each platform's own math and sorting functions, which may give different
results and stop a match with a simulation mismatch.
