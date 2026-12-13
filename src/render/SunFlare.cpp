// RayEngine - the sun's lens flare (render/SunFlare.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/SunFlare.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    bool SunScreenPosition(const float3& toSun, const float3& forward, const float3& up, float verticalFovDegrees, float aspect, float2& uv)
    {
        const float3 f = normalize(forward);
        const float3 r = normalize(cross(f, up));
        const float3 u = cross(r, f);
        const float ahead = dot(toSun, f);
        if (ahead <= 1e-4f)
            return false;
        const float tanHalf = std::tan(radians(verticalFovDegrees) * 0.5f);
        const float x = dot(toSun, r) / (ahead * tanHalf * aspect);
        const float y = dot(toSun, u) / (ahead * tanHalf);
        uv = float2(x * 0.5f + 0.5f, 0.5f - y * 0.5f);
        return true;
    }

    float SunFlareEdgeFade(const float2& uv)
    {
        const float outside = std::max({ -uv.x, uv.x - 1.f, -uv.y, uv.y - 1.f, 0.f });
        return std::clamp(1.f - outside / 0.1f, 0.f, 1.f);
    }
}
