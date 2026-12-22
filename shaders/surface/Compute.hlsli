// RayEngine - a project's own compute passes (decision 0024; docs/shaders.md, "Compute shaders"): what
// a Compute shader's kernels are given, and how every shader reads a Compute shader's textures.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_COMPUTE_HLSLI
#define RAY_COMPUTE_HLSLI

// What a kernel is given: where its thread is in the grid it runs over, and the time.
struct ComputeInput
{
    uint3  id;          // this thread's place in the grid (a texel, an element, a pixel)
    uint3  size;        // the grid's size: the texture's, the buffer's count, the picture's, or `over`'s
    bool   inside;      // whether `id` is inside the grid (the last thread groups reach past its edge)
    uint3  group;       // this thread's group, and its place in it (for groupshared memory)
    uint3  local;
    uint   localIndex;  // its place in the group as one number (0 to the group's size - 1)
    float2 uv;          // the middle of its texel in 0..1 across the grid (x and y)
    float  time;        // seconds, the game's (as SurfaceInput.time); stops while it's paused
    float  deltaTime;   // seconds since the last frame (0 when paused)
    uint   frame;       // a count that goes up by one every frame the pass runs (0 the first)
    float3 position;    // the Compute Pass's GameObject's place in the world (metres)
    float3 camera;      // the camera's place in the world (metres)
};

// A Compute shader's texture by name, in any shader of the project: ComputeTexture(Height) is a
// texture, read as any texture property (SampleTexture, SampleTextureLevel). Black until the pass
// that makes it has run. Its word in the compute block (COMPUTE_BLOCK) comes from the generated file
// (RAY_COMPUTE_TEX_<Name>): a name no Compute shader declares fails to compile.
SurfaceTexture MakeComputeTexture(uint slot)
{
    return MakeSurfaceTexture(asint(t_SurfaceProperties.Load(COMPUTE_BLOCK + slot * 4)), float4(0.0, 0.0, 0.0, 0.0));
}
#define ComputeTexture(name) MakeComputeTexture(RAY_COMPUTE_TEX_##name)

// What a kernel can call besides (docs/shaders.md, "Compute shaders"): only in a Compute shader, whose
// kernels compute/ComputeShader.hlsl compiles with the frame and the scene bound.
#ifdef RAY_COMPUTE_KERNEL

// What the camera sees at `uv` (0, 0 the picture's top left to 1, 1 its bottom right), this frame:
// `hit` false where it sees the sky, and always Before rendering (nothing is drawn yet).
struct FrameSurface
{
    bool   hit;
    float3 position;    // world space, metres
    float3 normal;      // world space, unit length (the shading normal)
    float  depth;       // metres along the view
    float  roughness;   // 0 mirror-smooth to 1 rough
};
FrameSurface FrameSurfaceAt(float2 uv)
{
    FrameSurface s = (FrameSurface)0;
    if (g_Compute.hasFrame == 0u)
        return s;
    const uint2 pixel = min(uint2(saturate(uv) * float2(g_Compute.renderSize)), max(g_Compute.renderSize, uint2(1, 1)) - 1u);
    const float4 position = t_FramePosition.Load(int3(pixel, 0));
    const float4 normal = t_FrameNormal.Load(int3(pixel, 0));
    s.hit = position.w > 0.0;
    s.position = position.xyz;
    s.normal = dot(normal.xyz, normal.xyz) > 0.0 ? normalize(normal.xyz) : float3(0.0, 1.0, 0.0);
    s.depth = position.w;
    s.roughness = normal.w;
    return s;
}

// The picture's size in pixels: 0 Before rendering (there is none yet).
uint2 PictureSize()
{
    return g_Compute.stage == COMPUTE_BEFORE_RENDERING ? uint2(0, 0) : g_Compute.pictureSize;
}

// A pixel of the picture: Before post, light (linear, any brightness); After post, the colours as they
// will be shown (0 to 1, encoded for the screen). Black Before rendering and past the edges.
float4 ReadPicture(uint2 pixel)
{
    if (g_Compute.stage == COMPUTE_BEFORE_RENDERING || any(pixel >= g_Compute.pictureSize))
        return 0.0;
    return g_Compute.stage == COMPUTE_BEFORE_POST ? u_PictureLight[pixel] : u_PictureFinal[pixel];
}

// Writes a pixel of the picture (as ReadPicture reads it); nothing Before rendering or past the edges.
// A pass that writes pixels other threads read in the same kernel gets whichever came first: read in
// one kernel, write in the next.
void WritePicture(uint2 pixel, float4 color)
{
    if (g_Compute.stage == COMPUTE_BEFORE_RENDERING || any(pixel >= g_Compute.pictureSize))
        return;
    if (any(isnan(color)) || any(isinf(color)))
        return;   // (a bad number would stay on screen)
    if (g_Compute.stage == COMPUTE_BEFORE_POST)
        u_PictureLight[pixel] = max(color, 0.0);
    else
        u_PictureFinal[pixel] = saturate(color);
}

// A ray against the scene's meshes (the renderer's own acceleration structure; Before rendering, last
// frame's): where it first meets a surface within `maxDistance` metres. Cut-out surfaces (leaves) count
// as their whole triangles; what a surface looks like isn't worked out.
struct SceneHit
{
    bool   hit;
    float  distance;    // metres along the ray
    float3 position;    // world space
    float3 normal;      // the triangle's, facing back along the ray
};
SceneHit TraceScene(float3 origin, float3 direction, float maxDistance)
{
    SceneHit result = (SceneHit)0;
    result.distance = maxDistance;
    if (g_Compute.hasScene == 0u || dot(direction, direction) <= 0.0 || !(maxDistance > 0.0))
        return result;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = normalize(direction);
    ray.TMin = 0.0;
    ray.TMax = maxDistance;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
    query.Proceed();
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return result;
    result.hit = true;
    result.distance = query.CommittedRayT();
    result.position = ray.Origin + ray.Direction * result.distance;
    // The triangle's normal, from its corners in the world.
    GpuInstance instance = t_Instances[query.CommittedInstanceIndex()];
    GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + query.CommittedGeometryIndex()) * c_SizeOfGeometryData);
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + query.CommittedPrimitiveIndex() * c_SizeOfTriangleIndices);
    const float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    const float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    const float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));
    const float3 n = cross(p1 - p0, p2 - p0);
    result.normal = dot(n, n) > 0.0 ? normalize(n) : -ray.Direction;
    if (dot(result.normal, ray.Direction) > 0.0)
        result.normal = -result.normal;
    return result;
}
#endif // RAY_COMPUTE_KERNEL

#endif // RAY_COMPUTE_HLSLI
