# Decision 0027: skin, and hair

Status: **skin agreed**, 2026-12-22 ("OK. let's do skin, and hair"); **hair open**, cards or strands (the author, later the same day: "I havent decided on cutout vs strands as well. lets do skin for now"). Skin's first step, the Reference, is built (branch `skin`; "As built"). Cloth (decision 0026) and the Eye shader were built the same
night, as they needed no choice from him; these do.

## The questions

1. ~~Skin: rays or a blur?~~ **Rays** (2026-12-22: "use rays and not a screen blur").
2. **Hair: cards or strands?** Moved to decision 0029: strands, in the Reference first. Before that: not decided (2026-12-22). Cards first is the recommendation, with shading that strands can use
   later; two other engines have strands and fall back to cards. Nothing of hair is built until he chooses.
3. ~~A head to judge them on~~: Lee Perry-Smith's scanned head (Infinite Realities; CC BY 3.0: say where it came from), for tests, not in the
   repository. It has no hair.

## Skin

Light enters skin, scatters a few millimetres and leaves somewhere else, redder. Without it a face looks like clay. The
spread is well measured: Christensen and Burley's curve ("Approximate Reflectance Profiles for Efficient Subsurface
Scattering", Pixar, 2015) takes a colour and a distance, and is what most engines use.

| | **Rays** (recommended) | **A blur of the picture** |
| --- | --- | --- |
| How | A skin pixel takes its diffuse light at a point close by on the surface, drawn from the curve, found with one short ray (King and others, "BSSRDF Importance Sampling", 2013) | The diffuse light is blurred across the screen, by the curve (Jimenez and others, 2015; Golubev, 2018) |
| Ears against the sun | Glow through, if the ray may cross to the far side | Need a separate trick |
| In mirrors, and beside the picture's edge | Right | Missing, or halos |
| Noise | More, for the denoiser to clear | None added |
| Cost (estimates) | A ray and a second surface for each skin pixel: 0.3 to 0.8 ms for a face filling the screen | 0.3 to 0.6 ms |
| What it asks of the engine | **The G-buffer holds a second point for the diffuse light**, which every direct and bounce light pass then reads for skin | **The denoiser must hand back diffuse light on its own.** RayDenoiser and MetalFX return one finished picture |

The blur's last line is what decides it: RayDenoiser would need a new output, and so new training, and MetalFX can't. The
rays fit what the engine already is. Their risk is noise: RayDenoiser hasn't seen skin, so the first step is a
measurement, not a promise.

**Steps**: (1) the Reference first: `model Skin`, a colour and a distance, exact. That's the truth to compare with, and safe:
nothing in real time changes. (2) Real time, behind a switch. (3) A library Skin shader: the oily shine in two layers
(pores and wet), a thickness map for ears.

## Hair

Hair's light is its own: a white highlight, a second, coloured one further along, and light through from behind (Marschner
and others, "Light Scattering from Human Hair Fibers", 2003). The arithmetic is known and fast enough (Karis, "Physically
Based Hair Shading in Unreal", 2016). The question is what the rays hit.

| | **Cards** (recommended first) | **Strands** |
| --- | --- | --- |
| What | Flat strips with a picture of hair, as games have shipped for years | Every hair a curve: 50,000 to 100,000 a head |
| Look | Good at a few metres; close up, strips show | The real thing |
| Rays | Cutout triangles, which work today, and cost what leaves do | Curves need triangles made of them (millions), or hardware only some cards have |
| Denoising | Like leaves | The hardest thing there is to denoise |
| Assets | FBX, through the importer as it is | Alembic or a groom format: an importer first |

Both use the same shading model, so cards aren't thrown away when strands come. It needs one thing the G-buffer doesn't
hold: which way the strand runs. Clear Coat's place can carry it, as Cloth's mark does.

## Order

Skin in the Reference, then a head, then skin in real time, then hair, once question 2 is settled. The head is what everything after the first
waits for.

## As built: skin in the Reference (2026-12-22, branch `skin`)

- `model Skin`, `o.scatterDistance` (metres, per colour), the library's **Skin** (millimetres). `shaders/SkinWalk.h`,
  `shaders/pathtrace/ReferenceSkin.hlsli`.
- **A random walk through the mesh itself**, not Christensen and Burley's curve on a flat patch, which "Skin" above named: the
  curve is right only where the surface is flat for a few millimetres, and the Reference has to be right at an ear. The real-time rays
  will use the curve, and this is what says how far off they are.
- The base colour stays the colour in even light: van de Hulst's formula, inverted by Kulla and Conty (2017). Chiang's own fit came out 5% dark for
  very pale skin (0.95 gave 0.90). `tests/SkinWalkTests.cpp` walks it on the CPU: within 0.02 from 0.05 to 0.95.
- The walk's steps go through the path loop's one trace. A second trace pasted every surface shader in twice.
- **The library shaders had reached the size of Vulkan's compiler**: with one more, the camera's pass (all of them in one
  file) stopped compiling. `-fspv-max-id` gives it room; the finished shader uses 3% of what a driver must take. Its compile takes
  about six minutes here: the next few library shaders should come with a look at compiling the engine's apart, as a project's are.
- **Real time draws skin as a plain surface** of the same colour.
- **Next, step 2**, in real time. 2026-12-22: "will skin and hair shaders increase the frametime in scenes that do not have them": measured on a scene
  with neither, before and after; if it shows, the passes get a version for scenes with skin and one for those without.

## Step 2, real time (2026-12-22, branch `skin-realtime`; built as planned: "As built, real time" below)

**A pass of its own, for skin's pixels only, after the direct and bounce light passes, which *replaces* those pixels' diffuse light.** The two
passes stay as they are, shaders included, and light skin as the plain surface it is today: their specular light is right and
kept. A scene with no skin never runs the new pass.

1. The camera's pass marks skin and its three distances in the G-buffer's Clear Coat place (as Cloth's mark, decision 0026) and the 16 bits
   beside it that hold nothing. No new texture, nothing more written.
2. The skin pass, for each skin pixel: a colour channel and a distance drawn from Christensen and Burley's curve; one short ray across the surface to find the
   point there (King and others, 2013: along the normal half the time, along the two tangents the rest, weighed together), kept only on the same object;
   that point's own light picked, one shadow ray, one bounce path, diffuse only.
3. It writes the diffuse light the denoisers already read, divided by the pixel's own colour as now, so texture stays sharp.

What it costs a skin pixel: the ray across, a surface, a light choice, a shadow ray and a path, on top of the diffuse light the plain passes worked out and
threw away. More than "Skin" above estimated (0.3 to 0.8 ms for a face filling the screen), as that shared the passes' work; to be
measured. If it's too much, the plain passes can skip skin's diffuse light, at the price of a test in them.
What stays plain: skin in mirrors, and skin that bounced light meets.
Checked against: the Reference on the head, side lit and lit from behind (ears), and the frame time of a scene without skin, before and after.

## As built, real time (2026-12-22, branch `skin-realtime`)

- `shaders/lighting/SkinLight.hlsl`, `shaders/SkinCurve.h`. The mark and three distances take 32 bits (`PackSpecularSkin`).
- **All three short rays each frame**, not one by chance: on a flat cheek two of the three find nothing, so one by chance would leave
  half the pixels black.
- Compared: the scanned head in sunlight alone, no tone curve, 64 frames without a denoiser averaged against the Reference.
  The face within 2 to 8% side lit and lit from behind (the narrow strip in deepest shade 10 to 15% under). **The ears
  give about three quarters of the light they should**: the curve takes skin for flat and thick. (Turning the Tone Mapping component
  off isn't no curve, it's the default one; its mode None is.)
- The walk (Reference) and the curve spread light equally far: 2.35 to 2.6 mm against 2.5 for a distance of 1 mm
  (`tests/SkinWalkTests.cpp`).
- Made in the background from the first frame with skin in the scene, plain until then; compiled with a project's own shaders
  only if its scene has skin.
- **Not checked**: a graphics card, any denoiser on it (one frame is grainy, and the grain is coloured), its frame time, Windows, a Mac, and
  the sky's light on it: the software renderer here crashes reading the sky's brightness table in this pass, though the camera's
  pass reads it with the same code. Try a sky first.
