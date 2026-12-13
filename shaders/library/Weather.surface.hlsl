// RayEngine - the Weather surface effect (surface effects, 2026-11-26): rain and snow on everything
// at once. A Surface Effect component's shader runs after every surface's own shader, on what that
// worked out: as Wetness rises surfaces darken and shine and puddles fill on level ground; as Snow
// rises it settles on what faces up. At 0 and 0 it does nothing. Its settings are the component's:
// drag them in the Inspector, or set them from code (SetShaderValue("SurfaceEffect", "Wetness", 0.7f)).
// The engine's own, so a project using it has no shader to compile. Copy to Assets to make your own.
// Part of the engine's read-only library (decision 0004).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Weather" id "93dcf5e2417449c3997ccb2dc26d1176" model SurfaceEffect
// [Property] float Wetness = 0 range(0, 1) "Wetness" "How wet everything is: 0 dry, 1 soaked. Surfaces darken and shine; puddles fill on level ground."
// [Property] float Puddles = 0.4 range(0, 1) "Puddles" "How much of the level ground stands under water once it's soaked."
// [Property] float PuddleSize = 3 range(0.5, 20) "Puddle Size" "Metres across."
// [Property] float Snow = 0 range(0, 1) "Snow" "How much snow lies: it settles on what faces up, and holds on steeper slopes the more there is."
// [Property] color SnowColor = (0.85, 0.87, 0.9) "Snow Color"
void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o)
{
    if (Wetness <= 0.0 && Snow <= 0.0)
        return;   // an ordinary day: nothing to do
    const float up = saturate(input.normal.y);   // 1 on level ground, 0 on a wall

    // Rain: a soaked surface is darker (not metal, which doesn't soak) and no rougher than a wet
    // thing is. Walls take half of what the ground does.
    const float wet = Wetness * lerp(0.5, 1.0, up);
    o.baseColor *= lerp(1.0, 0.55, wet * (1.0 - o.metallic));
    o.roughness = lerp(o.roughness, min(o.roughness, 0.3), wet);

    // Puddles: patches of level ground that fill as it gets wetter. Standing water is flat and
    // smooth enough to mirror (under 0.05).
    const float fill = 1.0 - Puddles * Wetness;
    const float patch = FractalNoise(input.position.xz / PuddleSize, 3, 0.0);
    const float puddle = smoothstep(0.8, 1.0, up) * smoothstep(fill, fill + 0.1, patch);
    o.baseColor *= lerp(1.0, 0.7, puddle);
    o.roughness = lerp(o.roughness, 0.04, puddle);
    o.normal = normalize(lerp(o.normal, input.normal, puddle));

    // Snow: on what faces up (by the surface's own bumps, so it gathers on a rock's ledges first).
    const float snow = smoothstep(1.0 - Snow, 1.25 - Snow, saturate(o.normal.y));
    o.baseColor = lerp(o.baseColor, SnowColor, snow);
    o.roughness = lerp(o.roughness, 0.85, snow);
    o.metallic *= 1.0 - snow;
    o.normal = normalize(lerp(o.normal, input.normal, snow * 0.7));
}
