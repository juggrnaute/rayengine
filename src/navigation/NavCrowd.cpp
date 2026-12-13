// RayEngine - things walking on a navigation mesh: see NavCrowd.h.
// Copyright (c) 2026 RayEngine contributors.

#include "navigation/NavCrowd.h"

#include <DetourCommon.h>
#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr unsigned short kWalkable = 1;   // (NavMesh's polygon flag)

        dtCrowdAgentParams ParamsOf(const NavCrowdSettings& settings, const NavAgentType& type)
        {
            dtCrowdAgentParams params = {};
            params.radius = type.radius;
            params.height = type.height;
            params.maxAcceleration = std::max(settings.acceleration, 0.01f);
            params.maxSpeed = std::max(settings.speed, 0.f);
            params.collisionQueryRange = type.radius * 12.f;
            params.pathOptimizationRange = type.radius * 30.f;
            params.separationWeight = 2.f;
            params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
            if (settings.avoidOthers)
                params.updateFlags |= DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION;
            params.obstacleAvoidanceType = 0;
            params.queryFilterType = 0;
            return params;
        }

        float Flat(const float* a, const float* b)
        {
            const float dx = a[0] - b[0], dz = a[2] - b[2];
            return std::sqrt(dx * dx + dz * dz);
        }
    }

    NavCrowd::NavCrowd() = default;
    NavCrowd::~NavCrowd() { End(); }

    bool NavCrowd::Begin(const NavMesh& mesh, int maxAgents)
    {
        End();
        dtNavMesh* detour = mesh.DetourMesh();
        if (!detour)
            return false;
        m_crowd = dtAllocCrowd();
        if (!m_crowd || !m_crowd->init(maxAgents, std::max(mesh.Type().radius, 0.05f), detour))
        {
            End();
            return false;
        }
        m_crowd->getEditableFilter(0)->setIncludeFlags(kWalkable);
        m_crowd->getEditableFilter(0)->setExcludeFlags(0);
        // How carefully each agent looks for a way round the others (DetourCrowd's "good" setting).
        dtObstacleAvoidanceParams avoid = *m_crowd->getObstacleAvoidanceParams(0);
        avoid.velBias = 0.5f;
        avoid.adaptiveDivs = 7;
        avoid.adaptiveRings = 2;
        avoid.adaptiveDepth = 3;
        m_crowd->setObstacleAvoidanceParams(0, &avoid);
        m_mesh = &mesh;
        m_walkers.assign(size_t(maxAgents), Walker{});
        return true;
    }

    void NavCrowd::End()
    {
        if (m_crowd)
            dtFreeCrowd(m_crowd);
        m_crowd = nullptr;
        m_mesh = nullptr;
        m_walkers.clear();
        m_obstacles.clear();
    }

    int NavCrowd::Add(const float3& position, const NavCrowdSettings& settings)
    {
        if (!m_crowd)
            return -1;
        const dtCrowdAgentParams params = ParamsOf(settings, m_mesh->Type());
        const int agent = m_crowd->addAgent(&position.x, &params);
        if (agent < 0 || agent >= int(m_walkers.size()))
            return -1;
        m_walkers[size_t(agent)] = Walker{};
        m_walkers[size_t(agent)].used = true;
        m_walkers[size_t(agent)].settings = settings;
        if (m_crowd->getAgent(agent)->state != DT_CROWDAGENT_STATE_WALKING)
            Place(agent, position);
        return agent;
    }

    // DetourCrowd looks for an agent's ground only once, when it's added, and only within 1.5 x its
    // radius up or down (45 cm for a person): an object whose origin is at its middle, not its feet,
    // or one added before the ground under it was worked out, was left off the mesh for good, and
    // never walked ("Hunter seems to do nothing", 2026-11-25). So we look ourselves, as far
    // down as it is tall, and again every frame until there is ground (Sync).
    bool NavCrowd::Place(int agent, const float3& position)
    {
        dtCrowdAgent* state = m_crowd->getEditableAgent(agent);
        if (!state)
            return false;
        const float across = std::max(m_mesh->Type().radius * 2.f, 0.5f);
        const float extents[3] = { across, std::max(m_mesh->Type().height, 1.f) + 0.5f, across };
        dtPolyRef ref = 0;
        float nearest[3];
        if (dtStatusFailed(m_crowd->getNavMeshQuery()->findNearestPoly(&position.x, extents, m_crowd->getFilter(0), &ref, nearest)) || !ref)
            return false;
        state->corridor.reset(ref, nearest);
        state->boundary.reset();
        state->partial = false;
        state->targetState = DT_CROWDAGENT_TARGET_NONE;
        dtVcopy(state->npos, nearest);
        state->state = DT_CROWDAGENT_STATE_WALKING;
        return true;
    }

    void NavCrowd::Remove(int agent)
    {
        if (!Valid(agent))
            return;
        m_crowd->removeAgent(agent);
        m_walkers[size_t(agent)] = Walker{};
    }

    void NavCrowd::SetSettings(int agent, const NavCrowdSettings& settings)
    {
        if (!Valid(agent) || m_walkers[size_t(agent)].settings == settings)
            return;
        m_walkers[size_t(agent)].settings = settings;
        const dtCrowdAgentParams params = ParamsOf(settings, m_mesh->Type());
        m_crowd->updateAgentParameters(agent, &params);
    }

    bool NavCrowd::SetDestination(int agent, const float3& to)
    {
        if (!Valid(agent))
            return false;
        Walker& walker = m_walkers[size_t(agent)];
        const dtCrowdAgent* state = m_crowd->getAgent(agent);
        if (state->state != DT_CROWDAGENT_STATE_WALKING)
        {
            // Off the mesh (no ground worked out under it yet): kept, and set off for when there is (Sync).
            walker.waiting = true;
            walker.hasDestination = true;
            walker.arrived = false;
            walker.blocked = false;
            walker.asked = to;
            return true;
        }
        // A target that has barely moved (a tenth of the way still to go, 25 cm at least): the path stands.
        if (walker.hasDestination && !walker.waiting)
        {
            const float moved = length(to - walker.asked);
            const float away = length(to - float3(state->npos[0], state->npos[1], state->npos[2]));
            if (moved < std::max(0.25f, 0.1f * away))
                return true;
        }
        const float extents[3] = { 2.f, 4.f, 2.f };
        dtPolyRef ref = 0;
        float at[3];
        if (dtStatusFailed(m_crowd->getNavMeshQuery()->findNearestPoly(&to.x, extents, m_crowd->getFilter(0), &ref, at)) || !ref)
            return false;
        if (!m_crowd->requestMoveTarget(agent, ref, at))
            return false;
        walker.hasDestination = true;
        walker.waiting = false;
        walker.arrived = false;
        walker.blocked = false;
        walker.asked = to;
        return true;
    }

    void NavCrowd::Stop(int agent)
    {
        if (!Valid(agent))
            return;
        m_crowd->resetMoveTarget(agent);
        Walker& walker = m_walkers[size_t(agent)];
        walker.waiting = false;
        walker.hasDestination = false;
        walker.arrived = false;
        walker.blocked = false;
    }

    void NavCrowd::Sync(int agent, const float3& position)
    {
        if (!Valid(agent))
            return;
        dtCrowdAgent* state = m_crowd->getEditableAgent(agent);
        if (!state)
            return;
        if (state->state == DT_CROWDAGENT_STATE_WALKING)
        {
            // Its path's start slid along the mesh to where it really stands (kept on the mesh).
            // (The query: const in DetourCrowd's own interface, though it uses it this way itself.)
            dtNavMeshQuery* query = const_cast<dtNavMeshQuery*>(m_crowd->getNavMeshQuery());
            if (state->corridor.movePosition(&position.x, query, m_crowd->getFilter(0)))
                dtVcopy(state->npos, state->corridor.getPos());
        }
        else if (Place(agent, position))
        {
            Walker& walker = m_walkers[size_t(agent)];
            if (walker.waiting || walker.hasDestination)
            {
                // On the mesh (at last, or again after its ground was built anew): off to where it was
                // asked to go (nowhere, if that can't be found).
                walker.waiting = false;
                walker.hasDestination = false;
                SetDestination(agent, walker.asked);
            }
        }
        else
            dtVcopy(state->npos, &position.x);   // (no ground under it yet: looked for again next frame)
    }

    void NavCrowd::SetObstacles(const std::vector<NavObstacle>& obstacles)
    {
        m_obstacles.clear();
        if (!m_crowd)
            return;
        const NavAgentType& type = m_mesh->Type();
        for (const NavObstacle& obstacle : obstacles)
        {
            if (int(m_obstacles.size()) >= kMaxObstacles)
                break;
            // Ground it stands in an agent's way on: low enough under its top that it isn't stepped
            // over, and not so far under its bottom that an agent walks beneath it.
            const float lowest = obstacle.min.y - type.height, highest = obstacle.max.y - type.stepHeight - 0.05f;
            if (!(highest > lowest) || !(obstacle.max.x > obstacle.min.x) || !(obstacle.max.z > obstacle.min.z))
                continue;
            const float centre[3] = { (obstacle.min.x + obstacle.max.x) * 0.5f, (lowest + highest) * 0.5f, (obstacle.min.z + obstacle.max.z) * 0.5f };
            const float extents[3] = { (obstacle.max.x - obstacle.min.x) * 0.5f + type.radius, (highest - lowest) * 0.5f,
                (obstacle.max.z - obstacle.min.z) * 0.5f + type.radius };
            dtPolyRef ref = 0;
            float nearest[3];
            if (dtStatusFailed(m_crowd->getNavMeshQuery()->findNearestPoly(centre, extents, m_crowd->getFilter(0), &ref, nearest)) || !ref)
                continue;
            if (nearest[1] < lowest || nearest[1] > highest)
                continue;
            m_obstacles.push_back(obstacle);
        }
    }

    float3 NavCrowd::Steered(int agent, const float3& velocity, float seconds)
    {
        Walker& walker = m_walkers[size_t(agent)];
        walker.sideHeld = std::max(walker.sideHeld - seconds, 0.f);
        if (walker.sideHeld <= 0.f)
            walker.side = 0;
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        if (m_obstacles.empty() || !walker.settings.avoidOthers || speed < 0.05f)
            return velocity;
        const dtCrowdAgent* state = m_crowd->getAgent(agent);
        const float px = state->npos[0], pz = state->npos[2];
        const float dx = velocity.x / speed, dz = velocity.z / speed;
        const float clear = state->params.radius + 0.15f;         // how near its middle may come to a box
        const float ahead = std::max(1.5f, speed);                // metres looked ahead: a second's walk
        // The box its way meets first (each grown by `clear`); one it is already within comes first of all.
        const NavObstacle* met = nullptr;
        float metAt = ahead;
        bool within = false;
        for (const NavObstacle& o : m_obstacles)
        {
            // (Where it's going is on or against this one, the player it's after: not gone round.)
            const float keep = clear + walker.settings.stoppingDistance;
            if (walker.asked.x > o.min.x - keep && walker.asked.x < o.max.x + keep && walker.asked.z > o.min.z - keep && walker.asked.z < o.max.z + keep)
                continue;
            const float x0 = o.min.x - clear, x1 = o.max.x + clear, z0 = o.min.z - clear, z1 = o.max.z + clear;
            if (px > x0 && px < x1 && pz > z0 && pz < z1)
            {
                met = &o;
                within = true;
                break;
            }
            // (The ray against the box, slab by slab.)
            float enter = 0.f, leave = metAt;
            const float ox[2] = { px, pz }, od[2] = { dx, dz }, lo[2] = { x0, z0 }, hi[2] = { x1, z1 };
            bool hit = true;
            for (int axis = 0; axis < 2 && hit; ++axis)
            {
                if (std::abs(od[axis]) < 1e-6f)
                    hit = ox[axis] > lo[axis] && ox[axis] < hi[axis];
                else
                {
                    float a = (lo[axis] - ox[axis]) / od[axis], b = (hi[axis] - ox[axis]) / od[axis];
                    if (a > b)
                        std::swap(a, b);
                    enter = std::max(enter, a);
                    leave = std::min(leave, b);
                    hit = enter <= leave;
                }
            }
            if (hit && enter < metAt)
            {
                metAt = enter;
                met = &o;
            }
        }
        if (!met)
            return velocity;
        walker.sideHeld = 0.75f;
        float outX, outZ;
        if (within)
        {
            // Against it (the box itself stops it): along the face it's nearest, the way it was going or
            // its side's, and a little out.
            const float x0 = met->min.x - clear, x1 = met->max.x + clear, z0 = met->min.z - clear, z1 = met->max.z + clear;
            const float toX0 = px - x0, toX1 = x1 - px, toZ0 = pz - z0, toZ1 = z1 - pz;
            const float least = std::min({ toX0, toX1, toZ0, toZ1 });
            float nx = 0.f, nz = 0.f;   // the way out
            if (least == toX0) nx = -1.f; else if (least == toX1) nx = 1.f; else if (least == toZ0) nz = -1.f; else nz = 1.f;
            const float tx = -nz, tz = nx;   // along the face (to the way out's left)
            if (walker.side == 0)
            {
                const float along = dx * tx + dz * tz;
                // (Square on: towards the nearer end of the face.)
                const float midX = (met->min.x + met->max.x) * 0.5f, midZ = (met->min.z + met->max.z) * 0.5f;
                const float off = (px - midX) * tx + (pz - midZ) * tz;
                walker.side = std::abs(along) > 0.2f ? (along > 0.f ? 1 : -1) : (off >= 0.f ? 1 : -1);
            }
            outX = tx * float(walker.side) + nx * 0.35f;
            outZ = tz * float(walker.side) + nz * 0.35f;
        }
        else
        {
            // Not there yet: for the corner on its side, of the two it sees the box between (a little
            // out from the corner, so the turn clears it).
            const float grown = clear + 0.25f;
            const float cx[4] = { met->min.x - grown, met->max.x + grown, met->max.x + grown, met->min.x - grown };
            const float cz[4] = { met->min.z - grown, met->min.z - grown, met->max.z + grown, met->max.z + grown };
            const float midX = (met->min.x + met->max.x) * 0.5f - px, midZ = (met->min.z + met->max.z) * 0.5f - pz;
            int left = 0, right = 0;
            float most = -10.f, leastAngle = 10.f;
            for (int i = 0; i < 4; ++i)
            {
                const float rx = cx[i] - px, rz = cz[i] - pz;
                const float angle = std::atan2(midX * rz - midZ * rx, midX * rx + midZ * rz);
                if (angle > most) { most = angle; left = i; }
                if (angle < leastAngle) { leastAngle = angle; right = i; }
            }
            if (walker.side == 0)
            {
                // The corner less far off its way.
                auto turn = [&](int i) {
                    const float rx = cx[i] - px, rz = cz[i] - pz;
                    return std::abs(std::atan2(dx * rz - dz * rx, dx * rx + dz * rz));
                };
                walker.side = turn(left) <= turn(right) ? 1 : -1;
            }
            const int corner = walker.side > 0 ? left : right;
            outX = cx[corner] - px;
            outZ = cz[corner] - pz;
        }
        const float length = std::sqrt(outX * outX + outZ * outZ);
        if (length < 1e-4f)
            return velocity;
        return float3(outX / length * speed, velocity.y, outZ / length * speed);
    }

    void NavCrowd::Update(float seconds)
    {
        if (!m_crowd || seconds <= 0.f)
            return;
        m_crowd->update(seconds, nullptr);
        for (int agent = 0; agent < int(m_walkers.size()); ++agent)
        {
            Walker& walker = m_walkers[size_t(agent)];
            if (!walker.used)
                continue;
            const dtCrowdAgent* walking = m_crowd->getAgent(agent);
            walker.velocity = Steered(agent, float3(walking->vel[0], walking->vel[1], walking->vel[2]), seconds);
            if (!walker.hasDestination)
                continue;
            const dtCrowdAgent* state = m_crowd->getAgent(agent);
            if (walker.waiting)
                continue;   // (off the mesh: Sync sets it off)
            if (state->targetState == DT_CROWDAGENT_TARGET_NONE)
            {
                // The crowd dropped its target (the ground there was built again): asked for again.
                walker.hasDestination = false;
                if (!SetDestination(agent, walker.asked))
                    walker.blocked = true;
                continue;
            }
            if (state->targetState == DT_CROWDAGENT_TARGET_FAILED)
            {
                walker.blocked = true;
                walker.hasDestination = false;
                m_crowd->resetMoveTarget(agent);
                continue;
            }
            if (state->targetState != DT_CROWDAGENT_TARGET_VALID)
                continue;   // (its path still being found)
            walker.blocked = state->partial;
            // There: the end of its path within the stopping distance (not a corner on the way).
            const bool lastLeg = state->ncorners > 0 && (state->cornerFlags[state->ncorners - 1] & DT_STRAIGHTPATH_END) != 0;
            // (Something standing on its destination, the player it's after: up against that is there.)
            const float reach = std::max(walker.settings.stoppingDistance, 0.05f);
            bool against = false;
            for (const NavObstacle& o : m_obstacles)
            {
                const float r = state->params.radius;
                const float* t = state->targetPos;
                if (t[0] < o.min.x - r || t[0] > o.max.x + r || t[2] < o.min.z - r || t[2] > o.max.z + r)
                    continue;
                const float gapX = std::max({ o.min.x - state->npos[0], 0.f, state->npos[0] - o.max.x });
                const float gapZ = std::max({ o.min.z - state->npos[2], 0.f, state->npos[2] - o.max.z });
                against = against || std::sqrt(gapX * gapX + gapZ * gapZ) <= reach + r;
            }
            if ((lastLeg && state->ncorners == 1 && Flat(state->npos, state->targetPos) <= reach) || against)
            {
                walker.arrived = true;
                walker.hasDestination = false;
                m_crowd->resetMoveTarget(agent);
            }
        }
    }

    NavCrowdState NavCrowd::State(int agent) const
    {
        NavCrowdState out;
        if (!Valid(agent))
            return out;
        const Walker& walker = m_walkers[size_t(agent)];
        const dtCrowdAgent* state = m_crowd->getAgent(agent);
        out.velocity = walker.velocity;
        out.hasDestination = walker.hasDestination;
        out.arrived = walker.arrived;
        out.blocked = walker.blocked;
        out.moving = length(out.velocity) > 0.05f;
        if (walker.hasDestination)
        {
            // Along the corners it has worked out, then straight to the destination from the last.
            const float* from = state->npos;
            for (int i = 0; i < state->ncorners; ++i)
            {
                out.remaining += Flat(from, &state->cornerVerts[i * 3]);
                from = &state->cornerVerts[i * 3];
            }
            if (state->targetState == DT_CROWDAGENT_TARGET_VALID)
                out.remaining += Flat(from, state->targetPos);
            else
                out.remaining = length(walker.asked - float3(state->npos[0], state->npos[1], state->npos[2]));
        }
        return out;
    }

    float3 NavCrowd::Position(int agent) const
    {
        if (!Valid(agent))
            return float3(0.f);
        const dtCrowdAgent* state = m_crowd->getAgent(agent);
        return float3(state->npos[0], state->npos[1], state->npos[2]);
    }

    void NavCrowd::Path(int agent, std::vector<float3>& corners) const
    {
        corners.clear();
        if (!Valid(agent) || !m_walkers[size_t(agent)].hasDestination)
            return;
        const dtCrowdAgent* state = m_crowd->getAgent(agent);
        corners.push_back(float3(state->npos[0], state->npos[1], state->npos[2]));
        for (int i = 0; i < state->ncorners; ++i)
            corners.push_back(float3(state->cornerVerts[i * 3], state->cornerVerts[i * 3 + 1], state->cornerVerts[i * 3 + 2]));
        if (state->targetState == DT_CROWDAGENT_TARGET_VALID && (state->ncorners == 0 || (state->cornerFlags[state->ncorners - 1] & DT_STRAIGHTPATH_END) == 0))
            corners.push_back(float3(state->targetPos[0], state->targetPos[1], state->targetPos[2]));
    }

    int NavCrowd::Count() const
    {
        return int(std::count_if(m_walkers.begin(), m_walkers.end(), [](const Walker& w) { return w.used; }));
    }
}
