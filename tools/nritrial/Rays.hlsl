// One triangle by ray tracing pipeline. The any-hit shader cuts a round hole in it, as a cut-out leaf's does:
// through the hole the miss shader's grey must show.
RWTexture2D<float4> Output : register(u0, space0);
RaytracingAccelerationStructure Scene : register(t1, space0);

struct Payload
{
    float3 color;
};

[shader("raygeneration")]
void RayGen()
{
    const uint2 pixel = DispatchRaysIndex().xy;
    const float2 size = float2(DispatchRaysDimensions().xy);
    const float2 screen = (float2(pixel) + 0.5) / size * 2.0 - 1.0;
    RayDesc ray;
    ray.Origin = float3(screen.x * size.x / size.y, -screen.y, -1.0); // parallel rays, straight ahead
    ray.Direction = float3(0, 0, 1);
    ray.TMin = 0.001;
    ray.TMax = 100.0;
    Payload payload;
    payload.color = float3(1, 0, 1); // magenta left in the picture: neither hit nor miss ran
    TraceRay(Scene, RAY_FLAG_NONE, 0xFF, 0, 1, 0, ray, payload);
    Output[pixel] = float4(payload.color, 1);
}

[shader("miss")]
void Miss(inout Payload payload)
{
    payload.color = float3(0.1, 0.1, 0.1);
}

[shader("anyhit")]
void AnyHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes hit)
{
    if (length(hit.barycentrics - 1.0 / 3.0) < 0.15)
        IgnoreHit();
}

[shader("closesthit")]
void ClosestHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes hit)
{
    payload.color = float3(1.0 - hit.barycentrics.x - hit.barycentrics.y, hit.barycentrics);
}
