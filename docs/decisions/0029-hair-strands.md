# Decision 0029: hair as strands

Status: **step 1 agreed and built**, 2026-12-22 ("I want jaw dropping good hair"; "I'm really torn. Because I want AAA or better hair but would that only work
on 50 series"; "Can you start it now?"). **Step 2 built**, 2026-12-23 (the author, after seeing step 1: "looks awesome! go ahead on realtime").

## The choice

Strands, not cards: close up cards look like strips, and path tracing does for free what makes strands good, light passing from hair to hair. Cards come
as well (Hair Simple, below), for the many models that have them, distant characters and slow machines.

**Not only on the 50 series.** Any card that traces rays can trace strands made of triangles. NVIDIA's RTX 50 cards also have round strands
in hardware (linear swept spheres). They take less time and much less memory than triangles there. NVRHI already has it (`GeometryType::Lss`).

## Steps

1. **Strands in the Reference** (built): the best it can look.
2. **Real time, one head, measured**: frame time, memory and above all the denoiser: strands are thinner than a pixel, and RayDenoiser
   has never seen hair. Triangles first, so every card has it. Then whether to go on.
3. The hardware strands of RTX 50 cards, as a speed-up. Apple's curves: to look into.
4. **Hair Simple**: cards, with the same shading, as a second shader beside Hair. **Next after step 2** (2026-12-23: "I have a lot of 3D models where the strand
   based wont work (its EPIC once I can actually get the right meshes)"). The name is his: "name cards Hair Simple to match Water Simple and CLouds simple. the idea is the
   'simple' is the archaic way of doing things, the without simple is the modern one". **Built** ("Go ahead ok hair simple").
5. Alembic grooms, which most grooming tools write. Movement.

## As built: step 1 (branch `hair`, on `skin-realtime`)

- `src/assets/ImportHair.cpp`: Cem Yuksel's `.hair` files. Each strand a tube of three sides sharing its corners (six triangles a piece), widened so that it looks, on
  average, as wide as the round one.
- `shaders/HairScatter.h`, shared with the tests: Marschner and others (2003), d'Eon and others (2011), Chiang and others (2016). A strand that soaks up nothing gives
  back all the light it gets, within 4%; directions are drawn as often as it says.
- `shaders/pathtrace/ReferenceHair.hlsli`: up to 200 strands a path, not counted as bounces. Where across a strand the light lands is drawn at random.
- `model Hair`, the library's **Hair**, coloured by melanin.
- **The test groom is our own**, grown on the scanned head by a script (not in the repository).
- **Not checked**: a graphics card, Windows, a Mac, the Reference's ray tracing pipeline version, a real `.hair` file from Cem Yuksel's page, memory with a full head (estimated 0.5 to 0.8 GB at
  6 million triangles).

## As built: step 2 (branch `hair-realtime`)

- `shaders/lighting/HairLight.hlsl`: a pass of its own after direct and bounce light, for hair's pixels only, made and run only while the scene has hair (as skin's). It
  replaces all of a strand's light. A path goes from strand to strand, one light and one shadow ray at each, up to 20 strands. How many it takes was measured on a CPU
  copy with 130,000 strands: brown hair has all its light after 6, blond 93% after 12 and all after 20, near-white 93% after 20.
- The strands after the first take the first one's colour and roughness, so no material is asked: only where they are and which way they run.
- In the G-buffer a strand is the point on its axis, facing the camera, with its direction, radius, roughness round it and tilt in the Clear Coat's bits (`HairPack.h`).
- The denoisers get the first strand's white highlight as reflected light and the rest as diffuse.
- **Against the Reference** (blond, 12,000 thick strands, sun and sky, software renderer, no denoiser): thick hair 0 to 6% under, thin hair over skin 10 to 18% under in red
  and 2 to 9% in blue: skin's bounced light meets hair as a plain surface, without its glow.
  Brown hair: 0 to 8% under everywhere. A scene without hair is the same picture to the pixel as before, and so is skin (sunlight only); the pass is never made there.
- **Not checked**: frame time, memory and grain on a graphics card, what RayDenoiser and DLSS make of strands thinner than a pixel (the biggest risk), movement, Windows, a Mac.
- **On a graphics card** (RTX 5050, 2026-12-23): strands in real time work; RayDenoiser is much noisier on them than on other surfaces.

## As built: step 4, Hair Simple (branch `hair-simple`)

- `shaders/BrdfHair.h`: a strand's two highlights (HairScatter.h's: Marschner 2003, d'Eon 2011, Chiang 2016) averaged over its width, as a card doesn't know where across
  a strand the light lands, fitted by us to formulas without a loop. The tests check them against the strand. What a strand lets through is the
  card's diffuse colour and its light from behind.
- **No new storage and no pass of its own**: the way the strands run is an angle in the place of the clear coat (-2 to -3; cloth has -1), the white highlight's strength in the
  coat's roughness, the second highlight's colour where the reflection's is.
- For the denoisers it is as cloth: fully rough, its highlights the specular light.
- The scales' lean is fixed (2 degrees), as is the roughness round a strand (0.3).
- **Opacity Map**, in Standard, Translucent and Cloth too: a `channel` texture (`cutout from BaseColorMap or OpacityMap`), packed with a material's other single maps and read
  by the opacity micromaps. The importer fills it.
- **Against the Reference** (software renderer, sun and sky, no denoiser): 0 to 8% apart. A scene without hair is the same picture to the pixel as before.
- **Not checked**: a graphics card (frame time, the denoisers), a downloaded character, Windows, a Mac. A map of the strands' directions (Character Creator's flow maps)
  isn't read.
