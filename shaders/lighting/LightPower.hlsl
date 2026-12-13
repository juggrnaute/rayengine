// RayEngine - the light list's power table (step F4b of the fog spike): the running total of every
// light's power (brightness times area), so lights can be picked in proportion to it
// (PickLightByPower in LightPick.h). Run after the light list is prepared or its lights move.
// One group walks the list 1,024 lights at a time: a scan within the group, plus the total so far.
// Cheap next to the frame (a few microseconds per thousand lights); a multi-group scan if
// light lists in the hundreds of thousands make it show in the profiler.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "LightingParameters.h"
#include "LightPick.h"
#include "LocalLights.h"

VK_PUSH_CONSTANT ConstantBuffer<PrepareLightsConstants> g_Const : register(b0);   // numTasks: the light count here

StructuredBuffer<TriangleLight> t_Lights : register(t0);
RWStructuredBuffer<float> u_Cdf          : register(u0);

groupshared float s_Sum[LIGHT_POWER_GROUP];

[numthreads(LIGHT_POWER_GROUP, 1, 1)]
void main(uint thread : SV_GroupThreadID)
{
    const uint count = g_Const.numTasks;
    float running = 0.0;
    for (uint base = 0; base < count; base += LIGHT_POWER_GROUP)
    {
        const uint i = base + thread;
        float power = 0.0;
        if (i < count)
        {
            const TriangleLight light = t_Lights[i];
            // (A Point or Spot light carries its own, worked out on the CPU: LocalLights.h.)
            power = light.pad0 == LIGHT_TYPE_SPHERE ? asfloat(light.pad3) : LightPower(light.radiance, length(cross(light.edge1, light.edge2)));
        }
        s_Sum[thread] = min(power, 1e30);   // (an absurd intensity mustn't make the total infinite)
        GroupMemoryBarrierWithGroupSync();
        // Each thread ends with the sum of its own and every earlier one (Hillis-Steele).
        for (uint offset = 1; offset < LIGHT_POWER_GROUP; offset *= 2)
        {
            const float earlier = thread >= offset ? s_Sum[thread - offset] : 0.0;
            GroupMemoryBarrierWithGroupSync();
            s_Sum[thread] += earlier;
            GroupMemoryBarrierWithGroupSync();
        }
        if (i < count)
            u_Cdf[i] = running + s_Sum[thread];
        running += s_Sum[LIGHT_POWER_GROUP - 1];
        GroupMemoryBarrierWithGroupSync();
    }
}
