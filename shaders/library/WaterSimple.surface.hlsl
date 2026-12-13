// RayEngine - the Water Simple shader (water plan W1, docs/plans/water.md; named Water until 2026-10-21,
// when the simulated one took the name, decision 0014; its file Water.surface.hlsl until 2026-10-22): ponds, lakes and seas, on the
// Transparent shading model. The surface reflects the sky and the shore (more at grazing angles)
// and bends what's seen through it; light fades with the distance it travels in the water, to
// Water Color after Clarity metres, so the bottom shows through the shallows and deep water goes
// dark in its colour. Waves move the surface for real (Gerstner waves, so shadows and reflections
// ride on them) and shade it from their own formula (so a flat mesh far away shows them too), and
// small ripples play over them in the shading only. Its material wants Per
// Instance on (a new project's M_Water has it), so tiles side by side meet without a seam. Part of
// the engine's read-only library (decision 0004): Copy to Assets to make your own. Its defaults are
// the author's (2026-10-16): calm water, a gentle slow swell and faint ripples.
// Foam (W2): on the steepest crests (Crest Foam) and along shores (Shore Foam, metres of water),
// in Foam Size blotches.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Water Simple" id "189144b505254b0fba61ac525ba7f238" model Transparent deform
// [Property] color WaterColor = (0.16, 0.5, 0.45) "Water Color"
// [Property] float Clarity = 2 range(0.05, 50) "Clarity"
// [Property] float IOR = 1.33 range(1, 2) "IOR"
// [Property] float Roughness = 0 range(0, 1) "Roughness"
// [Property] float WaveHeight = 0.05 range(0, 4) "Wave Height"
// [Property] float WaveLength = 5 range(0.5, 200) "Wave Length"
// [Property] float WaveDirection = 0 range(0, 360) "Direction"
// [Property] float Choppiness = 0.5 range(0, 1) "Choppiness"
// [Property] float WaveSpeed = 0.2 range(0, 4) "Speed"
// [Property] float Ripples = 0.1 range(0, 2) "Ripples"
// [Property] float RippleSize = 1 range(0.05, 4) "Ripple Size"
// [Property] float RippleSpeed = 0.2 range(0, 4) "Ripple Speed"
// [Property] float CrestFoam = 0.6 range(0, 1) "Crest Foam"
// [Property] float ShoreFoam = 0.08 range(0, 4) "Shore Foam"
// [Property] float FoamSize = 0.4 range(0.05, 10) "Foam Size"
// [Property] color FoamColor = (0.78, 0.8, 0.8) "Foam Color"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.transmission = WaterColor;
    o.transmissionDistance = Clarity;
    o.ior = IOR;
    o.thin = false;   // (a body of water: what's below is inside it)
    o.roughness = Roughness;
    o.baseColor = 0.0;
    o.metallic = 0.0;
    o.emission = Emission * EmissionStrength * TemperatureColour(EmissionTemperature);   // (glowing water: a lit pool, bioluminescence)
    // Light passing through or bouncing off it (not the camera's view: SurfaceInput.cameraRay)
    // takes the moved mesh's own normal (the waves at its vertices) without the ripples: it only
    // decides how much light gets through, which the fine detail barely changes.
    if (!input.cameraRay)
        return;
    // The waves' own normal, from the same waves the vertices move by (water W3): smooth however
    // coarse the mesh, and the same waves in the shading on the Ocean's flat far water. Worked out
    // at the point's rest place: the waves slide points towards their crests, so two steps back
    // from where the surface is find where it came from (else short waves come out of phase).
    float3 offset, waves;
    float2 rest = input.position.xz;
    for (int step = 0; step < 2; ++step)
    {
        GerstnerWaves(rest, input.time, WaveHeight, WaveLength, WaveDirection, Choppiness, WaveSpeed, offset, waves);
        rest = input.position.xz - offset.xz;
    }
    GerstnerWaves(rest, input.time, WaveHeight, WaveLength, WaveDirection, Choppiness, WaveSpeed, offset, waves);
    const float3 surface = input.normal.y >= 0.0 ? waves : -waves;   // (seen from below: facing down)
    o.normal = RippledNormal(surface, RippleSlope(input.position.xz, input.time, RippleSize, RippleSpeed), Ripples);

    // Foam (water W2): on the crests, where the waves squeeze the surface together (choppy, high
    // waves; Crest Foam 0 for none, 1 for the most), broken up into blotches; and along the shore,
    // where the water is shallower than Shore Foam metres (0: none), thinning out into blotches
    // towards that depth (the engine finds how deep it is: SurfaceOutput.coverShore).
    const float pattern = FoamPattern(input.position.xz, input.time, FoamSize);
    const float fold = GerstnerFold(rest, input.time, WaveHeight, WaveLength, WaveDirection, Choppiness, WaveSpeed);
    // (Only on steep waves: the squeeze alone is the same for a ripple as for a storm swell.)
    const float steepness = 3.14159 * WaveHeight / max(WaveLength, 0.1);
    const float crest = saturate((CrestFoam - fold) * 4.0) * saturate((steepness - 0.06) / 0.1) * saturate(1.6 - 2.0 * pattern);
    o.cover = CrestFoam > 0.0 ? crest : 0.0;
    o.coverColor = FoamColor;
    // The shore's foam washes in and out a little (a slow swell along the beach), in lacy lines
    // and blotches, densest at the water's edge.
    const float wash = 1.0 + 0.35 * sin(input.time * 0.7 + pattern * 6.0);
    o.coverShore = ShoreFoam * wash;
    const float lace = FoamLace(input.position.xz, input.time, FoamSize);
    o.coverBreakup = saturate(0.55 * pattern + 0.6 * lace);
}

// The waves, worked out where each vertex really is in the world, so neighbouring tiles agree.
void Deform(inout DeformVertex v, DeformInput input)
{
    float3 offset, normal;
    GerstnerWaves(input.worldPosition.xz, input.time, WaveHeight, WaveLength, WaveDirection, Choppiness, WaveSpeed, offset, normal);
    MoveInWorld(v, input, offset, normal);
}
