// RayEngine - tests: the size of the shaders' bindless table (render/BindlessTable.h, 2026-12-19).

#include <doctest/doctest.h>
#include "render/BindlessTable.h"

using namespace ray;

TEST_CASE("Bindless table: room for two big scenes at once on Vulkan, where it can't grow")
{
    // Two 1 km Terrains, as a scene switch holds them, measured: what 1,024 places had no room for.
    CHECK_FALSE(BindlessTableOverflows(true, 1075));
    // Two scenes of 5,000 meshes (two places each) and 2,000 textures.
    CHECK_FALSE(BindlessTableOverflows(true, 2 * (2 * 5000 + 2000)));
    CHECK_FALSE(BindlessTableOverflows(true, kBindlessCapacity));
    CHECK(BindlessTableOverflows(true, kBindlessCapacity + 1));
    // The least Vulkan promises of each kind (its update-after-bind limits), textures bound twice (2D and 3D).
    CHECK(2 * kBindlessCapacity <= 500000u);
}

TEST_CASE("Bindless table: DirectX 12's grows, so it never overflows")
{
    CHECK_FALSE(BindlessTableOverflows(false, kBindlessCapacity + 1));
}
