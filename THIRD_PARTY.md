# Third-party components

RayEngine's own code is under the Apache License 2.0 (`LICENSE`). Everything below lives under
`external/` as git submodules (or is downloaded at configure time), fetched from its
original repository and never modified or committed into this repository.

| Component | Path | Source | License |
| --- | --- | --- | --- |
| Donut (with NVRHI, ShaderMake, GLFW, ImGui, stb, cgltf) | `external/donut` | github.com/NVIDIA-RTX/Donut | MIT (bundled libraries keep their own permissive licenses) |
| NRI (NVIDIA's open-source Render Interface; Mac builds only: the graphics layer's link to Metal) | `external/nri` | github.com/NVIDIA-RTX/NRI (commit b44e83e, 2026-12-21) | MIT |
| metal-cpp (Mac builds only: Apple's C++ headers for Metal, compiled into NRI; fetched by NRI's build) | downloaded into the build folder | Apple's metal-cpp | Apache 2.0 |
| Metal Shader Converter (Mac builds only: Apple's library that turns the shaders into Metal's, `libmetalirconverter.dylib`, version 4.0 beta 4, shipped exactly as Apple made and signed it) | not in the repository: from Apple's installer, `/usr/local/lib` | developer.apple.com/metal/shader-converter | Apple's own licence, not open source: section 2.B allows passing the library on, for shader conversion only (`licenses/Apple-Metal-Shader-Converter-LICENSE.rtf`, with Apple's acknowledgements beside it) |
| doctest (tests only, not shipped) | `external/doctest` | github.com/doctest/doctest (v2.5.3) | MIT |
| cpp-httplib (the editor's MCP server: HTTP on this machine) | `external/cpp-httplib` | github.com/yhirose/cpp-httplib (v0.58.0) | MIT |
| md4c (Markdown to HTML for the reference page; tests only, not shipped) | `external/md4c` | github.com/mity/md4c (release-0.5.3) | MIT |
| flecs | `external/flecs` | github.com/SanderMertens/flecs | MIT |
| ufbx (FBX import) | `external/ufbx` | github.com/ufbx/ufbx (v0.23.1) | MIT or public domain (Unlicense), our choice: MIT |
| Dear ImGui, docking branch (editor UI) | `external/imgui` | github.com/ocornut/imgui (v1.92.9b-docking, which replaces Donut's copy, 1.92.2b, in the build) | MIT |
| bc7enc (textures compressed to BC7 on import, made to pack smaller; `bc7enc.cpp`, `ert.cpp`, `bc7decomp.cpp` are built) | `external/bc7enc_rdo` | github.com/richgel999/bc7enc_rdo | MIT or public domain (Unlicense), our choice: MIT |
| Zstandard (packs' compression; fetched by Donut's build, linked into the editor and the player) | `external/donut/thirdparty/zstd` (downloaded, v1.5.6) | github.com/facebook/zstd | BSD or GPLv2, our choice: BSD |
| Jolt Physics | `external/jolt` | github.com/jrouwe/JoltPhysics (v5.6.0) | MIT |
| Recast & Detour (AI navigation: navigation meshes and paths; `Recast`, `Detour` and `DetourCrowd` are built) | `external/recastnavigation` | github.com/recastnavigation/recastnavigation (v1.6.0) | zlib |
| miniaudio (sound: the audio device, decoding, mixing) | `external/miniaudio` | github.com/mackron/miniaudio (0.11.26) | public domain (Unlicense) or MIT-0, our choice: MIT-0 |
| libvorbis (game builds compress sounds to Ogg Vorbis: the encoder only, decision 0021) | `external/vorbis` | github.com/xiph/vorbis (v1.3.7) | BSD (3-clause) |
| libogg (the Ogg container, for libvorbis) | `external/ogg` | github.com/xiph/ogg (v1.3.6) | BSD (3-clause) |
| FreeType (game UI's fonts: reading font files, each letter's distance sheet) | `external/freetype` | github.com/freetype/freetype (VER-2-14-3) | FreeType License (FTL), our choice over the GPLv2: games credit it ("Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.") |
| HarfBuzz (game UI's text: placing letters, kerning, ligatures) | `external/harfbuzz` | github.com/harfbuzz/harfbuzz (14.6.0) | MIT ("Old MIT") |
| MikkTSpace (tangents for normal maps) | `external/mikktspace` | github.com/mmikk/MikkTSpace | zlib |
| ImGuizmo (move, rotate and scale gizmos) | `external/imguizmo` | github.com/CedricGuillemet/ImGuizmo (tag 1.10, written for ImGui 1.92.8 and later) | MIT |
| DirectX Shader Compiler | `external/dxc` (downloaded) | github.com/microsoft/DirectXShaderCompiler | University of Illinois/NCSA and MIT |
| AMD FidelityFX SDK (FSR 3.1, RayDenoiser's other enlarging, and its anti-aliasing at Native. Windows builds: its API's headers and AMD's signed `amd_fidelityfx_dx12.dll` and `amd_fidelityfx_vk.dll`, copied beside the exe. Linux builds: `libray_fsr31.so`, built from its source, with its shaders compiled in advance, `src/fsr/Shaders.bin`) | `build/_deps/fidelityfx-sdk` (downloaded when the build is set up: only the six API headers, the two DLLs and the licence; on Linux, the 46 source files used and the licence, each checked by SHA-256) | github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK (v1.1.4, FSR 3.1.4) | MIT (the notice ships in `licenses`); AMD's names and logos are its trademarks, not covered by the licence: the editor names it in plain words |
| Intel Open Image Denoise (its trained weights only, `rt_hdr_alb_nrm_small`: RayDenoiser's network starts from them and is changed by our training; none of its code is in the engine) | not in the repository: the weights are read by the research branch's training (`tools/denoiser`); the notice is `assets/raydenoiser/OpenImageDenoise-LICENSE.txt` | github.com/RenderKit/oidn (its weights: github.com/RenderKit/oidn-weights) | Apache 2.0 (the notice ships in `licenses`; the network is a changed work of the weights: stated here, in Help > About and in the `.rdnn` file's header) |

Committed directly (not a submodule), because it is a data file rather than code:

| Component | Path | Source | License |
| --- | --- | --- | --- |
| NVIDIA Streamline SDK (Windows builds: `sl.interposer.dll`, `sl.common.dll`, `sl.pcl.dll`, `sl.dlss_d.dll`, NVIDIA's signed builds, beside the DLSS plugin in `plugins/`; unused until the user installs NVIDIA's DLSS library) | `build/_dlss-plugin/_deps/streamline-sdk` (downloaded by the plugin's own build, `plugins/dlss`, v2.14.16) | github.com/NVIDIA-RTX/Streamline | MIT (`licenses/Streamline-LICENSE.txt`: the SDK's `license.txt`, which covers all four). NVIDIA's DLSS library (`nvngx_dlssd.dll`, the NVIDIA RTX SDKs License) is not bundled: it comes only with the user's own install, from NVIDIA's DLSS repository |
| Inter font (editor UI), Regular and SemiBold | `assets/fonts` | github.com/rsms/inter (v4.1) | SIL Open Font License 1.1 (`assets/fonts/Inter-LICENSE.txt`) |
| Lucide icons (the editor's icons for each kind of asset and component: the SVGs in `tools/icons/svg`, turned into the lines the editor draws by `tools/icons/make_icons.py`; a few drawn for the engine in their style) | `tools/icons/svg` | github.com/lucide-icons/lucide | ISC (`assets/icons/Lucide-LICENSE.txt`, shipped in `licenses`) |

RayDenoiser's network was trained on pictures of three scenes by others, under CC BY: Intel's Sponza, Amazon Lumberyard
Bistro and Mike Winkelmann's Zero-Day. Nothing of theirs is in the engine; their credits ship in the licenses folder
(`assets/raydenoiser/TrainingScenes-CREDITS.txt`).

Help > About RayEngine and every game's credits list these (`src/project/ThirdParty.cpp`; a test keeps the two lists in
step), and opens the licenses folder. A denoiser plugin the user installs (`plugins/`)
is its maker's software under its maker's terms: Help > About names it; its notice is written into a game's credits.
