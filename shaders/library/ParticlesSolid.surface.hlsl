// RayEngine - the Particles Solid shader (particles P4, docs/plans/particles.md): debris, pebbles,
// leaves, chunks. Each particle is a copy of the mesh of the emitter's Prefab (its first mesh, with its
// materials), in the scene for real: lit, shadowed and seen in mirrors and through glass as any object.
// Size is the mesh's scale (1: as modelled); each particle turns at its own Spin about an axis of its
// own, and shrinks away over the last Shrink Out of its life rather than vanishing. Pieces hit what's
// solid in the scene (not glass, water or cut-out leaves), bouncing off (Bounce) and sliding to a stop
// (Friction), and settle where they come to rest. Part of the
// engine's read-only library (decision 0004): Copy to Assets to make your own.
// The presets set the emitter's motion as well as the look (Default: as a new emitter starts).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Particles Solid" id "5b0d7c2e91a34f6e8c41d2f07a9e3b16" model Particles solid
// [Property] float Size = 1 range(0, 100) "Size" "Each piece's scale: 1 as the prefab's mesh is modelled, 0.5 half as big."
// [Property] float SizeVariety = 0.3 range(0, 1) "Size Variety" "How much sizes differ: 0 all the same; 0.5 from half to one and a half times."
// [Property] float Spin = 180 range(0, 3600) "Spin" "How fast each piece turns as it flies, in degrees a second (each about an axis of its own, some slower)."
// [Property] float ShrinkOut = 0.15 range(0, 1) "Shrink Out" "The share of its life, at the end, over which a piece shrinks away to nothing (0: it vanishes at once)."
// [Property] float Bounce = 0.3 range(0, 1) "Bounce" "How much a piece bounces off what it hits: 0 it stops dead (mud), 0.3 a stone on ground, 0.8 a rubber ball."
// [Property] float Friction = 0.4 range(0, 1) "Friction" "How much a piece slows sliding along what it hits: 0 it skids on (ice), 1 it stops sliding at once."
// [Preset] "Default" Size=1 SizeVariety=0.3 Spin=180 ShrinkOut=0.15 Bounce=0.3 Friction=0.4 Emitter.rate=40 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=1 Emitter.lifetimeVariety=0.3 Emitter.radius=0.1 Emitter.speed=1 Emitter.speedVariety=0.3 Emitter.spread=20 Emitter.gravity=0 Emitter.drag=0 Emitter.wind=0 Emitter.turbulence=0 Emitter.maxDistance=100 Emitter.lights=0 Emitter.lightStrength=1 Emitter.maxLights=32 Emitter.moveWithEmitter=0
// [Preset] "Debris" Size=1 SizeVariety=0.5 Spin=360 ShrinkOut=0.15 Bounce=0.35 Friction=0.4 Emitter.rate=20 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=4 Emitter.lifetimeVariety=0.3 Emitter.radius=0.2 Emitter.speed=6 Emitter.speedVariety=0.5 Emitter.spread=40 Emitter.gravity=1 Emitter.drag=0.1 Emitter.wind=0 Emitter.turbulence=0 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Debris Burst" Size=1 SizeVariety=0.5 Spin=360 ShrinkOut=0.15 Bounce=0.35 Friction=0.4 Emitter.rate=0 Emitter.burst=40 Emitter.burstEvery=3 Emitter.lifetime=4 Emitter.lifetimeVariety=0.3 Emitter.radius=0.2 Emitter.speed=6 Emitter.speedVariety=0.6 Emitter.spread=70 Emitter.gravity=1 Emitter.drag=0.1 Emitter.wind=0 Emitter.turbulence=0 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Falling Leaves" Size=1 SizeVariety=0.3 Spin=90 ShrinkOut=0.2 Bounce=0 Friction=0.9 Emitter.rate=4 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=8 Emitter.lifetimeVariety=0.3 Emitter.radius=3 Emitter.speed=0.2 Emitter.speedVariety=0.5 Emitter.spread=180 Emitter.gravity=0.1 Emitter.drag=1.5 Emitter.wind=0.6 Emitter.turbulence=1 Emitter.lights=0 Emitter.moveWithEmitter=0

void Particle(ParticleInput input, inout ParticleOutput o)
{
    const float life = saturate(input.life);
    const float shrink = ShrinkOut > 0.0 ? saturate((1.0 - life) / ShrinkOut) : 1.0;
    o.size = Size * max(1.0 + (input.random.y * 2.0 - 1.0) * SizeVariety, 0.0) * shrink;
    o.spin = Spin * lerp(0.3, 1.0, input.random.z);
    o.bounce = Bounce;
    o.friction = Friction;
    o.color = 0.0;
}
