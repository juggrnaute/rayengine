// RayEngine - the Water shader (decision 0014; docs/research/water-realism.md, R1; Water Realistic
// until 2026-10-21, "Rename Water Realistic to just Water"; its file WaterRealistic.surface.hlsl
// until 2026-10-22): water
// whose waves the engine simulates (`simulated`): thousands of waves summed from a wind spectrum (an
// FFT ocean), a long regular **swell** from far away (Swell Height, Length and Direction) under the
// local **chop** (the scene's Wind, or its own Wind Speed and Direction over Fetch kilometres of open
// water), sharpened into crests by Choppiness. The waves move the surface for real (shadows and
// reflections ride on them) and shade it at the detail each pixel holds. Reflections, bending,
// Water Color after Clarity metres, light scattered inside it (Scatter Color); near shores, waves
// that feel the bottom (Shore Waves), break, curl and run up the beach (Surf), throw up spray (Spray
// Amount) and focus the sun on the bottom (Caustics); living foam on whitecaps (Whitecaps) and where
// the surf breaks. Part of the engine's read-only library (decision 0004): Copy to Assets to make
// your own (the engine reads the waves', shore's and foam's settings by these names).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Water" id "0257e6da404a40329ae372a581c6c708" model Transparent deform simulated
// [Property] color WaterColor = (0.06, 0.32, 0.36) "Water Color"
// [Property] float Clarity = 3 range(0.05, 50) "Clarity"
// [Property] color ScatterColor = (0.03, 0.45, 0.4) "Scatter Color"
// [Property] float IOR = 1.33 range(1, 2) "IOR"
// [Property] float Roughness = 0 range(0, 1) "Roughness"
// [Property] float WaveDetail = 0.5 range(0, 1) "Wave Detail" "How many of the smallest waves each pixel shows far off. 1: every wave at every distance, each pixel a real facet, so the sun's glitter path builds up as the Reference shows it, with some shimmer far away while the camera moves. 0: only the waves a pixel can hold, smooth and steady far off, the rest folded into an averaged glitter. Near the camera it changes little."
// [Property] toggle Glints = true "Glints"
// [Property] float SwellHeight = 0.25 range(0, 6) "Swell Height"
// [Property] float SwellLength = 40 range(5, 150) "Swell Length"
// [Property] float SwellDirection = 0 range(0, 360) "Swell Direction"
// [Property] toggle SceneWind = true "Scene Wind"
// [Property] float WindSpeed = 6 range(0, 30) "Wind Speed" ignoredWhen(SceneWind)
// [Property] float WindDirection = 0 range(0, 360) "Wind Direction" ignoredWhen(SceneWind)
// [Property] float Fetch = 0.25 range(0.1, 1000) "Fetch"
// [Property] float Choppiness = 0.9 range(0, 1.5) "Choppiness"
// [Property] toggle ShoreWaves = true "Shore Waves"
// [Property] toggle Surf = true "Surf" ignoredUnless(ShoreWaves)
// [Property] toggle WetSand = true "Wet Sand" ignoredUnless(Surf)
// [Property] float EdgeSoftness = 0.3 range(0, 1) "Edge Softness" "How gradually the water appears at its edge on a beach: metres of depth over which the thin water there goes from unseen to its full look. 0: a hard edge. More: a wider, softer edge (widest on gently sloping sand)." ignoredUnless(Surf)
// [Property] float EdgeBreakup = 0 range(0, 1) "Edge Breakup" "How uneven the water's edge on a beach is along its length. 0: one even line. 1: it reaches further up in some places and fades out early in others." ignoredUnless(Surf)
// [Property] toggle Wakes = true "Wakes" "Things moving through the water push it about: a Character wading or a Rigidbody floating by leaves rings and a wake that die away, in the water's shape near the camera and in its reflections. While playing only. Costs a little GPU time (Stats: Wakes) only while something is in the water and for a few seconds after."
// [Property] float WakeFoam = 0.5 range(0, 2) "Wake Foam" "How much foam a wake churns up at the front of what moves through the water and where the water closes in behind it. 0: none, the wake's shape alone. 1: thick white water at a walk. It is the Water's own foam: it thins to lace and fades by Foam Lifetime." ignoredUnless(Wakes)
// [Property] float SprayAmount = 1 range(0, 4) "Spray Amount" ignoredUnless(ShoreWaves)
// [Property] toggle Caustics = true "Caustics" ignoredUnless(ShoreWaves)
// [Property] float Whitecaps = 0.5 range(0, 1) "Whitecaps"
// [Property] float FoamLifetime = 0.5 range(0.5, 30) "Foam Lifetime"
// [Property] float FoamSize = 0.4 range(0.05, 10) "Foam Size"
// [Property] color FoamColor = (0.78, 0.8, 0.8) "Foam Color"
// [Property] texture FoamTexture "Foam Texture" white
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"

// The foam's pattern at `size` metres across: your Foam Texture's red, or the engine's bubbles and lace.
float WaterFoamDetail(float2 drifted, float size, float footprint)
{
    return HasTexture(FoamTexture)
        ? SampleTextureFootprint(FoamTexture, drifted / size, footprint / size).r
        : FoamDetail(drifted, size, footprint);
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.transmission = WaterColor;
    o.transmissionDistance = Clarity;
    o.scattering = ScatterColor;   // (R2: what of the light the water takes from a beam it scatters rather than absorbs)
    o.ior = IOR;
    o.thin = false;   // (a body of water: what's below is inside it)
    o.roughness = Roughness;
    o.baseColor = 0.0;
    o.metallic = 0.0;
    o.emission = Emission * EmissionStrength * TemperatureColour(EmissionTemperature);
    // Light passing through or bouncing off it (not the camera's view) takes the moved mesh's own
    // normal: it only decides how much light gets through, which the finest waves barely change.
    if (!input.cameraRay)
        return;
    // The simulated waves' own normal at the still water's point this one came from (Deform keeps it
    // in the texture coordinates: exact, and the layer the pixel is on where a lip folds over), at
    // the detail this pixel holds (finer waves averaged away: no shimmer far off), and how much they
    // bunch.
    const float footprint = OceanFootprint(input);
    const float2 rest = input.uv;
    float3 waves;
    float fold, curl;
    s_OceanFootprintAxes = OceanFootprintAxes(input);   // (read along the view by its length, across by its width)
    OceanSurfaceCurl(rest, footprint, waves, fold, curl);
    s_OceanFootprintAxes = 0.0;
    // Wakes: the slopes of the water pushed about by what moves through it, where the surface now
    // is (fading out where a pixel covers more than a wake's waves: no shimmer far off).
    const float wakeSeen = saturate(1.5 - footprint);
    if (wakeSeen > 0.0)
    {
        const float2 wake = OceanWakeSlope(input.position.xz, footprint) * wakeSeen;
        if (any(wake != 0.0))
            waves = normalize(float3(waves.x - wake.x * waves.y, waves.y, waves.z - wake.y * waves.y));
    }
    // Facing the ray as the mesh's own normal does (seen from below the water, facing down; under a
    // breaking wave's lip, R4c, the waves' normal faces down already).
    o.normal = dot(waves, input.normal) >= 0.0 ? waves : -waves;
    // In a curling lip the surface folds over itself: the mesh's own normal there (finer than the
    // folded surface's own at a point), blended in around it.
    if (OceanBreakingDepth() > 0.0)
    {
        const float mesh = saturate(2.0 * curl);
        if (mesh > 0.0)
        {
            const float3 blended = lerp(o.normal, input.normal, mesh);
            o.normal = dot(blended, blended) > 1e-6 ? normalize(blended) : input.normal;
        }
    }

    // The water's edge on a beach (Surf): the thin sheet running up the sand loses water's look as it
    // thins to nothing (no reflection, no bending: clear as air at its very edge), unevenly along the
    // beach, rather than ending in a hard line.
    // (Edge Softness: the depth over which it appears. Edge Breakup: how uneven, by a pattern fixed to
    // the ground at two sizes, 60 and 15 cm, where the sand lets the water further up.)
    const float2 thinEdge = OceanThinEdge(rest, OceanEdgeReach(EdgeSoftness, EdgeBreakup));
    if (thinEdge.y > 0.0)
    {
        const float pattern = 0.6 * FoamDetail(rest, 0.6, footprint) + 0.4 * FoamDetail(rest, 0.15, footprint);
        o.ior = lerp(1.0, IOR, OceanEdgeFilm(thinEdge, pattern, EdgeSoftness, EdgeBreakup));
    }

    // Living foam: the amount the engine keeps here (born where crests fold (Whitecaps), where the
    // shore's waves break and the swash rushes, carried with the water, fading over Foam
    // Lifetime), covering where its pattern is highest as it thins, so it turns to lace: the pattern
    // your Foam Texture's red (Foam Size metres across), or bubbles and lace of the engine's own;
    // both drift with the water. (Its pattern only where there is foam: calm water skips it.)
    const float foam = OceanFoam(rest);
    if (foam > 0.0)
        o.cover = FoamCover(foam, WaterFoamDetail(rest - OceanFoamDrift(), FoamSize, footprint));
    // Whitewater (R8d): the churning roll covers by its thickness (a centimetre half, a hand's width
    // all: its edges and the swash's thin sheet show the water through them), whiter than the lace
    // (air through and through).
    const float whitewater = OceanWhitewater(rest);
    if (whitewater > 0.0)
    {
        const float solid = WhitewaterCover(whitewater);
        o.cover = max(o.cover, solid);
        o.coverColor = lerp(FoamColor, min(FoamColor * 1.15, 0.95), solid);
    }
    else
        o.coverColor = FoamColor;
    // (A view for checking, View > Debug > Show Foam and Whitewater: the cover green, the roll red
    // the more it covers. Off, nothing here runs.)
    if ((s_OceanSkip & OCEAN_SHOW_FOAM) != 0u)
        o.coverColor = lerp(float3(0.05, 0.8, 0.05), float3(0.9, 0.05, 0.05), WhitewaterCover(whitewater));
}

// The waves where each vertex stands in the world (so neighbouring tiles agree), at the detail the
// tile's vertices can hold: waves shorter than two of their spacings would only make them jump about
// (the Ocean's tiles are 80 squares across; a big Plane's are coarser), so they're left to the shading.
void Deform(inout DeformVertex v, DeformInput input)
{
    float footprint;
    float3 offset;
    const float2 centre = OceanRingCentre();
    if (centre.x < 1e30)
    {
        // An Ocean's rings: their detail from the distance, the same on both sides of where two meet.
        const float2 p = input.worldPosition.xz - centre;
        footprint = OceanRingFootprint(max(abs(p.x), abs(p.y)));
        offset = OceanRingOffset(input.worldPosition.xz, input.time);
    }
    else
    {
        // A Plane's tiles, all alike: twice their squares' spacing.
        const float2 scale = float2(length(float3(input.objectToWorld[0][0], input.objectToWorld[1][0], input.objectToWorld[2][0])),
            length(float3(input.objectToWorld[0][2], input.objectToWorld[1][2], input.objectToWorld[2][2])));
        const float2 extent = max(input.boundsMax.xz - input.boundsMin.xz, 0.0) * scale;
        const float spacing = sqrt(extent.x * extent.y / float(max(input.vertexCount, 1u)));
        footprint = max(2.0 * spacing, max(extent.x, extent.y) / 40.0);
        offset = OceanOffset(input.worldPosition.xz, input.time, footprint);
    }
    float3 normal = float3(0.0, 1.0, 0.0);
    float fold;
    if (input.time == SurfaceTime())   // (last frame's place is only for motion vectors: no normal needed)
        OceanSurface(input.worldPosition.xz, footprint, normal, fold);
    // Whitewater (R8d): the white roll of a broken wave stands on the surface, this thick, its slopes
    // in the normal (the foam is thick enough for it only where crests have broken and in the swash's rush).
    const float whitewater = OceanWhitewater(input.worldPosition.xz);
    if (whitewater > 0.0)
    {
        offset.y += whitewater;
        const float2 slope = OceanWhitewaterSlope(input.worldPosition.xz, footprint);
        normal = normalize(float3(normal.x - slope.x, normal.y, normal.z - slope.y));
    }
    // Wakes: the water pushed about by what moves through it, where this vertex ends up, as far as the
    // vertices here are near enough together to hold its waves (the nearest rings; beyond, the shading's).
    const float wakeHeld = saturate(2.0 - footprint / 0.4);
    if (wakeHeld > 0.0)
    {
        const float2 at = input.worldPosition.xz + offset.xz;
        const float wake = OceanWake(at) * wakeHeld;
        if (wake != 0.0)
        {
            offset.y += wake;
            const float2 slope = OceanWakeSlope(at, footprint) * wakeHeld;
            normal = normalize(float3(normal.x - slope.x, normal.y, normal.z - slope.y));
        }
    }
    MoveInWorld(v, input, offset, normal);
    // Where this water came from in the still water (x, z), for Surface: each pixel reads it from
    // its triangle's vertices, exactly, rather than searching for it (the waves slide the water
    // sideways; under a curling lip more than one point lands in the same place).
    v.uv = input.worldPosition.xz;
}
