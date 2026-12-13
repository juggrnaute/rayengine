// RayEngine - things walking on a navigation mesh (docs/plans/navigation.md, N3): each agent has a
// destination, a path to it kept up as it walks, and a velocity to move by this frame, steered round
// the other agents. Recast's DetourCrowd (zlib licence: THIRD_PARTY.md) does the paths and the steering.
// One crowd per agent type (per NavMesh). Nothing here knows about the scene: the game's runtime tells
// it where each agent really is (its Character may have been stopped by something) and moves each by
// the velocity it gives.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "navigation/NavMesh.h"

#include <donut/core/math/math.h>

#include <memory>
#include <vector>

class dtCrowd;

namespace ray
{
    // How one agent walks (the Nav Agent component's settings, and its type's size).
    struct NavCrowdSettings
    {
        float speed = 3.5f;               // metres a second at most
        float acceleration = 8.f;         // metres a second, each second
        float stoppingDistance = 0.5f;    // metres from its destination: close enough
        bool avoidOthers = true;          // steers round other agents (off: walks through them)
        bool operator==(const NavCrowdSettings&) const = default;
    };

    // Where one agent has got to.
    struct NavCrowdState
    {
        donut::math::float3 velocity = { 0.f, 0.f, 0.f };   // metres a second: how to move it this frame
        bool hasDestination = false;      // told where to go, and not there yet
        bool arrived = false;             // it reached the last destination it was given (until the next)
        bool moving = false;              // its velocity isn't (about) nothing
        bool blocked = false;             // its destination can't be reached: it goes, or went, as near as it can
        float remaining = 0.f;            // metres still to walk, about (0 without a destination)
    };

    // Something in the agents' way that isn't part of the mesh (a crate, a moving block, a character
    // that isn't one of them): the box around it, in the world.
    struct NavObstacle
    {
        donut::math::float3 min = { 0.f, 0.f, 0.f }, max = { 0.f, 0.f, 0.f };
    };

    class NavCrowd
    {
    public:
        NavCrowd();
        ~NavCrowd();
        NavCrowd(const NavCrowd&) = delete;
        NavCrowd& operator=(const NavCrowd&) = delete;

        // Over `mesh` (which must outlive it and have been Init'ed), for up to `maxAgents`. False if it couldn't.
        bool Begin(const NavMesh& mesh, int maxAgents = 256);
        void End();
        [[nodiscard]] bool Running() const { return m_crowd != nullptr; }

        // A new agent standing at `position`; its handle, or -1 when the crowd is full.
        int Add(const donut::math::float3& position, const NavCrowdSettings& settings);
        void Remove(int agent);
        void SetSettings(int agent, const NavCrowdSettings& settings);
        // Where to walk to: moved onto the nearest walkable ground (within 2 m across, 4 m up or down).
        // False if there is none there. A destination close to the one it already has (a target that
        // has barely moved) keeps the path it has.
        bool SetDestination(int agent, const donut::math::float3& to);
        // Stands where it is; no destination.
        void Stop(int agent);
        // Where the agent really is now (its Character's feet), before Update.
        void Sync(int agent, const donut::math::float3& position);
        // What's in the way this frame (before Update), instead of last frame's: the first kMaxObstacles
        // that stand on the mesh where an agent would meet them (not ones it steps over, or walks under).
        // An agent with Avoid Others whose way runs into one's box heads for the box's corner and round
        // it (our own steering, over DetourCrowd's velocity: its own avoidance looks at an agent's six
        // nearest neighbours only, so a pack never saw the block ahead; 2026-11-25: "they just
        // permanently sit behind this block"). None plans its path round them: a doorway one blocks stays
        // blocked. One standing on an agent's destination isn't gone round: up against it is there.
        static constexpr int kMaxObstacles = 64;
        void SetObstacles(const std::vector<NavObstacle>& obstacles);
        [[nodiscard]] int Obstacles() const { return int(m_obstacles.size()); }
        // Everyone's paths looked after and velocities worked out for a frame `seconds` long.
        void Update(float seconds);
        [[nodiscard]] NavCrowdState State(int agent) const;
        // Where the crowd has the agent standing (on the mesh), for moving something without a Character.
        [[nodiscard]] donut::math::float3 Position(int agent) const;
        // The next corners of its path (a few: as far as it has worked out), from where it stands.
        void Path(int agent, std::vector<donut::math::float3>& corners) const;
        [[nodiscard]] int Count() const;

    private:
        struct Walker
        {
            bool used = false;
            NavCrowdSettings settings;
            bool hasDestination = false;
            bool arrived = false;
            bool blocked = false;
            donut::math::float3 velocity = { 0.f, 0.f, 0.f };   // how to move it: the crowd's, steered round obstacles
            int side = 0;          // going round an obstacle: by its left (1) or right (-1); 0: none
            float sideHeld = 0.f;  // seconds the side is kept after the way is clear (no dithering at a corner)
            bool waiting = false;   // asked to go somewhere while standing off the mesh: sets off once it's on it
            donut::math::float3 asked = { 0.f, 0.f, 0.f };   // the destination last asked for
        };
        [[nodiscard]] bool Valid(int agent) const { return m_crowd && agent >= 0 && agent < int(m_walkers.size()) && m_walkers[size_t(agent)].used; }

        // Puts an agent the crowd has off the mesh onto the ground under (or near) `position`. False if
        // there is none there yet.
        bool Place(int agent, const donut::math::float3& position);

        std::vector<NavObstacle> m_obstacles;   // this frame's, the ones standing in the way
        // An agent's velocity turned to go round the obstacle its way runs into (Update).
        donut::math::float3 Steered(int agent, const donut::math::float3& velocity, float seconds);

        const NavMesh* m_mesh = nullptr;
        dtCrowd* m_crowd = nullptr;
        std::vector<Walker> m_walkers;
    };
}
