// RayEngine - the Atmosphere sky shader (lights and sky K3): Earth's sky for the sun. `atmosphere`
// on the [Shader] line asks the engine for its Earth air, made from this material's Haze and Ground
// Color (2026-10-15: on the material, not the Sky component, so the component's settings apply
// whatever the sky); the Directional Light's Sun Through Air goes through the same air. A new
// project's M_Sky_Atmosphere uses it. Copy to Assets to start a sky of your own that keeps Earth's:
// tint it, change its stars, or blend in a painted horizon. Its stars (2026-11-26) are its SkyDetail
// function: worked out for each ray that reaches the sky, as the sky's map is too coarse for them.
// Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Sky Atmosphere" id "50552da7df9f439fa69432487c9661d1" model Sky atmosphere detail
// [Property] float Haze = 1 range(0, 20) "Haze"
// [Property] color GroundColor = (0.3, 0.3, 0.3) "Ground Color"
// [Property] color Tint = (1, 1, 1) "Tint"
// [Section] "Stars" closed
// [Property] float Stars = 0 range(0, 1) "Stars" "How many stars: 0 none (and they cost nothing), 1 a sky full of them. They show only where the sky is dark, fade out towards the horizon, and are hidden by clouds. Seen directly and in mirrors and still water; they never light the scene." detail
// [Property] float StarBrightness = 0.05 range(0, 5) "Star Brightness" "How bright the brightest are, on the same scale as the sky's own light. They fade out as the sky behind them gets as bright as they are, so they go at dawn by themselves." detail
// [Property] float StarSize = 1 range(0.5, 4) "Star Size" "How big they're drawn. Never smaller than a pixel of the picture as it's rendered (smaller would flicker), so at a low rendering resolution they are wider and softer." detail
// [Property] float StarTwinkle = 0.3 range(0, 1) "Star Twinkle" "How much each flickers, more towards the horizon." detail
// [Property] float StarRotation = 0 range(0, 360) "Star Rotation" "Turns the whole sky of stars about a tilted axis, in degrees: game code sets it from the time of day to wheel them through the night (the day and night recipe does)." detail

// (Haze and GroundColor are read by the engine to make the air; the shader is given the result.)
float3 Sky(SkyInput input)
{
    return input.atmosphere * Tint;
}

// The stars: for each ray that reaches the sky (`detail` on the [Shader] line), not part of the sky's
// map, which is too coarse for them. The sky is cut into squares, six faces of a cube round the
// viewer; a square has a star or not, somewhere inside it, by a random number that stays put.
float3 SkyDetail(SkyInput input)
{
    if (Stars <= 0.0 || StarBrightness <= 0.0 || input.direction.y <= 0.0)
        return 0.0;
    // Gone where the sky behind is as bright as they are (day, dusk near the sun), and into the
    // thick air at the horizon.
    const float skyBrightness = dot(input.atmosphere, float3(0.2126, 0.7152, 0.0722));
    const float shown = saturate(1.0 - skyBrightness / (0.5 * StarBrightness)) * smoothstep(0.0, 0.2, input.direction.y);
    if (shown <= 0.0)
        return 0.0;
    // Turned about the sky's pole (tilted 50 degrees from straight up, towards +Z).
    const float3 pole = float3(0.0, 0.6428, 0.7660);
    const float angle = radians(StarRotation);
    const float3 d = input.direction;
    const float3 dir = d * cos(angle) + cross(pole, d) * sin(angle) + pole * dot(pole, d) * (1.0 - cos(angle));
    // Its square: the cube face it points through, 32 squares a side.
    const float3 a = abs(dir);
    float2 uv;
    int face;
    if (a.x >= a.y && a.x >= a.z)
    {
        uv = dir.yz / a.x;
        face = dir.x > 0.0 ? 0 : 1;
    }
    else if (a.y >= a.z)
    {
        uv = dir.xz / a.y;
        face = dir.y > 0.0 ? 2 : 3;
    }
    else
    {
        uv = dir.xy / a.z;
        face = dir.z > 0.0 ? 4 : 5;
    }
    const float squares = 32.0;
    const float2 at = (uv * 0.5 + 0.5) * squares;
    const int2 cell = int2(floor(at));
    const int2 key = cell + int2(face * 977, face * 131);
    const float2 chance = NoiseHash22(key);
    if (chance.x >= Stars * 0.6)
        return 0.0;
    // Where in its square (kept off the edges, so it is whole inside it), and how far this ray is from it.
    const float2 place = 0.3 + 0.4 * NoiseHash22(key + int2(5791, 3203));
    const float2 starUv = ((float2(cell) + place) / squares) * 2.0 - 1.0;
    const float3 toStar = face < 2 ? float3(dir.x > 0.0 ? 1.0 : -1.0, starUv.x, starUv.y)
        : face < 4 ? float3(starUv.x, dir.y > 0.0 ? 1.0 : -1.0, starUv.y)
                   : float3(starUv.x, starUv.y, dir.z > 0.0 ? 1.0 : -1.0);
    const float away = length(dir - normalize(toStar));   // (the angle between them, radians: they are close)
    // Its size: never under a pixel (it would flicker), dimmer in part when widened so a low rendering
    // resolution doesn't make the sky brighter; never so wide it leaves its square.
    const float size = 0.0007 * StarSize;
    const float drawn = min(max(size, 0.75 * input.pixelAngle), 0.004);
    const float near = saturate(1.0 - (away * away) / (4.0 * drawn * drawn));   // (gone by twice its size: inside its square)
    if (near <= 0.0)
        return 0.0;
    const float spot = near * near * near;
    // A few bright, most faint; a little colour, bluish to warm; each flickering in its own time.
    const float bright = 0.06 + 0.94 * pow(chance.y, 6.0);
    const float warmth = NoiseHash21(key + int2(211, 7919));
    const float3 colour = lerp(float3(0.75, 0.85, 1.0), float3(1.0, 0.88, 0.72), warmth);
    const float flicker = 1.0 - StarTwinkle * (1.0 - 0.6 * input.direction.y)
        * (0.5 + 0.5 * sin(input.time * (3.0 + 5.0 * warmth) + chance.y * 40.0));
    return colour * (StarBrightness * bright * spot * (size / drawn) * flicker * shown);
}
