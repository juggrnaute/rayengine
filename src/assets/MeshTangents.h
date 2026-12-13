// RayEngine - tangents for normal maps (material fundamentals, the demo scene's step 1): the
// direction of +U along each surface, and which way +V goes, computed with MikkTSpace, as
// Blender, Substance, Unity and Unreal compute them, so a baked normal map looks as it did where
// it was made. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

namespace ray
{
    // Fills mesh.tangents (one per vertex: xyz along +U, w = +1 or -1, the bitangent being
    // w x cross(normal, tangent), towards the image's top as OpenGL-style normal maps expect).
    // MikkTSpace may give one vertex different tangents on different triangles (a UV seam, a
    // mirrored half): such vertices are split, so positions, normals and UVs can grow, and the
    // indices change; parts keep their ranges. No UVs: no tangents (normal maps then do nothing).
    void ComputeTangents(MeshData& mesh);
}
