// RayEngine - the Terrain shader's layers (terrain T1, docs/plans/terrain.md, decision 0007),
// shared by the library's Terrain and any copy of it. A shader with `terrain` on its [Shader] line
// gets each layer's textures and numbers from the Terrain component's Layers, filled in by the
// engine (src/assets/ShaderHeader.h, kTerrainLayers); `TerrainLayers` (generated) says where they
// are in its block, and TerrainSurface does the work:
//
// - Layers stack in order, as in Photoshop or Gaea: layer 0 covers the whole terrain, and each layer
//   above it covers what is below where its Weight Map is white.
// - Where a layer meets the ones below, its Height Map decides (Height Blend): its high parts
//   (stones, ridges) show first, so rock pokes through dirt instead of fading into it. Without a
//   height map it crossfades.
// - Textures are laid on in metres (Tiling: how many metres one repeat covers), from above, and
//   from the sides on steep slopes (triplanar), so cliffs don't stretch. They are laid in the
//   terrain's own metres (from its corner), so they stay put when the terrain moves and stay sharp
//   however far from the world's origin it is.
// - Parallax (each layer's Parallax Depth, in metres): the blended height of the two layers that
//   show most makes the ground look carved, for what the camera sees directly (it stops where the
//   bumps are smaller than a texel, as the library's Parallax does).
// - Rays that aren't the camera's get a lean version (TerrainSurface).
//
// Seen from above, a terrain's images lie with +X to the right and -Z up (the engine is
// right-handed: TerrainContent.h), so the top projection's image top is -Z.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_TERRAIN_HLSLI
#define RAY_TERRAIN_HLSLI

// Each layer's properties, in this order, eight words apart (ShaderHeader.h, kTerrainLayerFields),
// after LayerCount, TerrainWidth and TerrainLength.
#define TERRAIN_LAYER_WORDS 9
#define TERRAIN_MAX_LAYERS 8

struct TerrainLayers
{
    uint firstWord;     // layer 0's Color Map
    uint count;         // how many layers (at most TERRAIN_MAX_LAYERS)
    float2 size;        // the terrain's width and length, metres
};

TerrainLayers MakeTerrainLayers(uint countWord)
{
    TerrainLayers l;
    l.count = min(uint(max(SurfaceFloat(countWord), 0.0)), uint(TERRAIN_MAX_LAYERS));
    l.size = float2(max(SurfaceFloat(countWord + 1), 0.001), max(SurfaceFloat(countWord + 2), 0.001));
    l.firstWord = countWord + 3;
    return l;
}

struct TerrainLayer
{
    SurfaceTexture color;
    SurfaceTexture normal;
    SurfaceTexture roughness;   // single-value maps: the channel the layer picked (TextureChannel)
    SurfaceTexture metallic;
    SurfaceTexture height;
    SurfaceTexture weight;
    float tiling;           // metres one repeat of the textures covers
    float heightBlend;      // 0 crossfade, 1 the height map decides sharply
    float parallaxDepth;    // metres the height map's black goes down (0: flat)
};

// Layer `index` of a Terrain's layers (0 the bottom one): its textures and numbers (above).
TerrainLayer ReadTerrainLayer(TerrainLayers layers, uint index)
{
    const uint w = layers.firstWord + index * TERRAIN_LAYER_WORDS;
    TerrainLayer l;
    l.color = MakeSurfaceTexture(SurfaceInt(w + 0), float4(1.0, 1.0, 1.0, 1.0));
    l.normal = MakeSurfaceTexture(SurfaceInt(w + 1), float4(0.5, 0.5, 1.0, 1.0));
    l.roughness = MakeSurfaceTexture(SurfaceInt(w + 2), float4(1.0, 1.0, 1.0, 1.0));
    l.metallic = MakeSurfaceTexture(SurfaceInt(w + 8), float4(1.0, 1.0, 1.0, 1.0));
    l.height = MakeSurfaceTexture(SurfaceInt(w + 3), float4(1.0, 1.0, 1.0, 1.0));
    l.weight = MakeSurfaceTexture(SurfaceInt(w + 4), float4(0.0, 0.0, 0.0, 0.0));
    l.tiling = max(SurfaceFloat(w + 5), 0.01);
    l.heightBlend = saturate(SurfaceFloat(w + 6));
    l.parallaxDepth = max(SurfaceFloat(w + 7), 0.0);
    return l;
}

// The projections a layer's textures are laid on with: from above (Y), and from the sides (X, Z)
// on steep slopes. One has its texture coordinates in metres and the directions its texture's
// right (+U) and top run in the world.
struct TerrainProjection
{
    float2 metres;      // texture coordinates in metres (+V down the image, as every texture)
    float3 right;       // world direction of the texture's +U
    float3 up;          // world direction of the image's top
};

// All three at a hit: how much of each (from above, facing X, facing Z), and where the hit is in
// the terrain's own metres (across from its texture coordinates, which span it; up from the
// world's height). Each projection is worked out when it is read (TerrainProjectionAt), so the
// loops over them stay loops: the shader stays small, which every surface shader shares.
struct TerrainProjections
{
    float3 weight;
    float3 local;
    float2 facing;      // which way the slope faces along X and Z (+1 or -1)
};

// How much of each projection, from the surface's normal: from above until the slope gets steep,
// then the sides; `sharpness` narrows the band where they blend.
TerrainProjections MakeTerrainProjections(SurfaceInput input, TerrainLayers layers, float sharpness)
{
    const float3 normal = input.normal;
    float3 w = pow(abs(normal), max(sharpness, 1.0));
    w /= max(w.x + w.y + w.z, 1e-6);
    // (A weight too small to see is dropped, so most of the terrain reads one projection.)
    w = select(w < 0.02, float3(0.0, 0.0, 0.0), w);
    w /= max(w.x + w.y + w.z, 1e-6);
    TerrainProjections ps;
    ps.weight = float3(w.y, w.x, w.z);
    ps.local = float3(input.uv.x * layers.size.x, input.position.y, input.uv.y * layers.size.y);
    ps.facing = float2(normal.x >= 0.0 ? 1.0 : -1.0, normal.z >= 0.0 ? 1.0 : -1.0);
    return ps;
}

TerrainProjection TerrainProjectionAt(TerrainProjections ps, uint i)
{
    TerrainProjection p;
    const float x = ps.local.x, y = ps.local.y, z = ps.local.z;
    if (i == 0)   // from above: +X right, -Z up the image
    {
        p.metres = float2(x, z);
        p.right = float3(1.0, 0.0, 0.0);
        p.up = float3(0.0, 0.0, -1.0);
    }
    else if (i == 1)   // a slope facing +X or -X, seen from that side
    {
        p.metres = float2(-ps.facing.x * z, -y);
        p.right = float3(0.0, 0.0, -ps.facing.x);
        p.up = float3(0.0, 1.0, 0.0);
    }
    else   // facing +Z or -Z
    {
        p.metres = float2(ps.facing.y * x, -y);
        p.right = float3(ps.facing.y, 0.0, 0.0);
        p.up = float3(0.0, 1.0, 0.0);
    }
    return p;
}

// `input` reading a texture at `metres / tiling`: the detail level moved to match (ray cones: the
// level follows texture units per metre).
SurfaceInput TerrainAt(SurfaceInput input, float2 metres, float tiling)
{
    SurfaceInput at = input;
    const float uvPerMetre = 1.0 / tiling;
    if (input.uvPerMetre > 0.0)
        at.textureLod = input.textureLod + log2(uvPerMetre / input.uvPerMetre);
    at.uv = metres * uvPerMetre;
    at.uvPerMetre = uvPerMetre;
    return at;
}

// A texture read through the projections, blended. `shift`: the parallax offset, in metres, for
// the projection from above.
float4 TerrainSample(SurfaceTexture map, SurfaceInput input, TerrainProjections ps, float2 shift, float tiling)
{
    if (map.index < 0)
        return map.fallback;
    float4 sum = 0.0;
    [loop] for (uint i = 0; i < 3; ++i)
    {
        const float w = ps.weight[i];
        if (!(w > 0.0))
            continue;
        const TerrainProjection p = TerrainProjectionAt(ps, i);
        sum += w * SampleTexture(map, TerrainAt(input, p.metres + (i == 0 ? shift : float2(0.0, 0.0)), tiling));
    }
    return sum;
}

// The surface's frame for a projection: its right laid onto the surface, and its up along the
// image's top.
void TerrainFrame(float3 n, TerrainProjection p, out float3 right, out float3 up)
{
    right = p.right - n * dot(n, p.right);
    right = dot(right, right) > 1e-8 ? normalize(right) : p.right;
    up = cross(n, right);
    up = dot(up, p.up) < 0.0 ? -up : up;
}

// A normal map read through the projections: each projection's tangent-space normal (OpenGL-style,
// green towards the image's top) turned into the world with that projection's frame, then blended.
float3 TerrainNormal(SurfaceTexture map, SurfaceInput input, TerrainProjections ps, float2 shift, float tiling)
{
    if (map.index < 0)
        return input.normal;
    const float3 n = input.normal;
    float3 sum = 0.0;
    [loop] for (uint i = 0; i < 3; ++i)
    {
        const float w = ps.weight[i];
        if (!(w > 0.0))
            continue;
        const TerrainProjection p = TerrainProjectionAt(ps, i);
        const float3 t = NormalMapDirection(SampleTexture(map, TerrainAt(input, p.metres + (i == 0 ? shift : float2(0.0, 0.0)), tiling)).xyz);
        float3 right, up;
        TerrainFrame(n, p, right, up);
        sum += w * (right * t.x + up * t.y + n * t.z);
    }
    return dot(sum, sum) > 1e-12 ? normalize(sum) : n;
}

// A layer's Weight Map at the hit: it spans the terrain (its texture coordinates), read short of
// its outer half texel so the terrain's edges don't blend with the opposite side (the material
// sampler repeats).
float TerrainWeight(SurfaceTexture map, SurfaceInput input)
{
    if (map.index < 0)
        return map.fallback.r;
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(map.index))];
    uint width, height, levels;
    image.GetDimensions(0, width, height, levels);
    const float2 edge = 0.5 / float2(max(width, 1u), max(height, 1u));
    SurfaceInput at = input;
    at.uv = clamp(input.uv, edge, 1.0 - edge);
    return SampleTexture(map, at).r;
}

// How much of a layer shows over the ones below at a point, from its weight (0 to 1) and its height
// map's reading there: with Height Blend, its high parts first.
float TerrainCover(float weight, float height, bool hasHeight, float heightBlend)
{
    if (!hasHeight || heightBlend <= 0.0)
        return saturate(weight);
    const float b = heightBlend * 8.0;
    return saturate(weight * (1.0 + b) - (1.0 - height) * b);
}

// A heightfield for the parallax march (surface/Parallax.h): the two layers that show most at the
// hit, blended by how much each shows there, read from above at `metres`.
struct TerrainHeights
{
    SurfaceInput input;
    SurfaceTexture map0, map1;
    float2 tiling;
    float2 amount;      // (0 for an unused one)
    float Height(float2 metres)
    {
        float h = amount.x * SampleChannel(map0, TerrainAt(input, metres, tiling.x));
        if (amount.y > 0.0)
            h += amount.y * SampleChannel(map1, TerrainAt(input, metres, tiling.y));
        return h;
    }
};

// The parallax shift (metres, for the projection from above) of the blended height of the two
// layers that show most, or 0 where the bumps would be smaller than half a texel of their height
// maps at the detail this ray reads them (far away, mostly).
float2 TerrainParallax(SurfaceInput input, TerrainLayers layers, TerrainProjections ps)
{
    // Nothing to do unless some layer has depth (only its numbers read).
    float deepest = 0.0;
    [loop] for (uint k = 0; k < layers.count; ++k)
        deepest = max(deepest, SurfaceFloat(layers.firstWord + k * TERRAIN_LAYER_WORDS + 7));
    if (!(deepest > 0.0))
        return 0.0;

    // How much each layer shows at the hit (as TerrainSurface works it out, without parallax),
    // keeping the two that show most and have height maps.
    TerrainHeights heights;
    heights.input = input;
    heights.map0 = MakeSurfaceTexture(-1, float4(1.0, 1.0, 1.0, 1.0));
    heights.map1 = heights.map0;
    heights.tiling = 1.0;
    heights.amount = 0.0;
    float2 depths = 0.0;
    float remaining = 1.0;
    [loop] for (int i = int(layers.count) - 1; i >= 0 && remaining > 0.001; --i)
    {
        const TerrainLayer l = ReadTerrainLayer(layers, uint(i));
        float cover = 1.0;
        if (i > 0)
        {
            const float weight = TerrainWeight(l.weight, input);
            if (weight <= 0.0)
                continue;
            const bool hasHeight = HasTexture(l.height);
            const float height = hasHeight ? TextureChannel(l.height, TerrainSample(l.height, input, ps, 0.0, l.tiling)) : 1.0;
            cover = TerrainCover(weight, height, hasHeight, l.heightBlend);
        }
        const float amount = cover * remaining;
        remaining -= amount;
        if (!HasTexture(l.height) || amount <= heights.amount.y)
            continue;
        if (amount > heights.amount.x)
        {
            heights.map1 = heights.map0; heights.tiling.y = heights.tiling.x; heights.amount.y = heights.amount.x; depths.y = depths.x;
            heights.map0 = l.height; heights.tiling.x = l.tiling; heights.amount.x = amount; depths.x = l.parallaxDepth;
        }
        else
        {
            heights.map1 = l.height; heights.tiling.y = l.tiling; heights.amount.y = amount; depths.y = l.parallaxDepth;
        }
    }
    const float total = heights.amount.x + heights.amount.y;
    if (!(total > 0.05))
        return 0.0;
    heights.amount /= total;
    const float depth = dot(heights.amount, depths);

    // From above: the surface's frame for the projection from above.
    const TerrainProjection above = TerrainProjectionAt(ps, 0);
    float3 right, up;
    TerrainFrame(input.normal, above, right, up);
    const float3 toViewer = -input.rayDirection;
    const float3 view = float3(dot(toViewer, right), dot(toViewer, up), dot(toViewer, input.normal));
    Texture2D image = t_BindlessTextures[NonUniformResourceIndex(uint(heights.map0.index))];
    uint width, heightTexels, levels;
    image.GetDimensions(0, width, heightTexels, levels);
    const float lod = RayConeTextureLod(TerrainAt(input, above.metres, heights.tiling.x).textureLod, float(width), float(heightTexels));
    const float texelMetres = exp2(lod) / float(max(width, heightTexels)) * heights.tiling.x;
    if (!(depth > 0.0) || !(view.z > 0.0) || depth * min(length(view.xy) / view.z, 8.0) < 0.5 * texelMetres)
        return 0.0;
    return ParallaxMarch(heights, above.metres, normalize(view), depth) - above.metres;
}

// The whole surface: layers stacked by their weights and heights, read through the projections,
// carved by parallax. `sharpness`: how quickly slopes switch to the side projections (1 soft, 16
// sharp). `parallax`: off skips the carving everywhere.
//
// One pass from the top layer down, each covering what's left below it, reading only the layers
// that show (it stops once the ground is covered). Rays that aren't the camera's (bounces off rough
// surfaces: SurfaceInput.cameraRay) get a lean version, as their details only blur into the light
// they bring: one projection, no normal maps, no height blending, no parallax.
void TerrainSurface(SurfaceInput input, TerrainLayers layers, float sharpness, bool parallax, inout SurfaceOutput o)
{
    if (layers.count == 0)
        return;   // (no layers: the shader's own default)

    TerrainProjections ps = MakeTerrainProjections(input, layers, sharpness);
    const bool lean = !input.cameraRay;
    if (lean)
    {
        // Only the projection that counts most.
        const float3 w = ps.weight;
        ps.weight = w.x >= w.y && w.x >= w.z ? float3(1.0, 0.0, 0.0) : w.y >= w.z ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
    }
    const float2 shift = !lean && parallax && ps.weight.x > 0.5 && input.uvPerMetre > 0.0 ? TerrainParallax(input, layers, ps) : 0.0;

    float3 baseColor = 0.0;
    float roughness = 0.0, metallic = 0.0;
    float3 normal = 0.0;
    float remaining = 1.0;
    [loop] for (int i = int(layers.count) - 1; i >= 0 && remaining > 0.001; --i)
    {
        const TerrainLayer l = ReadTerrainLayer(layers, uint(i));
        float cover = 1.0;   // (layer 0: everywhere)
        if (i > 0)
        {
            const float weight = TerrainWeight(l.weight, input);
            if (weight <= 0.0)
                continue;
            const bool hasHeight = !lean && HasTexture(l.height);
            const float height = hasHeight ? TextureChannel(l.height, TerrainSample(l.height, input, ps, shift, l.tiling)) : 1.0;
            cover = TerrainCover(weight, height, hasHeight, l.heightBlend);
            if (cover <= 0.0)
                continue;
        }
        const float amount = cover * remaining;
        remaining -= amount;
        baseColor += amount * TerrainSample(l.color, input, ps, shift, l.tiling).rgb;
        // Roughness and metallic: one read when they share a texture (packed by the engine, or an ORM in both).
        const float4 rough = HasTexture(l.roughness) ? TerrainSample(l.roughness, input, ps, shift, l.tiling) : 1.0;
        const float4 metal = SameTexture(l.metallic, l.roughness) ? rough
                           : HasTexture(l.metallic) ? TerrainSample(l.metallic, input, ps, shift, l.tiling) : 0.0;
        roughness += amount * (HasTexture(l.roughness) ? TextureChannel(l.roughness, rough) : 0.8);
        metallic += amount * (HasTexture(l.metallic) ? TextureChannel(l.metallic, metal) : 0.0);
        normal += amount * (lean ? input.normal : TerrainNormal(l.normal, input, ps, shift, l.tiling));
    }
    o.baseColor = baseColor;
    o.roughness = roughness;
    o.metallic = metallic;
    if (dot(normal, normal) > 1e-12)
    {
        float3 n = normalize(normal);
        // Never past the triangle's own side (as SampleNormal): rays would leave through the ground.
        const float below = dot(n, input.geometryNormal);
        if (below < 0.05)
            n = normalize(n + input.geometryNormal * (0.05 - below));
        o.normal = n;
    }
}

#endif // RAY_TERRAIN_HLSLI
