# Graphics options and renderer support

Choose **Graphics API** on the Launcher home screen and start the game again. **DirectX 12** is the default. **Vulkan** uses a native renderer and is experimental. Both launch buttons use the saved selection.

| Feature | DirectX 12 | Native Vulkan |
| --- | --- | --- |
| Raster rendering and supported mission lighting | Default Windows renderer | Experimental |
| Ray-traced lighting | Compatible DXR GPU and driver | Compatible Vulkan ray-tracing GPU and driver |
| AMD FSR reconstruction | Available on supported adapters | Available on supported adapters |
| NVIDIA DLSS Super Resolution, DLAA and Ray Reconstruction | Supported RTX GPU, driver and applicable mode | Experimental on supported RTX GPU, driver and applicable mode |
| Intel XeSS Super Resolution | Available on supported adapters | Experimental on supported adapters |
| Frame generation | AMD FSR on supported configurations | AMD FSR on supported configurations |
| Raster binding cache (`HW_VULKAN_BIND_CACHE=0` disables) | Not applicable | Default; image-identical in the Linux raster benchmark and smoke test |
| Resident ship hull geometry (`HW_VULKAN_PERSISTENT_GEOMETRY=0` disables) | Default | Default; mission-lit like DirectX 12 when ray tracing is off |
| Ambient light for ships without path tracing (Video → Path tracing → AMBIENT LIGHT, `rasterAmbient` in `Homeworld.cfg`, default 0%) | Available; not yet verified on Windows | Available |
| Instanced opaque hulls (Vulkan: `HW_VULKAN_INSTANCING=1` enables) | Default (shared grouping, now one pass) | Off by default: image-identical in the Linux raster benchmark, but in a dense mission the grouping cost what it saved; no indirect drawing |
| Texture uploads without queue waits (`HW_VULKAN_DEFERRED_UPLOADS=0` disables) | Not applicable | Default; image-identical in the Linux raster benchmark |
| Shortened dust candidate scan in the final composite (`HW_DUST_FULL_CANDIDATE_SCAN=1` disables) | Default (shared shader); not yet verified on Windows | Default; stops at the first cloud hit when no harvestable dust is present, the result is the same; 4.3 ms less GPU time per frame at the start of the first story mission on Iris Xe
| Dust quality (Video → Post effects → DUST QUALITY, `dustQuality` in `Homeworld.cfg`, default High) | Available (shared shader); not yet verified on Windows | Available; Medium filters cloud edges from the quarter-resolution field, Low also halves the ray-march steps and drops native harvestable-dust detail
| Batched sensor points (`HW_BATCH_POINTS=1`, off by default) | Untested; uses the shared recorder | Experimental; verified pixel-identical in the Linux point benchmark |

The current presentation paths expose AMD FSR for frame generation. NVIDIA DLSS and Intel XeSS upscaling are separate from their vendors’ frame-generation features.

The in-game Video menu reports whether the requested feature activated. Support depends on the game’s renderer, driver and runtime as well as the GPU. Upscaling and frame generation are separate settings. Frame generation adds presented frames and leaves simulation timing unchanged.

Start with DirectX 12 when diagnosing a graphics issue. Compare the same mission, save and camera view at the same display resolution. Capture the selected API, upscaling and frame-generation status, and ray-tracing settings with the report. [Known limitations](../docs/LIMITATIONS.md) · [Diagnostics](../docs/USER_GUIDE.md#report-a-problem)
