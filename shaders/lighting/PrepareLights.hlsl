// RayEngine - builds the lighting's light list.
// One thread per emissive triangle: reads the triangle from the scene's vertex
// buffers, moves it to world space and records its emitted radiance (from the material's shader).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#pragma pack_matrix(row_major)

#include "LightingParameters.h"
#include "SceneAccess.hlsli"

VK_PUSH_CONSTANT ConstantBuffer<PrepareLightsConstants> g_Const : register(b0);

StructuredBuffer<PrepareLightsTask> t_Tasks : register(t4);
RWStructuredBuffer<TriangleLight> u_Lights  : register(u0);

[numthreads(PREPARE_LIGHTS_GROUP_SIZE, 1, 1)]
void main(uint lightIndex : SV_DispatchThreadID)
{
    if (g_Const.numTasks == 0)
        return;

    // Tasks are sorted by lightBufferOffset; find the one that owns this light.
    uint lo = 0, hi = g_Const.numTasks - 1;
    while (lo < hi)
    {
        uint mid = (lo + hi + 1) / 2;
        if (t_Tasks[mid].lightBufferOffset <= lightIndex)
            lo = mid;
        else
            hi = mid - 1;
    }
    PrepareLightsTask task = t_Tasks[lo];
    if (lightIndex < task.lightBufferOffset || lightIndex >= task.lightBufferOffset + task.triangleCount)
        return;
    uint primitiveIndex = lightIndex - task.lightBufferOffset;

    GpuInstance instance = t_Instances[task.instanceIndex];
    GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + task.geometryIndex) * c_SizeOfGeometryData);

    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];

    uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));

    // The light it gives off: the material's shader, run once at the triangle's centre with its
    // textures read at the level that averages them over the triangle (RayCone.h).
    SurfaceInput input;
    input.position = (p0 + p1 + p2) / 3.0;
    input.geometryNormal = normalize(cross(p1 - p0, p2 - p0));
    input.normal = input.geometryNormal;
    input.rayDirection = -input.geometryNormal;
    input.uv = 0;
    float uvArea = 0;
    if (geometry.texCoord1Offset != c_InvalidOffset)
    {
        float2 t0 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.x * c_SizeOfTexcoord));
        float2 t1 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.y * c_SizeOfTexcoord));
        float2 t2 = asfloat(vertexBuffer.Load2(geometry.texCoord1Offset + indices.z * c_SizeOfTexcoord));
        input.uv = (t0 + t1 + t2) / 3.0;
        const float2 e1 = t1 - t0;
        const float2 e2 = t2 - t0;
        uvArea = abs(e1.x * e2.y - e2.x * e1.y);
    }
    input.textureLod = RayConeTriangleLodBase(uvArea);
    input.tangent = 0;   // (emission has no use for normal maps)
    input.time = SurfaceTime();
    input.uvPerMetre = 0.0;   // (emission at the triangle's centre: no parallax)
    uint shadingModel;
    const float3 radiance = EvaluateSurfaceShader(geometry.materialIndex, input, shadingModel).emission;

    TriangleLight light = (TriangleLight)0;
    light.base = p0;
    light.edge1 = p1 - p0;
    light.edge2 = p2 - p0;
    light.radiance = radiance;
    u_Lights[lightIndex] = light;
}
