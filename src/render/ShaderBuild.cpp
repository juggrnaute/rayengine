// RayEngine - compiling the passes that run surface shaders while the editor runs.
// Copyright (c) 2026 RayEngine contributors.

#include "render/ShaderBuild.h"

#include "BuildPaths.h"
#include "render/PathTracePass.h"
#include "project/ContentFiles.h"

#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

namespace ray
{
    namespace
    {
        std::string ReadAll(const std::filesystem::path& path)
        {
            std::string text;
            ContentFiles::ReadText(path, text);   // (a built game's compiled shaders' stamp: its pack)
            return text;
        }

        std::string Quote(const std::filesystem::path& path)
        {
            return "\"" + path.string() + "\"";
        }

        // Whether `file` includes SceneAccess.hlsli (quoted includes, relative to the file or to
        // shaders/); `seen` stops include cycles.
        bool ReachesSceneAccess(const std::filesystem::path& shadersDir, const std::filesystem::path& file,
            std::map<std::filesystem::path, bool>& memo, std::set<std::filesystem::path>& seen)
        {
            const std::filesystem::path key = file.lexically_normal();
            if (auto found = memo.find(key); found != memo.end())
                return found->second;
            if (!seen.insert(key).second)
                return false;
            if (key.filename() == "SceneAccess.hlsli")
                return memo[key] = true;
            static const std::regex include(R"re(^\s*#\s*include\s*"([^"]+)")re");
            std::istringstream text(ReadAll(key));
            std::string line;
            bool reaches = false;
            while (!reaches && std::getline(text, line))
            {
                std::smatch match;
                if (!std::regex_search(line, match, include))
                    continue;
                const std::string name = match[1].str();
                std::error_code ec;
                std::filesystem::path next = key.parent_path() / name;
                if (!std::filesystem::exists(next, ec))
                    next = shadersDir / name;
                if (std::filesystem::exists(next, ec))
                    reaches = ReachesSceneAccess(shadersDir, next, memo, seen);
            }
            return memo[key] = reaches;
        }
    }

    namespace
    {
        struct Fnv
        {
            uint64_t hash = 1469598103934665603ull;   // FNV-1a, 64 bits
            void Add(const std::string& text)
            {
                for (unsigned char c : text)
                {
                    hash ^= c;
                    hash *= 1099511628211ull;
                }
                hash ^= 0xFF;   // (between parts: "ab" + "c" isn't "a" + "bc")
                hash *= 1099511628211ull;
            }
            std::string Text() const
            {
                char text[17];
                std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
                return text;
            }
        };

        // The engine's own compiled passes, each file's name, size and time (a new engine: different).
        std::string EngineFilesStamp(const std::filesystem::path& precompiled)
        {
            std::error_code ec;
            std::vector<std::string> engineFiles;
            for (std::filesystem::recursive_directory_iterator it(precompiled, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_regular_file(ec))
                {
                    const auto time = std::filesystem::last_write_time(it->path(), ec).time_since_epoch().count();
                    engineFiles.push_back(std::filesystem::relative(it->path(), precompiled, ec).generic_string() + " "
                        + std::to_string(it->file_size(ec)) + " " + std::to_string((long long)time));
                }
            std::sort(engineFiles.begin(), engineFiles.end());
            Fnv fnv;
            for (const std::string& line : engineFiles)
                fnv.Add(line);
            return fnv.Text();
        }

        void AddIncludedText(const std::filesystem::path& file, std::set<std::filesystem::path>& seen, std::string& out)
        {
            const std::filesystem::path key = file.lexically_normal();
            if (!seen.insert(key).second)
                return;
            const std::string text = ReadAll(key);
            out += key.generic_string();
            out += '\n';
            out += text;
            out += '\n';
            static const std::regex include(R"re(^\s*#\s*include\s*"([^"]+)")re");
            std::istringstream lines(text);
            std::string line;
            while (std::getline(lines, line))
            {
                std::smatch match;
                std::error_code ec;
                if (std::regex_search(line, match, include))
                    if (const std::filesystem::path next = key.parent_path() / match[1].str(); std::filesystem::exists(next, ec))
                        AddIncludedText(next, seen, out);
            }
        }

        // The file a line of Shaders.cfg makes, as ShaderMake names it (with --binaryBlob, no
        // permutations): its folder (or -o's), its name with -s's suffix and "_Entry" unless main.
        std::string LineOutput(const std::string& line)
        {
            std::istringstream words(line);
            std::string source, word, entry = "main", suffix, dir;
            bool hasDir = false;
            words >> source;
            while (words >> word)
            {
                if (word == "-E")
                    words >> entry;
                else if (word == "-s")
                    words >> suffix;
                else if (word == "-o")
                {
                    words >> dir;
                    hasDir = true;
                }
            }
            const std::filesystem::path path(source);
            std::string name = path.filename().string();
            const size_t dot = name.find('.');
            name = (dot == std::string::npos ? name : name.substr(0, dot)) + suffix;
            if (entry != "main")
                name += "_" + entry;
            const std::filesystem::path folder = hasDir ? std::filesystem::path(dir) : path.parent_path();
            return (folder / (name + ".bin")).generic_string();
        }

        std::string KindDefines(uint32_t kinds)
        {
            if (kinds == kRunsAll)
                return "";
            std::string defines = "-D RAY_RUNS_ONLY";
            if (kinds & kRunsSurfaces)
                defines += " -D RAY_RUNS_SURFACES";
            if (kinds & kRunsCutouts)
                defines += " -D RAY_RUNS_CUTOUTS";
            if (kinds & kRunsSky)
                defines += " -D RAY_RUNS_SKY";
            if (kinds & kRunsClouds)
                defines += " -D RAY_RUNS_CLOUDS";
            if (kinds & kRunsParticles)
                defines += " -D RAY_RUNS_PARTICLES";
            if (kinds & kRunsPost)
                defines += " -D RAY_RUNS_POST";
            if (kinds & kRunsCompute)
                defines += " -D RAY_RUNS_COMPUTE";
            if (kinds & kRunsVolumes)
                defines += " -D RAY_RUNS_VOLUMES";
            return defines;
        }

        std::string WithOptions(const std::string& line, const std::string& suffix, const std::string& defines)
        {
            std::string out = line;
            if (!suffix.empty())
                out += " -s " + suffix;
            if (!defines.empty())
                out += " -X \"" + defines + "\"";   // (compiler options, not ShaderMake's -D: those would make a permutation the loader must name)
            return out;
        }
    }

    uint32_t PassKinds(const std::string& fileText, bool apart, std::string* why)
    {
        const std::string tag = apart ? "// [Runs apart]" : "// [Runs]";
        std::istringstream lines(fileText);
        std::string line;
        while (std::getline(lines, line))
        {
            const size_t at = line.find(tag);
            if (at == std::string::npos || line.find_first_not_of(" \t") != at)
                continue;
            std::istringstream words(line.substr(at + tag.size()));
            std::string word;
            uint32_t kinds = 0;
            while (words >> word)
            {
                if (word == "surfaces")
                    kinds |= kRunsSurfaces;
                else if (word == "cutouts")
                    kinds |= kRunsCutouts;
                else if (word == "sky")
                    kinds |= kRunsSky;
                else if (word == "clouds")
                    kinds |= kRunsClouds;
                else if (word == "particles")
                    kinds |= kRunsParticles;
                else if (word == "post")
                    kinds |= kRunsPost;
                else if (word == "compute")
                    kinds |= kRunsCompute;
                else if (word == "volumes")
                    kinds |= kRunsVolumes;
                else if (word != "none")
                {
                    if (why)
                        *why = "unknown kind of shader '" + word + "' on its " + tag.substr(3) + " line";
                    return kRunsAll;
                }
            }
            return kinds;
        }
        return kRunsAll;
    }

    bool IsPipelineLibrary(const std::string& line)
    {
        return line.find(" -T lib") != std::string::npos;
    }

    std::vector<ShaderBuildLine> ShaderBuildLines(const std::filesystem::path& shadersDir, ShaderPassChoice choice, size_t shaderCount)
    {
        std::vector<ShaderBuildLine> lines;
        std::map<std::string, std::string> texts;
        for (const std::string& pass : SurfaceShaderPasses(shadersDir, choice))
        {
            const std::string file = pass.substr(0, pass.find(' '));
            if (!texts.count(file))
                texts[file] = ReadAll(shadersDir / file);
            const std::string& text = texts[file];
            if (!IsPipelineLibrary(pass))
            {
                ShaderBuildLine line;
                line.kinds = PassKinds(text, false);
                line.line = WithOptions(pass, "", KindDefines(line.kinds));
                line.output = LineOutput(line.line);
                lines.push_back(line);
                continue;
            }
            ShaderBuildLine base;
            base.kinds = PassKinds(text, true);
            std::string defines = KindDefines(base.kinds);
            base.line = WithOptions(pass, "Base", "-D RAY_SURFACE_HITS_APART" + (defines.empty() ? "" : " " + defines));
            base.output = LineOutput(base.line);
            lines.push_back(base);
            for (size_t i = 0; i < shaderCount; ++i)
            {
                // (Its own shader, with every surface function there for it: only its case, the
                // generated switches', its Opacity too (and Standard's, the default).)
                ShaderBuildLine hit;
                hit.kinds = 0;
                hit.hit = int(i);
                hit.line = WithOptions(pass, "Hit" + std::to_string(i),
                    "-D RAY_SURFACE_HIT=" + std::to_string(i) + " " + KindDefines(kRunsSurfaces | kRunsCutouts));
                hit.output = LineOutput(hit.line);
                lines.push_back(hit);
            }
        }
        return lines;
    }

    std::vector<ShaderBuildLine> ShaderBuildLines(const std::filesystem::path& shadersDir, ShaderPassChoice choice,
        const std::vector<SurfaceShader>& shaders)
    {
        std::vector<ShaderBuildLine> lines = ShaderBuildLines(shadersDir, choice, shaders.size());
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            if (shaders[i].header.model != ShadingModel::Compute)
                continue;
            for (size_t k = 0; k < shaders[i].header.kernels.size(); ++k)
            {
                ShaderBuildLine line;
                line.kinds = kRunsCompute;
                line.compute = int(i);
                line.kernel = int(k);
                line.line = WithOptions("compute/ComputeShader.hlsl -T cs -E main", "C" + std::to_string(i) + "K" + std::to_string(k),
                    KindDefines(kRunsCompute) + " -D RAY_COMPUTE_SHADER=" + std::to_string(i) + " -D RAY_COMPUTE_KERNEL=" + std::to_string(k));
                line.output = LineOutput(line.line);
                lines.push_back(line);
            }
        }
        return lines;
    }

    std::string ComputeKernelPath(size_t shader, size_t kernel)
    {
        return "rayengine/compute/ComputeShaderC" + std::to_string(shader) + "K" + std::to_string(kernel) + ".hlsl";
    }

    std::string ShaderSourceText(const std::filesystem::path& file)
    {
        std::string out;
        std::set<std::filesystem::path> seen;
        AddIncludedText(file, seen, out);
        return out;
    }

    std::string ShaderLineKey(const std::string& engineStamp, const ShaderBuildLine& line, const std::string& generated,
        const std::vector<SurfaceShader>& shaders, const std::vector<std::string>& shaderTexts)
    {
        Fnv fnv;
        fnv.Add("per-shader keys 1");
        fnv.Add(engineStamp);
        fnv.Add(line.line);
        fnv.Add(generated);
        for (size_t i = 0; i < shaders.size(); ++i)
        {
            const ShadingModel model = shaders[i].header.model;
            const bool surface = IsSurfaceModel(model);
            const bool runs = int(i) == line.hit || (line.hit >= 0 && shaders[i].header.id == kStandardShader)
                || (line.hit >= 0 && model == ShadingModel::Decal)   // (every hit library holds every decal shader)
                || ((line.kinds & kRunsSurfaces) && (surface || model == ShadingModel::Decal))   // (decals: in every pass that runs surfaces)
                || ((line.kinds & kRunsCutouts) && surface && shaders[i].header.cutout)
                || ((line.kinds & kRunsSky) && model == ShadingModel::Sky)
                || ((line.kinds & kRunsClouds) && model == ShadingModel::Clouds)
                || ((line.kinds & kRunsParticles) && model == ShadingModel::Particles)
                || ((line.kinds & kRunsPost) && model == ShadingModel::Post)
                || ((line.kinds & kRunsVolumes) && model == ShadingModel::Volume)
                || line.compute == int(i);   // (a kernel's line: its own shader alone)
            if (!runs)
                continue;
            fnv.Add(std::to_string(i));
            fnv.Add(i < shaderTexts.size() ? shaderTexts[i] : std::string());
        }
        return fnv.Text();
    }

    ShaderBuildSetup ShaderBuildSetup::FromBuild(const std::filesystem::path& exeDir, const std::filesystem::path& precompiled, bool spirv)
    {
        ShaderBuildSetup setup;
#if defined(_WIN32)
        const char* exe = ".exe";
#else
        const char* exe = "";
#endif
        std::error_code ec;
        const std::filesystem::path tools = exeDir / "tools";
        const std::filesystem::path shaderMake = tools / (std::string("ShaderMake") + exe);
        const std::filesystem::path compiler = tools / "dxc" / (std::string("dxc") + exe);
        const std::filesystem::path source = exeDir / "source";
        if (!exeDir.empty() && std::filesystem::exists(shaderMake, ec) && std::filesystem::exists(compiler, ec)
            && std::filesystem::exists(source / "shaders" / "Shaders.cfg", ec))
        {
            setup.shaderMake = shaderMake;
            setup.compiler = compiler;
            setup.sourceDir = source;
        }
        else
        {
            const BuildPaths& built = ThisBuild();
            setup.shaderMake = built.shaderMake;
            setup.compiler = built.compiler;
            setup.sourceDir = built.source;
        }
#ifdef RAY_SHADER_TOOLCHAIN
        setup.toolchain = RAY_SHADER_TOOLCHAIN;
#endif
        setup.precompiled = precompiled;
        setup.spirv = spirv;
        return setup;
    }

    bool ShaderBuildSetup::Available(std::string& why) const
    {
        std::error_code ec;
        if (shaderMake.empty() || !std::filesystem::exists(shaderMake, ec))
            why = "the shader build tool (ShaderMake) is neither beside the editor (tools) nor where the engine was built";
        else if (!std::filesystem::exists(compiler, ec))
            why = "the shader compiler (DXC) is neither beside the editor (tools/dxc) nor where the engine was built";
        else if (!std::filesystem::exists(sourceDir / "shaders" / "Shaders.cfg", ec))
            why = "the engine's shader sources are neither beside the editor (source/shaders) nor where it was built";
        else if (!std::filesystem::exists(precompiled, ec))
            why = "the engine's compiled shaders aren't beside the executable";
        else
            return true;
        return false;
    }

    bool IsComputeVersionPass(const std::string& line)
    {
        const std::string file = line.substr(0, line.find(' '));
        return file == "lighting/GBufferInitial.hlsl" || file == "lighting/PTInitialSampling.hlsl" || file == "PathTrace.hlsl";
    }

    ShaderPassChoice GameShaderPasses()
    {
        ShaderPassChoice passes;
        const PathTraceSettings settings;
        passes.computeVersions = !settings.ptPipeline || !settings.gbufferPipeline;
        passes.skin = passes.hair = true;   // (any of its scenes may have some)
        return passes;
    }

    bool IsSkinPass(const std::string& line)
    {
        return line.substr(0, line.find(' ')) == "lighting/SkinLight.hlsl";
    }

    bool IsHairPass(const std::string& line)
    {
        return line.substr(0, line.find(' ')) == "lighting/HairLight.hlsl";
    }

    bool IsReferencePass(const std::string& line)
    {
        const std::string file = line.substr(0, line.find(' '));
        return file == "PathTraceDxr.hlsl" || file == "PathTrace.hlsl";
    }

    bool IsEditorOnlyPass(const std::filesystem::path& relative)
    {
        const std::string path = relative.generic_string();
        return path == "PathTrace.bin" || path == "PathTraceDxr.bin" || path == "PathTraceDxrBase.bin"
            || (path.rfind("PathTraceDxrHit", 0) == 0 && path.size() > 19 && path.compare(path.size() - 4, 4, ".bin") == 0);
    }

    std::vector<std::string> SurfaceShaderPasses(const std::filesystem::path& shadersDir, ShaderPassChoice choice)
    {
        std::vector<std::string> passes;
        std::map<std::filesystem::path, bool> memo;
        std::istringstream config(ReadAll(shadersDir / "Shaders.cfg"));
        std::string line;
        while (std::getline(config, line))
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                line.pop_back();
            const size_t space = line.find(' ');
            if (line.empty() || line[0] == '#' || line[0] == '/' || space == std::string::npos)
                continue;
            std::set<std::filesystem::path> seen;
            if ((!choice.computeVersions && IsComputeVersionPass(line)) || (!choice.reference && IsReferencePass(line))
                || (!choice.skin && IsSkinPass(line)) || (!choice.hair && IsHairPass(line)))
                continue;
            if (ReachesSceneAccess(shadersDir, shadersDir / line.substr(0, space), memo, seen))
                passes.push_back(line);
        }
        return passes;
    }

    std::string ShaderBuildCommand(const ShaderBuildSetup& setup, const std::filesystem::path& config,
        const std::filesystem::path& output, const std::filesystem::path& generatedDir)
    {
        // As donut_compile_shaders runs it for the engine's build (shaders/CMakeLists.txt), plus the
        // project's generated file, and every listed shader compiled even if it looks up to date.
        const std::filesystem::path& src = setup.sourceDir;
        std::string command = Quote(setup.shaderMake);
        command += " --config " + Quote(config);
        command += " --sourceDir " + Quote(src / "shaders");
        command += " --out " + Quote(output);
        command += std::string(" --platform ") + (setup.spirv ? "SPIRV" : "DXIL");
        command += " --binaryBlob --outputExt .bin --force";
        command += " -I " + Quote(generatedDir);
        command += " -I " + Quote(src / "external" / "donut" / "include");
        command += " -I " + Quote(src / "shaders");
        command += " --relaxedInclude donut/core/math/math.h --relaxedInclude cstdint --relaxedInclude cmath --relaxedInclude cstring"
                   " --relaxedInclude ProjectSurfaceShaders.generated.hlsli";
        command += setup.spirv ? " -D SPIRV -D TARGET_VULKAN" : " -D TARGET_D3D12";
        command += " -D RAY_PROJECT_SURFACE_SHADERS";
        command += " --compiler " + Quote(setup.compiler);
        if (setup.spirv)
            command += " --tRegShift 0 --sRegShift 128 --bRegShift 256 --uRegShift 384 --vulkanVersion 1.2";
#ifdef RAY_SHADER_MODEL
        command += " --shaderModel " RAY_SHADER_MODEL " " + Quote("--compilerOptions=" RAY_SHADER_OPTIONS);
#else
        command += " --shaderModel 6_9 --compilerOptions=-enable-16bit-types";
#endif
        return command;
    }

    std::vector<ShaderMessage> ParseShaderMessages(const std::string& log)
    {
        // Clang's form, which DXC uses: "C:\path\file.hlsl:12:5: error: text" (the path may hold a ':').
        static const std::regex pattern(R"re(^(.+):(\d+):(\d+): (fatal error|error|warning): (.*)$)re");
        std::vector<ShaderMessage> messages;
        std::set<std::string> seen;
        std::istringstream text(log);
        std::string line;
        while (std::getline(text, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            std::smatch match;
            if (!std::regex_match(line, match, pattern))
                continue;
            if (!seen.insert(line).second)
                continue;
            ShaderMessage message;
            message.file = match[1].str();
            message.line = std::stoi(match[2].str());
            message.column = std::stoi(match[3].str());
            message.error = match[4].str() != "warning";
            message.text = match[5].str();
            messages.push_back(message);
        }
        return messages;
    }

    ShaderBuildResult RunShaderBuild(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder,
        std::vector<SurfaceShader> shaders, ShaderPassChoice passes)
    {
        const auto start = std::chrono::steady_clock::now();
        ShaderBuildResult result;
        result.output = workFolder / (setup.spirv ? "spirv" : "dxil");
        std::error_code ec;
        // Shaders an older compiler (or shader model) made are made again: the compiler only remakes
        // ones older than their sources (decision 0011; 2026-10-19).
        if (!setup.toolchain.empty())
        {
            const std::filesystem::path stamp = workFolder / "toolchain.txt";
            if (ReadAll(stamp) != setup.toolchain)
            {
                std::filesystem::remove_all(result.output, ec);
                std::filesystem::create_directories(workFolder, ec);
                std::ofstream(stamp, std::ios::binary) << setup.toolchain;
            }
        }
        const std::filesystem::path generated = workFolder / "generated";
        std::filesystem::create_directories(generated, ec);
        std::filesystem::create_directories(result.output, ec);

        // What each line is made from; the keys of the files already made (compiledkeys.txt).
        const std::string generatedText = GenerateSurfaceShaders(shaders);
        const std::filesystem::path shadersDir = setup.precompiled.parent_path().parent_path();   // (holds rayengine/<api> and library/)
        std::vector<std::string> shaderTexts;
        for (const SurfaceShader& shader : shaders)
            shaderTexts.push_back(ShaderSourceText(std::filesystem::path(shader.include).is_absolute()
                ? std::filesystem::path(shader.include) : shadersDir / shader.include));
        const std::string engineStamp = setup.toolchain + "\n" + (setup.spirv ? "spirv" : "dxil") + "\n" + EngineFilesStamp(setup.precompiled);
        const std::filesystem::path keysFile = result.output / "compiledkeys.txt";
        std::map<std::string, std::string> keys;   // output -> key
        {
            std::istringstream text(ReadAll(keysFile));
            std::string output, key;
            while (text >> output >> key)
                keys[output] = key;
        }
        std::vector<ShaderBuildLine> lines = ShaderBuildLines(setup.sourceDir / "shaders", passes, shaders);
        std::vector<std::pair<ShaderBuildLine, std::string>> toCompile;
        std::map<std::string, std::string> kept;
        for (const ShaderBuildLine& line : lines)
        {
            const std::string key = ShaderLineKey(engineStamp, line, generatedText, shaders, shaderTexts);
            auto found = keys.find(line.output);
            if (found != keys.end() && found->second == key && std::filesystem::exists(result.output / line.output, ec))
                kept[line.output] = key;
            else
                toCompile.push_back({ line, key });
        }

        // Every engine shader, so the folder can stand in for the built one, except the project's
        // compiled ones still up to date; the others are then compiled.
        std::set<std::string> engineFiles;
        for (std::filesystem::recursive_directory_iterator it(setup.precompiled, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::filesystem::path relative = std::filesystem::relative(it->path(), setup.precompiled, ec);
            if (it->is_directory(ec))
                std::filesystem::create_directories(result.output / relative, ec);
            else
            {
                engineFiles.insert(relative.generic_string());
                if (!kept.count(relative.generic_string()))
                    std::filesystem::copy_file(it->path(), result.output / relative, std::filesystem::copy_options::overwrite_existing, ec);
            }
        }
        ec.clear();
        // A line left out this time (the reference while it's off) whose file the engine's copies don't
        // replace (its base and hit libraries): its key kept, so turning it on again compiles only what
        // changed since (its key says whether it's still right).
        {
            std::set<std::string> outputs;
            for (const ShaderBuildLine& line : lines)
                outputs.insert(line.output);
            for (const auto& [output, key] : keys)
                if (!outputs.count(output) && !engineFiles.count(output) && std::filesystem::exists(result.output / output, ec))
                    kept[output] = key;
        }
        std::filesystem::remove(result.output / "compiled.txt", ec);   // (until this compile succeeds)
        auto writeKeys = [&] {
            std::ofstream out(keysFile, std::ios::binary);
            for (const auto& [output, key] : kept)
                out << output << " " << key << "\n";
        };
        writeKeys();   // (the ones being compiled again out until they are)

        {
            std::ofstream out(generated / "ProjectSurfaceShaders.generated.hlsli", std::ios::binary);
            out << generatedText;
        }
        const std::filesystem::path config = workFolder / "Shaders.cfg";
        {
            std::ofstream out(config, std::ios::binary);
            for (const auto& [line, key] : toCompile)
                out << line.line << "\n";
        }

        const std::filesystem::path logFile = workFolder / "build.log";
        int code = 0;
        if (toCompile.empty())
            std::ofstream(logFile, std::ios::binary) << "Every compiled pass is up to date.\n";
        else
        {
            std::string command = ShaderBuildCommand(setup, config, result.output, generated) + " > " + Quote(logFile) + " 2>&1";
#ifdef _WIN32
            command = "\"" + command + "\"";   // cmd.exe drops the outer quotes
#endif
            code = std::system(command.c_str());
        }
        result.log = ReadAll(logFile);
        result.messages = ParseShaderMessages(result.log);
        result.ok = code == 0;
        result.compiledLines = toCompile.size();
        // (Whether the sometimes-needed passes are the project's: else the engine's copies above stand in.)
        std::filesystem::remove(result.output / "computeversions.txt", ec);
        std::filesystem::remove(result.output / "reference.txt", ec);
        std::filesystem::remove(result.output / "skin.txt", ec);
        std::filesystem::remove(result.output / "hair.txt", ec);
        if (result.ok)
        {
            for (const auto& [line, key] : toCompile)
                kept[line.output] = key;
            writeKeys();
            std::ofstream(result.output / "compiled.txt", std::ios::binary) << CompiledShadersStamp(setup, shaders);
            if (passes.computeVersions)
                std::ofstream(result.output / "computeversions.txt", std::ios::binary) << "compiled with the project's shaders\n";
            if (passes.reference)
                std::ofstream(result.output / "reference.txt", std::ios::binary) << "compiled with the project's shaders\n";
            if (passes.hair)
                std::ofstream(result.output / "hair.txt", std::ios::binary) << "compiled with the project's shaders\n";
            if (passes.skin)
                std::ofstream(result.output / "skin.txt", std::ios::binary) << "compiled with the project's shaders\n";
            result.passes = passes;
            result.hitsApart = true;
        }
        result.shaders = std::move(shaders);
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        return result;
    }

    std::string CompiledShadersStamp(const ShaderBuildSetup& setup, const std::vector<SurfaceShader>& shaders)
    {
        Fnv fnv;
        fnv.Add("hit libraries 1");   // (compiles made before the pipelines were compiled apart: made again)
        fnv.Add(setup.toolchain);
        fnv.Add(setup.spirv ? "spirv" : "dxil");
        fnv.Add(GenerateSurfaceShaders(shaders));
        // (The engine's shaders folder, which holds rayengine/<api> and library/.)
        const std::filesystem::path shadersDir = setup.precompiled.parent_path().parent_path();
        for (const SurfaceShader& shader : shaders)
        {
            const std::filesystem::path file = std::filesystem::path(shader.include).is_absolute()
                ? std::filesystem::path(shader.include) : shadersDir / shader.include;
            fnv.Add(shader.include);
            fnv.Add(ReadAll(file));   // (only its own text: a built game has no files beside it to follow)
        }
        fnv.Add(EngineFilesStamp(setup.precompiled));
        return fnv.Text();
    }

    std::optional<ShaderBuildResult> FindCompiledShaders(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder,
        const std::vector<SurfaceShader>& shaders, ShaderPassChoice passes)
    {
        const std::filesystem::path output = workFolder / (setup.spirv ? "spirv" : "dxil");
        const std::string stamp = ReadAll(output / "compiled.txt");
        if (stamp.empty() || stamp != CompiledShadersStamp(setup, shaders))
            return std::nullopt;
        std::error_code ec;
        ShaderPassChoice have;
        have.computeVersions = std::filesystem::exists(output / "computeversions.txt", ec);
        have.reference = std::filesystem::exists(output / "reference.txt", ec);
        have.skin = std::filesystem::exists(output / "skin.txt", ec);
        have.hair = std::filesystem::exists(output / "hair.txt", ec);
        if ((passes.computeVersions && !have.computeVersions) || (passes.reference && !have.reference) || (passes.skin && !have.skin)
            || (passes.hair && !have.hair))
            return std::nullopt;
        ShaderBuildResult result;
        result.ok = true;
        result.passes = have;
        // (The reference only when asked for, even if compiled: its pipeline from those shaders is a
        // minute's work for the driver at start, for a view that's off; 2026-11-04. The engine's
        // own stands in, ready at once.)
        result.passes.reference = have.reference && passes.reference;
        result.hitsApart = true;
        result.shaders = shaders;
        result.output = output;
        return result;
    }

    ShaderBuild::~ShaderBuild()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    bool ShaderBuild::Start(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder, std::vector<SurfaceShader> shaders,
        ShaderPassChoice passes)
    {
        if (m_running)
            return false;
        if (m_thread.joinable())
            m_thread.join();
        m_running = true;
        m_thread = std::thread([this, setup, workFolder, shaders = std::move(shaders), passes]() mutable {
            ShaderBuildResult result = RunShaderBuild(setup, workFolder, std::move(shaders), passes);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_result = std::move(result);
            }
            m_running = false;
        });
        return true;
    }

    void ShaderBuild::Wait()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    std::optional<ShaderBuildResult> ShaderBuild::Take()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::optional<ShaderBuildResult> result = std::move(m_result);
        m_result.reset();
        return result;
    }
}
