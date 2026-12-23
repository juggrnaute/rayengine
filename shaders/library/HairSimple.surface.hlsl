// RayEngine - the Hair Simple shader: hair cards, on the Hair Simple shading model (decision 0029): flat strips with a picture of
// many strands on them, as most downloaded characters' hair, eyelashes and beards are made. A strand's two highlights, stretched
// across the strips: a white one, and a wider one in the hair's own colour; and light from behind comes through. Strands (.hair
// files) with the Hair shader look better, up close most of all; this is for models that have cards, and for hair far away. Cutout cuts
// the strands out by the Opacity Map, or the base colour map's alpha. Part of the engine's read-only library (decision
// 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Hair Simple" id "3e9f51b7a4c84d06b2d18c7f60a5e94d" model HairSimple cutout from BaseColorMap or OpacityMap
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] texture OpacityMap "Opacity Map" "Where the strands are (white) and the gaps between them (black), with Surface set to Cutout. Without one: the Base Color Map's alpha." white channel
// [Property] toggle Natural = false "Natural Color" "On: the color real hair gets from its pigment (Melanin, Redness), shaded by the Base Color Map's brightness (middle grey leaves it as it is). Off: the Base Color Map's own color."
// [Property] float Melanin = 0.45 range(0, 1) "Melanin" "How much pigment: 0 white, 0.15 blond, 0.45 brown, 0.8 and up black." ignoredUnless(Natural)
// [Property] float Redness = 0.3 range(0, 1) "Redness" "How much of it is the red kind: 1 for ginger." ignoredUnless(Natural)
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.3 range(0.1, 1) "Roughness" "How wide the highlights are along the strands: 0.2 sleek, 0.5 dry." ignoredWith(RoughnessMap)
// [Property] float Shine = 1 range(0, 1) "Shine" "How strong the highlights are: 1 is real hair's."
// [Property] float Translucency = 0.3 range(0, 1) "Translucency" "How much of the light from behind comes through the cards."
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] toggle Sideways = false "Strands Run Sideways" "On when the strands run across the texture, not up and down it: the highlight then runs across them instead of along them."
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float3 map = SampleTexture(BaseColorMap, input).rgb;
    o.baseColor = BaseColor * map;
    if (Natural)
    {
        // As the Hair shader works it out (the pigments: d'Eon and others, 2011; the sliders and the fit: Chiang and others, 2016), its
        // roughness round a strand 0.3.
        const float amount = -log(max(1.0 - Melanin * 0.98, 0.0001));
        const float3 absorbs = lerp(float3(0.419, 0.697, 1.37), float3(0.187, 0.4, 1.05), Redness) * amount;
        // (The map's brightness: a middle grey leaves the colour as it is.)
        const float shade = HasTexture(BaseColorMap) ? dot(map, float3(0.2126, 0.7152, 0.0722)) / 0.214 : 1.0;
        o.baseColor = saturate(exp(-sqrt(absorbs) * 5.88) * BaseColor * shade);
    }
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    o.shine = Shine;
    o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    if (Sideways)
        o.hairDirection = input.tangent.xyz;
    // (What comes through is the hair's colour at full brightness: it has gone through a strand or two, not a whole mass.)
    const float brightest = max(o.baseColor.r, max(o.baseColor.g, o.baseColor.b));
    o.transmission = brightest > 1e-4 ? o.baseColor / sqrt(brightest) * Translucency : float3(0.0, 0.0, 0.0);
    o.emission = Emission * EmissionStrength;
}

// The strands' shape (Surface Cutout).
float Opacity(SurfaceInput input)
{
    return SampleOpacity(BaseColorMap, OpacityMap, input);
}
