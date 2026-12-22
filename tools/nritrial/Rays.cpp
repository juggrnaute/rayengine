// Ray traces one triangle with a hole in it through NRI's Metal backend into a texture, copies it back and
// writes a .bmp: acceleration structures, a ray tracing pipeline, a shader binding table, any-hit.
// No window, on purpose: see Offscreen.cpp. The order of the calls follows NRI's own RayTracingTriangle sample.

#include "Common.h"
#include "Extensions/NRIRayTracing.h"

#include <functional>

using namespace trial;

int main(int argc, char** argv)
{
    if (argc != 4 || std::strcmp(argv[1], "--run") != 0)
    {
        std::printf("Nothing drawn. To use the GPU: %s --run <shader folder> <output.bmp>\n", argv[0]);
        return 2;
    }
    alarm(20); // a stuck GPU wait ends the program instead of hanging
    std::setbuf(stdout, nullptr); // each step's line is out before the next starts, should something crash

    // In the order the shader groups below count them, from 1.
    const char* names[] = { "RayGen", "Miss", "ClosestHit", "AnyHit" };
    const nri::StageBits stages[] = { nri::StageBits::RAYGEN_SHADER, nri::StageBits::MISS_SHADER,
                                      nri::StageBits::CLOSEST_HIT_SHADER, nri::StageBits::ANY_HIT_SHADER };
    std::vector<char> code[4];
    nri::ShaderDesc shaders[4] = {};
    for (int i = 0; i < 4; i++)
    {
        code[i] = ReadFile(std::string(argv[2]) + "/" + names[i] + ".dxil");
        shaders[i].stage = stages[i];
        shaders[i].bytecode = code[i].data();
        shaders[i].size = code[i].size();
        shaders[i].entryPointName = names[i];
    }

    nri::AdapterDesc adapter = {};
    uint32_t adapterCount = 1;
    Check(nri::nriEnumerateAdapters(&adapter, adapterCount), "list the GPUs");
    nri::DeviceCreationDesc deviceCreation = {};
    deviceCreation.graphicsAPI = nri::GraphicsAPI::METAL;
    deviceCreation.adapterDesc = &adapter;
    deviceCreation.enableNRIValidation = true;
    nri::Device* device = nullptr;
    Check(nri::nriCreateDevice(deviceCreation, device), "create the device");
    nri::CoreInterface core = {};
    Check(nri::nriGetInterface(*device, NRI_INTERFACE(nri::CoreInterface), &core), "get NRI's functions");
    const nri::DeviceDesc& deviceDesc = core.GetDeviceDesc(*device);
    std::printf("Device: %s, ray tracing tier %d\n", adapter.name, int(deviceDesc.tiers.rayTracing));
    if (deviceDesc.tiers.rayTracing == 0)
        return 1;
    nri::RayTracingInterface rays = {};
    Check(nri::nriGetInterface(*device, NRI_INTERFACE(nri::RayTracingInterface), &rays), "get NRI's ray tracing functions");
    nri::Queue* queue = nullptr;
    Check(core.GetQueue(*device, nri::QueueType::GRAPHICS, 0, queue), "get the queue");

    // Records, submits and waits, one job at a time.
    auto submit = [&](const char* what, nri::DescriptorPool* pool, const std::function<void(nri::CommandBuffer&)>& record) {
        std::printf("%s\n", what);
        nri::CommandAllocator* allocator = nullptr;
        Check(core.CreateCommandAllocator(*queue, allocator), "create the command allocator");
        nri::CommandBuffer* commands = nullptr;
        Check(core.CreateCommandBuffer(*allocator, commands), "create the command buffer");
        Check(core.BeginCommandBuffer(*commands, pool), "begin recording");
        record(*commands);
        Check(core.EndCommandBuffer(*commands), "end recording");
        nri::QueueSubmitDesc desc = {};
        desc.commandBuffers = &commands;
        desc.commandBufferNum = 1;
        Check(core.QueueSubmit(*queue, desc), what);
        Check(core.QueueWaitIdle(queue), "wait for the GPU");
        core.DestroyCommandBuffer(commands);
        core.DestroyCommandAllocator(allocator);
    };
    auto createBuffer = [&](uint64_t size, nri::BufferUsageBits usage, nri::MemoryLocation memory) {
        nri::BufferDesc desc = {};
        desc.size = size;
        desc.usage = usage;
        nri::Buffer* buffer = nullptr;
        Check(core.CreateCommittedBuffer(*device, memory, 0.0f, desc, buffer), "create a buffer");
        return buffer;
    };
    auto fill = [&](nri::Buffer* buffer, const void* data, size_t size) {
        void* mapped = core.MapBuffer(*buffer, 0, size);
        if (!mapped)
        {
            std::fprintf(stderr, "FAILED: map a buffer\n");
            std::exit(1);
        }
        std::memcpy(mapped, data, size);
        core.UnmapBuffer(*buffer);
    };

    std::printf("Making the pipeline (converts the shaders)\n");
    nri::DescriptorRangeDesc ranges[2] = {};
    ranges[0].baseRegisterIndex = 0;
    ranges[0].descriptorNum = 1;
    ranges[0].descriptorType = nri::DescriptorType::STORAGE_TEXTURE;
    ranges[0].shaderStages = nri::StageBits::RAYGEN_SHADER;
    ranges[1].baseRegisterIndex = 1;
    ranges[1].descriptorNum = 1;
    ranges[1].descriptorType = nri::DescriptorType::ACCELERATION_STRUCTURE;
    ranges[1].shaderStages = nri::StageBits::RAYGEN_SHADER;
    nri::DescriptorSetDesc setDesc = {};
    setDesc.ranges = ranges;
    setDesc.rangeNum = 2;
    nri::PipelineLayoutDesc layoutDesc = {};
    layoutDesc.descriptorSets = &setDesc;
    layoutDesc.descriptorSetNum = 1;
    layoutDesc.shaderStages = nri::StageBits::RAYGEN_SHADER;
    nri::PipelineLayout* layout = nullptr;
    Check(core.CreatePipelineLayout(*device, layoutDesc, layout), "create the pipeline layout");
    nri::DescriptorPoolDesc poolDesc = {};
    Check(nri::nriAccumulateDescriptorPoolDesc(poolDesc, setDesc, 1, 0), "size the descriptor pool");
    nri::DescriptorPool* pool = nullptr;
    Check(core.CreateDescriptorPool(*device, poolDesc, pool), "create the descriptor pool");
    nri::DescriptorSet* set = nullptr;
    Check(core.AllocateDescriptorSets(*pool, *layout, 0, &set, 1, 0), "allocate the descriptor set");

    nri::ShaderLibraryDesc library = { shaders, 4 };
    const nri::ShaderGroupDesc groups[] = { { { 1 } }, { { 2 } }, { { 3, 4 } } }; // ray generation, miss, hit with any-hit
    nri::RayTracingPipelineDesc pipelineDesc = {};
    pipelineDesc.pipelineLayout = layout;
    pipelineDesc.shaderLibrary = &library;
    pipelineDesc.shaderGroups = groups;
    pipelineDesc.shaderGroupNum = 3;
    pipelineDesc.recursionMaxDepth = 1;
    pipelineDesc.rayPayloadMaxSize = 3 * sizeof(float);
    pipelineDesc.rayHitAttributeMaxSize = 2 * sizeof(float);
    nri::Pipeline* pipeline = nullptr;
    Check(rays.CreateRayTracingPipeline(*device, pipelineDesc, pipeline), "create the ray tracing pipeline");

    // The triangle. Not marked opaque, so the any-hit shader runs.
    const float positions[] = { -0.8f, -0.7f, 0.0f, 0.0f, 0.8f, 0.0f, 0.8f, -0.7f, 0.0f };
    const uint16_t indices[] = { 0, 1, 2 };
    uint8_t geometryData[sizeof(positions) + sizeof(indices)];
    std::memcpy(geometryData, positions, sizeof(positions));
    std::memcpy(geometryData + sizeof(positions), indices, sizeof(indices));
    nri::Buffer* geometryBuffer = createBuffer(sizeof(geometryData), nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT, nri::MemoryLocation::HOST_UPLOAD);
    fill(geometryBuffer, geometryData, sizeof(geometryData));
    nri::BottomLevelGeometryDesc geometry = {};
    geometry.type = nri::BottomLevelGeometryType::TRIANGLES;
    geometry.triangles.vertexBuffer = geometryBuffer;
    geometry.triangles.vertexNum = 3;
    geometry.triangles.vertexStride = 3 * sizeof(float);
    geometry.triangles.vertexFormat = nri::Format::RGB32_SFLOAT;
    geometry.triangles.indexBuffer = geometryBuffer;
    geometry.triangles.indexOffset = sizeof(positions);
    geometry.triangles.indexNum = 3;
    geometry.triangles.indexType = nri::IndexType::UINT16;

    auto createStructure = [&](nri::AccelerationStructureType type, const nri::BottomLevelGeometryDesc* geometries) {
        nri::AccelerationStructureDesc desc = {};
        desc.type = type;
        desc.flags = nri::AccelerationStructureBits::PREFER_FAST_TRACE;
        desc.geometries = geometries;
        desc.geometryOrInstanceNum = 1;
        nri::AccelerationStructure* structure = nullptr;
        Check(rays.CreateCommittedAccelerationStructure(*device, nri::MemoryLocation::DEVICE, 0.0f, desc, structure), "create an acceleration structure");
        return structure;
    };
    nri::AccelerationStructure* mesh = createStructure(nri::AccelerationStructureType::BOTTOM_LEVEL, &geometry);
    nri::AccelerationStructure* scene = createStructure(nri::AccelerationStructureType::TOP_LEVEL, nullptr);
    nri::Buffer* meshScratch = createBuffer(rays.GetAccelerationStructureBuildScratchBufferSize(*mesh), nri::BufferUsageBits::SCRATCH, nri::MemoryLocation::DEVICE);
    nri::Buffer* sceneScratch = createBuffer(rays.GetAccelerationStructureBuildScratchBufferSize(*scene), nri::BufferUsageBits::SCRATCH, nri::MemoryLocation::DEVICE);

    submit("Building the mesh's acceleration structure", nullptr, [&](nri::CommandBuffer& commands) {
        nri::BuildBottomLevelAccelerationStructureDesc desc = {};
        desc.dst = mesh;
        desc.geometries = &geometry;
        desc.geometryNum = 1;
        desc.scratchBuffer = meshScratch;
        rays.CmdBuildBottomLevelAccelerationStructures(commands, &desc, 1);
    });

    nri::TopLevelInstance instance = {};
    instance.transform[0][0] = instance.transform[1][1] = instance.transform[2][2] = 1.0f;
    instance.mask = 0xFF;
    instance.accelerationStructureHandle = rays.GetAccelerationStructureHandle(*mesh);
    nri::Buffer* instanceBuffer = createBuffer(sizeof(instance), nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT, nri::MemoryLocation::HOST_UPLOAD);
    fill(instanceBuffer, &instance, sizeof(instance));
    submit("Building the scene's acceleration structure", nullptr, [&](nri::CommandBuffer& commands) {
        nri::BuildTopLevelAccelerationStructureDesc desc = {};
        desc.dst = scene;
        desc.instanceNum = 1;
        desc.instanceBuffer = instanceBuffer;
        desc.scratchBuffer = sceneScratch;
        rays.CmdBuildTopLevelAccelerationStructures(commands, &desc, 1);
    });

    const nri::ShaderRecord missRecord = { 1, nullptr };
    const nri::ShaderRecord hitRecord = { 2, nullptr };
    nri::ShaderBindingTableDesc tableDesc = {};
    tableDesc.raygen = { 0, nullptr };
    tableDesc.miss = { &missRecord, 1 };
    tableDesc.hit = { &hitRecord, 1 };
    nri::ShaderBindingTableLayout tableLayout = {};
    Check(rays.GetShaderBindingTableLayout(*device, tableDesc, tableLayout), "lay out the shader table");
    std::vector<uint8_t> tableData(tableLayout.size);
    Check(rays.WriteShaderBindingTable(*pipeline, tableDesc, tableData.size(), tableData.data()), "write the shader table");
    nri::Buffer* tableUpload = createBuffer(tableLayout.size, nri::BufferUsageBits::NONE, nri::MemoryLocation::HOST_UPLOAD);
    fill(tableUpload, tableData.data(), tableData.size());
    nri::Buffer* table = createBuffer(tableLayout.size, nri::BufferUsageBits::SHADER_BINDING_TABLE, nri::MemoryLocation::DEVICE);

    const nri::Format format = nri::Format::RGBA8_UNORM;
    nri::TextureDesc textureDesc = {};
    textureDesc.type = nri::TextureType::TEXTURE_2D;
    textureDesc.usage = nri::TextureUsageBits::SHADER_RESOURCE_STORAGE;
    textureDesc.format = format;
    textureDesc.width = nri::Dim_t(kWidth);
    textureDesc.height = nri::Dim_t(kHeight);
    textureDesc.depth = 1;
    textureDesc.mipNum = 1;
    textureDesc.layerNum = 1;
    textureDesc.sampleNum = 1;
    nri::Texture* texture = nullptr;
    Check(core.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 0.0f, textureDesc, texture), "create the texture");
    nri::TextureViewDesc viewDesc = {};
    viewDesc.texture = texture;
    viewDesc.type = nri::TextureView::STORAGE_TEXTURE;
    viewDesc.format = format;
    nri::Descriptor* textureView = nullptr;
    Check(core.CreateTextureView(viewDesc, textureView), "create the texture's view");
    nri::Descriptor* sceneView = nullptr;
    Check(rays.CreateAccelerationStructureDescriptor(*scene, sceneView), "create the scene's view");
    const nri::UpdateDescriptorRangeDesc updates[] = { { set, 0, 0, &textureView, 1 }, { set, 1, 0, &sceneView, 1 } };
    core.UpdateDescriptorRanges(updates, 2);

    const uint32_t rowPitch = Align(kWidth * 4, deviceDesc.memoryAlignment.uploadBufferTextureRow);
    const uint32_t slicePitch = Align(rowPitch * kHeight, deviceDesc.memoryAlignment.uploadBufferTextureSlice);
    nri::Buffer* readback = createBuffer(slicePitch, nri::BufferUsageBits::NONE, nri::MemoryLocation::HOST_READBACK);

    submit("Tracing", pool, [&](nri::CommandBuffer& commands) {
        nri::BufferBarrierDesc tableBarrier = {};
        tableBarrier.buffer = table;
        tableBarrier.after = { nri::AccessBits::COPY_DESTINATION };
        nri::BarrierDesc barrier = {};
        barrier.buffers = &tableBarrier;
        barrier.bufferNum = 1;
        core.CmdBarrier(commands, barrier);
        core.CmdCopyBuffer(commands, *table, 0, *tableUpload, 0, tableLayout.size);

        tableBarrier.before = tableBarrier.after;
        tableBarrier.after = { nri::AccessBits::SHADER_BINDING_TABLE };
        nri::TextureBarrierDesc textureBarrier = {};
        textureBarrier.texture = texture;
        textureBarrier.after = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE };
        textureBarrier.mipNum = 1;
        textureBarrier.layerNum = 1;
        barrier.textures = &textureBarrier;
        barrier.textureNum = 1;
        core.CmdBarrier(commands, barrier);

        core.CmdSetPipelineLayout(commands, nri::BindPoint::RAY_TRACING, *layout);
        core.CmdSetPipeline(commands, *pipeline);
        const nri::SetDescriptorSetDesc setSet = { 0, set };
        core.CmdSetDescriptorSet(commands, setSet);
        nri::DispatchRaysDesc dispatch = {};
        dispatch.raygenShaderRecord = { table, tableLayout.raygen.offset, tableLayout.raygen.size, tableLayout.raygen.stride };
        dispatch.missShaderBindingTable = { table, tableLayout.miss.offset, tableLayout.miss.size, tableLayout.miss.stride };
        dispatch.hitShaderBindingTable = { table, tableLayout.hit.offset, tableLayout.hit.size, tableLayout.hit.stride };
        dispatch.width = kWidth;
        dispatch.height = kHeight;
        dispatch.depth = 1;
        rays.CmdDispatchRays(commands, dispatch);

        barrier.bufferNum = 0;
        textureBarrier.before = textureBarrier.after;
        textureBarrier.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE };
        core.CmdBarrier(commands, barrier);
        nri::TextureDataLayoutDesc dataLayout = {};
        dataLayout.rowPitch = rowPitch;
        dataLayout.slicePitch = slicePitch;
        nri::TextureRegionDesc region = {};
        region.width = nri::Dim_t(kWidth);
        region.height = nri::Dim_t(kHeight);
        region.depth = 1;
        core.CmdReadbackTextureToBuffer(commands, *readback, dataLayout, *texture, region);
    });

    int exitCode = 1;
    if (const auto* pixels = static_cast<const uint8_t*>(core.MapBuffer(*readback, 0, nri::WHOLE_SIZE)))
    {
        auto at = [&](uint32_t x, uint32_t y) { return pixels + size_t(y) * rowPitch + size_t(x) * 4; };
        auto isMiss = [](const uint8_t* p) { return p[0] == p[1] && p[1] == p[2] && p[0] > 15 && p[0] < 40; };
        // The closest-hit's three colours add up to one, give or take rounding.
        auto isHit = [](const uint8_t* p) { const int sum = p[0] + p[1] + p[2]; return sum > 250 && sum < 260; };
        const uint8_t* corner = at(2, 2);
        const uint8_t* solid = at(kWidth / 2, 90);  // near the triangle's top
        const uint8_t* hole = at(kWidth / 2, 288);  // its middle, where the any-hit shader ignores the hit
        const bool missRight = isMiss(corner), hitRight = isHit(solid), holeRight = isMiss(hole);
        std::printf("Miss %s (%d %d %d)\n", missRight ? "right" : "WRONG", corner[0], corner[1], corner[2]);
        std::printf("Closest hit %s (%d %d %d)\n", hitRight ? "right" : "WRONG", solid[0], solid[1], solid[2]);
        std::printf("Any-hit's hole %s (%d %d %d)\n", holeRight ? "right" : "WRONG", hole[0], hole[1], hole[2]);
        const bool written = WriteBmp(argv[3], pixels, rowPitch);
        core.UnmapBuffer(*readback);
        exitCode = missRight && hitRight && holeRight && written ? 0 : 1;
        std::printf("%s: %s\n", exitCode == 0 ? "PASSED" : "FAILED", argv[3]);
    }
    else
        std::fprintf(stderr, "FAILED: can't read the picture back\n");

    core.DestroyDescriptor(sceneView);
    core.DestroyDescriptor(textureView);
    core.DestroyTexture(texture);
    for (nri::Buffer* buffer : { readback, table, tableUpload, instanceBuffer, sceneScratch, meshScratch, geometryBuffer })
        core.DestroyBuffer(buffer);
    rays.DestroyAccelerationStructure(scene);
    rays.DestroyAccelerationStructure(mesh);
    core.DestroyPipeline(pipeline);
    core.DestroyDescriptorPool(pool);
    core.DestroyPipelineLayout(layout);
    nri::nriDestroyDevice(device);
    return exitCode;
}
