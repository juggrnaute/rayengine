# Decision 0008: how a terrain rule is written down

Status: **accepted** by the author, 2026-10-18 ("OK. lets do it"; proposed by Claude the same day), before terrain step T4 (the
terrain plan's decision B).

## Context

From T4 on, a terrain decides things by rules: where each layer covers the ones below it (T4),
where grass grows and how thick (T7), where trees stand (T6), and later where a height step
applies (a mask). Spec 02 commits to **one rules system for all of it**: "Heightmap generation,
auto-texturing, live scatter and realized scatter share the same rule inputs ... and the same rule
evaluator", so that one rule like "steep rocky slopes" can put rock on, take grass off and place
boulders at once. The terrain plan lists the inputs (height, slope, slope direction, curvature,
cavity and sky visibility, flow, distance to water, noise, painted masks), says each is "shaped by
a range with soft edges, combined by multiply, add, max, subtract", and that rules are component
fields, overridable like any field.

What a rule says goes into scene and prefab files, so its shape is hard to change once terrains are
built with it. How rules are worked out (on the GPU, at what resolution, cached or not) is the
engine's business and can change freely.

## Decision (proposed)

### 1. A rule is a list of filters; each filter turns one input into 0 to 1

Every thing a rule decides (a layer, later a grass type, a tree type, a height step's mask) holds a
`rules` list. Each entry is a **filter**: it reads one input at each spot of the terrain, shapes it
into a number from 0 (no) to 1 (yes), and combines it with the filters above it in the list. The
list's result is how much the layer covers there (or how thick the grass, how likely a tree).

    "rules": [
      { "id": "a1", "input": "Slope", "min": 35, "max": 90, "fade": 8, "combine": "Multiply" },
      { "id": "b2", "input": "Noise", "min": 0.4, "max": 1, "fade": 0.15, "combine": "Multiply",
        "size": 30, "seed": 7 }
    ]

reads "rock where it's steeper than about 35 degrees, broken up by noise". The same few fields
for every input, so every filter looks and edits the same in the Inspector:

| Field | Meaning |
| --- | --- |
| `id` | never changes (painting and later overrides point at a filter by it) |
| `input` | what is read (table below) |
| `min`, `max` | the range that counts fully, in the input's own units |
| `fade` | how far outside the range it fades to nothing (the soft edge), same units; 0 is a hard edge |
| `invert` | everything outside the range instead |
| `combine` | how it meets the filters above it: `Multiply` (and; the default), `Max` (or), `Min`, `Add`, `Subtract` |
| `strength` | 0 to 1: how much this filter counts (1 fully; 0 as if it weren't there) |
| input's own | a few extra fields for inputs that need them (noise: `style`, `size`, `seed`, `octaves`; direction: none; mask: which one) |

The first filter's `combine` is ignored (it starts the result). *Amended when built (2026-10-18):*
the first layer covers everywhere; a later layer with no rules and no Weight Map covers nothing,
as in T1, so adding a layer doesn't hide the ones below until it's given a rule.

### 2. Inputs in real units

| `input` | Units | When |
| --- | --- | --- |
| `Height` | metres above the Terrain's position (as the Height field) | T4 |
| `Slope` | degrees, 0 flat to 90 sheer | T4 |
| `Direction` | degrees the slope faces, 0 = towards -Z (the top of a heightmap, "north"), 90 = +X | T4 |
| `Curvature` | -1 (hollow: gullies, creases) to 1 (bulging: ridges, edges), measured over `size` metres | T4 |
| `Noise` | 0 to 1, the same noise as height steps (`style`, `size`, `seed`, `octaves`) | T4 |
| `Map` | 0 to 1, an image stretched over the terrain (today's Weight Map becomes this) | T4 |
| `Water` | metres from the nearest water's edge (negative under water) | T4 or later |
| `Sky` | 0 to 1, how much sky the spot sees (cavities and overhang shade dark) | T5 |
| `Flow` | 0 to 1, how much water would run through it (drainage lines, streaks) | T5 |
| `Layer` | 0 to 1, how much another layer covers there (grass only where Grass is, no trees on Rock) | T6, T7 (*as built in T7a:* how much of the layer *shows*, the layers above it taken off; named by the layer's `id`; grass and trees only: decision 0009) |

Real units because an artist thinks "rock above 35 degrees", "snow above 450 m", not "0.39 of
the range"; and a rule keeps meaning the same thing when the terrain's size or Height changes. An
input this engine doesn't know (a newer one's) is kept in the file and counts as 1 (no effect),
with a warning, as an unknown height step is. *Amended when built (2026-10-18):* such a filter is
left out, as if it weren't there (so a layer left with none covers nothing, rather than everything).

### 3. Rules first, painting on top

Hand painting (T4's layer brush; T7's grass brush) is stored in the terrain's data file (decision
0007) as a change per layer, from -1 to 1, added to the rules' result and kept between 0 and 1.
So painting "more rock here" survives any change to the rules, and changing the rules never loses
painting. A paint chunk names its layer by the layer's `id`, so reordering layers keeps paint on
the right one. *As built (T4b, 2026-10-18):* painted at the Splat Resolution (resampled if it
changes), int8 in the file (1/127 steps), floats in memory. Painting a layer raises it and lowers
every layer above it, so it shows wherever it's painted (stacked layers would otherwise hide it);
Shift lowers it alone; Ctrl takes every layer's painting back towards none. A deleted layer's
painting stays in the file, so undoing the delete brings it back.

### 4. Layers keep stacking as now

A layer's rules give how much it covers the layers before it (as its Weight Map does in T1), not a
share of 100% among all layers. Stacking is what Photoshop, Gaea and Substance users expect ("rock
over dirt over grass"), it needs no balancing when a layer is added, and the Terrain shader already
works this way.

## Consequences

- One rule format to learn, used by layers now and grass, trees and masks later; one evaluator to
  build and measure, live under the brush (the plan's auto-repaint). *As built in T4:* on the CPU,
  on all cores, at the Splat Resolution, re-working only what a brush or step moved; moved to the
  GPU if measurements ask for it (the format doesn't change).
- Nested lists in the Inspector: each layer's foldout holds its own list of filters (the list editor
  learns to show a list inside a list entry). Overridden with the layers list, as a whole.
- Today's per-layer Weight Map field stays readable: a layer with a Weight Map and no rules reads
  as one `Map` filter, so T1 terrains look the same.
- `min`/`max`/`fade` covers soft ranges, not every shape (a bump in the middle of a range, say).
  A curve can be added later as another field on the same filter without changing old files.

## Alternatives considered

- **Fixed fields per layer** (height from/to, slope from/to, one noise; as MicroSplat's or Unity's
  simplest auto-texturing): the simplest Inspector, but no way to say "steep *or* high", no second
  noise, and a different set for grass and trees: against "one rules system".
- **A separate list of rules naming their layer** (flat, beside the layers): no nested list in the
  Inspector, but a layer's rules are scattered through a long list, and grass and trees would each
  need one too.
- **Curves instead of ranges** (Gaia's filters): the most flexible shape, but a curve editor is a
  big piece of UI and curves are hard to read in a text file; a range with fades covers nearly every
  case artists reach for, and curves can still come later (above).
- **Inputs scaled 0 to 1** (Gaia's normalised height): rules would change meaning whenever the
  terrain's Height or size changes.
