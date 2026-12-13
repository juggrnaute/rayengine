// RayEngine - the Decal shader: a look projected onto the surfaces inside a Decal component's box
// (dirt, grime, a stain, a painted mark, a puddle, a dent, a glowing sign), on the Decal model. A decal
// isn't a surface of its own: this runs at each point of a surface that is inside the box. `o` comes
// in as the surface there (its colour, roughness, normal and the rest, as they are so far), and what
// this changes is blended over the surface by `o.opacity`; what it leaves alone stays the surface's.
// `input.uv` runs 0 to 1 across the box (u along its width, v down its height). Its properties are
// the Standard shader's, by the same names (a texture set made for a Standard material goes on a
// decal as it is), with an amount for what a surface always has and a decal may leave alone: one
// material can be a stain (colour), a wet patch (roughness), a dent (normal) or a glow (emission).
// The Base Color Map's alpha is the decal's shape, through `DecalShape`: blended as painted on a
// Blend material, cut crisp at the Alpha Clip on a Cutout one. With no Base Color Map it is a soft
// round patch of the Base Color, so a new decal shows something.
// Part of the engine's read-only library (decision 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Decal" id "20e367e10a434e9d8840f24b96c13824" model Decal
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] float Amount = 1 range(0, 1) "Amount" "How much of the decal shows over the surface."
// [Property] float EdgeFade = 0 range(0, 1) "Edge Fade" "Fades the decal out towards the sides of its box, for a map that runs to its border."
// [Property] float ColorAmount = 1 range(0, 1) "Color Amount" "How much of the decal's colour replaces the surface's. 0: the surface keeps its colour (a decal that is only wet, only a dent or only a glow)."
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.5 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] float RoughnessAmount = 0 range(0, 1) "Roughness Amount" "How much of the decal's Roughness replaces the surface's (a puddle: a low Roughness, this up). With a Roughness Map, the map's roughness replaces the surface's in full." ignoredWith(RoughnessMap)
// [Property] texture MetallicMap "Metallic Map" white channel
// [Property] float Metallic = 0 range(0, 1) "Metallic" "Whether the decal's colour is a metal's: it replaces the surface's along with the colour (Color Amount). With a Metallic Map, the map's replaces the surface's in full." ignoredWith(MetallicMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] color Emission = (0, 0, 0) "Emission" "A glow the camera sees. It doesn't light other things: for light, use a mesh with an emissive material."
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength"
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float4 map = SampleTexture(BaseColorMap, input);
    // Its colour over the surface's (Color Amount 0: the surface's colour kept).
    o.baseColor = lerp(o.baseColor, BaseColor * map.rgb, ColorAmount);
    // With a map, its roughness or metallic in full, as Standard reads them; the sliders without
    // one: the roughness by its own amount, the metallic with the colour (paint over steel isn't a metal).
    const float2 rm = SampleChannels(RoughnessMap, MetallicMap, input);
    o.roughness = HasTexture(RoughnessMap) ? rm.x : lerp(o.roughness, Roughness, RoughnessAmount);
    o.metallic = HasTexture(MetallicMap) ? rm.y : lerp(o.metallic, Metallic, ColorAmount);
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    // (Black Emission: the surface's own glow stays, so a stain doesn't put out a lit panel.)
    if (any(Emission > 0.0))
        o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
    // Its shape: the map's alpha as the material's Blend or Cutout shows it; with no map, a round
    // patch, solid in the middle and gone by the box's sides.
    const float shape = HasTexture(BaseColorMap) ? DecalShape(map.a)
                                                 : 1.0 - smoothstep(0.5, 1.0, length(input.uv * 2.0 - 1.0));
    // How far in from the nearest side, 0 at the side to 1 at the middle: faded over Edge Fade of it.
    const float2 fromSide = 1.0 - abs(input.uv * 2.0 - 1.0);
    const float inside = min(fromSide.x, fromSide.y);
    const float edge = EdgeFade > 0.0 ? smoothstep(0.0, EdgeFade, inside) : 1.0;
    o.opacity = Amount * shape * edge;
}
