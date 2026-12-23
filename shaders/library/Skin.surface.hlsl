// RayEngine - the Skin shader: skin, on the Skin shading model (decision 0027). Light goes in, wanders about
// under the surface and comes out a little way off, redder, so shadows on a face have soft, warm edges and an ear
// glows with the sun behind it. Scatter Distance is how far it wanders, in millimetres of the real thing: a head
// modelled at its true size (about 0.24 m tall) needs no change. Wax, marble, milk and cheese are the
// same thing with other colours and distances. Part of the engine's read-only library (decision 0004): Copy to
// Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Skin" id "5c1aa2e0f6d74b1e9d3870c4be6f1927" model Skin
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (0.62, 0.36, 0.25) "Base Color"
// [Property] float ScatterDistance = 3.7 range(0, 50) "Scatter Distance (mm)" "How far light spreads under the skin before it comes out. 0: as a plain surface."
// [Property] color ScatterColor = (1, 0.37, 0.19) "Scatter Color" "Each colour's share of the distance. Red goes furthest in skin, because of the blood."
// [Property] texture ScatterMap "Scatter Map" white channel
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.42 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] float Specular = 0.35 range(0, 1) "Specular"
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] texture PoreMap "Pore Map" normal
// [Property] float PoreTiling = 20 range(0.1, 500) "Pore Tiling"
// [Property] float PoreStrength = 1 range(0, 4) "Pore Strength"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    o.specular = Specular;
    o.scatterDistance = ScatterColor * (ScatterDistance * 0.001 * SampleChannel(ScatterMap, input));
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    if (HasTexture(PoreMap) && PoreStrength > 0.0 && input.cameraRay)
    {
        // The pores: a small map repeated over the skin, tilting the normal the skin's own map gave. (Only for
        // what the camera sees: bounced light shows skin blurred.)
        SurfaceInput pore = input;
        pore.uv = input.uv * PoreTiling;
        pore.uvPerMetre = input.uvPerMetre * PoreTiling;
        pore.textureLod = input.textureLod + log2(PoreTiling);
        const float3 tilt = SampleNormalStrength(PoreMap, pore, PoreStrength) - input.normal;
        o.normal = normalize(o.normal + tilt);
    }
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}
