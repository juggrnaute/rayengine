// RayEngine - the Tree Bark shader: a tree's trunk and branches, opaque, swaying with the scene's
// Wind as its tree does. Put it on a tree's bark material and Tree Leaves on its leaves: both sway
// by TreeSway (surface/Wind.hlsli), worked out from the tree mesh's own height and crown, so bark
// and leaves always move alike (no settings to match). The tree stands upright with its pivot at
// the foot of the trunk. Colour, roughness and normal maps, as Standard.
// Part of the engine's read-only library (decision 0004): Copy to Assets to make your own
// (docs/shaders.md, "Moving in the wind").
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Tree Bark" id "c42f513317914e8cab2681034a2ab5e5" model Standard deform
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.8 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;   // (bark isn't metal)
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}

// The tree's sway: the same for every material of the tree.
void Deform(inout DeformVertex v, DeformInput input)
{
    TreeSway(v, input, 1.0);
}
