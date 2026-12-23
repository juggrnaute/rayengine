// RayEngine - the surface contract (decision 0004, docs/shaders.md): what a surface shader gets
// (SurfaceInput) and what it fills in (SurfaceOutput), and the helpers it reads textures with.
// A shader never lights anything: the engine's shading models (SurfaceShading.hlsli) turn its
// outputs into what the lighting uses, the same for every shader.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SURFACE_HLSLI
#define RAY_SURFACE_HLSLI

// The shading models (decision 0004): the lighting part, owned by the engine. A shader's header
// names one ("model Standard").
#define SHADING_MODEL_STANDARD 0
#define SHADING_MODEL_TRANSLUCENT 1   // thin surfaces light comes through: leaves, paper, cloth (S4b)
#define SHADING_MODEL_CLOTH 3         // fabric: a soft sheen instead of a reflection, light through thin ones (decision 0026)
#define SHADING_MODEL_SKIN 4          // light goes in and comes out somewhere else: skin, wax, marble (decision 0027)
#define SHADING_MODEL_HAIR 5          // a strand of hair or fur (decision 0029)
#define SHADING_MODEL_HAIR_SIMPLE 6   // hair cards: flat strips with strands painted on them (decision 0029)
#define SHADING_MODEL_TRANSPARENT 2   // see-through, bending the light: glass, water, ice, gems (S5)

// Where the ray hit, as the shader sees it.
struct SurfaceInput
{
    float3 position;        // world space, metres
    float3 geometryNormal;  // the triangle's, world space, facing the ray
    float3 normal;          // the mesh's smooth normal there, world space, facing the ray
    float2 uv;              // the mesh's first texture coordinates (0 when it has none)
    float3 rayDirection;    // the ray that hit, travelling towards the surface (unit length)
    float  textureLod;      // the engine's: how much texture the ray's footprint covers (SampleTexture uses it)
    float4 tangent;         // the engine's: world space, along +U (xyz), and the bitangent's sign (w); 0: none
    float  time;            // seconds, for things that move (drifting clouds, water, wind); see docs/shaders.md
    float  uvPerMetre;      // the engine's: how far the texture coordinates go per metre of surface there (Parallax)
    bool   cameraRay;       // the engine's: true for what the camera sees (directly, or through mirrors and
                            // glass); false for bounces off rough surfaces, whose light only shows the
                            // surface blurred: a shader can skip fine detail there (normal maps, parallax)
};

// What the shader works out. DefaultSurfaceOutput fills every field first, so a shader sets only
// what it needs.
struct SurfaceOutput
{
    float3 baseColor;       // linear; for metals, the colour of the reflection
    float  roughness;       // 0 mirror-smooth to 1 fully rough
    float  metallic;        // 0 non-metal to 1 metal (in between only where they blend)
    float  specular;        // non-metals' reflectance: 0.5 is the usual 4% (F0 = 0.08 x specular)
    float3 normal;          // world space, unit length (SampleNormal); the smooth normal by default
    float3 emission;        // light the surface gives off, linear, any brightness
    float  opacity;         // 1 solid (Cutout reads the Opacity function instead)
    float3 transmission;    // Translucent, Cloth and HairSimple: the colour of the light from behind that comes through (0 to 1);
                            // Transparent: the colour light takes going through (thin: one pass;
                            // solid: after transmissionDistance inside)
    float  ior;             // Transparent: index of refraction (1.5 glass, 1.33 water, 1.31 ice, 2.42 diamond)
    float  transmissionDistance;   // Transparent, solid: metres inside before light has the `transmission` colour
    float3 scattering;      // Transparent, solid: of the light the inside takes out of a beam, the share it
                            // scatters rather than absorbs, per colour (0 none: glass; water's turquoise
                            // glow, water/WaterLight.h)
    bool   thin;            // Transparent: a thin sheet (a window pane as one quad): no bending, no depth
    float3 sheen;           // Cloth: the colour and strength of the light its fibres catch at the edges (0 none);
                            // `roughness` is how wide it spreads (0.2 a sharp rim: velvet; 1 an even haze: wool)
    float3 scatterDistance; // Skin: how far light spreads under the surface before it comes out, metres, per colour
                            // (skin: red about 0.0037, green 0.0014, blue 0.0007)
    float  hairRoughnessAround;   // Hair: how widely light spreads round the strand, 0 to 1 (`roughness` is along it)
    float  hairTilt;        // Hair: how far the strand's scales lean towards its tip, radians (a person's: about 0.035)
    float3 hairDirection;   // HairSimple: the way the strands on the card run, root to tip, world space (down the texture by default)
    float  shine;           // HairSimple: how strong the highlights are, 0 none to 1 real hair's (the default)
    float  coat;            // Standard: a clear lacquer layer on top, 0 none to 1 full (car paint, varnish; S6)
    float  coatRoughness;   // Standard: how rough the coat is (0 mirror-smooth)
    // Transparent: an opaque, rough layer over part of the surface (water W2: foam; frost or dirt on
    // glass), surface/Cover.h. Where it covers, the camera sees the layer, lit as a rough surface.
    float  cover;           // 0 none to 1 all (crest foam)
    float3 coverColor;      // its colour, linear (foam: about 0.9)
    float  coverShore;      // metres: it also gathers where the water under the point is shallower than this (0: not)
    float  coverBreakup;    // 0 to 1: the pattern the shore's cover breaks up by (low first: blotches)
};

// What a Sky shader (model Sky, lights and sky K3) is given: `float3 Sky(SkyInput input)` returns
// the sky's light coming from `direction`, linear, on the same scale as `atmosphere` (the Sky
// component's Intensity multiplies it after). The sun's disc isn't drawn by the shader: it is
// the Directional Light, added by the engine wherever the sky is seen.
struct SkyInput
{
    float3 direction;       // world space, unit length, from the viewer out to the sky (+Y up)
    float3 sunDirection;    // towards the sun (the Directional Light); 0 when there is none
    float3 sunColor;        // the sun's light as it reaches the ground (through the air): its
                            // colour times its intensity; 0 when there is none or it is below the horizon
    float3 atmosphere;      // Earth's sky in this direction for this sun (the engine's own sky,
                            // from the Sky component's Haze and Ground Colour): use it, tint it, or ignore it
    float  time;            // seconds, as SurfaceInput.time (the shader needs `animated` to move)
    float  pixelAngle;      // the angle a pixel covers along this direction, radians: SkyDetail keeps what
                            // it draws at least this wide, or it flickers (in Sky: a texel of the sky's map)
};

// What a Clouds shader (model Clouds, lights and sky K4a) is given: `void Clouds(CloudInput input,
// inout CloudOutput o)` says how much cloud there is at a point of the cloud layer, a flat layer at
// the Clouds component's Altitude. The engine does the rest from it: the light through the cloud
// from the sun (stepping towards it through the layer, so thick clouds get dark bellies and bright
// edges), the sky's light on it, its shadows on the ground, how it fades into the haze far away.
struct CloudInput
{
    float2 position;        // metres on the layer: x along the world's x, y along the world's z
    float  time;            // seconds, as SurfaceInput.time (the shader needs `animated` to move)
    float  footprint;       // metres a pixel covers there: detail finer than about two of these only
                            // shimmers, so leave it out (the Noise helpers take it); 0: keep everything
    bool   shadow;          // asked for the sun's way through the cloud (its shadow, its light): fine
                            // detail can be skipped there
    float  height;          // `volumetric` shaders (decision 0016): metres above the clouds' Altitude,
                            // 0 to `thickness`; 0 for a flat layer
    float  thickness;       // `volumetric` shaders: how deep the clouds' slab is (the Clouds component's
                            // Thickness), metres; 0 for a flat layer
};

struct CloudOutput
{
    float  density;         // 0: clear sky; 1: a cloud you can't see through; more: thicker still
                            // (darker underneath, darker shadows)
    float3 color;           // what the cloud does to light: 1 white (the default), less tints and darkens it
};

// What a shader's `Lean` function is given (Deform D1, docs/plans/deform.md; `lean` on its
// [Shader] line): `float3 Lean(LeanInput input)` returns how the whole object tilts, as how far its
// top moves per metre of height, in world space (0: upright; 0.2 leans 20 cm per metre). The engine
// turns that into a rotation about the object's pivot (at most 45 degrees), every frame, for every
// instance of every mesh with the material, cheaply at any count: the lean of grass clumps, bushes
// and signs in the wind. Usually `return LeanWithWind(input.wind, LeanStrength, Stiffness);`.
struct LeanInput
{
    float3 pivot;           // the instance's origin, world space (where it is anchored)
    float3 up;              // the instance's up axis, world space, unit length
    float  height;          // the instance's scale along its up axis (1 as imported)
    float  time;            // seconds, as SurfaceInput.time
    float3 wind;            // the scene's wind at the pivot, now: WindAt(pivot, time) (surface/Wind.hlsli)
};

// A vertex a shader's `Deform` function moves (Deform D2, docs/plans/deform.md; `deform` on its
// [Shader] line): `void Deform(inout DeformVertex v, DeformInput input)` changes the vertex, in the
// mesh's own space (y up, metres, the pivot at the origin: a vertex's height above the pivot is
// v.position.y). Every ray then sees the moved mesh: its shadows, reflections and bounce light.
// It runs every frame for every vertex, in a few copies of the mesh that its instances share, or,
// with the material's Per Instance on, in each instance's own copy (docs/shaders.md, "Moving
// vertices").
struct DeformVertex
{
    float3 position;        // as imported (each frame starts again from there)
    float3 normal;          // unit length; turn it with the surface, or lighting stays as it was
    float4 tangent;         // along +U (xyz) and the bitangent's sign (w); 0 when the mesh has none
    float2 uv;              // the first texture coordinates (a mesh without any: not kept); a shader
                            // may set them (the Water shader: the still water's point, x and z, so
                            // its Surface reads where each pixel's water came from: SurfaceInput.uv)
};

struct DeformInput
{
    float2 uv;              // the vertex's first texture coordinates (0 when it has none)
    float3 worldPosition;   // where the vertex is in the world: exact with Per Instance; shared copies
                            // have no single instance, so each stands in at its own place in the wind field
    float  time;            // seconds, as SurfaceInput.time
    float3 wind;            // the wind there, now: WindAt(worldPosition, time) (surface/Wind.hlsli)
    float  phase;           // 0 to 1: which copy this is, to set copies apart (0 with a single copy;
                            // Per Instance: a number of the instance's own, the same every session)
    float3x3 objectToWorld; // the instance's rotation and scale (Per Instance; identity for shared
    float3x3 worldToObject; // copies), and its inverse: for moving the vertex in the world (MoveInWorld)
    float3 boundsMin;       // the mesh's own bounds, in its space: a tree's height and crown (TreeSway)
    float3 boundsMax;
    float3 origin;          // where the mesh's pivot stands in the world (as worldPosition: a shared copy's stand-in)
    uint   vertexCount;     // the mesh's vertices: with the bounds, how far apart they are on a flat grid (water)
};

// Moves a vertex by `offset` in the world (metres) and gives it `worldNormal`, whatever its
// instance's rotation and scale: for shaders that work in the world, like waves. The
// tangent is turned to lie on the new surface.
void MoveInWorld(inout DeformVertex v, DeformInput input, float3 offset, float3 worldNormal)
{
    v.position += mul(input.worldToObject, offset);
    // A normal goes back by the transpose of the forward matrix (the engine brings it out again by
    // the inverse-transpose), so it is the world normal asked for.
    const float3 n = mul(worldNormal, input.objectToWorld);
    v.normal = dot(n, n) > 0.0 ? normalize(n) : v.normal;
    if (dot(v.tangent.xyz, v.tangent.xyz) > 0.0)
    {
        const float3 t = mul(input.objectToWorld, v.tangent.xyz);
        const float3 onSurface = t - worldNormal * dot(worldNormal, t);
        if (dot(onSurface, onSurface) > 1e-12)
            v.tangent.xyz = normalize(mul(input.worldToObject, onSurface));
    }
}

SurfaceOutput DefaultSurfaceOutput(SurfaceInput input)
{
    SurfaceOutput o;
    o.baseColor = 1.0;
    o.roughness = 0.5;
    o.metallic = 0.0;
    o.specular = 0.5;
    o.normal = input.normal;
    o.emission = 0.0;
    o.opacity = 1.0;
    o.transmission = 0.0;
    o.ior = 1.5;
    o.transmissionDistance = 1.0;
    o.scattering = 0.0;
    o.thin = false;
    o.sheen = 0.0;
    o.scatterDistance = float3(0.00367, 0.00137, 0.00068);
    o.hairRoughnessAround = 0.3;
    o.hairTilt = 0.035;
    o.hairDirection = dot(input.tangent.xyz, input.tangent.xyz) > 0.0 ? cross(input.normal, input.tangent.xyz) * input.tangent.w : float3(0.0, 1.0, 0.0);
    o.shine = 1.0;
    o.coat = 0.0;
    o.coatRoughness = 0.1;
    o.cover = 0.0;
    o.coverColor = 0.9;
    o.coverShore = 0.0;
    o.coverBreakup = 0.5;
    return o;
}

// A texture property: which texture (-1 none) and what reading it gives when there's none (a
// [Property] texture's default: white, black or a flat normal).
struct SurfaceTexture
{
    int index;
    float4 fallback;
    uint channel;       // a single-value map's channel (0 red .. 3 alpha): SampleChannel reads it
    bool invert;        // read inverted (a smoothness map as roughness)
};

// Whether a texture property is set (a material picked a texture for it).
bool HasTexture(SurfaceTexture map)
{
    return map.index >= 0;
}

// (A texture's word in the block: its index, and a `channel` property's channel and invert in the
// top bits: src/assets/SurfaceShaders.h, TextureWord.)
SurfaceTexture MakeSurfaceTexture(int word, float4 fallback)
{
    SurfaceTexture t;
    t.index = word < 0 ? -1 : int(uint(word) & 0x0FFFFFFFu);
    t.fallback = fallback;
    t.channel = word < 0 ? 0u : (uint(word) >> 28) & 3u;
    t.invert = word >= 0 && ((uint(word) >> 30) & 1u) != 0u;
    return t;
}

// A single-value map's value from a reading of its texture (SampleTexture's): the channel the material
// picked for it, inverted if it asked (white, 1, when no texture is set). For reading two maps that may
// share a texture with one read, as roughness and metallic from an ORM.
float TextureChannel(SurfaceTexture map, float4 value)
{
    if (map.index < 0)
        return map.fallback.r;
    const float v = map.channel == 0u ? value.r : map.channel == 1u ? value.g : map.channel == 2u ? value.b : value.a;
    return map.invert ? 1.0 - v : v;
}

// Whether two textures are the same texture (the engine packs a material's roughness, metallic and
// height maps into one, so they usually are): read it once.
bool SameTexture(SurfaceTexture a, SurfaceTexture b)
{
    return a.index >= 0 && a.index == b.index;
}

// A colour temperature's place on the Planckian locus (Kim et al.'s fit), as linear sRGB at Y = 1:
// TemperatureColour's working, before it is made white at 6,500 K.
float3 PlanckianColour(float kelvin)
{
    // Its place on the Planckian locus (Kim et al.'s fit) as CIE xy, at Y = 1, in linear sRGB.
    const float t = clamp(kelvin, 1700.0, 25000.0);
    const float t2 = t * t, t3 = t2 * t;
    const float x = t <= 4000.0 ? -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910
                                : -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;
    const float x2 = x * x, x3 = x2 * x;
    const float y = t <= 2222.0 ? -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683
                  : t <= 4000.0 ? -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867
                                : 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
    const float X = x / y, Z = (1.0 - x - y) / y;
    return float3(3.2406 * X - 1.5372 - 0.4986 * Z, -0.9689 * X + 1.8758 + 0.0415 * Z, 0.0557 * X - 0.2040 + 1.0570 * Z);
}

// A colour temperature (Kelvin) as a colour: what a glowing body that hot gives off, as white is at
// 6,500 K (daylight): 1,900 K a candle, 2,700 K a household bulb, 4,000 K an office, 10,000 K and up a
// clear blue sky. Its brightness is 1 (luminance), so multiplying by it changes only the hue: an
// emission's colour, `Emission * TemperatureColour(EmissionTemperature)`. Held within 1,700 to 25,000.
// (The lights' Temperature is the same: src/render/ColourTemperature.cpp, kept in step by hand.)
float3 TemperatureColour(float kelvin)
{
    const float3 c = max(PlanckianColour(kelvin) / PlanckianColour(6500.0), 0.0);
    const float luminance = dot(c, float3(0.2126, 0.7152, 0.0722));
    return luminance > 0.0 ? c / luminance : float3(1.0, 1.0, 1.0);
}

// The engine provides, before any shader (SceneAccess.hlsli):
//   float4 SampleTexture(SurfaceTexture map, SurfaceInput input)
//     a texture at the hit. Shaders read textures only through it and SampleNormal: a ray has no
//     screen derivatives, so the engine picks the detail level from the ray's footprint (ray cones,
//     RayCone.h): far away and at grazing angles, a smaller mip, so textures don't sparkle.
//   float SampleChannel(SurfaceTexture map, SurfaceInput input)
//     a single-value map (a `channel` property: roughness, metallic, height) at the hit: the channel
//     the material picked, inverted if it asked; 1 without a texture.
//   float2 SampleChannels(SurfaceTexture a, SurfaceTexture b, SurfaceInput input)
//     two such maps, with one read when they share a texture (Roughness and Metallic: their numbers
//     are used instead where HasTexture is false).
//   float SampleOpacity(SurfaceTexture color, SurfaceTexture map, SurfaceInput input)
//     for an Opacity function: `map`'s channel where the material has one (an Opacity Map, a `channel`
//     property), else `color`'s alpha (`cutout from color or map` on the [Shader] line).
//   float3 SampleNormal(SurfaceTexture map, SurfaceInput input)
//   float3 SampleNormalStrength(SurfaceTexture map, SurfaceInput input, float strength)
//     a normal map's normal at the hit, in world space (OpenGL-style maps, green up, as Blender
//     and Substance's "OpenGL" preset bake them), with the mesh's MikkTSpace tangents
//     (MeshTangents.h); `strength` scales the bumps (0 flat, 1 as baked, more exaggerates). A mesh
//     without UVs has no tangents: the smooth normal.

#endif // RAY_SURFACE_HLSLI
