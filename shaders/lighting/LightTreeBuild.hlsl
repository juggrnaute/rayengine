// RayEngine - builds the tree over the light list (LightTree.h
// step 2). Run after the light list is prepared or its lights move, only while lights are picked
// from the tree. `Leaves`: one thread per slot, the box and power of its light. `Levels`: one
// thread per node of one level, from its two branches; dispatched once per level, the lowest first.
// Cheap next to the frame: each light is read once, each node written once.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] none

#include <donut/shaders/binding_helpers.hlsli>
#include "LightingParameters.h"
#include "LightPick.h"
#include "LocalLights.h"
#include "LightTree.h"

VK_PUSH_CONSTANT ConstantBuffer<LightTreeBuildConstants> g_Const : register(b0);

StructuredBuffer<TriangleLight> t_Lights    : register(t0);
StructuredBuffer<uint> t_Slots              : register(t1);   // each slot's light, then each light's slot
RWStructuredBuffer<LightTreeNode> u_Nodes   : register(u0);

[numthreads(LIGHT_TREE_GROUP_SIZE, 1, 1)]
void Leaves(uint slot : SV_DispatchThreadID)
{
    if (slot >= g_Const.leafCount)
        return;
    LightTreeNode node = LightTreeEmptyNode();
    if (slot < g_Const.lightCount)
    {
        const TriangleLight light = t_Lights[t_Slots[slot]];
        if (light.pad0 == LIGHT_TYPE_SPHERE)
        {
            // (A Point or Spot light: a sphere; its power worked out on the CPU, LocalLights.h.)
            const float radius = asfloat(light.pad1);
            node = LightTreeLeaf(light.base - radius, light.base + radius, light.base + radius, asfloat(light.pad3));
        }
        else
        {
            const float3 b = light.base + light.edge1;
            const float3 c = light.base + light.edge2;
            node = LightTreeLeaf(light.base, b, c, LightPower(light.radiance, length(cross(light.edge1, light.edge2))));
        }
    }
    u_Nodes[g_Const.leafCount + slot] = node;
}

[numthreads(LIGHT_TREE_GROUP_SIZE, 1, 1)]
void Levels(uint index : SV_DispatchThreadID)
{
    if (index >= g_Const.nodeCount)
        return;
    const uint node = g_Const.firstNode + index;
    u_Nodes[node] = LightTreeMerge(u_Nodes[node * 2], u_Nodes[node * 2 + 1]);
}
