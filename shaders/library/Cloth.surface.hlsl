// RayEngine - the Cloth shader: fabric, on the Cloth shading model (decision 0026): cotton, wool, denim,
// felt, velvet. Fibres don't reflect like a smooth surface: they catch light softly at the edges (Sheen),
// a tight bright rim on velvet, a wide haze on wool. A Weave Map, a small tiling normal map, gives the
// threads up close over the garment's own Normal Map. Translucency lets light through thin ones
// (curtains, a shirt against the sun). Cutout cuts the shape from the Opacity Map or the base colour map's alpha (lace, frayed
// edges). Silk and satin, which do shine, are better on Standard for now. Part of the engine's read-only
// library (decision 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Cloth" id "c10748d2e5b94f3f9a6d1f0b3e87a254" model Cloth cutout from BaseColorMap or OpacityMap
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (0.5, 0.5, 0.5) "Base Color"
// [Property] texture OpacityMap "Opacity Map" "Where a Cutout material is solid (white) and where it has holes (black). Without one: the Base Color Map's alpha." white channel
// [Property] color SheenColor = (1, 1, 1) "Sheen Color"
// [Property] float Sheen = 0.3 range(0, 1) "Sheen"
// [Property] float SheenFromBase = 0.5 range(0, 1) "Sheen From Base Color"
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.5 range(0.2, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] texture WeaveMap "Weave Map" normal
// [Property] float WeaveTiling = 20 range(0.1, 500) "Weave Tiling"
// [Property] float WeaveStrength = 1 range(0, 4) "Weave Strength"
// [Property] color TransmissionColor = (1, 1, 1) "Transmission Color"
// [Property] float Translucency = 0 range(0, 1) "Translucency"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor * SampleTexture(BaseColorMap, input).rgb;
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    // Dyed fibres catch light in their own colour, partly: the colour at full brightness.
    const float brightest = max(o.baseColor.r, max(o.baseColor.g, o.baseColor.b));
    const float3 dye = brightest > 1e-4 ? o.baseColor / brightest : float3(1.0, 1.0, 1.0);
    o.sheen = SheenColor * lerp(float3(1.0, 1.0, 1.0), dye, SheenFromBase) * Sheen;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    if (HasTexture(WeaveMap) && WeaveStrength > 0.0 && input.cameraRay)
    {
        // The threads: the same map many times over the cloth, tilting the normal the garment's map gave.
        // (Only for what the camera sees: bounced light shows cloth blurred.)
        SurfaceInput thread = input;
        thread.uv = input.uv * WeaveTiling;
        thread.uvPerMetre = input.uvPerMetre * WeaveTiling;
        thread.textureLod = input.textureLod + log2(WeaveTiling);
        const float3 tilt = SampleNormalStrength(WeaveMap, thread, WeaveStrength) - input.normal;
        o.normal = normalize(o.normal + tilt);
    }
    o.transmission = TransmissionColor * dye * Translucency;
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}

// The shape (Surface Cutout): the Opacity Map, or the base colour map's alpha.
float Opacity(SurfaceInput input)
{
    return SampleOpacity(BaseColorMap, OpacityMap, input);
}
