// RayEngine - the numbers the stats panel shows (and --stats writes to a file), gathered by the
// viewer: the scene's size and storage, memory, and the last in-place update. Timings come from
// the Profiler.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneWorld.h"
#include "stats/MemoryGroups.h"
#include "stats/Profiler.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct EngineStats
    {
        std::string renderer;           // e.g. "ReSTIR DI + PT, denoised"
        // What draws it (2026-12-20): the graphics API ("DirectX 12", "Vulkan", later "Metal") and the
        // graphics card, its maker first ("NVIDIA GeForce RTX 4070 SUPER"; GraphicsCardName).
        std::string graphicsApi;
        std::string gpu;
        uint32_t width = 0;             // the image shown (the Scene view)
        uint32_t height = 0;
        uint32_t renderWidth = 0;       // what was rendered (smaller when DLSS-RR enlarges it: Edit > Graphics Settings > Resolution)
        uint32_t renderHeight = 0;
        std::string resolutionMode;     // "Native", "Quality", "Balanced" or "Performance"
        uint32_t bounces = 0;           // Edit > Graphics Settings > Bounces (or --bounces)

        // Scene
        size_t instances = 0;           // placed prefab instances (0 in the asset preview)
        uint32_t entities = 0;
        size_t gpuInstances = 0;        // what the TLAS holds (instances plus stage entities)
        std::string tlas;               // the last second's TLAS builds and refits, and why (TlasSummary)
        size_t renderMeshes = 0;        // distinct mesh-and-materials combinations
        // Decals (D1): drawn; the most that touch one 2 m cell of their grid (at most 8 are drawn at a
        // point); left out (their material not readable, or more than fit).
        uint32_t decals = 0;
        uint32_t decalsMostInCell = 0;
        uint32_t decalsNotDrawn = 0;
        std::vector<SceneWorld::TableInfo> tables;
        uint64_t componentBytes = 0;    // the tables' component data, summed
        // Moving things (Deform D1 to D3): instances that lean, bent mesh copies and their vertices.
        size_t leaningInstances = 0;
        size_t deformedCopies = 0;
        size_t deformedVertices = 0;
        // Animation A2: Animators, skinned mesh copies (one per placed character), those with a pose,
        // those skinned last frame (their pose changed) and their vertices.
        size_t animators = 0;
        size_t skinnedCopies = 0;
        size_t skinnedPosed = 0;
        size_t skinnedMoving = 0;
        size_t skinnedVertices = 0;
        size_t sockets = 0;             // A4: Sockets on a bone
        // Terrain grass (T7): clumps showing now, and the entities kept for them (shown and hidden).
        size_t grassClumps = 0;
        size_t grassEntities = 0;
        // Sound (S4a): sounds playing, how many of them streamed, and the sounds' files held in memory.
        size_t soundsPlaying = 0;
        size_t soundsStreaming = 0;
        size_t soundsHeld = 0;
        uint64_t soundBytesHeld = 0;
        size_t trees = 0;               // T6b: trees standing, and the entities kept for them
        size_t treeEntities = 0;

        // Loading and editing
        double sceneLoadMs = 0.0;       // last full (re)load
        // Its parts (2026-11-20: the editor stops responding while a big scene opens; where the time
        // goes decides what's spread over frames first). An in-place update fills the upload's parts too.
        struct LoadParts
        {
            double readMs = 0.0;        // the scene file, its prefabs, their meshes (from Cache/ or imported)
            double uploadMs = 0.0;      // meshes and textures to the graphics card (textures read from disk here)
            double micromapMs = 0.0;    // of that, cut-out parts' opacity micromaps baked or read
            double blasMs = 0.0;        // each mesh's ray-tracing structure (BLAS) built
        };
        LoadParts sceneLoadParts;
        double lastUpdateMs = 0.0;      // last in-place update (prefab or asset edit)
        std::string lastUpdateWhat;     // "prefab edit", "asset edit", or "" if none yet

        // Memory
        uint64_t processBytes = 0;
        bool gpuMemoryKnown = false;
        uint64_t gpuUsedBytes = 0;
        uint64_t gpuBudgetBytes = 0;
        // Pictures still drawn uncompressed though their compressed copies are made, counted after each
        // swap-in (2026-11-20: ReSTIR PT 0.78 ms slower until a restart). Should be 0.
        size_t plainTexturesWithCopies = 0;
        // The lit fog's grid (its size follows Height Fog's Quality); 0 x 0 x 0 when there is none.
        uint32_t fogGrid[3] = { 0, 0, 0 };
        uint64_t fogGridBytes = 0;
        // The engine's own images and buffers on the graphics card, by what they're for (GpuMemoryTally):
        // their sum, and of it the images whose size follows the screen's. The driver's total less
        // this is what the driver and DLSS keep for themselves (and anything not yet listed).
        std::vector<MemoryGroup> memoryGroups;
        uint64_t memoryCounted = 0;
        uint64_t memoryScreen = 0;
    };

    // What the Stats panel says isn't in its list: the driver's total for the process less what's
    // counted (0 when the driver's total isn't known, or is smaller).
    [[nodiscard]] uint64_t UncountedBytes(const EngineStats& stats);

    // "12.3 MB", "640 KB", "512 bytes".
    std::string FormatBytes(uint64_t bytes);

    // The stats as JSON: everything above plus each timing's recent and whole-run average.
    std::string FormatStatsJson(const EngineStats& stats, const Profiler& profiler);

    // The graphics card's name as the driver gives it, with its maker in front where the driver leaves it out
    // ("GeForce RTX 4070" -> "NVIDIA GeForce RTX 4070") and the trademark marks taken off ("Intel(R) Arc(TM) A770" ->
    // "Intel Arc A770"). The maker is read from the name: NVIDIA, AMD, Intel or Apple; another name is left as given.
    std::string GraphicsCardName(std::string driverName);
}
