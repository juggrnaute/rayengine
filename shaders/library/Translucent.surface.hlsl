// RayEngine - the Translucent shader: thin surfaces light comes through, on the Translucent
// shading model: leaves, grass, paper, cloth, curtains, lampshades, sails. Light from behind comes
// through (Transmission Color times Translucency, times a map for veins, weave or thickness);
// Cutout cuts the shape from the Opacity Map or the base colour map's alpha (leaves, frayed cloth); Variation (off by
// default) drifts the colour towards Variation Color in patches about Variation Size metres
// across the world, so a field of the same plant isn't one flat green. Emission makes it glow (a
// lit lampshade, a paper lantern). A Height Map carves it (parallax; a Cutout's edge stays put). The
// Grass shader is this one with wind (Lean and Deform, Deform D4). Part of the engine's read-only
// library (decision 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Translucent" id "9000e77f6cae4300b7c7070eff8531ee" model Translucent cutout from BaseColorMap or OpacityMap
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] texture OpacityMap "Opacity Map" "Where a Cutout material is solid (white) and where it has holes (black). Without one: the Base Color Map's alpha." white channel
// [Property] color TransmissionColor = (0.55, 0.7, 0.15) "Transmission Color"
// [Property] float Translucency = 0.6 range(0, 1) "Translucency"
// [Property] texture TranslucencyMap "Translucency Map" srgb white
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.6 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] texture HeightMap "Height Map" white channel
// [Property] float Height = 0.02 range(0, 0.2) "Height"
// [Property] color VariationColor = (0.75, 0.62, 0.25) "Variation Color"
// [Property] float Variation = 0 range(0, 1) "Variation"
// [Property] float VariationSize = 4 range(0.1, 100) "Variation Size"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

// Smooth noise over the ground plane, 0 to 1: patches about `size` metres across.
float VariationPatch(float2 p, float size)
{
    const float2 cell = p / max(size, 0.01);
    const float2 i = floor(cell);
    const float2 f = cell - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    // (A hash of the corner cells: no texture needed.)
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    input = Parallax(HeightMap, input, Height);   // (first: every texture below reads the carved surface)
    const float drift = Variation * VariationPatch(input.position.xz, VariationSize);
    const float3 tint = lerp(float3(1.0, 1.0, 1.0), VariationColor, drift);
    o.baseColor = BaseColor * tint * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    o.metallic = 0.0;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.transmission = TransmissionColor * tint * Translucency * SampleTexture(TranslucencyMap, input).rgb;
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);   // (a lit lampshade, a paper lantern)
}

// The shape (Surface Cutout): the Opacity Map, or the base colour map's alpha.
float Opacity(SurfaceInput input)
{
    return SampleOpacity(BaseColorMap, OpacityMap, input);
}
