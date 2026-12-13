// RayEngine - wind helpers for shaders (Deform D1, docs/plans/deform.md and docs/shaders.md): the
// scene's Wind (the Wind component in the Settings prefab) at a point and moment, so a shader's
// `Lean` (and later `Deform`) is a line or two. As `Parallax`, a helper in the library: copy and
// change it in a shader of your own if you want other wind.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_WIND_HLSLI
#define RAY_WIND_HLSLI

// Smooth noise, 0 to 1, over a plane (value noise with smoothstep between lattice points).
float WindNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = p - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

// The wind at `position` (world space) at `time` (seconds): a level vector, the way it blows, as
// long as it is strong (the Wind's Strength, plus gusts travelling along it, plus turbulence).
// Zero when the scene has no Wind.
float3 WindAt(float3 position, float time)
{
    const WindSettings w = SurfaceWind();
    if (dot(w.direction, w.direction) <= 0.0)
        return 0.0;
    const float3 across = float3(w.direction.z, 0.0, -w.direction.x);
    const float along = dot(position, w.direction);
    const float side = dot(position, across);
    // Gusts: patches of stronger wind, Gust Size across, carried along at Gust Speed.
    const float2 gustPoint = float2(along - time * w.gustSpeed, side * 0.6) / w.gustSize;
    const float gust = smoothstep(0.25, 0.85, WindNoise(gustPoint)) * w.gustStrength;
    // Turbulence: quicker, smaller changes of strength and direction, from a few metres apart.
    const float2 quick = float2(along * 0.45 - time * (w.gustSpeed * 0.5 + 1.5), side * 0.45 + time * 0.7);
    const float strengthWobble = (WindNoise(quick) - 0.5) * 2.0;
    const float sideWobble = (WindNoise(quick + 37.0) - 0.5) * 2.0;
    const float speed = max(w.strength + gust, 0.0) * (1.0 + 0.5 * w.turbulence * strengthWobble);
    return (w.direction + across * (0.35 * w.turbulence * sideWobble)) * speed;
}

// The usual lean for plants: tilts with the wind, less the stiffer it is (0 bends freely, 1 barely),
// `strength` scaling it (how much it leans per unit of wind). The result is what `Lean` returns:
// how far the top moves per metre of height. Strong wind saturates (a plant can't lie down).
float3 LeanWithWind(float3 wind, float strength, float stiffness)
{
    const float3 tilt = wind * (strength * 0.05 / (1.0 + 4.0 * saturate(stiffness)));
    const float amount = length(tilt);
    return amount > 0.0 ? tilt * (0.8 * tanh(amount / 0.8) / amount) : 0.0;
}

// The usual bend for grass and plants in a `Deform`: the vertex moves along `bend` (the
// top's sideways move, in the mesh's space: usually its wind times a strength) by its height's
// share of `height` squared, so the base stays put and the top curves over; the vertex comes down a
// little as it bends (a blade doesn't stretch), and its normal and tangent turn with the slope. The
// top's move saturates at about two thirds of `height` (a blade can't bend past lying over).
void BendByHeight(inout DeformVertex v, float3 bend, float height)
{
    bend.y = 0.0;
    height = max(height, 1e-3);
    const float h = saturate(v.position.y / height);
    const float wanted = length(bend);
    if (wanted <= 0.0 || h <= 0.0)
        return;
    const float limit = 0.65 * height;
    const float amount = limit * tanh(wanted / limit);
    const float3 direction = bend / wanted;
    bend = direction * amount;
    v.position += bend * (h * h);
    v.position.y -= 0.5 * amount * amount * h * h * h / height;   // (about the arc's drop)
    // The slope there (the curve's derivative): the surface tilts by that angle towards `direction`.
    const float slope = 2.0 * amount * h / height;
    const float angle = atan(slope);
    const float3 axis = normalize(cross(float3(0.0, 1.0, 0.0), direction));
    const float s = sin(angle), c = cos(angle);
    v.normal = v.normal * c + cross(axis, v.normal) * s + axis * dot(axis, v.normal) * (1.0 - c);
    v.tangent.xyz = v.tangent.xyz * c + cross(axis, v.tangent.xyz) * s + axis * dot(axis, v.tangent.xyz) * (1.0 - c);
}


// The wind at the foot of the tree a vertex belongs to (its object's origin), now.
float3 TreeWindAtFoot(DeformInput input)
{
    return WindAt(input.origin, input.time);
}

// A tree's sway, for its bark and its leaves alike (the Tree Bark and Tree Leaves shaders): worked
// out from where the vertex is in the tree and from the mesh's own size, with no setting of the
// material's, so every material of one tree moves its vertices exactly alike and nothing comes
// apart where bark meets leaves. The mesh stands upright with its pivot at the foot of the trunk
// (as tree assets usually are). Three motions, added:
//   the trunk bends over from the root with the wind at the tree (more towards the top, the top
//     swinging slowly back and forth in the gusts; taller trees slower);
//   the branches sway on top, more the further out from the trunk and the higher (their own
//     quicker swing, out of step around the crown);
// and the leaves add their flutter (TreeFlutter, Tree Leaves only).
// `sway` scales it all (1 as the engine gives it).
void TreeSway(inout DeformVertex v, DeformInput input, float sway)
{
    // (Measured from the mesh's lowest point when that is below its pivot, so a tree whose pivot
    // isn't quite at its foot still bends from the ground.)
    const float foot = min(input.boundsMin.y, 0.0);
    v.position.y -= foot;
    const float height = max(input.boundsMax.y - foot, 0.5);
    const float crown = max(max(max(abs(input.boundsMin.x), abs(input.boundsMax.x)), max(abs(input.boundsMin.z), abs(input.boundsMax.z))), 0.5);
    const float3 wind = TreeWindAtFoot(input);
    const float strength = length(wind);
    const float3 along = strength > 0.0 ? wind / strength : float3(1.0, 0.0, 0.0);
    const float3 across = float3(along.z, 0.0, -along.x);
    // A tree swings at about the rate a pendulum its height would (a 20 m tree in about 4 s).
    const float rate = 6.2831853 / (1.2 * sqrt(height));
    const float t = input.time * rate + input.phase * 6.2831853;
    const float h = saturate(v.position.y / height);

    // The trunk: leaning with the wind, and swinging about that lean.
    const float lean = 0.008 * strength * height * sway;
    const float swing = 0.35 * lean * sin(t) + 0.15 * lean * sin(t * 2.3 + 1.0);
    float3 bend = along * (lean + swing) + across * (0.25 * lean * sin(t * 0.7 + 2.0));
    BendByHeight(v, bend, height);

    // The branches: out from the trunk and up the tree, their own swing.
    const float outward = saturate(length(v.position.xz) / crown);
    const float reach = outward * outward * (0.3 + 0.7 * h);
    if (reach > 0.0 && strength > 0.0)
    {
        const float around = atan2(v.position.z, v.position.x);   // (branches round the crown out of step)
        const float tb = input.time * rate * 2.7 + around * 1.3 + input.phase * 6.2831853;
        const float amount = 0.015 * strength * crown * reach * sway;
        v.position += (along * (0.6 + 0.4 * sin(tb)) + across * (0.5 * sin(tb * 1.3 + 0.8))) * amount;
        v.position.y += 0.4 * amount * sin(tb * 1.7 + 2.1);
    }
    v.position.y += foot;
}

// Leaves' flutter on top of TreeSway: quick small shakes, more in more wind and out on the branches.
void TreeFlutter(inout DeformVertex v, DeformInput input, float flutter, float speed)
{
    const float foot = min(input.boundsMin.y, 0.0);
    const float height = max(input.boundsMax.y - foot, 0.5);
    const float strength = length(TreeWindAtFoot(input));
    // (Its phase from where the leaf is: a leaf's corners shake together, leaves a hand apart don't.)
    const float seed = v.position.x * 7.0 + v.position.y * 5.3 + v.position.z * 6.1 + input.phase * 6.2831853;
    const float t = input.time * speed;
    const float amount = flutter * 0.02 * (0.3 + 0.7 * saturate((v.position.y - foot) / height)) * (0.4 + 0.4 * strength);
    v.position += float3(sin(t * 9.0 + seed), 0.6 * sin(t * 11.0 + seed * 1.3), cos(t * 7.3 + seed * 1.7)) * amount;
}

#endif // RAY_WIND_HLSLI
