// RayEngine - the Particles Soft shader (particles P3, docs/plans/particles.md): smoke, steam and dust
// clouds. Its particles aren't drawn as sprites: each is a soft ball of smoke drawn with the fog,
// thickest at its middle (Density) and thinning to nothing at its edge, growing from Start Size to End
// Size over its life and fading in and out at either end of it. The fog's passes light it (the sun,
// the sky and every lamp, glowing particles included), shadow it by itself (a plume's far side and
// underside dark) and draw it with the fog, so it needs no Fog in the scene (the grid then runs for
// it alone). The smoke is held in a volume of its own round its emitters, read smoothly; its light
// is as soft as the fog's grid. For volumes rather than thin wisps. Part of the engine's read-only library (decision 0004): Copy to Assets to make your own.
// The presets set the emitter's motion as well as the look (Default: as a new emitter starts).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Particles Soft" id "f35b94cb6ae041699cd1e1501c583a47" model Particles soft
// [Property] color Color = (0.5, 0.5, 0.5) "Color" "The smoke's colour: how much of the light reaching it it sends on (dark grey for wood smoke, near white for steam)."
// [Property] float Density = 3 range(0, 100) "Density" "How thick each puff is at its middle: about 1 lets you see through a metre of it, 10 hides what's behind half a metre of it. Overlapping puffs add up."
// [Property] float StartSize = 0.4 range(0, 100) "Start Size" "How big a puff is when it's born, in metres across."
// [Property] float EndSize = 2.5 range(0, 100) "End Size" "How big it is as it dies, in metres across: smoke spreads as it rises."
// [Property] float SizeVariety = 0.3 range(0, 1) "Size Variety" "How much sizes differ: 0 all the same; 0.5 from half to one and a half times."
// [Property] float FadeIn = 0.1 range(0, 1) "Fade In" "The share of its life it takes to thicken to its Density (0: at once)."
// [Property] float FadeOut = 0.6 range(0, 1) "Fade Out" "The share of its life, at the end, over which it thins out to nothing."
// [Preset] "Default" Color=(0.5, 0.5, 0.5) Density=3 StartSize=0.4 EndSize=2.5 SizeVariety=0.3 FadeIn=0.1 FadeOut=0.6 Emitter.rate=40 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=1 Emitter.lifetimeVariety=0.3 Emitter.radius=0.1 Emitter.speed=1 Emitter.speedVariety=0.3 Emitter.spread=20 Emitter.gravity=0 Emitter.drag=0 Emitter.wind=0 Emitter.turbulence=0 Emitter.maxDistance=100 Emitter.lights=0 Emitter.lightStrength=1 Emitter.maxLights=32 Emitter.moveWithEmitter=0
// [Preset] "Campfire Smoke" Color=(0.35, 0.34, 0.33) Density=4 StartSize=0.4 EndSize=3 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.6 Emitter.rate=15 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=6 Emitter.lifetimeVariety=0.4 Emitter.radius=0.2 Emitter.speed=0.6 Emitter.speedVariety=0.4 Emitter.spread=15 Emitter.gravity=-0.08 Emitter.drag=0.4 Emitter.wind=0.8 Emitter.turbulence=0.6 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Steam" Color=(0.9, 0.9, 0.9) Density=2 StartSize=0.2 EndSize=1.5 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.7 Emitter.rate=20 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=3 Emitter.lifetimeVariety=0.4 Emitter.radius=0.1 Emitter.speed=1 Emitter.speedVariety=0.4 Emitter.spread=10 Emitter.gravity=-0.1 Emitter.drag=0.8 Emitter.wind=0.5 Emitter.turbulence=0.8 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Dust Cloud" Color=(0.6, 0.5, 0.4) Density=1.5 StartSize=0.8 EndSize=3 SizeVariety=0.4 FadeIn=0.05 FadeOut=0.7 Emitter.rate=30 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=4 Emitter.lifetimeVariety=0.4 Emitter.radius=1 Emitter.speed=1.5 Emitter.speedVariety=0.6 Emitter.spread=80 Emitter.gravity=0.05 Emitter.drag=1.5 Emitter.wind=1 Emitter.turbulence=0.5 Emitter.lights=0 Emitter.moveWithEmitter=0

void Particle(ParticleInput input, inout ParticleOutput o)
{
    const float life = saturate(input.life);
    const float fadeIn = FadeIn > 0.0 ? saturate(life / FadeIn) : 1.0;
    const float fadeOut = FadeOut > 0.0 ? saturate((1.0 - life) / FadeOut) : 1.0;
    o.color = 0.0;   // (smoke doesn't glow: the flames under it light it)
    o.albedo = Color;
    o.density = Density;
    o.opacity = fadeIn * fadeOut;
    o.size = lerp(StartSize, EndSize, life) * max(1.0 + (input.random.y * 2.0 - 1.0) * SizeVariety, 0.0);
}
