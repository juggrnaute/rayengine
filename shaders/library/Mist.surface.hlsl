// RayEngine - Mist: a Fog's Shader (a Volume shader, decision 0025) that gathers the fog into
// drifting patches with clearer air between them. As much fog as without it, on the whole: Fog
// Attenuation Distance and the heights still say how much there is and where it lies.
// Copy to Assets to make your own. Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Mist" id "5e0c7d3ab1f24986a4d2f7c81b6e930d" model Volume
// [Property] float Patchiness = 0.8 range(0, 1) "Patchiness" "0: even fog, as without the shader. 1: thick patches with nearly clear air between them."
// [Property] float PatchSize = 18 range(1, 200) "Patch Size (m)" "Metres across. Patches smaller than the fog's grid cells, which grow with distance, blur away: Fog Quality makes the cells finer."
// [Property] float Flatness = 0.6 range(0, 0.9) "Flatness" "0: patches as tall as they are wide. Higher: low banks and layers."
// [Property] float Drift = 0.4 range(0, 10) "Drift (m/s)" "How fast the patches move, the way the Wind component blows (along X with none)."
// [Property] float Churn = 0.5 range(0, 1) "Churn" "How much the patches change shape as they go. 0: they slide along as they are."
void Volume(VolumeInput input, inout VolumeOutput o)
{
    if (input.density <= 0.0 || Patchiness <= 0.0)
        return;   // no fog here, or even fog
    const float3 blowing = SurfaceWind().direction;
    const float3 way = dot(blowing, blowing) > 0.0 ? blowing : float3(1.0, 0.0, 0.0);
    // In patches, not metres; squashed upright for flat banks.
    float3 p = (input.position - way * (Drift * input.time)) / PatchSize;
    p.y /= 1.0 - Flatness;
    const float detail = input.footprint / PatchSize;
    // Pushed about by a second, slower noise, so they curl and change as they drift.
    p.xz += (ValueNoise3D(p * 0.7 + float3(0.0, input.time * 0.05, 0.0)) - 0.5) * (1.6 * Churn);
    // The noise is a half on average, and mostly near it: cut close round the half for clear patches; twice
    // that keeps as much fog as there was.
    const float patches = smoothstep(0.38, 0.62, FractalNoise3D(p, 3, detail));
    o.density *= lerp(1.0, 2.0 * patches, Patchiness);
}
