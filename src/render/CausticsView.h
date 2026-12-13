// RayEngine - whether the caustics' map is in view (water realism R6, render/CausticsPass): when none
// of it is, the map isn't made that frame. No GPU: tested on its own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Caustics.h"

#include <donut/core/math/math.h>
#include <algorithm>
#include <cmath>

namespace ray
{
    // Whether any of the map at `origin` (its square, from CAUSTIC_DEEP under `waterLevel` to just
    // over it) is in the view from `eye` (2026-11-10: "pretty damn expensive, up to 0.50ms
    // for something you cant even see half the time"). Not in it: the map isn't made this frame (kept
    // as it was; made again once it's in view).
    inline bool CausticsInView(const donut::math::float2& origin, float waterLevel, const donut::math::float3& eye, const donut::math::float3& forward,
        const donut::math::float3& up, float verticalFovDegrees, float aspect)
    {
        using namespace donut::math;
        // The map's box: its square, from the deepest bottom it shows up to a little over the water
        // (the waves' crests; the light goes down from there).
        const float3 lo(origin.x, waterLevel - CAUSTIC_DEEP, origin.y);
        const float3 hi(origin.x + CAUSTIC_AREA, waterLevel + 2.f, origin.y + CAUSTIC_AREA);
        const float3 f = normalize(forward);
        const float3 r = normalize(cross(up, f));
        const float3 u = cross(f, r);
        const float tanY = std::tan(0.5f * verticalFovDegrees * 3.14159265f / 180.f), tanX = tanY * std::max(aspect, 1e-3f);
        // The view's sides, as inward normals (through the eye: the side along f + s tan a, s = 1 or -1,
        // has the normal tan f - s a), and in front of it.
        const float3 planes[5] = { f * tanX - r, f * tanX + r, f * tanY - u, f * tanY + u, f };
        for (const float3& n : planes)
        {
            bool anyInside = false;
            for (int i = 0; i < 8 && !anyInside; ++i)
            {
                const float3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
                anyInside = dot(corner - eye, n) >= 0.f;
            }
            if (!anyInside)
                return false;   // (all of it outside one side: none of it seen)
        }
        return true;
    }

}
