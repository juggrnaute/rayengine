// RayEngine - wet ground (decision 0015, water plan R4b): how the engine changes a solid surface's
// material where the water has wetted it (the swash's wetness, surface/Ocean.hlsli's OceanWetness),
// after the surface's own shader: water fills the gaps between the grains, so less light scatters
// back out (the surface darkens, Lekner and Dorf 1988: wet sand reflects about half as much), and
// while a film of water still lies on it, it is smooth and shiny as water is. Shared by the C++
// side (the tests) and the shaders (SceneAccess.hlsli's GetSurfaceHitWithShader).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_WET_H
#define RAY_WET_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define WET_INLINE inline
inline float WetSaturate(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
#else
#define WET_INLINE
#define WetSaturate saturate
#endif

#define WET_DARKEN 0.45f           // the share of its diffuse colour soaked ground loses
#define WET_FILM_ROUGHNESS 0.08f   // how rough a film of water on the ground is (smooth: a sheen)
#define WET_FILM_START 0.9f        // wetness above which a film still lies on it (the first two seconds of drying)

// The ground's diffuse colour, `wetness` wet (0 dry to 1 soaked).
WET_INLINE float3 WetAlbedo(float3 albedo, float wetness)
{
    return albedo * (1.0f - WET_DARKEN * WetSaturate(wetness));
}

// How much of a film of water lies on the ground at `wetness`: 0 once the sand has drunk it.
WET_INLINE float WetFilm(float wetness)
{
    return WetSaturate((wetness - WET_FILM_START) / (1.0f - WET_FILM_START));
}

// The ground's roughness under that film: no rougher than the film's while it lies there.
WET_INLINE float WetRoughness(float roughness, float wetness)
{
    const float film = WetFilm(wetness);
    const float smooth = roughness < WET_FILM_ROUGHNESS ? roughness : WET_FILM_ROUGHNESS;
    return roughness + (smooth - roughness) * film;
}

#undef WET_INLINE
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef WetSaturate
#endif

#endif // RAY_WET_H
