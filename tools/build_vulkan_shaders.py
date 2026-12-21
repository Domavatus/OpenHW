#!/usr/bin/env python3
"""Portable counterpart of build_vulkan_shaders.ps1 (same sources, same options).

Usage: build_vulkan_shaders.py SOURCE_DIR OUTPUT_DIR DXC
"""
import re
import subprocess
import sys
from pathlib import Path


def read(path):
    return path.read_text(encoding="utf-8", errors="surrogateescape").replace("\r\n", "\n")


def block(text, marker):
    start = text.find(marker)
    if start < 0:
        raise SystemExit(f"Missing shader marker {marker}")
    start += len(marker)
    end = text.find(')";', start)
    if end < start:
        raise SystemExit(f"Missing shader terminator {marker}")
    return text[start:end]


def replace(text, old, new):
    """The PowerShell script replaces silently; a missing marker is an error here."""
    if old not in text:
        raise SystemExit(f"Shader source changed, marker not found: {old[:70]!r}")
    return text.replace(old, new)


class Builder:
    def __init__(self, output, compiler):
        self.output, self.compiler = output, compiler
        output.mkdir(parents=True, exist_ok=True)

    def source(self, name, text):
        path = self.output / name
        path.write_text(text, encoding="utf-8", errors="surrogateescape")
        return path

    def compile(self, name, entry, profile, path, *options, env="vulkan1.2"):
        compiled = self.output / f"{name}.tmp.h"
        command = [self.compiler, "-spirv", f"-fspv-target-env={env}", "-fvk-use-dx-layout",
                   "-fvk-b-shift", "0", "0", "-fvk-t-shift", "16", "0", *options,
                   "-T", profile, "-E", entry, "-O3", "-Fh", str(compiled), "-Vn", name, str(path)]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            raise SystemExit(f"Vulkan SPIR-V compilation failed: {name}\n{result.stdout}")
        text = compiled.read_text()
        compiled.unlink()
        offset = text.find("const unsigned char ")
        if offset < 0:
            raise SystemExit(f"DXC did not emit SPIR-V for {name}")
        return "alignas(4) inline constexpr " + text[offset + len("const "):]

    def header(self, name, arrays):
        (self.output / name).write_text(
            "\n".join(["#pragma once", "namespace hwvulkan::shaders {", *arrays, "}", ""]))


POSITION_W = ["-fvk-use-dx-position-w"]
UNKNOWN = ["-fspv-use-unknown-image-format"]
SAMPLERS_32 = ["-fvk-s-shift", "32", "0"]
STORAGE = ["-fvk-u-shift", "64", "0"]
SAMPLERS_96 = ["-fvk-s-shift", "96", "0"]
INVERT_Y = ["-fvk-invert-y"]


def main():
    source, output, compiler = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
    build = Builder(output, compiler)
    reflection = read(source / "ShipReflection.hlsli")
    legacy = read(source / "LegacyD3D12GL.cpp")
    modern = read(source / "ModernGraphics.cpp")

    body = block(read(source / "LegacyD3D11Renderer.inc"), "const char *shader=")
    body = reflection + body[body.index('R"(') + 3:]
    body = replace(body, "o.p=float4(p.x,p.y,(p.z+p.w)*0.5,p.w)", "o.p=float4(p.x,-p.y,(p.z+p.w)*0.5,p.w)")
    body = replace(body, "else o.p=float4(i.p.x,-i.p.y,i.p.z,i.p.w)", "else o.p=float4(i.p.x,i.p.y,i.p.z,i.p.w)")
    sky = block(legacy, 'const char *missionSkyShader = R"(')
    arrays = []
    for name, entry, stage, text in (
            ("RasterVS", "VS", "vs", body), ("RasterPS", "PS", "ps", body),
            ("ShadowVS", "ShadowVS", "vs", body), ("ShadowPS", "ShadowPS", "ps", body),
            ("SkyVS", "MissionSkyVS", "vs", sky), ("SkyPS", "MissionSkyPS", "ps", sky)):
        options = POSITION_W + SAMPLERS_32 + (INVERT_Y if stage == "vs" else [])
        arrays.append(build.compile(name, entry, stage + "_6_0", build.source(name + ".hlsl", text),
                                    *options, env="vulkan1.1"))
    build.header("VulkanShaders.h", arrays)

    # Vulkan addresses geometry through one global table instead of DXR local roots.
    ray = replace(read(source / "ModernRaytracing.hlsl"), '#include "ShipReflection.hlsli"', reflection)
    for old, new in (
            ("StructuredBuffer<float3> Vertices : register(t0, space1);",
             "StructuredBuffer<float3> Vertices : register(t21);\nStructuredBuffer<uint4> GeometryOffsets : register(t24);"),
            ("StructuredBuffer<uint3> Triangles : register(t1, space1);",
             "StructuredBuffer<uint3> Triangles : register(t22);"),
            ("StructuredBuffer<TriangleSurface> Surfaces : register(t2, space1);",
             "StructuredBuffer<TriangleSurface> Surfaces : register(t23);"),
            ("Triangles[PrimitiveIndex()]",
             "(Triangles[GeometryOffsets[InstanceID()].y + PrimitiveIndex()] + GeometryOffsets[InstanceID()].xxx)"),
            ("Surfaces[PrimitiveIndex()]", "Surfaces[GeometryOffsets[InstanceID()].z + PrimitiveIndex()]")):
        ray = replace(ray, old, new)
    path = build.source("NativeRaytracing.hlsl", ray)
    modern_options = UNKNOWN + POSITION_W + STORAGE + SAMPLERS_96
    build.header("VulkanRayShaders.h", [
        build.compile(entry, entry, "lib_6_3", path, *modern_options)
        for entry in ("RayGeneration", "PrimaryMiss", "ShadowMiss", "ShadowClosestHit",
                      "SurfaceAnyHit", "PrimaryClosestHit")])

    for marker in ('const char presenterBaseShader[] = R"(', 'const char presenterShader[] = R"('):
        if marker in modern:
            presenter = block(modern, marker)
            break
    else:
        raise SystemExit("Presenter shader block missing")
    presenter += block(read(source / "GoodGodRaysShader.h"), 'inline constexpr char goodGodRaysShader[] = R"(')
    path = build.source("NativePresenter.hlsl", presenter)
    froxel = ["-D", "DUST_FROXEL_COMPUTE=1"]
    ray_query = ["-D", "DUST_RAY_QUERY=1"]
    arrays = []
    for name, entry, stage, extra in (
            ("PresentVS", "PresentVS", "vs", INVERT_Y), ("PresentPS", "PresentPS", "ps", []),
            ("DustScreenPS", "DustScreenPS", "ps", ["-Gfp"]), ("GoodGodRaysPS", "GoodGodRaysPS", "ps", []),
            ("BuildDustFroxelCS", "BuildDustFroxelCS", "cs", froxel),
            ("BuildDustFroxelRayCS", "BuildDustFroxelCS", "cs", froxel + ray_query),
            ("BuildDustSunColumnsCS", "BuildDustSunColumnsCS", "cs", froxel + ray_query)):
        arrays.append(build.compile(name, entry, stage + "_6_5", path, *modern_options, *extra))

    start = modern.index("const CloudGuideShaderEdit cloudGuideShaderEdits[]")
    pieces = re.findall(r'R"\((.*?)\)"', modern[start:modern.index("const char cloudGuideShaderEntry[]", start)], re.S)
    if len(pieces) != 8:
        raise SystemExit("Cloud guidance edit table changed")
    guided = presenter
    for before, after in zip(pieces[::2], pieces[1::2]):
        if guided.count(before) != 1:
            raise SystemExit("Cloud guidance edit is not unique")
        guided = guided.replace(before, after)
    guided += block(modern, 'const char cloudGuideShaderEntry[] = R"(')
    arrays.append(build.compile("DustScreenGuidedPS", "DustScreenGuidedPS", "ps_6_5",
                                build.source("NativePresenterGuided.hlsl", guided), *modern_options, "-Gfp"))
    merge = block(read(source / "FGEffectGuides.cpp"), 'const char effectGuideShader[] = R"(')
    arrays.append(build.compile("MergeEffectGuides", "MergeEffectGuides", "cs_6_0",
                                build.source("NativeEffectGuideMerge.hlsl", merge), *UNKNOWN, *STORAGE))
    build.header("VulkanCompositeShaders.h", arrays)

    full = block(legacy, 'const char *legacyShader = R"(')
    mission = block(read(source / "RasterMissionLightingShader.inc").rstrip() + ";", 'R"(')
    boundary = r'\)"\s*#include "ShipReflectionShader.inc"\s*#include "RasterMissionLightingShader.inc"\s*R"\('
    full, count = re.subn(boundary, lambda match: reflection + mission, full)
    if not count:
        raise SystemExit("Raster shader include boundary changed")
    full = re.sub(r"struct PSInput\s*\{", lambda match: (
        "struct PSInput\n{\n#if defined(HW_NATIVE_VERTEX)\n"
        '    [[vk::builtin("PointSize")]] float pointSize : PSIZE;\n#endif\n'), full)
    full = replace(full, "PSInput output;",
                   "PSInput output;\n#if defined(HW_NATIVE_VERTEX)\n    output.pointSize=1.0;\n#endif")
    path = build.source("NativeFullRaster.hlsl", full)
    lit = ["-D", "HW_MISSION_LIGHTING=1", "-D", "HW_MISSION_ALPHA_TEST=1"]
    vertex = INVERT_Y + ["-D", "HW_NATIVE_VERTEX=1"]
    build.header("VulkanFullRasterShaders.h", [
        build.compile(name, entry, stage + "_6_0", path, *UNKNOWN, *POSITION_W, *SAMPLERS_32, *extra)
        for name, entry, stage, extra in (
            ("FullVS", "LegacyVS", "vs", vertex), ("FullInstanceVS", "LegacyShipInstanceVS", "vs", vertex),
            ("FullPS", "LegacyPS", "ps", []),
            ("LitPS", "LegacyPS", "ps", lit), ("FullShadowVS", "MissionShadowVS", "vs", vertex),
            ("FullShadowPS", "MissionShadowPS", "ps", []), ("EffectPS", "LegacyEffectPS", "ps", []),
            ("LitEffectPS", "LegacyEffectPS", "ps", lit), ("GlowPS", "LegacyGlowMotionPS", "ps", []))])

    background = block(read(source / "RemasteredSceneD3D12.inc"), 'static const char *backgroundVertexShader = R"(')
    test = background + "\nfloat4 BackgroundPS(BackgroundOutput input):SV_Target{return float4(.25,.75,.125,1);}"
    build.header("VulkanBackgroundShaders.h", [
        build.compile(name, entry, profile, build.source(name + ".hlsl", text), *POSITION_W, *SAMPLERS_32, *extra)
        for name, entry, profile, text, extra in (
            ("BackgroundVS", "BackgroundVS", "vs_6_0", background, INVERT_Y),
            ("BackgroundTestPS", "BackgroundPS", "ps_6_0", test, []))])


if __name__ == "__main__":
    main()
