// RayEngine - the Eye shader (2026-12-22), on Standard: a whole eyeball from one mesh. The wet, clear cornea
// is Standard's clear coat; behind it the iris lies a few millimetres deep, and the view is bent at the cornea
// on its way to it, so it shifts and swells as you move, as a real one does (a painted-on iris slides about
// like a sticker). The iris is drawn from two colours, or from a picture of one; the pupil opens and closes with
// Pupil Size, the iris's pattern stretching with it.
// The mesh, with Sphere Mapping on (the default): a ball whose texture is wrapped round it as a world map's is,
// the engine's Sphere, say; the iris is round there at any size. Off: an eye model, laid out as they usually are, with
// a round iris in the middle of its texture coordinates (0.5, 0.5); Iris Size is the iris's radius there.
// Part of the engine's read-only library (decision 0004): Copy to Assets to make your own.
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Eye" id "e7e0b1c25d3a4c6f8b9e0a4d7c1f6235" model Standard
// [Property] toggle SphereMapping = true "Sphere Mapping" "On: for a plain sphere, whose texture wraps round it like a world map (the engine's Sphere): the iris is kept round. Off: for an eye model, whose iris is already round in its texture coordinates."
// [Property] color IrisInner = (0.42, 0.24, 0.09) "Iris Inner Color"
// [Property] color IrisOuter = (0.10, 0.20, 0.22) "Iris Outer Color"
// [Property] texture IrisMap "Iris Map" srgb white
// [Property] float IrisSize = 0.15 range(0.02, 0.5) "Iris Size" "The iris's radius in the mesh's texture coordinates, from their middle."
// [Property] float PupilSize = 0.35 range(0.1, 0.85) "Pupil Size"
// [Property] float LimbalRing = 0.7 range(0, 1) "Limbal Ring"
// [Property] float IrisDepth = 0.25 range(0, 0.6) "Iris Depth" "How far behind the cornea the iris lies, as a share of the eye's radius."
// [Property] float Bulge = 0.35 range(0, 1) "Cornea Bulge"
// [Property] float EyeRadius = 12 range(1, 10000) "Eye Radius (mm)" "The eyeball's radius as it stands in the scene: about 12 for a person's. Not used with Sphere Mapping, which fits any size."
// [Property] color ScleraColor = (0.78, 0.74, 0.70) "White Color"
// [Property] texture ScleraMap "White Map" srgb white
// [Property] float Bloodshot = 0.25 range(0, 1) "Bloodshot"
// [Property] float Wetness = 1 range(0, 1) "Wetness"
// [Property] float FilmRoughness = 0.04 range(0, 0.5) "Film Roughness"
// [Property] color Emission = (0, 0, 0) "Iris Glow" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Iris Glow Strength" emission

#define EYE_CORNEA_IOR 1.376   // (the human cornea's)
#define EYE_PI 3.14159265

// The iris's pattern at `along` (0 the pupil's edge to 1 the white's) in direction `dir` round it, for eyes
// without a map: threads running outwards from the pupil, 0 to 1.
float EyeFibres(float2 dir, float along)
{
    const float broad = ValueNoise3D(float3(dir * 9.0, along * 1.7));
    const float fine = ValueNoise3D(float3(dir * 34.0, along * 2.6 + 7.0));
    return saturate(0.5 + (broad - 0.5) * 0.9 + (fine - 0.5) * 1.1);
}

// Thin red threads in the white, thicker towards the corners of the eye, 0 to 1.
float EyeVeins(float2 p)
{
    const float2 bent = p + (float2(ValueNoise(p * 9.0), ValueNoise(p * 9.0 + 31.0)) - 0.5) * 0.12;
    const float ridge = 1.0 - abs(2.0 * FractalNoise(bent * 16.0, 3, 0.0) - 1.0);
    return pow(saturate(ridge), 14.0);
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    // Where on the eye this is, from the iris's middle, in texture coordinates laid out evenly round it.
    float2 p = input.uv - 0.5;
    float2 turned = 0.0;       // Sphere Mapping: how far round (x) and up (y) the ball, in radians
    float fromAxis = 0.0;      // and the angle from the way it looks
    if (SphereMapping)
    {
        turned = float2(p.x * 2.0, -p.y) * EYE_PI;
        const float3 way = float3(cos(turned.y) * sin(turned.x), sin(turned.y), cos(turned.y) * cos(turned.x));
        fromAxis = acos(clamp(way.z, -1.0, 1.0));
        p = float2(way.x, -way.y) * (fromAxis / EYE_PI / max(length(way.xy), 1e-6));
    }
    const float fromCentre = length(p);
    const float r = fromCentre / IrisSize;   // 1 at the iris's edge
    const float iris = 1.0 - smoothstep(0.93, 1.05, r);

    // The white.
    const float corners = smoothstep(1.0, 3.0, r);
    const float veins = Bloodshot > 0.0 ? EyeVeins(p) * Bloodshot * lerp(0.25, 1.0, corners) : 0.0;
    float3 white = ScleraColor * SampleTexture(ScleraMap, input).rgb;
    white *= lerp(float3(1.0, 1.0, 1.0), float3(0.95, 0.72, 0.68), corners * Bloodshot);
    white = lerp(white, float3(0.45, 0.06, 0.05), veins);

    float3 color = white;
    float3 normal = input.normal;
    if (iris > 0.0 && input.tangent.w != 0.0 && input.uvPerMetre > 0.0)
    {
        // The surface's own directions there: along +U, up the picture, and outwards from the iris's middle.
        const float3 along = input.tangent.xyz;
        const float3 up = input.tangent.w * cross(input.normal, along);
        float3 outwards, axis, planeAlong, planeUp;   // (axis: the way the eye looks; the iris's plane across it)
        float perRadius;                               // texture coordinates to the ball's radius
        if (SphereMapping)
        {
            // The ball's shape is known: exact, whatever its size.
            const float2 sines = sin(turned);
            const float2 cosines = cos(turned);
            axis = input.normal * (cosines.y * cosines.x) - along * sines.x - up * (sines.y * cosines.x);
            planeAlong = input.normal * (cosines.y * sines.x) + along * cosines.x - up * (sines.y * sines.x);
            planeUp = input.normal * sines.y + up * cosines.y;
            outwards = (input.normal * cos(fromAxis) - axis) / max(sin(fromAxis), 1e-3);
            perRadius = 1.0 / EYE_PI;
        }
        else
        {
            const float2 dir = fromCentre > 1e-6 ? p / fromCentre : float2(1.0, 0.0);
            outwards = along * dir.x - up * dir.y;
            perRadius = input.uvPerMetre * EyeRadius * 0.001;
            // (The surface's normal, turned back by how far round the ball the point is.)
            const float round = min(fromCentre / perRadius, 1.2);
            axis = normalize(input.normal * cos(round) - outwards * sin(round));
            planeAlong = normalize(along - axis * dot(along, axis));
            planeUp = input.tangent.w * cross(axis, planeAlong);
        }
        // The cornea stands out from the ball: its normal leans outwards, most half way to its edge.
        const float inside = saturate(r);
        normal = normalize(input.normal + outwards * (Bulge * 2.0 * inside * (1.0 - inside * inside)));
        // Into the eye, bent, down to the iris's plane (at the surface at its edge, deepest in the middle).
        const float3 into = refract(input.rayDirection, normal, 1.0 / EYE_CORNEA_IOR);
        const float depth = IrisDepth * (1.0 - inside * inside);
        const float3 across = into * (depth / max(-dot(into, axis), 0.2)) + axis * depth;
        const float2 q = (p + float2(dot(across, planeAlong), -dot(across, planeUp)) * perRadius) / IrisSize;
        const float at = min(length(q), 1.0);
        const float2 round2 = at > 1e-4 ? q / max(length(q), 1e-6) : float2(1.0, 0.0);
        // Between the pupil's edge and the iris's: the pattern stretches as the pupil opens.
        const float share = saturate((at - PupilSize) / (1.0 - PupilSize));
        float3 pattern;
        if (HasTexture(IrisMap))
        {
            // (A picture of an iris filling its square, its pupil about a third of the way out.)
            SurfaceInput picture = input;
            picture.uv = 0.5 + round2 * (0.5 * lerp(0.33, 1.0, share));
            picture.textureLod = input.textureLod + log2(0.5 / IrisSize);
            pattern = SampleTexture(IrisMap, picture).rgb;
        }
        else
        {
            const float fibres = EyeFibres(round2, share);
            pattern = lerp(IrisInner, IrisOuter, smoothstep(0.05, 0.65, share + (fibres - 0.5) * 0.5)) * lerp(0.35, 1.5, fibres);
        }
        pattern *= 1.0 - LimbalRing * smoothstep(0.72, 1.0, at);
        pattern *= smoothstep(PupilSize - 0.03, PupilSize + 0.03, at);   // the pupil: a hole, black
        color = lerp(white, pattern, iris);
        normal = normalize(lerp(input.normal, normal, iris));
    }
    o.baseColor = color;
    o.roughness = 0.6;
    o.specular = 0.0;   // (all of an eye's shine is the wet film's, below)
    o.normal = normal;
    o.coat = Wetness;
    o.coatRoughness = FilmRoughness;
    // The glow, for eyes that light up: the iris's ring (not bent by the cornea: a light's shape is asked without a view).
    o.emission = Emission * (EmissionStrength * iris * smoothstep(PupilSize - 0.03, PupilSize + 0.03, min(r, 1.0)));
}
