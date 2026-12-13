// RayEngine - the library's cloud layers (lights and sky K4b-4; shared since 2026-10-26): what both
// Clouds shaders are made of, the volumetric Clouds and the flat Clouds Simple, so the same settings
// make the same clouds in either (2026-10-26: "adjust Cloud Simple to use the same logic as
// Clouds ... then switching shaders should just be swapping between it being volumetric or not").
// Five layers, each a cloud type to start from: Cumulus, Stratocumulus, Stratus and Wisps in the
// cloud zone, and the Cirrus, a thin flat layer high above it. A shader fills a CloudsKind for each
// from its own properties and calls CloudLayersRun. Uses the clouds' baked noise (CloudNoise.hlsli).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CLOUD_LAYERS_HLSLI
#define RAY_CLOUD_LAYERS_HLSLI

// A cloud type's settings, as one of the five layers holds them, and what the shader adds (how fast
// its detail drifts against the wind, and an offset so no two layers share a pattern). `amount` is
// Amount (Cirrus: its Coverage). Stratus (a deck) and Wisps have a fixed Size Variety and Height,
// and Cirrus no Clumping: a Clouds shader's properties must fit in 64 words (kCloudBlockWords), and
// with them all the five layers took 69.
struct CloudsKind
{
    float density, amount, size, variety, height, detail, puffiness, wispiness, clumping, stretch, bottom, top;
    float wind, salt;
};

// One layer's settings, from a shader's properties: off (`enabled` false) gives a layer that costs
// nothing. `wind`: how fast it drifts as a share of Wind Speed; `salt`: any number, different for each
// layer, so no two share a pattern.
CloudsKind CloudsKindOf(bool enabled, float density, float amount, float size, float variety, float height, float detail, float puffiness,
    float wispiness, float clumping, float stretch, float bottom, float top, float wind, float salt)
{
    CloudsKind k;
    k.density = enabled ? density : 0.0;
    k.amount = amount;
    k.size = max(size, 0.05);
    k.variety = saturate(variety);
    k.height = height;
    k.detail = detail;
    k.puffiness = puffiness;
    k.wispiness = wispiness;
    k.clumping = clumping;
    k.stretch = stretch;
    k.bottom = min(bottom, top);
    k.top = max(max(bottom, top), min(bottom, top) + 0.02);
    k.wind = wind;
    k.salt = salt;
    return k;
}

// A point (x, z, in cloud-sized units) as a layer sees it: moved with the wind at `wind` times Wind
// Speed (`drift`: Wind Speed x time, units), stretched along the wind by `stretch` (1: four times as
// long as wide), at `size` kilometres.
float2 CloudsLayerPoint(float2 p, float2 along, float drift, float wind, float stretch, float size)
{
    const float2 moved = p - along * (drift * wind);
    const float2 across = float2(-along.y, along.x);
    return (along * (dot(moved, along) / (1.0 + 3.0 * stretch)) + across * dot(moved, across)) / max(size, 0.05);
}

// A round bubble's cover at `d` of its radius from its middle: 1 - d squared, so the cloud's height
// over it (CloudsKindDensity: as the square root) is round, a dome, not a cone.
float CloudsBubble(float d)
{
    return saturate(1.0 - d * d);
}

// The layer's clouds over `lp` (the layer's point, units of its Cloud Size): how much cloud there is
// over it, 0 none to 1 the middle of a big cloud (CloudsKindDensity makes the cloud taller and fuller
// where it's more). Each cloud is placed on its own (the author,
// 2026-10-25: "suppose I want just a few, big cumulus clouds ... it seems there's a fixed noise
// pattern, and all I can do is increase parameters of that noise pattern"; a cut through one noise
// field grew every cloud at once): one at most in each square of a grid, Amount deciding how many
// squares have one, Size Variety each one's size, Clumping how they're scattered; a lumpy round
// outline, thickest in the middle. `margin` (units) widens each cloud by that much and its outline
// to the most its lumps reach: the column query's bound.
float CloudsKindColumn(CloudsKind k, float2 lp, float footprint, float margin)
{
    if (!(k.amount > 0.0))
        return 0.0;
    // Squares as wide as the biggest cloud at Cloud Size 1.5 km, narrower for bigger clouds (lp is in
    // units of Cloud Size): Size grows the clouds far more than it spreads them (the squares grow as
    // Size to the power 0.3), so bigger clouds fill more of the sky rather than standing far apart,
    // the nearest low in the sky (2026-10-25: "cloud size increases the size but moves the
    // clouds all down ... the top of the sky is empty"; at the power 0.65 "they still stretch towards
    // the bottom part of the sky"). A cloud may then reach two squares away: the 25 squares round
    // the point, or the 9 when it can't.
    const float spacing = (1.0 + k.variety) * pow(1.5 / max(k.size, 0.05), 0.7);
    const float occupied = saturate(k.amount * 2.0);          // (up to a half: more squares with a cloud)
    const float grow = 1.0 + saturate(k.amount * 2.0 - 1.0);  // (from a half: the clouds grow into each other)
    const float scatter = lerp(0.3, 1.0, saturate(k.clumping * 2.0));
    const float grouped = saturate(k.clumping * 2.0 - 1.0);
    const int2 home = int2(int(floor(lp.x / spacing)), int(floor(lp.y / spacing)));
    const float largest = 0.5 * grow * lerp(1.0, 1.9, k.variety);
    const float reachOf = 1.6;   // (a cloud's reach in radii: its bubbles and lumps, and the torn bits round it)
    const int around = largest * reachOf + margin > spacing ? 2 : 1;
    if (margin > 0.0 && largest * reachOf + margin > 2.0 * spacing)
        return 1.0;   // (the bound, reaching further than the squares looked at: maybe cloud anywhere)
    const int salt = int(k.salt * 16.0);
    // (From Amount a half, a deck between the clouds too, thicker towards 1: Overcast.)
    float highest = 0.7 * saturate(k.amount * 2.0 - 1.0);
    if (margin > 0.0 && highest > 0.0)
        return 1.0;
    float near = highest;   // (how near a cloud the point is: where the noise may tear and add bits)
    [loop]
    for (int y = -around; y <= around; ++y)
    {
        [loop]
        for (int x = -around; x <= around; ++x)
        {
            const int2 square = home + int2(x, y);
            float chance = occupied;
            if (grouped > 0.0)
                chance = saturate(lerp(chance, chance * 2.0 * smoothstep(0.3, 0.7, ValueNoise(float2(square) * 0.3 + k.salt)), grouped));
            if (!(NoiseHash21(square + int2(salt, 0)) < chance))
                continue;
            const float2 offset = float2(NoiseHash21(square + int2(salt, 7919)), NoiseHash21(square + int2(salt, 15881)));
            const float2 centre = (float2(square) + 0.5 + (offset - 0.5) * scatter) * spacing;
            const float big = NoiseHash21(square + int2(salt + 4111, 3));
            const float radius = min(0.5 * grow * lerp(1.0, 0.3 + 1.6 * big * big * big, k.variety), 2.0 * spacing / reachOf);
            const float2 away = lp - centre;
            const float reach = radius * reachOf + margin;
            if (!(dot(away, away) < reach * reach))
                continue;
            if (margin > 0.0)
            {
                highest = 1.0;   // (the bound: some cloud within reach)
                continue;
            }
            // A heap of bubbles: a middle one and four round it, each its own size and height
            // (Puffiness: how much they differ), lumpy outlines (Detail: finer lumps); thickest in
            // each bubble's middle. Smaller clouds thinner, and so lower.
            const float lumps = FractalNoise(away / radius * 1.3 + offset * 61.0 + k.salt, 2 + int(k.detail * 2.0), footprint / radius * 1.3);
            const float rough = 1.0 + 0.5 * (lumps - 0.5);
            const float rank = lerp(0.45, 1.0, saturate(radius / largest));
            float heap = CloudsBubble(length(away) / (radius * 0.75 * rough));
            [unroll]
            for (int b = 0; b < 4; ++b)
            {
                const float u = NoiseHash21(square + int2(salt + 101 * b, 503));
                const float v = NoiseHash21(square + int2(salt + 101 * b, 1009));
                const float w = NoiseHash21(square + int2(salt + 101 * b, 2003));
                const float angle = 6.2831853 * (0.25 * float(b) + 0.2 * u);
                const float2 at = float2(cos(angle), sin(angle)) * radius * lerp(0.3, 0.6, v);
                const float bubble = radius * lerp(0.35, 0.6, w);
                const float rise = lerp(0.8, lerp(0.35, 1.15, u * v + 0.3 * w), k.puffiness);
                heap = max(heap, rise * CloudsBubble(length(away - at) / (bubble * rough)));
            }
            heap *= rank;
            highest = max(highest, saturate(heap));
            near = max(near, saturate(1.0 - length(away) / (radius * reachOf)));
        }
    }
    if (margin > 0.0)
        return highest;
    // Broken up by noise near the clouds, the old way's ragged look kept: bays and holes torn in
    // them, neighbours run together, small torn bits round them; no two alike. Placed clouds alone
    // were too perfect, every one a neat heap (2026-10-25: "almost like they're too perfect").
    const float torn = FractalNoise(lp * 2.4 + k.salt * 2.3, 3 + int(k.detail * 2.0), footprint * 2.4);
    // (Cut a little higher than where it starts: torn, thin cover round a cloud made a low flat brim,
    // a hat.)
    return saturate((highest * 0.85 + (torn - 0.5) * 2.4 * near - 0.18) / 0.62);
}

// The Cirrus's cover over `lp`, 0 to 1: smooth noise cut at a level set by its Coverage (a thin flat
// layer of streaks, not separate clouds).
float CloudsCirrusCover(CloudsKind k, float2 lp, float footprint)
{
    if (!(k.amount > 0.0))
        return 0.0;
    const float blobs = FractalNoise(lp * 0.7 + k.salt, 3, footprint * 0.7);
    const float finer = FractalNoise(lp * 2.1 + k.salt * 1.3, 2, footprint * 2.1);
    float weather = lerp(blobs, finer, 0.45 * k.detail);
    const float grouped = saturate(k.clumping * 2.0 - 1.0);
    if (grouped > 0.0)
        weather += (FractalNoise(lp * 0.15 + k.salt * 0.7, 2, footprint * 0.15) - 0.5) * grouped * 0.9;
    const float c = k.amount;
    const float threshold = 1.0 - (0.489 + c * (0.545 + c * (-0.774 + c * 0.502)));
    return smoothstep(threshold - 0.05, threshold + 0.3, weather);
}


// What a Clouds shader's settings over its layers say (not any one layer's): Edge Sharpness, the wind,
// the Cirrus's altitude, and whether the shader draws a volume (Clouds) or a flat layer (Clouds Simple).
struct CloudsShared
{
    float edgeSharpness;
    float windSpeed;
    float windDirection;    // degrees from the world's x towards its z
    float cirrusAltitude;   // kilometres; 0: no Cirrus
    bool flat;
};

// How a Density setting becomes the engine's density (CloudVolume.h: times CLOUD_EXTINCTION a metre):
// a hundredth, so Density 1 is soft, see-through cloud (2026-10-26: "Density baseline for me
// was 0.01, that should become the new 1"; at the old 1, light went about 20 m into a cloud, a solid
// lump with a surface).
#define CLOUD_LAYERS_DENSITY 0.01

// What one layer has at a point, before the noise: whether it's there, how far up its own cloud the
// point is (0 base, 1 top), how much of it reaches here, and its cloud's height in metres.
struct CloudsLayerHere
{
    float reach;
    float t;
    float cloudHeight;
    float height;   // (metres up the zone: the point's, or with `autoT`, the one chosen)
};

// One layer's cover and height at a point (no 3D noise but `slow`, read once for all the layers):
// CloudsKindDensity's first half. `mapAt` (metres): where its cover is in the cover map, x below
// -1e29: none. `autoT` 0 to 1: not at `height` but that far up the cloud there (the flat layer's
// look through it). reach 0: not here.
CloudsLayerHere CloudsLayerAt(CloudsKind k, float2 p, float2 along, float drift, float height, float thickness, float size, float footprint,
    float2 slow, float2 mapAt, int channel, float autoT)
{
    CloudsLayerHere here;
    here.reach = 0.0;
    here.t = 0.0;
    here.cloudHeight = 1.0;
    here.height = height;
    const float bandBase = k.bottom * thickness, bandTop = k.top * thickness;
    if (!(k.density > 0.0) || (autoT < 0.0 && (!(height >= bandBase) || !(height <= bandTop))))
        return here;
    const float2 lp = CloudsLayerPoint(p, along, drift, k.wind, k.stretch, k.size);
    const float lfp = footprint / k.size;
    // The cover looked up a little to one side, by slow 3D noise that changes with height: the
    // clouds' sides bulge and overhang in lobes instead of standing straight up as their outline
    // pushed up (towers were cylinders, their sides streaked top to bottom, 2026-10-25).
    const float2 aside = (slow - 0.5) * lerp(0.12, 0.35, k.puffiness);
    const float cover = mapAt.x > -1e29 ? CloudCoverRead(mapAt + aside * (size * k.size))[channel] : CloudsKindColumn(k, lp + aside, lfp, 0.0);
    if (!(cover > 0.0))
        return here;
    // Each cloud's height from its width and Height (sheets an eighth as tall as wide, towers taller
    // than wide), lower towards its thin edges and varying from cloud to cloud; at most the band. Its
    // base nearly level at the band's bottom; up from part way the cloud thins, so the shape carves it
    // into domes.
    const float vary = 0.55 + 0.45 * FractalNoise(lp * 0.9 + 3.1 + k.salt, 2, lfp);
    const float tall = size * k.size * lerp(0.08, 1.2, k.height) * sqrt(cover) * lerp(1.0, vary * 1.4, k.puffiness);
    here.cloudHeight = max(min(tall, bandTop - bandBase), 1.0);
    // (Less flat than it was: up to a seventh of the cloud's height, varying across it, the author
    // 2026-10-25: "a lot of the clouds have totally flat bottoms".)
    const float base = bandBase + 0.15 * here.cloudHeight * FractalNoise(lp * k.size * 1.2 + 11.0 + k.salt, 3, lfp * k.size * 1.2);
    if (autoT >= 0.0)
        here.height = base + autoT * here.cloudHeight;
    here.t = (here.height - base) / here.cloudHeight;
    if (!(here.t >= 0.0) || !(here.t <= 1.0))
        return here;
    const float profile = smoothstep(0.0, 0.1, here.t) * (1.0 - smoothstep(lerp(0.75, 0.3, k.puffiness), 1.0, here.t));
    here.reach = cover * profile;
    return here;
}

// The noise all the layers share at a point: read once, however many layers are there (each layer
// read its own until 2026-10-26, and each layer on cost as much as the first: "multiple layers of
// volumetric clouds are prohibitively expensive. 2ms per", the author). In kilometres, moving with the
// first layer on (`lead`), so a big cloud is made of many billows of about the same size.
struct CloudsNoise
{
    float4 shape;
    float lumps;
    float fine;   // (the fine noise's coarsest channel: where the base's billows hang down)
};

CloudsNoise CloudsNoiseAt(CloudsKind lead, float2 p, float2 along, float drift, float up, float t, float footprint, float detail, bool shadow)
{
    CloudsNoise n;
    const float2 lp = CloudsLayerPoint(p, along, drift, lead.wind, lead.stretch, lead.size);
    const float lfp = footprint / lead.size;
    // The space bent a little by slow noise so no two clouds share one shape; the tops a little
    // ahead (wind shear).
    float3 q = float3(lp.x, up / lead.size, lp.y) + float3(along.x, 0.0, along.y) * (0.15 * t);
    q += (CloudDetailNoise(q * 0.15, lfp * 0.15).rgb - 0.5) * 0.3;
    // The billows in kilometres, not in Cloud Sizes: a big cloud is made of many more billows of
    // about the same size, not a small cloud's few scaled up (2026-10-25: at Cloud Size 8.5,
    // "the broad, low frequency painterly look ... I'm looking for super fine high detail").
    const float3 qk = q * lead.size;
    const float fk = lfp * lead.size;
    n.shape = CloudShapeNoise(qk * 0.25, fk * 0.25);
    n.lumps = 0.5;
    n.fine = 0.5;
    if (!shadow)
    {
        // (Two reads of the fine noise, the second three times finer: curls about 30 m across on
        // billows about 300 m; each fades where it's finer than what's seen.)
        const float scale = lerp(1.5, 3.0, detail);
        const float4 fine = CloudDetailNoise(qk * scale, fk * scale);
        const float4 finer = CloudDetailNoise(qk * (scale * 3.1) + 0.53, fk * (scale * 3.1));
        n.lumps = (fine.r * 0.6 + fine.g * 0.25 + fine.b * 0.15) * 0.65 + (finer.r * 0.6 + finer.g * 0.25 + finer.b * 0.15) * 0.35;
        n.fine = fine.r;
    }
    return n;
}

// One layer's density from its cover and height (`here`) and the shared noise: CloudsKindDensity's
// second half, before its Density.
float CloudsLayerDensity(CloudsKind k, CloudsLayerHere here, CloudsNoise n, float edgeSharpness, bool shadow)
{
    const float4 shape = n.shape;
    const float t = here.t;
    // The body: the shape noise's heaps, smooth or (Puffiness) carved again by its cells; Detail moves
    // its weight from the big shapes to the small ones.
    const float cells = shape.g * 0.625 + shape.b * 0.25 + shape.a * 0.125;
    const float heaps = saturate((shape.r - (cells - 1.0)) / (2.0 - cells));
    float body = lerp(shape.r, heaps, k.puffiness);
    body = lerp(body, body * 0.5 + (shape.b * 0.6 + shape.a * 0.4) * 0.5, k.detail);
    // How far inside the cloud the point is (a remap, not yet cut to 0..1: below 0 outside): where
    // cover and profile are low only the body's highest parts, where high nearly all of it.
    float inside = (body - (1.0 - here.reach)) / max(here.reach, 1e-3);
    // Billows on billows: the fine noise's round cells added wherever the surface is, so lumps stand
    // out of lumps at every scale (2026-10-25: the references "have a really high level of
    // detail even at a distance"); turned inside out (Wispiness, and towards the base) for ragged
    // wisps. (Not for the sun's way through.)
    if (inside > -0.6 && !shadow)
    {
        const float wispy = saturate(k.wispiness + 0.4 * (1.0 - saturate(t * 4.0)));
        const float mid = shape.b * 0.6 + shape.a * 0.4;
        inside += (lerp(n.lumps, 1.0 - n.lumps, wispy) - 0.5) * lerp(0.5, 1.4, k.detail) + (mid - 0.5) * 0.9 * k.puffiness;
        // The underside lumpy, not a flat cut: in the lowest part the billows hang down where the
        // noise is high and the cloud is eaten away between them (2026-10-25: "the bottoms
        // of clouds feel like they're flat").
        const float low = 1.0 - smoothstep(0.0, 0.45, t);
        inside -= low * low * (0.6 - (n.fine * 0.6 + mid * 0.4)) * 2.5;
    }
    inside = saturate(inside);
    // Edge Sharpness: how fast the cloud thickens from its edge inwards. Ragged clouds are soft too:
    // torn wisps are thin veils, not white flakes with crisp edges. (At most it thickens over the
    // outer 0.4 of the body's range: 0.12 was a hard surface, 2026-10-24.)
    const float sharpness = edgeSharpness * (1.0 - 0.6 * k.wispiness);
    inside = saturate(inside / lerp(1.0, 0.4, sharpness));
    return inside * lerp(here.reach, sqrt(here.reach), sharpness);
}

// The four layers' density at a point `height` metres up the cloud zone (`thickness` deep), each
// layer's cover and height on its own and the 3D noise once for all (CloudsNoiseAt); in the engine's
// units (CLOUD_LAYERS_DENSITY). `mapped`: their cover from the engine's cover map.
float CloudsLayersDensity(CloudsKind kinds[4], CloudsShared s, float2 position, float time, float height, float thickness, float footprint,
    bool shadow, bool mapped)
{
    const float size = 1000.0;
    const float angle = radians(s.windDirection);
    const float2 along = float2(cos(angle), sin(angle));
    const float drift = s.windSpeed * time / size;
    const float2 p = position / size;
    const float fp = footprint / size;
    const float up = height / size;
    // The first layer on leads: the shared noise moves with it.
    int leadIndex = -1;
    for (int i = 0; i < 4; ++i)
        if (leadIndex < 0 && kinds[i].density > 0.0)
            leadIndex = i;
    if (leadIndex < 0)
        return 0.0;
    const CloudsKind lead = kinds[leadIndex];
    // Not in any layer's share of the zone: nothing here, no noise read.
    bool inBand = false;
    for (int b = 0; b < 4; ++b)
        inBand = inBand || (kinds[b].density > 0.0 && height >= kinds[b].bottom * thickness && height <= kinds[b].top * thickness);
    if (!inBand)
        return 0.0;
    // The bulges' slow noise, once (in the lead's units).
    const float2 leadPoint = CloudsLayerPoint(p, along, drift, lead.wind, lead.stretch, lead.size);
    const float4 slowNoise = CloudShapeNoise(float3(leadPoint.x, up / lead.size, leadPoint.y) * 0.3 + 0.37, fp / lead.size * 0.3);
    const float2 slow = float2(slowNoise.g, slowNoise.b);
    // (Each layer's cover map read where its clouds were when the map was made, back along the wind
    // by how far it has carried them since.)
    const float2 carried = mapped ? along * (s.windSpeed * (time - CloudCoverTime())) : float2(0.0, 0.0);
    CloudsLayerHere here[4];
    float weight = 0.0, t = 0.0, detail = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        const float2 mapAt = mapped ? position - carried * kinds[i].wind : float2(-1e30, 0.0);
        here[i] = CloudsLayerAt(kinds[i], p, along, drift, height, thickness, size, fp, slow, mapAt, i, -1.0);
        const float w = here[i].reach * kinds[i].density;
        weight += w;
        t += here[i].t * w;
        detail += kinds[i].detail * w;
    }
    if (!(weight > 0.0))
        return 0.0;
    const CloudsNoise n = CloudsNoiseAt(lead, p, along, drift, up, t / weight, fp, detail / weight, shadow);
    float density = 0.0;
    for (int i = 0; i < 4; ++i)
        if (here[i].reach > 0.0)
            density += kinds[i].density * CloudsLayerDensity(kinds[i], here[i], n, s.edgeSharpness, shadow);
    return density * CLOUD_LAYERS_DENSITY;
}

// The Cirrus: thin ice high up, broken into fine streaks by Wispiness (finer with Detail), as a flat
// layer's density (1 hides most of the sky behind).
float CloudsCirrusDensity(CloudsKind k, CloudsShared s, float2 position, float time, float footprint)
{
    if (!(k.density > 0.0))
        return 0.0;
    const float size = 1000.0;
    const float angle = radians(s.windDirection);
    const float2 along = float2(cos(angle), sin(angle));
    const float2 lp = CloudsLayerPoint(position / size, along, s.windSpeed * time / size, k.wind, k.stretch, k.size);
    const float lfp = footprint / size / k.size;
    const float cover = CloudsCirrusCover(k, lp, lfp);
    const float grain = FractalNoise(lp * lerp(3.0, 8.0, k.detail) + 5.3, 3, lfp * lerp(3.0, 8.0, k.detail));
    return cover * lerp(1.0, saturate(grain * 1.6 - 0.2), k.wispiness) * k.density * 0.5;
}

// A Clouds shader's answer, from its layers (`kinds`: Cumulus, Stratocumulus, Stratus, Wisps), its
// Cirrus and its settings over them: every question the engine asks (decision 0016: the cover map's,
// the Cirrus's, the column bound, the density in the slab), or, drawn flat (`s.flat`: Clouds Simple),
// the layer's density at a point of the flat layer: each layer's cloud seen through from below, how
// much light it stops (its density part way up its cloud times its height), so switching between
// the two shaders keeps the same clouds (2026-10-26: "switching shaders should just be
// swapping between it being volumetric or not"), and the Cirrus's.
void CloudLayersRun(CloudsKind kinds[4], CloudsKind cirrus, CloudsShared s, CloudInput input, inout CloudOutput o)
{
    const float size = 1000.0;
    const float angle = radians(s.windDirection);
    const float2 along = float2(cos(angle), sin(angle));
    const float drift = s.windSpeed * input.time / size;
    const float2 p = input.position / size;
    const float footprint = input.footprint / size;

    // The cover map's question (CloudInput.height -4, `covermap`): how much of the four layers' clouds
    // is over here, now (CloudsKindColumn; a channel each: Cumulus in density, the others in color), for
    // the engine to keep in its cover map.
    if (input.height < -3.5)
    {
        float cover[4];
        for (int i = 0; i < 4; ++i)
        {
            const CloudsKind k = kinds[i];
            cover[i] = k.density > 0.0
                ? CloudsKindColumn(k, CloudsLayerPoint(p, along, drift, k.wind, k.stretch, k.size), footprint / k.size, 0.0) : 0.0;
        }
        o.density = cover[0];
        o.color = float3(cover[1], cover[2], cover[3]);
        return;
    }
    if (s.flat)
    {
        // Each layer seen through from below: its density a third of the way up its cloud, times the
        // cloud's height there. (The flat layer has no slab: a cloud zone 2500 m deep, the Clouds
        // component's own default.)
        const float thickness = 2500.0;
        float depth = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            const CloudsKind k = kinds[i];
            if (!(k.density > 0.0))
                continue;
            const float2 lp = CloudsLayerPoint(p, along, drift, k.wind, k.stretch, k.size);
            const float4 slowNoise = CloudShapeNoise(float3(lp.x, 0.4, lp.y) * 0.3 + 0.37, footprint / k.size * 0.3);
            // (Its placement from the cover map when there is one: one read where working it out looked
            // at up to 25 clouds round the point; Clouds Simple's sky picture and shadows, 2026-10-26.)
            const float2 mapAt = CloudCoverReady()
                ? input.position - along * (s.windSpeed * (input.time - CloudCoverTime())) * k.wind : float2(-1e30, 0.0);
            // (Two heights through the cloud, averaged, as a ray through the volume sees its thinning
            // edges; one, for the sun's way through.)
            const int samples = input.shadow ? 1 : 2;
            float sum = 0.0, cloudHeight = 0.0;
            for (int j = 0; j < samples; ++j)
            {
                const float autoT = samples == 1 ? 0.4 : (j == 0 ? 0.25 : 0.6);
                const CloudsLayerHere here = CloudsLayerAt(k, p, along, drift, 0.0, thickness, size, footprint, float2(slowNoise.g, slowNoise.b),
                    mapAt, i, autoT);
                if (!(here.reach > 0.0))
                    continue;
                const CloudsNoise n = CloudsNoiseAt(k, p, along, drift, here.height / size, here.t, footprint, k.detail, input.shadow);
                // (Edges softer than the volume's: seen through from below, a volume's edge is a long way
                // through its thinning outside, which one layer has no room for.)
                sum += CloudsLayerDensity(k, here, n, s.edgeSharpness * 0.4, input.shadow);
                cloudHeight = here.cloudHeight;
            }
            depth += k.density * (sum / float(samples)) * CLOUD_LAYERS_DENSITY * CLOUD_EXTINCTION * cloudHeight * 0.35;
        }
        // (The flat layer's density: 1 hides 95% of the sky behind, c_CloudOpacity 3.)
        o.density = depth / 3.0 + CloudsCirrusDensity(cirrus, s, input.position, input.time, input.footprint);
        return;
    }

    // The high flat layer (CloudInput.height -3: where; -2: how much here): Cirrus.
    if (input.height < -2.5)
    {
        o.density = cirrus.density > 0.0 ? s.cirrusAltitude * 1000.0 : 0.0;
        return;
    }
    if (input.height < -1.5)
    {
        o.density = CloudsCirrusDensity(cirrus, s, input.position, input.time, input.footprint);
        return;
    }
    // The column query (CloudInput.height -1, decision 0016): the most the cloud can be anywhere over
    // here, within `footprint` metres: each layer's full Density wherever one of its clouds, widened
    // by that much, reaches (a layer's density is at most its Density), added up.
    if (input.height < 0.0)
    {
        float most = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            const CloudsKind k = kinds[i];
            if (!(k.density > 0.0))
                continue;
            const float lfp = footprint / k.size;
            const float2 lp = CloudsLayerPoint(p, along, drift, k.wind, k.stretch, k.size);
            if (CloudsKindColumn(k, lp, 0.0, lfp + 1e-4) > 0.0)
                most += k.density;
        }
        o.density = most * CLOUD_LAYERS_DENSITY;
        return;
    }
    if (!(input.thickness > 0.0))
    {
        o.density = 0.0;
        return;
    }
    // Each layer's cover from the engine's map when there is one (one read where working it out took
    // many).
    o.density = CloudsLayersDensity(kinds, s, input.position, input.time, input.height, input.thickness, input.footprint, input.shadow,
        CloudCoverReady());
}

#endif // RAY_CLOUD_LAYERS_HLSLI
