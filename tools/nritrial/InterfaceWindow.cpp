// The Mac's window (src/render/mac/MacDeviceManager) with a small interface in it: a menu, a panel, a button to click and
// a box to type in. Closes by itself after 20 seconds, or by its close button.
// OPENS A WINDOW: only with the author's OK for that run, with work saved.

#include "TrialMessages.h"
#include "render/mac/MacDeviceManager.h"

#include <donut/app/imgui_renderer.h>
#include <donut/core/vfs/VFS.h>
#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <unistd.h>

using ray::mac::Gpu;
using ray::mac::MacDeviceManager;

namespace
{
constexpr double kSeconds = 20.0;

class Interface final : public donut::app::ImGui_Renderer
{
public:
    using ImGui_Renderer::ImGui_Renderer;

    int clicks = 0;
    int frames = 0;

    void Animate(float seconds) override { ImGui_Renderer::Animate(std::max(seconds, 0.0001f)); }
    void Render(nvrhi::IFramebuffer* framebuffer) override
    {
        nvrhi::CommandListHandle commands = GetDevice()->createCommandList();
        commands->open();
        commands->clearTextureFloat(framebuffer->getDesc().colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::Color(0.1f, 0.1f, 0.1f, 1.0f));
        commands->close();
        GetDevice()->executeCommandList(commands);
        ImGui_Renderer::Render(framebuffer);
        frames++;
    }

protected:
    void buildUI() override
    {
        float scale = 1, scaleY = 1;
        GetDeviceManager()->GetDPIScaleInfo(scale, scaleY);
        int width = 0, height = 0;
        GetDeviceManager()->GetWindowDimensions(width, height);
        ImGui::PushFont(GetDefaultFont()->GetScaledFont());
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                ImGui::MenuItem("Nothing here");
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        ImGui::SetNextWindowPos({ 40 * scale, 60 * scale }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({ 480 * scale, 260 * scale }, ImGuiCond_FirstUseEver);
        ImGui::Begin("Panel", nullptr, ImGuiWindowFlags_NoSavedSettings);
        ImGui::Text("The Mac's window: %d x %d pixels, %.1f to a point", width, height, scale);
        if (ImGui::Button("Click me"))
            clicks++;
        ImGui::SameLine();
        ImGui::Text("clicked %d times", clicks);
        ImGui::InputText("Type here", m_typed, sizeof(m_typed));
        // Should be plain red, green and blue, in that order: a check that the window's colours aren't swapped.
        const float side = 40 * scale;
        for (const ImVec4& colour : { ImVec4(1, 0, 0, 1), ImVec4(0, 1, 0, 1), ImVec4(0, 0, 1, 1) })
        {
            ImGui::PushID(&colour);
            ImGui::ColorButton("Colour", colour, ImGuiColorEditFlags_NoTooltip, { side, side });
            ImGui::PopID();
            ImGui::SameLine();
        }
        ImGui::Text("red, green, blue");
        ImGui::End();
        ImGui::PopFont();
    }

private:
    char m_typed[64] = {};
};
}

int main(int argc, char** argv)
{
    const bool dry = argc == 2 && std::strcmp(argv[1], "--dry-run") == 0;
    if (!dry && (argc != 2 || std::strcmp(argv[1], "--open-window") != 0))
    {
        std::printf("Nothing opened.\nTo check the calls with no window and no GPU: %s --dry-run\n"
                    "To open a window for %.0f seconds: %s --open-window\n", argv[0], kSeconds, argv[0]);
        return 2;
    }
    alarm(40); // a stuck GPU wait ends the program instead of hanging
    std::setbuf(stdout, nullptr);

    trial::Messages messages;
    MacDeviceManager manager(dry ? Gpu::None : Gpu::Metal);
    donut::app::DeviceCreationParameters params; // as the editor's
    params.swapChainFormat = nvrhi::Format::RGBA8_UNORM;
    params.enablePerMonitorDPI = true;
    params.supportExplicitDisplayScaling = true;
    params.enableNvrhiValidationLayer = true;
    params.vsyncEnabled = true;
    params.messageCallback = &messages;
    if (!(dry ? manager.CreateHeadlessDevice(params) : manager.OpenWindow(params, "RayEngine: the Mac's window, a test")))
        return trial::Fail("open the window");

    bool failed = false;
    {
        auto files = std::make_shared<donut::vfs::RootFileSystem>();
        files->mount("/shaders/donut", std::filesystem::path(RAY_DONUT_SHADERS));
        Interface interface(&manager);
        ImGui::GetIO().IniFilename = nullptr;
        if (!interface.Init(std::make_shared<donut::engine::ShaderFactory>(manager.GetDevice(), files, "/shaders")))
            return trial::Fail("set up the interface");
        manager.AddRenderPassToBack(&interface);
        if (dry)
        {
            // Two sizes: a window is resized as it's used.
            failed = !manager.RunUnseen(5, 1280, 720) || !manager.RunUnseen(5, 800, 600) || interface.frames != 10;
            std::printf("%d frames went through, nothing shown\n", interface.frames);
        }
        else
        {
            const double start = glfwGetTime();
            manager.m_callbacks.beforeFrame = [&](donut::app::DeviceManager& m, uint32_t) {
                if (glfwGetTime() - start > kSeconds)
                    glfwSetWindowShouldClose(m.GetWindow(), GLFW_TRUE);
            };
            manager.RunWindow();
            const double seconds = glfwGetTime() - start;
            usleep(200000); // the last frames' reports
            const uint64_t shown = manager.FramesOnScreen();
            std::printf("%d frames drawn, %llu reached the screen in %.1f s; %d clicks\n", interface.frames, (unsigned long long)shown, seconds, interface.clicks);
            failed = shown == 0;
        }
        manager.RemoveRenderPass(&interface);
    }
    manager.Shutdown();
    failed = failed || messages.problems;
    std::printf("%s (%d problems reported)\n", failed ? "FAILED" : "PASSED", messages.problems);
    return failed ? 1 : 0;
}
