#!/usr/bin/env bash
# Checks the build tools and fetches the pinned DirectX Shader Compiler (HLSL to SPIR-V).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
url=https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2609/linux_dxc_2026_09_28.x86_x64.tar.gz
sum=96faadc7f5c282d2ffda49804beb4c3ee38127bc252b723234e3c5cdf7aa39a1

missing=()
for tool in cmake ninja bison flex python3 git curl g++; do
    command -v "$tool" >/dev/null || missing+=("$tool")
done
if ((${#missing[@]})); then
    echo "Missing tools: ${missing[*]}" >&2
    echo "Debian/Ubuntu: sudo apt install build-essential cmake ninja-build bison flex python3 git curl libsdl2-dev libssl-dev" >&2
    exit 1
fi

if [[ -x $root/.deps/dxc/bin/dxc ]]; then
    echo "dxc is already in .deps/dxc"
else
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    curl -fL --output "$work/dxc.tar.gz" "$url"
    echo "$sum  $work/dxc.tar.gz" | sha256sum --check --quiet
    mkdir -p "$work/dxc" "$root/.deps"
    tar -xzf "$work/dxc.tar.gz" -C "$work/dxc"
    mv "$work/dxc" "$root/.deps/dxc"
fi
echo "Ready: cmake -G Ninja -B out/linux && cmake --build out/linux"
