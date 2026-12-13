// RayEngine - placing on surfaces.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Placing.h"

#include "editor/GizmoMath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace donut::math;

namespace ray
{
    std::vector<flecs::entity_t> DrawnEntities(flecs::entity instance)
    {
        std::vector<flecs::entity_t> out;
        if (!instance)
            return out;
        std::vector<flecs::entity> stack = { instance };
        while (!stack.empty())
        {
            const flecs::entity entity = stack.back();
            stack.pop_back();
            out.push_back(entity.id());
            SceneWorld::ForEachChild(entity, [&](flecs::entity child) { stack.push_back(child); });
        }
        return out;
    }

    std::vector<float2> DiskPoints(size_t count, std::mt19937& random)
    {
        // Uniform over the area: the radius goes as the square root.
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        std::vector<float2> points;
        points.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            const float r = std::sqrt(unit(random));
            const float a = unit(random) * 2.f * std::numbers::pi_v<float>;
            points.push_back(float2(r * std::cos(a), r * std::sin(a)));
        }
        return points;
    }

    size_t ScatterTarget(const ScatterSettings& settings)
    {
        const float area = std::numbers::pi_v<float> * settings.radius * settings.radius;
        return settings.density <= 0.f ? 0 : std::max<size_t>(1, size_t(std::lround(settings.density * area)));
    }

    float BrushPixels(float radius, float distance, float verticalFovDegrees, float viewportHeight)
    {
        const float halfHeight = std::max(distance, 0.01f) * std::tan(radians(verticalFovDegrees) * 0.5f);
        return radius / halfHeight * viewportHeight * 0.5f;
    }

    float3 ScatterRotation(const float3& normal, float yawDegrees, bool align)
    {
        const float3x3 yaw = RotationFromEulerDegrees(float3(0.f, yawDegrees, 0.f)).toMatrix();
        if (!align || length(normal) < 1e-6f)
            return EulerDegreesFromRotation(yaw, float3(0.f, yawDegrees, 0.f));
        // A frame whose up (row 1, row vectors) is the normal; with the world's up it is no turn.
        const float3 up = normalize(normal);
        const float3 reference = std::abs(up.z) < 0.9f ? float3(0.f, 0.f, 1.f) : float3(1.f, 0.f, 0.f);
        const float3 x = normalize(cross(up, reference));
        const float3 z = cross(x, up);
        const float3x3 frame(x, up, z);
        return EulerDegreesFromRotation(yaw * frame, float3(0.f, yawDegrees, 0.f));
    }

    std::vector<ScatterPlacement> ChooseScatter(const ScatterSettings& settings, const float3& centre, const std::vector<ScatterHit>& hits,
        const std::vector<float3>& existing, std::mt19937& random)
    {
        std::vector<ScatterPlacement> chosen;
        if (settings.prefabs.empty())
            return chosen;
        const float radius = settings.radius;
        size_t inside = 0;
        std::vector<float3> near;   // pivots that could be too close to a new one
        for (const float3& p : existing)
        {
            const float d = length(p - centre);
            if (d <= radius)
                ++inside;
            if (d <= radius + settings.spacing)
                near.push_back(p);
        }
        const size_t target = ScatterTarget(settings);
        if (inside >= target)
            return chosen;
        const size_t wanted = target - inside;

        std::vector<size_t> order(hits.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::shuffle(order.begin(), order.end(), random);
        std::uniform_int_distribution<size_t> pick(0, settings.prefabs.size() - 1);
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        const float spacing2 = settings.spacing * settings.spacing;
        for (size_t i : order)
        {
            if (chosen.size() >= wanted)
                break;
            const ScatterHit& hit = hits[i];
            if (length(hit.position - centre) > radius)
                continue;
            const bool crowded = std::any_of(near.begin(), near.end(), [&](const float3& p) { return lengthSquared(p - hit.position) < spacing2; });
            if (crowded)
                continue;
            ScatterPlacement placement;
            placement.prefab = settings.prefabs[pick(random)];
            placement.placement.position = hit.position;
            const float yaw = settings.randomYaw ? unit(random) * 360.f : 0.f;
            placement.placement.rotationDegrees = ScatterRotation(hit.normal, yaw, settings.alignToSurface);
            const float lo = std::min(settings.scaleMin, settings.scaleMax), hi = std::max(settings.scaleMin, settings.scaleMax);
            const float s = lo + (hi - lo) * unit(random);
            placement.placement.scale = float3(s);
            chosen.push_back(placement);
            near.push_back(hit.position);
        }
        return chosen;
    }

    // ---- ScatterStrokeCommand -------------------------------------------------------------------

    size_t ScatterStrokeCommand::Added() const
    {
        size_t n = 0;
        for (const Step& step : m_steps)
            n += step.add ? step.snapshots.size() : 0;
        return n;
    }

    size_t ScatterStrokeCommand::Erased() const
    {
        size_t n = 0;
        for (const Step& step : m_steps)
            n += step.add ? 0 : step.snapshots.size();
        return n;
    }

    std::string ScatterStrokeCommand::Name() const
    {
        const size_t added = Added(), erased = Erased();
        if (erased == 0)
            return "Scatter " + std::to_string(added) + (added == 1 ? " instance" : " instances");
        if (added == 0)
            return "Erase " + std::to_string(erased) + (erased == 1 ? " instance" : " instances");
        return "Scatter Brush";
    }

    Json::Value ScatterStrokeCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "scatter";
        Json::Value added(Json::arrayValue), erased(Json::arrayValue);
        for (const Step& step : m_steps)
            for (const SceneDocument::Snapshot& snapshot : step.snapshots)
                (step.add ? added : erased).append(snapshot.data.id);
        value["added"] = added;
        value["erased"] = erased;
        if (!m_parent.empty())
            value["parent"] = m_parent;
        return value;
    }

    bool ScatterStrokeCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (!m_steps.empty())
        {
            // Redo: the same instances (same IDs) again, in the same order.
            for (const Step& step : m_steps)
            {
                if (step.add)
                    for (const SceneDocument::Snapshot& snapshot : step.snapshots)
                        document.RestoreInstance(snapshot);
                else if (!step.snapshots.empty())
                    for (const SceneDocument::Snapshot& snapshot : step.snapshots)
                        if (const flecs::entity line = document.FindInstance(snapshot.data.id))
                            document.RemoveInstance(line);
            }
            scene.DropMissingFromSelection();
            return true;
        }

        Step step;
        if (!m_paint.empty())
        {
            const flecs::entity parent = m_parent.empty() ? flecs::entity() : document.Find(m_parent);
            if (!m_parent.empty() && !parent)
                return false;   // the Group to paint into is gone
            const affine3 parentWorld = parent ? document.WorldOf(parent) : affine3::identity();
            for (const ScatterPlacement& paint : m_paint)
            {
                const SceneDocument::Placement local =
                    parent ? LocalPlacement(paint.placement, parentWorld, paint.placement.rotationDegrees) : paint.placement;
                const flecs::entity instance =
                    document.AddInstance(paint.prefab, local.position, local.rotationDegrees, local.scale, m_parent, "");
                if (instance)
                    step.snapshots.push_back(document.TakeSnapshot(instance));
            }
        }
        else
        {
            step.add = false;
            std::vector<flecs::entity> lines;
            for (const std::string& id : m_erase)
                if (const flecs::entity line = document.FindInstance(id))
                    lines.push_back(line);
            for (const flecs::entity line : lines)
            {
                if (!line.is_alive())
                    continue;   // hung under another one taken already
                step.snapshots.push_back(document.TakeSnapshot(line));
                for (const flecs::entity below : document.Descendants(line))
                    step.snapshots.push_back(document.TakeSnapshot(below));
                document.RemoveInstance(line);
            }
            scene.DropMissingFromSelection();
        }
        if (step.snapshots.empty())
            return false;
        m_steps.push_back(std::move(step));
        return true;
    }

    void ScatterStrokeCommand::Undo(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        for (auto step = m_steps.rbegin(); step != m_steps.rend(); ++step)
        {
            if (step->add)
            {
                for (auto snapshot = step->snapshots.rbegin(); snapshot != step->snapshots.rend(); ++snapshot)
                    if (const flecs::entity line = document.FindInstance(snapshot->data.id))
                        document.RemoveInstance(line);
            }
            else
                for (const SceneDocument::Snapshot& snapshot : step->snapshots)
                    document.RestoreInstance(snapshot);
        }
        scene.DropMissingFromSelection();
    }

    bool ScatterStrokeCommand::Absorb(const Command& newer)
    {
        const auto* other = dynamic_cast<const ScatterStrokeCommand*>(&newer);
        if (!other)
            return false;
        m_steps.insert(m_steps.end(), other->m_steps.begin(), other->m_steps.end());
        return true;
    }
}
