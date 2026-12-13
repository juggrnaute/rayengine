// RayEngine - the scene's particle emitters as the GPU simulates them.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneParticles.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr uint32_t kPoolChunks = PARTICLE_POOL / PARTICLE_CHUNK;
        constexpr uint32_t kMostChunks = PARTICLE_MAX_PER_EMITTER / PARTICLE_CHUNK;

        float3 Unit(const float3& v, const float3& fallback)
        {
            const float length = std::sqrt(dot(v, v));
            return length > 1e-6f ? v / length : fallback;
        }

        uint32_t MixEntity(uint64_t entity)
        {
            uint64_t x = entity * 0x9E3779B97F4A7C15ull;
            x ^= x >> 29;
            return uint32_t(x ^ (x >> 32));
        }
    }

    float UniformScale(const affine3& transform)
    {
        const float x = length(transform.transformVector(float3(1.f, 0.f, 0.f)));
        const float y = length(transform.transformVector(float3(0.f, 1.f, 0.f)));
        const float z = length(transform.transformVector(float3(0.f, 0.f, 1.f)));
        const float scale = std::cbrt(x * y * z);
        return std::isfinite(scale) && scale > 1e-6f ? scale : 1.f;
    }

    std::vector<EmitterSeen> SceneEmitters(SceneWorld& world)
    {
        std::vector<EmitterSeen> found;
        world.World().each([&](flecs::entity entity, const ParticleEmitter& emitter) {
            if (!emitter.enabled || !emitter.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            EmitterSeen seen;
            seen.entity = entity.id();
            seen.settings = emitter;
            if (const WorldTransform* transform = entity.try_get<WorldTransform>())
            {
                seen.position = transform->value.m_translation;
                seen.right = Unit(transform->value.transformVector(float3(1.f, 0.f, 0.f)), float3(1.f, 0.f, 0.f));
                seen.up = Unit(transform->value.transformVector(float3(0.f, 1.f, 0.f)), float3(0.f, 1.f, 0.f));
                seen.forward = Unit(transform->value.transformVector(float3(0.f, 0.f, 1.f)), float3(0.f, 0.f, 1.f));
                // Scaled with its object: the effect the same, bigger or smaller (lengths, speeds and
                // accelerations alike, so the shape of the motion and its timing stay).
                const float scale = UniformScale(transform->value);
                seen.sizeScale = scale;
                seen.settings.radius *= scale;
                seen.settings.speed *= scale;
                seen.settings.gravity *= scale;
                seen.settings.turbulence *= scale;
            }
            found.push_back(std::move(seen));
        });
        std::sort(found.begin(), found.end(), [](const EmitterSeen& a, const EmitterSeen& b) { return a.entity < b.entity; });
        return found;
    }

    uint32_t ParticleCapacity(float rate, float lifetime, uint32_t most)
    {
        const double alive = std::ceil(double(std::max(rate, 0.f)) * double(std::max(lifetime, 0.f))) + 1.0;
        const double chunks = std::ceil(alive / PARTICLE_CHUNK);
        const double mostChunks = double(std::clamp(most / PARTICLE_CHUNK, 1u, kMostChunks));
        return uint32_t(std::clamp(chunks, 1.0, mostChunks)) * PARTICLE_CHUNK;
    }

    uint32_t EmitterCapacity(const ParticleEmitter& s, uint32_t most)
    {
        // (A burst's particles alive at once: one burst's, or as many as live through Lifetime when
        // they repeat; Rate's then counted as their share of a second more.)
        double bursts = 0.0;
        if (s.burst > 0)
            bursts = double(s.burst) * (s.burstEvery > 0.f ? std::ceil(double(std::max(s.lifetime, 0.f)) / double(s.burstEvery)) + 1.0 : 1.0);
        const double rate = double(std::max(s.rate, 0.f)) + (s.lifetime > 0.f ? bursts / double(s.lifetime) : bursts);
        return ParticleCapacity(float(rate), s.lifetime, most);
    }

    float SteadyParticleReach(float wanted, float held)
    {
        if (!(wanted > 0.f))
            return held;
        if (held > 0.f && wanted <= held && wanted > 0.6f * held)
            return held;
        return std::ceil(wanted * 1.25f / 10.f) * 10.f;
    }

    float ParticleDistanceFade(float distance, float maxDistance)
    {
        if (!(maxDistance > 0.f) || distance >= maxDistance)
            return 0.f;
        return std::clamp((maxDistance - distance) / (0.2f * maxDistance), 0.f, 1.f);
    }

    ParticleBox ParticleBounds(const shader::ParticleEmitterData& e, const float3& wind)
    {
        float3 low = e.position, high = e.position;
        const float lifetime = std::max(e.lifetime, 0.f);
        const float pull = e.drag + e.wind;
        const float sinSpread = std::sqrt(std::max(1.f - e.cosSpread * e.cosSpread, 0.f));
        constexpr int kAround = 8;
        constexpr int kSteps = 24;
        const float dt = lifetime / float(kSteps);
        // (Straight up the axis, and around the cone's edge; at the fastest and slowest; with the
        // strongest wind and with none.)
        for (int airCase = 0; airCase < 2; ++airCase)
        {
            const float3 settled = airCase == 1 && pull > 0.f ? wind * (e.wind / pull) : float3(0.f);
            for (int around = 0; around <= kAround; ++around)
            {
                float3 direction = e.axisY;
                if (around > 0)
                {
                    const float phi = 6.2831853f * float(around - 1) / float(kAround);
                    direction = e.axisX * (sinSpread * std::cos(phi)) + e.axisY * e.cosSpread + e.axisZ * (sinSpread * std::sin(phi));
                }
                for (int fast = 0; fast < 2; ++fast)
                {
                    const float speed = e.speed * (fast == 1 ? 1.f : 1.f - std::clamp(e.speedVariety, 0.f, 1.f));
                    float3 p = e.position, v = direction * speed;
                    for (int i = 0; i < kSteps; ++i)
                    {
                        v.y -= 9.81f * e.gravity * dt;
                        if (pull > 0.f)
                            v = settled + (v - settled) * std::exp(-pull * dt);
                        p += v * dt;
                        low = min(low, p);
                        high = max(high, p);
                    }
                }
            }
        }
        // (The ball they're born in, the puffs' own size, and Turbulence's wandering: its push changes
        // direction as they move, so they wander a quarter of the way it could take them at most, and
        // drag or wind holds its speed to turbulence / pull.)
        float wander = 0.25f * e.turbulence * lifetime * lifetime;
        if (pull > 0.f)
            wander = std::min(wander, 0.5f * e.turbulence / pull * lifetime);
        const float margin = e.radius + kParticleBoundsMargin * std::max(ParticleSizeScale(e), 1.f) + std::min(wander, 10.f);
        return { low - float3(margin), high + float3(margin) };
    }

    float3 StrongestWind(const float3& direction, float strength, float gustStrength, float turbulence)
    {
        return direction * (std::max(strength + gustStrength, 0.f) * (1.f + 0.5f * std::clamp(turbulence, 0.f, 1.f)));
    }

    uint64_t SmokeVolumeBytes()
    {
        const uint64_t n = FOG_SMOKE_CELLS;
        return n * n * n * (16 + 8);   // (four 32-bit sums and four 16-bit values a cell)
    }

    SmokeVolume SmokeVolumeFor(const std::vector<ParticleBox>& boxes, const float3& camera, float most, uint32_t cells)
    {
        SmokeVolume volume;
        if (cells == 0)
            return volume;
        float3 low(1e30f), high(-1e30f);
        for (const ParticleBox& box : boxes)
        {
            low = min(low, box.low);
            high = max(high, box.high);
        }
        if (!(high.x >= low.x))
            return volume;
        low = max(low, camera - float3(most));
        high = min(high, camera + float3(most));
        if (!(high.x >= low.x) || !(high.y >= low.y) || !(high.z >= low.z))
            return volume;
        const float3 size = high - low;
        const float3 middle = (low + high) * 0.5f;
        volume.cells = cells;
        // (The smallest cell grows as the detail falls: Low's is twice High's, so a small plume costs
        // less to fill too.)
        const float smallest = kSmokeSmallestCell * float(FOG_SMOKE_CELLS) / float(cells);
        for (int axis = 0; axis < 3; ++axis)
        {
            const float cell = std::max(std::ceil(size[axis] / float(cells) / kSmokeCellStep) * kSmokeCellStep, smallest);
            volume.cell[axis] = cell;
            volume.origin[axis] = std::floor((middle[axis] - 0.5f * float(cells) * cell) / cell) * cell;
        }
        return volume;
    }

    ParticleBook::ParticleBook() : m_used(kPoolChunks, false) {}

    bool ParticleBook::Allocate(uint32_t chunks, uint32_t& first)
    {
        // First fit: the pool is small (4,096 chunks) and emitters few.
        uint32_t run = 0;
        for (uint32_t c = 0; c < kPoolChunks; ++c)
        {
            run = m_used[c] ? 0 : run + 1;
            if (run == chunks)
            {
                first = c + 1 - chunks;
                for (uint32_t i = first; i <= c; ++i)
                    m_used[i] = true;
                return true;
            }
        }
        return false;
    }

    void ParticleBook::Release(const Held& held)
    {
        for (uint32_t i = held.firstChunk; i < held.firstChunk + held.chunks && i < kPoolChunks; ++i)
            m_used[i] = false;
    }

    void ParticleBook::Clear()
    {
        m_held.clear();
        m_started.clear();
        std::fill(m_used.begin(), m_used.end(), false);
    }

    size_t ParticleBook::ChunksUsed() const
    {
        return size_t(std::count(m_used.begin(), m_used.end(), true));
    }

    ParticlePlan ParticleBook::Update(const std::vector<EmitterSeen>& seen, const float3& camera, float dt)
    {
        ParticlePlan plan;
        dt = std::isfinite(dt) ? std::max(dt, 0.f) : 0.f;
        // Let go of what isn't wanted any more first, so its chunks can be used this frame.
        std::unordered_map<uint64_t, const EmitterSeen*> wanted;
        for (const EmitterSeen& emitter : seen)
        {
            const float3 d = emitter.position - camera;
            if (std::sqrt(dot(d, d)) < emitter.settings.maxDistance)
                wanted[emitter.entity] = &emitter;
        }
        // (Gone from the scene or switched off: its burst at start comes again when it's back.)
        for (auto it = m_started.begin(); it != m_started.end();)
        {
            bool present = false;
            for (const EmitterSeen& emitter : seen)
                present = present || emitter.entity == *it;
            it = present ? std::next(it) : m_started.erase(it);
        }
        for (auto it = m_held.begin(); it != m_held.end();)
        {
            const auto found = wanted.find(it->first);
            const bool keep = found != wanted.end()
                && it->second.chunks * PARTICLE_CHUNK == EmitterCapacity(found->second->settings, found->second->most);
            if (keep)
                ++it;
            else
            {
                Release(it->second);
                it = m_held.erase(it);
            }
        }

        for (const EmitterSeen& emitter : seen)
        {
            if (!wanted.count(emitter.entity))
                continue;
            if (plan.emitters.size() >= 0xFFFF)
            {
                ++plan.leftOut;
                continue;
            }
            const ParticleEmitter& s = emitter.settings;
            const uint32_t capacity = EmitterCapacity(s, emitter.most);
            auto it = m_held.find(emitter.entity);
            if (it == m_held.end())
            {
                Held held;
                if (!Allocate(capacity / PARTICLE_CHUNK, held.firstChunk))
                {
                    ++plan.leftOut;
                    continue;
                }
                held.chunks = capacity / PARTICLE_CHUNK;
                held.lastPosition = emitter.position;
                it = m_held.emplace(emitter.entity, held).first;
            }
            Held& held = it->second;

            // Born this frame: every whole number the running count passes, k in (before, after];
            // spawn k lives in slot k mod capacity.
            // (Stopped by game code, P5: no more at Rate or in its own bursts; a burst asked for still is.)
            const double rate = s.emitting ? std::max(double(s.rate), 0.0) : 0.0;
            const double before = held.spawned;
            const double after = before + rate * double(dt);
            const uint64_t last = uint64_t(std::floor(after));
            uint64_t count = last - uint64_t(std::floor(before));
            // Bursts (P5): Burst at once when it starts (its first frame), and again every Burst Every
            // seconds (one a frame at most), before Rate's newborns.
            uint64_t burst = 0;
            float burstAge = 0.f;
            if (s.burst > 0 && s.emitting)
            {
                if (held.fresh)
                {
                    // (Off: only later ones, and game code's. Once only while it stays on and in the
                    // scene: not again when the camera comes back within Max Distance.)
                    burst = s.burstAtStart && m_started.insert(emitter.entity).second ? s.burst : 0u;
                    held.sinceBurst = 0.0;
                }
                else if (s.burstEvery > 0.f && dt > 0.f)
                {
                    held.sinceBurst += double(dt);
                    if (held.sinceBurst >= double(s.burstEvery))
                    {
                        held.sinceBurst = std::fmod(held.sinceBurst, double(s.burstEvery));
                        burst = s.burst;
                        burstAge = float(held.sinceBurst);
                    }
                }
            }
            // Game code's burst now (P5): its count (or the emitter's Burst), added to any of its own.
            if (s.pendingBurst != 0)
                burst += s.pendingBurst > 0 ? uint64_t(s.pendingBurst) : uint64_t(s.burst);
            burst = std::min<uint64_t>(burst, capacity);
            count = std::min<uint64_t>(count, capacity - burst);
            // (The burst's spawn numbers first, from where Rate's would have started, then Rate's.)
            const uint64_t firstBorn = last + 1 - count;
            const uint64_t firstSlot = firstBorn % capacity;
            // (Kept small: only its fraction and its place among the slots matter; the seeds count on in
            // `born`, so a slot's next particle isn't its last one's twin.) A burst moves Rate's turn on.
            held.spawned = after + double(burst) - double((last + burst) - (last + burst) % capacity);

            const float3 d = emitter.position - camera;
            shader::ParticleEmitterData data;
            std::memset(static_cast<void*>(&data), 0, sizeof(data));
            data.position = emitter.position;
            data.previousPosition = held.lastPosition;
            data.first = held.firstChunk * PARTICLE_CHUNK;
            data.capacity = capacity;
            data.axisX = emitter.right;
            data.axisY = emitter.up;
            data.axisZ = emitter.forward;
            data.spawnSlot = uint32_t(firstSlot);
            data.spawnCount = uint32_t(count + burst);
            data.burstCount = uint32_t(burst);
            data.burstAge = burstAge;
            data.seed = MixEntity(emitter.entity) + held.born;   // (each newborn its own: seed + its turn)
            held.born += uint32_t(count + burst);
            data.spawnInterval = rate > 0.0 ? float(1.0 / rate) : 0.f;
            data.newestAge = count > 0 && rate > 0.0 ? float((after - double(last)) / rate) : 0.f;
            data.lifetime = std::max(s.lifetime, 0.001f);
            data.lifetimeVariety = std::clamp(s.lifetimeVariety, 0.f, 1.f);
            data.speed = std::max(s.speed, 0.f);
            data.speedVariety = std::clamp(s.speedVariety, 0.f, 1.f);
            data.cosSpread = std::cos(std::clamp(s.spread, 0.f, 180.f) * 3.14159265f / 180.f);
            data.radius = std::max(s.radius, 0.f);
            data.gravity = s.gravity;
            data.drag = std::max(s.drag, 0.f);
            data.wind = std::max(s.wind, 0.f);
            data.turbulence = std::max(s.turbulence, 0.f);
            data.follow = std::clamp(s.moveWithEmitter, 0.f, 1.f);
            SetParticleSizeScale(data, emitter.sizeScale);
            data.fade = ParticleDistanceFade(std::sqrt(dot(d, d)), s.maxDistance);
            data.block = uint32_t(plan.emitters.size());
            data.fresh = held.fresh ? 1u : 0u;
            data.shader = 0;
            held.fresh = false;
            held.lastPosition = emitter.position;

            const uint32_t index = uint32_t(plan.emitters.size());
            for (uint32_t c = 0; c < held.chunks; ++c)
                plan.chunks.push_back((index << 16) | (held.firstChunk + c));
            plan.emitters.push_back(data);
            plan.entities.push_back(emitter.entity);
        }
        return plan;
    }
}
