// The editor's kind of interface through NVRHI on NRI: Donut's own Dear ImGui drawing and its common passes, unchanged.
// Each frame a compute pass fills an image, a panel shows it beside a menu and text, and the finished picture is copied
// to a second one, as it will be for the window. No window here.

#include "Common.h"
#include "TrialMessages.h"
#include "render/mac/NriBackend.h"

#include <donut/app/imgui_nvrhi.h>
#include <donut/core/vfs/VFS.h>
#include <donut/engine/CommonRenderPasses.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/utils.h>
#include <nvrhi/validation.h>

using namespace trial;
using ray::mac::Gpu;

namespace
{
constexpr int kFrames = 6;
constexpr int kFramesAhead = 2; // frames handed over before waiting for the oldest, as Donut's window does
constexpr uint32_t kImage = 128;
constexpr float kPanelX = 40, kPanelY = 60, kPanelWidth = 400, kPanelHeight = 300;

struct Picture
{
    const uint8_t* pixels;
    size_t rowPitch;
    const uint8_t* At(int x, int y) const { return pixels + size_t(y) * rowPitch + size_t(x) * 4; }
};

ImVec2 g_imageAt; // where the panel put the image

void BuildInterface(nvrhi::ITexture* image)
{
    ImGui::NewFrame();
    if (ImGui::BeginMainMenuBar())
    {
        for (const char* menu : { "File", "Edit", "Help" })
            if (ImGui::BeginMenu(menu))
                ImGui::EndMenu();
        ImGui::EndMainMenuBar();
    }
    ImGui::SetNextWindowPos({ kPanelX, kPanelY });
    ImGui::SetNextWindowSize({ kPanelWidth, kPanelHeight });
    ImGui::Begin("Panel", nullptr, ImGuiWindowFlags_NoSavedSettings);
    ImGui::Text("Drawn by NVRHI on NRI");
    g_imageAt = ImGui::GetCursorScreenPos();
    ImGui::Image(ImTextureRef(image), { float(kImage), float(kImage) });
    ImGui::Button("A button");
    for (int i = 0; i < 20; i++) // more than fits: the panel's edge must cut it off
        ImGui::Text("Line %d", i);
    ImGui::End();
    ImGui::Render();
}

bool Near(const uint8_t* pixel, int r, int g, int b)
{
    return std::abs(pixel[0] - r) <= 3 && std::abs(pixel[1] - g) <= 3 && std::abs(pixel[2] - b) <= 3;
}

bool Look(const Picture& picture, float blue)
{
    int wrong = 0;
    auto expect = [&](bool right, const char* what) {
        if (!right)
        {
            std::fprintf(stderr, "Wrong: %s\n", what);
            wrong++;
        }
    };
    expect(Near(picture.At(600, 440), 26, 26, 26), "the background");
    for (int y = 4; y < int(kImage); y += 24)
        for (int x = 4; x < int(kImage); x += 24)
        {
            const float red = (float(x) + 0.5f) / kImage, green = (float(y) + 0.5f) / kImage;
            expect(Near(picture.At(int(g_imageAt.x) + x, int(g_imageAt.y) + y), int(red * 255), int(green * 255), int(blue * 255)), "the image in the panel");
        }
    int bright = 0; // the line of text above the image
    for (int y = int(g_imageAt.y) - 18; y < int(g_imageAt.y) - 4; y++)
        for (int x = int(g_imageAt.x); x < int(g_imageAt.x) + 150; x++)
            bright += picture.At(x, y)[0] > 180;
    expect(bright > 100 && bright < 1200, "the text");
    for (int x = int(kPanelX); x < int(kPanelX + kPanelWidth); x += 7)
        expect(Near(picture.At(x, int(kPanelY + kPanelHeight) + 6), 26, 26, 26), "what's below the panel's edge");
    return wrong == 0;
}

int Draw(Gpu gpu, Messages& messages, const std::string& shaderFolder, const char* output)
{
    nvrhi::DeviceHandle nriDevice = ray::mac::CreateNriDevice(gpu, &messages);
    if (!nriDevice)
        return Fail("create the device");
    nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(nriDevice);

    auto files = std::make_shared<donut::vfs::RootFileSystem>();
    files->mount("/shaders/donut", std::filesystem::path(RAY_DONUT_SHADERS));
    auto shaders = std::make_shared<donut::engine::ShaderFactory>(device, files, "/shaders");
    donut::engine::CommonRenderPasses passes(device, shaders);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = { float(kWidth), float(kHeight) };
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    bool looksRight = true;
    {
        donut::app::ImGui_NVRHI interface;
        if (!interface.init(device, shaders) || !interface.updateFontTexture())
            return Fail("set up the interface");

        nvrhi::TextureDesc desc;
        desc.setWidth(kWidth).setHeight(kHeight).setFormat(nvrhi::Format::RGBA8_UNORM).setIsRenderTarget(true)
            .setDebugName("Interface").enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget);
        nvrhi::TextureHandle drawn = device->createTexture(desc);
        nvrhi::TextureHandle shown = device->createTexture(desc.setDebugName("Shown"));
        nvrhi::StagingTextureHandle staging = device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        nvrhi::TextureDesc imageDesc;
        imageDesc.setWidth(kImage).setHeight(kImage).setFormat(nvrhi::Format::RGBA8_UNORM).setIsUAV(true).setDebugName("Image")
            .enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
        nvrhi::TextureHandle image = device->createTexture(imageDesc);
        if (!drawn || !shown || !staging || !image)
            return Fail("create the textures");
        nvrhi::FramebufferHandle drawnTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(drawn));
        nvrhi::FramebufferHandle shownTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(shown));

        const std::vector<char> code = ReadFile(shaderFolder + "/InterfaceFill.dxil");
        nvrhi::ShaderHandle fill = device->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Compute).setEntryName("Fill"),
            code.data(), code.size());
        nvrhi::BufferHandle settings = device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(16, "Settings", 16));
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = { nvrhi::BindingLayoutItem::VolatileConstantBuffer(0), nvrhi::BindingLayoutItem::Texture_UAV(0) };
        nvrhi::BindingLayoutHandle layout = device->createBindingLayout(layoutDesc);
        nvrhi::BindingSetDesc setDesc;
        setDesc.bindings = { nvrhi::BindingSetItem::ConstantBuffer(0, settings), nvrhi::BindingSetItem::Texture_UAV(0, image) };
        nvrhi::BindingSetHandle set = device->createBindingSet(setDesc, layout);
        nvrhi::ComputePipelineHandle pipeline = device->createComputePipeline(nvrhi::ComputePipelineDesc().setComputeShader(fill).addBindingLayout(layout));
        nvrhi::CommandListHandle commands = device->createCommandList();
        if (!drawnTarget || !shownTarget || !fill || !settings || !layout || !set || !pipeline || !commands)
            return Fail("create the passes");

        nvrhi::EventQueryHandle done[kFramesAhead];
        for (nvrhi::EventQueryHandle& query : done)
            query = device->createEventQuery();
        float blue = 0;
        for (int frame = 0; frame < kFrames; frame++)
        {
            nvrhi::IEventQuery* query = done[frame % kFramesAhead];
            if (frame >= kFramesAhead)
                device->waitEventQuery(query);
            device->resetEventQuery(query);

            blue = float(frame) / (kFrames - 1);
            const float values[4] = { blue, 0, 0, 0 };
            commands->open();
            commands->writeBuffer(settings, values, sizeof(values));
            nvrhi::ComputeState compute;
            compute.setPipeline(pipeline).addBindingSet(set);
            commands->setComputeState(compute);
            commands->dispatch(kImage / 8, kImage / 8);
            commands->clearTextureFloat(drawn, nvrhi::AllSubresources, nvrhi::Color(0.1f, 0.1f, 0.1f, 1.0f));
            commands->close();
            device->executeCommandList(commands);

            BuildInterface(image);
            if (!interface.render(drawnTarget))
                return Fail("draw the interface");

            commands->open(); // again in the same frame: the GPU may still be on the first one
            passes.BlitTexture(commands, shownTarget, drawn);
            if (frame == kFrames - 1)
                commands->copyTexture(staging, nvrhi::TextureSlice(), shown, nvrhi::TextureSlice());
            commands->close();
            device->executeCommandList(commands);
            device->setEventQuery(query, nvrhi::CommandQueue::Graphics);
            device->runGarbageCollection();
        }
        if (!device->waitForIdle())
            return Fail("wait for the GPU");

        if (gpu == Gpu::None)
            std::printf("Every call went through, nothing drawn\n");
        else
        {
            Picture picture = {};
            picture.pixels = static_cast<const uint8_t*>(
                device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &picture.rowPitch));
            if (!picture.pixels)
                return Fail("read the picture back");
            looksRight = Look(picture, blue);
            looksRight = WriteBmp(output, picture.pixels, uint32_t(picture.rowPitch)) && looksRight;
            device->unmapStagingTexture(staging);
        }
    }
    ImGui::DestroyContext();
    return looksRight && !messages.problems ? 0 : 1;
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

    Messages messages;
    int exitCode = Draw(dry ? Gpu::None : Gpu::Metal, messages, argv[2], dry ? nullptr : argv[3]);
    if (messages.problems) // some only show up as things are destroyed
        exitCode = 1;
    std::printf("%s (%d problems reported)\n", exitCode == 0 ? "PASSED" : "FAILED", messages.problems);
    return exitCode;
}
