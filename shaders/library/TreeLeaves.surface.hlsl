// RayEngine - the Tree Leaves shader: a tree's leaves, on the Translucent shading model (light
// comes through them), Cutout from the base colour map's alpha, swaying with the scene's Wind as
// their tree does (TreeSway, surface/Wind.hlsli, as Tree Bark: worked out from the tree mesh's own
// height and crown, so leaves stay on their branches) and fluttering on top. Put Tree Bark on the
// same tree's bark. Part of the engine's read-only library (decision 0004): Copy to Assets to make
// your own (docs/shaders.md, "Moving in the wind").
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Tree Leaves" id "ee4fcf8d78a74d7d9b67c734211a772a" model Translucent cutout from BaseColorMap deform
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] color TransmissionColor = (0.55, 0.7, 0.2) "Transmission Color"
// [Property] float Translucency = 0.6 range(0, 1) "Translucency"
// [Property] texture TranslucencyMap "Translucency Map" srgb white
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.55 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] color VariationColor = (0.8, 0.6, 0.3) "Variation Color"
// [Property] float Variation = 0 range(0, 1) "Variation"
// [Property] float VariationSize = 6 range(0.1, 100) "Variation Size"
// [Property] float Flutter = 0 range(0, 4) "Flutter"
// [Property] float FlutterSpeed = 1 range(0.1, 4) "Flutter Speed"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

// Smooth noise over the ground plane, 0 to 1: patches about `size` metres across. (Its own name:
// every library shader is compiled together.)
float TreeLeavesVariationPatch(float2 p, float size)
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
    const float drift = Variation * TreeLeavesVariationPatch(input.position.xz, VariationSize);
    const float3 tint = lerp(float3(1.0, 1.0, 1.0), VariationColor, drift);
    o.baseColor = BaseColor * tint * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    o.metallic = 0.0;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.transmission = TransmissionColor * tint * Translucency * SampleTexture(TranslucencyMap, input).rgb;
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}

// The shape (Surface Cutout): the base colour map's alpha (leaf cards).
float Opacity(SurfaceInput input)
{
    return SampleTexture(BaseColorMap, input).a;
}

// The tree's sway (the same as its bark's), then the leaves' own flutter.
void Deform(inout DeformVertex v, DeformInput input)
{
    TreeSway(v, input, 1.0);
    TreeFlutter(v, input, Flutter, FlutterSpeed);
}
