// What the engine's path tracer leans on most: settings rewritten between draws (a volatile constant buffer, at b1
// beside push constants, as in PathTracePass), and textures and buffers picked by number from tables of thousands
// (SceneAccess.hlsli's spaces). An any-hit shader cuts a hole by a texture's alpha, as the engine cuts out leaves.
struct Constants
{
    float3 missColor;
    uint unused;
};

struct TileSettings
{
    uint2 offset; // the tile's corner in the picture
    uint firstTexture;  // the first triangle's
    uint secondTexture; // the second's: two numbers in one draw
    float3 tint;
    uint uvBuffer;
};

ConstantBuffer<Constants> Push : register(b0, space0);
ConstantBuffer<TileSettings> Settings : register(b1, space0);
RWTexture2D<float4> Output : register(u0, space0);
RaytracingAccelerationStructure Scene : register(t0, space0);
SamplerState Linear : register(s0, space0);
ByteAddressBuffer t_BindlessBuffers[] : register(t0, space1);
Texture2D t_BindlessTextures[] : register(t0, space2);

struct Payload
{
    float3 color;
};

float4 Surface(float2 barycentrics)
{
    ByteAddressBuffer uvs = t_BindlessBuffers[NonUniformResourceIndex(Settings.uvBuffer)];
    const uint triangleStart = PrimitiveIndex() * 24;
    const float2 a = asfloat(uvs.Load2(triangleStart));
    const float2 b = asfloat(uvs.Load2(triangleStart + 8));
    const float2 c = asfloat(uvs.Load2(triangleStart + 16));
    const float2 uv = a * (1.0 - barycentrics.x - barycentrics.y) + b * barycentrics.x + c * barycentrics.y;
    const uint number = PrimitiveIndex() == 0 ? Settings.firstTexture : Settings.secondTexture;
    return t_BindlessTextures[NonUniformResourceIndex(number)].SampleLevel(Linear, uv, 0);
}

[shader("raygeneration")]
void RayGen()
{
    const uint2 pixel = DispatchRaysIndex().xy;
    const float2 screen = (float2(pixel) + 0.5) / float2(DispatchRaysDimensions().xy) * 2.0 - 1.0;
    RayDesc ray;
    ray.Origin = float3(screen, -1.0);
    ray.Direction = float3(0, 0, 1);
    ray.TMin = 0.001;
    ray.TMax = 100.0;
    Payload payload;
    payload.color = float3(1, 0, 1); // magenta left in the picture: neither hit nor miss ran
    TraceRay(Scene, RAY_FLAG_NONE, 0xFF, 0, 1, 0, ray, payload);
    Output[Settings.offset + pixel] = float4(payload.color, 1);
}

[shader("miss")]
void Miss(inout Payload payload)
{
    payload.color = Push.missColor;
}

[shader("anyhit")]
void AnyHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes hit)
{
    if (Surface(hit.barycentrics).a < 0.5)
        IgnoreHit();
}

[shader("closesthit")]
void ClosestHit(inout Payload payload, in BuiltInTriangleIntersectionAttributes hit)
{
    payload.color = Surface(hit.barycentrics).rgb * Settings.tint;
}
