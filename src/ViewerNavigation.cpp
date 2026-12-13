// RayEngine - the viewer's AI navigation (docs/plans/navigation.md, N1): the project's agent types,
// and the navigation Window > Navigation shows. While playing, the game's own (play/GameRuntime builds
// it at Play); otherwise a view of it near the camera: fixed physics bodies of its own made from the
// scene, and the meshes built within 80 m of the camera, made afresh a second after the scene's
// colliders stop changing.
// Copyright (c) 2026 RayEngine contributors.

#include "Viewer.h"

#include "navigation/NavScene.h"
#include "scene/Components.h"

#include <donut/core/log.h>

#include <cstring>
#include <string>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kViewRadius = 80.f;     // metres around the camera the view builds
        constexpr float kViewRecentre = 20.f;   // metres the camera moves before the area follows
        constexpr double kViewSettle = 1.0;     // seconds the colliders stay put before it's made again

        uint64_t Mix(uint64_t h, uint64_t v)
        {
            h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
            return h;
        }
        uint64_t Bits(float f)
        {
            uint32_t u;
            std::memcpy(&u, &f, sizeof u);
            return u;
        }
    }

    bool Viewer::SetNavAgentTypes(std::vector<NavAgentType> types)
    {
        if (!m_project)
            return false;
        m_project->SetNavAgentTypes(std::move(types));
        ForgetNavigationView();
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetNavigationEnabled(bool on)
    {
        if (!m_project)
            return false;
        m_project->SetNavigationEnabled(on);
        ForgetNavigationView();
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    void Viewer::ForgetNavigationView()
    {
        m_navView.reset();
        if (m_navPhysics)
            m_navPhysics->End();
        m_navPhysics.reset();
        m_navViewKey = 0;
    }

    const NavWorld* Viewer::ShownNavigation()
    {
        if (Playing())
            return m_gameRuntime ? &m_gameRuntime->Navigation() : nullptr;
        if (!m_sceneLoaded || !m_document)
            return nullptr;
        if (!NavigationEnabled())
        {
            if (m_navView)
                ForgetNavigationView();   // (turned off: its view let go)
            return nullptr;
        }
        // Once a frame (the window and the overlay both ask), timed as the Stats' Navigation row: the
        // check for changes, a fresh view's colliders, and its tiles' share of this thread.
        if (m_navViewFrame == m_frameCounter)
            return m_navView.get();
        m_navViewFrame = m_frameCounter;
        CpuScope timing(m_profiler.get(), "Navigation");

        // What the view is made from: the fixed colliders and terrains, where they are, and the agent types.
        uint64_t key = Mix(m_document->StructureVersion(), m_document->ValuesVersion());
        flecs::world& world = m_world.World();
        world.query_builder<const Collider, const WorldTransform>().build().each(
            [&](flecs::entity entity, const Collider& collider, const WorldTransform& at) {
                if (!m_world.InCurrentStage(entity))
                    return;
                key = Mix(key, entity.id());
                key = Mix(key, collider.trigger ? 1u : 0u);
                const float* m = &at.value.m_linear.row0.x;
                for (int i = 0; i < 9; ++i)
                    key = Mix(key, Bits(m[i]));
                key = Mix(key, Bits(at.value.m_translation.x));
                key = Mix(key, Bits(at.value.m_translation.y));
                key = Mix(key, Bits(at.value.m_translation.z));
            });
        world.query_builder<const WorldTransform>().with<Terrain>().build().each([&](flecs::entity entity, const WorldTransform& at) {
            key = Mix(key, entity.id());
            key = Mix(key, Bits(at.value.m_translation.x));
            key = Mix(key, Bits(at.value.m_translation.y));
            key = Mix(key, Bits(at.value.m_translation.z));
        });
        // (The waters agents don't walk under: N2.)
        for (const NavWater& water : NavWatersOf(m_world))
            for (const float value : { water.level, water.everywhere ? 1.f : 0.f, water.centre.x, water.centre.y, water.axisX.x, water.axisX.y,
                     water.halfSize.x, water.halfSize.y })
                key = Mix(key, Bits(value));
        for (const NavAgentType& type : NavAgentTypes())
            key = Mix(Mix(Mix(Mix(Mix(key, std::hash<std::string>()(type.name)), Bits(type.radius)), Bits(type.height)),
                Bits(type.stepHeight)), Bits(type.maxSlope) ^ (Bits(type.maxWaterDepth) * 31u));
        key = Mix(key, 1u);   // (never 0: 0 is "none made")

        const auto now = std::chrono::steady_clock::now();
        if (key != m_navViewWanted)
        {
            m_navViewWanted = key;
            m_navViewChanged = now;
        }
        const bool settled = std::chrono::duration<double>(now - m_navViewChanged).count() >= kViewSettle || !m_navView;
        if (key != m_navViewKey && settled)
        {
            // Made afresh: fixed bodies for every Collider and Terrain, as at Play (never stepped).
            ForgetNavigationView();
            m_world.UpdateTransforms();
            m_navPhysics = std::make_unique<PhysicsWorld>();
            m_navPhysics->SetSources(MakePhysicsSources());
            m_navPhysics->Begin(m_world);
            (void)m_navPhysics->TakeMessages();
            (void)m_navPhysics->TakeWarnings();
            m_navView = std::make_unique<NavWorld>();
            m_navViewKey = key;
            m_navViewCentre = DetailPosition();
            if (float3 min, max; m_navPhysics->FixedBounds(min, max))
            {
                m_navView->SetWater(NavWatersOf(m_world));
                m_navView->Begin(NavAgentTypes(), min - float3(1.f), max + float3(1.f, 3.f, 1.f));
                m_navView->SetArea(m_navViewCentre, kViewRadius);
            }
        }
        if (!m_navView || !m_navView->Running())
            return m_navView.get();
        const float3 camera = DetailPosition();
        if (length(float2(camera.x - m_navViewCentre.x, camera.z - m_navViewCentre.z)) > kViewRecentre)
        {
            m_navViewCentre = camera;
            m_navView->SetArea(camera, kViewRadius);
        }
        if (!m_navView->Ready())
        {
            PhysicsWorld* physics = m_navPhysics.get();
            m_navView->Update(camera, [physics](const float3& min, const float3& max, std::vector<float3>& out) {
                physics->FixedTriangles(min, max, out);
            }, 1.0);
        }
        return m_navView.get();
    }
}
