// RayEngine - the Particles Sharp shader (particles P1, docs/plans/particles.md): small glowing
// sprites drawn over the finished image (sparks, flames, embers, magic), each a round spot facing
// the camera, drawn out along its movement by Stretch. Over its life its colour goes from Start
// Color to End Color and its size from Start Size to End Size; it fades in and out at either end of
// its life. They glow (Brightness), on the same scale as emissive materials, and with a Lit Color
// take the scene's light where they are, shadows included (particles P2a: dust, ash); Covers says
// how much they hide what's behind. Hidden behind surfaces, fading out where they meet one. Part of the engine's read-only library (decision 0004): Copy to Assets to
// make your own. The presets set the emitter's motion as well as the look (Default: as a new emitter
// starts): a campfire is Flames, Sparks and Embers on three emitters; Flames light the scene (One for
// the Emitter, P2b).
// Copyright (c) 2026 RayEngine contributors.
//
// [Shader] name "Particles Sharp" id "ed39c4b108f04c068442388ed76e68ec" model Particles
// [Property] color StartColor = (1, 0.75, 0.35) "Start Color" "Its colour when it's born."
// [Property] color EndColor = (1, 0.25, 0.05) "End Color" "Its colour as it dies: it goes from Start Color to this over its life."
// [Property] float Brightness = 20 range(0, 10000) "Brightness" "How brightly it glows, on the same scale as an emissive material's Emission Strength: 1 about a white wall in shade, 20 a bright spark that blooms."
// [Property] float StartSize = 0.05 range(0, 100) "Start Size" "How big it is when it's born, in metres across."
// [Property] float EndSize = 0.02 range(0, 100) "End Size" "How big it is as it dies, in metres across: it grows or shrinks from Start Size to this."
// [Property] float SizeVariety = 0.3 range(0, 1) "Size Variety" "How much sizes differ: 0 all the same; 0.5 from half to one and a half times."
// [Property] float FadeIn = 0.05 range(0, 1) "Fade In" "The share of its life it takes to fade in (0: at full strength at once)."
// [Property] float FadeOut = 0.3 range(0, 1) "Fade Out" "The share of its life, at the end, over which it fades out."
// [Property] float Flicker = 0 range(0, 1) "Flicker" "How much its brightness flickers, quickly and each on its own (0: steady; flames and sparks: 0.3 to 0.6)."
// [Property] float Stretch = 0.03 range(0, 1) "Stretch" "How far it's drawn out along its movement: the seconds of movement a streak covers (0: round; sparks about 0.03, so fast ones streak)."
// [Property] float Softness = 0.6 range(0, 1) "Softness" "Its edge: 0 a hard-edged disc, 1 a soft blob fading out from its middle (flames)."
// [Property] color LitColor = (0, 0, 0) "Lit Color" "The colour it takes from the light around it, sun, sky and lamps, with their shadows: dust, ash, snow, rain. Black: none, it only glows (fire, sparks); then it costs nothing extra." lit
// [Property] float Covers = 0 range(0, 1) "Covers" "How much it hides what's behind it: 0 adds its light only (fire, sparks, magic), 1 hides what's behind as far as it's there (dust, ash, specks)."
// [Property] float ForwardScattering = 0.3 range(0, 0.95) "Forward Scattering" "How the light it takes is sent on: 0 evenly every way; higher mostly onwards, so it shines when you look towards the light through it (dust in a sunbeam). Only with a Lit Color."
// [Property] texture Flipbook "Flipbook" "A picture for each particle instead of the round shape (a flame, a puff, a spark): a sheet of frames, Columns across and Rows down, played left to right then top to bottom. Its colour is multiplied by the particle's colour and Brightness (a white sheet takes them as they are), its alpha is the shape. Empty: the round shape." srgb white
// [Property] float Columns = 1 range(1, 64) "Columns" "The flipbook's frames across."
// [Property] float Rows = 1 range(1, 64) "Rows" "The flipbook's frames down."
// [Property] float FrameRate = 0 range(0, 120) "Frame Rate" "Frames a second the flipbook plays at, round again past the last. 0: the whole sheet once over each particle's life (a puff that grows and fades)."
// [Property] toggle RandomStart = true "Random Start" "Each particle starts at a frame of its own (with a Frame Rate above 0), so they don't flicker in step."
// [Property] float RotationVariety = 180 range(0, 180) "Rotation Variety" "How far each particle's picture is turned, at random, either way (degrees): 180 every way (puffs, sparks), 0 all upright (flames)."
// [Property] toggle Reflected = true "Reflected" "Seen in mirrors and through glass and water too (each particle costs a little on the pixels that show those). Off: only seen directly, and behind glass drawn without bending."
// [Preset] "Default" StartColor=(1, 0.75, 0.35) EndColor=(1, 0.25, 0.05) Brightness=20 StartSize=0.05 EndSize=0.02 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.3 Flicker=0 Stretch=0.03 Softness=0.6 LitColor=(0, 0, 0) Covers=0 ForwardScattering=0.3 Reflected=true Columns=1 Rows=1 FrameRate=0 RandomStart=1 RotationVariety=180 Emitter.rate=40 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=1 Emitter.lifetimeVariety=0.3 Emitter.radius=0.1 Emitter.speed=1 Emitter.speedVariety=0.3 Emitter.spread=20 Emitter.gravity=0 Emitter.drag=0 Emitter.wind=0 Emitter.turbulence=0 Emitter.maxDistance=100 Emitter.lights=0 Emitter.lightStrength=1 Emitter.maxLights=32 Emitter.moveWithEmitter=0
// [Preset] "Sparks" StartColor=(1, 0.75, 0.35) EndColor=(1, 0.25, 0.05) Brightness=40 StartSize=0.025 EndSize=0.01 SizeVariety=0.4 FadeIn=0.02 FadeOut=0.4 Flicker=0.6 Stretch=0.04 Softness=0.3 Emitter.rate=30 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=1.5 Emitter.lifetimeVariety=0.5 Emitter.radius=0.15 Emitter.speed=3 Emitter.speedVariety=0.6 Emitter.spread=25 Emitter.gravity=0.25 Emitter.drag=0.8 Emitter.wind=0.3 Emitter.turbulence=4 LitColor=(0, 0, 0) Covers=0 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Flames" StartColor=(1, 0.85, 0.5) EndColor=(1, 0.25, 0.04) Brightness=4 StartSize=0.35 EndSize=0.1 SizeVariety=0.3 FadeIn=0.15 FadeOut=0.6 Flicker=0.3 Stretch=0 Softness=1 Emitter.rate=60 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=0.7 Emitter.lifetimeVariety=0.4 Emitter.radius=0.25 Emitter.speed=0.6 Emitter.speedVariety=0.4 Emitter.spread=15 Emitter.gravity=-0.25 Emitter.drag=1.5 Emitter.wind=0.5 Emitter.turbulence=2 LitColor=(0, 0, 0) Covers=0 Emitter.lights=1 Emitter.lightStrength=1 Emitter.moveWithEmitter=0
// [Preset] "Torch Flame" StartColor=(1, 0.85, 0.5) EndColor=(1, 0.25, 0.04) Brightness=4 StartSize=0.2 EndSize=0.06 SizeVariety=0.3 FadeIn=0.1 FadeOut=0.6 Flicker=0.3 Stretch=0 Softness=1 Emitter.rate=80 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=0.45 Emitter.lifetimeVariety=0.4 Emitter.radius=0.06 Emitter.speed=0.4 Emitter.speedVariety=0.4 Emitter.spread=15 Emitter.gravity=-0.4 Emitter.drag=1.5 Emitter.wind=0.3 Emitter.turbulence=2 Emitter.moveWithEmitter=0.8 LitColor=(0, 0, 0) Covers=0 Emitter.lights=1 Emitter.lightStrength=1
// [Preset] "Embers" StartColor=(1, 0.5, 0.15) EndColor=(0.8, 0.12, 0.02) Brightness=15 StartSize=0.015 EndSize=0.01 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.5 Flicker=0.5 Stretch=0.01 Softness=0.4 Emitter.rate=8 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=4 Emitter.lifetimeVariety=0.5 Emitter.radius=0.3 Emitter.speed=0.8 Emitter.speedVariety=0.6 Emitter.spread=30 Emitter.gravity=-0.05 Emitter.drag=0.5 Emitter.wind=0.8 Emitter.turbulence=1.5 LitColor=(0, 0, 0) Covers=0 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Dust Motes" StartColor=(0, 0, 0) EndColor=(0, 0, 0) Brightness=0 StartSize=0.008 EndSize=0.008 SizeVariety=0.4 FadeIn=0.3 FadeOut=0.3 Flicker=0 Stretch=0 Softness=0.5 LitColor=(0.8, 0.75, 0.65) Covers=0.6 ForwardScattering=0.7 Emitter.rate=40 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=8 Emitter.lifetimeVariety=0.5 Emitter.radius=3 Emitter.speed=0.05 Emitter.speedVariety=1 Emitter.spread=180 Emitter.gravity=0 Emitter.drag=1 Emitter.wind=0.2 Emitter.turbulence=0.3 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Ash" StartColor=(0, 0, 0) EndColor=(0, 0, 0) Brightness=0 StartSize=0.02 EndSize=0.02 SizeVariety=0.4 FadeIn=0.1 FadeOut=0.3 Flicker=0 Stretch=0 Softness=0.2 LitColor=(0.35, 0.33, 0.32) Covers=1 ForwardScattering=0.2 Emitter.rate=10 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=6 Emitter.lifetimeVariety=0.5 Emitter.radius=0.3 Emitter.speed=1 Emitter.speedVariety=0.6 Emitter.spread=20 Emitter.gravity=-0.03 Emitter.drag=0.6 Emitter.wind=1 Emitter.turbulence=1.5 Emitter.lights=0 Emitter.moveWithEmitter=0
// (Rain and Snow, 2026-11-26: on an emitter turned upside down, Rotation X 180, a dozen metres up: an emitter gives off along its up. As the Weather recipe's, tuned in a scene at a low rendering resolution: streaks thinner than about 3 cm vanish there.)
// [Preset] "Rain" StartColor=(0.7, 0.75, 0.8) EndColor=(0.7, 0.75, 0.8) Brightness=0.3 StartSize=0.03 EndSize=0.03 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.1 Flicker=0 Stretch=0.07 Softness=0.6 LitColor=(0.6, 0.66, 0.72) Covers=0 ForwardScattering=0.3 RotationVariety=0 Emitter.rate=5000 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=1.6 Emitter.lifetimeVariety=0.2 Emitter.radius=18 Emitter.speed=13 Emitter.speedVariety=0.15 Emitter.spread=3 Emitter.gravity=0.3 Emitter.drag=0 Emitter.wind=0.6 Emitter.turbulence=0 Emitter.lights=0 Emitter.moveWithEmitter=0
// [Preset] "Snow" StartColor=(0.7, 0.75, 0.8) EndColor=(0.7, 0.75, 0.8) Brightness=0.5 StartSize=0.035 EndSize=0.035 SizeVariety=0.3 FadeIn=0.05 FadeOut=0.1 Flicker=0 Stretch=0 Softness=0.6 LitColor=(0.85, 0.88, 0.92) Covers=0 ForwardScattering=0.3 RotationVariety=0 Emitter.rate=1500 Emitter.burst=0 Emitter.burstEvery=0 Emitter.lifetime=8 Emitter.lifetimeVariety=0.2 Emitter.radius=18 Emitter.speed=1.5 Emitter.speedVariety=0.15 Emitter.spread=25 Emitter.gravity=0 Emitter.drag=0 Emitter.wind=1 Emitter.turbulence=1.5 Emitter.lights=0 Emitter.moveWithEmitter=0

void Particle(ParticleInput input, inout ParticleOutput o)
{
    const float life = saturate(input.life);
    const float fadeIn = FadeIn > 0.0 ? saturate(life / FadeIn) : 1.0;
    const float fadeOut = FadeOut > 0.0 ? saturate((1.0 - life) / FadeOut) : 1.0;
    // Flicker: a quick wobble of its own (its random number sets where in the wobble it starts).
    const float wobble = 0.5 + 0.5 * sin(input.time * 23.0 + input.random.z * 6.2832) * sin(input.time * 37.0 + input.random.w * 6.2832);
    const float flicker = 1.0 - Flicker * wobble;
    o.color = lerp(StartColor, EndColor, life) * Brightness * flicker;
    o.opacity = fadeIn * fadeOut;
    o.size = lerp(StartSize, EndSize, life) * max(1.0 + (input.random.y * 2.0 - 1.0) * SizeVariety, 0.0);
    o.stretch = Stretch;
    o.softness = Softness;
    o.albedo = LitColor;
    o.cover = Covers;
    o.forward = ForwardScattering;
    o.reflected = Reflected ? 1.0 : 0.0;
    // Its picture (a flipbook), with its frame and turn.
    if (HasTexture(Flipbook))
    {
        const uint columns = uint(clamp(Columns, 1.0, 64.0));
        const uint rows = uint(clamp(Rows, 1.0, 64.0));
        const float frames = float(columns * rows);
        o.flipbook = Flipbook;
        o.columns = columns;
        o.rows = rows;
        o.frame = FrameRate > 0.0 ? input.age * FrameRate + (RandomStart ? floor(input.random.x * frames) : 0.0)
                                  : life * (frames - 1.0);
        o.rotation = (input.random.w * 2.0 - 1.0) * RotationVariety;
    }
}
