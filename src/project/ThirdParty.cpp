// RayEngine - the software the engine is built on (ThirdParty.h).
// Copyright (c) 2026 RayEngine contributors.

#include "project/ThirdParty.h"

namespace ray
{
    const std::vector<ThirdPartyComponent>& ThirdPartyComponents()
    {
        static const std::vector<ThirdPartyComponent> components = {
            { "Donut", "the rendering framework (with NVRHI, GLFW, stb, cgltf)", "MIT" },
            // (Streamline's core libraries come beside the editor's DLSS plugin on Windows, used only once the user
            // installs NVIDIA's DLSS library: docs/plans/denoiser-plugins.md.)
            { "NVIDIA Streamline SDK", "a denoiser plugin's link to its maker's library (Windows; unused until one is installed)", "MIT" },
            { "NRI", "drawing on a Mac (Mac builds only)", "MIT" },
            { "metal-cpp", "drawing on a Mac (Mac builds only)", "Apache 2.0" },
            { "Metal Shader Converter", "Apple's own library, turning shaders into Metal's (Mac builds only)", "Apple's licence" },
            { "AMD FidelityFX SDK", "FSR 3.1 upscaling", "MIT" },
            { "Intel Open Image Denoise", "the trained weights RayDenoiser's network starts from (changed by our training)",
              "Apache 2.0" },
            { "cpp-httplib", "the editor's agent connection", "MIT" },
            { "flecs", "the scene's objects and components", "MIT" },
            { "ufbx", "FBX import", "MIT" },
            { "Dear ImGui", "the editor's interface", "MIT" },
            { "bc7enc", "texture compression", "MIT" },
            { "Zstandard", "packed game files", "BSD" },
            { "Jolt Physics", "physics", "MIT" },
            { "Recast & Detour", "AI navigation", "zlib" },
            { "miniaudio", "sound", "MIT-0" },
            { "libvorbis", "compressing sounds for games", "BSD" },
            { "libogg", "compressing sounds for games", "BSD" },
            { "ImGuizmo", "move, rotate and scale handles", "MIT" },
            { "FreeType", "reading fonts for game text", "FreeType License" },
            { "HarfBuzz", "placing letters in game text", "MIT" },
            { "MikkTSpace", "tangents for normal maps", "zlib" },
            { "DirectX Shader Compiler", "compiling shaders", "University of Illinois/NCSA and MIT" },
            { "Inter font", "the editor's and player's text", "SIL Open Font License 1.1" },
            { "Lucide icons", "the editor's icons", "ISC" },
        };
        return components;
    }

    const char* FreeTypeAttribution()
    {
        return "Portions of this software are copyright \xC2\xA9 The FreeType Project (www.freetype.org). All rights reserved.";
    }
}
