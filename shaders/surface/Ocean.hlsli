// RayEngine - the simulated ocean for water shaders (Water Realistic, R1; docs/shaders.md, "The
// simulated ocean"): a shader with `simulated` on its [Shader] line reads the waves the engine
// simulates (render/OceanPass, from the Water's Swell and wind settings) here: how a point of the
// still water moves (up and sideways), and the surface's normal and fold there, summed over the
// cascades, each read at the detail a pixel (or a vertex's spacing) can hold. Every pass that shades
// surfaces has it (the engine's block, t17, says where the textures are).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_OCEAN_HLSLI
#define RAY_OCEAN_HLSLI

#include "water/OceanSpectrum.h"
#include "water/Foam.h"
#include "water/ShoreWaves.hlsli"
#include "water/Swash.h"
#include "water/Caustics.h"
#include "water/Ripples.h"

// Metres a pixel covers at a surface (the ray's footprint, from SurfaceInput's texture level and
// texture coordinates per metre); 0 when the mesh has no texture coordinates to tell.
float SurfaceFootprint(SurfaceInput input)
{
    return input.uvPerMetre > 0.0 ? exp2(input.textureLod) / input.uvPerMetre : 0.0;
}

// Measurements only (water R7, View > Debug > Measurements): parts of the sea the camera's pass leaves
// out, to time each (LIGHTING_TEST_WATER_*). 0 everywhere else, so nothing a shader sees changes.
#define OCEAN_SKIP_SHORE 1u   // no shore map: no shore waves, swash or curl (nor the caustics' depths)
#define OCEAN_SKIP_FOAM 2u    // no living foam
#define OCEAN_SKIP_WAVES 4u   // the waves' normal flat (OceanSurfaceCurl)
#define OCEAN_SHOW_FOAM 8u    // a view: the foam's cover green, the whitewater roll red (the Water shader)
#define OCEAN_SKIP_ANISO 16u  // the camera's waves read evenly (LIGHTING_TEST2_WATER_EVEN: as before 2026-11-13)
#define OCEAN_SMOOTH_2 32u    // a diagnostic: the waves read over twice the footprint (OceanFootprintTestScale)
#define OCEAN_SMOOTH_4 64u    // ... four times (both: eight)
#define OCEAN_HARD_EDGE 128u  // the swash's sheet keeps water's look to its edge (LIGHTING_TEST2_WATER_HARD_EDGE: as before 2026-11-24)
// (Bits 8 to 15: the camera's output pixels per rendered pixel, down the screen, times 32: OceanRenderScale.)
static uint s_OceanSkip = 0u;
// The pixel's footprint on the still water as two axes (metres, x and z): along the view (xy) and
// across it (zw). Set by the Water shader for the camera's view while it reads the waves; zero: read
// evenly by `footprint` (OceanRead).
static float4 s_OceanFootprintAxes = 0.0;

// A diagnostic's widening of the footprint the sea's waves are read at (1 normally): View > Debug >
// Measurements > Water Ripples Smoothed x2, x4.
float OceanFootprintTestScale()
{
    // (The "f"s matter: two choices between plain numbers, multiplied, are worked out in 64 bits, which a Mac's GPU can't do.)
    return ((s_OceanSkip & OCEAN_SMOOTH_2) != 0u ? 2.0f : 1.0f) * ((s_OceanSkip & OCEAN_SMOOTH_4) != 0u ? 4.0f : 1.0f);
}

// How many of the output's pixels a rendered pixel covers down the screen, for the camera's view (2 at
// the Performance resolution; 1 at Native, and for every other ray). SurfaceInput's texture level is
// chosen for the output's pixels, as DLSS asks for textures: finer than the rendered pixels hold, for
// it to build up over frames. The sea's ripples it can't build up while the camera rises or falls
// (OceanFootprintAxes), so along the view they're read by the rendered pixel.
float OceanRenderScale()
{
    const uint code = (s_OceanSkip >> 8) & 255u;
    return code != 0u ? float(code) / 32.0 : 1.0;
}

// How much of a pixel's footprint the sea's waves are averaged over (the Water's Wave Detail): 1 at
// Wave Detail 0 (only what a pixel can hold: no shimmer), 0 at 1 (every wave at every distance, each
// pixel a real facet, as the reference renderer and Water Simple see the sea; the frames add up the
// sun's flashes into its glitter path). What isn't drawn goes into the averaged glitter
// (OceanUnseenSlopes); the capillary ripples always do.
float OceanDetailScale()
{
    const int table = asint(t_SurfaceProperties.Load(240));
    if (table < 0)
        return 1.0;
    return saturate(1.0 - t_BindlessTextures[uint(table)].Load(int3(OCEAN_LOG2_N + 1, 0, 0)).y);
}

// Whether the sun's glitter shows as separate sparks near the camera (the Water's Glints, water R8e:
// water/Glitter.h's GlintRatio), or the smooth average everywhere.
bool OceanGlints()
{
    const int table = asint(t_SurfaceProperties.Load(240));
    if (table < 0)
        return false;
    return t_BindlessTextures[uint(table)].Load(int3(OCEAN_LOG2_N + 1, 0, 0)).z > 0.5;
}

// The footprint (metres) to read the sea's waves at for a pixel: between how wide the pixel is across
// the view and how long it is along it at a grazing angle (their geometric mean). SurfaceFootprint
// takes the longer, which far off smoothed away even the crests running across the view that the
// eye still sees, leaving a pale, flat mirror (water R7). What the footprint leaves out still tilts
// the light: OceanUnseenSlopes.
float OceanFootprint(SurfaceInput input)
{
    return SurfaceFootprint(input) * sqrt(max(abs(dot(input.rayDirection, input.geometryNormal)), 1e-3)) * OceanDetailScale()
        * OceanFootprintTestScale();
}

// The pixel's footprint on the still water as two axes (s_OceanFootprintAxes), for the camera's view.
// Along the view: the rendered pixel's whole length (SurfaceFootprint, the longer way, times
// OceanRenderScale), whatever the Wave Detail. Across it: as wide as the pixel, times OceanDetailScale.
// Looking across water a pixel covers a long, thin sliver, so the ripples are squeezed together down
// the screen; read by one size in between (OceanFootprint), at the output's detail and Wave Detail's
// share of it, they were up to eight times finer down the screen than the rendered pixels hold. Still,
// or moving sideways (along the crests), DLSS-RR builds that up over frames; rising or falling cuts
// across them, each frame another set, and a band of raw aliasing swam on the sea a little way out
// (2026-11-13: "these patterns swim and dance on the screen"; gone only with the even read
// smoothed 8 times over). The crests running across the view keep their detail, Wave Detail's with
// them. Zero looking straight down (no long way) or with LIGHTING_TEST2_WATER_EVEN: the even read.
float4 OceanFootprintAxes(SurfaceInput input)
{
    if ((s_OceanSkip & OCEAN_SKIP_ANISO) != 0u)
        return 0.0;
    const float2 flat = input.rayDirection.xz;
    if (dot(flat, flat) < 1e-6)
        return 0.0;
    const float2 along = normalize(flat);
    const float longest = SurfaceFootprint(input) * OceanFootprintTestScale();
    const float cosine = max(abs(dot(input.rayDirection, input.geometryNormal)), 1e-3);
    return float4(along * (longest * OceanRenderScale()), float2(-along.y, along.x) * (longest * cosine * OceanDetailScale()));
}

// Whether the engine simulates an ocean now (a Water on a `simulated` shader is in the scene).
bool OceanOn()
{
    return t_SurfaceProperties.Load(80) != 0u;
}

// The texture of cascade `c`: 0 this frame's displacement, 1 its slopes, 2 last frame's displacement.
int OceanTexture(uint which, uint c)
{
    return asint(t_SurfaceProperties.Load(84 + 12 * which + 4 * c));
}

// Waves feeling the bottom (R4a, water/ShoreWaves.hlsli): the swell's parameters and the shore map
// at the still water's point `position` (not known where the engine keeps no map).
ShoreParameters OceanShoreParameters()
{
    ShoreParameters p;
    p.origin = asfloat(uint2(t_SurfaceProperties.Load(168), t_SurfaceProperties.Load(172)));
    p.omega = asfloat(t_SurfaceProperties.Load(176));
    p.amplitude = asfloat(t_SurfaceProperties.Load(180));
    p.swellWay = asfloat(uint2(t_SurfaceProperties.Load(184), t_SurfaceProperties.Load(188)));
    return p;
}

// The shore map's texels round `uv`, blended smoothly (a cubic B-spline over the nearest 4 x 4, as four
// reads the sampler blends: the weights of each pair folded into where between them it reads). No
// kinks where one texel's square meets the next, which blending in straight lines leaves.
float4 OceanShoreSmoothRead(uint texture, float2 uv)
{
    const float2 size = float(SHORE_N);
    const float2 at = uv * size - 0.5;
    const float2 base = floor(at);
    const float2 f = at - base;
    float2 g0, g1, t0, t1;
    ShoreSmoothBlend(f.x, g0.x, t0.x, g1.x, t1.x);   // (water/Shore.h: each axis's two reads)
    ShoreSmoothBlend(f.y, g0.y, t0.y, g1.y, t1.y);
    // (Clamped half a texel in, as the plain read: the sampler wraps.)
    const float2 edge = 0.5 / size;
    const float2 p0 = clamp((base - 0.5 + t0) / size, edge, 1.0 - edge);
    const float2 p1 = clamp((base + 1.5 + t1) / size, edge, 1.0 - edge);
    Texture2D map = t_BindlessTextures[texture];
    return g0.y * (g0.x * map.SampleLevel(s_MaterialSampler, float2(p0.x, p0.y), 0) + g1.x * map.SampleLevel(s_MaterialSampler, float2(p1.x, p0.y), 0))
        + g1.y * (g0.x * map.SampleLevel(s_MaterialSampler, float2(p0.x, p1.y), 0) + g1.x * map.SampleLevel(s_MaterialSampler, float2(p1.x, p1.y), 0));
}

// The shore map at `position`. `smooth`: its texels blended smoothly (OceanShoreSmoothRead), not in
// straight lines.
ShoreHere OceanShoreRead(float2 position, ShoreParameters p, bool smooth)
{
    const int word = asint(t_SurfaceProperties.Load(160));
    const int texture = word >= 0 ? (word & ~SHORE_TEXTURE_PLAIN) : word;
    const float2 uv = (position - p.origin) / SHORE_AREA;
    const bool inside = texture >= 0 && all(uv >= 0.0) && all(uv <= 1.0) && (s_OceanSkip & OCEAN_SKIP_SHORE) == 0u;
    // (Clamped half a texel in: the sampler wraps, and the map's far edge isn't its near one's.)
    const float2 edge = 0.5 / float(SHORE_N);
    float4 texel = 0.0;
    if (inside && smooth && (word & SHORE_TEXTURE_PLAIN) == 0)
        texel = OceanShoreSmoothRead(uint(texture), uv);
    else if (inside)
        texel = t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, clamp(uv, edge, 1.0 - edge), 0);
    ShoreHere s = ShoreFromSample(texel, inside);
    // Fading out over the map's last SHORE_EDGE metres, back to the open sea's waves, rather than
    // stopping at its edge (where the water is still shallow there, the cut showed).
    const float2 inward = min(uv, 1.0 - uv) * SHORE_AREA;
    s.weight *= saturate(min(inward.x, inward.y) / SHORE_EDGE);
    s.shore = s.weight > 0.0;
    return s;
}

// The shore map at `position`, its texels blended in straight lines: for everything but the shore's
// waves themselves (the swash's handover, the surf's share, wakes, the caustics' depths).
ShoreHere OceanShoreAt(float2 position, ShoreParameters p)
{
    return OceanShoreRead(position, p, false);
}

// The shore map at `position` for the shore's waves (where their crests are, how high, which way they
// run): blended smoothly. Its texels are 50 cm; blended in straight lines, a crest could only bend
// at a texel's edge, and near the shore, where crests are drawn sharp, every bend showed: crests in
// straight pieces with kinks between them, slabs of water lifted at the waterline, both staying put
// while the waves went through them (2026-11-26: "Pixellation/triangullation in water waves";
// "weird light patches come and go on the shore, and the geometry is glitchy and changes suddenly";
// both gone with Shore Waves off). Four reads for one. Tests > Shore Map Blended Plainly: as before.
ShoreHere OceanShoreWavesAt(float2 position, ShoreParameters p)
{
    return OceanShoreRead(position, p, true);
}

// The swash (R4b, water/Swash.h): the shallow water the engine simulates over the beach round the
// camera, at the still water's point `position`. `weight` (0 to 1): how much it decides the water
// there rather than the waves (Swash.h's SwashShare: none above the handover, past where the waves'
// breaking lips have fallen; all of it below the band; fading out towards the edges of its grid); `surface`: the water's height from its level (on dry
// sand, a little under the sand); `depth`: metres of water; `flow`: metres a second (x, z).
struct SwashHere
{
    float weight;
    float surface;
    float depth;
    float2 flow;
};

// How deep the still water is (metres) where the swell first breaks as it comes in to a shore,
// worked out by the engine from Swell Height and Swell Length; 0 when Surf is off (no swash, no
// curling lips) or there's no swell.
float OceanBreakingDepth()
{
    return asfloat(t_SurfaceProperties.Load(196));
}

// The shore map at `position` as the swash is handed it, where `waves` is what the shore's waves read
// there: the plain blend, as it has always had (only with Surf on: without it there's no swash, and
// the read is saved).
ShoreHere OceanShoreForSwash(float2 position, ShoreParameters p, ShoreHere waves)
{
    if (!(OceanBreakingDepth() > 0.0))
        return waves;
    return OceanShoreAt(position, p);
}

float2 OceanSwashOrigin()
{
    return asfloat(uint2(t_SurfaceProperties.Load(200), t_SurfaceProperties.Load(204)));
}

float4 OceanSwashSample(int texture, float2 uv)
{
    // (Clamped half a cell in: the sampler wraps, and the grid's far edge isn't its near one's.)
    const float2 edge = 0.5 / float(SWASH_N);
    return t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, clamp(uv, edge, 1.0 - edge), 0);
}

SwashHere OceanSwashAt(float2 position, ShoreHere shore)
{
    SwashHere w;
    w.weight = 0.0;
    w.surface = 0.0;
    w.depth = 0.0;
    w.flow = 0.0;
    const int texture = asint(t_SurfaceProperties.Load(192));
    if (texture < 0 || !shore.known)
        return w;
    const float2 uv = (position - OceanSwashOrigin()) / SWASH_AREA;
    const float2 edge = min(uv, 1.0 - uv) * (SWASH_AREA / 4.0);   // (fading out over its last 4 m)
    w.weight = saturate(min(edge.x, edge.y)) * SwashShare(shore.depth, OceanBreakingDepth());
    if (w.weight <= 0.0)
        return w;
    const float4 texel = OceanSwashSample(texture, uv);
    w.surface = texel.r;
    w.depth = texel.g;
    w.flow = texel.ba;
    return w;
}

// The thin water running up a beach (Surf), near its edge, at the still water's point `position`: x
// its depth (metres), y how much it decides the water there (0 to 1). y is 0 wherever that water
// is `reach` metres deep or more (not fading out: OceanEdgeReach), and where there is none. The Water
// shader fades its surface out by it.
float2 OceanThinEdge(float2 position, float reach)
{
    if (!(OceanBreakingDepth() > 0.0) || (s_OceanSkip & OCEAN_HARD_EDGE) != 0u)
        return 0.0;
    const SwashHere swash = OceanSwashAt(position, OceanShoreAt(position, OceanShoreParameters()));
    if (swash.weight <= 0.0 || swash.depth >= reach)
        return 0.0;
    return float2(swash.depth, swash.weight);
}

// The depth (metres) from which the thin water has all of water's look, for a fade `softness` metres
// of depth long broken up by `breakup` (0 to 1): OceanThinEdge's `reach`.
float OceanEdgeReach(float softness, float breakup)
{
    return SwashFilmReach(softness, breakup);
}

// How much of water's look the surface keeps at an OceanThinEdge (0: none, clear as air; 1: all): none
// where the water is under 2.5 cm deep, rising to all of it over `softness` metres more of depth.
// `pattern` (0 to 1) with `breakup` (0 to 1) makes the fade start deeper where the pattern is high (by
// up to `softness`), so the edge isn't one even line along the beach. Use it between air's index of
// refraction (1) and the water's: `o.ior = lerp(1.0, IOR, OceanEdgeFilm(edge, pattern, softness, breakup))`.
float OceanEdgeFilm(float2 thinEdge, float pattern, float softness, float breakup)
{
    return lerp(1.0, SwashFilm(thinEdge.x, pattern, softness, breakup), saturate(thinEdge.y));
}

// How wet a solid surface is at `position` (0 dry to 1 soaked; decision 0015): within the swash's
// square, the sand its water has covered, drying over about twenty seconds after it left; beyond it
// (blending over the square's last 4 m), the damp strip along every waterline the shore map knows
// (SwashDampBand, from the surface's own height above the water: damp at the waterline, dry by the
// height the waves run up to). Only near the water's level: a branch over wet sand stays dry. 0 where
// there's no swash or the Water's Wet Sand is off. The engine darkens and glosses solid surfaces by
// it (surface/Wet.h), after their shaders.
float OceanWetness(float3 position)
{
    const int texture = asint(t_SurfaceProperties.Load(244));
    if (texture < 0)
        return 0.0;
    const ShoreParameters shore = OceanShoreParameters();
    const float depth = asfloat(t_SurfaceProperties.Load(164)) - position.y;   // (under the still water's level; negative above it)
    const float top = SWASH_DAMP_REACH * max(shore.amplitude, 0.0) + 0.1;     // (about as high as the waves run up)
    const float near = 1.0 - smoothstep(top, top + 0.3, -depth);
    if (!(near > 0.0))
        return 0.0;
    const float2 uv = (position.xz - OceanSwashOrigin()) / SWASH_AREA;
    float inside = 0.0;
    float swash = 0.0;
    if (all(uv > 0.0) && all(uv < 1.0))
    {
        const float2 edge = min(uv, 1.0 - uv) * (SWASH_AREA / 4.0);
        inside = saturate(min(edge.x, edge.y));
        swash = OceanSwashSample(texture, uv).r;
    }
    float damp = 0.0;
    if (inside < 1.0 && OceanShoreAt(position.xz, shore).known)
        damp = SwashDampBand(depth, shore.amplitude);
    return near * lerp(damp, swash, inside);
}

// The slope of the swash's surface at `position` (x, z), for its normal.
float2 OceanSwashSlope(float2 position)
{
    const int texture = asint(t_SurfaceProperties.Load(192));
    const float2 uv = (position - OceanSwashOrigin()) / SWASH_AREA;
    const float2 step = float2(1.0 / float(SWASH_N), 0.0);
    const float dx = OceanSwashSample(texture, uv + step.xy).r - OceanSwashSample(texture, uv - step.xy).r;
    const float dz = OceanSwashSample(texture, uv + step.yx).r - OceanSwashSample(texture, uv - step.yx).r;
    return float2(dx, dz) / (2.0 * SWASH_CELL);
}

// How much of the short waves (the 64 m and 8 m cascades) stays where the swash decides the water:
// none on dry sand, all once it's 30 cm deep (the chop on the thin sheet).
float OceanSwashChop(SwashHere swash, float wet)
{
    return lerp(wet, saturate(swash.depth / 0.3), swash.weight);
}

// How much of the foam at the still water's point `position` is the surf's (0 to 1): all of it where
// the still water is shallower than about three quarters of the swell's height (where its waves
// break and run up the beach, and on the beach itself), none deeper than about one and a half
// times it (at least 50 cm); 0 where the engine keeps no shore map. For the Water shader's Surf
// Foam Size.
float OceanSurfShare(float2 position)
{
    if (!OceanOn())
        return 0.0;
    const ShoreParameters shore = OceanShoreParameters();
    const ShoreHere here = OceanShoreAt(position, shore);
    if (!here.known)
        return 0.0;
    const float surfDepth = max(6.0 * shore.amplitude, 0.5);   // (amplitude: half the swell's height)
    return saturate((surfDepth - here.depth) / (0.5 * surfDepth));
}

float4 OceanRead(int texture, float2 position, uint c, float footprint)
{
    if (texture < 0)
        return 0.0;
    const float size = OceanCascadeSize(int(c));
    const float texel = size / float(OCEAN_N);
    if (any(s_OceanFootprintAxes != 0.0))
    {
        // The pixel's own footprint: smoothed along the view by its length, across it by its width
        // (the texture unit's anisotropic filtering, up to 16 to 1: OceanFootprintAxes). The level it
        // reads: the width, or the length over 16 where the footprint is thinner than that.
        const float along = length(s_OceanFootprintAxes.xy), across = length(s_OceanFootprintAxes.zw);
        const float anisoLevel = log2(max(max(across, along / 16.0) / texel, 1.0));
        if (anisoLevel >= float(OCEAN_LOG2_N))
            return 0.0;
        return t_BindlessTextures[uint(texture)].SampleGrad(s_MaterialSampler, position / size + 0.5 / float(OCEAN_N),
            s_OceanFootprintAxes.xy / size, s_OceanFootprintAxes.zw / size);
    }
    const float level = log2(max(footprint / texel, 1.0));
    if (level >= float(OCEAN_LOG2_N))
        return 0.0;   // (waves far smaller than the footprint: their average, flat)
    // (Texel i holds the point i texels along: its centre is half a texel on.)
    return t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, position / size + 0.5 / float(OCEAN_N), level);
}

// Where the Ocean's rings are centred (x, z); x 1e30 or more: no rings.
float2 OceanRingCentre()
{
    return asfloat(uint2(t_SurfaceProperties.Load(120), t_SurfaceProperties.Load(124)));
}

// The rings' detail the tiles were made at (OceanRingQuads: OCEAN_DETAIL_HIGH, MEDIUM or LOW).
uint OceanRingDetail()
{
    return (t_SurfaceProperties.Load(80) >> 8) & 3u;
}

// The detail the Ocean's vertices take at `distance` metres from the rings' centre (the bigger of x
// and z): about twice their spacing, smoothly, so tiles of two rings agree where they meet; the near
// rings' (a tile 80 squares across) out to 64 m, then growing to the far water's (16 squares).
// Coarser rings (OceanRingDetail not High): twice a ring's spacing at its inner edge growing to
// twice the next one's at its outer edge (the same number from both sides of an edge).
float OceanRingFootprint(float distance)
{
    const uint detail = OceanRingDetail();
    if (detail != OCEAN_DETAIL_HIGH)
    {
        const float nearEdge = OCEAN_RING_TILE * exp2(float(OCEAN_RING_LEVELS));   // (128 m)
        if (distance >= nearEdge)
            return distance * 4.0 / (OCEAN_FAR_QUADS * 2.0);
        const float firstEdge = 2.0 * OCEAN_RING_TILE;   // (ring 0's outer edge, 16 m)
        const int level = distance < firstEdge ? 0 : min(int(floor(log2(distance / firstEdge))) + 1, OCEAN_RING_LEVELS - 1);
        const float inner = level == 0 ? 0.5 * firstEdge : firstEdge * exp2(float(level - 1));
        const float outer = 2.0 * inner;
        const float here = 2.0 * OCEAN_RING_TILE * exp2(float(level)) / OceanRingQuads(detail, level);
        const float next = 2.0 * OCEAN_RING_TILE * exp2(float(level + 1)) / OceanRingQuads(detail, level + 1);
        return lerp(here, next, saturate((distance - inner) / (outer - inner)));
    }
    const float nearEdge = OCEAN_RING_TILE * exp2(float(OCEAN_RING_LEVELS));   // (128 m)
    const float nearFootprint = distance * 4.0 / (OCEAN_RING_QUADS * 2.0);    // (twice the next ring's spacing, at the edge before it)
    const float farFootprint = distance * 4.0 / (OCEAN_FAR_QUADS * 2.0);
    const float f = lerp(nearFootprint, farFootprint, saturate((distance - 0.5 * nearEdge) / (0.5 * nearEdge)));
    return max(f, 2.0 * OCEAN_RING_TILE / OCEAN_RING_QUADS);
}

// The spacing the vertices that draw the water at `position` have (for the breaking crests and
// curl: drawn by them, so the pixels must agree): the Ocean's rings' detail there; a Plane's,
// unknown here, taken as `footprint`; never less than `footprint`.
float OceanDrawnFootprint(float2 position, float footprint)
{
    const float2 centre = OceanRingCentre();
    if (!(centre.x < 1e30))
        return max(footprint, 1e-3);
    const float2 p = position - centre;
    return max(footprint, OceanRingFootprint(max(abs(p.x), abs(p.y))));
}

// OceanDrawnFootprint for the breaking curl (R4c); 0 with Surf off: no curl.
float OceanCurlFootprint(float2 position, float footprint)
{
    return OceanBreakingDepth() > 0.0 ? OceanDrawnFootprint(position, footprint) : 0.0;
}

// How the point of the still water at `position` (x, z, metres) moves at `time`: x, y (up) and z,
// metres. `footprint`: the spacing of what samples it (a vertex's neighbours), so waves too short
// for it are left out. `time` decides this frame's waves (SurfaceTime) or last frame's
// (SurfacePreviousTime: pass a Deform's `input.time`, which is one or the other).
float3 OceanOffset(float2 position, float time, float footprint)
{
    if (!OceanOn())
        return 0.0;
    const uint which = time == SurfaceTime() ? 0u : 2u;
    // Near a shore (R4a): less of the open sea's waves, the shore's own instead.
    const ShoreParameters shore = OceanShoreParameters();
    const ShoreHere here = OceanShoreWavesAt(position, shore);
    float3 share = ShoreSeaShare(here, shore.omega);
    // Over the beach and the shallows (R4b): the swash's water instead of the long waves, the short
    // ones on it as deep as it is.
    const SwashHere swash = OceanSwashAt(position, OceanShoreForSwash(position, shore, here));
    share.yz = OceanSwashChop(swash, share.y);
    float3 longWaves = share.x * OceanRead(OceanTexture(which, 0u), position, 0u, footprint).xyz;
    float3 shortWaves = 0.0;
    [unroll]
    for (uint c = 1; c < uint(OCEAN_CASCADES); ++c)
        shortWaves += share[c] * OceanRead(OceanTexture(which, c), position, c, footprint).xyz;
    float3 shoreOffset;
    float2 shoreSlope;
    float3 shoreFold;
    float breaking, curl;
    // (With Surf on, the breaking crests' lips curl over: R4c.)
    ShoreSurf(here, shore, position, time, footprint, OceanDrawnFootprint(position, footprint), OceanCurlFootprint(position, footprint), shoreOffset, shoreSlope, shoreFold, breaking, curl);
    longWaves += shoreOffset;
    longWaves = float3(longWaves.x * (1.0 - swash.weight), lerp(longWaves.y, swash.surface, swash.weight), longWaves.z * (1.0 - swash.weight));
    return longWaves + shortWaves;
}

// How much foam the water holds at the still water's point `position` (the engine's living foam:
// 0 none, 1 covered, up to FOAM_MOST, 4), fading out towards the edges of the area it's kept over
// (FOAM_AREA, 256 m round the camera); 0 where there's none kept. Its pattern is yours: FoamCover
// with FoamDetail or a texture, as the Water shader does.
float OceanFoam(float2 position)
{
    const int texture = asint(t_SurfaceProperties.Load(128));
    if (texture < 0 || (s_OceanSkip & OCEAN_SKIP_FOAM) != 0u)
        return 0.0;
    const float2 origin = asfloat(uint2(t_SurfaceProperties.Load(136), t_SurfaceProperties.Load(140)));   // (in the drifted frame)
    const float2 drift = asfloat(uint2(t_SurfaceProperties.Load(144), t_SurfaceProperties.Load(148)));
    const float2 uv = (position - drift - origin) / FOAM_AREA;
    if (any(uv < 0.0) || any(uv > 1.0))
        return 0.0;
    const float2 edge = min(uv, 1.0 - uv) / FOAM_EDGE;
    const float fade = saturate(min(edge.x, edge.y));
    return t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, uv, 0).r * fade;
}

// The whitewater's thickness (metres) at the still water's point `position` (water R8d,
// FoamThickness): the white roll standing on the surface where foam is thick, from the swell's
// amplitude; 0 where the foam is thin (lace) or there is none. The Water shader raises its surface by
// it in Deform and covers it solid white in Surface; `OceanWhitewaterSlope` gives its slope.
float OceanWhitewater(float2 position)
{
    const float amplitude = OceanShoreParameters().amplitude;
    return amplitude > 0.0 ? FoamThickness(OceanFoam(position), amplitude) : 0.0;
}

// The whitewater's slope (metres up per metre along x, z) at `position`, over `footprint` metres (the
// spacing of what reads it), for the surface's normal where it stands on the water.
float2 OceanWhitewaterSlope(float2 position, float footprint)
{
    const float h = max(0.5 * footprint, 0.05);
    return float2(OceanWhitewater(position + float2(h, 0.0)) - OceanWhitewater(position - float2(h, 0.0)),
        OceanWhitewater(position + float2(0.0, h)) - OceanWhitewater(position - float2(0.0, h))) / (2.0 * h);
}

// (Wakes, water/Ripples.h: the engine's map read at a point, and where the map lies.)
float OceanWakeRead(int texture, float2 origin, float2 position)
{
    const float2 uv = (position - origin) / RIPPLE_AREA;
    if (any(uv <= 0.0) || any(uv >= 1.0))
        return 0.0;
    const float alive = RippleAlive(uv.x, uv.y);
    return alive > 0.0 ? t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, uv, 0).r * alive : 0.0;
}

float2 OceanWakeOrigin(int texture)
{
    const float2 x = t_BindlessTextures[uint(texture)].Load(int3(0, 0, 0)).rg;
    const float2 z = t_BindlessTextures[uint(texture)].Load(int3(1, 0, 0)).rg;
    return float2(RippleOriginFrom(x.r, x.g), RippleOriginFrom(z.r, z.g));
}

// (How much of a wake the water at `position` carries, by its depth where the engine knows it.)
float OceanWakeShare(float2 position)
{
    const ShoreHere here = OceanShoreAt(position, OceanShoreParameters());
    if (!here.known)
        return 1.0;
    const SwashHere swash = OceanSwashAt(position, here);
    return RippleDepthShare(lerp(here.depth, swash.depth, swash.weight));
}

// How far the water stands above (or below) its place at the world's point `position` (x, z; metres)
// because of what moved through it (Wakes: a Character wading, a Rigidbody; kept by the engine round
// the camera while anything is in the water and a few seconds after). 0 where there is none: far
// from the camera, in water too thin to carry it (under 5 cm: a beach's thin sheet), with nothing in
// the water lately, or with the Water's Wakes off. Add it to the surface's height in Deform, where
// the vertices are near enough together to hold it, as the Water shader does.
float OceanWake(float2 position)
{
    const int texture = int(t_SurfaceProperties.Load(80) >> OCEAN_WAKE_SHIFT) - 1;
    if (texture < 0)
        return 0.0;
    const float height = OceanWakeRead(texture, OceanWakeOrigin(texture), position);
    return abs(height) > 1e-4 ? height * OceanWakeShare(position) : 0.0;
}

// The wake's slope (metres up per metre along x, z) at `position`, over `footprint` metres (the
// spacing of what reads it), for the surface's normal.
float2 OceanWakeSlope(float2 position, float footprint)
{
    const int texture = int(t_SurfaceProperties.Load(80) >> OCEAN_WAKE_SHIFT) - 1;
    if (texture < 0)
        return 0.0;
    const float2 origin = OceanWakeOrigin(texture);
    const float h = max(0.5 * footprint, RIPPLE_CELL);
    const float4 around = float4(OceanWakeRead(texture, origin, position + float2(h, 0.0)), OceanWakeRead(texture, origin, position - float2(h, 0.0)),
        OceanWakeRead(texture, origin, position + float2(0.0, h)), OceanWakeRead(texture, origin, position - float2(0.0, h)));
    if (!any(abs(around) > 1e-4))
        return 0.0;
    return float2(around.x - around.y, around.z - around.w) / (2.0 * h) * OceanWakeShare(position);
}

// How far the water has drifted (metres, x and z; the foam's pattern drifts with it).
float2 OceanFoamDrift()
{
    return asfloat(uint2(t_SurfaceProperties.Load(144), t_SurfaceProperties.Load(148)));
}

// How an Ocean vertex at `position` (x, z) moves: OceanOffset at the rings' detail, except along the
// edge between two rings, where the finer ring's vertices between two of the coarser one's take the
// straight line between theirs (what the coarser tile's edge does), so the rings meet without a crack.
float3 OceanRingOffset(float2 position, float time)
{
    const float2 centre = OceanRingCentre();
    const float2 p = position - centre;
    const float distance = max(abs(p.x), abs(p.y));
    const float footprint = OceanRingFootprint(distance);
    const float firstEdge = 2.0 * OCEAN_RING_TILE;
    if (distance >= 0.999 * firstEdge)
    {
        const float ring = round(log2(distance / firstEdge));   // (the edge between ring `ring` and the next)
        const float edge = firstEdge * exp2(ring);
        if (abs(distance - edge) < 1e-3 * edge)
        {
            const int coarser = int(ring) + 1;
            const float step = edge / OceanRingQuads(OceanRingDetail(), coarser);
            // (A tile of the coarser ring is `edge` metres across: its squares `step` apart.)
            const bool runsAlongZ = abs(abs(p.x) - edge) < 1e-3 * edge;
            const float along = runsAlongZ ? p.y : p.x;
            const float first = floor(along / step + 1e-3) * step;
            const float t = (along - first) / step;
            if (t > 1e-3 && t < 1.0 - 1e-3)
            {
                const float2 a = runsAlongZ ? float2(p.x, first) : float2(first, p.y);
                const float2 b = runsAlongZ ? float2(p.x, first + step) : float2(first + step, p.y);
                return lerp(OceanOffset(centre + a, time, footprint), OceanOffset(centre + b, time, footprint), t);
            }
        }
    }
    return OceanOffset(position, time, footprint);
}

// The surface at the point of the still water `position`: its normal (up-facing, world space) and its
// fold (1 flat; towards 0 and below where the waves bunch the surface together: crests about to break,
// where foam forms). `footprint`: metres a pixel covers there. `curl`: how much the point is
// part of a breaking wave's curling lip (0 to 1), where the surface folds over itself: the normal
// there is the folded surface's own, facing down under the lip.
void OceanSurfaceCurl(float2 position, float footprint, out float3 normal, out float fold, out float curl)
{
    normal = float3(0.0, 1.0, 0.0);
    fold = 1.0;
    curl = 0.0;
    if (!OceanOn() || (s_OceanSkip & OCEAN_SKIP_WAVES) != 0u)
        return;
    float2 slope = 0.0;
    float jxx = 1.0, jzz = 1.0, jxz = 0.0;
    const ShoreParameters shore = OceanShoreParameters();
    const ShoreHere here = OceanShoreWavesAt(position, shore);
    float3 share = ShoreSeaShare(here, shore.omega);
    // The swash (R4b): its water's slope instead of the long waves', as OceanOffset.
    const SwashHere swash = OceanSwashAt(position, OceanShoreForSwash(position, shore, here));
    share.yz = OceanSwashChop(swash, share.y);
    share.x *= 1.0 - swash.weight;
    [unroll]
    for (uint c = 0; c < uint(OCEAN_CASCADES); ++c)
    {
        const float4 s = share[c] * OceanRead(OceanTexture(1u, c), position, c, footprint);
        slope += s.xy;
        jxx += s.z;
        jzz += s.w;
        jxz += share[c] * OceanRead(OceanTexture(0u, c), position, c, footprint).w;
    }
    // The shore's waves (R4a).
    float3 shoreOffset;
    float2 shoreSlope;
    float3 shoreFold;
    float breaking;
    ShoreSurf(here, shore, position, SurfaceTime(), footprint, OceanDrawnFootprint(position, footprint), OceanCurlFootprint(position, footprint), shoreOffset, shoreSlope, shoreFold, breaking, curl);
    curl *= 1.0 - swash.weight;
    slope += (1.0 - swash.weight) * shoreSlope;
    jxx += (1.0 - swash.weight) * shoreFold.x;
    jzz += (1.0 - swash.weight) * shoreFold.y;
    jxz += (1.0 - swash.weight) * shoreFold.z;
    if (swash.weight > 0.0)
        slope += swash.weight * OceanSwashSlope(position);
    // The slopes are per metre of still water; the sideways movement stretches or squeezes it.
    normal = normalize(float3(-slope.x / max(jxx, 0.1), 1.0, -slope.y / max(jzz, 0.1)));
    fold = jxx * jzz - jxz * jxz;
    if (curl > 0.0)
    {
        // In a curling lip the surface folds over: its true normal (the cross of how it moves along
        // x and along z), which faces down where it has folded, rather than the open sea's, kept
        // facing up. The fold the shore's waves and their curl make alone (the mesh draws them; the
        // open sea's chop folding at the crests doesn't fold the mesh, so it keeps facing up).
        const float w = 1.0 - swash.weight;
        const float sxx = 1.0 + w * shoreFold.x, szz = 1.0 + w * shoreFold.y, sxz = w * shoreFold.z;
        const float3 folded = float3(slope.y * sxz - szz * slope.x, sxx * szz - sxz * sxz, sxz * slope.x - slope.y * sxx);
        if (dot(folded, folded) > 1e-12)
        {
            // (All of it where the lip has folded over, so the vertices' normals turn with their
            // triangles; blended in around it.)
            const float share = folded.y < 0.0 ? 1.0 : saturate(2.0 * curl);
            const float3 blended = lerp(normal, normalize(folded), share);
            normal = dot(blended, blended) > 1e-6 ? normalize(blended) : normalize(folded);
        }
    }
}

// The slopes of the waves too small to show at the still water's point `position`, seen with a
// footprint of `footprint` metres: their covariance (x x, z z, x z; per metre of still water), what
// the cascades' textures average away there (from the engine's table: water/OceanSpectrum.h). Near
// the camera almost none; far off, all the small waves' (the open sea's: about 0.03 to 0.06, more
// with more wind). 0 with no simulated ocean. The engine spreads the sun's reflection on the water by
// them (its glitter path: the camera's pass, for every `simulated` shader); a shader may use them too
// (to roughen something by how choppy the sea is far off).
float3 OceanUnseenSlopes(float2 position, float footprint)
{
    const int table = asint(t_SurfaceProperties.Load(240));
    if (!OceanOn() || table < 0 || (s_OceanSkip & OCEAN_SKIP_WAVES) != 0u)
        return 0.0;
    // (Less of the open sea's waves near a shore, as OceanSurfaceCurl: their share's square.)
    const ShoreParameters shore = OceanShoreParameters();
    const ShoreHere here = OceanShoreWavesAt(position, shore);
    float3 share = ShoreSeaShare(here, shore.omega);
    const SwashHere swash = OceanSwashAt(position, OceanShoreForSwash(position, shore, here));
    share.yz = OceanSwashChop(swash, share.y);
    share.x *= 1.0 - swash.weight;
    float3 unseen = 0.0;
    [unroll]
    for (uint c = 0; c < uint(OCEAN_CASCADES); ++c)
    {
        // (The level OceanRead reads at: past the smallest, every wave is gone.)
        const float texel = OceanCascadeSize(int(c)) / float(OCEAN_N);
        const float level = min(log2(max(footprint / texel, 1.0)), float(OCEAN_LOG2_N));
        const int below = int(floor(level));
        const float3 a = t_BindlessTextures[uint(table)].Load(int3(below, c, 0)).xyz;
        const float3 b = t_BindlessTextures[uint(table)].Load(int3(min(below + 1, OCEAN_LOG2_N), c, 0)).xyz;
        unseen += share[c] * share[c] * lerp(a, b, level - float(below));
    }
    // Scaled to the real sea's slopes where the simulated sea is steeper (its spectrum's short waves
    // run steeper than Cox and Munk measured: the glitter came out wider and milkier than the
    // reference renderer's, 2026-10-22): its total, every cascade's every wave and the
    // capillaries, against the measured one in the table's last column.
    float all = 0.0;
    [unroll]
    for (uint c = 0; c < uint(OCEAN_CASCADES); ++c)
    {
        const float4 total = t_BindlessTextures[uint(table)].Load(int3(OCEAN_LOG2_N, c, 0));
        all += total.x + total.y;
    }
    const float measured = t_BindlessTextures[uint(table)].Load(int3(OCEAN_LOG2_N + 1, 0, 0)).x;
    return all > measured && measured > 0.0 ? unseen * (measured / all) : unseen;
}

// The surface at the point of the still water `position` (OceanSurfaceCurl without the curl's
// share): its normal (up-facing, world space) and its fold (1 flat; towards 0 and below where the
// waves bunch the surface together, crests about to break, where foam forms). `footprint`: metres a
// pixel covers there (or about twice the vertices' spacing, in Deform).
void OceanSurface(float2 position, float footprint, out float3 normal, out float fold)
{
    float curl;
    OceanSurfaceCurl(position, footprint, normal, fold, curl);
}

// Where the point now at `position` (x, z) came from in the still water: the waves slide points
// sideways, so a couple of steps back find it (OceanSurface wants the still water's point).
// `unsettled`: how far (metres) the last step still moved the guess: near 0 where it has found the
// point; large where the surface folds over itself (a breaking wave's lip), where more than one
// point of the still water lands here and the steps can't settle on one.
float2 OceanRestPositionSettling(float2 position, float footprint, out float unsettled)
{
    float2 rest = position;
    float2 before = position;
    [unroll]
    for (int step = 0; step < 2; ++step)
    {
        before = rest;
        rest = position - OceanOffset(rest, SurfaceTime(), footprint).xz;
    }
    unsettled = length(rest - before);
    return rest;
}

// Where the point now at `position` (x, z) came from in the still water (OceanRestPositionSettling
// without how well it settled): what OceanSurface and OceanFoam want, from a Surface's
// `input.position.xz`.
float2 OceanRestPosition(float2 position, float footprint)
{
    float unsettled;
    return OceanRestPositionSettling(position, footprint, unsettled);
}

// Caustics (R6, water/Caustics.h): the gain of the sun's light at the world position `position`
// under the simulated sea (above 1 where the waves gather it onto the bottom, below where they spread
// it, averaging 1), arriving from `towardsLight` (unit length): 1 for any other light than the sun's
// (only the sun's rays come in parallel, to be focused), above the water, outside the map round the
// camera, or with the Water's Caustics off. The engine applies it to the sun's light reaching
// anything under the sea (SceneAccess.hlsli, as it leaves the water), so a shader needn't; a shader
// can read it for effects of its own.
float OceanCaustics(float3 position, float3 towardsLight)
{
    const int texture = asint(t_SurfaceProperties.Load(212));
    if (!OceanOn() || !(asfloat(t_SurfaceProperties.Load(208)) > 0.0) || texture < 0)
        return 1.0;
    const float3 sun = asfloat(uint3(t_SurfaceProperties.Load(224), t_SurfaceProperties.Load(228), t_SurfaceProperties.Load(232)));
    if (dot(towardsLight, sun) < asfloat(t_SurfaceProperties.Load(236)))
        return 1.0;   // (another light, or the sky: outside the sun's disc and a little round it)
    const float depth = asfloat(t_SurfaceProperties.Load(164)) - position.y;   // (under the still water's level)
    if (!(depth > 0.0))
        return 1.0;
    const float2 origin = asfloat(uint2(t_SurfaceProperties.Load(216), t_SurfaceProperties.Load(220)));
    const float2 edge = 0.5 / float(CAUSTIC_N);
    // The bottom's depth here, then where the sun's light through this point lands on it (on along
    // its bent way down: CausticSpread over flat water), and the map's gain there.
    const float2 here = (position.xz - origin) / CAUSTIC_AREA;
    if (any(here < 0.0) || any(here > 1.0))
        return 1.0;
    const float floorDepth = t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, clamp(here, edge, 1.0 - edge), 0).g;
    const float2 lands = position.xz + CausticSpread(-sun, float3(0.0, 1.0, 0.0)) * max(floorDepth - depth, 0.0);
    const float2 uv = (lands - origin) / CAUSTIC_AREA;
    if (any(uv < 0.0) || any(uv > 1.0))
        return 1.0;
    const float gain = t_BindlessTextures[uint(texture)].SampleLevel(s_MaterialSampler, clamp(uv, edge, 1.0 - edge), 0).r;
    // (Fading out over the map's last few metres, so its edge doesn't show.)
    const float2 inside = min(uv, 1.0 - uv) * CAUSTIC_AREA / CAUSTIC_EDGE;
    return lerp(1.0, CausticGainAt(gain, depth, floorDepth), saturate(min(inside.x, inside.y)));
}

#endif // RAY_OCEAN_HLSLI
