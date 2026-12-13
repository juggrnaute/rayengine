# 0001: The GPU scene contract

Status: accepted for Milestone 1, step 2 (2026-10-10). Reviewed for principles, not details.

## What it is

The plain data the renderer reads about the scene. Renderers never read the ECS; they read
this, so a renderer can be replaced (another vendor, Metal) without touching scenes or the
editor. It is a data contract, not a renderer class hierarchy.

## What it contains today

| Data | Where | Built from |
| --- | --- | --- |
| Instance list: object-to-world and previous transform (3x4), first geometry, geometry count, first geometry instance, flags | `GpuInstance` in `shaders/SceneTypes.h`; GPU buffer owned by `src/render/GpuScene` | Every entity with `WorldTransform` and a ray-traced `StaticMesh` (`src/render/GpuSceneBuilder`) |
| TLAS | `GpuScene` | One entry per instance; its ID is the instance's index |
| BLAS per mesh | `src/render/MeshLibrary` | Mesh assets (imported by `src/assets/`) |
| Geometry and material tables, bindless vertex/index buffers and textures | Donut's scene buffers, filled by `src/render/SceneUpload` | Imported meshes and their slot materials (material assets from step 3c) |
| Emissive-triangle list | ReSTIR pass (`PrepareLights`) | Instances whose materials emit |

## Rules

1. **Instance index = TLAS instance ID.** Shaders look up `t_Instances[CommittedInstanceID()]`.
2. **Geometry instances are numbered consecutively over instances** (`firstGeometryInstance`),
   so per-geometry-instance tables (such as "which light is this triangle") are flat arrays.
3. **Updated only when the scene changes, and only as much as changed.** `SceneWorld::RenderVersion()`
   marks any change; a static scene is uploaded once and costs nothing per frame afterwards.
   - When instances are added, removed or given another mesh (`SceneWorld::StructureVersion()`),
     the instance list is rebuilt and `ContentVersion()` tells passes to rebuild per-instance data
     keyed by instance index (the light list, the selection mask). Temporal history is kept
     (2026-10-11, after the author saw flicker when switching an instance off): ReSTIR translates last
     frame's light numbers to the new list's for one frame (`src/render/LightRemap`, RTXDI's
     `PathTranslateLightIndex`), so samples of lights that stayed carry on and those of removed
     ones are dropped; ReSTIR PT's samples are world positions, unaffected; the denoiser keeps its
     history. Only a new scene, a re-import or a resize starts history over.
   - When instances only move (`SceneWorld::TakeMoved()`), just those are rewritten, each keeping
     last frame's transform in `prevTransform` (and catching up one frame after it stops), and the
     TLAS is built again (not refitted: a refit keeps the old tree's shape, which degrades as
     things move far; a build of 100,000 instances measured 1.3 ms). `TransformVersion()` tells
     passes that positions changed but indices didn't: ReSTIR moves its lights and keeps its
     history and the denoiser's; motion vectors follow moving surfaces.
4. **No ECS types cross the seam.** The builder is plain CPU code with tests; the GPU side only
   uploads what it produces.

## Known limits, to revisit

- Adding or removing one instance rebuilds the whole list (about 16 ms of CPU at 100,000
  instances, measured in step 5). Fine for edits; streaming will need better.
- Motion vectors follow moving instances, except when seen through a mirror (primary surface
  replacement): there only the camera's motion is followed.
- Geometry and material tables are still Donut's buffers (our importers fill them since step 3b).
  Any mesh change rebuilds all of them and every BLAS; fine for a preview row, to be made
  incremental before big scenes.
