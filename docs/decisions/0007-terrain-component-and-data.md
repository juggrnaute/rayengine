# Decision 0007: the Terrain component and its data file

Status: **accepted** by the author, 2026-10-17 ("let's go for it"; proposed by Claude the same day), before terrain step T1
(`docs/plans/terrain.md`, decisions A, C and D). Hard to reverse: every scene with a terrain is
written in this shape.

## Context

2026-10-17: a self-contained terrain tool, a plain heightmap in tiles as Unity's, Unity's
sizes to start, and "the entire terrain data could live on the component" (in Unity a duplicated
Terrain shares its TerrainData). The data is too big for the text scene file (a 513 by 513
heightmap is half a million numbers), so the component holds the settings and a binary file holds
the heavy part. The plan settles that only hand edits are stored; everything rules make is worked
out again.

## Decision

### The component's fields

| Field | Default | Meaning |
|---|---|---|
| `enabled` | true | As every component. |
| `width`, `length` | 1000, 1000 | Metres along the entity's X and Z; the terrain starts at the entity's position and extends along +X and +Z, as Unity's. |
| `height` | 600 | Metres from the lowest possible point to the highest. Heights are 16-bit, so steps of about 9 mm at 600 m. |
| `heightResolution` | `"513"` (`"1025"` since 2026-10-18: the author, "513 is a little lofi vs the other assets") | Height samples along each side: 129, 257, 513, 1025, 2049 or 4097 (a power of two plus one, so tiles share their edges); saved by name, as every choice field (a drop-down in the Inspector). |
| `splatResolution` | `"512"` | Texels along each side of the layer weights (rules and paint, from T4). |
| `detailResolution` | `"1024"` | Texels along each side of each grass type's density map (used from step T7). |
| `heightSteps` | `[]` | The height stack, bottom first: a list of steps, each `{ "id", "type", ... }`, added up. T1 has one type, `Heightmap` (`texture`: an image's or a .raw/.r16 file's GUID, `strength`: how much of the Height its white reaches, `offset`: metres added); T3 adds noise and terraces. An empty stack is flat. *As built in T3 (2026-10-17):* each step also has a `blend` (`Add`, `Subtract`, `Max`, `Min`; Terraces reshapes the height so far instead); the fields of each type are listed in `docs/assets.md`, "Height steps". A step type this engine doesn't know is kept and left out of the height, with a warning. |
| `layers` | one layer, `"Ground"` | The material layers, in order: each `{ "id", "name", "color", "normal", "orm", "height", "weight", "tiling", "heightBlend", "parallaxDepth" }`. The textures are asset GUIDs and follow the library's other shaders (2026-10-17): colour, normal, ORM (occlusion, roughness, metallic) and a separate height map; `weight` is where the layer covers the ones below (see "Layers stack"). Tiling is in metres; `parallaxDepth` is how deep the layer's height map reaches, in metres (0: flat, the default). |
| `shader` + `shader.*` | Terrain | The Terrain library shader and its settings (decision 0006): triplanar slope, blend sharpness. A project can copy and change it. |
| `data` | `""` | Names the terrain's data file (below); given by the engine with the first hand edit (step T2: sculpting), so a terrain nobody has sculpted or painted has none. Not shown in the Inspector. |

Steps T3 to T7 add their own fields (layer rules, tree and grass rules, the detail distance) with
defaults, so files written by T1 still read. Every list entry has an `id` that never changes, so
rules, paint and overrides point at a layer or a step by its ID, not its position: reordering or
renaming layers never breaks paint. Every field takes per-instance overrides like any other
(decision 0003).

### Layers stack, by their weight maps (T1)

Layer 0 covers the whole terrain; each layer after it covers the ones before where its Weight Map
is white, as Photoshop's or Gaea's layers (T1: an image over the whole terrain, as Gaea, World
Machine and other terrain tools export per material; T4 adds rules and painting as more ways to
give a layer its weight). This replaced importing a splat map (Unity's weights that add up to one
across all layers): an ordered stack is what the rules (T4) work on too, and needs no packing of
weights into colour channels.

### Seen from above: -Z up

A heightmap or weight map lies over the terrain as the image does seen from above with +X to the
right and -Z up: the world is right-handed (+Z towards the viewer, decision 0002), so its top row
lies along the entity's edge (z = 0), the side the editor's camera first looks towards. (Unity is
left-handed, so the same image lies with +Z up there; a terrain moved between the two engines
needs its images flipped top to bottom.)

### Layers: the height map does two jobs

Each layer's height map (white high, black low) decides **how layers meet**: where rock and dirt
blend, the higher one wins, so rock pokes through between pebbles instead of fading like a
crossfade (`heightBlend` sets how sharp). The same map gives **parallax** (`Parallax`, as the
library's shaders: the surface looks carved into the texture's relief, stones standing out of the
dirt), done once on the blended height so layers meet in depth too. As everywhere in the library,
parallax is for what the camera sees directly; bounce and shadow rays skip it. Its cost with
several layers blending is measured in T1 (each parallax step reads every blending layer's height),
and the Terrain shader has a setting to turn it off. A layer without a height map is flat and
blends as a crossfade.

### Layers: no fixed limit in the file

`layers` is a list, so the number of layers is not part of the format. T1 draws up to 8 (more are
kept, with a warning that they aren't drawn); at each point it reads only the layers that show
there (working down from the top, it stops once the ground is covered), and parallax uses the 4
that show most, so the cost per ray depends on how many overlap, not on how many there are;
raising the limit later changes no files. (This answers the plan's decision C without a file
decision.)

### The data file: only the hand edits

- **What**: sculpting (as a change to the height the steps produce, so changing a step keeps the
  sculpting on top), painted layer weights, and later painted grass and placed or erased trees.
  Nothing rules make: generated height and rule-based layers are worked out again and cached in
  `Cache/`.
- **Where**: beside the file whose `data` field names it, in a folder named after that file:
  `Scenes/Island.scene` keeps its terrains' data in `Scenes/Island.scene.terrain/<data>.bin`; a
  terrain in a prefab keeps it beside the prefab. The engine owns these folders: the asset
  database gives them no sidecars and imports nothing from them; renaming or moving a scene in the
  editor moves its folder with it. Committed to git with the scene.
- **Layout**: a small header (a magic word, a version number, the resolutions it was written at)
  then chunks, each one kind of edit for one tile (64 by 64 height samples): untouched tiles take
  no space, and a stroke rewrites only the tiles it touched. Chunk kinds this version doesn't know
  are kept as they are when the file is rewritten. Not compressed at first (sparse tiles are most
  of the saving); a chunk has a flag for compression later, so adding it changes no older files.
- **Written** when the scene or prefab is saved (to a temporary file, then renamed over the old
  one, so a crash never leaves half a file). Until then edits live in memory and undo works on them.

As built (T2, 2026-10-17): magic `RTER`, version 1, the height resolution, the chunk size (64);
each chunk is its kind (1: sculpting, float32 metres per sample, row by row), flags (0), its square's
column and row, and its byte size. `src/TerrainEdits.*` reads and writes it.
Added in T4b (2026-10-18), still version 1 (an older engine keeps the new chunks as they are):
kind 2, a layer's painting for one square of 64 by 64 weight texels: the texels a side it was
painted at (uint32), the layer's `id` (uint32 length, then its bytes), then one int8 per texel
(-127 to 127 for -1 to 1).
Added in T7b (2026-10-18): a grass type's painting is a kind 2 chunk under the name `grass:<id>`.
Added in T6c (2026-10-19), still version 1: kind 3, a tree type's hand edits, one chunk per type
(square 0, 0): the type's `id` (uint32 length, then its bytes), the placed trees (uint32 count, then
float32 x and z metres from the corner, scale, turn in radians), the erased squares (uint32 count,
then uint32 column and row of the type's Spacing squares). At most 1,000,000 placed and 4,000,000
erased per type.

### Duplicates, prefabs and deleting: each terrain's data is its own

To the artist, every terrain's data is its own, unlike Unity's: sculpting one never changes another.
Underneath, copies share a file until one is edited (copy on write), so duplicating a 1 km terrain
is instant:

- **Duplicate**: the copy keeps the same `data`; the first edit to either gives the edited one a
  new `data` and a copy of the file.
- **Prefab instances**: an instance uses the prefab's data until it is sculpted or painted; then
  `data` becomes an override on that instance, with its data file beside the scene. "Revert" on
  the override returns it to the prefab's terrain.
- **Copy and paste into another scene**: the file is copied into the other scene's folder.
- **Deleting**: on save, data files in the folder that nothing in that file names any more are
  removed (so undoing a delete before saving brings the terrain back whole).

If a data file is missing (not committed, deleted by hand), the terrain shows what its rules make,
with a warning naming the file, and is never saved over until edited.

### Not in the file (free to change)

Tile size, levels of detail, the BLAS layout and the cache are the engine's business. At Unity's
default resolution (513) the whole terrain at full detail is about half a million triangles, around
50 MB with its BLAS, so **T1 draws every tile at full detail** (no popping, no cracks, every ray
sees the same surface) and adds coarser distant tiles only when a measured larger terrain (2049 is
about 8 million triangles) needs them.

## Consequences

- Scenes stay readable text; the binary part is small (only what was edited) and beside them.
- A terrain behaves like any other component: overrides, undo, duplicate, prefabs.
- Non-destructive by construction: steps, rules and hand edits are separate, so changing a rule or a
  step never loses painting or sculpting.
- Moving a scene outside the editor (Explorer) must move its `.terrain` folder too; the editor
  warns when a terrain's data is missing.
- Binary files in git don't merge: two people sculpting the same terrain at once conflict (as
  Unity's TerrainData). Git LFS can hold them later if they grow.

## Alternatives considered

- **Unity's way** (a TerrainData asset shared by duplicates): the author's reason against: duplicating
  should not silently share.
- **Everything in the scene file** (heights as text or base64): makes scene files huge and slow to
  diff, and every save rewrites the whole terrain.
- **Storing the final heights** instead of edits over the steps: simpler, but changing a noise
  setting after sculpting would then have to throw the sculpting away.
- **One data folder for the project** (`TerrainData/`): data would be left behind when a scene is
  copied to another project, and orphans are harder to find.
