#!/bin/bash
# Builds the tests of NRI and of our graphics layer on it, on a Mac. Draws nothing.
# Usage: tools/nritrial/build.sh [the engine's Mac build folder, already set up with CMake]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
build="$(cd "${1:-$root/../build-mac}" && pwd)"
nri="$root/external/nri"
library="$build/external/nri"
dxc="${DXC:-$(ls "$HOME"/VulkanSDK/*/macOS/bin/dxc | tail -1)}"
out="$root/build-nritrial"
mkdir -p "$out"
"$dxc" -nologo -T vs_6_0 -E MainVs -Fo "$out/Triangle.vs.dxil" "$here/Triangle.hlsl"
"$dxc" -nologo -T ps_6_0 -E MainFs -Fo "$out/Triangle.fs.dxil" "$here/Triangle.hlsl"
"$dxc" -nologo -T cs_6_0 -E Fill -Fo "$out/InterfaceFill.dxil" "$here/Interface.hlsl"
for entry in RayGen Miss ClosestHit AnyHit; do
    "$dxc" -nologo -T lib_6_3 -exports "$entry" -Fo "$out/$entry.dxil" "$here/Rays.hlsl"
done
"$dxc" -nologo -T lib_6_3 -Fo "$out/NvrhiRays.dxil" "$here/NvrhiRays.hlsl"
"$dxc" -nologo -T lib_6_3 -Fo "$out/NvrhiTables.dxil" "$here/NvrhiTables.hlsl"
# Through NVRHI, on our layer (src/render/mac): part of the engine's build.
ninja -C "$build" NRI RayMacGraphicsTests
# On NRI alone.
for test in Offscreen:offscreen Rays:rays; do
    clang++ -std=c++17 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -I "$nri/Include" \
        "$here/${test%%:*}.cpp" -L "$library" -lNRI -Wl,-rpath,"$library" -o "$out/${test##*:}"
done
clang++ -std=c++17 -fobjc-arc -O1 -g -Wall -Wextra -Wno-missing-field-initializers -I "$nri/Include" \
    "$here/Window.mm" -L "$library" -lNRI -Wl,-rpath,"$library" \
    -framework Cocoa -framework Metal -framework QuartzCore -o "$out/window"
echo "Built the tests into $out (window opens a window: see docs/plans/mac.md before running it)"
