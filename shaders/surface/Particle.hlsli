// RayEngine - what a Particles shader is given and gives back (particles P1, docs/shaders.md,
// "Particles shaders"): `void Particle(ParticleInput input, inout ParticleOutput o)`, run for every
// living particle each frame by the simulation (particles/Simulate.hlsl), on its emitter's settings.
// It says how the particle looks now; how it moves is the Particle Emitter component's.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_PARTICLE_HLSLI
#define RAY_PARTICLE_HLSLI

struct ParticleInput
{
    float age;          // seconds since it was born
    float life;         // how far through its life: 0 at birth, 1 as it dies (age / lifetime)
    float lifetime;     // seconds it lives
    float4 random;      // four numbers from 0 to 1 of its own, the same every frame
    float3 position;    // where it is (world space, metres)
    float3 velocity;    // how it moves (metres a second)
    float time;         // seconds, as SurfaceInput.time (Time in the engine's block)
};

struct ParticleOutput
{
    float3 color;       // the light it gives off, on the same scale as an emissive material's emission
    float opacity;      // 0 to 1: how much of it there is: times its glow, its lit colour and its cover
    float size;         // metres across
    float stretch;      // seconds of its movement it is drawn out along (0: round; sparks: about 0.03)
    float softness;     // 0: a hard-edged disc; 1: a soft round blob
    // Lit particles (P2a): the scene's light, from the fog's grid where it is (shadows included).
    float3 albedo;      // the colour it takes from the light around it (0: none, it only glows). Mark
                        // the property that sets it `lit` in the header, or the light isn't worked out
    float forward;      // how the light it takes is sent on: 0 evenly, towards 1 mostly forward
                        // (bright looking towards the light through it: dust in a sunbeam)
    float cover;        // 0 to 1: how much it hides what's behind it (0: only adds light, as fire)
    // Soft particles (P3: a `soft` shader's: smoke, steam): added to the fog's grid instead of drawn,
    // `albedo` their colour, lit and shadowed as the fog is.
    float density;      // how thick at its middle: extinction per metre (1 see-through over a metre, 10 thick)
    // Sharp particles (P6): 1, seen in mirrors and through glass and water (each costs a little on
    // the pixels that show those); 0, only seen directly. Particles Sharp's Reflected.
    float reflected;
    // Solid particles (P4: a `solid` shader's: each a copy of its emitter's prefab's mesh, in the
    // scene for real): `size` is the mesh's scale (1: as modelled), and it turns this fast.
    float spin;         // degrees a second, about an axis of its own (random)
    float bounce;       // 0 to 1: how much of its speed into a surface it keeps, bouncing off (P4b)
    float friction;     // 0 to 1: how much of its speed along a surface it loses as it hits it
    // Sharp particles' picture (P5: a flipbook): a texture property's sheet of `columns` x `rows`
    // frames, left to right then top to bottom, showing frame `frame` (between two whole frames: the
    // two blended); its colour times `color` and `albedo`, its alpha the particle's shape (instead of
    // the round one). No texture (HasTexture false): the round shape. Turned `rotation` degrees.
    SurfaceTexture flipbook;
    uint columns;
    uint rows;
    float frame;
    float rotation;
};

// What `o` holds before the shader runs: a white glow 0.1 m across, round, soft, taking no light
// and hiding nothing.
ParticleOutput DefaultParticleOutput()
{
    ParticleOutput o;
    o.color = 1.0;
    o.opacity = 1.0;
    o.size = 0.1;
    o.stretch = 0.0;
    o.softness = 1.0;
    o.albedo = 0.0;
    o.forward = 0.0;
    o.cover = 0.0;
    o.density = 0.0;
    o.reflected = 1.0;
    o.spin = 0.0;
    o.bounce = 0.3;
    o.friction = 0.4;
    o.flipbook.index = -1;
    o.flipbook.fallback = 1.0;
    o.columns = 1u;
    o.rows = 1u;
    o.frame = 0.0;
    o.rotation = 0.0;
    return o;
}

#endif // RAY_PARTICLE_HLSLI
