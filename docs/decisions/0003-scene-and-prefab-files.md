# 0003: Scene and prefab files

Status: **accepted** by the author, 2026-10-10 (Euler rotation in Unity's order, `prefabPath` as a
reading aid, one line per instance). Implemented in step 4 (`src/scene/SceneFiles`,
`SceneDocument`); the sample files below are checked byte for byte by `tests/PrefabTests.cpp`.

From the approved plan: our own small JSON-based format, one file per scene or prefab, one line
per instance where possible, stable IDs, and a version number in every file.

## A prefab file

`Assets/Rocks/Rock.prefab`, a rock with one material slot changed from the mesh's default:

```json
{
  "type" : "prefab",
  "version" : 1,
  "entities" : [
    {
      "id" : "e1f04c2a",
      "name" : "Rock",
      "components" : {
        "StaticMesh#5b1d" : { "mesh" : "9a3c0b7e2f514c8d8e1f6a2b3c4d5e6f" },
        "MaterialSlots#c77e" : { "Material.001" : "3f2a9c1e7b4d4e0f9a8b6c5d4e3f2a1b" }
      }
    }
  ]
}
```

- **One entry per entity.** Step 4 prefabs have one entity (the root). Children (step 7) are
  more entries with a `parent` field and their own `Transform`, so the format doesn't change then.
- **Components are keyed by a stable ID**: the component type plus a short random tag
  (`StaticMesh#5b1d`). The tag never changes once made, even if the entity is renamed or moved in
  the hierarchy; that's what overrides point at (spec cases E, F and G). The type in front keeps
  files readable.
- **The root has no `Transform`**: where a prefab is placed is up to each instance.
- **Assets are referenced by GUID** (`mesh`, materials), as everywhere else.
- `MaterialSlots` is optional in the file. Without it, the entity isn't drawn (since 2026-10-12, at
  the author's request: a Static Mesh alone is an invisible mesh, for invisible walls once colliders
  exist); with it, slots it doesn't set use what the mesh's `.meta` assigns.

## A scene file

`Assets/Scenes/Beach.scene`, three rocks and a lamp (the engine has no `Light` component yet; the
lamp shows what an override of a number looks like):

```json
{
  "type" : "scene",
  "version" : 1,
  "instances" : [
    { "id" : "a91f03c7", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 3, 0, -2 ], "rotation" : [ 0, 45, 0 ] },
    { "id" : "4c0e88d2", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 5, 0, -1 ], "scale" : 1.3, "overrides" : { "MaterialSlots#c77e" : { "Material.001" : "b0c41d9e5f6a4b3c8d2e1f0a9b8c7d6e" } } },
    { "id" : "f02b6d11", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "name" : "Big Rock", "position" : [ 8.5, 0, 0.25 ], "rotation" : [ 0, 120, 0 ], "scale" : [ 2, 1.5, 2 ] },
    { "id" : "0d9e3a70", "prefab" : "c3b2a1f0e9d84c7b6a5f4e3d2c1b0a99", "prefabPath" : "Props/Lamp.prefab", "position" : [ 4, 0, 1 ], "overrides" : { "Light#0a9f" : { "intensity" : 3.5 } } }
  ]
}
```

- **One line per instance**, so moving one rock changes one line in a git diff, and merges of two
  people's edits to different rocks don't conflict.
- `id`: the instance's stable ID within the scene (8 hex characters). Saves and overrides from
  outside (later: nested scenes, save games) point at it.
- `prefab`: the prefab's GUID. `prefabPath` is a reading aid only: the engine ignores it when
  loading and rewrites it on every save, so a renamed prefab is still found (by GUID) and the hint
  catches up on the next save.
- `position` in metres; `rotation` in degrees around X, Y and Z, applied in Unity's order (Z,
  then X, then Y); `scale` as one number (uniform) or three. The instance's own placement is not an
  override; every instance has one.
- **Values left at their default are left out**: no `rotation` means no rotation, no `scale`
  means 1, no `name` means the prefab's name.
- `"active" : false` (added 2026-10-11) switches the instance off (Unity's SetActive): kept and
  saved, not drawn. Written only when false, so existing files are unchanged. An older engine keeps
  it as an unknown field and writes it back untouched.
- A prefab's name is its file's name (as in Unity): the root entity's `name` in the prefab file is
  kept equal by the editor's rename and duplicate, and if it differs (a rename outside the
  editor), the file name wins.
- `overrides` holds **only what this instance changes**, per field, under the component's stable
  ID. Reverting a field removes it from the line. Everything not listed comes from the prefab, so
  editing `Rock.prefab` updates every rock except the fields they override.
- Numbers are written with up to 6 significant digits (`0.25`, never `0.25000000372529`).

## What the engine guarantees

- **It never loses what it doesn't understand.** An instance whose prefab is missing, a component
  type it doesn't know, a field it doesn't know: all kept as they are and written back on save,
  with a warning, rather than dropped.
- **Every file has `type` and `version`.** An engine refuses files from a newer version instead of
  guessing; older versions are upgraded on load.
- **Prefabs and scenes are assets** like any other: they get `.meta` sidecars and GUIDs, so scenes
  can be renamed or moved freely.
- Large scenes split into several files (by area or layer) later; each file keeps this format.

## Choices confirmed

1. **Rotation as Euler degrees** (what the inspector shows and what you'd type by hand) rather
   than quaternions (exact, but four unreadable numbers), applied in Unity's order. Unity's
   per-axis rotation matrices are numerically the same as ours, so the same numbers give the same
   matrices; only the direction Z points differs.
2. **`prefabPath` as a reading aid** next to the GUID, kept up to date on save but never trusted
   on load.
3. **One line per instance**, even when it gets long (overrides included).

## Alternatives considered

- **flecs's own JSON** serialization: follows flecs internals (entity names, pair syntax), not our
  prefab model; ruled out in the plan.
- **One indented block per instance** (like the prefab file): easier to read a single instance,
  but a scene of 10,000 rocks becomes 100,000 lines and diffs get noisy.
- **Overrides keyed by component type** (`StaticMesh.mesh`): readable, but breaks as soon as an
  entity has two components of a type, and can't tell a deleted-and-re-added component from the
  original (spec cases F and G).

## Extension for step 7: children, variants, nesting, added and removed components, parenting, built-in prefabs

Status: **accepted** (2026-10-12: "I'll have to defer to your judgment for now"; built in
step 7 on branch `m1-nested-prefabs`: `src/scene/SceneFiles`, `SceneDocument`). The samples below
are the engine's own output, checked byte for byte by `tests/NestedPrefabTests.cpp`. If the author
wants to revisit any of it once he has used it, it can still change before files made with it
pile up in real projects.

Everything above stays as it is. A file that uses none of this keeps `"version" : 1` and is
written byte for byte as before; a file that uses any of it is written as version 2, so an engine
from before step 7 refuses it instead of misreading it.

### One idea runs through all of it: an address

Overrides, added and removed components, and parents all point at something inside a prefab by
an **address**: stable IDs joined with `/`.

- The last part names a thing inside one prefab file: a component (`MaterialSlots#88c0`, it has a
  `#`) or an entity (`c93d0a5f`, 8 hex characters).
- Every part before it is a **nested prefab instance** to step into: `5e7a91c0/MaterialSlots#88c0`
  means "the component MaterialSlots#88c0 of the prefab placed as entity 5e7a91c0".
- Ordinary children inside one file are not part of the path. Component and entity IDs are unique
  within their file, so moving Flame under a new child (spec case E) changes no address.
- An entity part means that entity's own fields: `position`, `rotation`, `scale`, `name`,
  `active`. A nested prefab instance's entity is that prefab's root.

### A prefab with a child (Torch, with a Flame)

```json
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "7b20c4e1",
      "name" : "Torch",
      "components" : {
        "MaterialSlots#88c0" : { "Wood" : "" },
        "StaticMesh#1f3a" : { "mesh" : "6d0e..." }
      }
    },
    {
      "id" : "c93d0a5f",
      "name" : "Flame",
      "parent" : "7b20c4e1",
      "position" : [ 0, 0.45, 0 ],
      "components" : {
        "StaticMesh#a7d2" : { "mesh" : "b3f1..." }
      }
    }
  ]
}
```

- A child is one more entry with `parent` (an entity ID in the same file), as the step 4 note
  promised. Its placement relative to the parent is written as on a scene line (`position`,
  `rotation` in Unity's Euler degrees, `scale`, left out at their defaults). In the engine it is a
  Transform component like any other; in files it reads the same everywhere.
- The root still has no placement: that's each instance's.
- Entries are in hierarchy order (a parent before its children, siblings in their order).

### Nesting (a Wall with a Torch, the Wall dims and chars its torch)

```json
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "a3c51e09",
      "name" : "Wall",
      "components" : {
        "StaticMesh#5b1d" : { "mesh" : "9a3c..." }
      }
    },
    {
      "id" : "5e7a91c0",
      "parent" : "a3c51e09",
      "prefab" : "40b742116dfd439aa9befe89edd972ad",
      "prefabPath" : "Props/Torch.prefab",
      "position" : [ 0.8, 1.6, 0.15 ],
      "rotation" : [ 0, 0, -20 ],
      "overrides" : { "MaterialSlots#88c0" : { "Wood" : "01db339bb1594679829e72cfe4a024af" } }
    }
  ]
}
```

- An entity with `prefab` is a **nested prefab instance**: it brings the whole Torch (Flame
  included), and holds only what the Wall changes, exactly as a scene line does (`overrides`,
  `added`, `removed`, a `name` of its own). Its name defaults to the Torch's.
- Resolution order (spec): the scene instance's override, then the Wall's override, then the
  Torch's value. Each level stores only its own changes.

### A variant (Torch Blue, based on Torch)

```json
{
  "type" : "prefab",
  "version" : 2,
  "entities" : [
    {
      "id" : "0f6b2d93",
      "name" : "Torch Blue",
      "prefab" : "40b742116dfd439aa9befe89edd972ad",
      "prefabPath" : "Props/Torch.prefab",
      "overrides" : { "MaterialSlots#88c0" : { "Wood" : "219a4e8ced8d4aa1b3ebd1305c4fceb7" }, "c93d0a5f" : { "scale" : 1.5 } }
    }
  ]
}
```

- **A variant is a prefab whose root is an instance of its base**, as in Unity. So it is not a
  new mechanism: it overrides, adds and removes with the same fields as anything else, and more
  entries can hang children under it (`"parent" : "0f6b2d93"`, or under the base's Flame:
  `"parent" : "0f6b2d93/c93d0a5f"`).
- Editing Torch reaches Torch Blue and every instance of either, except what each overrides.

### A scene using all of it

```json
{
  "type" : "scene",
  "version" : 2,
  "instances" : [
    { "id" : "a91f03c7", "prefab" : "1aa5e680d5c74ec29d9726913c4beaab", "prefabPath" : "Walls/Wall.prefab", "position" : [ 3, 0, -2 ], "overrides" : { "5e7a91c0/MaterialSlots#88c0" : { "Wood" : "219a4e8ced8d4aa1b3ebd1305c4fceb7" }, "5e7a91c0/c93d0a5f" : { "active" : false } } },
    { "id" : "4c0e88d2", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "position" : [ 5, 0, -1 ], "removed" : [ "MaterialSlots#c77e" ] },
    { "id" : "6a2f90b4", "prefab" : "c3b2a1f0e9d84c7b6a5f4e3d2c1b0a99", "prefabPath" : "Props/Lamp.prefab", "position" : [ 4, 0, 1 ], "added" : { "0b44d1e8" : { "MaterialSlots#3c9e" : { "Shade" : "01db339bb1594679829e72cfe4a024af" } } } },
    { "id" : "3d5c8e21", "prefab" : "builtin:Group", "name" : "Beach Rocks", "position" : [ 20, 0, 0 ] },
    { "id" : "f02b6d11", "prefab" : "77d1e0b4c9a24f5e8b3a1c0d9e8f7a6b", "prefabPath" : "Rocks/Rock.prefab", "parent" : "3d5c8e21", "position" : [ 1, 0, 2 ] },
    { "id" : "0d9e3a70", "prefab" : "9171d862ba394344bff7290f20ab4dc2", "prefabPath" : "Props/Torch Blue.prefab", "parent" : "a91f03c7/5e7a91c0", "position" : [ 0, 0.3, 0 ] }
  ]
}
```

- Still **one line per placed instance**; children are lines of their own with a `parent`, not
  lines nested inside their parent's. Reparenting changes one line, and a Group of 5,000 rocks
  doesn't rewrite 5,000 lines when it moves.
- **`parent` is an address, not just an instance ID.** Its first part is a line in this scene;
  any further parts step into that instance's prefab. Above, a Rock sits in a Group
  (`3d5c8e21`), and a Torch Blue hangs from the torch inside a wall (`a91f03c7/5e7a91c0`). Later,
  equipment hangs from a character's socket entity the same way
  (`"<character>/<socket entity>"`; `docs/research/characters-skinning-retargeting.md`), so nothing
  assumes the parent is a placed instance's root.
- A child's `position`, `rotation` and `scale` are relative to its parent, as in Unity's
  Inspector. Siblings keep the file's order; a child line may come anywhere in the file.
- `overrides` keys are addresses: the wall's torch is recoloured (`5e7a91c0/MaterialSlots#88c0`)
  and its flame switched off (`5e7a91c0/c93d0a5f`). A plain step 4 override (`MaterialSlots#c77e`)
  is the same thing with nothing to step into.
- **`added`**: components this instance adds, grouped by the entity they go on (its address;
  `0b44d1e8` is the Lamp prefab's root, which has a Static Mesh but no Materials), each with a new
  ID made for it. Its fields are the
  added component's values (there's no prefab value to override). Adding to the wall's flame
  would be `"5e7a91c0/c93d0a5f" : { ... }`.
- **`removed`**: addresses of the prefab's components this instance removes (the second rock
  drops the prefab's Materials, so its mesh's own assignments show). A removed component
  keeps nothing; restoring it brings back the prefab's values. Overrides on it are erased when it
  is removed (reported, undoable, spec case F). Removing an added component just deletes it from
  `added`.
- Children of a prefab can't be deleted on an instance (Unity's rule); switching them off
  (`"active" : false`, Alt+Shift+A) is how one instance hides its torch.
- **Swapping a nested prefab** (added 2026-10-12 at the author's request): an entity override with
  `"prefab"` puts another prefab where a nested one was, on that instance only:
  `"overrides" : { "5e7a91c0" : { "prefab" : "<Lantern GUID>", "prefabPath" : "Props/Lantern.prefab" } }`.
  `prefabPath` is a reading aid here too, rewritten on save. The swapped-in prefab sits where the
  old one was (its placement, name and active overrides stay); what the levels above changed
  inside the old one no longer applies (as spec case G), and what the instance changes inside the
  new one is addressed through the same entity (`5e7a91c0/MaterialSlots#3b3b`). Taking the
  override out swaps it back. The same field works in a prefab file, in a nested entity's or a
  variant root's `overrides` (a "Wall Lantern" variant of Wall swapping its Torch); the outer level
  wins when two levels swap the same entity. Only nested prefabs can be swapped: a plain child
  (the Torch's Flame) can't, and a swap of one is ignored with a warning. An engine from before
  this addition keeps the field and writes it back, but shows the old prefab.

### Built-in prefabs: `"prefab" : "builtin:<Name>"`

- A built-in prefab (spec 01) is defined in the engine's code, not in `Assets/`, so there is no
  file and no GUID. A scene points at it by name: `"prefab" : "builtin:Group"`, and writes no
  `prefabPath`. The name is its identity for good: a built-in prefab is never renamed (if one ever
  had to be, the engine would keep reading the old name).
- **Group** is the first: one entity, no components (only the placement every instance has).
  Grouping is scene-level parenting stored in the scene file: the Group line and its children's
  `parent` fields. No asset is shared between Groups; two Groups are as independent as two
  Unity empty GameObjects.
- An engine that doesn't know a built-in name treats it like a missing prefab: the line, and its
  children, are kept and written back untouched, with a warning.
- Alternatives considered: a reserved GUID (`00000000...0001`), unreadable in a diff; shipping
  `Group.prefab` into every project's `Assets/`, which makes the engine's own prefabs editable,
  deletable and different per project.

### Rules this adds to "What the engine guarantees"

- An address that no longer leads anywhere (its component or child was deleted, or the Wall
  swapped its Torch for a Lantern: spec cases F and G) is dropped with a warning saying how many;
  scene files lose it on their next save, prefab files when saved from prefab edit mode (step 8a).
  New components and children get new random IDs, so a dropped override can never reattach.
- A `parent` that no longer leads anywhere puts the instance back at the top level, keeping its
  place in the world, with a warning.
- A loop in parents (A under B under A, from a hand edit or a merge) is broken at the line that
  closes it, with a warning.
- Nesting deeper than 8 prefab levels gives a warning (plan decision 2); a prefab that contains
  itself, directly or through others, is refused at that level, with an error naming the chain.

### How the editor shows it (built; `docs/editor.md` is the reference from now on)

- **Hierarchy, default view: a tree, as in Unity.** Top-level lines in the scene file's order; a
  row with children gets an arrow, **closed by default**, so 100,000 walls are still 100,000 rows.
  Opened, it lists the prefab's own children first (the wall's torch, in the prefab's order), then
  the scene's children (the banner hung on it), each marked with a faint "+" (Unity's "added
  object" badge). Prefab children can be selected, inspected, overridden and switched off, but not
  moved out, reordered or deleted (Unity's rule); trying says so in the Console.
- **Dragging rows:** onto a row makes the dragged instances its children (keeping their place in
  the world, as Unity); between rows makes them siblings at that spot, which for top-level rows is
  exactly today's reordering. A prefab dragged from the Explorer onto a row is placed as its child
  at the parent's pivot.
- **View > Group Hierarchy by Prefab** stays a flat list per prefab: every scene line (children
  included) under its prefab's header, Groups under "Group", no tree, and prefab children (the
  torch inside a wall) not listed. Dropping on a row parents; between rows means nothing.
- **Search** shows matching rows as a flat list, as Unity's does; hovering shows the full path.
- **Clicking in the Scene** selects the outermost thing placed in the scene (clicking a wall's torch
  selects the wall); clicking it again selects the part under the cursor (the torch), as Unity's
  prefab picking. A scene child (the banner) is its own line, so it is selected directly. Selecting
  opens the parents in the Hierarchy and scrolls to the row.
- **Deleting** an instance deletes its scene children too (Unity), counted in the undo step's name
  ("Delete 1 instance and 40 children").
- **Group:** Hierarchy right-click > Create Empty Group or Ctrl+Shift+N: a top-level "Group"
  ("Group 1", "Group 2" when taken) at the world's origin, selected, its name ready to type.
  Renaming works for every instance: F2 in the Hierarchy or the Inspector's name field (the file
  already holds `name`). A Group draws nothing, so it is selected from the Hierarchy; its gizmo
  moves everything in it, and F frames its contents.

## Extension for step 8a: component order

An entity in a prefab file may carry `"componentOrder" : ["<id>", ...]`, the IDs of its components
in the order the Inspector lists them (Unity reorders a prefab's components only in the prefab,
never on an instance, so scene files never carry it). It is written only when the order differs
from the default (Static Mesh, Materials, then the rest by ID), so files that never reorder stay
as they were. The component entries themselves are always written sorted by ID, so a reorder
changes one line in a diff. IDs it names that don't exist are ignored; components it doesn't name
come after the named ones, in the default order. Older engines ignore the field (unknown fields
are kept), so the change is backwards compatible and the format version stays 2.
