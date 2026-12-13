# Decision 0010: how a terrain's trees are written down

Status: **proposed** by Claude, 2026-10-19, with terrain step T6b (trees by rules). the author decides
with the T6b pull request.

## Context

The terrain plan (settled with 2026-10-17): trees belong to the terrain like grass, a rule
names a prefab for *what* and the terrain decides *where*; **all trees are drawn, always** (shadows
and silhouettes at any distance); **stable placement**: "each tree a fixed candidate spot in a
seeded grid cell, the rules deciding only whether it grows there and how, so a stroke never
reshuffles the forest"; hand edits on top (placed and erased trees, T6c). Decision 0009 gives the
grass fields and decision 0008 the rule format, both reused.

## Decision (proposed)

A new Terrain field, `trees` ("Trees" in the Inspector), a list edited and overridden whole like
`grass`. Each entry:

| Field | Meaning |
| --- | --- |
| `id` | never changes (hand edits, T6c, are kept by it) |
| `enabled` | whether these trees stand (off keeps the settings) |
| `name` | what to call it (Oaks, Pines) |
| `prefab` | a prefab's GUID, as grass's (Tree Bark and Tree Leaves for the sway) |
| `spacing` | metres: the terrain is cut into squares this size, each holding at most one tree, somewhere inside it (default 10 m: about 10,000 trees per km² where the rules say fully yes) |
| `seed` | other spots, the same spacing |
| `minScale`, `maxScale` | each tree's size (0.8 to 1.2) |
| `followSlope` | 0 upright (the default: trees grow straight up), 1 leaning with the ground |
| `rules` | grass's rule filters, with `Layer` (decision 0009); the result is how likely a square holds its tree. No rules: everywhere |

- **Stable spots:** each square's spot, size, turn and chance come from a hash of the type's `id`,
  its `seed` and the square alone, so changing rules, sculpting or painting only decides whether a
  tree stands (and moves it up or down with the ground); it never shuffles the forest. Changing
  Spacing or Seed does pick new spots.
- **Not saved:** where trees stand is worked out, like grass. Hand edits (placed and erased trees)
  go into the terrain's data file (a chunk per tree type, by its `id`). *As built (T6c,
  2026-10-19):* chunk kind 3 (decision 0007); placed trees keep their spot, size and turn and follow
  the ground's height, whatever the rules; erased trees are the type's Spacing squares, so changing
  Spacing (or Seed) makes the erasures fall on other trees; the brushes: place (each new tree at
  least 0.7 Spacing from every other), Shift erase, Ctrl back to the rules alone.

## Consequences

- Trees go to the GPU scene as engine-made instances, one BLAS per tree mesh shared by all (as
  grass, through the same pool), all of them at any distance; clicking a tree selects its Terrain.
  Cost: one TLAS entry per tree (about 0.7 ms per 100,000 rebuilt per frame while anything sways),
  plus the swaying mesh's vertices in its material's Copies.
- A field per type rather than a density: a grid spot per square is what keeps a forest stable
  under edits, and Spacing reads as foresters think ("a tree every 10 m").

## Alternatives considered

- **Trees as grass with a density:** random spots per tile; raising the density keeps old trees,
  but tiles' spots don't guarantee spacing (two trunks can meet), and a forest wants even gaps.
- **Realized trees** (spec 02's "realized scatter": real prefab instances in the scene file):
  colliders and gameplay components per tree, but thousands of scene lines; kept for later, as a
  "make these real" step on chosen trees.
