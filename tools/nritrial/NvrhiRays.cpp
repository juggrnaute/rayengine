// Rays.cpp's picture (a ray-traced triangle, a hole cut by an any-hit shader) asked for through NVRHI on our layer over
// NRI, with buffers, a binding set and push constants. Drawn to a texture, copied back, written as a .bmp: no window.

#include "Common.h"
#include "TrialMessages.h"
#include "render/mac/NriBackend.h"

#include <nvrhi/validation.h>

using namespace trial;
using ray::mac::CreateNriDevice;
using ray::mac::Gpu;

namespace
{
struct Constants // NvrhiRays.hlsl's
{
    float missColor[3];
    float holeRadius;
};

int Draw(Gpu gpu, Messages& messages, const std::string& shaderFolder, const char* output)
{
    nvrhi::DeviceHandle nriDevice = CreateNriDevice(gpu, &messages);
    if (!nriDevice)
        return Fail("create the device");
    nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(nriDevice);
    if (!device->queryFeatureSupport(nvrhi::Feature::RayTracingPipeline))
        return Fail("this GPU has no ray tracing");

    const std::vector<char> code = ReadFile(shaderFolder + "/NvrhiRays.dxil");
    nvrhi::ShaderLibraryHandle library = device->createShaderLibrary(code.data(), code.size());

    nvrhi::BindingLayoutDesc layoutDesc;
    layoutDesc.visibility = nvrhi::ShaderType::AllRayTracing;
    layoutDesc.bindings = {
        nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)),
        nvrhi::BindingLayoutItem::Texture_UAV(0),
        nvrhi::BindingLayoutItem::RayTracingAccelStruct(1),
        nvrhi::BindingLayoutItem::StructuredBuffer_SRV(2),
    };
    nvrhi::BindingLayoutHandle layout = device->createBindingLayout(layoutDesc);
    if (!layout)
        return Fail("create the binding layout");

    std::printf("Making the pipeline\n");
    nvrhi::rt::PipelineDesc pipelineDesc;
    pipelineDesc.shaders = { { "", library->getShader("RayGen", nvrhi::ShaderType::RayGeneration), nullptr },
                             { "", library->getShader("Miss", nvrhi::ShaderType::Miss), nullptr } };
    nvrhi::rt::PipelineHitGroupDesc hitGroup;
    hitGroup.exportName = "Hit";
    hitGroup.closestHitShader = library->getShader("ClosestHit", nvrhi::ShaderType::ClosestHit);
    hitGroup.anyHitShader = library->getShader("AnyHit", nvrhi::ShaderType::AnyHit);
    pipelineDesc.hitGroups = { hitGroup };
    pipelineDesc.globalBindingLayouts = { layout };
    pipelineDesc.maxPayloadSize = 3 * sizeof(float);
    nvrhi::rt::PipelineHandle pipeline = device->createRayTracingPipeline(pipelineDesc);
    if (!pipeline)
        return Fail("create the pipeline");
    nvrhi::rt::ShaderTableHandle table = pipeline->createShaderTable();
    table->setRayGenerationShader("RayGen");
    table->addMissShader("Miss");
    table->addHitGroup("Hit");

    const float positions[] = { -0.8f, -0.7f, 0.0f, 0.0f, 0.8f, 0.0f, 0.8f, -0.7f, 0.0f };
    const uint32_t indices[] = { 0, 1, 2 };
    const float colors[] = { 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1 };
    auto createInput = [&](size_t size, const char* name) {
        nvrhi::BufferDesc desc;
        desc.setByteSize(size).setIsAccelStructBuildInput(true).setDebugName(name);
        return device->createBuffer(desc.enableAutomaticStateTracking(nvrhi::ResourceStates::AccelStructBuildInput));
    };
    nvrhi::BufferHandle vertexBuffer = createInput(sizeof(positions), "Vertices");
    nvrhi::BufferHandle indexBuffer = createInput(sizeof(indices), "Indices");
    nvrhi::BufferDesc colorDesc;
    colorDesc.setByteSize(sizeof(colors)).setStructStride(4 * sizeof(float)).setDebugName("CornerColors");
    nvrhi::BufferHandle colorBuffer = device->createBuffer(colorDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));

    // Not marked opaque, so the any-hit shader runs.
    nvrhi::rt::GeometryDesc geometry;
    geometry.geometryData.triangles.vertexBuffer = vertexBuffer;
    geometry.geometryData.triangles.vertexFormat = nvrhi::Format::RGB32_FLOAT;
    geometry.geometryData.triangles.vertexCount = 3;
    geometry.geometryData.triangles.vertexStride = 3 * sizeof(float);
    geometry.geometryData.triangles.indexBuffer = indexBuffer;
    geometry.geometryData.triangles.indexFormat = nvrhi::Format::R32_UINT;
    geometry.geometryData.triangles.indexCount = 3;
    nvrhi::rt::AccelStructDesc meshDesc;
    meshDesc.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;
    meshDesc.debugName = "Mesh";
    meshDesc.addBottomLevelGeometry(geometry);
    nvrhi::rt::AccelStructHandle mesh = device->createAccelStruct(meshDesc);
    nvrhi::rt::AccelStructDesc sceneDesc;
    sceneDesc.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;
    sceneDesc.debugName = "Scene";
    sceneDesc.isTopLevel = true;
    sceneDesc.topLevelMaxInstances = 1;
    nvrhi::rt::AccelStructHandle scene = device->createAccelStruct(sceneDesc);

    nvrhi::TextureDesc textureDesc;
    textureDesc.setWidth(kWidth).setHeight(kHeight).setFormat(nvrhi::Format::RGBA8_UNORM).setIsUAV(true)
        .setDebugName("Picture").enableAutomaticStateTracking(nvrhi::ResourceStates::UnorderedAccess);
    nvrhi::TextureHandle texture = device->createTexture(textureDesc);
    nvrhi::StagingTextureHandle staging = device->createStagingTexture(textureDesc, nvrhi::CpuAccessMode::Read);
    if (!vertexBuffer || !indexBuffer || !colorBuffer || !mesh || !scene || !texture || !staging)
        return Fail("create the buffers, structures and textures");

    nvrhi::BindingSetDesc setDesc;
    setDesc.bindings = {
        nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)),
        nvrhi::BindingSetItem::Texture_UAV(0, texture),
        nvrhi::BindingSetItem::RayTracingAccelStruct(1, scene),
        nvrhi::BindingSetItem::StructuredBuffer_SRV(2, colorBuffer),
    };
    nvrhi::BindingSetHandle bindings = device->createBindingSet(setDesc, layout);
    nvrhi::CommandListHandle commands = device->createCommandList();
    if (!bindings || !commands)
        return Fail("create the binding set and command list");

    // Everything in one command list, as a frame is, so the barriers between the steps matter.
    std::printf("Building and tracing\n");
    commands->open();
    commands->writeBuffer(vertexBuffer, positions, sizeof(positions));
    commands->writeBuffer(indexBuffer, indices, sizeof(indices));
    commands->writeBuffer(colorBuffer, colors, sizeof(colors));
    commands->buildBottomLevelAccelStruct(mesh, &geometry, 1, meshDesc.buildFlags);
    nvrhi::rt::InstanceDesc instance;
    instance.instanceMask = 0xFF;
    instance.bottomLevelAS = mesh;
    commands->buildTopLevelAccelStruct(scene, &instance, 1, sceneDesc.buildFlags);
    nvrhi::rt::State state;
    state.shaderTable = table;
    state.addBindingSet(bindings);
    commands->setRayTracingState(state);
    const Constants constants = { { 0.1f, 0.1f, 0.1f }, 0.15f };
    commands->setPushConstants(&constants, sizeof(constants));
    nvrhi::rt::DispatchRaysArguments size;
    size.width = kWidth;
    size.height = kHeight;
    commands->dispatchRays(size);
    commands->copyTexture(staging, nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
    commands->close();
    if (messages.problems)
        return Fail("problems while recording, so nothing was sent to the GPU");
    if (!device->executeCommandList(commands) || !device->waitForIdle())
        return Fail("run it on the GPU");
    if (gpu == Gpu::None)
    {
        std::printf("Every call went through, nothing drawn\n");
        return 0;
    }

    size_t rowPitch = 0;
    const auto* pixels = static_cast<const uint8_t*>(
        device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
    if (!pixels)
        return Fail("read the picture back");
    auto at = [&](uint32_t x, uint32_t y) { return pixels + size_t(y) * rowPitch + size_t(x) * 4; };
    auto isMiss = [](const uint8_t* p) { return p[0] == p[1] && p[1] == p[2] && p[0] > 15 && p[0] < 40; };
    // The closest-hit's three colours add up to one, give or take rounding.
    auto isHit = [](const uint8_t* p) { const int sum = p[0] + p[1] + p[2]; return sum > 250 && sum < 260; };
    const uint8_t* corner = at(2, 2);
    const uint8_t* solid = at(kWidth / 2, 90); // near the triangle's top
    const uint8_t* hole = at(kWidth / 2, 288); // its middle, where the any-hit shader ignores the hit
    const bool missRight = isMiss(corner), hitRight = isHit(solid), holeRight = isMiss(hole);
    std::printf("Miss %s (%d %d %d)\n", missRight ? "right" : "WRONG", corner[0], corner[1], corner[2]);
    std::printf("Closest hit %s (%d %d %d)\n", hitRight ? "right" : "WRONG", solid[0], solid[1], solid[2]);
    std::printf("Any-hit's hole %s (%d %d %d)\n", holeRight ? "right" : "WRONG", hole[0], hole[1], hole[2]);
    const bool written = WriteBmp(output, pixels, uint32_t(rowPitch));
    device->unmapStagingTexture(staging);
    return missRight && hitRight && holeRight && written ? 0 : 1;
}
}

int main(int argc, char** argv)
{
    const bool dry = argc == 3 && std::strcmp(argv[1], "--dry-run") == 0;
    if (!dry && (argc != 4 || std::strcmp(argv[1], "--run") != 0))
    {
        std::printf("Nothing drawn.\nTo check the calls without the GPU: %s --dry-run <shader folder>\n"
                    "To use the GPU: %s --run <shader folder> <output.bmp>\n", argv[0], argv[0]);
        return 2;
    }
    alarm(20); // a stuck GPU wait ends the program instead of hanging
    std::setbuf(stdout, nullptr); // each step's line is out before the next starts, should something crash

    Messages messages;
    int exitCode = Draw(dry ? Gpu::None : Gpu::Metal, messages, argv[2], dry ? nullptr : argv[3]);
    if (messages.problems) // some only show up as things are destroyed
        exitCode = 1;
    std::printf("%s (%d problems reported)\n", exitCode == 0 ? "PASSED" : "FAILED", messages.problems);
    return exitCode;
}
