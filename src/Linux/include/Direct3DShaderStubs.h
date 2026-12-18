#pragma once
// Direct3D bytecode is not built on Linux. The shared sources still name the
// shader variants in their (never initialized) Direct3D code paths.
#include "D3D12ShaderVariants.h"
namespace hwmodern::shaders {
inline constexpr ShaderVariants LegacyVS, LegacyShipInstanceVS, LegacyShipIndirectVS, BuildShipDrawsCS,
    LegacyPS, LegacyEffectPS, LegacyGlowMotionPS, LitOpaquePS, LitCutoutPS, MissionShadowVS, MissionShadowPS,
    MissionSkyVS, MissionSkyPS, BackgroundVS, PresentVS, PresentPS, DustScreenPS, GoodGodRaysPS,
    DustScreenGuidedPS, BuildDustFroxelCS, BuildDustSunColumnsCS, CompositeVS, CompositePS, MergeEffectGuides,
    Raytracing, RaytracingFeedback, MaterialMipFeedback;
}
inline constexpr unsigned char g_hwModernRaytracingLibrary[1]{}, g_hwModernRaytracingFeedbackLibrary[1]{},
    g_hwMaterialMipFeedbackShader[1]{}, g_hwDustSunVisibilityShader[1]{};
