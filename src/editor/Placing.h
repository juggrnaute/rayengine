// RayEngine - placing on surfaces (Milestone 1, step 8c), the parts without a window or GPU so
// they are covered by tests: which entities a ray must pass through (what is being placed), where
// the scatter brush puts instances, and one brush stroke as one undo step.
//
// All three tools (the drag preview, Ctrl+Shift surface snapping, the scatter brush) share one
// mechanism: rays traced through the renderer's acceleration structure (Viewer::RequestSurfaceHits),
// so they land on exactly what is drawn, with no colliders.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/Commands.h"

#include <donut/core/math/math.h>
#include <random>
#include <vector>

namespace ray
{
    // Everything that draws for an instance: itself, its parts, and what hangs under it (at any
    // depth). Rays pass through these while it is being placed, so it never lands on itself.
    std::vector<flecs::entity_t> DrawnEntities(flecs::entity instance);

    // What a ray from the Scene panel found (Viewer::RequestSurfaceHits' answers, as the editor
    // keeps them).
    struct SurfacePoint
    {
        bool hit = false;
        donut::math::float3 origin = { 0.f, 0.f, 0.f };     // the ray
        donut::math::float3 direction = { 0.f, 0.f, -1.f };
        float distance = 0.f;                               // along it, to the surface
        donut::math::float3 normal = { 0.f, 1.f, 0.f };     // the surface's, facing the ray
        flecs::entity instance;                             // what was hit (if still there)
        [[nodiscard]] donut::math::float3 Position() const { return origin + direction * distance; }
    };

    // The scatter brush's settings (the Scatter panel).
    struct ScatterSettings
    {
        std::vector<Guid> prefabs;      // picked from at random for each instance
        float radius = 2.f;             // metres
        float density = 0.5f;           // instances per square metre the brush fills its circle up to
        float spacing = 0.5f;           // the least distance between two instances' pivots, metres
        bool randomYaw = true;          // turned at random about their up axis
        bool alignToSurface = false;    // their up axis along the surface's normal (else the world's up)
        float scaleMin = 0.8f;          // uniform scale, picked at random between the two
        float scaleMax = 1.2f;
    };

    // Points spread evenly over a disk of radius 1 (where the brush sends its rays).
    std::vector<donut::math::float2> DiskPoints(size_t count, std::mt19937& random);

    // How many instances the brush's circle holds when full: density times its area.
    [[nodiscard]] size_t ScatterTarget(const ScatterSettings& settings);

    // The brush's radius on screen, in pixels, for a surface `distance` metres from the camera.
    [[nodiscard]] float BrushPixels(float radius, float distance, float verticalFovDegrees, float viewportHeight);

    struct ScatterHit
    {
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 normal = { 0.f, 1.f, 0.f };
    };
    struct ScatterPlacement
    {
        Guid prefab;
        SceneDocument::Placement placement;   // in the world
    };

    // One dab of the brush at `centre`: from the surface points the rays found (`hits`), the
    // instances to add so the circle holds ScatterTarget of the brush's prefabs, none closer than
    // `spacing` to another or to those already there (`existing`: pivots of the brush's prefabs'
    // instances). Points outside the circle are skipped. Each gets a prefab, a turn and a size.
    std::vector<ScatterPlacement> ChooseScatter(const ScatterSettings& settings, const donut::math::float3& centre,
        const std::vector<ScatterHit>& hits, const std::vector<donut::math::float3>& existing, std::mt19937& random);

    // The rotation (Euler degrees, the files' order) for an instance turned `yawDegrees` about its up
    // axis, with that axis along `normal` when `align` (else the world's up).
    [[nodiscard]] donut::math::float3 ScatterRotation(const donut::math::float3& normal, float yawDegrees, bool align);

    // One brush stroke (press, drag, release) as one undo step: the instances it added and the ones
    // it erased, in the order it did so. Selection is left as it was.
    class ScatterStrokeCommand : public Command
    {
    public:
        // Paint: instances to add (placements in the world), inside `parent` ("" = the top level;
        // else a Group's ID: their placements are made relative to it).
        ScatterStrokeCommand(std::vector<ScatterPlacement> paint, std::string parent, uint64_t gesture)
            : m_paint(std::move(paint)), m_parent(std::move(parent)), m_gesture(gesture) {}
        // Erase: scene lines to take away (with what hangs under them).
        ScatterStrokeCommand(std::vector<std::string> erase, uint64_t gesture) : m_erase(std::move(erase)), m_gesture(gesture) {}

        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

        [[nodiscard]] size_t Added() const;
        [[nodiscard]] size_t Erased() const;

    private:
        struct Step
        {
            bool add = true;
            std::vector<SceneDocument::Snapshot> snapshots;   // parents before what hangs under them
        };
        std::vector<ScatterPlacement> m_paint;
        std::vector<std::string> m_erase;
        std::string m_parent;
        uint64_t m_gesture;
        std::vector<Step> m_steps;      // what was done, once done
    };
}
