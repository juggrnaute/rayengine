# RayEngine: guide for agents

Read this first. It is short on purpose.

## What this is
RayEngine is a free path-traced game engine for small teams and artists: nested prefabs on a flecs ECS, rendered only
by its own real-time path tracer and denoiser (RayDenoiser). The user documentation is one page, `docs/reference.html`
(made from `README.md` and `docs/*.md` by `tools/docs`); start with `docs/welcome.md`. Decision records for choices
that are hard to reverse are in `docs/decisions/`.

## Rules
- Our code is under the Apache License 2.0 (`LICENSE`, `NOTICE`). Don't add a licence header to each file: the
  top-level files cover them.
- Nothing of NVIDIA's under a proprietary licence goes into the engine, the repository or a build: no DLSS, RTXDI, NRD
  or NGX files, headers or code. Donut, NVRHI and Streamline are NVIDIA's MIT open source. NVIDIA's DLSS library
  reaches a machine only through the editor's Install DLSS, from NVIDIA's own release, after the user accepts NVIDIA's
  licence. The DLSS plugin (`plugins/dlss`) is our own code.
- Code for rendering features is written from published sources (papers, talks, permissively licensed code), each
  named where it's used; never adapted from proprietary SDKs or their samples, and never from GPL code.
- Never modify anything under `external/`.
- No other engines' names in anything that ships to users: UI text and tooltips, log messages, files written into
  projects, the shaders in `shaders/`, and the user docs. Describe what a thing does in plain words instead.
- Every behaviour change comes with tests and doc updates in the same change. After changing the user docs, the
  public headers, a component's fields or a library shader's documented functions, run the tests with
  `RAY_UPDATE_GENERATED=1` to rewrite `docs/reference.html` (a test fails while it's stale).
- Every change a user would notice adds a line to `docs/release-notes.md` in the same change: under the current
  version's `### Changes` (add the heading above `### Initial release` if it isn't there), under today's date (newest
  day first), as `- **Area**: what changed, in plain words`. For users: no branch names, PR numbers or file paths.
  The version is `VERSION`'s MAJOR.MINOR plus the commit count (`src/Version.h`, `cmake/WriteVersion.cmake`); a new
  MAJOR.MINOR opens a new `## ` section at the top of the notes (a test checks they agree).
- Say in a pull request what a change is likely to cost in frame time and where (which Stats row); anything likely
  above about 0.2 ms ships with a switch or setting so it can be measured.

## Layout
- `src/` engine C++ (C++20). `src/scene/` the ECS scene: components, SceneWorld, prefab and scene
  files (`SceneFiles`, format in `docs/decisions/0003-scene-and-prefab-files.md`), prefabs and instances in the ECS
  (`SceneDocument`), render variants. `src/ProjectContent` decides what the viewer draws.
- `src/render/` rendering; renderers read only the GPU scene (`docs/decisions/0001-gpu-scene-contract.md`).
- `src/assets/` mesh import (glTF via cgltf, FBX via ufbx) into plain `MeshData`, the mesh cache, `.cube` colour lookups (`CubeLut`),
  material assets, material slot resolution, the surface shader library and materials' property
  blocks (`SurfaceShaders`, which also generates `shaders/surface/SurfaceShaders.generated.hlsli`), a row layout helper (`PreviewStage`, used by
  `--create-scene`; there is no asset preview any more).
  `src/render/SceneUpload` hands meshes to Donut's buffers.
- `src/editor/` the editor (Dear ImGui, docking branch): panels, the editor camera, selection, and
  commands. Every editor change is a `Command` (undo, redo, later the MCP server); commands name
  instances by scene ID. Camera, commands and console are GPU-free and tested.
- `src/stats/` profiler (CPU and GPU timings), memory readouts, the Stats panel.
- `src/video/` writing films (PNGs, or MP4s by the system's encoder); `src/ViewerRecording.cpp` films a camera path.
- `src/capture/` the training-data capture's file and runs (`docs/capture.md`); `tools/capture` reads and scores the files (Python).
- `src/agents/` the editor's MCP server: protocol, HTTP, tools (no GPU, tested).
- `src/player/` RayPlayer, the game without the editor: the splash, the game's input (no menus of its own: the game's code makes its UI, `ray::Graphics`, `ray::Game::Quit`). Shares everything outside `src/editor/` (and the MCP server) with the editor through the `RayEngineCore` object library (`src/CMakeLists.txt`).
- `src/project/` game project folders, asset GUID sidecars, the asset database and file watcher
  (no GPU; rules in `docs/assets.md`).
- `include/rayengine/DenoiserPlugin.h` the contract another maker's denoiser implements as a plugin (plain C);
  `src/render/DenoiserPlugin` loads one from `plugins/` beside the program. `plugins/dlss`: the DLSS plugin, a CMake
  project of its own (Windows only: a Windows build runs it; it can't be compiled here). `src/PluginInstall`: installing a
  plugin's maker's files from the editor (download, SHA-256 check, unpack; no GPU, tested).
- Include flecs via `scene/Flecs.h` (Donut defines a `dim` macro that breaks flecs).
- `shaders/` HLSL, compiled by ShaderMake into `build/bin/shaders/rayengine/<dxil|spirv>`.
- `assets/test/` built-in test content (generated by `tools/`). `tools/docs`: makes `docs/reference.html` (run by the tests). `tools/icons`: the editor's icons (Lucide's SVGs, `make_icons.py` writes `src/editor/EditorIcons.generated.h`; run it after changing one). `tools/fogsim`: a CPU copy of the
  froxel fog for seeing it without a GPU (kept in step with `shaders/fog` by hand). `tools/cloudsim`:
  the Clouds shader on the CPU (`tools/cloudsim/build.sh`, then `./cloudsim out.png [preset="Fair
  Weather"] [Name=value ...]`, `map=1` for a view from straight down with the share covered): check a
  cloud look before handing over a build. It runs the shader itself; the light and march in it are
  kept in step with `shaders/sky` by hand.
- `docs/decisions/` decision records.
- `tests/` automated tests (doctest), no GPU needed.
- `external/` pinned submodules: donut (+nvrhi), flecs, doctest, ufbx, mikktspace (tangents for normal maps), imgui (docking branch, replaces Donut's copy), jolt (physics), recastnavigation (AI navigation: Recast and Detour), md4c (Markdown to HTML, the reference page's: tests only), cpp-httplib (the MCP server's HTTP), bc7enc_rdo (BC7 texture compression: `bc7enc.cpp`, `ert.cpp` to make the blocks pack smaller, `bc7decomp.cpp`), miniaudio (sound; 0.11.26), ogg and vorbis (game builds compress sounds to Ogg Vorbis: the encoder only, `docs/decisions/0021-ogg-vorbis-encoding.md`). Donut also fetches zstd (packs' compression). `external/dxc` is downloaded.

## Build
- Windows (the real target): see README. Visual Studio 2026 generator, VS-bundled CMake.
- Linux compile check (no GPU needed, cannot run):
  `cmake -S . -B ../build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DGLFW_BUILD_X11=OFF -DGLFW_BUILD_WAYLAND=OFF && ninja -C ../build-linux RayEngine RayPlayer`
- Tests: `ninja -C ../build-linux RayEngineTests && ../build-linux/bin/RayEngineTests` (runs here, no GPU).
- Verify renders with `RayEngine --headless --frames N --output file.png` on a machine with a GPU.

## Conventions
- Components are plain data; systems do one job each; explicit frame order.
- Structs shared with the shaders: `Zeroed<T>()` (`src/render/Zeroed.h`), never `= {}`: Donut's float2/3/4 keep
  whatever memory held under `= {}`.
- Small, readable files; comments explain why, not what.
- Measure performance instead of assuming.
- A new game graphics setting (`GameGraphics`) also goes into the settings menu recipe, all three copies
  (`docs/code.md` "A settings menu", `src/editor/CodeTemplates.cpp`, `tests/code/GuideExamples.cpp`) and its row in
  `BuildPauseMenu`; a test fails until it does. `RAY_COMPONENT` lists at most 16 fields: the recipe uses 13.
- Every code example in `docs/code.md` that makes a component or system starts with `#include <rayengine/RayEngine.h>`,
  so it compiles as pasted; a test checks.
- Docs are for people and agents alike: plain words, self-contained sections, exact names in code style, limits and
  costs stated.
