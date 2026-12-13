// RayEngine - physics while playing (docs/plans/physics.md, PH1; decision 0013: Jolt). Made at Play
// from the scene's Colliders and Rigidbodies, stepped at a fixed 60 Hz, moving objects written back
// to their Transforms (smoothed between steps), gone at Stop. Jolt stays inside this file's .cpp:
// nothing else in the engine, and nothing a project's code sees, uses its types.
//
// No GPU, so it is tested (tests/PhysicsTests.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"
#include "scene/Components.h"
#include "scene/Flecs.h"

#include <donut/core/math/math.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ray
{
    class SceneWorld;

    // What physics needs from the rest of the engine (PH3), handed over before Play: a mesh asset's
    // triangles (for Collider Shape = Mesh), a Terrain's heights (its ground). Null: none.
    struct PhysicsSources
    {
        // Positions, and three indices a triangle; false if the mesh can't be had.
        std::function<bool(const Guid& mesh, std::vector<donut::math::float3>& positions, std::vector<uint32_t>& indices)> mesh;
        struct TerrainHeights
        {
            const float* heights = nullptr;     // resolution x resolution, metres above the Terrain, rows from z = 0, x = 0 first
            int resolution = 0;
            float width = 0.f, length = 0.f;    // metres along X and Z
        };
        std::function<bool(flecs::entity_t terrain, TerrainHeights& out)> terrain;
        // PH3b: a Terrain's trees, one Collider each part of a tree type's prefab has, for every tree
        // on the whole terrain (not only the ones drawn near the camera). Placed from the Terrain's
        // position (its corner), as its trees are drawn (not turned with it).
        struct TreeCollider
        {
            Collider collider;
            Guid mesh;                          // a Mesh collider's mesh (CollisionMeshOf); null: none
            donut::math::float3 position = { 0.f, 0.f, 0.f };
            donut::math::quat rotation = donut::math::quat::identity();
            donut::math::float3 scale = { 1.f, 1.f, 1.f };
        };
        std::function<void(flecs::entity_t terrain, std::vector<TreeCollider>& out)> trees;
    };

    class PhysicsWorld
    {
    public:
        PhysicsWorld();
        ~PhysicsWorld();
        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        static constexpr float kStep = 1.f / 60.f;   // seconds a step

        // Play: a body for every object with a Collider (switched-on, in the scene; prefab mode's
        // stage left out), and a ground for every Terrain. World transforms must be up to date (SceneWorld::UpdateTransforms).
        void Begin(SceneWorld& world);
        // Where meshes and terrain heights come from (kept for every Begin after).
        void SetSources(PhysicsSources sources) { m_sources = std::move(sources); }
        // What happened worth a line in the Console (how long making the shapes took) since the last call.
        std::vector<std::string> TakeMessages() { return std::exchange(m_messages, {}); }
        // One frame of `seconds`: bodies for objects that came (spawned) or went, then as many steps
        // as the time adds up to (none, one, a few: at most 4, so a long hitch doesn't take long to
        // catch up), then every moving object's Transform set, smoothed between the last two steps.
        // Fixed bodies (a Collider alone) follow their objects when moved, without pushing.
        // Returns the entities it moved (for Stop to put back).
        std::vector<flecs::entity_t> Update(float seconds);
        // Stop: every body gone. (Putting the objects back is the caller's: play/GameRuntime.)
        void End();
        [[nodiscard]] bool Running() const { return m_world != nullptr; }

        // ---- For navigation (docs/plans/navigation.md, N1): what agents walk on ----
        // The box around every fixed body (a Collider without a Rigidbody, a Terrain's ground and its
        // trees; triggers left out); false if there are none.
        bool FixedBounds(donut::math::float3& min, donut::math::float3& max) const;
        // The triangles of the fixed bodies' shapes within a box (three corners each, world space,
        // counter-clockwise seen from outside); triggers left out. Some just outside the box come too.
        void FixedTriangles(const donut::math::float3& min, const donut::math::float3& max, std::vector<donut::math::float3>& out) const;

        // The boxes in which fixed bodies came, went or were moved since the last call (not the ones
        // Begin made): where what agents walk on has changed (N4).
        struct Box
        {
            donut::math::float3 min, max;
        };
        std::vector<Box> TakeFixedChanges();
        // The bodies that aren't fixed (Rigidbodies of any kind, Characters) touching a box: whose,
        // the box around each, and how fast it's going. Triggers left out. What agents steer round (N4).
        struct MovingBody
        {
            flecs::entity_t object = 0;
            donut::math::float3 min, max, velocity;
        };
        void MovingBodies(const donut::math::float3& min, const donut::math::float3& max, std::vector<MovingBody>& out) const;

        // ---- For the project's code (PH4) ----
        // What a ray from `from` along `direction` (any length) meets first within `maxDistance`
        // metres: the object whose Collider it hit (a Terrain for its ground and its trees), where,
        // the surface's outward normal there, and how far. Triggers are passed through.
        struct RayHit
        {
            flecs::entity_t object = 0;
            donut::math::float3 point = { 0.f, 0.f, 0.f };
            donut::math::float3 normal = { 0.f, 1.f, 0.f };
            float distance = 0.f;
        };
        [[nodiscard]] bool Raycast(const donut::math::float3& from, const donut::math::float3& direction, float maxDistance, RayHit& hit) const;
        // Which bodies a query looks at (PH6, gameplay G7): triggers or not, and `keep` (by the object its
        // Collider is on; empty: every one).
        struct QueryFilter
        {
            bool triggers = false;
            std::function<bool(flecs::entity_t)> keep;
        };
        [[nodiscard]] bool Raycast(const donut::math::float3& from, const donut::math::float3& direction, float maxDistance, RayHit& hit,
            const QueryFilter& filter) const;
        // A ball of `radius` swept from `from` along `direction`: what it meets first within `maxDistance` (the
        // distance its centre travels), where it touches and that surface's normal. Colliders it starts inside are
        // passed over, as a ray's are.
        [[nodiscard]] bool SphereCast(const donut::math::float3& from, const donut::math::float3& direction, float radius, float maxDistance,
            RayHit& hit, const QueryFilter& filter) const;
        // The objects whose Colliders overlap a ball, or a box (`halfExtents` each way, turned by `rotation`), each once.
        [[nodiscard]] std::vector<flecs::entity_t> OverlapSphere(const donut::math::float3& center, float radius, const QueryFilter& filter) const;
        [[nodiscard]] std::vector<flecs::entity_t> OverlapBox(const donut::math::float3& center, const donut::math::float3& halfExtents,
            const donut::math::quat& rotation, const QueryFilter& filter) const;
        // A Rigidbody's body (Moving or Moved By Code): whether `entity` has one.
        [[nodiscard]] bool HasBody(flecs::entity_t entity) const;
        // A Moving Rigidbody's velocity (metres a second); false if it has none.
        bool Velocity(flecs::entity_t entity, donut::math::float3& velocity) const;
        // A Rigidbody's settings changed while playing (a project's code, docs/plans/engine-components-in-code.md):
        // its friction, bounciness, damping and mass applied to its body, waking it.
        void ApplyRigidbodySettings(flecs::entity_t entity, const Rigidbody& rigidbody);
        // Sets a Moving Rigidbody's velocity, waking it.
        void SetVelocity(flecs::entity_t entity, const donut::math::float3& velocity);
        // Pushes a Moving Rigidbody at once (newton-seconds: its velocity changes by impulse / mass),
        // waking it. A steady force over a frame is an impulse of force x the frame's time.
        void AddImpulse(flecs::entity_t entity, const donut::math::float3& impulse);
        // Characters (PH5). Whether `entity` has one (a switched-on Character component).
        [[nodiscard]] bool HasCharacter(flecs::entity_t entity) const;
        // The velocity it moves at (metres a second) in the next steps, until a step has used it:
        // the code asks each frame.
        void MoveCharacter(flecs::entity_t entity, const donut::math::float3& velocity);
        // Animation A6c: a distance it moves in the next step on top of its Move (an animation's root
        // motion), walls and slopes counting; false if it has no character.
        bool AddCharacterMotion(flecs::entity_t entity, const donut::math::float3& distance);
        // Its velocity after the last step (what walls and the ground left of the asked one), and
        // whether it stands on ground it can walk on.
        bool CharacterState(flecs::entity_t entity, donut::math::float3& velocity, bool& grounded) const;
        // What started or stopped touching during the last Update: objects whose Colliders met (or
        // parted: one destroyed counts), a Terrain for its ground and trees. Touching that lasts is
        // one Began, one Ended, however many steps or points of contact in between; objects at rest
        // (asleep) still touch. Each pair once, `a` the smaller ID.
        struct ContactEvent
        {
            flecs::entity_t a = 0, b = 0;
            bool began = true;          // false: ended
            bool trigger = false;       // one of them is a trigger
        };
        [[nodiscard]] const std::vector<ContactEvent>& Contacts() const { return m_contacts; }

        struct Stats
        {
            uint32_t bodies = 0;            // all of them
            uint32_t moving = 0;            // Rigidbodies set to Moving
            uint32_t characters = 0;
            uint32_t treeColliders = 0;     // the terrains' trees' colliders (PH3b), all told
            uint32_t steps = 0;             // last frame's
            double milliseconds = 0.0;      // last frame's steps, all told
        };
        [[nodiscard]] const Stats& LastStats() const { return m_stats; }
        // Advice for the Console since the last call (a fixed collider moved every frame).
        std::vector<std::string> TakeWarnings() { return std::exchange(m_warnings, {}); }

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
        SceneWorld* m_world = nullptr;
        Stats m_stats;
        std::vector<std::string> m_warnings;
        std::vector<std::string> m_messages;
        std::vector<ContactEvent> m_contacts;
        PhysicsSources m_sources;
    };
}
