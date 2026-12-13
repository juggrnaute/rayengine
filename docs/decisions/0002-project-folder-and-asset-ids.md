# 0002: Project folders, asset GUIDs and the world convention

Status: accepted by the author, 2026-10-10 (Milestone 1, step 3a). Details in `docs/assets.md`.

These choices end up in every project file, so they are expensive to change once projects
exist.

## Decisions

1. **A game project is its own folder**, outside the engine's source: `Project.json`, `Assets/`
   (versioned), `Cache/` (derived, git-ignored). From the approved Milestone 1 plan.
2. **Sidecars are named like Unity's**: `SM_Rock.fbx.meta` next to `SM_Rock.fbx`. Small JSON
   with a `version` and a `guid`; later import settings and optional provenance. The engine
   preserves fields it doesn't know.
3. **GUIDs are 128-bit random numbers written as 32 lowercase hex characters**, as in Unity.
   References between assets use GUIDs only.
4. **Material assignment lives in the mesh's sidecar**, one entry per material slot of the source
   file, as with Unity's model importer. Prefab instances can override it (step 4).
5. **World convention: Y-up, right-handed, 1 unit = 1 metre.** Matches glTF and Donut, and Unity
   apart from handedness. FBX files are converted on import. Recommended by Claude, confirmed by
   the author (2026-10-10) before mesh import (3b) built on it; changing it now would mean re-orienting
   every scene.

## Rules the asset database follows

- Renames keep GUIDs whether or not the sidecar was renamed too, including renames made while
  the engine was closed (matched by content via a hash cache in `Cache/`).
- A copy that brings a duplicate GUID gets a new one; the original keeps its own.
- The engine never deletes sidecars and never overwrites one it can't read.

## Alternatives considered

- **Sidecar name `.ray` or a single database file instead of sidecars.** A database file merges
  badly in git and breaks when files are moved outside the engine; `.meta` is what Unity users
  already know to commit.
- **Z-up (Blender, Unreal).** Would mean converting every glTF file and working against Donut's
  conventions. Blender's exporters already convert to Y-up.
- **Left-handed (Unity).** Would mean mirroring every glTF mesh on import, a common source of
  inside-out and mirrored-model bugs.
- **OS change notifications instead of polling.** Faster for huge folders, but platform-specific
  and can drop events; polling is simple and exact. Can be swapped behind `FileWatcher` later.
