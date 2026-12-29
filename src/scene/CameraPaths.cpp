// RayEngine - camera paths (CameraPaths.h).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/CameraPaths.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace donut::math;

namespace ray
{
    std::vector<flecs::entity> ScenePaths(SceneWorld& world)
    {
        std::vector<flecs::entity> paths;
        world.World().each([&](flecs::entity entity, const CameraPath& path) {
            if (path.present && world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity))
                paths.push_back(entity);
        });
        std::sort(paths.begin(), paths.end(), [](flecs::entity a, flecs::entity b) { return a.id() < b.id(); });
        return paths;
    }

    std::vector<PathKey> PathKeys(SceneWorld& world, flecs::entity path)
    {
        std::vector<PathKey> keys;
        world.World().each([&](flecs::entity entity, const CameraKey& key) {
            if (!key.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            // (Under the path, however deep: a key can be grouped.)
            flecs::entity up = SceneWorld::ParentOf(entity);
            while (up && up != path)
                up = SceneWorld::ParentOf(up);
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            if (!up || !transform)
                return;
            PathKey one;
            one.entity = entity.id();
            one.seconds = std::max(key.seconds, 0.f);
            one.eye = transform->value.m_translation;
            const float3 z = transform->value.m_linear.row2;   // (its +Z: decision 0017)
            one.forward = length(z) > 1e-6f ? normalize(z) : float3(0.f, 0.f, 1.f);
            one.fieldOfView = std::clamp(key.fieldOfView, 5.f, 150.f);
            keys.push_back(one);
        });
        std::sort(keys.begin(), keys.end(), [](const PathKey& a, const PathKey& b) {
            return a.seconds != b.seconds ? a.seconds < b.seconds : a.entity < b.entity;
        });
        return keys;
    }

    float PathSeconds(const std::vector<PathKey>& keys)
    {
        return keys.empty() ? 0.f : keys.back().seconds;
    }

    namespace
    {
        // A key as six numbers that can be blended: place, turn (the shortest way from the key before), tilt, lens.
        using Numbers = std::array<float, 6>;

        Numbers NumbersOf(const PathKey& key, const Numbers* before)
        {
            const float level = std::sqrt(key.forward.x * key.forward.x + key.forward.z * key.forward.z);
            const float tilt = std::atan2(key.forward.y, level);
            // (Straight up or down has no turn of its own: the one before's.)
            float turn = level > 1e-4f ? std::atan2(key.forward.x, key.forward.z) : before ? (*before)[3] : 0.f;
            if (before)
                turn += 2.f * PI_f * std::round(((*before)[3] - turn) / (2.f * PI_f));
            return { key.eye.x, key.eye.y, key.eye.z, turn, tilt, key.fieldOfView };
        }

        PathView ViewOf(const Numbers& n)
        {
            PathView view;
            view.eye = float3(n[0], n[1], n[2]);
            view.forward = float3(std::sin(n[3]) * std::cos(n[4]), std::sin(n[4]), std::cos(n[3]) * std::cos(n[4]));
            view.fieldOfView = std::clamp(n[5], 5.f, 150.f);
            return view;
        }
    }

    PathView PathViewAt(const std::vector<PathKey>& keys, float seconds, bool easeEnds)
    {
        if (keys.empty())
            return {};
        std::vector<Numbers> points;
        for (const PathKey& key : keys)
            points.push_back(NumbersOf(key, points.empty() ? nullptr : &points.back()));
        if (keys.size() == 1 || seconds <= keys.front().seconds)
            return ViewOf(points.front());
        if (seconds >= keys.back().seconds)
            return ViewOf(points.back());
        size_t k = 0;
        while (k + 2 < keys.size() && keys[k + 1].seconds <= seconds)
            ++k;
        const float span = keys[k + 1].seconds - keys[k].seconds;
        if (!(span > 1e-6f))
            return ViewOf(points[k + 1]);
        // How fast it passes a key: from the key before to the key after over the time between them (Catmull and Rom, "A Class of
        // Local Interpolating Splines", 1974, on the keys' own times).
        const auto still = [&](size_t a, size_t b) {
            for (size_t i = 0; i < 3; ++i)
                if (std::abs(points[a][i] - points[b][i]) > 1e-4f)
                    return false;
            return std::abs(points[a][3] - points[b][3]) < 1e-3f && std::abs(points[a][4] - points[b][4]) < 1e-3f;
        };
        const auto speed = [&](size_t i, size_t number) {
            const bool first = i == 0, last = i + 1 == keys.size();
            // (Beside a hold it stops, so the hold really holds.)
            if ((!first && still(i - 1, i)) || (!last && still(i, i + 1)) || (easeEnds && (first || last)))
                return 0.f;
            const size_t a = first ? i : i - 1, b = last ? i : i + 1;
            const float time = keys[b].seconds - keys[a].seconds;
            return time > 1e-6f ? (points[b][number] - points[a][number]) / time : 0.f;
        };
        const float t = std::clamp((seconds - keys[k].seconds) / span, 0.f, 1.f), t2 = t * t, t3 = t2 * t;
        Numbers at;
        for (size_t i = 0; i < at.size(); ++i)
            at[i] = (2.f * t3 - 3.f * t2 + 1.f) * points[k][i] + (t3 - 2.f * t2 + t) * span * speed(k, i)
                + (-2.f * t3 + 3.f * t2) * points[k + 1][i] + (t3 - t2) * span * speed(k + 1, i);
        at[4] = std::clamp(at[4], -1.5607f, 1.5607f);   // (never past straight up or down)
        return ViewOf(at);
    }

    uint32_t PathFrames(float seconds, uint32_t frameRate)
    {
        return uint32_t(std::floor(std::max(seconds, 0.f) * float(frameRate) + 1e-3f)) + 1u;
    }
}
