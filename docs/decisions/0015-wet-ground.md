# Decision 0015: the engine wets the ground where the water has been, after its shader

Status: **accepted** by the author, 2026-10-23 (proposed by Claude the same day, as "option 1": "yes,
let's try option 1. go ahead").

## Context

Once the swash ran up and slid back down the beach properly (the run-up solver, `docs/plans/water.md`
R4b), the biggest thing missing from a beach was the sand the backwash leaves behind: dark and,
for a second or two, glossy with a film of water, drying over tens of seconds. The swash already
knows where its water has been, every frame. The question was who turns that into the ground's
look. 2026-10-23: "tell me how wet sand would work, does it modify the terrain shader, or is
it only limited to water shader changes".

Two ways were weighed:

1. **The engine applies it** to any solid surface's material after the surface's own shader has
   run, where the swash says the sand is wet. No shader changes; everything solid by the water
   (terrain, rocks, a pier's posts) gets wet alike, as real ones do.
2. **Each ground shader applies it**, from a new `wetness` input. More control per material, but
   every ground shader must opt in, and one that doesn't stays dry beside the waves.

## Decision

1. **The engine wets solid surfaces after their shader** (option 1). In `SceneAccess.hlsli`'s
   `GetSurfaceHitWithShader`, the one place every renderer (the camera's pass, the light's
   bounces, the Reference) turns a shader's output into a material, any surface that isn't
   Transparent has its material changed by how wet the ground is there (`surface/Wet.h`):
   - its diffuse colour darkens, by up to `WET_DARKEN` (0.45) when soaked (water fills the gaps
     between the grains: less light scatters back out; Lekner and Dorf 1988);
   - while a film of water still lies on it (the first two seconds of drying), it is no rougher
     than a water film (`WET_FILM_ROUGHNESS`, 0.08) and reflects at least as much as water does.
2. **The wetness comes from the swash**: each cell of the swash's grid is wet (1) while water covers
   it, drying to about a third in `SWASH_DRYING` (20) seconds once it's gone (`SwashWetness`); it shows
   on ground bare or under a little water, fading out by 30 cm deep (`SwashWetShown`: the sand the
   backwash bares below the still level, and under an uprush's thin sheet, is wet; the sea floor
   under real depth is left as it is, so the swash's square doesn't show under the sea). At first
   only sand above the still water counted, which left the drawn-down strip by the water dry
   (2026-10-23: "parts of the beach closer to the water dont get affected by wetness"). The
   map the shaders read is `EngineBlock::wetTexture` (`OceanWetness`), fading out over the grid's
   last 4 m.
3. **The Water's Wet Sand toggle** (on by default, only with Surf) turns it off: no map, no change
   to any material.
4. **Shaders aren't told.** A surface shader can't see or undo the wetting. If a material must never
   look wet (something under a roof by the water), the way is a per-material opt-out added then,
   not a change to the shader contract.

## Consequences

- What a solid surface looks like is no longer only what its shader says: near the water, the
  engine changes it afterwards. `docs/shaders.md` says so where it describes what the engine does
  with a shader's output.
- The wetness that follows each wave exists only where the swash runs (64 m round the camera).
  Beyond it, out to the shore map's 256 m, every waterline has a static damp strip instead
  (`SwashDampBand`: from the surface's own height above the still water, damp at the waterline, dry
  by about the waves' run-up height, never the fresh film), blended over the swash's last 4 m (the author,
  2026-10-23). Wetness is only near the water's level, so something standing over wet sand (a branch)
  stays dry.
- Colour and shine only: no puddles, footprints or darker sand under foam. The sea floor under more
  than 30 cm of water isn't darkened anywhere (it's seen through the water's own colour).
- Cost: one small texture read for each solid surface hit inside the swash's area, by every
  renderer, and a little more work in the swash's pass; turning Wet Sand off removes it.
- Reversible while nothing depends on it: the change is one block in `GetSurfaceHitWithShader` and
  the swash's wetness channel.
