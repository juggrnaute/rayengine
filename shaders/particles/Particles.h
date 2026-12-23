// RayEngine - particles on the GPU (docs/plans/particles.md, P1): what the simulation pass
// (particles/Simulate.hlsl) and the drawing pass (particles/Draw.hlsl) share with the C++ side
// (render/ParticlePass, render/SceneParticles). Every emitter's particles live in one pool of
// PARTICLE_POOL slots, handed out in chunks of PARTICLE_CHUNK; each emitter keeps its chunks while
// it's simulated, so its particles stay where they are from frame to frame. A slot is reused in turn:
// spawn number s goes to slot s mod the emitter's capacity.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_PARTICLES_H
#define RAY_PARTICLES_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cstdint>
namespace ray::shader
{
using namespace donut::math;
#endif

#define PARTICLE_CHUNK 64u              // slots a chunk (one thread group of the simulation)
#define PARTICLE_POOL (1u << 18)        // slots in all (262,144: 32 MB)
#define PARTICLE_MAX_PER_EMITTER (1u << 16)   // the most one emitter keeps alive (Rate x Lifetime past it: fewer live)

// One particle (128 bytes). Written by the simulation, read by the drawing pass (and the fog's
// marking pass, P2a).
struct Particle
{
    float3 position;        // world space, metres
    float age;              // seconds since it was born
    float3 velocity;        // metres a second
    float lifetime;         // seconds it lives; 0: an empty slot (never born, or cleared)
    float3 glow;            // the light it adds, as its shader made it this frame (times its opacity
                            // and the emitter's distance fade); 0 once dead
    float size;             // metres across
    float stretch;          // seconds of its movement it is drawn out along (0: round)
    float softness;         // 0: a hard-edged disc; 1: a soft round blob
    uint seed;              // its own random numbers come from this (spawn number and emitter)
    float forward;          // how much of the light it takes goes on forward (Henyey-Greenstein g)
    float3 albedo;          // the colour it takes from the light around it (times its opacity and
                            // the fade, as `glow`); 0: it only glows
    float cover;            // how much it hides what's behind it (times its opacity and the fade)
    // Soft particles (P3: smoke, steam, dust clouds): not drawn as sprites but added to the fog's
    // grid, `density` thick at their middle (extinction per metre, times opacity and fade), with
    // `albedo` as their colour, out to `size` / 2.
    float density;
    uint kind;              // PARTICLE_KIND_SHARP or _SOFT (its emitter's shader's)
    // Sharp particles in mirrors and through glass and water (P6; particles/ParticleShapes.hlsli):
    // 1, its shader's `reflected` (Particles Sharp's Reflected): a shape mirror rays find; 0: not.
    float reflected;
    // Solid particles (P4; particles/SolidInstances.hlsl): each an instance of its emitter's mesh in
    // the scene, `scale` its size (1: as modelled; `size` 0, so it isn't drawn as a sprite too),
    // turning `spin` radians a second about an axis its seed picks. Colliding with the scene (P4b,
    // its shader's `bounce` and `friction`, kept from last frame's run); once it settles, `restAge`
    // is the age it stopped at (its turn held there), 0 while it moves.
    float spin;
    float scale;
    float restAge;
    float bounce;
    float friction;
    // Sharp particles' picture (P5: a flipbook; particles/Draw.hlsl): the bindless texture (-1: none,
    // the round shape), its frames across (low 16 bits) and down (high 16), the frame shown (between
    // whole ones: blended), and the sprite's turn (radians).
    int texture;
    uint grid;
    float frame;
    float rotation;
};

#define PARTICLE_KIND_SHARP 0u
#define FOG_SMOKE_ANISOTROPY 0.3   // smoke scatters light a little forwards (bright towards the sun through it)
#define FOG_SMOKE_MARCH_STEPS 64u  // the most looks into the smoke along a pixel's ray (FogOverPixel.hlsli)
// Cells a side of the smoke's volume (fog/FogSmoke.hlsl; render/SceneParticles' SmokeVolumeFor): one volume
// for all the smoke in view, about 20 MB (SmokeVolumeBytes), made while there's smoke. (Smoke Detail, Low
// 48 and Medium 64, removed 2026-11-02: its cost was memory alone, once; the author.)
#define FOG_SMOKE_CELLS 96u
#define PARTICLE_KIND_SOFT 1u   // a `soft` Particles shader's: into the fog's grid (fog/FogSmoke.hlsl)
#define PARTICLE_KIND_SOLID 2u  // a `solid` Particles shader's: meshes in the scene (particles/SolidInstances.hlsl)
#define PARTICLE_MAX_SOLID 512u // the most one solid emitter keeps alive (2026-11-01): each an instance in the scene

// A solid emitter (P4): where its particles' instances are in the GPU scene's instance list (written
// by particles/SolidInstances.hlsl into the instance buffer and the TLAS's instance list, before the
// TLAS is built).
struct SolidParticleEmitter
{
    uint first;             // its first slot in the pool
    uint capacity;          // its slots
    uint instance;          // the instance of its first slot (one a slot, in order)
    uint pad0;
};

struct SolidInstanceConstants
{
    uint emitterCount;
    uint slotCount;         // every solid emitter's slots, added up (one thread each)
    uint pad0, pad1;
};

// One emitter as the simulation sees it this frame (a structured buffer, by the chunk list's index).
struct ParticleEmitterData
{
    float3 position;        // the object's, this frame
    uint first;             // its first slot in the pool
    float3 previousPosition;   // last frame's (particles born during the frame start along the way)
    uint capacity;          // slots it has (a multiple of PARTICLE_CHUNK)
    float3 axisX;           // its object's axes, unit length: they leave along axisY
    uint spawnSlot;         // the slot of this frame's first new particle
    float3 axisY;
    uint spawnCount;        // particles born this frame (never more than `capacity`)
    float3 axisZ;
    uint seed;              // spawn number of this frame's first new particle, mixed with the emitter's own
    float newestAge;        // seconds the last particle born this frame has lived at the frame's end
    float spawnInterval;    // seconds between births (1 / Rate)
    float lifetime;
    float lifetimeVariety;
    float speed;
    float speedVariety;
    float cosSpread;        // the cone they leave in: the cosine of Spread
    float radius;
    float gravity;          // times 9.81 m/s^2, down
    float drag;
    float wind;
    float turbulence;
    float fade;             // 0 to 1: the distance fade (Max Distance), times their glow
    uint block;             // its shader's block in the pass's property buffer (after the engine's block)
    uint fresh;             // 1: its slots are new to it: cleared first
    uint shader;            // its Particles shader's number
    uint kind;              // PARTICLE_KIND_*: a `soft` shader's particles go into the fog's grid
    float collisionRadius;  // solid (P4b): its mesh's size, half its extents' mean, at scale 1 (metres)
    // Bursts (P5): the first `burstCount` of this frame's newborns came out together, `burstAge`
    // seconds ago (the rest at Rate, spawnInterval apart).
    uint burstCount;
    float burstAge;
    float follow;           // Move With Emitter: 0 to 1, the share of the emitter's move this frame the living ones take
    uint pad0;
    uint pad1;
    uint pad2;
};

// The simulation's push constants.
struct ParticleSimulateConstants
{
    float dt;               // seconds since last frame (0: time stands still; they're still drawn)
    float time;             // the engine's time (SurfaceTime)
    uint chunkCount;        // chunks in the list
    uint collide;           // 1: the scene's TLAS (last frame's) is there for solid particles to hit (P4b)
};

// Glowing particles as lights (P2b; particles/Lights.hlsl): one emitter whose particles light the
// scene, and where its lights go in the light list (after `firstLight`, the push constant's).
#define PARTICLE_LIGHTS_ONE 1u      // one light for the emitter, at the middle of its glowing particles
#define PARTICLE_LIGHTS_EACH 2u     // one light per particle (every `stride`th slot)
struct ParticleLightEmitter
{
    uint first;             // its first slot in the pool
    uint capacity;          // its slots
    uint mode;              // PARTICLE_LIGHTS_ONE or _EACH
    uint light;             // its first light, counted from the push constant's `firstLight`
    uint lightCount;
    uint stride;            // EACH: a light every this many slots
    float strength;         // Light Strength (EACH: times `stride`, each light standing for that many particles)
    uint pad0;
};

struct ParticleLightConstants
{
    uint emitterCount;
    uint firstLight;        // the light number of the first particle light
    uint pad0, pad1;
};

// The drawing pass's constant buffer: the camera, as the real-time renderer's (unjittered), and
// where the light for lit particles comes from (P2a): the fog's grid of the light arriving (its
// camera, size and reach this frame), and beyond it the sun and the sky's average, without shadows.
struct ParticleDrawConstants
{
    float3 cameraPosition;
    float tanHalfFovY;
    float3 cameraRight;
    float aspect;
    float3 cameraUp;
    float softDepth;        // metres over which a particle fades out as it nears a surface behind it
    float3 cameraForward;
    uint gridLit;           // 1: the fog's grid was lit this frame (its light readable)
    float2 viewZSize;       // the scene's distances (the render size: smaller than the image with DLSS)
    float2 outputSize;      // the image drawn into
    float3 gridPosition;    // the fog grid's camera (this frame's: the renderer's, maybe jittered)
    float gridTanHalfFovY;
    float3 gridRight;
    float gridAspect;
    float3 gridUp;
    float gridMaxDistance;  // metres: its reach along the view
    float3 gridForward;
    float gridSlices;
    float3 sunDirection;    // towards the sun
    uint smokeOn;           // 1: the smoke's volume holds smoke (P3): particles behind it are dimmed by it
    float3 sunIrradiance;   // 0: no sun
    float pad2;
    float3 smokeOrigin;     // the smoke's volume: its corner,
    uint smokeCells;        // its cells a side (FOG_SMOKE_CELLS),
    float3 smokeCell;       // and its cells' size in metres along x, y and z
    uint volumeCount;       // Volumes that dim what's behind them (fog/VolumeBoxes.hlsli; 0: none)
};

#ifdef __cplusplus
}
#endif

#endif // RAY_PARTICLES_H
