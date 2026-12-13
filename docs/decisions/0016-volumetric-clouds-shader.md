# Decision 0016: volumetric Clouds shaders give density in a slab; the reference traces them first

Status: **accepted** by the author, 2026-10-23 (proposed by Claude the same day, from the research note
`docs/research/volumetric-clouds.md`: "Procedural clouds is fine for now. Truth first, whatever you
recommend"; "fine to start with panorama"; "ok, go ahead").

## Context

Lights and sky K4b: clouds that are real volumes, "maximum photorealistic" (2026-10-21).
Decision 0014 named the library shaders (Clouds Simple, the flat layer; Clouds, the volume, renamed
2026-10-23) and foresaw a `volumetric` flag. Clouds shaders today (K4a) give density on a flat
layer (`CloudInput.position`, 2D). A volume needs density at points in space, and the engine needs
to know the slab it's in. The research note's three choices, decided by procedural shapes
(no voxel assets yet), the truth first (the reference path tracer before the real-time light), and
in real time a sharp cloud panorama every pass reads before any per-pixel march.

## Decision

1. **`volumetric` on a Clouds shader's [Shader] line** (only model Clouds) makes its clouds fill a
   slab from the Clouds component's Altitude up through its new **Thickness** (metres, 2,500 by
   default; ignored by flat-layer shaders), curving with the planet as the layer does. The engine's
   block carries the thickness (`EngineBlock::cloudThickness`, word 248; 0: a flat layer).
2. **The same function and structs** (`void Clouds(CloudInput input, inout CloudOutput o)`), with two
   new inputs: `input.height` (metres above Altitude, 0 to `input.thickness`) and
   `input.thickness`. `o.density` is a physical amount: 1 stops `CLOUD_EXTINCTION` (0.05) of the light
   a metre, a cumulus's inside (`sky/CloudVolume.h`); at most 4 counts. Flat-layer shaders get
   both 0 and are unchanged.
3. **The column query**: asked with `input.height` -1, a volumetric shader returns an upper bound
   on its density anywhere in the slab's column within `input.footprint` metres (0: clear sky). The
   reference's tracking strides over clear sky by it and stays exact where it is a true bound; 4 is
   always right, just slow.
4. **The light, as the droplets scatter it**: Jendersie and d'Eon's approximate Mie phase function
   (2023) for 20 micrometre droplets, albedo 0.999, in the reference and (K4b-2) in real time alike.
5. **Truth first** (K4b-1): the reference path tracer walks through the clouds for real (delta
   tracking, ratio tracking towards the sun, the walk's scatterings not counted against Bounces);
   the real-time passes show a stand-in layer (the density a little below the slab's middle) until
   K4b-2 brings the panorama and the shadow map marched through the volume, tuned against the
   reference.

## K4b-2: how the real-time passes draw them (2026-10-23)

6. **A cloud panorama** round the camera (2048 x 1024 texels over the sky above the horizon, finer
   towards it), marched a share a frame and blended, which every real-time pass reads instead of the
   flat layer; their shadows from a map of the cloud the sun's light crosses through the slab.
   Panorama first, the camera's own march later if needed ("fine to start with panorama").
7. **Clouds thin out with distance** from the camera across the ground (`CloudDistanceFade`, gone at
   CLOUD_REACH, 60 km), in both renderers alike, so they end the same way in each.
8. **The real-time light is fitted to the reference's**: the octaves' numbers (`CloudOctaves`) were
   chosen against a random walk through uniform slabs of cloud, and a test keeps them close.

## K4b-4: a high flat layer (2026-10-24)

9. **A volumetric shader may add one flat layer above its slab** (the library's Cirrus): asked with
   `input.height` -3 for its altitude (0: none), then with -2 for its density at points of it, as a
   flat layer's. Drawn behind the slab's clouds in both renderers; no shadow. Thin high cloud looks
   right flat, and the slab needn't reach 12 km.

## The cover map (2026-10-24)

10. **A volumetric shader with `covermap` gives its layers' 2D cover on request** (`input.height` -4:
    up to four, in `o.density` and `o.color`), which the engine keeps in one RGBA8 texture, 2048
    texels over 140 km round the camera, remade a few rows a frame (after an edit, a camera move of
    5 km, or a minute of the clouds' time), and the shader reads (`CloudCoverRead`) while marched.
    Why (2026-10-24: "lets go after performance", the panorama at about 4 ms): counted in
    `tools/cloudsim`, four fifths of the march's look-ups were in empty sky, each working the cover
    out from noise; with the map, a third of the noise and texture work. One texture with a layer a
    channel, not one per layer ("let's move forward with that plan, one four-channel
    texture"): one read gives all four; the cost is one shared resolution and four layers at most.
    The shader still decides everything about its clouds; a shader without `covermap` runs as before.
    The column query (-1) and the flat layer (-2) still work their cover out (they're asked rarely).
    The reference path tracer doesn't read the map yet (to decide: it would make both renderers'
    cloud patterns match exactly, softened to the map's 68 m).

## Consequences

- A Clouds shader can be a flat layer or a volume; the Clouds component offers both (Clouds Simple
  first, the default, until the volume is drawn in real time).
- User volumetric shaders must answer the column query honestly (or with 4).
- The reference path tracer is slow in thick clouds (hundreds of scatterings a path): it's the
  measure, not a preview.
- Reversible while only the library's Clouds uses it.
