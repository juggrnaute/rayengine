// RayEngine - the Standard shader: the usual PBR metal/rough surface. Base colour, roughness and
// metallic from numbers or single-value maps (each map's material picks the channel it's in, so an
// ORM or a Mask Map works as it comes; the engine packs them into one texture), light given off from a colour and a strength times a
// texture. Coat puts a clear lacquer layer on top (car paint, varnished wood; 0 none, with its own
// Coat Roughness). A Height Map makes it look carved (parallax: Height is how deep its black is, in
// metres; the shape and shadows stay flat). A Cutout material (fences, leaf cards) has holes where its Opacity Map, or
// without one the base colour map's alpha, is below its Alpha Clip. Part of the engine's read-only library (decision 0004): Duplicate it to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Standard" id "a4ee46f5419c42d494a2393cafcc37ab" model Standard cutout from BaseColorMap or OpacityMap
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] texture OpacityMap "Opacity Map" "Where a Cutout material is solid (white) and where it has holes (black). Without one: the Base Color Map's alpha." white channel
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.5 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture MetallicMap "Metallic Map" white channel
// [Property] float Metallic = 0 range(0, 1) "Metallic" ignoredWith(MetallicMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] texture HeightMap "Height Map" white channel
// [Property] float Height = 0.02 range(0, 0.2) "Height"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white
// [Property] float Coat = 0 range(0, 1) "Coat"
// [Property] float CoatRoughness = 0.1 range(0, 1) "Coat Roughness"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    input = Parallax(HeightMap, input, Height);   // (first: every texture below reads the carved surface)
    o.baseColor = BaseColor * SampleTexture(BaseColorMap, input).rgb;
    // Each from its map where one is set (one read: they share a texture); the slider without.
    const float2 rm = SampleChannels(RoughnessMap, MetallicMap, input);
    o.roughness = HasTexture(RoughnessMap) ? rm.x : Roughness;
    o.metallic = HasTexture(MetallicMap) ? rm.y : Metallic;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
    o.coat = Coat;
    o.coatRoughness = CoatRoughness;
}

// How solid the surface is at a point, for a Cutout material (with `cutout` on the [Shader] line):
// a hole where this is below the material's Alpha Clip. Every ray that touches a Cutout surface
// asks (shadows and bounces too), so keep it to a texture read.
float Opacity(SurfaceInput input)
{
    return SampleOpacity(BaseColorMap, OpacityMap, input);
}
