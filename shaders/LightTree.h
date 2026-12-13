// RayEngine - a tree over the light list, for picking lights by where they are as well as how
// bright. Shared by
// the C++ side (and its tests) and the shaders.
//
// Sources: the idea of a tree over the lights walked from each shading
// point, each branch taken in proportion to what its lights would give there, is Conty Estevez and
// Kulla, "Importance Sampling of Many Lights with Adaptive Tree Splitting" (2018). This is a
// simplified form of our own: no orientation cones and no splitting; a branch's weight is its power,
// by the most the surface's cosine could be, over its squared distance (LightTreeImportance says
// exactly what, and why). The random numbers
// are the PCG hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020, after O'Neill's
// PCG, 2014).
//
// The shape: a full binary tree laid out as a heap. Node 1 is the root, node n's branches are
// 2n and 2n + 1, and the last level's `leafCount` nodes (a power of two) are one light each, in
// "slot" order: a table gives each slot's light, so lights near each other can sit side by side
// whatever their numbers in the list. A node holds the box around its lights and their power.
// Nothing points anywhere, so the GPU can rebuild it from the light list every frame the lights move
// (lighting/LightTreeBuild.hlsl): leaves from the lights, then each level from the one below.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHT_TREE_H
#define RAY_LIGHT_TREE_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define LIGHT_TREE_INLINE inline
#define LIGHT_TREE_NODES const LightTreeNode*
#define LIGHT_TREE_RNG uint&
#else
#define LIGHT_TREE_INLINE
#define LIGHT_TREE_NODES StructuredBuffer<LightTreeNode>
#define LIGHT_TREE_RNG inout uint
#endif

// How light picking is done (LightingConstants.lightPicking's low byte; View > Debug > Measurements).
#define LIGHT_PICKING_POWER 1u   // each candidate straight from the power table (no tiles)
#define LIGHT_PICKING_TREE 2u    // each candidate by a walk down this tree
#define LIGHT_PICKING_MODE_MASK 0xFFu
#define LIGHT_PICKING_CANDIDATES_SHIFT 8u   // bits 8 to 15: candidates from the light list per pixel (0: 8)

// Of the tree's candidates, the share drawn from the power table instead (a defensive mixture,
// Hesterberg 1995): the tree's guess can be badly wrong for one light (a spot aimed at the surface
// from far away, among near ones aimed elsewhere), and this bounds how rare any light gets.
#define LIGHT_TREE_POWER_SHARE 0.125

struct LightTreeNode
{
    float3 boxMin;
    float  power;     // its lights' power (LightPick.h's LightPower); 0: no light under it
    float3 boxMax;
    uint   pad;
};

// The constants of lighting/LightTreeBuild.hlsl.
struct LightTreeBuildConstants
{
    uint lightCount;
    uint leafCount;
    uint firstNode;   // (Levels: the level's first node and how many)
    uint nodeCount;
};
#define LIGHT_TREE_GROUP_SIZE 256

// How many leaves a tree over `lightCount` lights has: the next power of two (at least 1).
LIGHT_TREE_INLINE uint LightTreeLeafCount(uint lightCount)
{
    uint leaves = 1;
    while (leaves < lightCount)
        leaves *= 2;
    return leaves;
}

#ifdef __cplusplus
LIGHT_TREE_INLINE float LightTreeSquareRoot(float v) { return std::sqrt(v); }
#else
float LightTreeSquareRoot(float v) { return sqrt(v); }
#endif

LIGHT_TREE_INLINE LightTreeNode LightTreeEmptyNode()
{
    LightTreeNode node;
    node.boxMin = float3(1e30f, 1e30f, 1e30f);
    node.power = 0.0f;
    node.boxMax = float3(-1e30f, -1e30f, -1e30f);
    node.pad = 0;
    return node;
}

// A leaf: a triangle's corners (a, b, c), or a sphere's box (a = centre - radius, b = centre +
// radius, c = either).
LIGHT_TREE_INLINE LightTreeNode LightTreeLeaf(float3 a, float3 b, float3 c, float power)
{
    LightTreeNode node = LightTreeEmptyNode();
    if (!(power > 0.0f))
        return node;
    node.boxMin.x = a.x < b.x ? (a.x < c.x ? a.x : c.x) : (b.x < c.x ? b.x : c.x);
    node.boxMin.y = a.y < b.y ? (a.y < c.y ? a.y : c.y) : (b.y < c.y ? b.y : c.y);
    node.boxMin.z = a.z < b.z ? (a.z < c.z ? a.z : c.z) : (b.z < c.z ? b.z : c.z);
    node.boxMax.x = a.x > b.x ? (a.x > c.x ? a.x : c.x) : (b.x > c.x ? b.x : c.x);
    node.boxMax.y = a.y > b.y ? (a.y > c.y ? a.y : c.y) : (b.y > c.y ? b.y : c.y);
    node.boxMax.z = a.z > b.z ? (a.z > c.z ? a.z : c.z) : (b.z > c.z ? b.z : c.z);
    node.power = power < 1e30f ? power : 1e30f;
    return node;
}

// A node from its two branches. (One without light adds nothing, not even its box.)
LIGHT_TREE_INLINE LightTreeNode LightTreeMerge(LightTreeNode a, LightTreeNode b)
{
    if (!(a.power > 0.0f))
    {
        if (b.power > 0.0f)
            return b;
        return LightTreeEmptyNode();
    }
    if (!(b.power > 0.0f))
        return a;
    LightTreeNode node;
    node.boxMin.x = a.boxMin.x < b.boxMin.x ? a.boxMin.x : b.boxMin.x;
    node.boxMin.y = a.boxMin.y < b.boxMin.y ? a.boxMin.y : b.boxMin.y;
    node.boxMin.z = a.boxMin.z < b.boxMin.z ? a.boxMin.z : b.boxMin.z;
    node.boxMax.x = a.boxMax.x > b.boxMax.x ? a.boxMax.x : b.boxMax.x;
    node.boxMax.y = a.boxMax.y > b.boxMax.y ? a.boxMax.y : b.boxMax.y;
    node.boxMax.z = a.boxMax.z > b.boxMax.z ? a.boxMax.z : b.boxMax.z;
    const float power = a.power + b.power;
    node.power = power < 1e30f ? power : 1e30f;
    node.pad = 0;
    return node;
}

// What a branch is worth to a surface at `position`: a guess at what its lights would give there,
// its power times the most the surface's cosine could be, over its squared distance.
//   - The distance is to the nearest point of the box, and its square is never less than a third
//     of the box's own half-size squared: a surface inside a box of lights spread evenly gets, on
//     average over them, three times their power over the half-size squared, and a surface beside
//     the box isn't told its lights are all at the nearest corner.
//   - The cosine is the highest the box reaches above the surface over that distance, and never
//     less than LIGHT_TREE_LOWEST_COSINE: a polished floor mirrors a far lamp best at a grazing
//     angle, which the cosine alone would write off.
//   - 0 when the branch has no light, or when the whole box is behind the surface (below both
//     `normal` and `geometryNormal`) and the surface lets no light through (`lightFromBehind`
//     false): nothing there can light it.
// Any positive guess keeps the result right on average; a better one only makes it less noisy.
#define LIGHT_TREE_LOWEST_COSINE 0.2f
LIGHT_TREE_INLINE float LightTreeImportance(LightTreeNode node, float3 position, float3 normal, float3 geometryNormal,
    bool lightFromBehind)
{
    if (!(node.power > 0.0f))
        return 0.0f;
    const float cx = (node.boxMin.x + node.boxMax.x) * 0.5f - position.x;
    const float cy = (node.boxMin.y + node.boxMax.y) * 0.5f - position.y;
    const float cz = (node.boxMin.z + node.boxMax.z) * 0.5f - position.z;
    const float hx = (node.boxMax.x - node.boxMin.x) * 0.5f;
    const float hy = (node.boxMax.y - node.boxMin.y) * 0.5f;
    const float hz = (node.boxMax.z - node.boxMin.z) * 0.5f;
    // From the surface to the nearest point of the box, along each axis (0 inside it).
    const float ax = (cx < 0.0f ? -cx : cx) - hx;
    const float ay = (cy < 0.0f ? -cy : cy) - hy;
    const float az = (cz < 0.0f ? -cz : cz) - hz;
    const float nx = ax > 0.0f ? ax : 0.0f;
    const float ny = ay > 0.0f ? ay : 0.0f;
    const float nz = az > 0.0f ? az : 0.0f;
    const float nearest2 = nx * nx + ny * ny + nz * nz;
    float cosine = 1.0f;
    if (!lightFromBehind)
    {
        // The box's highest point above each plane: its centre's height plus its reach along the normal.
        const float above = cx * normal.x + cy * normal.y + cz * normal.z
            + hx * (normal.x < 0.0f ? -normal.x : normal.x) + hy * (normal.y < 0.0f ? -normal.y : normal.y)
            + hz * (normal.z < 0.0f ? -normal.z : normal.z);
        const float aboveGeometry = cx * geometryNormal.x + cy * geometryNormal.y + cz * geometryNormal.z
            + hx * (geometryNormal.x < 0.0f ? -geometryNormal.x : geometryNormal.x)
            + hy * (geometryNormal.y < 0.0f ? -geometryNormal.y : geometryNormal.y)
            + hz * (geometryNormal.z < 0.0f ? -geometryNormal.z : geometryNormal.z);
        if (above <= 0.0f && aboveGeometry <= 0.0f)
            return 0.0f;
        const float highest = above > aboveGeometry ? above : aboveGeometry;
        // (highest / the distance, without dividing by a distance of 0.)
        if (highest * highest < nearest2)
            cosine = highest > 0.0f ? highest * highest / nearest2 : 0.0f;   // its square, for now
        cosine = cosine < 1.0f ? (cosine > LIGHT_TREE_LOWEST_COSINE * LIGHT_TREE_LOWEST_COSINE ? cosine : LIGHT_TREE_LOWEST_COSINE * LIGHT_TREE_LOWEST_COSINE) : 1.0f;
    }
    const float size2 = (hx * hx + hy * hy + hz * hz) * (1.0f / 3.0f);
    float d2 = nearest2 > size2 ? nearest2 : size2;
    d2 = d2 > 1e-6f ? d2 : 1e-6f;
    // (Scaled down so that a huge power over a tiny distance stays a finite number.)
    float importance = node.power * 1e-6f / d2;
    if (cosine < 1.0f)
        importance *= LightTreeSquareRoot(cosine);
    return importance < 1e30f ? importance : 1e30f;
}

// The next random number in [0, 1), and the state moved on.
LIGHT_TREE_INLINE float LightTreeRandom(LIGHT_TREE_RNG state)
{
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    word = (word >> 22u) ^ word;
    return float(word >> 8u) * (1.0f / 16777216.0f);
}

struct LightTreePick
{
    uint  slot;          // which leaf (the slot table gives its light)
    float probability;   // the chance of ending at it from here; 0: no light can be picked from here
};

// A walk from the root to one leaf, each branch taken in proportion to LightTreeImportance.
LIGHT_TREE_INLINE LightTreePick LightTreeWalk(LIGHT_TREE_NODES nodes, uint leafCount, float3 position, float3 normal,
    float3 geometryNormal, bool lightFromBehind, LIGHT_TREE_RNG rng)
{
    LightTreePick pick;
    pick.slot = 0;
    pick.probability = 1.0f;
    uint node = 1;
    while (node < leafCount)
    {
        const float left = LightTreeImportance(nodes[node * 2], position, normal, geometryNormal, lightFromBehind);
        const float right = LightTreeImportance(nodes[node * 2 + 1], position, normal, geometryNormal, lightFromBehind);
        const float total = left + right;
        const float u = LightTreeRandom(rng);   // (drawn either way: the same count of numbers on every walk)
        if (!(total > 0.0f))
        {
            pick.probability = 0.0f;
            return pick;
        }
        const float chanceLeft = left / total;
        if (u < chanceLeft)
        {
            node = node * 2;
            pick.probability *= chanceLeft;
        }
        else
        {
            node = node * 2 + 1;
            pick.probability *= 1.0f - chanceLeft;
        }
    }
    if (leafCount <= 1 && !(nodes[1].power > 0.0f))
        pick.probability = 0.0f;   // (a tree of one leaf: the root is the light, or nothing)
    pick.slot = node - leafCount;
    return pick;
}

// The chance LightTreeWalk ends at `slot` from the same surface: the walk backwards, for weighing a
// light found another way (a ray that hit it, a pick from the power table) against the tree's.
LIGHT_TREE_INLINE float LightTreeWalkProbability(LIGHT_TREE_NODES nodes, uint leafCount, uint slot, float3 position,
    float3 normal, float3 geometryNormal, bool lightFromBehind)
{
    if (slot >= leafCount)
        return 0.0f;
    uint node = leafCount + slot;
    if (!(nodes[node].power > 0.0f))
        return 0.0f;
    float probability = 1.0f;
    while (node > 1)
    {
        const uint parent = node / 2;
        const float left = LightTreeImportance(nodes[parent * 2], position, normal, geometryNormal, lightFromBehind);
        const float right = LightTreeImportance(nodes[parent * 2 + 1], position, normal, geometryNormal, lightFromBehind);
        const float total = left + right;
        if (!(total > 0.0f))
            return 0.0f;
        const float chanceLeft = left / total;
        probability *= (node & 1u) != 0u ? 1.0f - chanceLeft : chanceLeft;
        node = parent;
    }
    return probability;
}

#undef LIGHT_TREE_INLINE
#undef LIGHT_TREE_NODES
#undef LIGHT_TREE_RNG

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_LIGHT_TREE_H
