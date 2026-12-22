// Settings buffers and bindless tables through NVRHI on our layer over NRI, used as the engine uses them: twelve tiles
// a frame, each its own settings and its own textures out of a table of 65,536, for 40 frames on two command lists taking
// turns, so the settings' memory is reused while the GPU may still be reading the frame before. Every frame is
// checked. Drawn to a texture, copied back, the last frame written as a .bmp: no window.

#include "Common.h"
#include "TrialMessages.h"
#include "render/mac/NriBackend.h"

#include <array>
#include <cmath>
#include <nvrhi/utils.h>
#include <nvrhi/validation.h>

using namespace trial;
using ray::mac::CreateNriDevice;
using ray::mac::Gpu;

namespace
{
constexpr uint32_t kTileSize = 160, kColumns = 4, kRows = 3, kTiles = kColumns * kRows;
static_assert(kColumns * kTileSize == kWidth && kRows * kTileSize == kHeight);
constexpr uint32_t kFrames = 40, kSwapFrame = 20;
constexpr uint32_t kUvSlot = 7, kSwappedSlot = 65535;

struct Constants // NvrhiTables.hlsl's
{
    float missColor[3];
    uint32_t unused;
};
struct TileSettings
{
    uint32_t offset[2];
    uint32_t firstTexture, secondTexture;
    float tint[3];
    uint32_t uvBuffer;
};

using Color = std::array<uint8_t, 3>;
Color TextureColor(uint32_t i) // the last is the one that comes in at kSwapFrame
{
    return { uint8_t(60 + i * 15), uint8_t(250 - i * 17), uint8_t(i % 2 ? 220 : 90) };
}
uint32_t SlotOf(uint32_t texture) { return 11 + texture * 5003; } // far apart, up to 55,044
float Tint(uint32_t frame, uint32_t tile, uint32_t channel) { return 0.3f + 0.7f * float((frame * 7 + tile * 5 + channel * 3) % 11) / 10.0f; }
float MissGrey(uint32_t frame) { return 0.05f + 0.01f * float(frame % 10); }

int Draw(Gpu gpu, Messages& messages, const std::string& shaderFolder, const char* output)
{
    nvrhi::DeviceHandle nriDevice = CreateNriDevice(gpu, &messages);
    if (!nriDevice)
        return Fail("create the device");
    nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(nriDevice);
    if (!device->queryFeatureSupport(nvrhi::Feature::RayTracingPipeline))
        return Fail("this GPU has no ray tracing");

    nvrhi::BindingLayoutDesc layoutDesc;
    layoutDesc.visibility = nvrhi::ShaderType::AllRayTracing;
    layoutDesc.bindings = {
        nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)),
        nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
        nvrhi::BindingLayoutItem::Sampler(0),
        nvrhi::BindingLayoutItem::Texture_UAV(0),
        nvrhi::BindingLayoutItem::VolatileConstantBuffer(1),
    };
    nvrhi::BindingLayoutHandle layout = device->createBindingLayout(layoutDesc);
    nvrhi::BindlessLayoutDesc bindlessDesc; // Viewer.cpp's
    bindlessDesc.visibility = nvrhi::ShaderType::All;
    bindlessDesc.firstSlot = 0;
    bindlessDesc.maxCapacity = 65536;
    bindlessDesc.registerSpaces = {
        nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
        nvrhi::BindingLayoutItem::Texture_SRV(2),
        nvrhi::BindingLayoutItem::Texture_SRV(3),
    };
    nvrhi::BindingLayoutHandle bindlessLayout = device->createBindlessLayout(bindlessDesc);
    if (!layout || !bindlessLayout)
        return Fail("create the binding layouts");
    nvrhi::DescriptorTableHandle textures = device->createDescriptorTable(bindlessLayout);
    if (!textures)
        return Fail("create the bindless table");
    device->resizeDescriptorTable(textures, 64); // it grows later, keeping what's in it

    std::printf("Making the pipeline\n");
    const std::vector<char> code = ReadFile(shaderFolder + "/NvrhiTables.dxil");
    nvrhi::ShaderLibraryHandle library = device->createShaderLibrary(code.data(), code.size());
    nvrhi::rt::PipelineDesc pipelineDesc;
    pipelineDesc.shaders = { { "", library->getShader("RayGen", nvrhi::ShaderType::RayGeneration), nullptr },
                             { "", library->getShader("Miss", nvrhi::ShaderType::Miss), nullptr } };
    nvrhi::rt::PipelineHitGroupDesc hitGroup;
    hitGroup.exportName = "Hit";
    hitGroup.closestHitShader = library->getShader("ClosestHit", nvrhi::ShaderType::ClosestHit);
    hitGroup.anyHitShader = library->getShader("AnyHit", nvrhi::ShaderType::AnyHit);
    pipelineDesc.hitGroups = { hitGroup };
    pipelineDesc.globalBindingLayouts = { layout, bindlessLayout };
    pipelineDesc.maxPayloadSize = 3 * sizeof(float);
    nvrhi::rt::PipelineHandle pipeline = device->createRayTracingPipeline(pipelineDesc);
    if (!pipeline)
        return Fail("create the pipeline");
    nvrhi::rt::ShaderTableHandle table = pipeline->createShaderTable();
    table->setRayGenerationShader("RayGen");
    table->addMissShader("Miss");
    table->addHitGroup("Hit");

    // A square of two triangles, most of a tile.
    const float positions[] = { -0.8f, -0.8f, 0, 0.8f, -0.8f, 0, -0.8f, 0.8f, 0, 0.8f, 0.8f, 0 };
    const uint32_t indices[] = { 0, 1, 2, 2, 1, 3 };
    const float uvs[] = { 0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1 }; // each triangle's three corners
    nvrhi::BufferDesc inputDesc;
    inputDesc.setIsAccelStructBuildInput(true).enableAutomaticStateTracking(nvrhi::ResourceStates::AccelStructBuildInput);
    nvrhi::BufferHandle vertexBuffer = device->createBuffer(inputDesc.setByteSize(sizeof(positions)).setDebugName("Vertices"));
    nvrhi::BufferHandle indexBuffer = device->createBuffer(inputDesc.setByteSize(sizeof(indices)).setDebugName("Indices"));
    nvrhi::BufferDesc uvDesc;
    uvDesc.setByteSize(sizeof(uvs)).setCanHaveRawViews(true).setDebugName("Uvs").enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
    nvrhi::BufferHandle uvBuffer = device->createBuffer(uvDesc);
    // Enough for three frames' tiles, so every one is used again and again.
    nvrhi::BufferHandle settings = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(TileSettings), "TileSettings", 3 * kTiles));

    nvrhi::rt::GeometryDesc geometry;
    geometry.geometryData.triangles.vertexBuffer = vertexBuffer;
    geometry.geometryData.triangles.vertexFormat = nvrhi::Format::RGB32_FLOAT;
    geometry.geometryData.triangles.vertexCount = 4;
    geometry.geometryData.triangles.vertexStride = 3 * sizeof(float);
    geometry.geometryData.triangles.indexBuffer = indexBuffer;
    geometry.geometryData.triangles.indexFormat = nvrhi::Format::R32_UINT;
    geometry.geometryData.triangles.indexCount = 6;
    nvrhi::rt::AccelStructDesc meshDesc;
    meshDesc.debugName = "Mesh";
    meshDesc.addBottomLevelGeometry(geometry);
    nvrhi::rt::AccelStructHandle mesh = device->createAccelStruct(meshDesc);
    nvrhi::rt::AccelStructDesc sceneDesc;
    sceneDesc.debugName = "Scene";
    sceneDesc.isTopLevel = true;
    sceneDesc.topLevelMaxInstances = 1;
    nvrhi::rt::AccelStructHandle scene = device->createAccelStruct(sceneDesc);
    nvrhi::SamplerHandle sampler = device->createSampler(nvrhi::SamplerDesc());
    if (!vertexBuffer || !indexBuffer || !uvBuffer || !settings || !mesh || !scene || !sampler)
        return Fail("create the buffers, structures and sampler");

    // One colour each, see-through in the middle.
    auto addTexture = [&](nvrhi::ICommandList* commands, uint32_t number) {
        nvrhi::TextureDesc desc;
        desc.setWidth(8).setHeight(8).setFormat(nvrhi::Format::RGBA8_UNORM).setDebugName("Surface")
            .enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
        nvrhi::TextureHandle texture = device->createTexture(desc);
        if (!texture)
            return texture;
        const Color color = TextureColor(number);
        std::array<uint8_t, 8 * 8 * 4> pixels;
        for (uint32_t i = 0; i < 64; i++)
        {
            const uint32_t x = i % 8, y = i / 8;
            const bool hole = x >= 3 && x <= 4 && y >= 3 && y <= 4;
            const uint8_t pixel[4] = { color[0], color[1], color[2], uint8_t(hole ? 0 : 255) };
            std::memcpy(&pixels[i * 4], pixel, 4);
        }
        commands->writeTexture(texture, 0, 0, pixels.data(), 8 * 4);
        return texture;
    };

    std::printf("Uploading and building\n");
    nvrhi::CommandListHandle upload = device->createCommandList();
    std::vector<nvrhi::TextureHandle> surfaces;
    upload->open();
    upload->writeBuffer(vertexBuffer, positions, sizeof(positions));
    upload->writeBuffer(indexBuffer, indices, sizeof(indices));
    upload->writeBuffer(uvBuffer, uvs, sizeof(uvs));
    upload->buildBottomLevelAccelStruct(mesh, &geometry, 1);
    nvrhi::rt::InstanceDesc instance;
    instance.instanceMask = 0xFF;
    instance.bottomLevelAS = mesh;
    upload->buildTopLevelAccelStruct(scene, &instance, 1);
    if (!device->writeDescriptorTable(textures, nvrhi::BindingSetItem::RawBuffer_SRV(kUvSlot, uvBuffer)))
        return Fail("put the buffer in the table");
    if (device->writeDescriptorTable(textures, nvrhi::BindingSetItem::RawBuffer_SRV(SlotOf(1), uvBuffer)))
        return Fail("the table took an entry past its size");
    device->resizeDescriptorTable(textures, bindlessDesc.maxCapacity);
    for (uint32_t i = 0; i < kTiles; i++)
    {
        surfaces.push_back(addTexture(upload, i));
        if (!surfaces[i] || !device->writeDescriptorTable(textures, nvrhi::BindingSetItem::Texture_SRV(SlotOf(i), surfaces[i])))
            return Fail("put a texture in the table");
    }
    upload->close();
    if (messages.problems)
        return Fail("problems while recording, so nothing was sent to the GPU");
    device->executeCommandList(upload);

    nvrhi::TextureDesc pictureDesc;
    pictureDesc.setWidth(kWidth).setHeight(kHeight).setFormat(nvrhi::Format::RGBA8_UNORM).setIsUAV(true)
        .setDebugName("Picture").enableAutomaticStateTracking(nvrhi::ResourceStates::UnorderedAccess);
    nvrhi::TextureHandle picture = device->createTexture(pictureDesc);
    if (!picture)
        return Fail("create the picture");
    nvrhi::BindingSetDesc setDesc;
    setDesc.bindings = {
        nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)),
        nvrhi::BindingSetItem::RayTracingAccelStruct(0, scene),
        nvrhi::BindingSetItem::Sampler(0, sampler),
        nvrhi::BindingSetItem::Texture_UAV(0, picture),
        nvrhi::BindingSetItem::ConstantBuffer(1, settings),
    };
    nvrhi::BindingSetHandle bindings = device->createBindingSet(setDesc, layout);
    if (!bindings)
        return Fail("create the binding set");

    struct Turn
    {
        nvrhi::CommandListHandle commands;
        nvrhi::StagingTextureHandle staging;
        int frame = -1; // what it last drew
    } turns[2];
    for (Turn& turn : turns)
    {
        turn.commands = device->createCommandList();
        turn.staging = device->createStagingTexture(pictureDesc, nvrhi::CpuAccessMode::Read);
        if (!turn.commands || !turn.staging)
            return Fail("create the command lists");
    }

    // From kSwapFrame, tile 0's first texture is a new one in a new slot, and its old slot is empty.
    auto textureOf = [](uint32_t frame, uint32_t tile, bool second) {
        const uint32_t number = second ? (tile + 5) % kTiles : tile;
        return number == 0 && frame >= kSwapFrame ? kTiles : number;
    };
    auto slotOf = [](uint32_t number) { return number == kTiles ? kSwappedSlot : SlotOf(number); };

    int wrong = 0;
    auto check = [&](Turn& turn, const char* file) {
        size_t rowPitch = 0;
        const auto* pixels = static_cast<const uint8_t*>(device->mapStagingTexture(turn.staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
        if (!pixels)
            return false;
        const uint32_t frame = uint32_t(turn.frame);
        for (uint32_t tile = 0; tile < kTiles; tile++)
        {
            auto expect = [&](const char* what, uint32_t x, uint32_t y, int texture) {
                const uint8_t* p = pixels + size_t(tile / kColumns * kTileSize + y) * rowPitch + size_t(tile % kColumns * kTileSize + x) * 4;
                bool right = true;
                float wanted[3];
                for (uint32_t c = 0; c < 3; c++)
                {
                    wanted[c] = texture < 0 ? MissGrey(frame) * 255.0f : float(TextureColor(uint32_t(texture))[c]) * Tint(frame, tile, c);
                    right &= std::abs(float(p[c]) - wanted[c]) <= 1.5f;
                }
                if (!right && wrong++ < 12)
                    std::printf("WRONG frame %u tile %u %s: %d %d %d, not %.0f %.0f %.0f\n", frame, tile, what, p[0], p[1], p[2], wanted[0], wanted[1], wanted[2]);
            };
            expect("first texture", 40, 40, int(textureOf(frame, tile, false)));
            expect("second texture", 120, 120, int(textureOf(frame, tile, true)));
            expect("hole", 76, 76, -1);
            expect("outside", 5, 5, -1);
        }
        const bool written = !file || WriteBmp(file, pixels, uint32_t(rowPitch));
        device->unmapStagingTexture(turn.staging);
        return written;
    };

    std::printf("Drawing %u frames\n", kFrames);
    for (uint32_t frame = 0; frame < kFrames; frame++)
    {
        Turn& turn = turns[frame % 2];
        if (gpu == Gpu::Metal && turn.frame >= 0 && !check(turn, nullptr))
            return Fail("read a picture back");
        if (frame == kSwapFrame)
        {
            nvrhi::CommandListHandle swap = device->createCommandList();
            swap->open();
            surfaces.push_back(addTexture(swap, kTiles));
            swap->close();
            device->executeCommandList(swap);
            device->writeDescriptorTable(textures, nvrhi::BindingSetItem::Texture_SRV(kSwappedSlot, surfaces.back()));
        }
        turn.commands->open();
        nvrhi::rt::State state;
        state.shaderTable = table;
        state.bindings = { bindings, textures };
        for (uint32_t tile = 0; tile < kTiles; tile++)
        {
            TileSettings values = {};
            values.offset[0] = tile % kColumns * kTileSize;
            values.offset[1] = tile / kColumns * kTileSize;
            values.firstTexture = slotOf(textureOf(frame, tile, false));
            values.secondTexture = slotOf(textureOf(frame, tile, true));
            for (uint32_t c = 0; c < 3; c++)
                values.tint[c] = Tint(frame, tile, c);
            values.uvBuffer = kUvSlot;
            turn.commands->writeBuffer(settings, &values, sizeof(values));
            if (tile == 0) // the other tiles only write new settings, the way LightingPass does between its steps
            {
                turn.commands->setRayTracingState(state);
                const float grey = MissGrey(frame);
                const Constants constants = { { grey, grey, grey }, 0 };
                turn.commands->setPushConstants(&constants, sizeof(constants));
            }
            nvrhi::rt::DispatchRaysArguments size;
            size.width = size.height = kTileSize;
            turn.commands->dispatchRays(size);
        }
        turn.commands->copyTexture(turn.staging, nvrhi::TextureSlice(), picture, nvrhi::TextureSlice());
        turn.commands->close();
        if (messages.problems)
            return Fail("problems while recording, so this frame wasn't sent to the GPU");
        if (!device->executeCommandList(turn.commands))
            return Fail("run a frame on the GPU");
        turn.frame = int(frame);
        if (frame == kSwapFrame + 2) // no frame that reads the old texture is left once these two have been waited for
        {
            device->waitForIdle();
            device->writeDescriptorTable(textures, nvrhi::BindingSetItem::None(SlotOf(0)));
            surfaces[0] = nullptr;
        }
        device->runGarbageCollection();
    }
    if (gpu == Gpu::None)
    {
        device->waitForIdle();
        std::printf("Every call went through, nothing drawn\n");
        return 0;
    }
    if (!check(turns[kFrames % 2], nullptr) || !check(turns[(kFrames - 1) % 2], output))
        return Fail("read the last pictures back");
    device->waitForIdle();
    std::printf("%u frames, %u places checked in each, %d wrong\n", kFrames, kTiles * 4, wrong);
    return wrong ? 1 : 0;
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
