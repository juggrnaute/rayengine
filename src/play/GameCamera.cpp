// RayEngine - which Camera the game looks through.
// Copyright (c) 2026 RayEngine contributors.

#include "play/GameCamera.h"

#include "editor/EditorCamera.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"

#include <algorithm>

using namespace donut::math;

namespace ray
{
    bool FindGameView(SceneWorld& world, GameView& view)
    {
        view = {};
        bool found = false;
        world.World().query_builder<const GameCamera, const WorldTransform>().without<Stage>().build().each(
            [&](flecs::entity entity, const GameCamera& camera, const WorldTransform& transform) {
                if (!camera.present || !SceneWorld::ActiveInHierarchy(entity))
                    return;
                if (found)
                {
                    view.several = true;
                    if (entity.id() > view.camera)
                        return;
                }
                found = true;
                view.camera = entity.id();
                // (Scaled or not, only the directions count; its +Z forward: decision 0017.)
                const bool several = view.several;
                view = ViewFrom(transform.value, camera.fieldOfView);
                view.camera = entity.id();
                view.several = several;
            });
        return found;
    }

    GameView ViewFrom(const affine3& m, float fieldOfView)
    {
        GameView view;
        view.eye = m.m_translation;
        const float3 forward = m.m_linear.row2;
        const float3 up = m.m_linear.row1;
        view.forward = length(forward) > 1e-6f ? normalize(forward) : float3(0.f, 0.f, 1.f);
        view.up = length(up) > 1e-6f ? normalize(up) : float3(0.f, 1.f, 0.f);
        view.fieldOfView = std::clamp(fieldOfView, 5.f, 150.f);
        return view;
    }

    namespace
    {
        // As the Viewer looks through it: pointed along its forward, kept level.
        EditorCamera DrawnCamera(const GameView& view)
        {
            EditorCamera camera;
            camera.LookAt(view.eye, view.eye + view.forward);
            return camera;
        }
    }

    bool ScreenRayOf(const GameView& view, const float2& picture, const float2& pixel, float3& from, float3& direction)
    {
        if (picture.x < 1.f || picture.y < 1.f)
            return false;
        const EditorCamera camera = DrawnCamera(view);
        CameraRay(camera.Position(), camera.Forward(), camera.Up(), view.fieldOfView, picture.x / picture.y,
            float2(pixel.x / picture.x, pixel.y / picture.y), from, direction);
        return true;
    }

    bool PixelOf(const GameView& view, const float2& picture, const float3& point, float2& pixel)
    {
        if (picture.x < 1.f || picture.y < 1.f)
            return false;
        const EditorCamera camera = DrawnCamera(view);
        return ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), view.fieldOfView, picture, point, pixel);
    }
}
