// RayEngine - the Transparent shader: see-through things that bend the light, on the Transparent
// shading model: glass, water in a glass, ice, clear plastic, gems. Light either reflects (more at
// grazing angles, set by the IOR) or goes through, bent by the IOR and tinted: a solid object
// (a bottle, a block of ice) takes the Color after Color Distance metres inside, so thick parts
// are deeper in colour than thin ones; a Thin one (a window pane made of a single quad) doesn't
// bend the light, and tints it once. Roughness frosts it. A Height Map carves its own textures (pressed or patterned glass;
// what's seen through it isn't moved), for the camera's view: light passing through takes the smooth surface. Emission makes it glow (neon, a bulb). Glass is this shader with its defaults;
// water is IOR 1.33, ice 1.31, diamond 2.42. Part of the engine's read-only library (decision
// 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Transparent" id "fbe6a6799fc343deb7c4cc9b56ef4bf9" model Transparent
// [Property] color Color = (1, 1, 1) "Color"
// [Property] texture ColorMap "Color Map" srgb white
// [Property] float ColorDistance = 0.1 range(0.001, 100) "Color Distance"
// [Property] float IOR = 1.5 range(1, 3) "IOR"
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] float NormalStrength = 1 range(0, 4) "Normal Strength"
// [Property] texture HeightMap "Height Map" white channel
// [Property] float Height = 0.02 range(0, 0.2) "Height"
// [Property] toggle Thin = false "Thin"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    // Light passing through or bouncing off it (not the camera's view: SurfaceInput.cameraRay) skips
    // the Height Map's carving and the Normal Map: it only decides how much light gets through and in
    // what colour, which the fine detail barely changes, and every ray of bounce light crossing a
    // window runs this (2026-12-19, Bistro: most of the glass's any-hit shader's time, and its registers).
    if (input.cameraRay)
        input = Parallax(HeightMap, input, Height);   // (first: every texture below reads the carved surface)
    o.transmission = Color * SampleTexture(ColorMap, input).rgb;
    o.transmissionDistance = ColorDistance;
    o.ior = IOR;
    o.thin = Thin;
    // The ORM map's roughness (green), when there is one: the same packed map as Standard's (the author,
    // 2026-10-15: materials share one workflow); its occlusion and metallic don't apply to glass.
    o.roughness = HasTexture(RoughnessMap) ? SampleChannel(RoughnessMap, input) : Roughness;
    if (input.cameraRay)
        o.normal = SampleNormalStrength(NormalMap, input, NormalStrength);
    o.baseColor = 0.0;
    o.metallic = 0.0;
    // (Only when it glows: the texture and the colour of the temperature are worked out for nothing on
    // the usual glass, which has no Emission.)
    if (any(Emission > 0.0) && EmissionStrength > 0.0)
        o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);   // (neon, a glowing bulb)
}
