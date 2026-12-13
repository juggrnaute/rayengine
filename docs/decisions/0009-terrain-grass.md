# Decision 0009: how a terrain's grass is written down

Status: **accepted** by the author, 2026-10-18 (merged with T7a, PR #121: "this is so cool"; proposed by
Claude the same day).

## Context

The terrain plan (settled with 2026-10-17) says grass belongs to the terrain, "rules then
the detail map (painted density, added or erased, per grass type)", grows only near the camera
(the detail distance, Unity's 80 m) in tiles worked out from the rules ("the same spot always grows
the same grass"), thinning towards the edge, and that a grass type names a prefab for *what*
(mesh and materials: Foliage, wind and all) while the terrain decides *where*. Decision 0008 gives
the rule format grass reuses.

What a grass type says goes into scene and prefab files, so its fields are hard to change once
terrains are built with them. Where each clump ends up is worked out, never saved.

## Decision

### 1. Two new Terrain fields

| Field | Inspector | Meaning |
| --- | --- | --- |
| `detailDistance` | Detail Distance | metres from the camera grass grows to (default 80; 300 since 2026-10-18, with far thinning); it thins over the last 30% so there's no line |
| `grass` | Grass | a list of grass types (below), edited and overridden whole like `layers` |
| `grassThinFrom` | Thin From | *added 2026-10-18 (branch `grass-pool`):* metres past which grass thins as the square of the distance and widens to keep the ground covered (default 100; 50 until 2026-10-19, when the author saw grass popping at 50 m and little cost at 100) |
| `grassMaxWiden` | Widen Up To | *added with it:* how much wider far clumps get at most, never taller (default 3; 1 turns the thinning off but the edge's) |

### 2. A grass type

    "grass": [
      { "id": "g1", "name": "Meadow", "prefab": "<prefab GUID>", "density": 2, "seed": 0,
        "minScale": 0.8, "maxScale": 1.2, "followSlope": 0.5,
        "rules": [ { "id": "r1", "input": "Layer", "layer": "grass", "min": 0.5, "max": 1, "fade": 0.3 },
                   { "id": "r2", "input": "Slope", "min": 0, "max": 30, "fade": 8, "combine": "Multiply" } ] }
    ]

| Field | Meaning |
| --- | --- |
| `id` | never changes (its painting, T7b, is kept by it) |
| `enabled` | *added 2026-10-18:* whether it grows (off keeps its settings); `true` by default |
| `name` | what to call it (Meadow, Ferns) |
| `prefab` | a prefab asset: every Static Mesh in it (nested prefabs too), placed as in the prefab, with its materials. A new field kind, *Prefab*, saved as the GUID |
| `density` | clumps per square metre where the rules say fully yes (0 to 100) |
| `seed` | another seed, another scatter with the same density |
| `minScale`, `maxScale` | each clump's size is picked between these |
| `followSlope` | 0 upright, 1 leaning with the ground; in between, part way |
| `rules` | decision 0008's filters, plus the `Layer` input (below). **No rules: grows everywhere** (unlike a layer, so adding a grass type shows something at once) |

### 3. The `Layer` input

A filter with `"input": "Layer"` reads how much of a terrain layer *shows* at each spot, 0 to 1:
its weight (rules and painting) with the layers above it taken off (grass doesn't grow where Rock
covers the Grass layer). It names the layer by its `id` in the `layer` field (the Inspector shows
the layers' names), so renaming or reordering layers keeps the rule. A layer that's gone reads as
0. Only grass (and, in T6, trees) can use it: a layer reading another layer could loop.

### 4. Painting on top (T7b)

As layers (decision 0008, section 3): a change per grass type, -1 to 1, added to the rules' result,
stored in the terrain's data file at the Detail Resolution, named by the grass type's `id`.
*As built (T7b, 2026-10-18):* in the layers' paint chunks (decision 0007, kind 2) under the name
`grass:<id>` (so a grass type and a layer can never share one); read between texels when the Detail
Resolution changes; painting more grows up to the Density even where the rules say none.

### 5. Where clumps grow (worked out, not saved; can change freely)

In 16 m tiles around the camera: each tile tries `density × 256` spots per type, each spot and its
size, turn and keep chance from a hash of the type's `id`, `seed`, the tile and the spot's number;
a spot grows when its keep chance is below the rules' result there. So the same spot always grows
the same clump, raising the density adds clumps without moving the others, and sculpting or
changing a rule only changes the tiles it touches.

*Amended 2026-10-18 ("I wish I could have it be viable out to 300"; his numbers: 80 to 300 m
cost about 2 ms, TLAS build +0.65 and bounce light +1.27, with 482,014 entities kept for 210,231
clumps showing):* far grass thins and widens (the two fields above). At 300 m with the defaults it
keeps about a fifth of the clumps (80,000 against 410,000 at 2 /m² in a test).

## Consequences

- Grass goes to the GPU scene as instances the engine makes (as the Water's tiles), one BLAS per
  mesh shared by all; clicking a clump selects its Terrain. No culling by view.
- *As built in T7a:* the instances are a pool of plain ECS entities (a transform and a mesh each,
  about 200 bytes), moved as clumps come and go, because the GPU scene reads only the ECS today
  (decision 0001). Spec 02 asks for scattered items without per-item ECS overhead (a compact array
  per tile fed straight to the TLAS); that's the lever if T7c's measurements show the entities
  cost. It changes no file.
- Cost grows with instances: about π × 80² × density per type (40,000 at density 2). The TLAS is
  built every frame for wind (about 0.7 ms per 100,000 leaning instances, `docs/research/deform.md`).
  Detail Distance and Density are the budget.

## Alternatives considered

- **Unity's detail prototypes** (a texture or a mesh, a colour tint, noise spread, a fixed
  min/max width and height): no rules, only painting. Against "rules then painting".
- **A mesh and a material per grass type** instead of a prefab: one less step for a single mesh,
  but a Megascans grass usually arrives as a prefab with several meshes or materials, and trees
  (T6) need prefabs anyway.
- **Density as 0 to 1 of a fixed maximum**: real units (clumps per m²) keep meaning the same thing
  when the terrain's size changes, as decision 0008's inputs do.
