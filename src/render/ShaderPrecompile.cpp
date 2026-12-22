// RayEngine - a project's shaders compiled ahead.
// Copyright (c) 2026 RayEngine contributors.

#include "render/ShaderPrecompile.h"

#include "assets/MaterialAsset.h"

#include "assets/SurfaceShaders.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/Project.h"
#include "render/ShaderBuild.h"

#include <chrono>
#include <fstream>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    namespace
    {
        // How far ShaderMake has got: the last "( 42.1%)" it wrote to its log (-1: none yet).
        int ShaderMakeProgress(const std::filesystem::path& logFile)
        {
            std::ifstream file(logFile, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(file)), {});
            const size_t percent = text.rfind("%)");
            if (percent == std::string::npos)
                return -1;
            size_t start = text.rfind('(', percent);
            if (start == std::string::npos)
                return -1;
            try
            {
                return int(std::stod(text.substr(start + 1, percent - start - 1)));
            }
            catch (...)
            {
                return -1;
            }
        }
    }

    int CompileShadersForGame(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders, std::ostream& out)
    {
        std::string error;
        const std::optional<Project> project = Project::Open(projectFolder, error);
        if (!project)
        {
            out << error << "\n";
            return 1;
        }
        // The shaders as the editor numbers them: the library's, then the project's by path.
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(engineShaders / "library", "library/", warnings);
        AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
        assets.Refresh();
        std::vector<ProjectShaderFile> files;
        for (const auto& [path, guid] : assets.Paths())
            if (const AssetRecord* record = assets.Find(guid); record && record->type == AssetType::Shader)
                files.push_back({ path, project->AssetsFolder() / FromUtf8(path), guid });
        library.AddProjectShaders(files, warnings);
        for (const std::string& warning : warnings)
            out << "Shaders: " << warning << "\n";
        out << "Compiling " << library.Shaders().size() << " surface shaders (" << files.size() << " of the project's)...\n";

        int failures = 0, apis = 0;
        for (const bool spirv : { false, true })
        {
            const std::filesystem::path precompiled = engineShaders / "rayengine" / (spirv ? "spirv" : "dxil");
            std::error_code ec;
            if (!std::filesystem::is_directory(precompiled, ec))
                continue;   // (the engine wasn't built for this API here)
            ++apis;
#ifdef __APPLE__
            const char* name = "Metal";   // (made from DirectX 12's as the game starts)
#else
            const char* name = spirv ? "Vulkan" : "DirectX 12";
#endif
            const ShaderBuildSetup setup = ShaderBuildSetup::FromBuild(engineShaders.parent_path(), precompiled, spirv);   // (engineShaders: <exe>/shaders)
            std::string why;
            if (!setup.Available(why))
            {
                out << name << ": can't compile here (" << why << ").\n";
                ++failures;
                continue;
            }
            if (FindCompiledShaders(setup, project->CacheFolder() / "Shaders", library.Shaders(), GameShaderPasses()))
            {
                out << name << ": already compiled, nothing changed.\n";
                continue;
            }
            // In the background, its progress said every tenth (File > Build Game shows these lines as
            // they come: a compile takes a minute or more).
            out << name << ": compiling...\n";
            out.flush();
            const std::filesystem::path workFolder = project->CacheFolder() / "Shaders";
            std::filesystem::remove(workFolder / "build.log", ec);
            auto running = std::async(std::launch::async, [&] { return RunShaderBuild(setup, workFolder, library.Shaders(), GameShaderPasses()); });
            const auto start = std::chrono::steady_clock::now();
            int said = 0;
            while (running.wait_for(std::chrono::milliseconds(500)) != std::future_status::ready)
            {
                const int progress = ShaderMakeProgress(workFolder / "build.log");
                if (progress >= said + 10)
                {
                    said = progress / 10 * 10;
                    out << name << ": " << said << "% ("
                        << int(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()) << " s)\n";
                    out.flush();
                }
            }
            const ShaderBuildResult result = running.get();
            if (result.ok)
                out << name << ": compiled in " << int(result.seconds + 0.5) << " s.\n";
            else
            {
                ++failures;
                out << name << ": didn't compile.\n";
                for (const ShaderMessage& message : result.messages)
                    out << "  " << message.file << ", line " << message.line << ": " << message.text << "\n";
                if (result.messages.empty())
                    out << result.log << "\n";
            }
        }
        if (apis == 0)
        {
            out << "No compiled engine shaders in " << engineShaders.string() << " (rayengine/dxil or rayengine/spirv).\n";
            return 1;
        }
        return failures == 0 ? 0 : 1;
    }

    std::function<std::vector<TexturePack>(const std::filesystem::path& materialFile, const AssetDatabase& assets)>
    MaterialTexturePacks(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders)
    {
        auto library = std::make_shared<SurfaceShaderLibrary>();
        std::vector<std::string> warnings;
        library->Load(engineShaders / "library", "library/", warnings);
        std::string error;
        if (const std::optional<Project> project = Project::Open(projectFolder, error))
        {
            AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
            assets.Refresh();
            std::vector<ProjectShaderFile> files;
            for (const auto& [path, guid] : assets.Paths())
                if (const AssetRecord* record = assets.Find(guid); record && record->type == AssetType::Shader)
                    files.push_back({ path, project->AssetsFolder() / FromUtf8(path), guid });
            library->AddProjectShaders(files, warnings);
        }
        return [library](const std::filesystem::path& materialFile, const AssetDatabase& assets) {
            MaterialAsset material;
            std::string why;
            if (!ReadMaterialFile(materialFile, material, why))
                return std::vector<TexturePack>();
            const SurfaceShader* shader = library->Find(material.shader);
            if (!shader)
                shader = library->Find(kStandardShader);   // (drawn as Standard, as the game draws it)
            if (!shader)
                return std::vector<TexturePack>();
            return PlanTexturePacks(shader->header, material.values, [&](const Guid& guid) { return assets.Find(guid); });
        };
    }

    TexturePropertyUse TexturePropertyUses(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders)
    {
        std::string error;
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(engineShaders / "library", "library/", warnings);
        if (const std::optional<Project> project = Project::Open(projectFolder, error))
        {
            AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
            assets.Refresh();
            std::vector<ProjectShaderFile> files;
            for (const auto& [path, guid] : assets.Paths())
                if (const AssetRecord* record = assets.Find(guid); record && record->type == AssetType::Shader)
                    files.push_back({ path, project->AssetsFolder() / FromUtf8(path), guid });
            library.AddProjectShaders(files, warnings);
        }
        auto uses = std::make_shared<std::unordered_map<std::string, TextureUse>>();
        for (const SurfaceShader& shader : library.Shaders())
            for (const ShaderProperty& property : shader.header.properties)
                if (property.type == ShaderPropertyType::Texture)
                {
                    const TextureUse use = property.srgb ? TextureUse::Color
                        : property.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data;
                    auto [it, added] = uses->emplace(property.name, use);
                    if (!added && use == TextureUse::Color)
                        it->second = use;   // (colour wins where shaders disagree)
                }
        return [uses](const std::string& name) -> std::optional<TextureUse> {
            const auto found = uses->find(name);
            return found == uses->end() ? std::nullopt : std::optional<TextureUse>(found->second);
        };
    }
}
