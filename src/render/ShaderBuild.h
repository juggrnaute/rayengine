// RayEngine - compiling the passes that run surface shaders while the editor runs (step S3 of
// docs/plans/master-shaders.md): a project's own shaders, and every save of one. The engine's own
// shader build tool (ShaderMake, with DXC) compiles them with exactly the build's settings, from
// the engine's shader sources: a packaged editor carries all three beside itself (tools/,
// source/shaders: Packaging.cmake; possible since RTXDI's and NRD's headers left the shaders,
// 2026-12-08), and a build from source uses them where they were built. The generated binding file
// is the project's (SurfaceShaders.hlsli, RAY_PROJECT_SURFACE_SHADERS).
// It runs on a background thread; the result is picked up between frames. No GPU, so tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ray
{
    // Where the build's tools and sources are.
    struct ShaderBuildSetup
    {
        std::filesystem::path shaderMake;   // the build's ShaderMake
        std::filesystem::path compiler;     // DXC
        std::filesystem::path sourceDir;    // the engine's source folder (holds shaders/ and external/donut/include)
        std::filesystem::path precompiled;  // the engine's compiled shaders for this API (bin/shaders/rayengine/<api>)
        bool spirv = false;                 // Vulkan (else DirectX 12)
        // The compiler's version and the shader model ("DXC v1.9.2602, Shader Model 6_9"): when it
        // isn't what made the project's compiled shaders, they are all made again. Empty: never.
        std::string toolchain;

        // The tools and sources beside the executable when a package carries them (`exeDir`/tools:
        // ShaderMake and dxc/; `exeDir`/source: shaders/ and Donut's shader headers), else where this
        // executable was built (compile definitions).
        static ShaderBuildSetup FromBuild(const std::filesystem::path& exeDir, const std::filesystem::path& precompiled, bool spirv);
        // Whether the tools and sources are there; `why` says what's missing.
        bool Available(std::string& why) const;
    };

    // Which of the passes only sometimes needed a compile includes (the startup trim, 2026-11-01: a
    // project's shaders compiled in about a third of the time). Left out, the engine's own compiled
    // passes stand in, knowing only the library's shaders (right until a project has its own).
    struct ShaderPassChoice
    {
        // The compute versions (IsComputeVersionPass): only when a measurement switch asks for one, the
        // GPU can't make a ray tracing pipeline, or on a Mac, whose bounce light runs one (kBounceLightPipeline).
        bool computeVersions = false;
        // The reference path tracer (IsReferencePass): only while View > Reference Path Tracer is on.
        bool reference = false;
        // Skin's and hair's own lighting (IsSkinPass, IsHairPass; decisions 0027 and 0029): only for a scene that has some.
        bool skin = false;
        bool hair = false;
        static ShaderPassChoice All() { return { true, true, true, true }; }
    };
    // What a built game's shaders need (--compile-shaders): the passes it runs from the start, as the player asks
    // for them (Viewer::WantedPasses). A set without one of them is refused by the game, which has no compiler.
    ShaderPassChoice GameShaderPasses();

    // The engine's shaders (lines of shaders/Shaders.cfg) that run surface shaders: those that
    // include SceneAccess.hlsli, directly or not. Only they are compiled again; `choice` says which of
    // the sometimes-needed ones.
    std::vector<std::string> SurfaceShaderPasses(const std::filesystem::path& shadersDir, ShaderPassChoice choice = ShaderPassChoice::All());
    // Whether a line of Shaders.cfg is the reference path tracer's: PathTraceDxr (and PathTrace, its
    // compute version: compiled only when both are wanted).
    [[nodiscard]] bool IsReferencePass(const std::string& line);
    // Whether a line of Shaders.cfg is a compute version of a pass a ray tracing pipeline runs by
    // default: the camera's pass (GBufferInitial), the bounce light's three path passes
    // (PTInitialSampling) and the reference (PathTrace).
    [[nodiscard]] bool IsComputeVersionPass(const std::string& line);
    // Whether a line of Shaders.cfg is skin's lighting (SkinLight).
    [[nodiscard]] bool IsSkinPass(const std::string& line);
    // And whether it's hair's (HairLight).
    [[nodiscard]] bool IsHairPass(const std::string& line);
    // The compiled passes only the editor runs, which a game's pack leaves out: the reference path
    // tracer (PathTrace.bin, PathTraceDxr.bin, or its base and hit libraries), by their path inside an
    // API's folder.
    [[nodiscard]] bool IsEditorOnlyPass(const std::filesystem::path& relative);

    // ---- Per-shader compiling (2026-11-03; decision 0004) ----
    // A save compiles only what depends on what changed. Two parts:
    // - The three ray tracing pipelines (GBufferDxr, PTPathsDxr, PathTraceDxr) are compiled apart: a
    //   base library (`<Pass>Base.bin`: the pipeline's own shaders, RAY_SURFACE_HITS_APART) and one
    //   small library per surface shader (`<Pass>Hit<i>.bin`: shader i's hit group, RAY_SURFACE_HIT=i).
    // - Each pass names the kinds of shader it runs on a `// [Runs] ...` line in its file (a ray tracing
    //   pipeline's base on a `// [Runs apart] ...` line); a pass without one runs every kind. The other
    //   kinds' functions are left out of its compile (RAY_RUNS_ONLY), so a wrong line fails to compile.
    // Every compiled file has a key (ShaderLineKey) of everything it was made from; a line whose key
    // and file are unchanged isn't compiled again.
    enum ShaderKinds : uint32_t
    {
        kRunsSurfaces = 1u,    // the surface shaders (RunSurfaceShader, RunLean, RunDeform)
        kRunsCutouts = 2u,     // the Cutout ones' Opacity only (RunSurfaceOpacity: a ray's candidate hits)
        kRunsSky = 4u,
        kRunsClouds = 8u,
        kRunsParticles = 16u,
        kRunsAll = 31u,        // (a pass with no line: every kind above)
        kRunsPost = 32u,       // the project's full-screen effects: only the pass that names them has them (post/PostShader.hlsl)
        kRunsCompute = 64u,    // a Compute shader's kernel: each compiled alone (compute/ComputeShader.hlsl; decision 0024)
        kRunsVolumes = 128u,   // Volume shaders (decision 0025): the fog's pass that runs them and the Reference (fog/FogVolume.hlsl)
    };
    // The kinds a pass's file names: `apart` its `// [Runs apart]` line (a ray tracing pipeline's base),
    // else its `// [Runs]` line; kRunsAll without one. Words: surfaces, cutouts, sky, clouds, particles,
    // post, compute, volumes, none. An unknown word: kRunsAll, and `why` says which.
    uint32_t PassKinds(const std::string& fileText, bool apart, std::string* why = nullptr);

    // A line of the project's compile, made from a line of Shaders.cfg.
    struct ShaderBuildLine
    {
        std::string line;       // for ShaderMake (the kinds and the hit as compiler options, -X)
        std::string output;     // the file it makes, inside an API's folder ("lighting/GBufferDxrHit3.bin")
        uint32_t kinds = kRunsAll;
        int hit = -1;           // a hit library's surface shader; -1: not one
        int compute = -1;       // a Compute shader's kernel's: its shader (and `kernel` its kernel); -1: not one
        int kernel = -1;
    };
    // The lines of a compile of `shaderCount` shaders: SurfaceShaderPasses(`choice`), the ray tracing
    // pipelines' each split into a base and a hit library per shader.
    std::vector<ShaderBuildLine> ShaderBuildLines(const std::filesystem::path& shadersDir, ShaderPassChoice choice, size_t shaderCount);
    // The same for `shaders`, and a line for each kernel of each Compute shader among them (decision 0024:
    // compute/ComputeShader.hlsl, made into compute/ComputeShaderC<i>K<k>.bin; ComputeKernelPath).
    std::vector<ShaderBuildLine> ShaderBuildLines(const std::filesystem::path& shadersDir, ShaderPassChoice choice,
        const std::vector<SurfaceShader>& shaders);
    // A Compute shader's kernel as the shader loader names it ("rayengine/compute/ComputeShaderC3K0.hlsl").
    std::string ComputeKernelPath(size_t shader, size_t kernel);
    // Whether a line of Shaders.cfg is a ray tracing pipeline's (compiled apart).
    [[nodiscard]] bool IsPipelineLibrary(const std::string& line);
    // A shader's text and the text of every file it includes (quoted, beside it), as a key reads it.
    std::string ShaderSourceText(const std::filesystem::path& file);
    // The key of a compile line: the engine (`engineStamp`), the line, the generated file, and the text
    // of each shader it runs (by its kinds; a hit library: its own shader's and Standard's).
    std::string ShaderLineKey(const std::string& engineStamp, const ShaderBuildLine& line, const std::string& generated,
        const std::vector<SurfaceShader>& shaders, const std::vector<std::string>& shaderTexts);

    // The command line that compiles `config` (lines of Shaders.cfg) into `output`, with the project's
    // generated file from `generatedDir`.
    std::string ShaderBuildCommand(const ShaderBuildSetup& setup, const std::filesystem::path& config,
        const std::filesystem::path& output, const std::filesystem::path& generatedDir);

    // A compiler message: "file:line:column: error: text".
    struct ShaderMessage
    {
        std::string file;
        int line = 0;
        int column = 0;
        bool error = true;
        std::string text;
    };
    // Every message in a compiler log, each once (a mistake shows in every pass that includes it).
    std::vector<ShaderMessage> ParseShaderMessages(const std::string& log);

    struct ShaderBuildResult
    {
        bool ok = false;
        std::vector<SurfaceShader> shaders;     // what was compiled, numbered as the passes know them
        std::filesystem::path output;           // every engine shader for this API, the compiled ones new
        std::vector<ShaderMessage> messages;
        std::string log;                        // the tool's whole output (for when no message could be read)
        double seconds = 0.0;
        // Which sometimes-needed passes were compiled too (else the engine's own are in their place).
        ShaderPassChoice passes;
        // The ray tracing pipelines are in a base and a hit library per shader (a project's compile;
        // else whole, the engine's own). The reference's: when `passes.reference` too.
        bool hitsApart = false;
        size_t compiledLines = 0;   // how many lines were compiled (the rest were up to date)
    };

    // One compile at a time, on a background thread.
    class ShaderBuild
    {
    public:
        ~ShaderBuild();

        // Starts compiling `shaders` (the library, then the project's) into `workFolder`. False if
        // one is still running.
        bool Start(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder, std::vector<SurfaceShader> shaders,
            ShaderPassChoice passes = {});
        [[nodiscard]] bool Running() const { return m_running; }
        // Blocks until the running compile is done (headless renders wait for the project's shaders).
        void Wait();
        // The finished compile's result, once.
        std::optional<ShaderBuildResult> Take();

    private:
        std::thread m_thread;
        std::atomic<bool> m_running = false;
        std::mutex m_mutex;
        std::optional<ShaderBuildResult> m_result;
    };

    // ---- Compiled ahead (game builds GB3, docs/plans/game-build.md) ----
    // A fingerprint of everything a compile of `shaders` for `setup`'s API depends on: the compiler
    // (`toolchain`), the API, the generated binding file, every surface shader's text (the library's
    // in the engine's shaders/library beside its compiled shaders, a project's at its path), and the
    // engine's own compiled passes (each file's name, size and time: a new engine remakes them). A
    // compile that succeeds writes it beside its output (compiled.txt).
    std::string CompiledShadersStamp(const ShaderBuildSetup& setup, const std::vector<SurfaceShader>& shaders);
    // A finished compile of exactly `shaders` already in `workFolder` (its stamp matches): the result
    // a compile would give, without compiling. What the player uses: it has no compiler (GB2/GB3).
    // `passes`: only one that compiled those too (computeversions.txt, reference.txt beside the stamp);
    // the reference's counted as there only when `passes` asks for it (else the engine's is used).
    std::optional<ShaderBuildResult> FindCompiledShaders(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder,
        const std::vector<SurfaceShader>& shaders, ShaderPassChoice passes = {});

    // Runs a compile in this thread (what the background thread does; the tests call it).
    ShaderBuildResult RunShaderBuild(const ShaderBuildSetup& setup, const std::filesystem::path& workFolder,
        std::vector<SurfaceShader> shaders, ShaderPassChoice passes = {});
}
