// RayEngine - the Terrain shader (terrain T1, docs/plans/terrain.md): the ground of a Terrain
// component, from its Layers (each a set of textures: colour, normal, roughness, metallic and height, plus a Weight
// Map saying where it covers the ones below). Layers meet by their height maps (rock pokes through
// dirt), are laid on from the sides on steep slopes so cliffs don't stretch, and look carved by
// parallax up close. The layers' textures and numbers are the Terrain's own, set in its Layers list;
// this shader's settings are how they come together. The work is in surface/Terrain.hlsli, so a
// copy of this shader (Copy to Assets) can change how the layers are used and still read them.
// Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Terrain" id "6f3b2a9c1d7e4f0a8b5c2e9d4a7f1b3c" model Standard terrain
// [Property] float SlopeSharpness = 4 range(1, 16) "Slope Sharpness"
// [Property] toggle UseParallax = true "Parallax"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = 0.5;   // (a Terrain without layers: plain grey)
    o.roughness = 0.8;
    TerrainSurface(input, TerrainLayers, SlopeSharpness, UseParallax, o);
    o.emission = Emission * EmissionStrength * TemperatureColour(EmissionTemperature);   // (glowing ground: lava, embers; usually none)
}
