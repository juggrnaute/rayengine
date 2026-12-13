// RayEngine - the Grass shader (Deform D4, docs/plans/deform.md; called Foliage until 2026-10-19):
// grass, plants and bushes that move in the scene's Wind, on the Translucent shading model, so light comes through
// them (backlit grass glows). The Translucent shader's surface (colour, light through, Cutout from
// the base colour map's alpha, Variation drifting the colour across a field) plus:
//   Lean: the whole plant tilts with the wind at its own place (cheap at any count).
//   Deform: the blades bend over by height and flutter, in a few shared copies of the mesh (the
//     material's Copies) so neighbours move out of step.
// (For trees, Tree Bark and Tree Leaves.) Bend Height is the plant's height in its mesh (metres above the pivot, which goes at the base, as
// most foliage assets have it): what BendByHeight bends over. Part of the engine's read-only
// library (decision 0004): Copy to Assets to make your own (docs/shaders.md, "Moving in the wind"
// and "Moving vertices").
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Grass" id "4cba2b6261a549cda8925da18a82dac0" model Translucent cutout from BaseColorMap lean deform
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (0.33, 0.52, 0.16) "Base Color"
// [Property] color TransmissionColor = (0.55, 0.75, 0.18) "Transmission Color"
// [Property] float Translucency = 0.6 range(0, 1) "Translucency"
// [Property] texture TranslucencyMap "Translucency Map" srgb white
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.55 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] color VariationColor = (0.75, 0.62, 0.25) "Variation Color"
// [Property] float Variation = 0 range(0, 1) "Variation"
// [Property] float VariationSize = 4 range(0.1, 100) "Variation Size"
// [Property] float LeanStrength = 0.4 range(0, 4) "Lean Strength"
// [Property] float BendStrength = 1.5 range(0, 4) "Bend Strength"
// [Property] float BendHeight = 1 range(0.05, 20) "Bend Height"
// [Property] float Flutter = 1 range(0, 4) "Flutter"
// [Property] float FlutterSpeed = 1 range(0.1, 4) "Flutter Speed"
// [Property] float Stiffness = 0.3 range(0, 1) "Stiffness"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

// Smooth noise over the ground plane, 0 to 1: patches about `size` metres across. (Its own name:
// every library shader is compiled together, and Translucent has one like it.)
float GrassVariationPatch(float2 p, float size)
{
    const float2 cell = p / max(size, 0.01);
    const float2 i = floor(cell);
    const float2 f = cell - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float drift = Variation * GrassVariationPatch(input.position.xz, VariationSize);
    const float3 tint = lerp(float3(1.0, 1.0, 1.0), VariationColor, drift);
    o.baseColor = BaseColor * tint * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;   // (plants aren't metal)
    o.metallic = 0.0;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.transmission = TransmissionColor * tint * Translucency * SampleTexture(TranslucencyMap, input).rgb;
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}

// The shape (Surface Cutout): the base colour map's alpha (grass and leaf cards).
float Opacity(SurfaceInput input)
{
    return SampleTexture(BaseColorMap, input).a;
}

// The whole plant leans with the wind where it stands, less the stiffer it is.
float3 Lean(LeanInput input)
{
    return LeanWithWind(input.wind, LeanStrength, Stiffness);
}

// The blades bend over with the wind (more at the top) and flutter.
void Deform(inout DeformVertex v, DeformInput input)
{
    float3 bend = input.wind * (BendStrength * 0.04 * BendHeight / (1.0 + 4.0 * Stiffness));
    // The flutter: quick small sways, more in more wind. Its phase comes from where the vertex
    // stands, slowly enough over the mesh (about 6 radians a metre) that a blade's two edges, a few
    // centimetres apart, sway together while blades a hand's width apart don't; and from the copy.
    const float seed = (v.position.x * 6.0 + v.position.z * 4.7) / max(BendHeight, 0.05) + input.phase * 6.2831853;
    const float t = input.time * FlutterSpeed;
    const float strength = Flutter * 0.015 * BendHeight * (1.0 + 0.3 * length(input.wind));
    bend += float3(sin(t * 7.0 + seed), 0.0, cos(t * 5.3 + seed * 1.7)) * strength;
    BendByHeight(v, bend, BendHeight);
}
