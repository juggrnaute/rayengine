// RayEngine - the meshes the scene can draw, as plain data for the GPU scene builder.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <vector>

namespace ray
{
    struct MeshRecord
    {
        uint32_t firstGeometryIndex = 0;   // in the geometry buffer; a mesh's geometries are consecutive
        uint32_t geometryCount = 0;
        bool rayTraced = false;            // has a BLAS (skinned and curve meshes don't, for now)
        void* blas = nullptr;              // nvrhi::rt::IAccelStruct*, opaque here so this stays GPU-free
    };

    using MeshTable = std::vector<MeshRecord>;
}
