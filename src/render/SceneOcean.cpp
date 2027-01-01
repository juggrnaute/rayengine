// RayEngine - the scene's simulated ocean.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneOcean.h"
#include "render/Zeroed.h"

#include "assets/MaterialAsset.h"
#include "scene/Components.h"
#include "water/OceanSpectrum.h"

#include <algorithm>
#include <cmath>
#include <map>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kPi = 3.14159265f;
        // (The spectrum's shape: water/OceanSpectrum.h, shared with the GPU.)
        constexpr float kSwellGamma = OCEAN_SWELL_GAMMA;
        constexpr float kWindGamma = OCEAN_WIND_GAMMA;
        constexpr float kSwellSpread = OCEAN_SWELL_SPREAD;
        constexpr float kWindSpread = OCEAN_WIND_SPREAD;

        float Number(const ShaderHeader& header, const MaterialValues& values, const char* name, float fallback)
        {
            const ShaderProperty* property = header.Find(name);
            if (!property || (property->type != ShaderPropertyType::Float && property->type != ShaderPropertyType::Toggle))
                return fallback;
            return ValueOf(values, *property).number.x;
        }

        // The spreading's normaliser: one over the integral of cos^(2s)(angle / 2) round the circle.
        float SpreadNormaliser(float s)
        {
            static std::map<float, float> cache;
            if (const auto found = cache.find(s); found != cache.end())
                return found->second;
            constexpr int kSteps = 2048;
            double sum = 0.0;
            for (int i = 0; i < kSteps; ++i)
            {
                const float angle = -kPi + (float(i) + 0.5f) * (2.f * kPi / kSteps);
                sum += shader::OceanSpreadShape(angle, s);
            }
            const float normaliser = float(1.0 / (sum * (2.0 * kPi / kSteps)));
            cache[s] = normaliser;
            return normaliser;
        }

        float SwellPeak(const OceanSettings& s)
        {
            return shader::OceanFrequency(2.f * kPi / std::max(s.swellLength, 1.f));
        }

        // The swell's strength: so that its significant height (4 x sqrt(variance)) is Swell Height.
        float SwellAlpha(const OceanSettings& s)
        {
            if (!(s.swellHeight > 0.f))
                return 0.f;
            const float peak = SwellPeak(s);
            double m0 = 0.0;
            constexpr int kSteps = 4096;
            const float top = peak * 8.f;
            for (int i = 0; i < kSteps; ++i)
            {
                const float omega = (float(i) + 0.5f) * (top / kSteps);
                m0 += shader::OceanJonswap(omega, peak, 1.f, kSwellGamma) * (top / kSteps);
            }
            const float target = s.swellHeight / 4.f;
            return m0 > 0.0 ? float(target * target / m0) : 0.f;
        }

    }

    OceanSettings OceanSettingsFrom(const ShaderHeader& header, const MaterialValues& values, const shader::EngineBlock& wind)
    {
        OceanSettings s;
        s.enabled = header.simulated;
        s.swellHeight = std::max(Number(header, values, "SwellHeight", s.swellHeight), 0.f);
        s.swellLength = std::max(Number(header, values, "SwellLength", s.swellLength), 1.f);
        s.swellDirection = Number(header, values, "SwellDirection", s.swellDirection);
        s.fetch = std::max(Number(header, values, "Fetch", s.fetch), 0.1f);
        s.choppiness = std::clamp(Number(header, values, "Choppiness", s.choppiness), 0.f, 1.5f);
        s.whitecaps = std::clamp(Number(header, values, "Whitecaps", s.whitecaps), 0.f, 1.f);
        s.foamLifetime = std::clamp(Number(header, values, "FoamLifetime", s.foamLifetime), 0.5f, 30.f);
        s.shoreWaves = Number(header, values, "ShoreWaves", 1.f) != 0.f;
        s.surf = Number(header, values, "Surf", 1.f) != 0.f;
        s.caustics = Number(header, values, "Caustics", 1.f) != 0.f;
        s.wakes = Number(header, values, "Wakes", 1.f) != 0.f;
        s.wakeFoam = std::clamp(Number(header, values, "WakeFoam", s.wakeFoam), 0.f, 2.f);
        s.sprayAmount = std::clamp(Number(header, values, "SprayAmount", s.sprayAmount), 0.f, 4.f);
        s.waveDetail = std::clamp(Number(header, values, "WaveDetail", s.waveDetail), 0.f, 1.f);
        s.glints = Number(header, values, "Glints", 1.f) != 0.f;
        s.wetSand = Number(header, values, "WetSand", 1.f) != 0.f;
        const bool sceneWind = Number(header, values, "SceneWind", 1.f) != 0.f;
        if (sceneWind)
        {
            s.windSpeed = 1.5f * std::max(wind.windStrength, 0.f);
            s.windDirection = wind.windDirection.x == 0.f && wind.windDirection.z == 0.f
                ? 0.f
                : std::atan2(wind.windDirection.x, wind.windDirection.z) * 180.f / kPi;
        }
        else
        {
            s.windSpeed = std::max(Number(header, values, "WindSpeed", s.windSpeed), 0.f);
            s.windDirection = Number(header, values, "WindDirection", s.windDirection);
        }
        return s;
    }

    OceanSettings SceneOcean(SceneWorld& world, const SurfaceShaderLibrary& library, const shader::EngineBlock& wind, size_t* count)
    {
        flecs::entity_t chosen = 0;
        OceanSettings result;
        size_t on = 0;
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (!water.enabled || !water.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            const int index = library.IndexOf(water.shader.IsNull() ? kWaterSimpleShader : water.shader);
            if (index < 0 || !library.Shaders()[size_t(index)].header.simulated)
                return;
            ++on;
            if (chosen != 0 && entity.id() > chosen)
                return;
            chosen = entity.id();
            MaterialValues values;
            std::string error;
            if (water.settings.isObject())
                ReadMaterialValues(water.settings, values, error);   // (what can't be read: the shader's defaults)
            result = OceanSettingsFrom(library.Shaders()[size_t(index)].header, values, wind);
            if (const WorldTransform* placed = entity.try_get<WorldTransform>())
                result.waterLevel = placed->value.m_translation.y;
        });
        if (count)
            *count = on;
        return result;
    }

    float OceanFrequencySpectrum(const OceanSettings& s, float omega)
    {
        float energy = 0.f;
        if (s.swellHeight > 0.f)
            energy += shader::OceanJonswap(omega, SwellPeak(s), SwellAlpha(s), kSwellGamma);
        if (s.windSpeed > 0.5f)
        {
            const float fetch = s.fetch * 1000.f;
            energy += shader::OceanJonswap(omega, shader::OceanWindPeak(s.windSpeed, fetch), shader::OceanWindAlpha(s.windSpeed, fetch), kWindGamma);
        }
        return energy;
    }

    shader::OceanSpectrumParameters OceanSpectrumFrom(const OceanSettings& s, int cascade, uint32_t seed)
    {
        shader::OceanSpectrumParameters p = Zeroed<shader::OceanSpectrumParameters>();
        const float fetch = s.fetch * 1000.f;
        p.swellPeak = SwellPeak(s);
        p.swellAlpha = SwellAlpha(s);
        p.swellAngle = s.swellDirection * kPi / 180.f;
        p.swellNorm = SpreadNormaliser(kSwellSpread);
        const bool wind = s.windSpeed > 0.5f;
        p.windPeak = shader::OceanWindPeak(s.windSpeed, fetch);
        p.windAlpha = wind ? shader::OceanWindAlpha(s.windSpeed, fetch) : 0.f;
        p.windAngle = s.windDirection * kPi / 180.f;
        p.windNorm = SpreadNormaliser(kWindSpread);
        p.cascade = uint32_t(cascade);
        p.seed = seed;
        p.measuredSlopes = shader::OceanMeasuredSlopes(s.windSpeed > 0.5f ? s.windSpeed : 0.f) + OceanSwellSlopes(s);
        p.waveDetail = std::clamp(s.waveDetail, 0.f, 1.f);
        p.glints = s.glints ? 1.f : 0.f;
        const float3 capillary = OceanCapillarySlopes(s);
        p.capillaryXX = capillary.x;
        p.capillaryZZ = capillary.y;
        p.capillaryXZ = capillary.z;
        return p;
    }

    float OceanSwellSlopes(const OceanSettings& s)
    {
        // The swell's spectrum, as the starting waves take it, its slopes summed (k^2 times its energy;
        // deep water: k = omega^2 / g) up to the finest cascade's shortest wave (k 100 radians a metre).
        const float alpha = SwellAlpha(s);
        if (!(alpha > 0.f))
            return 0.f;
        const float peak = SwellPeak(s);
        const double top = std::sqrt(double(OCEAN_GRAVITY) * 100.0);
        constexpr int kSteps = 4096;
        double total = 0.0;
        for (int i = 0; i < kSteps; ++i)
        {
            const double omega = (i + 0.5) * top / kSteps;
            const double k = omega * omega / OCEAN_GRAVITY;
            total += k * k * shader::OceanJonswap(float(omega), peak, alpha, kSwellGamma) * (top / kSteps);
        }
        return float(total);
    }

    float3 OceanCapillarySlopes(const OceanSettings& s)
    {
        // Elfouhaily et al.'s short waves ("A unified directional spectrum for long and short
        // wind-driven waves", 1997): their curvature spectrum B(k), from the wind's friction velocity
        // (neutral drag 1.2e-3), over 1 / k, from the finest cascade's shortest wave (k 100 radians a
        // metre) to where surface tension damps them away. None in calm air.
        const float wind = s.windSpeed > 0.5f ? s.windSpeed : 0.f;
        const double friction = std::sqrt(1.2e-3) * wind;
        constexpr double kGravity = OCEAN_GRAVITY, kPeak = 370.0, kSpeed = 0.23;   // (the capillary peak: 1.7 cm, 0.23 m/s)
        if (!(friction > 0.0))
            return float3(0.f);
        double alpha = friction < kSpeed ? 0.01 * (1.0 + std::log(friction / kSpeed)) : 0.01 * (1.0 + 3.0 * std::log(friction / kSpeed));
        alpha = std::max(alpha, 0.0);
        constexpr int kSteps = 512;
        constexpr double k1 = 100.0, k2 = 6000.0;
        double total = 0.0;
        for (int i = 0; i < kSteps; ++i)
        {
            const double k = k1 * std::pow(k2 / k1, (i + 0.5) / kSteps);
            const double dk = k * std::log(k2 / k1) / kSteps;
            const double speed = std::sqrt(kGravity / k * (1.0 + (k / kPeak) * (k / kPeak)));
            const double curvature = 0.5 * alpha * (kSpeed / speed) * std::exp(-0.25 * (k / kPeak - 1.0) * (k / kPeak - 1.0));
            total += curvature / k * dk;
        }
        // A little more along the wind than across it (as Cox and Munk found), turned to its way.
        const float along = float(total) * 0.55f, across = float(total) * 0.45f;
        const float angle = s.windDirection * kPi / 180.f;
        const float sx = std::sin(angle), cz = std::cos(angle);
        return float3(along * sx * sx + across * cz * cz, along * cz * cz + across * sx * sx, (along - across) * sx * cz);
    }

    std::vector<float4> OceanStartingWaves(const OceanSettings& s, int cascade, uint32_t seed)
    {
        const shader::OceanSpectrumParameters p = OceanSpectrumFrom(s, cascade, seed);
        std::vector<float4> waves(size_t(OCEAN_N) * OCEAN_N, float4(0.f));
        for (int m = 0; m < OCEAN_N; ++m)
            for (int x = 0; x < OCEAN_N; ++x)
                waves[size_t(m) * OCEAN_N + x] = shader::OceanStartingWave(x, m, p);
        return waves;
    }

    std::array<float3, OCEAN_LOG2_N + 1> OceanUnseenSlopeTable(const OceanSettings& s, int cascade, uint32_t seed)
    {
        const shader::OceanSpectrumParameters p = OceanSpectrumFrom(s, cascade, seed);
        std::array<double, 3 * (OCEAN_LOG2_N + 1)> bins = {};
        for (int m = 0; m < OCEAN_N; ++m)
            for (int x = 0; x < OCEAN_N; ++x)
            {
                const uint32_t level = shader::OceanLostLevel(x, m);
                if (level > uint32_t(OCEAN_LOG2_N))
                    continue;
                const float3 c = shader::OceanCellSlopeCovariance(x, m, p);
                for (int i = 0; i < 3; ++i)
                    bins[size_t(level) * 3 + size_t(i)] += double(c[i]);
            }
        std::array<float3, OCEAN_LOG2_N + 1> table = {};
        double sum[3] = {};
        if (cascade == OCEAN_CASCADES - 1)   // (the capillary ripples: lost from the full-size level on)
        {
            sum[0] = p.capillaryXX;
            sum[1] = p.capillaryZZ;
            sum[2] = p.capillaryXZ;
        }
        for (int level = 0; level <= OCEAN_LOG2_N; ++level)
        {
            for (int i = 0; i < 3; ++i)
                sum[i] += bins[size_t(level) * 3 + size_t(i)];
            table[size_t(level)] = float3(float(sum[0]), float(sum[1]), float(sum[2]));
        }
        return table;
    }

    uint32_t SceneUnderwaterBounces(SceneWorld& world)
    {
        uint32_t lowest = 0;
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (!water.enabled || !water.present || water.underwaterBounces == 0 || !world.InCurrentStage(entity)
                || !SceneWorld::ActiveInHierarchy(entity))
                return;
            lowest = lowest == 0 ? water.underwaterBounces : std::min(lowest, water.underwaterBounces);
        });
        return lowest;
    }

    bool OceanChangeIsContinuous(const OceanSettings& before, const OceanSettings& after)
    {
        OceanSettings same = after;
        same.windSpeed = before.windSpeed;
        same.windDirection = before.windDirection;
        if (!(same == before))
            return false;
        float turn = std::fabs(after.windDirection - before.windDirection);
        turn = std::fmod(turn, 360.f);
        turn = std::min(turn, 360.f - turn);
        return std::fabs(after.windSpeed - before.windSpeed) <= 0.5f && turn <= 5.f;
    }

    float OceanGlitterScale(const OceanSettings& s)
    {
        double total = 0.0;
        for (int c = 0; c < OCEAN_CASCADES; ++c)
        {
            const float3 all = OceanUnseenSlopeTable(s, c)[OCEAN_LOG2_N];
            total += double(all.x) + double(all.y);
        }
        const double measured = OceanSpectrumFrom(s, 0).measuredSlopes;
        return total > measured && measured > 0.0 ? float(measured / total) : 1.f;
    }

    std::vector<shader::RippleBody> WakeBodies(const std::vector<WakeBox>& boxes, float level, float reach, const float2& centre, float dt,
        std::unordered_map<uint64_t, float2>& last)
    {
        struct Found
        {
            shader::RippleBody body;
            float away;
        };
        std::vector<Found> found;
        std::unordered_map<uint64_t, float2> now;
        for (const WakeBox& box : boxes)
        {
            // In the water's surface: its bottom under it, its top not far under it.
            if (!(box.min.y < level + reach) || !(box.max.y > level - reach))
                continue;
            const float2 middle((box.min.x + box.max.x) * 0.5f, (box.min.z + box.max.z) * 0.5f);
            now[box.object] = middle;
            float2 velocity(0.f, 0.f);
            if (const auto before = last.find(box.object); before != last.end() && dt > 0.f)
            {
                const float2 moved = middle - before->second;
                if (length(moved) < 2.f)   // (further in a frame: it was put there, not moved)
                    velocity = moved / dt;
            }
            shader::RippleBody body = Zeroed<shader::RippleBody>();
            // (At least 20 cm across: something thinner is between the cells.)
            const float halfX = std::max((box.max.x - box.min.x) * 0.5f, 0.1f), halfZ = std::max((box.max.z - box.min.z) * 0.5f, 0.1f);
            body.minX = middle.x - halfX;
            body.maxX = middle.x + halfX;
            body.minZ = middle.y - halfZ;
            body.maxZ = middle.y + halfZ;
            body.velocityX = velocity.x;
            body.velocityZ = velocity.y;
            // How far it reaches into the water: all of its push from half a metre in.
            body.push = std::clamp((level + reach - box.min.y) / 0.5f, 0.f, 1.f);
            found.push_back({ body, length(middle - centre) });
        }
        last = std::move(now);
        std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.away < b.away; });
        std::vector<shader::RippleBody> out;
        for (size_t i = 0; i < found.size() && i < size_t(RIPPLE_MAX_BODIES); ++i)
            out.push_back(found[i].body);
        return out;
    }

    float2 WakeOriginFor(const float3& camera)
    {
        const float step = RIPPLE_CELL * float(RIPPLE_MOVE);
        return float2(std::floor((camera.x - 0.5f * RIPPLE_AREA) / step) * step, std::floor((camera.z - 0.5f * RIPPLE_AREA) / step) * step);
    }

    int WakeStepsFor(float dt, float& each)
    {
        each = 0.f;
        if (!(dt > 0.f))
            return 0;
        const int steps = std::clamp(int(std::ceil(dt / RIPPLE_STEP - 1e-4f)), 1, kWakeMostSteps);
        each = std::min(dt / float(steps), RIPPLE_STEP);
        return steps;
    }
}
