// RayEngine - the editor: the window's docked panels (Scene, Hierarchy, Inspector, Console,
// Stats), its menus and shortcuts, and all mouse and keyboard input. Every change goes through a
// command (editor/Commands.h), so undo and redo cover everything.
//
// It is a Donut render pass drawn after the Viewer: the Viewer renders the scene into a texture at
// the Scene panel's size, and the editor shows it there. Built with Dear ImGui's docking branch.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MaterialAsset.h"
#include "editor/Commands.h"
#include "project/Addons.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/LicenseReport.h"
#include "project/RecentProjects.h"
#include "editor/PrefabStage.h"
#include "editor/ConsoleLog.h"
#include "scene/Theme.h"
#include "editor/EditorCamera.h"
#include "editor/ColliderSilhouette.h"
#include "audio/SoundSystem.h"
#include "editor/GizmoMath.h"
#include "editor/HierarchyRows.h"
#include "editor/PlacementEdits.h"
#include "editor/Placing.h"
#include "editor/ImportSession.h"
#include "scene/ComponentReflection.h"
#include "play/NoclipCamera.h"
#include "agents/McpHttp.h"
#include "agents/McpServer.h"
#include "BackgroundCommand.h"
#include "PluginInstall.h"

#include <donut/app/imgui_renderer.h>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ray
{
    class NoiseMeter;
    class Viewer;
    struct Options;
    struct Terrain;
    struct TerrainTileSet;

    // Every editor panel's window flags. Panels don't take keyboard focus when they appear: when a
    // layout loads, all of them appear at once, and a tab group shows the focused panel's tab, so
    // the last one drawn (Stats) would push the saved tab aside on every start.
    inline constexpr ImGuiWindowFlags kPanelFlags = ImGuiWindowFlags_NoFocusOnAppearing;

    // Drag and drop between panels: an asset's Assets-relative path.
    inline constexpr const char* kAssetPayload = "RAY_ASSET";
    // Dragging Hierarchy rows (reordering): the dragged instance's ID.
    inline constexpr const char* kInstancePayload = "RAY_INSTANCE";
    inline constexpr const char* kComponentPayload = "RAY_COMPONENT";   // a component header dragged (prefab mode)

    class Editor : public donut::app::ImGui_Renderer
    {
    public:
        // `console`: the engine's messages, captured from the start of the run (see main.cpp).
        Editor(donut::app::DeviceManager* deviceManager, Viewer& viewer, ConsoleLog& console, const Options& options);
        ~Editor() override;

        // Loads the font, the theme and the saved panel layout. False if ImGui couldn't start.
        bool Init();
        // The window's display scale reported (at start, and moved to another monitor): the framework
        // resets the style to its default then, so the editor's theme is applied again.
        void DisplayScaleChanged(float scaleX, float scaleY) override;

        // The engine to start once the window has closed (File > Open Project or New Project: the
        // editor opens again on the other project, as Unity does). Empty: none.
        [[nodiscard]] const std::vector<std::string>& LaunchOnExit() const { return m_launchOnExit; }

        // The Explorer's tree of the Assets folder, rebuilt when the project's files change.
        struct AssetNode
        {
            std::string name;
            std::string path;                   // Assets-relative
            bool folder = false;
            std::vector<AssetNode> children;
        };

        void Animate(float elapsedSeconds) override;
        // During a drag the editor measures the mouse itself (see Animate) and ignores the
        // window's position events, so nothing is counted twice.
        bool MousePosUpdate(double x, double y) override;
        bool MouseButtonUpdate(int button, int action, int mods) override;

    protected:
        void buildUI() override;

    private:
        // Editor.cpp: the frame, menus, layout, shortcuts.
        void SyncWithScene();
        void DrawMenuBar();
        void DockLayout();
        void HandleShortcuts();
        void Execute(std::unique_ptr<Command> command);
        void Undo();
        void Redo();
        void FrameSelection();
        // The same for these objects (an agent's frame_objects); none: the whole scene.
        void FrameObjects(const std::vector<std::string>& ids);
        // The set views (View > Camera; 1 to 4 over the Scene): the camera turned to look at its pivot
        // from above, behind, the right, or the isometric angle.
        enum class SceneView { Top, Back, Right, IsometricAngle };
        void SetView(SceneView view);

        // Saving (Ctrl+S), and Unity's "save changes?" prompt before closing the window or
        // opening another scene with unsaved changes.
        void Save();
        void RequestOpenScene(const std::string& path);
        void DrawUnsavedPrompt();
        // The Scene view through the selected Camera (or the game's), or back to its own (View > Camera > Look Through Camera, 6).
        void ToggleCameraView();
        // Play asked for while the code doesn't build (its errors only in the Console till then: 2026-11-03).
        void DrawCodeBrokenPrompt();
        // A mesh dropped where a prefab goes (the Scene or the Hierarchy): a box saying what to do (the author,
        // 2026-11-16: a popup here, though errors otherwise go to the Console).
        void DrawMeshDropNotice();
        void DrawSoundInspector(const AssetRecord& record);
        // The sound the Inspector shows: its file and what it holds; the preview playing (0: none).
        Guid m_soundInfoGuid, m_soundPreviewGuid;
        uint64_t m_soundInfoHash = 0;
        std::shared_ptr<const std::vector<uint8_t>> m_soundInfoBytes;
        SoundInfo m_soundInfo;
        std::string m_soundInfoError;
        uint32_t m_soundPreview = 0;
        // EditorCapture.cpp (the author's list, 2026-11-03/04). A screenshot of the Scene view (F9, View >
        // Take Screenshot) into the Pictures folder, said in the Console and in a notice over the Scene
        // (the Console may be hidden), with Show in Folder.
        void TakeScreenshot();
        // View > Take Photo (Viewer::StartPhoto): its notice says it's settling, then where it went.
        void TakePhoto();
        bool m_screenshotIsPhoto = false;
        void DrawScreenshotNotice(const ImVec2& origin, const ImVec2& size);
        // Align with View (Ctrl+Shift+F, View > Camera, a Camera's Inspector): the selected object moved
        // and turned to the Scene view's place and direction; one undo step.
        void AlignWithView();

        // Projects: File > New Project, Open Project, Open Recent, and the start screen when none
        // is open. Switching closes the editor (asking about unsaved changes) and opens it again.
        void DrawProjectMenuItems();
        void DrawProjectDialogs();
        void DrawStartScreen();
        void BeginOpenProject();
        void BeginNewProject();
        bool SwitchProject(const std::filesystem::path& folder, bool create);
        enum class ProjectDialog { None, New, Open };
        ProjectDialog m_projectDialog = ProjectDialog::None;
        bool m_openProjectDialog = false;
        char m_newProjectName[128] = "My Project";
        char m_projectLocation[1024] = "";
        std::string m_projectDialogError;
        RecentProjects m_recentProjects;
        std::vector<std::string> m_launchOnExit;
        // The scene's (kept aside while prefab mode is open), and the prefab's without Auto Save.
        [[nodiscard]] bool SceneUnsaved() const
        {
            return InPrefabMode() ? (m_sceneStash && m_historyStash.HasUnsavedChanges()) : (m_scene && m_history.HasUnsavedChanges());
        }
        [[nodiscard]] bool PrefabUnsaved() const { return m_prefabStage && m_prefabStage->Unsaved(); }
        [[nodiscard]] bool HasUnsavedChanges() const { return SceneUnsaved() || PrefabUnsaved(); }

        // EditorPrefabMode.cpp: prefab edit mode (step 8a; PrefabStage holds its model). Opening
        // from the scene keeps the scene's editor state (selection, undo history) aside; the stage
        // gets its own until prefab mode is left. Opening a nested prefab from inside goes one level
        // deeper (the breadcrumb bar shows the way back).
        [[nodiscard]] bool InPrefabMode() const { return m_prefabStage != nullptr; }
        void OpenPrefab(const Guid& prefab);
        // Back one level (`levels` = 1), or out to the scene (all of them). Asks first when the
        // prefab has edits not saved (Auto Save off).
        void RequestLeavePrefab(size_t levels);
        void LeavePrefab(size_t levels);
        // Makes the stage for one prefab (the scene already put aside) and enters it.
        void OpenPrefabAgain(const Guid& prefab);
        // Drops prefab mode without baking (the world was cleared under it).
        void AbandonPrefabMode();
        // Folds the preview's pending edits into the prefab (one undo step), once no gesture is in
        // progress. Called every frame and before undo, redo, saving and leaving.
        void BakePrefabEdits(bool force = false);
        void SavePrefab();
        void DrawPrefabBar();
        // Prefab mode's own structural edits of the prefab's entities (the selection's).
        [[nodiscard]] bool PrefabModeDelete();
        [[nodiscard]] bool PrefabModeDuplicate();
        [[nodiscard]] bool PrefabModeMove(const std::vector<std::string>& ids, const std::string& parent);
        void PrefabModeReorder(const std::string& address, const std::string& moved, const std::string& before);
        // The prefab's own entity a stage address is ("" for the root), or no value for something a
        // nested prefab brings (or another instance).
        [[nodiscard]] std::optional<std::string> PrefabEntityOf(const std::string& address) const;
        [[nodiscard]] bool IsPrefabRoot(const std::string& address) const
        {
            return InPrefabMode() && address == m_prefabStage->PreviewId();
        }
        struct PrefabLevel
        {
            Guid guid;
            std::string path;
        };
        std::vector<PrefabLevel> m_prefabTrail;     // the prefabs opened, outermost first
        std::unique_ptr<PrefabStage> m_prefabStage;
        std::unique_ptr<EditorScene> m_sceneStash;  // the scene's, while prefab mode is open
        CommandHistory m_historyStash;
        size_t m_bakeMark = 0;                      // the stage history's steps up to here are baked
        bool m_prefabAutoSave = true;               // remembered between openings, as Unity's toggle
        size_t m_leaveLevels = 0;                   // waiting for the prompt: how far to go back
        bool m_sceneChangedByPrefab = false;        // a prefab edit took overrides from the scene's instances

        // Keeps a floating panel's title bar on screen, so it can always be grabbed again.
        void KeepReachable();
        // The mouse cursor ImGui asks for (resize arrows on panel edges, a text cursor in fields),
        // and hiding and locking it during drags so they never stop at the screen's edge.
        void UpdateMouseCursor();

        // EditorViewport.cpp: the Scene panel.
        void DrawScenePanel();
        void DrawSceneContents();
        void HandleViewportInput(const ImVec2& origin, const ImVec2& size);
        void DrawSceneToolbar();
        // The move, rotate or scale gizmo on the selection (ImGuizmo), and its drags as commands.
        void DrawGizmo(const ImVec2& origin, const ImVec2& size);
        [[nodiscard]] donut::math::float3 SelectionCentre();
        void ApplyPick();
        // Box selection: every instance whose bounds overlap the rectangle dragged in the Scene,
        // updated live while dragging (one undo step when released).
        void UpdateBoxSelection(const ImVec2& origin, const ImVec2& size, bool released);
        struct BoxCandidate
        {
            std::string id;
            donut::math::float2 min, max;   // its bounds on screen, in panel pixels
        };
        std::vector<BoxCandidate> m_boxCandidates;      // measured once when the box starts
        bool m_boxMeasured = false;
        std::vector<std::string> m_boxStartSelection;   // the selection before the box
        std::vector<std::string> m_boxShown;            // what the box selects right now
        donut::math::float3 m_boxCameraPosition = { 0.f, 0.f, 0.f };
        donut::math::float3 m_boxCameraForward = { 0.f, 0.f, 0.f };
        void SendOutline();

        // EditorPlay.cpp: play mode (gameplay plan G1). Play (the Scene toolbar's button, Ctrl+P)
        // turns the Scene panel into the game's view: the mouse is captured and flies the camera
        // (play/NoclipCamera); Esc frees it, a click in the Scene takes it again; Stop puts the
        // editor's camera back. Editing tools, gizmos and the outline are off meanwhile.
        [[nodiscard]] bool CanPlay() const { return m_scene && !InPrefabMode(); }
        void StartPlay();
        void StopPlay();
        // The Fly tool (2026-10-19: "this mode would be SUPER useful for just regular old
        // scene construction"): the same flying while editing; Esc ends it, the camera stays.
        void SetFlyTool(bool on);
        // Each frame while playing or flying, from the Scene panel: capture, keys, the camera.
        void UpdateFlying(const ImVec2& origin, const ImVec2& size);
        void DrawFlyOverlay(const ImVec2& origin, const ImVec2& size);
        bool m_playing = false;
        uint32_t m_playErrorsBefore = 0;     // the Console's errors as Play started: a new one brings it forward
        bool m_consoleRaised = false;        // ...once a Play
        bool m_flyTool = false;
        // EditorUi.cpp, game UI U1 (docs/plans/ui.md): Create > UI, and the UI view (U, or the toolbar's
        // UI): the Screens laid out for a screen shape inside the Scene panel; click to select an
        // element, drag to move it, its handles to resize it, snapping to its parent and siblings.
        void DrawUiCreateItems();
        void DrawUiToolbar();   // the toolbar's UI button and screen shape
        void CreateUiElement(const std::string& type);
        void SetUiView(bool on);
        // Ready-made objects with their code (U4d, editor/CodeTemplates): Create > Recipes (HUD,
        // Pause Menu, the players). Writes the recipe's code if it isn't in, waits for it to build
        // (UpdateCodeTemplate, each frame), then places the prefab (made the first time).
        void DrawCodeTemplateItems();
        void CreateFromCodeTemplate(size_t index);
        void UpdateCodeTemplate();
        bool PlaceCodeTemplate(size_t index);
        size_t m_templateWaiting = SIZE_MAX;   // CodeTemplates()'s index waiting for its code to build
        bool m_templateSawBuild = false;       // ...and the build it waits for has started
        void DrawUiView(const ImVec2& origin, const ImVec2& size);
        // Writes `fields` of an element's Rect (one undo step per `gesture`).
        void SetUiRectFields(flecs::entity element, const Json::Value& fields, uint64_t gesture);
        bool m_uiView = false;
        int m_uiShape = 0;   // kUiShapes
        enum class UiDrag { None, Move, Resize };
        UiDrag m_uiDrag = UiDrag::None;
        int m_uiHandle = 0;                // Resize: which (bit 1 left, 2 right, 4 top, 8 bottom)
        flecs::entity_t m_uiDragEntity = 0;
        ImVec2 m_uiDragStart;              // the mouse, screen pixels
        float m_uiDragBox[4] = {};         // the element's box when the drag began: points, x0 y0 x1 y1
        float m_uiDragInner[4] = {};       // its parent's inside then, points
        std::vector<std::pair<ImVec2, ImVec2>> m_uiGuides;   // snapping guides this frame, screen pixels
        // Edits, undo and saving wait while playing (gameplay G2): true (and a Console note now and
        // then) if playing.
        bool RefuseWhilePlaying(const char* what);
        double m_refusedAt = -100.0;
        // EditorColliders.cpp (physics PH2): colliders as green wireframes in the Scene panel, the
        // selection's, or every one (View > Debug > Show All Colliders; not remembered).
        void DrawColliders(const ImVec2& origin, const ImVec2& size);
        // Every Volume's box in the Scene panel, faintly; a selected one's brighter, with an inner one where its Edge Fade ends
        // (decision 0025, step 2). A click on an edge selects it (there's no surface to click): VolumeEdgeAt, the one under the mouse.
        void DrawVolumes(const ImVec2& origin, const ImVec2& size);
        [[nodiscard]] flecs::entity VolumeEdgeAt(const ImVec2& origin, const ImVec2& size, const ImVec2& mouse);
        void SelectClicked(flecs::entity instance);   // (an ordinary click's, Shift's and Ctrl's rules; none: a click on nothing)
        void DrawGameDebug(const ImVec2& origin, const ImVec2& size);
        bool m_showAllColliders = false;
        // Invisible dense mesh colliders' silhouettes (editor/ColliderSilhouette.h), by mesh asset, and
        // the lines of the one being drawn.
        std::unordered_map<Guid, std::unique_ptr<SilhouetteMesh>> m_colliderSilhouettes;
        std::vector<std::pair<donut::math::float3, donut::math::float3>> m_silhouetteLines;
        // Help > Documentation: docs/reference.html in the browser.
        void OpenDocumentation();
        // Agents (docs/plans/agents.md, A2; EditorAgents.cpp): the MCP server, switched on per project
        // (Help > Connect an Agent), its messages answered each frame on this thread.
        void UpdateAgents();
        void DrawConnectAgent();
        void DrawAbout();   // Help > About RayEngine (EditorAbout.cpp)
        // Installing a denoiser plugin's files (EditorPluginInstall.cpp): the offer under Graphics Settings' Denoiser,
        // and the window that shows its maker's terms, downloads and says to restart.
        void DrawPluginInstallOffer();
        void DrawPluginInstall();
        PluginInstall m_pluginInstall;
        bool m_showPluginInstall = false;
        bool m_pluginTermsAccepted = false;
        // File > Build Settings (game builds GB1): the game's scenes, its name and icon, and
        // building it (GB4: EditorBuildSettings.cpp). File > Build Game builds at once into the folder
        // last used (Build Settings opens to show it).
        void DrawBuildSettings();
        void DrawAudioSettings(float labelWidth);   // (Build Settings > Audio: EditorAudioSettings.cpp)
        void DrawMixer();                           // (View > Mixer: EditorMixer.cpp)
        // View > Camera Path (EditorFilming.cpp): laying a camera move out, watching it and filming it.
        void DrawCameraPathWindow();
        void UpdateCameraPath();                    // the marker moved on, the Scene view put there
        void DrawFilming();
        void DrawFilmSaid();
        flecs::entity ShownPath();                  // the path the window shows
        void NewCameraPath();
        void AddCameraKey(flecs::entity path, float seconds);   // where the Scene view is
        void StartFilming(flecs::entity path);
        void DrawCameraPaths(const ImVec2& origin, const ImVec2& size);   // in the Scene view: each path's line, a small camera a key
        [[nodiscard]] flecs::entity CameraKeyAt(const ImVec2& origin, const ImVec2& size, const ImVec2& mouse);
        void DrawNavigationWindow();                // (View > Navigation: EditorNavigation.cpp)
        void DrawNavigation(const ImVec2& origin, const ImVec2& size);   // (its mesh over the Scene panel)
        void DrawGameBuild();
        // Build Settings' tabs (EditorBuildSettings.cpp; 2026-11-19).
        void LoadGameBuildSettings();
        void DrawGameIdentity(float labelWidth);
        void DrawGameScenes();
        void DrawAlwaysLoaded();
        void DrawGraphicsDefaults(float labelWidth);
        void StartGameBuild();
        void UpdateGameBuild();
        bool m_showBuildSettings = false;
        // File > License Report (EditorLicenseReport.cpp; 2026-11-20): every source recorded, the
        // same ones together, what's missing or unsure counted; read when opened and on Refresh.
        bool m_showLicenseReport = false;
        bool m_licenseReportGameOnly = true;
        bool m_licenseReportRead = false;
        LicenseReport m_licenseReport;
        void DrawLicenseReport();
        bool m_showMixer = false;   // View > Mixer (sound S3c)
        bool m_showCameraPath = false;
        bool m_showNoiseMeter = false;
        std::string m_pathShownId;      // the path the window shows (its address)
        float m_pathTime = 0.f;         // the marker, seconds
        bool m_pathPlaying = false;     // Preview
        bool m_pathThrough = false;     // the Scene view follows the path
        std::string m_pathDragged;      // the key being dragged along the strip ("": the marker)
        bool m_pathDragMoved = false;
        float m_pathStripSeconds = 2.f; // how much time the strip shows
        struct FilmSaid                 // the last film's result, shown till the next
        {
            std::filesystem::path file;
            std::string error;
            uint32_t pictures = 0;
        };
        std::optional<FilmSaid> m_filmSaid;
        bool m_showNavigation = false;   // View > Navigation (AI navigation N1): its window, and the mesh drawn while open
        int m_navigationType = 0;        // the agent type whose mesh is drawn
        // Edit > Graphics Settings (2026-11-01; EditorGraphicsSettings.cpp): the denoiser (the
        // editor's own) and every setting a game's graphics settings hold (GameGraphics),
        // this machine's, each with its cost now. Dockable; whether it's open is remembered.
        void DrawGraphicsSettings();
        // The settings as the editor keeps them: the game's own while it set them (ray::Graphics::Set
        // while playing), else this machine's (m_prefs).
        void SetResolutionPref(uint32_t mode);
        void SetBouncesPref(uint32_t bounces);
        void SetLightSamplesPref(uint32_t samples);
        void SetFogQualityPref(uint32_t quality);
        void SetTextureQualityPref(uint32_t quality);
        void SetMutedPref(bool muted);
        void SetResolutionScalePref(uint32_t percent);
        BackgroundCommand m_gameBuild;                      // RayEngine --build-game, run in the background
        std::vector<std::string> m_gameBuildLog;            // its output so far
        std::optional<int> m_gameBuildResult;               // its exit code once finished (0: built)
        std::filesystem::path m_gameBuildProgram;           // the game's program, once built
        std::filesystem::path m_gameBuildShown;             // what a person opens: the program, or a Mac's app
        char m_gameBuildFolder[1024] = {};                  // where to (UserSettings/GameBuild.txt)
        char m_gameName[128] = {};
        bool m_gameBuildLoaded = false;                     // the two fields above read for this project
        bool m_gameBuildScroll = false;                     // the log follows new lines
        bool m_buildGameAsked = false;                      // File > Build Game: build once Build Settings is drawn
        void DrawAgentSavePrompt();
        bool m_agentAsksToSave = false;   // an agent asked to save the scene (save_scene): the user answers
        void StartAgentServer();
        std::unique_ptr<McpServer> m_mcp;
        std::unique_ptr<McpHttp> m_mcpHttp;
        bool m_showConnectAgent = false;
        bool m_showAbout = false;
        void DrawAgentIndicator(float width);   // the Scene toolbar's Agent button, `width` wide
        [[nodiscard]] bool AgentConnected() const { return m_mcpHttp && m_mcpHttp->Running() && m_mcp && m_mcp->Connections() > 0; }
        bool m_mcpFailed = false;       // couldn't listen (the port taken): not retried until the settings change
        int m_mcpConnectionsSeen = 0;
        // Drawing for agents (UpdateAgents): how long after an agent's call the editor draws though
        // another window has focus, and how many fresh frames a picture waits for (at most a second).
        static constexpr double kAgentDrawSeconds = 3.0;
        static constexpr uint64_t kAgentPictureFrames = 20;
        double m_pictureAskedAt = 0.0;         // (McpServer::Now: when the waiting picture was first asked for)
        uint64_t m_pictureAskedFrame = 0;
        char m_mcpPortText[8] = {};
        std::string m_desktopAppNote;   // (Help > Connect an Agent: how adding to the desktop app went)
        // EditorCode.cpp: the project's code files, assets like the rest (2026-12-22).
        void DrawCodeMenu();                        // Open in Visual Studio, Build Code
        void DrawCodeInspector(const AssetRecord& record);
        void CreateComponentIn(const std::string& parent);   // asks its name, then makes the file in this folder of Assets
        void DrawComponentPrompt();
        std::string m_componentFolder, m_componentError;
        char m_componentName[128] = {};
        bool m_openComponentPrompt = false;
        // Add-ons (EditorAddons.cpp; project/Addons.h).
        bool TakeDroppedAddon();                    // an add-on dropped on the window: reads it, opens its prompt
        void DrawAddonPrompt();
        void DrawAddonNote(const std::string& folder);   // the Inspector's, for a folder that is one
        const std::vector<Addon>& Addons();         // the project's
        std::vector<Addon> m_addons;
        uint64_t m_addonsVersion = UINT64_MAX;
        std::future<AddonPackage> m_addonReading;
        AddonPackage m_addonPackage;
        std::string m_addonSource;
        bool m_openAddonPrompt = false;
        bool m_captured = false;                    // the mouse flies the camera (hidden, held still)
        bool m_captureRequested = false;            // take the mouse at the Scene panel's next frame
        bool m_gameLockedBefore = false;            // the game had the cursor locked last frame (ray::Input::SetCursor)
        donut::math::float2 m_captureLook = { 0.f, 0.f };   // mouse movement while captured, since last frame
        double m_captureAtX = 0.0, m_captureAtY = 0.0;      // where the cursor is held: the Scene's centre
        NoclipCamera m_noclip;
        EditorCamera m_cameraBeforePlay;            // put back on Stop
        bool m_outlineBeforePlay = true;
        uint64_t m_playGeneration = 0;              // the scene played (another one opening stops play)
        // The undo history of the scene Play was pressed in, while the game is in another of its
        // scenes (ray::Scene::Load); back with that scene on Stop.
        std::optional<CommandHistory> m_playHistoryStash;

        // EditorPlacing.cpp: placing on surfaces (step 8c). Rays through points of the Scene panel,
        // answered a frame or two later (Viewer::RequestSurfaceHits); the answer's ID says which
        // tool asked.
        enum class SurfaceUse : uint64_t { Preview = 1, Snap = 2, Brush = 3 };
        uint64_t RequestSurface(SurfaceUse use, std::vector<donut::math::float2> points, std::vector<flecs::entity_t> ignore);
        void TakeSurfaceAnswers();
        uint64_t m_surfaceCounter = 0;
        // A prefab dragged over the Scene follows the cursor on the surface under it (Unity's drag
        // preview): a real instance while dragged, not in the history; the drop places it (one
        // undo step); leaving the Scene or cancelling takes it away.
        void UpdateDragPreview(const Guid& prefab, const donut::math::float2& uv);
        void EndDragPreview(bool place);
        std::string m_previewId;
        Guid m_previewPrefab;
        bool m_previewPlaced = false;               // a surface answer has put it under the cursor
        std::vector<flecs::entity_t> m_previewEntities;
        // Ctrl+Shift while dragging the move handle: the pivot on the surface under the cursor.
        void SnapToSurface(const ImVec2& origin, const ImVec2& size, donut::math::affine3& now);
        std::optional<SurfacePoint> m_snapHit;
        uint64_t m_snapSince = 0;                   // answers to requests before the drag began are old
        std::vector<flecs::entity_t> m_snapIgnore;  // the selection's entities (for the drag)
        // The scatter brush (B): paints the Scatter panel's prefabs onto surfaces; Shift erases them.
        void SetScatterTool(bool on);
        void UpdateScatterBrush(const ImVec2& origin, const ImVec2& size);
        void ApplyBrush(uint64_t id, const std::vector<SurfacePoint>& hits);
        void BeginBrushStroke();
        void EndBrushStroke();
        void DrawScatterPanel();
        bool m_scatterTool = false;
        bool m_focusScatterPanel = false;
        ScatterSettings m_scatter;
        std::mt19937 m_scatterRandom{ 20261012u };
        std::optional<SurfacePoint> m_brushCentre;   // the surface under the brush's centre, last answer
        float m_brushPixels = 60.f;
        bool m_brushErase = false;
        uint64_t m_brushGesture = 0;
        uint64_t m_brushDabId = 0;                  // the dab waiting for its answer
        double m_brushDabAsked = 0.0;
        int m_brushDabs = 0;
        donut::math::float2 m_brushLastDab = { 0.f, 0.f };
        double m_brushDabTime = 0.0;
        std::string m_brushParent;                  // the Group the stroke paints into ("" = top level)

        // EditorSculpt.cpp: sculpting a Terrain (terrain T2). Its tools are in the Terrain component
        // in the Inspector; a left drag in the Scene sculpts, one dab a frame, one undo step a stroke.
        void DrawSculptTools(const std::string& instance, const ComponentView& component);
        void SetSculptTool(bool on);
        void DrawLoadingScreen();   // while the project opens (Viewer::Loading)
        void UpdateSculptBrush(const ImVec2& origin, const ImVec2& size);
        void BeginSculptStroke();
        void EndSculptStroke();
        bool m_sculptTool = false;
        SculptBrush m_sculpt;
        SculptTool m_lastSculptTool = SculptTool::Raise;   // (the Sculpt mode's tool, to come back to)
        std::string m_sculptInstance;               // the Terrain's instance the tool was picked on
        std::string m_sculptComponent;              // its Terrain component
        std::string m_paintLayer;                   // T4b: the layer the Paint tool paints, by its id
        std::string m_paintGrass;                   // T7b: the grass type the Grass tool paints, by its id
        std::string m_treeType;                     // T6c: the tree type the Trees tool places and erases, by its id
        float m_treeAttempts = 0.f;                 // T6c: placing builds up with time held (Strength)
        void TreeDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, donut::math::float2 centre,
            bool erase, bool restore);
        void PaintGrassDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, donut::math::float2 centre,
            bool less, bool clear);
        void PaintDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, donut::math::float2 centre,
            bool less, bool clear);
        struct SculptStroke
        {
            uint64_t gesture = 0;
            bool started = false;                   // the first dab has been made
            bool makesData = false;                 // the first dab gives the Terrain data of its own
            bool dataMade = false;                  // painting: that first dab has been made (several commands a dab)
            bool failed = false;
            std::string data;                       // the data the stroke sculpts
            std::string fromData;                   // what it had before
            float target = 0.f;                     // Flatten: the height where the stroke began
        };
        SculptStroke m_sculptStroke;

        // EditorPanels.cpp: Hierarchy, Inspector, Console, Stats.
        void DrawHierarchy();
        void DrawHierarchyContents();
        void DrawImportFooter();
        void DrawImportLockedNotice();   // another scene asked for while an import is open
        bool m_importLockedNotice = false;
        bool m_draftDeleteNotice = false;   // a draft (or what holds one) asked to be deleted in the import's preview   // the Import Assistant, at the Hierarchy's bottom once there are drafts
        bool DrawImportProgress();   // what a worker is on, with a bar; false when none is running
        void DrawInspector();
        void DrawPreviewedMaterial(flecs::entity instance);
        std::string PreviewedMaterialPath(flecs::entity instance) const;   // a Material Preview's material file
        std::string PreviewedMaterialDragged() const;                      // the Hierarchy row dragged, if one   // a Material Preview's material, above its components
        void DrawConsole();
        // One generated Inspector field (an asset reference: picker, drop target, revert).
        void DrawField(const ComponentView& component, const FieldView& field);
        // Sets a field on every selected instance that has it (one undo step; `value` null: revert).
        void SetFieldValue(const ComponentView& component, const FieldView& field, const Json::Value& value, uint64_t gesture = 0);
        // Game UI U4b: a field linked to a Theme value (shown by the value's name), the Link to Theme menu,
        // and linking or unlinking (`link` ""), one undo step for the selection. Unlinking keeps the value
        // it showed as its own.
        void DrawThemeLinkedField(const ComponentView& component, const FieldView& field, bool labelHovered);
        void ThemeLinkMenu(const ComponentView& component, const FieldView& field);
        void SetThemeLink(const ComponentView& component, const FieldView& field, const std::string& link);
        void AddThemeLinkChanges(const ComponentView& component, const FieldView& field, const std::string& link,
            std::vector<OverrideCommand::Change>& changes);
        // The Theme list at the top of an object with UI components (2026-11-12): None, or a Theme
        // whose values its own components' fields all take (a Button's Panel, its words, its corners),
        // one undo step; None unlinks them, keeping the values. Its children have their own.
        void DrawThemeChoice();
        // A List field (terrain T1: a Terrain's Layers and Height steps), its row's label drawn:
        // each entry a foldout of its fields; every change sends the whole list (EditorListField.cpp).
        void DrawListField(const ComponentView& component, const FieldView& field, bool labelHovered,
            const std::function<void(const Json::Value&, uint64_t)>& setValue);
        // A list's count and Add button (Add asks which kind for entries with a Type or Input), and
        // its entries, `depth` levels in (a layer's Rules inside its entry); `written` the list as
        // the file has it (entry ids key the foldouts).
        void DrawListAdd(const ValueField& spec, const Json::Value& list, const std::function<void(const Json::Value&, uint64_t)>& setValue);
        void DrawListEntries(const ValueField& spec, const Json::Value& list, const Json::Value& written,
            const std::function<void(const Json::Value&, uint64_t)>& setValue, int depth);
        // An entry's texture or heightmap field: the new GUID ("" none) when one is chosen.
        std::optional<std::string> EntryAssetField(const struct ValueField& field, const std::string& value);
        Json::Value m_listLayers;   // the component's `layers` while its lists draw (a grass rule's Layer field)
        [[nodiscard]] std::string AssetLabel(const Json::Value& value) const;
        // The Inspector's Prefab field: click shows it in the Explorer; pick or drop to swap.
        void DrawPrefabField(const Guid& prefabGuid, bool mixed);
        void DrawPartField(flecs::entity part);
        // The prefab picker popup (Unity's object picker); the prefab chosen, the frame it is.
        std::optional<Guid> PrefabPicker(const char* popup, const Guid& current);
        // The Inspector's Prefab field on a nested prefab part: swaps it on the selected instances.
        void SwapNestedPrefab(const Guid& prefab);
        void DrawNameField(flecs::entity entity, bool several);
        void DrawComponentHeaderMenu(const ComponentView& component);
        void DrawAddComponent();
        void RunComponentCommand(ComponentCommand::Action action, const std::string& type, const std::string& label);
        char m_nameBuffer[256] = {};
        std::string m_nameEditing;          // the address whose name the Inspector is editing
        bool m_nameFieldActive = false;     // being typed in (last frame)
        void ReplacePrefab(const Guid& prefab);
        // The Stats, over the Scene view's top right corner while its toolbar's Stats button is on.
        void DrawSceneStats(const ImVec2& origin, const ImVec2& size);
        // The noise meter, over its top left corner while the Noise button is on (EditorNoiseMeter.cpp; --developer-menus only).
        void DrawSceneNoise(const ImVec2& origin, const ImVec2& size);
        void DrawNoiseReadings(NoiseMeter& light, NoiseMeter& in, NoiseMeter& out);

        // EditorAssetInspector.cpp: an asset clicked in the Explorer, shown in the Inspector (step
        // 8b), as in Unity: the scene's selection is cleared, and selecting in the scene again
        // brings the Inspector back to it. Pinging an asset (clicking an Inspector field) doesn't.
        void InspectAsset(const std::string& path);
        // Draws the inspected asset; false when no asset is inspected (the scene's selection is).
        bool DrawAssetInspector();
        void DrawMaterialInspector(const AssetRecord& record);
        // A Theme (game UI U4b): its named values, edited, added, renamed and removed (each an undo step).
        void DrawThemeInspector(const AssetRecord& record);
        void SetTheme(const ThemeData& next, const std::string& what);
        Guid m_themeGuid;                           // the Theme shown, as last read
        uint64_t m_themeRead = 0;                   // the project files' version it was read at
        ThemeData m_theme;
        std::string m_themeError;
        std::string m_themeRenaming;                // the value being renamed (its id), or ""
        char m_themeRenameText[64] = {};
        void DrawMeshInspector(const AssetRecord& record);
        void DrawHumanoidSection(const AssetRecord& record);
        void DrawClipEvents(const AssetRecord& record, const std::string& clip, const std::string& clipGuid, float seconds);
        void DrawTextureInspector(const AssetRecord& record);
        void DrawPrefabInspector(const AssetRecord& record);
        void DrawShaderInspector(const AssetRecord& record);
        // An asset slot in the asset views (a material's texture, a mesh slot's material): the
        // asset's name in a box (click pings it; Delete clears it once clicked), a picker, and a
        // drop target. Returns true with `chosen` (null: None) when it was changed.
        bool AssetSlotField(const char* label, const char* tooltip, AssetType type, const Guid& current, const char* none, Guid& chosen);
        // Unity's object picker for any asset type; `none` (non-null) offers a None row.
        std::optional<Guid> AssetPicker(const char* popup, AssetType type, const Guid& current, const char* none);
        // The search pickers' shared parts: the highlighted row (Up, Down, Enter), and while the Import
        // Assistant has drafts, "This pack only" for materials and textures (2026-11-21: "limit it to
        // only materials in the imported content, while in import mode"), on by default.
        int m_pickerCursor = -1;
        bool m_pickerPackOnly = true;
        void DrawPickerScope(AssetType type);
        [[nodiscard]] bool PickerHides(const std::string& path, AssetType type) const;
        // One edit of the inspected material: a step in the undo history, the file written. Edits
        // while a field is held (a drag, the colour picker) are one step.
        void SetMaterial(const MaterialAsset& next, const char* what);
        std::string m_inspectedAssetPath;           // a file or a folder (Assets-relative)
        Guid m_inspectedAssetGuid;                  // the file's (follows renames); null for a folder
        const EditorScene* m_inspectedAssetScene = nullptr;   // the scene (or stage) whose selection it replaced
        uint64_t m_inspectedAssetSelection = 0;     // that selection's version then
        Guid m_materialGuid;                        // the material shown, as last read
        uint64_t m_materialRead = 0;                // the project files' version it was read at
        MaterialAsset m_material;
        std::string m_materialError;
        bool m_assetGestureOpen = false;
        // The texture picture drawn last: ImGui's renderer keeps a binding (and so the texture) for
        // every texture it ever drew, so the previous one's is dropped when another is shown.
        nvrhi::ITexture* m_previewShown = nullptr;
        Guid m_prefabViewGuid;                      // the prefab shown, as last read
        uint64_t m_prefabViewRead = 0;
        std::optional<PrefabFileData> m_prefabView;

        // EditorExplorer.cpp: the project's Assets folder.
        void DrawExplorer();
        // An asset dropped on the Hierarchy, or on the Scene panel at `sceneUv` (0..1 from its top
        // left). Prefabs are placed; anything else is refused with a message saying why.
        void DropAsset(const std::string& path, const std::optional<donut::math::float2>& sceneUv = std::nullopt);
        // Places one instance of a prefab and selects it (one undo step).
        void PlacePrefab(const Guid& prefab, const donut::math::float3& position);
        Guid m_placePrefab;                 // a prefab dropped in the Scene, waiting for the pick that says where
        // A material dropped on an instance in the Scene: overrides the slot of the part under the cursor.
        void AssignDroppedMaterial(const Guid& material, flecs::entity instance, const std::string& slot);
        Guid m_dropMaterial;                // waiting for the pick that says which instance and part
        bool m_dropUpright = false;         // (a decal's material dropped with Shift held: placed with no random turn)
        void SelectFromList(const std::string& id, bool toggle, bool range);

        Viewer& m_viewer;
        bool m_showStats;
        bool m_developerMenus = false;   // View > Debug and RayDenoiser's Development checks (--developer-menus)

        ConsoleLog& m_console;
        std::shared_ptr<donut::app::RegisteredFont> m_font;
        std::shared_ptr<donut::app::RegisteredFont> m_boldFont;   // component headers, names
        float m_scale = 1.f;
        float m_graphicsSettingsWidth = 0.f;   // (Graphics Settings' width as last drawn: its height always fits its rows)
        std::string m_layoutFile;
        bool m_resetLayout = false;
        bool m_layoutChecked = false;       // the saved layout (or the default) is in place
    public:
        // Saved in the layout file (UserSettings/EditorLayout.ini), per project and person.
        struct Prefs
        {
            int layoutVersion = 0;          // the default-layout version the saved layout was made from
            bool groupByPrefab = false;     // the Hierarchy grouped by prefab (off by default: 2026-10-11)
            bool sceneStats = false;        // the Stats over the Scene view (its toolbar's Stats button: 2026-10-20)
            bool agents = false;            // the MCP server for this project (Help > Connect an Agent; off by default: 2026-10-20)
            int agentPort = McpHttp::kDefaultPort;
            bool agentsLookOnly = false;    // agents may read but not change anything (agents A4)
            // Edit > Graphics Settings (View > Quality until 2026-11-01; 2026-10-18;
            // docs/plans/performance.md): this machine's speed
            // against quality, not the scene's look.
            int bounces = 3;                // 0 to 4 (0: direct light only)
            // QualityResolution: Native, Quality, Balanced, Performance. Balanced by default (the author,
            // 2026-10-20: Native was too slow to play on his desktop).
            int resolution = 2;
            // Resolution Scale, 50 to 100 percent of the Scene view (2026-11-09).
            int resolutionScale = 100;
            // How often the volumetric clouds' picture of the sky is redrawn: 1 every second (default),
            // 2 every two seconds (half its cost; 2026-10-24).
            int cloudRedraw = 2;   // (Every Two Seconds by default since 2026-11-10: the author)
            // The game's Fog Quality (0 Low to 3 Ultra) here: every Fog set to Global follows it
            // (2026-10-31). High by default.
            int fogQuality = 2;
            int lightPicking = 8;   // the game's Light Picking (2 to 32)
            int textureQuality = 0;
            bool muted = false;   // the Scene panel's Mute (sound)
            bool graphicsSettings = false;  // Edit > Graphics Settings open (it may be docked: 2026-11-01)
            bool importJustCopy = false;    // files dropped from Windows copied in without asking (the Import popup's tick)
            bool showMissingSources = true; // View > Show Missing Sources: the Explorer's amber dots (2026-11-21)
        };
    private:
        Prefs m_prefs;
        bool m_sceneMaximized = false;      // the Scene panel fills the window (double-click its tab)
        int m_focusExplorer = 0;            // frames left to bring the Explorer's tab to the front (and focus it)
        bool m_explorerToFront = false;     // its tab to the front without taking keyboard focus (a ping)
        // The Inspector's asset field clicked last (Unity's selected object field): Delete or
        // Backspace sets it to None. Named by the active instance, component type and field.
        std::string m_selectedAssetField;
        bool m_uiBuilt = false;             // buildUI already ran this frame
        bool m_focused = true;

        // Mouse cursor: the shape shown, and the lock that lets drags run past the screen's edge.
        int m_cursorShape = -1;
        void* m_cursors[16] = {};           // GLFWcursor*, one per ImGui cursor shape
        bool m_wantCursorLock = false;      // set by whatever is being dragged this frame
        bool m_cursorLocked = false;
        double m_lockedAtX = 0.0, m_lockedAtY = 0.0;   // where the drag started (the cursor returns there)
        double m_virtualX = 0.0, m_virtualY = 0.0;     // where ImGui thinks the cursor is during a drag

        // The open scene. Null while no scene is open (the asset preview).
        std::unique_ptr<EditorScene> m_scene;
        CommandHistory m_history;
        uint64_t m_sceneGeneration = UINT64_MAX;

        // What waits for the answer to the unsaved-changes prompt.
        enum class Pending { None, Close, OpenScene, LeavePrefab };
        Pending m_pending = Pending::None;
        std::string m_pendingScene;
        bool m_openPrompt = false;          // open the prompt this frame
        bool m_openCodeBroken = false;      // open DrawCodeBrokenPrompt's this frame
        std::string m_meshDropped;          // the mesh DrawMeshDropNotice is about (opened when set)
        std::filesystem::path m_screenshotFile;                     // the last screenshot (its notice)
        std::chrono::steady_clock::time_point m_screenshotTime;     // when it was taken
        std::string m_screenshotError;                              // or why it couldn't be
        char m_addComponentFilter[64] = {};  // Add Component's search (emptied as it opens)
        bool m_closeConfirmed = false;      // saved or "Don't Save": let the window close

        // Gizmos: Unity's tool (Q/W/E/R), handle position (Z: the active instance's pivot, or the
        // selection's centre) and orientation (X: local or global), and Ctrl's snap steps.
        GizmoTool m_tool = GizmoTool::Move;
        bool m_pivotAtCentre = false;
        bool m_localGizmo = true;
        GizmoSnap m_snap;
        bool m_gizmoHovered = false;        // the mouse was over a gizmo handle last frame
        bool m_gizmoDragging = false;
        float m_gizmoMatrix[16] = {};       // the gizmo frame ImGuizmo moves
        donut::math::affine3 m_gizmoStart = donut::math::affine3::identity();
        std::vector<SetPlacementCommand::Change> m_gizmoTargets;   // as the drag began: placement (before), and in the world (after)
        std::vector<donut::math::affine3> m_gizmoParents;          // what each hangs under, in the world
        donut::math::float3 m_centre = { 0.f, 0.f, 0.f };          // SelectionCentre, cached
        uint64_t m_centreSelection = 0;
        uint64_t m_centreRender = 0;

        // Scene panel input.
        enum class Drag { None, Look, Pan, Orbit, Zoom, Click, Box, Paint, Sculpt };
        Drag m_drag = Drag::None;
        ImVec2 m_clickStart = ImVec2(0.f, 0.f);
        bool m_pickToggle = false;   // Ctrl held at the click: add or remove from the selection
        bool m_pickAdd = false;      // Shift held: add to the selection
        bool m_pickPending = false;
        bool m_viewportHovered = false;
        bool m_viewportFocused = false;
        uint64_t m_outlineSelection = 0;     // what the outline was last given
        uint64_t m_outlineStructure = 0;
        uint64_t m_outlineGeneration = UINT64_MAX;
        uint64_t m_outlineVersion = 0;

        // Hierarchy: one entry per instance (rebuilt when instances come or go, or prefabs change),
        // and the rows shown (grouped by prefab, filtered by the search box: editor/HierarchyRows).
        std::vector<HierarchyEntry> m_entries;
        uint64_t m_entriesVersion = 0;      // the document's StructureVersion the entries match
        uint64_t m_entriesWorldVersion = 0; // and the world's (prefab edits can rename groups)
        HierarchyRows m_hierarchy;
        bool m_hierarchyDirty = true;
        std::unordered_set<std::string> m_collapsedGroups;   // prefab GUIDs whose group is closed
        // The tree (step 7): rows whose children are shown (closed by default, as Unity), and the
        // addresses instances hang under (so a part gets an arrow when something hangs on it).
        std::unordered_set<std::string> m_expanded;
        std::unordered_set<std::string> m_hungOn;
        float m_hierarchyRowsBottom = 0.f;  // where the drawn rows end (below: empty space, a drop target)
        std::vector<HierarchyEntry> HierarchyPartEntries(const std::string& address);
        void DrawHierarchyRow(int index, const HierarchyRow& row, const ImGuiIO& io, int scrollTo, std::string& toggleGroup);
        void HierarchyRowDrop(const HierarchyEntry& entry);
        void HierarchyRowMenu(const HierarchyEntry& entry, bool selected);
        // Opens the rows above an address, so it shows (selecting in the Scene).
        void RevealInHierarchy(const std::string& address);
        // Reveals it, scrolls the Hierarchy to it and flashes its row for a moment, as RevealAsset
        // does a file in the Explorer; the selection stays (the Inspector keeps showing the field clicked).
        void PingInHierarchy(const std::string& address);
        std::string m_hierarchyPing;        // flashes for a moment
        double m_hierarchyPingTime = -100.0;
        bool m_hierarchyPingScroll = false; // scroll to it at the next draw
        void CreateEmptyGroup();
        // An Empty with a plain object's components (scene/StarterObjects: Create > Cube, Sphere, Settings).
        void CreatePlainObject(PrefabFileData object, const SceneDocument::Placement& placement = {});
        [[nodiscard]] Guid StandardMaterial() const;   // the project's M_Standard (none: a null GUID)
        // Hierarchy > Create > Point Light, Spot Light, Water, Terrain (2026-10-17): a Group
        // with that component, at the origin (in prefab mode, inside the prefab), selected, named.
        void CreateObject(const std::string& componentType, const std::string& name, const SceneDocument::Placement& placement = {});
        // Animation A4: an Empty under the selected character holding a Socket on `bone` (one undo step).
        void CreateSocket(const std::string& bone);
        // The Static Mesh's Add Socket button (a skinned mesh's: its bones to pick from).
        void DrawAddSocket(const std::vector<std::string>& bones);
        // The Create menu's items (Empty Group and the above), inside an open menu.
        void DrawCreateItems();
        void PlacePrefabUnder(const Guid& prefab, const std::string& parent);
        void MoveInstances(std::vector<std::string> ids, const std::string& parent, const std::string& sibling = "", bool after = false);
        // F2: rename the row in place (Enter keeps, Esc cancels), as the Explorer's rename.
        void StartRenameInstance(const std::string& address);
        std::string m_renamingInstance;
        char m_instanceRename[256] = {};
        bool m_instanceRenameFocus = false;
        // Bounds in the world: an instance with its parts (what clicking and box selection see), or
        // with everything hung under it too (framing a Group).
        [[nodiscard]] std::optional<donut::math::box3> InstanceBounds(flecs::entity entity, bool withHung);
        char m_hierarchyFilter[128] = {};
        std::string m_appliedFilter;
        std::string m_rangeAnchor;          // where Shift+click ranges start (the last plain click)
        std::string m_hierarchyPressed;     // a selected row pressed with several selected: decided on release
        void RebuildHierarchyEntries();
        // Delete key, Edit > Delete, right-click > Delete: the selected instances (one undo step).
        void DeleteSelection();
        // Ctrl+D (Hierarchy or Scene), Edit > Duplicate: copies of the selection, selected.
        void DuplicateSelection();
        // Alt+Shift+A (Unity's Toggle Active State): switches the selection off, or on if the active
        // instance is off.
        void ToggleActive();
        // Ctrl+C / Ctrl+V on instances (Hierarchy or Scene): what is copied is kept as it was
        // then, and pasted as new instances, selected (one undo step).
        void CopySelection();
        void PasteInstances();
        std::vector<SceneDocument::Snapshot> m_instanceClipboard;
        // Ctrl+C / Ctrl+V on assets (Explorer): pasted into the selected folder (or the selected
        // file's folder).
        std::vector<std::string> m_assetClipboard;
        void PasteAssets();
        // Ctrl+A: every instance (in the Hierarchy, every one the search matches).
        void SelectAll(bool matchingSearch);
        // Up and Down in the Hierarchy: the next or previous row's instance; with Shift, a range.
        void StepHierarchySelection(int step, bool extend);
        bool m_scrollHierarchyToActive = false;

        // Inspector: one undo step per drag of a field; the asset picker's search text.
        uint64_t m_gesture = 0;
        bool m_valueGestureOpen = false;    // a value component's field is being dragged (one undo step)
        // What the selection shows (components shared by all, mixed values), and the key it was
        // worked out for: selection, document structure, world structure, look versions.
        SelectionView m_inspected;
        size_t m_inspectedPrefabs = 0;
        int m_inspectedActive = 2;          // the selection's active checkbox: 0 all off, 1 mixed, 2 all on
        uint64_t m_inspectedKey[5] = {};
        // The Transform shown for the selection, and its key: selection, world render, document structure.
        PlacementSummary m_placementSummary;
        uint64_t m_placementKey[3] = {};
        bool m_placementSummaryFresh = false;   // worked out in full when no drag was going on
        char m_pickerFilter[128] = {};
        // Animation A6b: a clip's events as edited in the Inspector (written when an edit ends), and the
        // clip whose timeline was scrubbed and where.
        MetaEvents m_eventsDraft;
        Guid m_eventsDraftFor;
        bool m_eventsEditing = false;
        std::string m_scrubClip;
        float m_scrubTime = 0.f;

        AssetNode m_assetTree;
        uint64_t m_assetTreeVersion = 0;
        std::string m_explorerSelected;                 // the active asset (the last one clicked)
        std::vector<std::string> m_explorerSelection;   // every selected asset, the active one included
        std::string m_explorerAnchor;                   // where Shift+click and Shift+arrow ranges start
        std::vector<std::string> m_explorerRows;        // the rows shown last frame, top to bottom
        std::vector<std::string> m_explorerRowsBuilding;
        int m_explorerShadeRow = 0;   // (alternating row shades: the row being drawn)
        std::string m_explorerScrollTo;                 // scroll this row into view (arrow keys)
        void SelectAsset(const std::string& path);      // just this one
        // A left click on the row just drawn, counted when released without dragging (Unity's way).
        [[nodiscard]] bool RowClickReleased(const std::string& path, bool canPress);
        std::string m_explorerPressed;                  // the row the left button went down on
        void ClickAsset(const std::string& path, bool toggle, bool range);
        [[nodiscard]] bool IsAssetSelected(const std::string& path) const;
        // What a menu command on `path` acts on: the whole selection if `path` is part of it.
        [[nodiscard]] std::vector<std::string> AssetsToActOn(const std::string& path) const;
        void StepExplorerSelection(int step, bool extend);
        // Dragging assets onto a folder row (or "Assets") moves them there (with their sidecars).
        void FolderDropTarget(const std::string& folder);
        // Hierarchy rows dropped on the Explorer: a prefab from each (with what's inside it) in
        // `folder`, and the instance replaced by an instance of it (Unity's way of making prefabs).
        // `kind`: what an instance of a prefab becomes (Ask: Unity's "Original or Variant?" first;
        // a Group always makes an original). `byAgent`: the undo step named for an agent. Returns the
        // new prefabs' paths (none when it asks first, or couldn't: the Console says why).
        enum class NewPrefabKind { Ask, Original, Variant };
        std::vector<std::string> CreatePrefabsFromInstances(const std::vector<std::string>& ids, const std::string& folder,
            NewPrefabKind kind = NewPrefabKind::Ask, bool byAgent = false);
        void DrawPrefabKindPrompt();
        std::vector<std::string> m_prefabKindIds;   // waiting for the answer
        std::string m_prefabKindFolder;
        bool m_openPrefabKindPrompt = false;
        void MoveAssets(const std::vector<std::string>& paths, const std::string& folder);
        // Create > Folder (right-click): "New Folder" in `parent`, ready to rename.
        void CreateFolderIn(const std::string& parent);
        // Create > Scene: a "New Scene" (Atmosphere, Post Processing, Sun) in `parent`, ready to rename (not opened).
        void CreateSceneIn(const std::string& parent);
        void CreatePrefabIn(const std::string& parent);
        void CreateMaterialIn(const std::string& parent);
        void CreateThemeIn(const std::string& parent);
        void CreateShaderIn(const std::string& parent);
        void DrawEngineShaders();
        // Explorer rows outside Assets, selected and inspected by these keys: an engine shader (its
        // include) and a file under Code (its full path). The Inspector shows them read-only.
        static constexpr const char* kEngineShaderSelection = "engine-shader:";
        bool DrawOutsideAssetInspector();
        // The Inspector's last section, greyed, for an asset (or an instance's prefab): where it came
        // from (its Source.json, docs/assets.md), its license, and the pack's license file to open.
        void DrawLicenseSection(const std::string& assetPath);
        struct LicenseLookup
        {
            std::string path;                 // the asset (or folder) it's for
            bool found = false;               // a file's own source; a folder's, when all its files share one
            AssetSource source;
            bool isFolder = false;
            FolderSources folderSources;      // a folder's: its files' sources counted
            std::filesystem::path licenseFile;   // a license file in its folder or one above (a pack's)
            std::string from;                 // the folder "From" links to (Assets-relative)
            double at = 0.0;                  // when it was read (a file's read again after a few seconds)
        };
        LicenseLookup m_licenseLookup;
        // The Explorer's missing-source dots (2026-11-21): for each folder, how many files under it
        // that should have a source have none; counted again every second from the asset database.
        std::unordered_map<std::string, int> m_missingSources;
        double m_missingSourcesAt = -10.0;
        void CountMissingSources();
        // The amber dot (and count, for a folder) at the row's right; `right` where the row's text ends.
        float DrawMissingSourceDot(const std::string& path, bool folder, float right);
        // The Source page's fields (EditorImport.cpp): the Import Assistant's, and Edit Source's. `packFolder`:
        // say which folder the pack goes to (the Assistant only).
        void DrawSourceFields(AssetSource& source, bool packFolder);
        // Edit Source (an asset's License section): one file's source, or every file's under a folder,
        // changed after the import or recorded where there's none (2026-11-20). In each file's sidecar.
        std::string m_editSourceTarget;       // Assets-relative ("" the Assets folder itself)
        bool m_editSourceFolder = false;
        std::vector<std::filesystem::path> m_editSourceFiles;   // the files it's written to (a folder's: all of them)
        size_t m_editSourceMissing = 0, m_editSourceOther = 0;  // of those, how many have none, a different one
        bool m_editSourceOnlyMissing = false;                    // write only the files with none
        bool m_editSourceJustAdded = false;                      // the files just dropped in (Edit First)
        AssetSource m_editSource;
        void OpenEditSource(const std::string& target, bool folder, const AssetSource& start);
        // For the given files (just dropped in): `target` the folder they went into.
        void OpenEditSourceFiles(const std::string& target, std::vector<std::filesystem::path> files, const AssetSource& start);
        bool m_editSourceOpen = false;
        void DrawEditSourcePrompt();
        bool m_explorerTreeDirty = false;   // rebuild the tree now (folders changed)
        // Assets the editor just changed itself: the asset database takes them at the end of the
        // frame, without waiting for them to settle (Viewer::RefreshAssetsNow).
        std::vector<std::string> m_touchedAssets;
        // Files dropped on the window from Windows Explorer (GLFW's drop callback), copied into
        // the Explorer's folder under the mouse at the next frame.
        std::vector<std::filesystem::path> m_droppedFiles;

        // The Import Assistant (EditorImport.cpp, docs/plans/asset-import.md).
        std::vector<std::filesystem::path> m_importDropped;   // files dropped from Windows, waiting on the popup
        std::string m_importDropFolder;                       // where they were dropped
        bool m_importPromptOpen = false;
        std::unique_ptr<ImportSession> m_import;              // the Assistant's window, while open
        std::vector<std::string> m_importNotice;              // art copied in from outside, with no source
        std::string m_importNoticeFolder;
        void DrawImportPrompt();
        void DrawImportAssistant();
        void DrawImportNotice();       // at the top of the Explorer
        void DrawImportMenuItems();    // File > Import Assets...
        // Opens the Assistant on a folder of Assets (its files worked on in place).
        void OpenImportAssistant(const std::string& folder);
        // Copies dropped files into a new folder under Packages, then opens the Assistant on it.
        void ImportDroppedFiles(const std::vector<std::filesystem::path>& files, const std::string& name);
        // Copies dropped files into `folder` as they are (Just Copy, or Add to a folder with a source).
        // The copies' Assets-relative paths (a dropped folder's, the folder).
        static bool HoldsCode(const std::vector<std::filesystem::path>& files);   // a .cpp among them or in their folders
        std::vector<std::string> CopyDroppedFiles(const std::vector<std::filesystem::path>& files, const std::string& folder);
        // Drafts and the showroom (EditorImport.cpp): made after the Source page, looked at until Finish
        // or Cancel.
        void MakeImportDrafts();
        void OpenImportShowroom(ImportSession::DraftsDone done);
        void OpenImportPreviewScene();
        [[nodiscard]] bool ImportDraftToCheck(const Draft& draft) const;
        [[nodiscard]] std::string ImportDraftName(const Draft& draft) const;
        bool IsImportDraftLine(const std::string& id) const;   // a draft's instance (or part) in the import's preview
        void DrawImportDraftDetails(const Draft& draft);
        void FollowShowroomSelection();
        void SetImportPivot(size_t prefab, bool bottomCentre);
        void LeaveShowroom();
        static void MakeImportTidy(ImportSession& s);
        void FinishImportNow();
        void CancelImportNow();
        void EndImport(const ImportResult& result, bool finished);
        // Starts the Assistant: on a worker, an optional copy into Packages (returns the pack's folder),
        // then reading the pack.
        using ImportCopy = std::function<std::string(const std::filesystem::path& assets, std::vector<std::string>& problems)>;
        void StartImport(const std::string& folder, const std::string& name, ImportCopy copy);
        void DrawImportSourcePage();
        void DrawImportTidyPage();
        void DrawImportTexturesPage();
        // Split objects in the Assistant (the Prefabs page): the scan's meshes with the choices applied,
        // the prefab list from guesses, and a file split or joined (its prefab drafts made again).
        [[nodiscard]] std::vector<MeshFacts> ImportMeshes() const;
        void SetImportPrefabs(const std::vector<PrefabGuess>& guesses);
        void SplitImportMesh(const std::string& file, ImportSession::FileAs as);
        void SyncImportObjects();
        void FinishImportRedraft();
        void BakeShowroomEdits(bool force = false);   // one copy: a preview edit to a draft's instance goes into its prefab
        void RememberShowroomInstances();
        void NoteDraftEdited(const Guid& prefab);   // a draft prefab written by hand (prefab mode)
        void ReopenShowroom();   // the preview written again: opened again, its own edits not asked about   // a preview edit to a draft's instance, into the draft prefab
        // Explorer > Resize Files...: textures made smaller in place (ImportMake.h ResizeTextureFiles), on a worker.
        std::vector<std::string> m_resizeTextures;
        bool m_resizeOpen = false;
        int m_resizeSize = 2048;
        bool m_resizeConvert = false;   // the same prompt for Explorer > Convert to PNG...
        std::future<std::vector<std::string>> m_resizing;
        void DrawResizeFilesPrompt();
        // The plan from the session's guesses (the names with their prefixes), kept in the session.
        void PlanImportDrafts();
        // Imports left half way (ImportState.h): looked for once a project opens, offered in the Explorer.
        std::future<std::vector<std::string>> m_leftImportsFinding;
        std::filesystem::path m_leftImportsFor;   // the project they were looked for in
        std::vector<std::string> m_leftImports;
        void DrawLeftImportsNotice();
        void ResumeImport(const std::string& folder);
        void CancelLeftImport(const std::string& folder);
        void ResumeImportDrafts();      // once the pack is read again: the drafts taken up, no new ones
        [[nodiscard]] ImportState ImportStateNow() const;
        void SaveImportState();         // written when it changed (checked twice a second)
        std::string m_explorerHoverFolder;  // the folder under the mouse this frame ("" = Assets)
        static void DropCallback(struct GLFWwindow* window, int count, const char** paths);
        static Editor* s_dropEditor;
        char m_explorerFilter[128] = {};
        Icon m_explorerKind = Icon::None;   // the search's type menu (Icon::None: All Types)
        // A component's values copied (its header's Copy Values), for Paste Values on another of its type.
        struct ComponentClipboard
        {
            std::string type, label;
            std::map<std::string, Json::Value> fields;
        };
        std::optional<ComponentClipboard> m_componentClipboard;
        // One field's value copied (a field's right-click Copy Value, or a Transform row's), for Paste Value
        // on a field it fits (FieldValuesInterchange); a Transform's whole placement (its header's Copy Values).
        struct FieldClipboard
        {
            FieldKind kind = FieldKind::Number;
            std::string name;
            Json::Value value;
        };
        std::optional<FieldClipboard> m_fieldClipboard;
        std::optional<SceneDocument::Placement> m_placementClipboard;
        // Copy Value and Paste Value in a field's right-click menu; `set` gives the field the pasted value.
        void FieldClipboardMenu(const FieldView& field, const std::function<void(const Json::Value&)>& set);
        void PasteComponentValues(const ComponentView& component);
        // A prefab instance in the scene (EditorPrefabTools.cpp, 2026-11-18): its changes made the
        // prefab's (Apply), dropped (Revert All), or the instance turned into plain objects (Unpack).
        void ApplyPrefabOverrides(const std::string& id);
        void RevertPrefabOverrides(const std::string& id);
        void UnpackPrefab(const std::string& id);
        flecs::entity ProjectPrefabInstance(const std::string& id, const char* what);
        bool WritePrefabAsset(const Guid& prefab, const PrefabFileData& data);
        void DrawAssetNode(const AssetNode& node, int depth);
        void AssetContextMenu(const std::string& path, bool folder);
        // Shows an asset in the Explorer: opens its folders, scrolls to it, selects it and flashes
        // it (Unity's "ping"), e.g. when its field is clicked in the Inspector.
        void RevealAsset(const std::string& path);
        // Delete (right-click or the Delete key) asks first; several at once in one prompt.
        // `byAgent`: an agent asked (delete_assets): the prompt says so, and Enter doesn't delete.
        void RequestDeleteAssets(const std::vector<std::string>& paths, bool byAgent = false);
        // Rename (F2) edits the name in place in the tree; Duplicate (Ctrl+D) copies next to it.
        void StartRename(const std::string& path);
        void DrawRenameField(const AssetNode& node);
        // Whether a mesh file holds animations (its sidecar's clips), for its icon; read once a version.
        bool MeshIsAnimated(const AssetRecord& record);
        std::unordered_map<Guid, std::pair<uint64_t, bool>> m_meshAnimated;
        void DuplicateAssets(const std::vector<std::string>& paths);
        std::string m_renamingPath;
        char m_renameBuffer[256] = {};
        bool m_renameFocus = false;
        void DrawDeletePrompt();
        std::string m_explorerReveal;       // open the folders down to this asset and scroll to it
        std::string m_pingPath;             // flashes for a moment
        double m_pingTime = -100.0;
        std::vector<std::string> m_deletePaths;   // waiting for the delete confirmation
        bool m_openDeletePrompt = false;
        bool m_deleteByAgent = false;

        // Console filters.
        bool m_showInfo = true;
        bool m_showWarnings = true;
        bool m_showErrors = true;
        char m_consoleFilter[128] = {};
        uint64_t m_consoleSeen = 0;
    };
}
