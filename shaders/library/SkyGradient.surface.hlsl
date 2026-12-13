// RayEngine - the Gradient sky shader (lights and sky K3): a stylised sky in three colours, from
// the ground through the horizon to straight up, with a soft glow round the sun. It ignores Earth's
// atmosphere: a start for painted, toon or alien skies. Copy to Assets to make your own (a second
// glow for a moon, stars from a texture with SampleTextureLevel, clouds moving with `input.time` and
// `animated` on the [Shader] line). Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Sky Gradient" id "c3abcc4a4aa94c3da05914e5f0e99c92" model Sky
// [Property] color ZenithColor = (0.15, 0.3, 0.75) "Zenith Color" hdr
// [Property] color HorizonColor = (0.8, 0.7, 0.6) "Horizon Color" hdr
// [Property] color GroundColor = (0.25, 0.22, 0.2) "Ground Color" hdr
// [Property] float HorizonSharpness = 4 range(0.5, 32) "Horizon Sharpness"
// [Property] float Brightness = 1 range(0, 100) "Brightness"
// [Property] color SunGlowColor = (1, 0.8, 0.55) "Sun Glow Color" hdr
// [Property] float SunGlow = 1 range(0, 100) "Sun Glow"
// [Property] float SunGlowSize = 10 range(0.5, 90) "Sun Glow Size"

float3 Sky(SkyInput input)
{
    const float up = input.direction.y;
    // Above the horizon: the horizon colour giving way to the zenith's, quicker with more
    // sharpness; below it: to the ground's.
    const float3 sky = up >= 0.0
        ? lerp(HorizonColor, ZenithColor, 1.0 - pow(1.0 - up, HorizonSharpness))
        : lerp(HorizonColor, GroundColor, 1.0 - pow(1.0 + up, HorizonSharpness));
    float3 light = sky * Brightness;
    // The glow: brightest at the sun, half as bright Sun Glow Size degrees away; only with a sun.
    if (any(input.sunColor > 0.0))
    {
        const float away = degrees(acos(clamp(dot(input.direction, input.sunDirection), -1.0, 1.0)));
        light += SunGlowColor * SunGlow * exp2(-away / max(SunGlowSize, 0.01));
    }
    return light;
}
