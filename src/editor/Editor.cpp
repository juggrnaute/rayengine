// RayEngine - the editor: frame, menus, docked layout and shortcuts.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "editor/Menus.h"
#ifdef __APPLE__
#include "editor/MenuBarMac.h"
#endif
#include "SystemWords.h"
#include "editor/DeleteKey.h"
#include "BuildPaths.h"
#include "ProgramFolder.h"
#include "project/RecentProjects.h"

#include <cmath>

#include "LogFile.h"
#include "project/ThirdParty.h"
#include "TrademarkText.h"

#include "Options.h"
#include "Viewer.h"
#include "WindowDevice.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "editor/GraphicsHelp.h"
#include "play/GameCamera.h"
#include "scene/Components.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <donut/core/vfs/VFS.h>
#include <GLFW/glfw3.h>
#include <imgui_internal.h>   // DockBuilder: the default layout
#include <ImGuizmo.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

using namespace donut;
using namespace donut::math;

namespace ray
{
    // Window names: also how the saved layout refers to them, so they must not change.
    static const char* kScene = "Scene";
    static const char* kHierarchy = "Hierarchy";
    static const char* kInspector = "Inspector";
    static const char* kConsole = "Console";
    static const char* kStats = "Stats";
    static const char* kExplorer = "Explorer";

    Editor::Editor(app::DeviceManager* deviceManager, Viewer& viewer, ConsoleLog& console, const Options& options)
        : ImGui_Renderer(deviceManager), m_viewer(viewer), m_showStats(options.showStats), m_console(console)
    {
        m_developerMenus = options.developerMenus;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        m_viewer.SetGameDebugDrawing(true);   // (ray::Debug: drawn over the Scene panel while playing)
    }

    // The default panel layout's version. Raise it whenever DockLayout's default changes: saved
    // layouts from an older version are replaced by the new default once, so nobody has to find
    // View > Reset Panel Layout after an update. Stored in the layout file as [RayEngine][Layout].
    static constexpr int kLayoutVersion = 3;   // 3: Explorer, Console and Stats as tabs of one panel, Explorer in front

    // The editor's own lines in the layout file ([RayEngine][Layout]): the default layout's version,
    // and personal view choices (grouping the Hierarchy by prefab).
    static void RegisterEditorSettings(Editor::Prefs* prefs)
    {
        ImGuiSettingsHandler handler;
        handler.TypeName = "RayEngine";
        handler.TypeHash = ImHashStr("RayEngine");
        handler.UserData = prefs;
        handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler* h, const char* name) -> void* {
            return std::strcmp(name, "Layout") == 0 ? h->UserData : nullptr;
        };
        handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void* entry, const char* line) {
            Editor::Prefs& read = *static_cast<Editor::Prefs*>(entry);
            int value = 0;
            if (std::sscanf(line, "Version=%d", &value) == 1)
                read.layoutVersion = value;
            if (std::sscanf(line, "GroupByPrefab=%d", &value) == 1)
                read.groupByPrefab = value != 0;
            if (std::sscanf(line, "SceneStats=%d", &value) == 1)
                read.sceneStats = value != 0;
            if (std::sscanf(line, "Agents=%d", &value) == 1)
                read.agents = value != 0;
            if (std::sscanf(line, "AgentsLookOnly=%d", &value) == 1)
                read.agentsLookOnly = value != 0;
            if (std::sscanf(line, "AgentPort=%d", &value) == 1 && value > 0 && value < 65536)
                read.agentPort = value;
            if (std::sscanf(line, "Bounces=%d", &value) == 1)
                read.bounces = std::clamp(value, 0, 4);
            // (Saved as "Upscale" since the default became Balanced, 2026-10-20: the older
            // "Resolution" line, Native everywhere it was never chosen, is ignored once.)
            if (std::sscanf(line, "Upscale=%d", &value) == 1)
                read.resolution = std::clamp(value, 0, 3);
            if (std::sscanf(line, "ResolutionScale=%d", &value) == 1)
                read.resolutionScale = std::clamp(value, 50, 100);
            // (A new name since every two seconds became the default, 2026-11-10: the old key held
            // every second for everyone who had never chosen.)
            if (std::sscanf(line, "CloudRedrawEvery=%d", &value) == 1)
                read.cloudRedraw = std::clamp(value, 1, 2);
            if (std::sscanf(line, "FogQuality=%d", &value) == 1)
                read.fogQuality = std::clamp(value, 0, 3);
            if (std::sscanf(line, "LightPicking=%d", &value) == 1)
                read.lightPicking = int(ClampedLightSamples(uint32_t(std::max(value, 0))));
            if (std::sscanf(line, "TextureQuality=%d", &value) == 1)
                read.textureQuality = std::clamp(value, 0, 2);
            if (std::sscanf(line, "Muted=%d", &value) == 1)
                read.muted = value != 0;
            // (BounceReuseOverTime= and BounceReuseFromNeighbours=, 2026-11-05 to 11-07, are left: bounce
            // light's reuse is a debug switch now, off when the editor starts.)
            // (A SmokeDetail= from before 2026-11-02 is left: the smoke is always at its finest now.)
            if (std::sscanf(line, "GraphicsSettings=%d", &value) == 1)
                read.graphicsSettings = value != 0;
            if (std::sscanf(line, "ImportJustCopy=%d", &value) == 1)
                read.importJustCopy = value != 0;
            if (std::sscanf(line, "ShowMissingSources=%d", &value) == 1)
                read.showMissingSources = value != 0;
        };
        handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* h, ImGuiTextBuffer* out) {
            const Editor::Prefs& prefs = *static_cast<const Editor::Prefs*>(h->UserData);
            // (The version as read until DockLayout has put the current default in place: closed while
            // loading, an older layout still gets its one-time reset next time.)
            out->appendf("[RayEngine][Layout]\nVersion=%d\nGroupByPrefab=%d\nBounces=%d\nUpscale=%d\nCloudRedrawEvery=%d\nFogQuality=%d\nGraphicsSettings=%d\nSceneStats=%d\nAgents=%d\nAgentPort=%d\nAgentsLookOnly=%d\nResolutionScale=%d\nTextureQuality=%d\nMuted=%d\nImportJustCopy=%d\nShowMissingSources=%d\nLightPicking=%d\n\n",
                prefs.layoutVersion, prefs.groupByPrefab ? 1 : 0, prefs.bounces, prefs.resolution, prefs.cloudRedraw, prefs.fogQuality,
                prefs.graphicsSettings ? 1 : 0, prefs.sceneStats ? 1 : 0, prefs.agents ? 1 : 0, prefs.agentPort, prefs.agentsLookOnly ? 1 : 0,
                prefs.resolutionScale, prefs.textureQuality, prefs.muted ? 1 : 0, prefs.importJustCopy ? 1 : 0,
                prefs.showMissingSources ? 1 : 0, prefs.lightPicking);
        };
        ImGui::AddSettingsHandler(&handler);
    }

    Editor* Editor::s_dropEditor = nullptr;

    void Editor::DropCallback(GLFWwindow*, int count, const char** paths)
    {
        if (!s_dropEditor)
            return;
        for (int i = 0; i < count; ++i)
            s_dropEditor->m_droppedFiles.push_back(FromUtf8(paths[i]));
    }

    Editor::~Editor()
    {
        if (s_dropEditor == this)
            s_dropEditor = nullptr;
        for (void* cursor : m_cursors)
            if (cursor)
                glfwDestroyCursor(static_cast<GLFWcursor*>(cursor));
        // The panels' layout, saved while its file's name is still there: Dear ImGui saves it by itself as it ends, which is
        // after this object's own members are gone, the name with them (found by jhonny7891 on Linux, 2026-12-26: a crash
        // on closing the editor. On Windows the freed name was usually still readable).
        if (ImGui::GetCurrentContext())
        {
            if (ImGui::GetIO().IniFilename)
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::GetIO().IniFilename = nullptr;
        }
    }

    void Editor::DisplayScaleChanged(float scaleX, float scaleY)
    {
        ImGui_Renderer::DisplayScaleChanged(scaleX, scaleY);
        m_scale = std::max(scaleX, 1.f);
        ApplyEditorTheme(m_scale);   // (2026-11-09: the editor came up in the default colours)
    }

    bool Editor::Init()
    {
        if (const std::filesystem::path settings = UserSettingsFolder(); !settings.empty())
            m_recentProjects.Load(settings / "RecentProjects.txt");

        if (!ImGui_Renderer::Init(m_viewer.GetShaderFactory()))
            return false;

        // Sized for the display: 1 at 100% Windows scaling, 1.5 at 150%, ...
        float scaleX = 1.f, scaleY = 1.f;
        GetDeviceManager()->GetDPIScaleInfo(scaleX, scaleY);
        m_scale = std::max(scaleX, 1.f);
        // (The renderer makes them at this size times the display's scale: a whole number of pixels, so
        // the letters are sharp, 19 at 125% rather than 18.75.)
        const float fontSize = std::round(15.f * scaleX) / scaleX;
        m_font = CreateFontFromFile(*m_viewer.RootFs(), "/assets/fonts/Inter-Regular.ttf", fontSize);
        m_boldFont = CreateFontFromFile(*m_viewer.RootFs(), "/assets/fonts/Inter-SemiBold.ttf", fontSize);
        if (!m_font || !m_font->HasFontData())
            log::warning("Editor: couldn't load assets/fonts/Inter-Regular.ttf; using ImGui's built-in font.");
        ApplyEditorTheme(m_scale);

        // The editor sets the mouse cursor itself (Donut's ImGui backend doesn't), so ImGui can ask
        // for resize arrows on panel edges and a text cursor over fields.
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
        m_cursors[ImGuiMouseCursor_Arrow] = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);
        m_cursors[ImGuiMouseCursor_TextInput] = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);
        m_cursors[ImGuiMouseCursor_ResizeAll] = glfwCreateStandardCursor(GLFW_RESIZE_ALL_CURSOR);
        m_cursors[ImGuiMouseCursor_ResizeNS] = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);
        m_cursors[ImGuiMouseCursor_ResizeEW] = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
        m_cursors[ImGuiMouseCursor_ResizeNESW] = glfwCreateStandardCursor(GLFW_RESIZE_NESW_CURSOR);
        m_cursors[ImGuiMouseCursor_ResizeNWSE] = glfwCreateStandardCursor(GLFW_RESIZE_NWSE_CURSOR);
        m_cursors[ImGuiMouseCursor_Hand] = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
        m_cursors[ImGuiMouseCursor_NotAllowed] = glfwCreateStandardCursor(GLFW_NOT_ALLOWED_CURSOR);

        // The panel layout is remembered per project, like Unity's (UserSettings/ is personal: don't
        // commit it). Without a project, next to the executable, or with the editor's own settings when that is in a
        // Mac app (nothing may be written there).
        const std::filesystem::path project = m_viewer.ProjectFolder();
        const std::filesystem::path folder = !project.empty() ? project / "UserSettings" : AppBundle().empty() ? ProgramFolder() : UserSettingsFolder();
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        m_layoutFile = ToUtf8(folder / "EditorLayout.ini");
        ImGui::GetIO().IniFilename = m_layoutFile.c_str();
        // Panels move by their title bar or tab only, as in Unity: a drag in a panel's empty space
        // (or on the Scene's gizmos) never moves the panel.
        ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;
        // A single click on a number field starts typing in it (dragging still drags), as in
        // Unity. Enter or clicking elsewhere keeps the value; Esc puts the old one back.
        ImGui::GetIO().ConfigDragClickToInputText = true;
        RegisterEditorSettings(&m_prefs);
        // Files dragged in from Windows Explorer (Donut doesn't forward these, so the editor
        // listens itself; one editor per window).
        s_dropEditor = this;
        glfwSetDropCallback(GetDeviceManager()->GetWindow(), DropCallback);
        return true;
    }

    void Editor::Animate(float elapsedSeconds)
    {
        // Tell ImGui when the window loses and regains focus, so keys held at that moment (Alt of
        // an Alt+Tab) don't stay "held" afterwards.
        GLFWwindow* window = GetDeviceManager()->GetWindow();
        const bool focused = glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        if (focused != m_focused)
        {
            ImGui::GetIO().AddFocusEvent(focused);
            m_focused = focused;
        }

        // During a drag (camera or number field) the cursor is hidden and held where the drag
        // started. Once per frame, before ImGui reads input, measure how far the mouse moved, add
        // that to a position that runs on without limit, and put the cursor back. Reading the
        // position directly, rather than the window's queued move events, means a move-back can
        // never be confused with real movement.
        if (m_cursorLocked)
        {
            double x = 0.0, y = 0.0;
            GetCursor(window, x, y);
            if ((x != m_lockedAtX || y != m_lockedAtY) && m_captured)
            {
                // Playing: the movement turns the camera; ImGui's mouse stays put over the Scene.
                m_captureLook += float2(float(x - m_lockedAtX), float(y - m_lockedAtY));
                SetCursor(window, m_lockedAtX, m_lockedAtY);
            }
            else if (x != m_lockedAtX || y != m_lockedAtY)
            {
                m_virtualX += x - m_lockedAtX;
                m_virtualY += y - m_lockedAtY;
                ImGui::GetIO().AddMousePosEvent(float(m_virtualX), float(m_virtualY));
                SetCursor(window, m_lockedAtX, m_lockedAtY);
            }
        }

        // Files were dropped on the window: the mouse may not have reported moving during the
        // system's drag, so tell ImGui where it is, for the Explorer to see which folder is under it.
        TakeDroppedAddon();
        if (!m_droppedFiles.empty() && !m_cursorLocked)
        {
            double x = 0.0, y = 0.0;
            GetCursor(window, x, y);
            ImGui::GetIO().AddMousePosEvent(float(x), float(y));
        }

        // Closing the window mid-play: the game stops first, so everything it changed is put back
        // before anything is asked or saved. (Saving from the close prompt while playing wrote the
        // game's state into the scene: a singleton game manager left in it for good, 2026-11-18.)
        if (glfwWindowShouldClose(window) && m_playing)
            StopPlay();
        // Closing the window (its X button, Alt+F4, File > Exit) with unsaved changes: keep it
        // open and ask first, as Unity does.
        if (glfwWindowShouldClose(window) && !m_closeConfirmed && HasUnsavedChanges())
        {
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            m_pending = Pending::Close;
            m_openPrompt = true;
        }

        m_uiBuilt = false;
        ImGui_Renderer::Animate(elapsedSeconds);

        // In the background Donut keeps ImGui's frames going (so a click that refocuses the window
        // doesn't fall through to the scene) but doesn't draw. Build the UI anyway (nothing is
        // shown): ImGui drops tabs whose panels skip frames, and when they all came back at once
        // it brought the last one (Stats) to the front.
        if (!focused)
            buildUI();
    }

    void Editor::DrawLoadingScreen()
    {
        // While the project opens (Viewer::Init's steps, one a frame): what's happening, how far
        // along, and the Console's latest lines, in place of the white window that stopped
        // responding (2026-10-18).
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::Begin("##loading", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking);
        const float width = std::min(viewport->Size.x * 0.6f, 720.f * m_scale);
        const float left = (viewport->Size.x - width) * 0.5f;
        ImGui::SetCursorPos(ImVec2(left, viewport->Size.y * 0.32f));
        const std::string project = m_viewer.ProjectFolder().empty() ? std::string() : ToUtf8(m_viewer.ProjectFolder().filename());
        if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
            ImGui::PushFont(bold, bold->LegacySize * 1.4f);
        else
            ImGui::PushFont(nullptr, 0.f);
        ImGui::TextUnformatted(project.empty() ? "RayEngine" : ("Opening " + project).c_str());
        ImGui::PopFont();
        ImGui::SetCursorPosX(left);
        const double seconds = m_viewer.LoadingStepSeconds();
        if (seconds >= 3.0)
            ImGui::TextDisabled("%s... %d s", m_viewer.LoadingText().c_str(), int(seconds));
        else
            ImGui::TextDisabled("%s...", m_viewer.LoadingText().c_str());
        if (seconds >= 8.0)
        {
            ImGui::SetCursorPosX(left);
            ImGui::TextDisabled("The graphics driver is preparing the shaders (after a shader or driver change): this can take minutes.");
        }
        ImGui::SetCursorPosX(left);
        ImGui::ProgressBar(std::max(m_viewer.LoadingProgress(), 0.02f), ImVec2(width, 6.f * m_scale), "");
        ImGui::Dummy(ImVec2(0.f, 10.f * m_scale));
        // The Console's latest lines (what's been read, warnings), newest last.
        const std::vector<ConsoleLog::Message> messages = m_console.Snapshot();
        const size_t shown = std::min<size_t>(messages.size(), 12);
        for (size_t i = messages.size() - shown; i < messages.size(); ++i)
        {
            const ConsoleLog::Message& message = messages[i];
            ImGui::SetCursorPosX(left);
            ImGui::PushTextWrapPos(left + width);
            if (message.level == ConsoleLog::Level::Info)
                ImGui::TextDisabled("%s", message.text.c_str());
            else
                ImGui::TextColored(message.level == ConsoleLog::Level::Error ? ImVec4(0.95f, 0.4f, 0.35f, 1.f) : ImVec4(0.95f, 0.8f, 0.35f, 1.f),
                    "%s", message.text.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    }

    void Editor::buildUI()
    {
        if (m_uiBuilt)
            return;   // already built this frame (in the background, see Animate)
        m_uiBuilt = true;
        ImGuizmo::BeginFrame();
        // A dropdown open (a combo's list): the arrow keys move through it and Enter picks (2026-11-21).
        // Only then: elsewhere the keyboard stays the editor's (no focus moving between fields, and Enter in
        // a prompt never presses a button it happens to sit on). Read for the next frame.
        {
            ImGuiContext& g = *GImGui;
            const bool combo = !g.OpenPopupStack.empty() && g.OpenPopupStack.back().Window
                && std::strncmp(g.OpenPopupStack.back().Window->Name, "##Combo_", 8) == 0;
            ImGuiIO& io = ImGui::GetIO();
            if (combo)
                io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            else
                io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
        }
        if (m_viewer.Loading())
        {
            // (Nothing to show or sync yet: the loading screen only.)
            ImFont* font = m_font ? m_font->GetScaledFont() : nullptr;
            if (font)
                ImGui::PushFont(font, font->LegacySize);
            DrawLoadingScreen();
            if (font)
                ImGui::PopFont();
            return;
        }
        SyncWithScene();
        UpdateCodeTemplate();   // (Create > Recipes waiting for its code to build)
        // The viewer stopped the game itself (rebuilt code being loaded, gameplay G4): stopped here too.
        if (m_playing && !m_viewer.Playing())
            StopPlay();
        m_viewer.SetUnsavedChanges(HasUnsavedChanges());   // the title's asterisk
        ApplyPick();
        TakeSurfaceAnswers();
        SendOutline();
        m_wantCursorLock = false;
        // Edit > Graphics Settings, as remembered on this machine (read with the layout before the first frame).
        // While playing, a game that set its own graphics settings (ray::Graphics::Set) has them until Stop;
        // a photo settling has its own until it's saved (2026-11-21: set here each frame, they undid the photo's).
        if (!m_viewer.GameChangedGraphics() && !m_viewer.TakingPhoto())
        {
            if (!m_viewer.BouncesFromCommandLine())
                m_viewer.SetMaxBounces(uint32_t(m_prefs.bounces));
            m_viewer.SetQualityResolution(QualityResolution(m_prefs.resolution));
            m_viewer.SetResolutionScale(uint32_t(m_prefs.resolutionScale));
            m_viewer.SetLightSamples(uint32_t(m_prefs.lightPicking));
            m_viewer.SetFogQuality(uint32_t(m_prefs.fogQuality));
            m_viewer.SetTextureQuality(uint32_t(m_prefs.textureQuality));
            m_viewer.SetSoundMuted(m_prefs.muted);
        }
        m_viewer.SetCloudRedrawHalfRate(m_prefs.cloudRedraw == 2);

        ImFont* font = m_font ? m_font->GetScaledFont() : nullptr;
        if (font)
            ImGui::PushFont(font, font->LegacySize);
        widgets::SetStyle({ m_boldFont ? m_boldFont->GetScaledFont() : nullptr, m_scale });

        DrawMenuBar();
        DockLayout();
        DrawScenePanel();
        DrawHierarchy();
        DrawInspector();   // (while playing: only what changes the running game, greyed out otherwise)
        DrawScatterPanel();
        // The bottom tabs appear in the order the panels are drawn: Explorer, Console. (Stats moved
        // over the Scene view, its toolbar's Stats button: 2026-10-20.)
        DrawExplorer();
        DrawConsole();
        DrawUnsavedPrompt();
        DrawProjectDialogs();
        DrawStartScreen();
        DrawDeletePrompt();
        DrawConnectAgent();
        DrawAbout();
        DrawPluginInstall();
        DrawAddonPrompt();
        DrawComponentPrompt();
        UpdateGameBuild();
        DrawBuildSettings();
        DrawLicenseReport();
        DrawMixer();
        DrawCameraPathWindow();
        m_viewer.SetNoiseMeter(m_showNoiseMeter);   // (drawn over the Scene: DrawSceneNoise)
        DrawNavigationWindow();
        DrawGraphicsSettings();
        DrawAgentSavePrompt();
        UpdateAgents();
        DrawPrefabKindPrompt();
        DrawCodeBrokenPrompt();
        DrawImportLockedNotice();
        DrawMeshDropNotice();
        DrawImportPrompt();
        DrawImportAssistant();
        DrawEditSourcePrompt();
        DrawResizeFilesPrompt();
        // Files the editor changed this frame: listed now, not at the next poll after they settle.
        if (!m_touchedAssets.empty())
        {
            m_viewer.RefreshAssetsNow(std::exchange(m_touchedAssets, {}));
            m_explorerTreeDirty = true;   // (empty folders too, which the database doesn't list)
        }
        // Dropped files the Explorer didn't take (dropped over another panel, or with the
        // Explorer's tab hidden) are only reported.
        if (!m_droppedFiles.empty())
        {
            log::warning("To add files to the project, drop them on the Explorer (into the folder under the mouse).");
            m_droppedFiles.clear();
        }
        HandleShortcuts();
        BakePrefabEdits();   // prefab mode: edits whose gesture ended go into the prefab
        BakeShowroomEdits();   // the import's preview: the same, into the drafts' prefabs
        UpdateMouseCursor();

        if (font)
            ImGui::PopFont();
    }

    void Editor::UpdateMouseCursor()
    {
        GLFWwindow* window = GetDeviceManager()->GetWindow();

        // A drag in the Scene panel or of a number field: hide the cursor and hold it where the
        // drag started (Animate measures the movement each frame). The drag runs on without limit
        // and the cursor reappears where it started, as in Unity. (GLFW's "disabled cursor" mode
        // was tried first: on Windows it jumps the cursor to the window's centre and keeps
        // re-centring it, which the camera saw as sudden movement.)
        // Playing with the mouse captured: the same lock, held at the Scene's centre.
        if (m_captured && !m_cursorLocked)
        {
            m_lockedAtX = m_virtualX = m_captureAtX;
            m_lockedAtY = m_virtualY = m_captureAtY;
            // Where the cursor really is now (the system may round it): Animate measures from here,
            // so a difference it made itself is never taken for movement.
            HoldCursor(window, m_lockedAtX, m_lockedAtY);
            ImGui::GetIO().AddMousePosEvent(float(m_lockedAtX), float(m_lockedAtY));
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
            m_cursorLocked = true;
        }
        else if (m_wantCursorLock && !m_cursorLocked)
        {
            GetCursor(window, m_lockedAtX, m_lockedAtY);
            HoldCursor(window, m_lockedAtX, m_lockedAtY);   // (as above: a Mac's can be between two pixels)
            m_virtualX = m_lockedAtX;
            m_virtualY = m_lockedAtY;
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
            m_cursorLocked = true;
        }
        else if (!m_wantCursorLock && !m_captured && m_cursorLocked)
        {
            SetCursor(window, m_lockedAtX, m_lockedAtY);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            ImGui::GetIO().AddMousePosEvent(float(m_lockedAtX), float(m_lockedAtY));
            m_cursorLocked = false;
            m_cursorShape = -1;
        }
        if (m_cursorLocked)
            return;

        const int shape = ImGui::GetMouseCursor();
        if (shape == m_cursorShape)
            return;
        m_cursorShape = shape;
        if (shape == ImGuiMouseCursor_None)
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
        else
        {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            void* cursor = shape >= 0 && shape < int(std::size(m_cursors)) ? m_cursors[shape] : nullptr;
            glfwSetCursor(window, static_cast<GLFWcursor*>(cursor ? cursor : m_cursors[ImGuiMouseCursor_Arrow]));
        }
    }

    bool Editor::MousePosUpdate(double x, double y)
    {
        if (m_cursorLocked)
            return true;   // measured directly in Animate during a drag
        return ImGui_Renderer::MousePosUpdate(x, y);
    }

    void Editor::KeepReachable()
    {
        if (ImGui::IsWindowDocked())
            return;
        // A floating panel dragged above the window's top (or off a side) would lose the title bar
        // you grab it by. Keep the title bar inside, and at least a corner of the panel on screen.
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 position = ImGui::GetWindowPos();
        const ImVec2 size = ImGui::GetWindowSize();
        const float margin = 60.f * m_scale;
        ImVec2 clamped = position;
        clamped.y = std::clamp(position.y, viewport->WorkPos.y, viewport->WorkPos.y + viewport->WorkSize.y - ImGui::GetFrameHeight());
        clamped.x = std::clamp(position.x, viewport->WorkPos.x - size.x + margin, viewport->WorkPos.x + viewport->WorkSize.x - margin);
        if (clamped.x != position.x || clamped.y != position.y)
            ImGui::SetWindowPos(clamped);
    }

    void Editor::SyncWithScene()
    {
        // A scene loaded from scratch (opened, or its file edited outside) starts a new undo
        // history: the old commands refer to a state that no longer exists. In-place updates
        // (prefab and asset edits) keep it.
        SceneDocument* document = m_viewer.Document();
        const uint64_t generation = m_viewer.SceneGeneration();
        // A reload from scratch clears the world, prefab mode's stage with it: back to the scene.
        if (InPrefabMode() && (!document || generation != m_sceneGeneration))
        {
            log::warning("Prefab mode closed: the scene was loaded again (a prefab deleted, or the scene file changed).");
            AbandonPrefabMode();
        }
        // The game loaded another of its scenes while playing (ray::Scene::Load): play goes on there;
        // the history of the scene Play was pressed in is put aside until Stop opens it again.
        const bool playLoad = m_playing && m_viewer.Playing() && generation != m_sceneGeneration && m_playGeneration == m_sceneGeneration;
        if (playLoad)
        {
            m_playGeneration = generation;
            if (!m_playHistoryStash)
                m_playHistoryStash = std::move(m_history);
            m_history = CommandHistory();
        }
        const bool playReturn = m_playHistoryStash && generation != m_sceneGeneration && generation == m_viewer.PlayReturnGeneration();
        if (!document)
        {
            m_scene.reset();
            m_history.Clear();
        }
        else if (!m_scene || generation != m_sceneGeneration)
        {
            if (!m_scene)
                m_scene = std::make_unique<EditorScene>(m_viewer.World(), *document);
            else
            {
                m_scene->SetDocument(*document);
                m_scene->DropMissingFromSelection();
                m_entriesVersion = 0;   // a new document: its versions start again
                m_renamingInstance.clear();
            }
            m_history.Clear();
            if (playReturn)
                m_history = std::move(*m_playHistoryStash);   // (Stop: back in the scene Play was pressed in)
            else if (m_viewer.ReloadedWithUnsavedChanges())
                m_history.MarkUnsaved();   // reloaded from scratch, edits kept: still not in the file
        }
        if (playReturn || (!m_playing && !m_viewer.PlayingAnotherScene()))
            m_playHistoryStash.reset();
        m_sceneGeneration = generation;
    }

    bool Editor::RefuseWhilePlaying(const char* what)
    {
        // Play mode changes only the running game; the scene (what is saved) stays as it was, so
        // Stop can put the game back (gameplay G2). Said once in a while, not for every refusal.
        if (!m_playing)
            return false;
        const double now = ImGui::GetTime();
        if (now - m_refusedAt > 2.0)
        {
            log::warning("%s while playing: press Stop (" RAY_CTRL "+P) first. Play changes only the running game, so the scene stays as it was.", what);
            m_refusedAt = now;
        }
        return true;
    }

    void Editor::Execute(std::unique_ptr<Command> command)
    {
        // Playing: selecting still works (it changes nothing in the scene: the Inspector while playing
        // needs it; 2026-11-25: "I cant select anything in the hierarchy while playing"), without
        // an undo step, as undo waits for Stop.
        if (m_playing && m_scene && dynamic_cast<SelectCommand*>(command.get()))   // (not an asset's edit: those wait)
        {
            command->Do(*m_scene);
            return;
        }
        if (RefuseWhilePlaying("Can't edit the scene"))
            return;
        // (Another scene opening: the open one is about to go, edits with it.)
        if (m_viewer.SceneOpening())
        {
            log::warning("Can't edit the scene while another opens.");
            return;
        }
        if (m_scene)
            m_history.Execute(std::move(command), *m_scene);
    }

    void Editor::Undo()
    {
        if (!m_scene || RefuseWhilePlaying("Can't undo"))
            return;
        BakePrefabEdits(true);   // prefab mode: an edit still pending becomes the step undone
        BakeShowroomEdits(true);
        m_history.Undo(*m_scene);
        if (InPrefabMode())
            m_bakeMark = m_history.UndoCount();
        if (m_import && m_import->drafted && m_viewer.OpenScenePath() == m_import->showroom)
        {
            m_import->bakeMark = m_history.UndoCount();
            RememberShowroomInstances();
        }
    }

    void Editor::Redo()
    {
        if (!m_scene || RefuseWhilePlaying("Can't redo"))
            return;
        BakePrefabEdits(true);
        BakeShowroomEdits(true);
        m_history.Redo(*m_scene);
        if (InPrefabMode())
            m_bakeMark = m_history.UndoCount();
        if (m_import && m_import->drafted && m_viewer.OpenScenePath() == m_import->showroom)
        {
            m_import->bakeMark = m_history.UndoCount();
            RememberShowroomInstances();
        }
    }

    void Editor::Save()
    {
        if (RefuseWhilePlaying("Can't save"))
            return;
        if (InPrefabMode())
        {
            // Unity: Ctrl+S in prefab mode saves the prefab (with Auto Save it is saved already).
            SavePrefab();
            return;
        }
        if (!m_scene)
            return;
        m_history.EndGesture();
        std::string error;
        if (m_viewer.SaveScene(error))
            m_history.MarkSaved();
        else
            log::error("Couldn't save the scene: %s", error.c_str());
    }

    void Editor::RequestOpenScene(const std::string& path)
    {
        // (While playing, the open scene may be one the game loaded: Stop first, which goes back to
        // the scene Play was pressed in, its unsaved changes with it.)
        if (RefuseWhilePlaying("Can't open another scene"))
            return;
        // An import open: its preview is the only scene until Finish or Cancel (2026-11-22: "if someone forgets
        // to cancel an import and goes into another scene and drags stuff into it, it would be really bad if they then
        // canceled the import later").
        if (m_import && path != m_import->showroom)
        {
            m_importLockedNotice = true;
            return;
        }
        if (InPrefabMode())
        {
            if (PrefabUnsaved())
            {
                log::warning("Save %s (" RAY_CTRL "+S) or leave prefab mode first.", m_prefabStage->Path().c_str());
                return;
            }
            LeavePrefab(m_prefabTrail.size());
        }
        if (!HasUnsavedChanges())
        {
            m_viewer.OpenScene(path);
            return;
        }
        m_pending = Pending::OpenScene;
        m_pendingScene = path;
        m_openPrompt = true;
    }

    void Editor::DrawCodeBrokenPrompt()
    {
        static const char* kTitle = "The Code Has Errors";
        if (std::exchange(m_openCodeBroken, false))
            ImGui::OpenPopup(kTitle);
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        ImGui::TextUnformatted("The project's code didn't build, so the game can't play.");
        ImGui::TextUnformatted("The Console lists the errors (file and line). Fix them and save: the code builds again by itself.");
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(110.f * m_scale, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void Editor::DrawMeshDropNotice()
    {
        static const char* kTitle = "A Mesh Can't Go in a Scene";
        static std::string shown;
        if (!m_meshDropped.empty())
        {
            shown = std::exchange(m_meshDropped, std::string());
            ImGui::OpenPopup(kTitle);
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        ImGui::Text("%s is a mesh. A scene holds prefabs, not meshes.", shown.c_str());
        ImGui::TextUnformatted("Right-click the mesh in the Explorer > Create Prefab, then drag the prefab in.");
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(110.f * m_scale, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void Editor::DrawUnsavedPrompt()
    {
        static const char* kTitle = "Unsaved Changes";
        if (m_openPrompt)
        {
            ImGui::OpenPopup(kTitle);
            m_openPrompt = false;
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();

        // Unity's wording and buttons. Save, the usual answer, in the accent colour; every line
        // in full colour (dim text and flat buttons read as disabled here).
        // What has unsaved changes: the prefab open in prefab mode (Auto Save off), the scene, or both.
        std::string what;
        if (PrefabUnsaved())
            what = m_prefabStage->Path();
        if (SceneUnsaved() && m_pending != Pending::LeavePrefab)
            what += (what.empty() ? "" : " and ") + m_viewer.OpenScenePath();
        ImGui::Text("Do you want to save the changes you made in %s?", what.c_str());
        ImGui::TextUnformatted("Your changes will be lost if you don't save them.");
        ImGui::Spacing();
        const float width = 110.f * m_scale;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.45f, 0.45f, 0.45f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.32f, 0.32f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f, 0.40f, 0.40f, 1.f));
        auto proceed = [&]() {
            if (m_pending == Pending::Close)
            {
                m_closeConfirmed = true;
                glfwSetWindowShouldClose(GetDeviceManager()->GetWindow(), GLFW_TRUE);
            }
            else if (m_pending == Pending::OpenScene)
                m_viewer.OpenScene(m_pendingScene);
            else if (m_pending == Pending::LeavePrefab)
            {
                // "Don't Save": the edits were never written, nor given to the scene.
                if (m_prefabStage)
                    m_prefabStage->SetAutoSave(false);
                const size_t levels = m_leaveLevels;
                m_pending = Pending::None;
                LeavePrefab(levels);
            }
            m_pending = Pending::None;
            ImGui::CloseCurrentPopup();
        };
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
        const bool save = ImGui::Button("Save", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        ImGui::PopStyleColor();
        if (save)
        {
            if (m_playing)
                StopPlay();   // (the scene as it was before Play, never the game's state)
            if (PrefabUnsaved())
                SavePrefab();
            if (SceneUnsaved() && m_pending != Pending::LeavePrefab)
            {
                // The scene's own save, also from inside prefab mode.
                std::string error;
                if (m_viewer.SaveScene(error))
                    (InPrefabMode() ? m_historyStash : m_history).MarkSaved();
                else
                    log::error("Couldn't save the scene: %s", error.c_str());
            }
            if (m_pending == Pending::LeavePrefab ? !PrefabUnsaved() : !HasUnsavedChanges())
                proceed();   // a failed save leaves the prompt up (the Console says why)
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save", ImVec2(width, 0.f)))
            proceed();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_launchOnExit.clear();   // (a project switch waiting on this answer stays here)
            m_pending = Pending::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    void Editor::SetView(SceneView view)
    {
        // (2026-11-03: forward is +Z, as objects face (decision 0017, amended): Top with +Z up the
        // screen, Front looking along +Z, Right at objects' right side (-X) from there, the isometric angle
        // from behind and to the right.)
        static const float directions[4][2] = { { 180.f, -90.f }, { 180.f, 0.f }, { -90.f, 0.f }, { 225.f, -35.2644f } };
        const int v = std::clamp(int(view), 0, 3);
        m_viewer.Camera().SetDirection(directions[v][0], directions[v][1]);
    }

    void Editor::ToggleCameraView()
    {
        if (m_playing || !m_scene)
            return;
        // The selected object's Camera (or the first in what it holds: a prefab with a camera inside);
        // with none selected, the one the game looks through when playing.
        flecs::entity_t camera = 0;
        if (!m_scene->Selection().empty())
            if (flecs::entity selected = m_scene->Document().Find(m_scene->Selection().back()))
            {
                if (selected.has<GameCamera>())
                    camera = selected.id();
                else
                {
                    std::vector<flecs::entity> open{ selected };
                    while (!open.empty() && camera == 0)
                    {
                        const flecs::entity entity = open.back();
                        open.pop_back();
                        entity.children([&](flecs::entity child) {
                            if (camera == 0 && child.has<GameCamera>())
                                camera = child.id();
                            open.push_back(child);
                        });
                    }
                }
            }
        if (camera == 0)
        {
            m_viewer.World().UpdateTransforms();
            GameView view;
            if (FindGameView(m_viewer.World(), view))
                camera = view.camera;
        }
        // Again on the same one (or on nothing): the view's own camera back, as moving it does.
        if (m_viewer.CameraView() != 0 && (camera == 0 || camera == m_viewer.CameraView()))
        {
            m_viewer.LeaveCameraView();
            return;
        }
        if (camera == 0 || !m_viewer.LookThroughCamera(camera))
            log::warning("No Camera to look through: select one (Create > Camera makes one), or switch one on.");
    }

    void Editor::FrameSelection()
    {
        FrameObjects(m_scene ? m_scene->Selection() : std::vector<std::string>());
    }

    void Editor::FrameObjects(const std::vector<std::string>& ids)
    {
        box3 bounds = box3::empty();
        if (m_scene)
            for (const std::string& id : ids)
                if (flecs::entity instance = m_scene->Document().Find(id))
                {
                    if (const auto instanceBounds = InstanceBounds(instance, true))   // a Group frames its content
                        bounds = bounds | *instanceBounds;
                    else if (const WorldTransform* world = instance.try_get<WorldTransform>())
                    {
                        // Nothing drawn (a light, an empty Group): a metre around where it is, as
                        // Unity frames a light (not the whole scene, which is where it fell back to).
                        const float3 at = world->value.m_translation;
                        bounds = bounds | box3(at - float3(0.5f), at + float3(0.5f));
                    }
                }
        if (bounds.isempty())
            bounds = m_viewer.ContentBounds();   // nothing selected (or named): the whole scene, as in Unity
        m_viewer.Camera().Frame(bounds);
    }

    void Editor::DrawMenuBar()
    {
#ifdef __APPLE__
        // (The Mac's own menu bar, at the top of the screen: 2026-12-31.)
        static const bool inTopBar = (menu::SetTopBar(&MacMenuBar()), true);
        (void)inTopBar;
#endif
        if (!menu::BeginBar())
            return;
        if (menu::Begin("File"))
        {
            DrawProjectMenuItems();
            menu::Line();
            if (menu::Item(InPrefabMode() ? "Save Prefab" : "Save", RAY_CTRL "+S", false, m_scene != nullptr))
                Save();
            menu::Line();
            DrawImportMenuItems();
            menu::Line();
            if (menu::Item("Build Settings...", nullptr, false, !m_viewer.ProjectFolder().empty()))
                m_showBuildSettings = true;
            if (menu::Item("License Report...", nullptr, false, !m_viewer.ProjectFolder().empty()))
            {
                m_showLicenseReport = true;
                m_licenseReportRead = false;
            }
            menu::Tip("Where every asset came from: each source with its license, author and files, the files with "
                                  "none, and what's unsure or made with generative AI. The game's credits come from it.");
            // Builds into the folder Build Settings shows (and opens it, for the progress and anything
            // that stops the build).
            if (menu::Item("Build Game", nullptr, false, !m_viewer.ProjectFolder().empty() && !m_gameBuild.Running()))
            {
                m_showBuildSettings = true;
                m_buildGameAsked = true;
            }
            if (!menu::InTopBar())   // (a Mac's is the application menu's Quit)
            {
                menu::Line();
                if (menu::Item("Exit"))
                    glfwSetWindowShouldClose(GetDeviceManager()->GetWindow(), GLFW_TRUE);
            }
            menu::End();
        }
        if (menu::Begin("Edit"))
        {
            const Command* undo = m_history.NextUndo();
            const Command* redo = m_history.NextRedo();
            if (menu::Item(undo ? ("Undo " + undo->Name()).c_str() : "Undo", RAY_CTRL "+Z", false, undo != nullptr))
                Undo();
            if (menu::Item(redo ? ("Redo " + redo->Name()).c_str() : "Redo", RAY_REDO_KEYS, false, redo != nullptr))
                Redo();
            menu::Line();
            const bool anySelected = m_scene && !m_scene->Selection().empty();
            if (menu::Item("Select All", RAY_CTRL "+A", false, m_scene != nullptr))
                SelectAll(false);
            if (menu::Item("Copy", RAY_CTRL "+C", false, anySelected))
                CopySelection();
            if (menu::Item("Paste", RAY_CTRL "+V", false, m_scene && !m_instanceClipboard.empty()))
                PasteInstances();
            if (menu::Item("Duplicate", RAY_CTRL "+D", false, anySelected))
                DuplicateSelection();
            if (menu::Item("Delete", RAY_DELETE_KEY, false, anySelected))
                DeleteSelection();
            if (menu::Item("Rename", "F2", false, anySelected))
                StartRenameInstance(m_scene->Selection().back());
            if (menu::Item("Toggle Active", RAY_ALT "+Shift+A", false, anySelected))
                ToggleActive();
            if (menu::Item("Frame Selected", "F", false, m_scene != nullptr))
                FrameSelection();
            menu::Line();
            if (menu::Begin("Create", m_scene != nullptr))
            {
                DrawCreateItems();
                menu::End();
            }
            menu::Line();
            if (menu::Item("Graphics Settings...", nullptr, m_prefs.graphicsSettings))
            {
                m_prefs.graphicsSettings = true;
                ImGui::SetWindowFocus("Graphics Settings");
                ImGui::MarkIniSettingsDirty();
            }
            menu::Tip("This computer's graphics settings in the editor: every setting a game's settings page can change, "
                                  "each with what it costs now.");
            menu::End();
        }
        if (menu::Begin("View"))
        {
            if (menu::Begin("Camera"))
            {
                // (2026-10-27; the keys work with the mouse over the Scene.)
                const char* names[4] = { "Top", "Front", "Right", "Isometric Angle" };
                const char* keys[4] = { "1", "2", "3", "4" };
                for (int v = 0; v < 4; ++v)
                    if (menu::Item(names[v], keys[v], false, !m_playing))
                        SetView(SceneView(v));
                menu::Line();
                if (menu::Item("Isometric (No Perspective)", "5", m_viewer.Isometric(), !m_playing))
                    m_viewer.SetIsometric(!m_viewer.Isometric());
                menu::TipNow("Parallel lines stay parallel: a very narrow lens from far back. Depth of field and heat "
                                      "haze are left out while it's on.");
                if (menu::Item("Look Through Camera", "6", m_viewer.CameraView() != 0, !m_playing))
                    ToggleCameraView();
                menu::TipNow("The Scene view from the selected Camera (with none selected, the one the game looks "
                                      "through), with its Field of View, following it as you edit it: to compose a shot. "
                                      "Moving the view, or 6 again, gives the view its own camera and lens back.");
                if (menu::Item("Align with View", RAY_CTRL "+Shift+F", false, !m_playing && m_scene && m_scene->Selection().size() == 1))
                    AlignWithView();
                menu::Tip("Moves the selected object (a Camera, say) to where the Scene view is, looking the way it "
                                      "looks. " RAY_CTRL "+Z undoes it.");
                menu::End();
            }
            if (menu::Item("Audio Mixer", nullptr, m_showMixer))
                m_showMixer = !m_showMixer;
            menu::Tip("Every bus's level live while playing, with faders, Mute and Solo: to mix by ear while testing "
                                  "(nothing saved into the game).");
            if (menu::Item("Camera Path", nullptr, m_showCameraPath))
                m_showCameraPath = !m_showCameraPath;
            menu::Tip("Films the scene: a camera move laid out with a few keys, watched, then recorded as a video that plays "
                                  "smoothly however slowly this machine makes it.");
            if (menu::Item("Navigation", nullptr, m_showNavigation))
                m_showNavigation = !m_showNavigation;
            menu::Tip("Where things can walk: the agent types (each size of thing that walks) and, while the window is "
                                  "open, the walkable ground drawn over the Scene panel near the camera.");
            if (menu::Item("Show Missing Sources", nullptr, m_prefs.showMissingSources))
                m_prefs.showMissingSources = !m_prefs.showMissingSources;
            menu::Tip("An amber dot in the Explorer on each mesh, texture, sound, font or colour lookup with no "
                                  "source recorded (where it came from, its license), and on the folders holding them, with "
                                  "how many: to find what the license report can't credit yet.");
            if (menu::Item("Take Screenshot", "F9"))
                TakeScreenshot();
            menu::Tip("Saves the Scene view as a picture (PNG) in your Pictures folder, under RayEngine (not in "
                                  "the project). The selection outline and the editor's drawings are left out.");
            if (menu::Item("Take Photo", "Shift+F9", false, !m_viewer.TakingPhoto()))
                TakePhoto();
            menu::Tip("A screenshot at the highest quality: Native resolution, Resolution Scale 100, 4 bounces, Fog "
                                  "Ultra, Texture Quality Full for a moment, the view held still (and a game paused) while the "
                                  "light settles, about a second; then saved beside the screenshots and the settings put back.");
            // (2026-10-15: the renderer and the denoiser as sub-menus; mirrors, the selection
            // outline and Stats always on, so no longer here.)
            // (Denoiser and Quality went to Edit > Graphics Settings, and the Renderer menu became this
            // checkbox: 2026-11-01. ReSTIR's bounce light is Graphics Settings' Bounces: 0 is none.)
            {
                const RenderMode mode = m_viewer.GetRenderMode();
                if (menu::Item("Reference Path Tracer", nullptr, mode == RenderMode::Reference))
                    m_viewer.SetRenderMode(mode == RenderMode::Reference ? m_viewer.RealtimeMode() : RenderMode::Reference);
                menu::Tip("The truth to compare against: paths traced from every pixel, built up over frames while nothing "
                                      "moves (no denoiser). Slow, and not in games: off, the real-time renderer a game runs. "
                                      "When a frame of it would take over 0.1 s, it traces fewer pixels a frame: the picture starts blocky and sharpens.");
            }
            // (The reference's ray tracing pipeline version, the option B spike of
            // docs/plans/master-shaders.md, is off the menu: 2026-10-16. Off by default; the code stays.)
            // Debug (2026-10-19, Show and Test grouped; Claude's proposal to the author): what the image is made of, and the measuring switches.
            // (Development's, not a user's: shown only with --developer-menus; 2026-12-13.)
            if (m_developerMenus && menu::Begin("Debug"))
            {
                // (Physics PH2: the selection's colliders are always drawn; this draws every one.)
                if (menu::Item("Show All Colliders", nullptr, m_showAllColliders))
                    m_showAllColliders = !m_showAllColliders;
                menu::TipNow("Every object's Collider as a green wireframe (the selected objects' are always shown): what "
                                      "collides while playing. Faint ones are triggers.");
                if (menu::Begin("Debug Views"))
                {
                    for (uint32_t v = 0; v < uint32_t(DebugView::Count); ++v)
                        if (menu::Item(DebugViewName(DebugView(v)), nullptr, m_viewer.GetDebugView() == DebugView(v)))
                            m_viewer.SetDebugView(DebugView(v));
                    menu::End();
                }
                if (menu::Begin("Measurements"))
                {
                    // (Measuring, docs/plans/performance.md: not remembered, so it can't be left on by mistake.)
                    if (menu::Item("Plain Bounce Materials", nullptr, m_viewer.PlainBounces()))
                        m_viewer.SetPlainBounces(!m_viewer.PlainBounces());
                    menu::TipNow("Bounce light hits a plain grey surface instead of running materials' shaders: compare "
                                          "the Stats panel's Bounce light times with it on and off to see what shading costs. "
                                          "Looks wrong on purpose.");
                    if (menu::Item("Fog Without Sky Light", nullptr, m_viewer.TestSettings().testFogNoSkyLight))
                        m_viewer.TestSettings().testFogNoSkyLight = !m_viewer.TestSettings().testFogNoSkyLight;
                    menu::Tip("The fog near the camera (out to its Max Distance) is lit only by the sun and lamps, not "
                                          "by the sky: compare the Stats panel's Fog: light row with it on and off to see what the "
                                          "sky's light costs (one more ray per sample). Looks wrong on purpose under cloud. Off when "
                                          "the editor starts.");
                    if (menu::Item("Fog Lights Hidden Cells Too", nullptr, m_viewer.TestSettings().testFogLightHidden))
                        m_viewer.TestSettings().testFogLightHidden = !m_viewer.TestSettings().testFogLightHidden;
                    menu::Tip("The fog's grid lights every cell, those behind what the camera sees too, without the tile "
                                          "depths that normally skip them. The picture should not change at all: if fog appears or "
                                          "disappears anywhere with it, the skipping is at fault. Costs the Stats panel's \"Fog: "
                                          "light\" row more. Off when the editor starts.");
                    if (menu::Item("Fog Sky Light, Single Bounce", nullptr, m_viewer.TestSettings().testFogSkySingleBounce))
                        m_viewer.TestSettings().testFogSkySingleBounce = !m_viewer.TestSettings().testFogSkySingleBounce;
                    menu::Tip("The fog near the camera takes the sky's light as it did before 2026-11-13: from above only, "
                                          "dimmed by all the fog on the way. Thick fog comes out much darker than past its Max "
                                          "Distance and than the Reference Path Tracer: compare. Off when the editor starts.");
                    if (menu::Item("Fog Sky Light, Per Ray", nullptr, m_viewer.TestSettings().testFogSkyPerRay))
                        m_viewer.TestSettings().testFogSkyPerRay = !m_viewer.TestSettings().testFogSkyPerRay;
                    menu::Tip("The fog near the camera takes the sky's light one random ray at a time, from all round, "
                                          "as it did for a few hours on 2026-11-13: as bright, but grainy (worst in spray over the "
                                          "surf). Normally the sky's light is worked out without rays, and the rays only find how "
                                          "much of the sky each place sees. Off when the editor starts.");
                    if (menu::Item("Cloud Light at Every Step", nullptr, m_viewer.CloudLightEveryStep()))
                        m_viewer.SetCloudLightEveryStep(!m_viewer.CloudLightEveryStep());
                    menu::Tip("The clouds' picture of the sky works their light out at every step of its march, as before "
                                          "it was kept between steps: compare the Stats panel's Sky and clouds: panorama row with it on and "
                                          "off to see what keeping it saves. Looks the same. Off when the editor starts.");
                    if (menu::Item("Clouds Without Fine Near Steps", nullptr, m_viewer.CloudCoarseNear()))
                        m_viewer.SetCloudCoarseNear(!m_viewer.CloudCoarseNear());
                    menu::Tip("The clouds' picture of the sky steps through near clouds as coarsely as far ones, as before: "
                                          "compare the Stats panel's Sky and clouds: panorama row with it on and off to see what the fine "
                                          "steps cost. Near clouds' edges turn grainy. Off when the editor starts.");
                    if (menu::Item("Cloud Redraw Without Filling In", nullptr, m_viewer.CloudRedrawDots()))
                        m_viewer.SetCloudRedrawDots(!m_viewer.CloudRedrawDots());
                    menu::Tip("The clouds' picture of the sky is redrawn as before: right after the sun moves or a cloud "
                                          "setting changes, the texels not yet redrawn keep the old look (a grid of dots for about a "
                                          "second) and a moving sun doesn't speed the redraw up. Compare the Stats panel's Sky and "
                                          "clouds: panorama row with it on and off, while dragging the sun, to see what filling in costs. "
                                          "Off when the editor starts.");
                    if (menu::Item("Clouds Without the Cover Map", nullptr, m_viewer.NoCloudCover()))
                        m_viewer.SetNoCloudCover(!m_viewer.NoCloudCover());
                    menu::Tip("The volumetric clouds' shader works out where its clouds are at every step of the march, as "
                                          "before the cover map: compare the Stats panel's Sky and Clouds rows with it on and off to see "
                                          "what the map saves. Looks the same. Off when the editor starts.");
                    if (menu::Item("Never Stop Bounce Paths Early", nullptr, m_viewer.NoPathStopping()))
                        m_viewer.SetNoPathStopping(!m_viewer.NoPathStopping());
                    menu::TipNow("Bounce light's paths go their full length instead of stopping early where they can carry "
                                          "little more (Russian roulette): compare the Stats panel's Bounce light times, and the noise, "
                                          "with it on and off.");
                    if (menu::Item("Bounce Rays See Cutouts as Solid", nullptr, m_viewer.SolidCutoutBounces()))
                        m_viewer.SetSolidCutoutBounces(!m_viewer.SolidCutoutBounces());
                    menu::Tip("A measurement, wrong on purpose: bounce light treats leaf cards and other Cutout surfaces as solid "
                                          "(no alpha check), shadows and the camera stay exact. Compare the Bounce light row's time with it on and off "
                                          "to see what cutout alpha costs. Off when the editor starts.");
                    if (menu::Item("Bounce Rays Ask Cutout Materials", nullptr, m_viewer.ExactCutoutBounces()))
                        m_viewer.SetExactCutoutBounces(!m_viewer.ExactCutoutBounces());
                    menu::Tip("Bounce light and the fog's light normally settle the soft edges of leaves from their opacity "
                                          "micromaps, accurate to a few texels, without running the leaf material. With this on, bounce "
                                          "light and the fog seen in reflections run the material there instead, as before. Compare the "
                                          "Stats panel's times, and the look, with it on and off. Off when the editor starts.");
                    if (menu::Item("No Opacity Micromaps", nullptr, m_viewer.MicromapsOff()))
                        m_viewer.SetMicromapsOff(!m_viewer.MicromapsOff());
                    menu::Tip("Cutout surfaces traced without their opacity micromaps: every ray that touches a leaf card "
                                          "asks its material, as before micromaps. Looks the same; compare the Stats panel's times with "
                                          "it on and off to see what they save. Off when the editor starts.");
                    if (menu::Item("Rebuild the TLAS Every Frame", nullptr, m_viewer.TlasRebuildEveryFrame()))
                        m_viewer.SetTlasRebuildEveryFrame(!m_viewer.TlasRebuildEveryFrame());
                    menu::Tip("While only trees and grass sway (or meshes deform) and nothing is placed or moved, the scene's "
                                          "ray tracing structure is normally refitted to the new shapes rather than built again. With this "
                                          "on, it's built again every frame, as before: compare the Stats panel's TLAS refit and TLAS build "
                                          "rows, and Stats > Memory's Not counted (a build needs more scratch memory). Looks the same. Off "
                                          "when the editor starts.");
                    if (menu::Item("TLAS Built for Tracing", nullptr, m_viewer.TlasForTracing()))
                        m_viewer.SetTlasForTracing(!m_viewer.TlasForTracing());
                    menu::Tip("The scene's ray tracing structure is normally built for speed of building, which costs less "
                                          "each time it's built (Stats: TLAS build, most frames while flying over grass). With this on, "
                                          "it's built for speed of tracing instead: the build costs more, every ray perhaps a little less "
                                          "(the Rendering rows). Compare both, flying, with it on and off. Looks the same. Switching it "
                                          "makes the structure again (one hitch). Off when the editor starts.");
                    // Animation A2's measuring switch (CLAUDE.md: a feature likely to cost much ships with one).
                    if (menu::Item("Freeze Wind", nullptr, m_viewer.FreezeWind()))
                        m_viewer.SetFreezeWind(!m_viewer.FreezeWind());
                    menu::Tip("Trees, grass and everything else the wind moves held still in the pose they have now (water's "
                                          "waves go on). Compare Stats' Bounce light rows: moving, frozen, and with the scene's Wind at 0 "
                                          "(still and upright). Frozen as cheap as Wind 0: the movement costs; frozen as dear as moving: "
                                          "the swayed shape does. Off when the editor starts.");
                    if (menu::Item("Bend Swaying Copies Every Frame", nullptr, !m_viewer.DeformInTurn()))
                        m_viewer.SetDeformInTurn(!m_viewer.DeformInTurn());
                    menu::Tip("Each swaying mesh keeps a few shared copies, bent to the wind. Normally each copy is bent "
                                          "every other frame, half of them each frame, which saves about a third of Stats' Deform and "
                                          "half of Deform refit. With this on, every copy is bent every frame, to compare. Water's waves "
                                          "and animated characters are bent every frame either way. Off when the editor starts.");
                    if (menu::Item("Sway Everywhere", nullptr, m_viewer.SwayEverywhere()))
                        m_viewer.SetSwayEverywhere(!m_viewer.SwayEverywhere());
                    menu::Tip("Trees, grass and other leaning things sway at any distance, ignoring the Wind's Sway Distance. "
                                          "Compare Stats' Lean row with it on and off: the difference is what Sway Distance saves. Off "
                                          "when the editor starts.");
                    if (menu::Item("Stream Grass in Steps", nullptr, m_viewer.GrassInSteps()))
                        m_viewer.SetGrassInSteps(!m_viewer.GrassInSteps());
                    menu::Tip("While the camera travels, grass and trees come and go four times a second, not every frame. "
                                          "Each change builds the TLAS again (Stats: TLAS build, and the TLAS line under Scene), so in "
                                          "steps it's built far less often, but the far edge of the grass visibly steps. Compare them "
                                          "flying with it on and off. Off when the editor starts.");
                    if (menu::Item("Leaves Stop Bounce Light", nullptr, m_viewer.TestSettings().testLeavesStopBounces))
                        m_viewer.TestSettings().testLeavesStopBounces = !m_viewer.TestSettings().testLeavesStopBounces;
                    menu::Tip("Bounce light's paths take leaves (Translucent surfaces) as letting no light through: they bounce "
                                          "off them instead of passing to the other side. The camera's view of leaves (sunlight glowing "
                                          "through) is unchanged. Compare Stats' Bounce light rows, and the light under the canopy, with it on "
                                          "and off. Off when the editor starts.");
                    if (menu::Item("Random First Bounces", nullptr, m_viewer.TestSettings().testRandomFirstBounce))
                        m_viewer.TestSettings().testRandomFirstBounce = !m_viewer.TestSettings().testRandomFirstBounce;
                    menu::Tip("Bounce light's first bounce from independent random numbers, as before, instead of numbers "
                                          "spread evenly over neighbouring pixels and frames. Random numbers clump, which shows as slowly "
                                          "moving blotches in dim, bounce-lit areas. Compare those areas and Stats' Bounce light row. "
                                          "Bounce reuse on always uses random numbers. Off when the editor starts.");
                    // Particles P1's measuring switch.
                    if (menu::Item("No Particles", nullptr, m_viewer.ParticlesOff()))
                        m_viewer.SetParticlesOff(!m_viewer.ParticlesOff());
                    menu::Tip("Particle Emitters neither simulated nor drawn. Compare the frame time with it on and off "
                                          "(the Stats panel's Particles rows show the two passes themselves). Off when the editor starts.");
                    if (menu::Item("Particles Not in Mirrors", nullptr, m_viewer.ParticleMirrorsOff()))
                        m_viewer.SetParticleMirrorsOff(!m_viewer.ParticleMirrorsOff());
                    menu::Tip("Sharp particles and smoke only drawn on screen: not seen in mirrors or through glass and water, "
                                          "the sharp ones' shapes for those rays not built, and the smoke not marched along mirror rays. Compare the Stats panel's Primary rays, G-buffer and "
                                          "Reflection layer rows (and Particles (mirror shapes)) with it on and off, looking at a mirror "
                                          "or water with particles in it. Off when the editor starts.");
                    if (menu::Item("No Solid Particles", nullptr, m_viewer.SolidParticlesOff()))
                        m_viewer.SetSolidParticlesOff(!m_viewer.SolidParticlesOff());
                    menu::Tip("Solid particles (Particles Solid: meshes) still simulated but not placed in the scene: "
                                          "no instances for them, and the TLAS no longer built every frame for them. Compare the Stats "
                                          "panel's TLAS build and Particles (solid) rows, and the frame time, with it on and off. Off when "
                                          "the editor starts.");
                    if (menu::Item("No Smoke Shadows", nullptr, m_viewer.TestSettings().testNoSmokeShadows))
                        m_viewer.TestSettings().testNoSmokeShadows = !m_viewer.TestSettings().testNoSmokeShadows;
                    menu::Tip("Smoke (Particles Soft) no longer shadows the ground and objects: the light's rays to surfaces "
                                          "don't look into the smoke's volume. Compare the Stats panel's Direct light, Bounce light and Reflection "
                                          "layer rows with it on and off, looking at smoke between the sun and the ground. Off when the "
                                          "editor starts.");
                    if (menu::Item("Freeze Characters", nullptr, m_viewer.FreezeCharacters()))
                        m_viewer.SetFreezeCharacters(!m_viewer.FreezeCharacters());
                    menu::Tip("Every animated character holds the pose it has: nothing is skinned on the GPU. Compare the "
                                          "Stats panel's Skinning, Skinning refit and TLAS build rows with it on and off to see what "
                                          "animating them costs. Off when the editor starts.");
                    if (menu::Item("Bounce Rays Trace Glass Twice", nullptr, m_viewer.TestSettings().testGlassTracedTwice))
                        m_viewer.TestSettings().testGlassTracedTwice = !m_viewer.TestSettings().testGlassTracedTwice;
                    menu::Tip("Bounce light crossing water or glass normally keeps what each crossing lets through from its "
                                          "one ray. With this on, it traces a second ray to work that out, as before. Looks the same; "
                                          "compare the Stats panel's Bounce light time with it on and off. Off when the editor starts.");
                    if (menu::Item("Don't Reorder Rays", nullptr, !m_viewer.TestSettings().reorderRays))
                        m_viewer.TestSettings().reorderRays = !m_viewer.TestSettings().reorderRays;
                    menu::Tip("Bounce light's rays (and the camera's, with Camera's Rays Reordered), through their ray tracing pipelines, are normally regrouped "
                                          "by what they hit before its shader runs, so rays meeting the same material are shaded together "
                                          "(Shader Execution Reordering; on Vulkan bounce light's only, on NVIDIA cards). With this on they aren't. Looks "
                                          "the same; compare Stats' PT rows and Primary rays, G-buffer with it on and off. Off when the "
                                          "editor starts.");
                    if (menu::Item("Camera's Rays Reordered", nullptr, !m_viewer.TestSettings().cameraNoReorder))
                        m_viewer.TestSettings().cameraNoReorder = !m_viewer.TestSettings().cameraNoReorder;
                    menu::Tip("The camera's rays are regrouped by what they hit too, as bounce light's always are (as before "
                                          "2026-12-16). Camera rays from neighbouring pixels mostly meet the same material already, so "
                                          "the regrouping cost more than it saved: 0.3 to 0.4 ms of Primary rays, G-buffer at Native on "
                                          "an RTX 4070 Super. Looks the same. Off when the editor starts.");
                    if (menu::Item("Camera's Pass Through a Compute Shader", nullptr, !m_viewer.CameraPipeline()))
                        m_viewer.SetCameraPipeline(!m_viewer.CameraPipeline());
                    menu::Tip("The camera's pass (Stats: Primary rays, G-buffer) normally goes through a ray tracing pipeline, "
                                          "each material's shader on its own. With this on it goes through one compute shader holding "
                                          "every material's shader, as before 2026-10-30 (and wherever the GPU can't make the pipeline). "
                                          "Looks the same; compare that row with it on and off. Off when the editor starts."
                                          " The first time it's turned on, its compute shader is made then (a moment); with the project's own shaders, they're compiled into it too (the Console says when).");
                    if (menu::Item("Bounce Light Through Compute Shaders", nullptr, !m_viewer.PathPipeline()))
                        m_viewer.SetPathPipeline(!m_viewer.PathPipeline());
#ifdef __APPLE__
                    menu::Tip("Bounce light's paths (Stats: Bounce light) go through compute shaders holding every material's "
                                          "shader: faster on a Mac, so on when the editor starts. With this off they go through a ray "
                                          "tracing pipeline, each material's shader on its own. Looks the same; compare that row with it "
                                          "on and off. The first time it's turned off, the pipeline is made then (a while: the Console "
                                          "says how long).");
#else
                    menu::Tip("Bounce light's paths (Stats: Bounce light) normally go "
                                          "through a ray tracing pipeline, each material's shader on its own. With this on they go through "
                                          "compute shaders holding every material's shader, as before 2026-10-30 (and wherever the GPU "
                                          "can't make the pipeline). Looks the same; compare those rows with it on and off. Off when the "
                                          "editor starts."
                                          " The first time it's turned on, its compute shader is made then (a moment); with the project's own shaders, they're compiled into it too (the Console says when).");
#endif
                    // (2026-10-30: back as a switch, to compare the two in the same view without restarting.)
                    if (menu::Item("Reference Through a Compute Shader", nullptr, !m_viewer.RayTracingPipeline()))
                        m_viewer.SetRayTracingPipeline(!m_viewer.RayTracingPipeline());
                    menu::Tip("The Reference Path Tracer normally traces through a ray tracing pipeline (each material's "
                                          "shader compiled on its own). With this on it uses one compute shader holding them all, as "
                                          "before 2026-10-30 (and wherever the GPU or driver can't make the pipeline: the Console says "
                                          "so). Looks the same; compare Stats' Path tracing row (\"reference, pipeline\" while the "
                                          "pipeline runs). Off when the editor starts."
                                          " The first time it's turned on, its compute shader is made then (a moment); with the project's own shaders, they're compiled into it too (the Console says when).");
                    PathTraceSettings& tests = m_viewer.TestSettings();
                    // The reflection layer over the sea (2026-11-10: "reflection layer is now 7ms
                    // over water"; its mirror rays pass the water since, 7.0 to 5.5 ms).
                    menu::Heading("Reflection layer");
                    if (menu::Item("Reflections See the Water", nullptr, tests.testReflectionSeesWater))
                        tests.testReflectionSeesWater = !tests.testReflectionSeesWater;
                    menu::Tip("The reflections on water and glass meet the water itself too, as before 2026-11-10: the "
                                          "sea's next waves can show in its mirror. Normally they pass through every Water's surface "
                                          "(about a fifth of the Reflection layer's time looking out over the sea, hardly visible). "
                                          "Compare the Stats panel's Reflection layer rows with it on and off. Off when the editor starts.");
                    if (menu::Item("Water's Reflection Unlifted", nullptr, tests.testWaterRawMirror))
                        tests.testWaterRawMirror = !tests.testWaterRawMirror;
                    menu::Tip("The water's reflection follows its fine waves' tilt alone, as before 2026-11-11: on the "
                                          "backs of waves it can point under the surface, and shows as black dashes that change every "
                                          "frame (the noise on the water when moving). Normally it's lifted to just above the surface, "
                                          "showing the low sky as the next wave would. Same cost either way. Off when the editor starts.");
                    if (menu::Item("Far Fog Summed for Every Pixel", nullptr, tests.testFarFogEveryPixel))
                        tests.testFarFogEveryPixel = !tests.testFarFogEveryPixel;
                    menu::Tip("The fog past its Max Distance and its Sun Glow, over the sky, have the sun's light summed "
                                          "along every pixel's ray, as before 2026-11-13. Normally the sums are worked out at every "
                                          "fourth pixel each way and read between. The picture should look the same; compare the "
                                          "Stats panel's \"Plugin: its images (ours)\" row with it on and off. Off when the editor starts.");
                    if (menu::Item("Far Fog Without Its Light", nullptr, tests.testNoFarFog))
                        tests.testNoFarFog = !tests.testNoFarFog;
                    menu::Tip("A measurement, wrong on purpose: the fog past its Max Distance (over the sky, far water and "
                                          "hills) and its Sun Glow give no light, so the far haze goes dark. Compare the Stats panel's "
                                          "\"Plugin: its images (ours)\" row with it on and off: the difference is what working that "
                                          "light out for every pixel costs. Off when the editor starts.");
                    if (menu::Item("Mirror Fog at Fixed Points", nullptr, tests.testMirrorFogFixed))
                        tests.testMirrorFogFixed = !tests.testMirrorFogFixed;
                    menu::Tip("The fog seen in a mirror is lit at the same six points along the reflection every frame, as "
                                          "before 2026-11-13: the sun's shafts in the mirror show as blotches. Normally, with a denoiser "
                                          "plugin, the points shift each frame and its smoothing over frames makes shafts of "
                                          "them (some grain in the mirror's fog while moving fast). Same cost either way. Off when the "
                                          "editor starts.");
                    if (menu::Item("Plugin Sees the Floor Under Water", nullptr, tests.testWaterDlssAsFloor))
                        tests.testWaterDlssAsFloor = !tests.testWaterDlssAsFloor;
                    menu::Tip("A denoiser plugin is told, for shallow water and glass, about the floor seen through "
                                          "it (its position, motion, normal, roughness), as before 2026-11-11. Normally, where the water "
                                          "mostly reflects, it's told about the water's own mirror-like surface. Compare the water "
                                          "while moving. A denoiser plugin only. Off when the editor starts.");
                    if (menu::Item("Window Keeps Its Reflection", nullptr, tests.testWindowKeepsMirror))
                        tests.testWindowKeepsMirror = !tests.testWindowKeepsMirror;
                    menu::Tip("Water seen through a window keeps a reflection picked at random each frame, as before "
                                          "2026-11-11 (speckled). Normally, where the water reflects more than the window does, the "
                                          "water's reflection is the fully lit one and the window keeps only the sky and glow it "
                                          "reflects. Compare water through glass, still and moving. Off when the editor starts.");
                    if (menu::Item("Sky Through Glass Moves With It", nullptr, tests.testGlassSkyOnGlass))
                        tests.testGlassSkyOnGlass = !tests.testGlassSkyOnGlass;
                    menu::Tip("Sky seen through any glass is told to a denoiser plugin as lying on the glass, as before "
                                          "2026-11-11: through a window, the edges of trees against the sky broke up while moving. "
                                          "Normally only water reflecting most of the pixel, or the sea, is treated so. A denoiser "
                                          "plugin only. Off when the editor starts.");
                    if (menu::Item("Fog Behind Glass Without the Sky", nullptr, tests.testFogBehindGlassSunOnly))
                        tests.testFogBehindGlassSunOnly = !tests.testFogBehindGlassSunOnly;
                    menu::Tip("The fog in front of things seen through glass or in a mirror worked out as before "
                                          "2026-11-11, lit by the sun alone: trees through a window looked clear beside the hazy ones "
                                          "seen directly. Normally, through a flat pane, the fog is the same as beside the glass, and "
                                          "in a mirror it has the sky's light too. Off when the editor starts.");
                    if (menu::Item("Water in Mirrors Picked at Random", nullptr, tests.testMirrorWaterAtRandom))
                        tests.testMirrorWaterAtRandom = !tests.testMirrorWaterAtRandom;
                    menu::Tip("Water or glass seen in a mirror reflects or lets through at random each frame, as before "
                                          "2026-11-11 (speckled). Normally its reflection is lit fully, as the water's seen directly. "
                                          "Off when the editor starts.");
                    if (menu::Item("Sky and Deep Water Held Still", nullptr, tests.testSkyStill))
                        tests.testSkyStill = !tests.testSkyStill;
                    menu::Tip("The sky's motion, and that of water or glass with nothing behind it, read as none, as before "
                                          "2026-12-13: with RayDenoiser, a deep sea's waves and the sun's glint smeared as the camera "
                                          "moved. Normally the sky moves as a direction and such water as its surface. Off when the "
                                          "editor starts.");
                    if (menu::Item("Hair Drawn Plain", nullptr, tests.testHairPlain))
                        tests.testHairPlain = !tests.testHairPlain;
                    menu::Tip("Hair's own light isn't worked out: its strands draw as plain surfaces of the same colour. What "
                                          "it costs is the Hair light row in Stats, which is there only while the scene has a material on "
                                          "the Hair model. Off when the editor starts.");
                    if (menu::Item("Hair's Light Stops After 4 Strands", nullptr, tests.testHairFew))
                        tests.testHairFew = !tests.testHairFew;
                    menu::Tip("Light goes from strand to strand 4 times at most instead of 20. Brown and black hair look about "
                                          "the same; fair hair gets darker. Compare the Hair light row. Off when the editor starts.");
                    if (menu::Item("Skin Drawn Plain", nullptr, tests.testSkinPlain))
                        tests.testSkinPlain = !tests.testSkinPlain;
                    menu::Tip("Skin's own light isn't worked out: skin draws as a plain surface of the same colour, as "
                                          "in versions before it had any. What skin costs is the Skin light row in Stats, which is "
                                          "there only while the scene has a material on the Skin model. Off when the editor starts.");
                    if (menu::Item("Frosted Glass's Width Each Frame", nullptr, tests.testFrostEachFrame))
                        tests.testFrostEachFrame = !tests.testFrostEachFrame;
                    menu::Tip("How wide frosted glass blurs each pixel, and whether a pixel is frosted at all, taken from "
                                          "each frame alone, as before 2026-12-13: with the camera still, the panes' edges shimmered. "
                                          "Normally steadied over the frames a still camera holds. Off when the editor starts.");
                    if (menu::Item("Frosted Glass Not Blurred", nullptr, tests.testFrostNotBlurred))
                        tests.testFrostNotBlurred = !tests.testFrostNotBlurred;
                    menu::Tip("Frosted glass's blur isn't run: the glass shows what's behind it sharp, the picture the "
                                          "blur would read (and without the sun's glow through it). For telling a fault in the blur "
                                          "from one in what it is given. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Frosted Glass's Reflection Blurred With the Glass", nullptr, tests.testFrostReflectionWithGlass))
                        tests.testFrostReflectionWithGlass = !tests.testFrostReflectionWithGlass;
                    menu::Tip("What frosted glass reflects (a lamp, the sky) is blurred together with what's seen through "
                                          "the glass, as before 2026-12-20: as wide as that is far behind the glass, so a lamp's "
                                          "reflection was cut out where something stood just behind the pane. Normally the "
                                          "reflection is blurred on its own, as wide as the glass spreads it. Off when the editor "
                                          "starts.");
                    if (menu::Item("Frosted Glass Blurs Its Edges In", nullptr, tests.testFrostReadsEdges))
                        tests.testFrostReadsEdges = !tests.testFrostReadsEdges;
                    menu::Tip("Frosted glass's blur reads every frosted pixel, those at the glass's edge too, as before "
                                          "2026-12-20: something bright in front of the glass, such as a lamp, spread into the glass "
                                          "around it as a shimmering halo. Normally the blur reads a pixel the less the nearer it is "
                                          "to the glass's edge. Off when the editor starts.");
                    if (menu::Item("Frosted Sky Blurred Widest", nullptr, tests.testFrostedSkyWidest))
                        tests.testFrostedSkyWidest = !tests.testFrostedSkyWidest;
                    menu::Tip("The sky seen through frosted glass is blurred as wide as the blur goes, as before "
                                          "2026-11-12: through slightly rough glass, vertical streaks where it met the far trees. "
                                          "Normally as blurred as far scenery is. Off when the editor starts.");
                    if (menu::Item("Reflections Not Traced", nullptr, tests.testLayerNoTrace))
                        tests.testLayerNoTrace = !tests.testLayerNoTrace;
                    menu::Tip("The reflections' rays aren't traced: every reflection shows the sky. Compare the Stats panel's "
                                          "Layer: mirror rays row with it on and off: the drop is the rays and what they hit. Wrong on "
                                          "purpose. Off when the editor starts.");
                    if (menu::Item("Plain Sky in Reflections", nullptr, tests.testLayerPlainSky))
                        tests.testLayerPlainSky = !tests.testLayerPlainSky;
                    menu::Tip("Where a reflection shows the sky, the sky's colour alone: no clouds, no fog's glow, no "
                                          "particles, smoke or lights. Compare Layer: mirror rays with it on and off: the drop is that "
                                          "work. With both on, what's left is the pass itself. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Reflected Light With Extra Rays", nullptr, tests.testLayerCandidateRays))
                        tests.testLayerCandidateRays = !tests.testLayerCandidateRays;
                    menu::Tip("Where a reflection hits something, the first try at the light on it traces two rays of its own, "
                                          "as before 2026-11-10: one along the surface's shine, one checking the light chosen. Normally "
                                          "neither (the light is still checked when shading). Compare Layer: mirror rays and the look with "
                                          "it on and off. Off when the editor starts.");
                    // The camera's pass at water, a part at a time (water R7, 2026-10-22: "primary
                    // rays/gbuffer looking at shallow water. its 6ms").
                    menu::Heading("Primary rays, G-buffer");
                    // How each pixel's candidate lights are picked (docs/plans/nvidia-optional.md step 2).
                    if (menu::Begin("Light Picking"))
                    {
                        if (menu::Item("By Power", nullptr, tests.lightPicking != 2))
                            tests.lightPicking = 1;
                        menu::Tip("The default. The engine's own code picks each pixel's candidate lights, each straight "
                                              "from the lights' power table.");
                        if (menu::Item("Light Tree", nullptr, tests.lightPicking == 2))
                            tests.lightPicking = 2;
                        menu::Tip("Research. The engine's own code picks them by walking a tree over the lights, which "
                                              "favours lights near each surface. The same picture on average; less grain where "
                                              "there are many lights, for more work per pixel (Primary rays). A new row, Light "
                                              "tree, when lights move.");
                        menu::Line();
                        // (A count of its own for a measurement, in place of the graphics setting's.)
                        if (menu::Item("As the Graphics Setting", nullptr, tests.lightCandidates == 0))
                            tests.lightCandidates = 0;
                        menu::Tip("The default: as many as Edit > Graphics Settings > Light Picking says (8 unless "
                                              "changed). A number below is used instead of it.");
                        if (menu::Item("32 Candidates", nullptr, tests.lightCandidates == 32))
                            tests.lightCandidates = 32;
                        if (menu::Item("16 Candidates", nullptr, tests.lightCandidates == 16))
                            tests.lightCandidates = 16;
                        if (menu::Item("8 Candidates", nullptr, tests.lightCandidates == 8))
                            tests.lightCandidates = 8;
                        if (menu::Item("4 Candidates", nullptr, tests.lightCandidates == 4))
                            tests.lightCandidates = 4;
                        if (menu::Item("2 Candidates", nullptr, tests.lightCandidates == 2))
                            tests.lightCandidates = 2;
                        menu::Tip("How many lights from the list each pixel tries, By Power or with the tree. "
                                              "Fewer is cheaper and grainier, more is dearer and cleaner (about "
                                              "0.05 ms each past 8 By Power in a full-HD view); the tree's are better chosen, so "
                                              "it may need fewer.");
                        menu::End();
                    }
                    if (menu::Item("Direct Light's BRDF Ray from Every Surface", nullptr, tests.testDiBrdfEverywhere))
                        tests.testDiBrdfEverywhere = !tests.testDiBrdfEverywhere;
                    menu::Tip("As before 2026-11-13. For every pixel that sees a surface, the camera's pass traces its "
                                          "own ray, a shadow ray to the light it picked, and, from surfaces smooth enough to show a "
                                          "sharp reflection (roughness under 0.3, or a clear coat), one more the way the surface "
                                          "reflects, to find the sky or a glowing surface there. This traces that one from rough "
                                          "surfaces too (rock, bark, ground): about 0.9 ms more of the Primary rays row on an RTX "
                                          "5050. To compare the noise on rough surfaces near glowing ones. Off when the editor starts.");
                    if (menu::Item("Direct Light Without Its BRDF Ray", nullptr, tests.testDiNoBrdfRay))
                        tests.testDiNoBrdfRay = !tests.testDiNoBrdfRay;
                    menu::Tip("A measurement: that ray from no surface at all. Sharp reflections of the sky and of "
                                          "glowing surfaces on smooth, glossy surfaces can get noisier. Compare the Primary rays "
                                          "row. Off when the editor starts.");
                    if (menu::Item("Direct Light With Its First Shadow Ray", nullptr, tests.testDiFirstShadowRay))
                        tests.testDiFirstShadowRay = !tests.testDiFirstShadowRay;
                    menu::Tip("As before 2026-12-16: the light a pixel picks is checked for shadow by the pass that "
                                          "picks it as well as by the pass that lights the pixel. The same picture with one more "
                                          "ray for every lit pixel (compare the Primary rays and Direct light rows), and "
                                          "RayDenoiser's moving-caster rule stops working: a pixel found in shadow by the first "
                                          "check never reaches the ray that says what cast the shadow. Off when the editor starts.");
                    if (menu::Item("Direct Light's First Rays Ask the Leaves", nullptr, tests.testDiFirstRaysExact))
                        tests.testDiFirstRaysExact = !tests.testDiFirstRaysExact;
                    menu::Tip("As before 2026-11-13: those direct light rays ask a cut-out leaf's material at every "
                                          "unsure point of every leaf they pass, instead of taking its edge as solid or empty from "
                                          "its opacity micromap (as bounce light's rays do). Shadows' edges are exact either way "
                                          "(the light is checked again when the pixel is lit). About 0.15 ms more of the Primary "
                                          "rays row. Off when the editor starts.");
                    if (menu::Item("No Surface Effect", nullptr, tests.testNoSurfaceEffect))
                        tests.testNoSurfaceEffect = !tests.testNoSurfaceEffect;
                    menu::Tip("The scene's Surface Effect (a Surface Effect component: the project's own step after every "
                                          "surface's shader) isn't run. What it costs is the difference in the rows that shade "
                                          "surfaces (Primary rays, Bounce light's): it has no row of its own.");
                    if (menu::Item("No Sky Detail", nullptr, tests.testNoSkyDetail))
                        tests.testNoSkyDetail = !tests.testNoSkyDetail;
                    menu::Tip("The Sky shader's detail (the stars of Sky Atmosphere: worked out for each ray that "
                                          "reaches the sky, not drawn into the sky's map) isn't run. What it costs is the "
                                          "difference in the rows whose rays see the sky (Primary rays, Layer: shade for "
                                          "reflections): it has no row of its own. Nothing to see with Stars at 0.");
                    if (menu::Item("No Post Shader", nullptr, tests.testNoPostShader))
                        tests.testNoPostShader = !tests.testNoPostShader;
                    menu::Tip("The project's own full-screen effect (a Post Shader component) isn't run. What it costs: the "
                                          "\"Post shader\" row.");
                    if (menu::Item("No Fog Shader", nullptr, tests.testNoFogShader))
                        tests.testNoFogShader = !tests.testNoFogShader;
                    menu::Tip("The Fog's own Shader isn't run: the even fog. What it costs: the \"Fog: its shader\" row, and a "
                                          "little of \"Fog: light (froxel grid)\", whose shadows look through its shape.");
                    if (menu::Item("No Volumes", nullptr, tests.testNoVolumes))
                        tests.testNoVolumes = !tests.testNoVolumes;
                    menu::Tip("The scene's Volumes aren't filled, lit or drawn. What they cost: the \"Volumes (their shaders)\" "
                                          "row, and what drops in the Composite, Direct light and \"Fog: light (froxel grid)\" rows, which look "
                                          "through them. Off when the editor starts.");
                    if (menu::Item("No Volume Shadows", nullptr, tests.testNoVolumeShadows))
                        tests.testNoVolumeShadows = !tests.testNoVolumeShadows;
                    menu::Tip("Volumes no longer shadow the ground and objects (they still shadow themselves). Compare the "
                                          "Direct light, Bounce light and Reflection layer rows. Off when the editor starts.");
                    if (menu::Item("No Compute Passes", nullptr, tests.testNoComputePasses))
                        tests.testNoComputePasses = !tests.testNoComputePasses;
                    menu::Tip("The project's own GPU work (Compute Pass components) isn't run: what they last made stays "
                                          "as it was. What they cost: their \"Compute:\" rows.");
                    if (menu::Item("No UI on Textures", nullptr, tests.testNoUiTextures))
                        tests.testNoUiTextures = !tests.testNoUiTextures;
                    menu::Tip("Screens that show on a texture aren't drawn into it: the texture's own picture shows. What they cost: "
                                          "the \"UI on textures\" row, and the light the room gets from them.");
                    if (menu::Item("No Decals", nullptr, tests.testNoDecals))
                        tests.testNoDecals = !tests.testNoDecals;
                    menu::Tip("A measurement: no decals are drawn (the shaders are told the scene has none). Compare "
                                          "the Primary rays row with it on and off: the difference is what the scene's decals cost. "
                                          "Off when the editor starts.");
                    if (menu::Item("Camera's Pass Picks Lights Itself", nullptr, tests.testCameraPicksLight))
                        tests.testCameraPicksLight = !tests.testCameraPicksLight;
                    menu::Tip("As before 2026-12-16: the camera's pass picks each pixel's direct light itself, instead of "
                                          "a pass of its own after it (Stats: Primary rays, light picking). The same picture; compare "
                                          "the two Primary rays rows together with it on and off. Off when the editor starts.");
                    if (menu::Item("Camera Ray and Material Only", nullptr, tests.testCameraLean))
                        tests.testCameraLean = !tests.testCameraLean;
                    menu::Tip("A measurement, wrong on purpose: the camera's pass only traces the camera's ray and runs "
                                          "the surface's material. No mirrors or glass are followed and no light is picked, so there "
                                          "is no direct light and nothing shows in mirrors or through glass. It runs a separate, "
                                          "smaller program, so the Primary rays row shows what a lean camera pass would cost. Not "
                                          "with Camera's Pass Through a Compute Shader. Off when the editor starts.");
                    if (menu::Item("Camera Rays Take Everything as Solid", nullptr, tests.testCameraAllSolid))
                        tests.testCameraAllSolid = !tests.testCameraAllSolid;
                    menu::Tip("A measurement, wrong on purpose: the camera's rays don't ask any surface whether it's "
                                          "solid where they cross it (cut-out leaves show as whole cards). Water and glass are asked "
                                          "too, though for the camera the answer is always yes. Fill the screen with water or glass "
                                          "and compare the Primary rays row: the difference is what asking costs. Off when the "
                                          "editor starts.");
                    if (menu::Item("Nothing Seen Past Water and Glass", nullptr, tests.testNothingPastGlass))
                        tests.testNothingPastGlass = !tests.testNothingPastGlass;
                    menu::Tip("A measurement, wrong on purpose: the view isn't followed through water or glass (nothing "
                                          "under the water or behind the glass but the sky). Fill the screen with water or glass and "
                                          "compare the Primary rays row: the difference is what following the view through costs. "
                                          "Off when the editor starts.");
                    if (menu::Item("First Water or Glass Ends the Pixel", nullptr, tests.testFirstGlassEnds))
                        tests.testFirstGlassEnds = !tests.testFirstGlassEnds;
                    menu::Tip("A measurement, wrong on purpose: where the camera's ray meets water or glass the pixel "
                                          "ends, as sky, with none of the work that follows (glitter, the way on through, the light "
                                          "inside). Fill the screen with water: what the Primary rays row keeps over a screen of sky "
                                          "is the ray finding the water, alone. Off when the editor starts.");
                    if (menu::Item("Water Without Its Look for Ground in Contact", nullptr, tests.testNoContactLook))
                        tests.testNoContactLook = !tests.testNoContactLook;
                    menu::Tip("A measurement: going into water or solid glass, the camera's pass doesn't look for ground "
                                          "touching the surface right there (a short ray of its own; without it a dark line can show "
                                          "along a shore). Compare the Primary rays row. Off when the editor starts.");
                    if (menu::Item("Camera Rays Settle Leaf Edges from Micromaps", nullptr, tests.testCameraMicromaps))
                        tests.testCameraMicromaps = !tests.testCameraMicromaps;
                    menu::Tip("A measurement: the camera's rays take a cut-out leaf's edge as solid or empty from its "
                                          "opacity micromap, as bounce light's rays do, instead of asking the material at every "
                                          "point on an edge. Leaf edges a few texels coarser. Compare the Stats panel's Primary "
                                          "rays row with it on and off: the difference is what exact leaf edges cost the camera. "
                                          "Off when the editor starts.");
                    if (menu::Item("No Reflections on Water and Glass", nullptr, tests.testNoGlassReflection))
                        tests.testNoGlassReflection = !tests.testNoGlassReflection;
                    menu::Tip("Water and glass the camera looks into don't trace or shade what they mirror. Compare the Stats "
                                          "panel's Primary rays, G-buffer time with it on and off. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("No Lamps in the First Glass's Reflection", nullptr, tests.testNoLampsFirstGlass))
                        tests.testNoLampsFirstGlass = !tests.testNoLampsFirstGlass;
                    menu::Tip("Lamps are left out of what the glass or water nearest the camera reflects. "
                                          "To find which reflections make the bright specks in glass: stand still and count them with one of these three "
                                          "on at a time. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("No Lamps in Later Glass's Reflection", nullptr, tests.testNoLampsLaterGlass))
                        tests.testNoLampsLaterGlass = !tests.testNoLampsLaterGlass;
                    menu::Tip("Lamps are left out of what glass seen through other glass, or in a mirror, reflects (a bottle's far side, a bottle behind it). "
                                          "To find which reflections make the bright specks in glass: stand still and count them with one of these three "
                                          "on at a time. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("No Lamps Where Glass Turns the View Back", nullptr, tests.testNoLampsTurnedBack))
                        tests.testNoLampsTurnedBack = !tests.testNoLampsTurnedBack;
                    menu::Tip("Lamps are left out of what the camera sees once glass has turned its ray back, as inside a thick bottle. "
                                          "To find which reflections make the bright specks in glass: stand still and count them with one of these three "
                                          "on at a time. Wrong on purpose. Off when the editor starts.");
                    if (menu::Begin("Lamps in Glass Behind Glass"))
                    {
                        const std::pair<const char*, float> limits[] = { { "No Limit", 0.f }, { "At Most 4", 4.f }, { "At Most 1", 1.f },
                            { "At Most a Quarter", 0.25f } };
                        for (const auto& [name, limit] : limits)
                            if (menu::Item(name, nullptr, tests.glassLampLimit == limit))
                                tests.glassLampLimit = limit;
                        menu::Line();
                        if (menu::Item("Not Denoised (as before)", nullptr, tests.testLaterLampsInLayer))
                            tests.testLaterLampsInLayer = !tests.testLaterLampsInLayer;
                        menu::End();
                    }
                    menu::Tip("The brightest a lamp may show in one frame where glass behind other glass, or in a mirror, reflects it (a bottle's "
                                          "far side): 1 is about a white wall in full light. Lower: fewer bright specks in curved glass, and fainter "
                                          "glints there. Not Denoised: a denoiser plugin gets them in the layer it doesn't denoise, as before. "
                                          "No limit and denoised when the editor starts.");
                    if (menu::Item("No Light Inside Water", nullptr, tests.testNoWaterLight))
                        tests.testNoWaterLight = !tests.testNoWaterLight;
                    menu::Tip("The camera's view through water leaves out the sunlight and skylight the water scatters "
                                          "towards it (and the sun ray that checks it). Compare Primary rays, G-buffer with it on and off. "
                                          "Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Plain Surfaces Under Water and Glass", nullptr, tests.testPlainUnderGlass))
                        tests.testPlainUnderGlass = !tests.testPlainUnderGlass;
                    menu::Tip("What the camera sees through water or glass (the seabed) gets a plain grey surface instead of "
                                          "running its material's shader. Compare Primary rays, G-buffer with it on and off. Wrong on "
                                          "purpose. Off when the editor starts.");
                    if (menu::Item("Camera Sees Surfaces as Light Rays Do", nullptr, tests.testCameraAsLight))
                        tests.testCameraAsLight = !tests.testCameraAsLight;
                    menu::Tip("The camera's hits skip the detail shaders keep for the camera: water without its waves, shore "
                                          "waves and foam (flat, its mesh's normal), and other materials' camera-only detail. Compare "
                                          "Primary rays, G-buffer with it on and off. Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Water Without Shore Features", nullptr, tests.testWaterNoShore))
                        tests.testWaterNoShore = !tests.testWaterNoShore;
                    menu::Tip("The water the camera sees has no shore waves, swash or curling lips (the open sea's waves "
                                          "only), and no caustics on the bottom. Compare Primary rays, G-buffer with it on and off. Wrong "
                                          "on purpose. Off when the editor starts.");
                    if (menu::Item("Shore Map Blended Plainly", nullptr, tests.testShoreMapPlain))
                        tests.testShoreMapPlain = !tests.testShoreMapPlain;
                    menu::Tip("The waves near a shore read the shore map (where crests are, how high) blended in straight "
                                          "lines between its 50 cm cells, as before 2026-11-26, not smoothly: crests in straight pieces "
                                          "with kinks, slabs of water lifted at the waterline. The mesh too, not only what the camera "
                                          "sees. Smooth blending is four texture reads for one: compare the Deform and Primary rays, "
                                          "G-buffer rows. Off when the editor starts.");
                    if (menu::Item("Water's Edge As Before", nullptr, tests.testWaterHardEdge))
                        tests.testWaterHardEdge = !tests.testWaterHardEdge;
                    menu::Tip("The thin water on a beach keeps water's look right to its edge, a hard line, as before "
                                          "2026-11-24 (now it fades out as it thins, unevenly along the beach). For comparing the "
                                          "two: Primary rays, G-buffer with it on and off. Off when the editor starts.");
                    if (menu::Item("Shore Foam As Before", nullptr, tests.testWaterFoamOverSwash))
                        tests.testWaterFoamOverSwash = !tests.testWaterFoamOverSwash;
                    menu::Tip("Breaking waves make foam all the way in to the sand, as before 2026-11-24, even over the "
                                          "thin water running up the beach, where it arrived ahead of the water's edge. For comparing "
                                          "the two. Costs nothing either way. Off when the editor starts.");
                    if (menu::Item("Water Without Foam", nullptr, tests.testWaterNoFoam))
                        tests.testWaterNoFoam = !tests.testWaterNoFoam;
                    menu::Tip("The water the camera sees has no foam. Compare Primary rays, G-buffer with it on and off. "
                                          "Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Flat Water", nullptr, tests.testWaterFlat))
                        tests.testWaterFlat = !tests.testWaterFlat;
                    menu::Tip("The water the camera sees is shaded flat (its mesh still moves): none of its waves' normal, "
                                          "shore waves included, is worked out per pixel. With Water Without Foam too, the water's whole "
                                          "shading; Camera Sees Surfaces as Light Rays Do less that is the terrain's and other materials' "
                                          "share. Compare Primary rays, G-buffer with it on and off. Off when the editor starts.");
                    if (menu::Item("Water Waves Read Evenly", nullptr, tests.testWaterEven))
                        tests.testWaterEven = !tests.testWaterEven;
                    menu::Tip("The waves the camera sees smoothed by one width either way, as before 2026-11-13. Normally "
                                          "smoothed along the view by the rendered pixel's whole length and across it by its width, as "
                                          "a pixel covers the water: a long, thin sliver. With it on, a band of aliasing swims on the "
                                          "sea while the camera rises or falls. Compare Primary rays, G-buffer too. Off when the editor starts.");
                    if (menu::Item("Water Ripples Smoothed x2", nullptr, tests.testWaterSmooth2))
                        tests.testWaterSmooth2 = !tests.testWaterSmooth2;
                    menu::Tip("A diagnostic: the camera's view reads the sea's ripples smoothed over twice the usual "
                                          "footprint (with x4 too: eight times). Wrong on purpose. Off when the editor starts.");
                    if (menu::Item("Water Ripples Smoothed x4", nullptr, tests.testWaterSmooth4))
                        tests.testWaterSmooth4 = !tests.testWaterSmooth4;
                    menu::Tip("As Water Ripples Smoothed x2, over four times the footprint. Off when the editor starts.");
                    if (menu::Item("Sun Glitter Without Its Shadow Ray", nullptr, tests.testGlitterNoShadow))
                        tests.testGlitterNoShadow = !tests.testGlitterNoShadow;
                    menu::Tip("The sun's glitter on water is drawn without checking whether anything blocks the sun "
                                          "(it is never shadowed). For finding a fault: if the glitter's colour changes with this on, "
                                          "the ray that checks the sun is what changes it. Off when the editor starts.");
                    menu::Heading("Caustics");
                    if (menu::Item("Caustics With Every Ray", nullptr, !m_viewer.CausticsHalfRays()))
                        m_viewer.SetCausticsHalfRays(!m_viewer.CausticsHalfRays());
                    menu::Tip("The bright net of sunlight on the shallow sea's bottom is made from every ray, as before "
                                          "2026-11-10 (normally half of them, each carrying twice the light: the same brightness, a "
                                          "little grainier each frame, smoothed over frames). Compare the Stats panel's Caustics row, "
                                          "and the net on the bottom, with it on and off. Off when the editor starts.");
                    menu::End();
                }
                if (menu::Item("Lights Seen in Mirrors", nullptr, m_viewer.TestSettings().lightsInMirrors))
                    m_viewer.TestSettings().lightsInMirrors = !m_viewer.TestSettings().lightsInMirrors;
                menu::Tip("Point and Spot Lights' spheres (their Radius) and particles' lights show as glowing balls in "
                                      "mirrors and sharp reflections, as the renderer models them. Off by default: a fire's lights "
                                      "showed as a bunch of circles. The lights light what's reflected either way. Real time only.");
                if (menu::Item("Show Foam and Whitewater", nullptr, m_viewer.TestSettings().testWaterShowFoam))
                    m_viewer.TestSettings().testWaterShowFoam = !m_viewer.TestSettings().testWaterShowFoam;
                menu::Tip("The water's foam cover is drawn green and its whitewater roll red, the redder the thicker, "
                                      "where the camera sees them, so you can see where they are (they can be subtle in their "
                                      "own white). Off when the editor starts.");
                // The Ocean's outer rings coarser (2026-11-10: its Deform and refit about 1 ms a
                // frame on the laptop, the vegetation's next to nothing). To compare; then a default.
                if (menu::Begin("Ocean Detail"))
                {
                    static const char* const names[] = { "High", "Medium", "Low (default)" };
                    static const char* const tips[] = {
                        "Every ring of the Ocean's moving water at the same detail: 10 cm squares round the camera, 80 cm by "
                        "128 m out. As before 2026-11-10 (Low is the default).",
                        "The two outer rings (32 to 128 m out) at half the squares across: about a third fewer vertices moved "
                        "and refitted each frame (the Stats panel's Deform and Deform refit rows).",
                        "The rings beyond the nearest (16 m out) coarser still: about 55% fewer. Watch the waves' outline "
                        "against the sky and the shore's waves a little way out." };
                    for (uint32_t d = 0; d < 3; ++d)
                    {
                        if (menu::Item(names[d], nullptr, m_viewer.OceanDetail() == d))
                            m_viewer.SetOceanDetail(d);
                        menu::Tip("%s", tips[d]);
                    }
                    menu::End();
                }
                // (Volumetric clouds only, parked since 2026-10-26: the author moved it here from Quality.)
                if (menu::Begin("Cloud Redraw"))
                {
                    if (menu::Item("Every Second", nullptr, m_prefs.cloudRedraw == 1))
                    {
                        m_prefs.cloudRedraw = 1;
                        ImGui::MarkIniSettingsDirty();
                    }
                    menu::Tip("(Volumetric clouds only.) Their picture of the sky is redrawn a share at a time, all of it about "
                                          "once a second: drifting clouds keep up smoothly.");
                    if (menu::Item("Every Two Seconds (default)", nullptr, m_prefs.cloudRedraw != 1))
                    {
                        m_prefs.cloudRedraw = 2;
                        ImGui::MarkIniSettingsDirty();
                    }
                    menu::Tip("Redrawn half as often: half the cost (the Stats panel's Sky and clouds: panorama row). "
                                          "Drifting clouds catch up every two seconds, which can blur those overhead a little. "
                                          "After an edit, the sky still answers at once.");
                    menu::End();
                }
                if (menu::Item("Find Bad Pixels", nullptr, m_viewer.FindBadPixels()))
                    m_viewer.SetFindBadPixels(!m_viewer.FindBadPixels());
                menu::Tip("Each frame, the sky, the clouds and the image are checked for values a picture should never "
                                      "hold (not a number, infinite, or blindingly bright), and the Console says which was first to "
                                      "have them and where: a few such pixels can turn the whole view white. Costs a little while on. "
                                      "Off when the editor starts.");
                if (menu::Item("Noise Meter", nullptr, m_showNoiseMeter))
                    m_showNoiseMeter = !m_showNoiseMeter;
                menu::Tip("How noisy the picture is going into the denoiser and coming out of it, live, for a still view: "
                                      "signal to noise in decibels, over the Scene (its toolbar's Noise button too).");
                if (menu::Item("Compressed Textures", nullptr, m_viewer.CompressTextures()))
                    m_viewer.SetCompressTextures(!m_viewer.CompressTextures());
                menu::Tip("Textures drawn from their compressed copies (BC7: a quarter of the GPU memory, made once in "
                                      "the background and kept in the project's Cache). Off: the plain pictures, to compare the look "
                                      "and the frame time. On when the editor starts.");
                if (menu::Item("Packed Textures", nullptr, m_viewer.PackTextures()))
                    m_viewer.SetPackTextures(!m_viewer.PackTextures());
                menu::Tip("Each material's Roughness, Metallic and Height Maps packed by the engine into one compressed "
                                      "texture of its own (made once in the background, kept in the project's Cache): one texture "
                                      "read and a third of the memory where they came from two or three textures. Off: each read "
                                      "from its own texture, to compare the frame time (Stats: Primary rays, G-buffer and the PT "
                                      "rows) and the memory. Needs Compressed Textures. On when the editor starts.");
                menu::End();
            }
            menu::Line();
            if (menu::Item("Group Hierarchy by Prefab", nullptr, m_prefs.groupByPrefab))
            {
                m_prefs.groupByPrefab = !m_prefs.groupByPrefab;
                m_hierarchyDirty = true;
                ImGui::MarkIniSettingsDirty();   // remembered with the layout
            }
            if (menu::Item("Reset Panel Layout"))
                m_resetLayout = true;
            menu::End();
        }
        if (menu::Begin("Help"))   // (2026-10-20)
        {
            if (menu::Item("Documentation"))
                OpenDocumentation();
            menu::Tip("Opens the reference in your web browser: the editor, writing code and its API, every "
                                  "component, assets and shaders.");
            if (menu::Item("Connect an Agent...", nullptr, m_prefs.agents, !m_viewer.ProjectFolder().empty()))
                m_showConnectAgent = true;
            menu::Tip("Lets an AI agent (one that speaks MCP) work on this project's open scene: off until you "
                                  "switch it on, for this project on this computer.");
            menu::Line();
            if (menu::Item("Show Log File", nullptr, false, !LogFilePath().empty()))
            {
                std::string error;
                if (!RevealInFileBrowser(LogFilePath(), error))
                    log::error("Couldn't show the log file: %s", error.c_str());
            }
            menu::Tip("Every message of this run (and the run before's, Editor-previous.log), with any crash "
                                  "report: what to send when something goes wrong.");
            if (!menu::InTopBar())   // (a Mac's is in the application menu)
            {
                menu::Line();
                if (menu::Item("About RayEngine"))
                    m_showAbout = true;
                menu::Tip("The editor's build, and the software it's built on with their licences.");
            }
            menu::End();
        }
        if (menu::Chosen(menu::kAbout))
            m_showAbout = true;
        menu::EndBar();
    }

    void Editor::DockLayout()
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImGuiID dockspace = ImGui::GetID("EditorDockSpace");

        // Unity's default arrangement, the first time (no saved layout, or one from an older default)
        // or after Reset Panel Layout: Hierarchy on the left, Inspector on the right, one panel below
        // with Explorer, Console and Stats as tabs (Explorer in front), the Scene in the middle.
        // Checked once: later, a missing node is never a reason to rebuild.
        const bool outdated = !m_layoutChecked && m_prefs.layoutVersion != kLayoutVersion;   // or no saved layout
        if (m_resetLayout || outdated || (!m_layoutChecked && !ImGui::DockBuilderGetNode(dockspace)))
        {
            m_resetLayout = false;
            m_sceneMaximized = false;
            ImGui::DockBuilderRemoveNode(dockspace);
            ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
            ImGuiID centre = dockspace;
            const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.18f, nullptr, &centre);
            const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.26f, nullptr, &centre);
            const ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.27f, nullptr, &centre);
            ImGui::DockBuilderDockWindow(kHierarchy, left);
            ImGui::DockBuilderDockWindow(kInspector, right);
            // One panel, three tabs. Their order is the order the panels are drawn (buildUI).
            ImGui::DockBuilderDockWindow(kExplorer, bottom);
            ImGui::DockBuilderDockWindow(kConsole, bottom);
            // The Explorer's tab in front. Asked for over two frames: on a first start the tabs appear
            // in the same frame, and ImGui would otherwise pick the last one (Stats).
            m_focusExplorer = 2;
            ImGui::DockBuilderDockWindow(kScene, centre);
            ImGui::DockBuilderFinish(dockspace);
        }
        m_layoutChecked = true;
        m_prefs.layoutVersion = kLayoutVersion;   // (the default of this version is in place: saved as such)
        // While the Scene is maximized the docked panels stay where they are, just hidden.
        ImGui::DockSpaceOverViewport(dockspace, viewport, m_sceneMaximized ? ImGuiDockNodeFlags_KeepAliveOnly : 0);
    }

    void Editor::HandleShortcuts()
    {
        // Play mode (Ctrl+P, as in Unity) works from anywhere, captured or not.
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, ImGuiInputFlags_RouteGlobal))
            m_playing ? StopPlay() : StartPlay();
        // A screenshot (F9: the author's list, 2026-11-03), from anywhere, playing and flying too.
        if (ImGui::Shortcut(ImGuiKey_F9, ImGuiInputFlags_RouteGlobal))
            TakeScreenshot();
        // A photo (Shift+F9; 2026-11-20): the same, at the highest quality, after the light settles.
        if (ImGui::Shortcut(ImGuiMod_Shift | ImGuiKey_F9, ImGuiInputFlags_RouteGlobal))
            TakePhoto();
        // Flying, the keys move the camera (Ctrl goes down) and nothing else.
        if (m_captured)
            return;
        // Global: work from any panel, except while typing in a field (which has its own undo).
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal))
            Undo();
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_RouteGlobal)
            || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal))
            Redo();
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal))
            Save();
        if (ImGui::Shortcut(ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_A, ImGuiInputFlags_RouteGlobal))
            ToggleActive();
        // (A text field claims Ctrl+Z and the like itself, but not this one: checked here.)
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N, ImGuiInputFlags_RouteGlobal) && !ImGui::GetIO().WantTextInput)
            CreateEmptyGroup();   // Unity's Create Empty
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_F, ImGuiInputFlags_RouteGlobal) && !ImGui::GetIO().WantTextInput
            && !m_playing)
            AlignWithView();   // (Unity's key)

        // Scene panel keys: only while the mouse is over it or it has focus. Keys that change the
        // scene (Delete, Ctrl+D, Ctrl+A) need the Scene to have focus, as Unity sends keys to the
        // focused window: with the mouse merely over the Scene, Ctrl+D pressed in the Hierarchy
        // duplicated twice (once there, once here), and Delete in the Explorer would have deleted
        // instances as well as asking about the asset.
        const ImGuiIO& io = ImGui::GetIO();
        // Playing (mouse freed): the panels' own keys work, the Scene's editing keys don't.
        if (m_playing)
            return;
        if (m_viewportFocused && !io.WantTextInput && m_drag == Drag::None && !m_gizmoDragging)
        {
            if (DeletePressed())
                DeleteSelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
                DuplicateSelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
                SelectAll(false);
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
                CopySelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
                PasteInstances();
        }
        if (!(m_viewportHovered || m_viewportFocused) || io.WantTextInput || io.KeyCtrl || io.KeyAlt)
            return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && m_sceneMaximized)
            m_sceneMaximized = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F, false))
            FrameSelection();
        // Set views (2026-10-27: "top: 1, back: 2, right: 3"): looking at the pivot from
        // above (+Z up the screen), looking forwards (along +Z), at the right side (objects' -X), or from
        // the isometric angle (4: behind and to the right, 35.26 down; 2026-11-03); 5 switches the isometric view (no perspective) on and off.
        if (m_drag == Drag::None && !m_gizmoDragging && !m_flyTool)
        {
            const ImGuiKey keys[4][2] = { { ImGuiKey_1, ImGuiKey_Keypad1 }, { ImGuiKey_2, ImGuiKey_Keypad2 }, { ImGuiKey_3, ImGuiKey_Keypad3 },
                { ImGuiKey_4, ImGuiKey_Keypad4 } };
            for (int v = 0; v < 4; ++v)
                if (ImGui::IsKeyPressed(keys[v][0], false) || ImGui::IsKeyPressed(keys[v][1], false))
                    SetView(SceneView(v));
            if (ImGui::IsKeyPressed(ImGuiKey_5, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad5, false))
                m_viewer.SetIsometric(!m_viewer.Isometric());
            // 6: through a Camera (2026-11-03), and back.
            if (ImGui::IsKeyPressed(ImGuiKey_6, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad6, false))
                ToggleCameraView();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && io.KeyShift)
            m_sceneMaximized = !m_sceneMaximized;   // Shift+Space, as in Unity
        // Render modes, denoiser and mirrors have no keys (2026-10-12): View menu only, until
        // they move to a settings or debug menu.
        // Unity's tools. Not while dragging the camera or a gizmo: the tool would change mid-drag.
        if (m_drag == Drag::None && !m_gizmoDragging)
        {
            const ImGuiKey toolKeys[4] = { ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R };
            const GizmoTool tools[4] = { GizmoTool::View, GizmoTool::Move, GizmoTool::Rotate, GizmoTool::Scale };
            for (int i = 0; i < 4; ++i)
                if (ImGui::IsKeyPressed(toolKeys[i], false))
                {
                    m_tool = tools[i];
                    SetScatterTool(false);
                    SetSculptTool(false);
                }
            if (ImGui::IsKeyPressed(ImGuiKey_B, false))
                SetScatterTool(!m_scatterTool);
            if (ImGui::IsKeyPressed(ImGuiKey_G, false))   // (2026-10-20; G again, or Esc, stops)
                SetFlyTool(!m_flyTool);
            if (ImGui::IsKeyPressed(ImGuiKey_U, false) && !m_playing)   // the UI view (game UI U1)
                SetUiView(!m_uiView);
            // The brush's size, as in painting programs.
            if (m_scatterTool && ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
                m_scatter.radius = std::max(0.1f, m_scatter.radius / 1.2f);
            if (m_scatterTool && ImGui::IsKeyPressed(ImGuiKey_RightBracket))
                m_scatter.radius = std::min(100.f, m_scatter.radius * 1.2f);
            if (m_sculptTool && ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
                m_sculpt.radius = std::max(0.5f, m_sculpt.radius / 1.2f);
            if (m_sculptTool && ImGui::IsKeyPressed(ImGuiKey_RightBracket))
                m_sculpt.radius = std::min(500.f, m_sculpt.radius * 1.2f);
            if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
                m_pivotAtCentre = !m_pivotAtCentre;
            if (ImGui::IsKeyPressed(ImGuiKey_X, false))
                m_localGizmo = !m_localGizmo;
        }
    }

    void Editor::OpenDocumentation()
    {
        // Beside the editor in a package; in the repository for a development build.
        const std::filesystem::path candidates[] = {
            ResourceFolder() / "docs" / "reference.html",
            ThisBuild().source / "docs" / "reference.html",
        };
        for (const std::filesystem::path& page : candidates)
        {
            std::error_code ec;
            if (!std::filesystem::exists(page, ec))
                continue;
            std::string error;
            if (!OpenWithDefaultProgram(page, error))
                log::warning("Couldn't open the documentation (%s): %s.", ToUtf8(page).c_str(), error.c_str());
            return;
        }
        log::warning("The documentation (docs/reference.html) isn't beside the editor.");
    }
}
