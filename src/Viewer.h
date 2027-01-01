// RayEngine - the scene viewer: loads a scene, owns the renderer and the camera, and watches the
// open game project's Assets folder. In a window it renders into the editor's Scene panel
// (editor/Editor), which handles all input; headless, it renders on its own.
// The scene lives in the ECS (SceneWorld); meshes are imported by our own importers (src/assets/)
// and handed to Donut only for its GPU buffers.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <array>
#include <donut/engine/ThreadPool.h>
#include <donut/app/ApplicationBase.h>
#include <donut/engine/BindingCache.h>
#include <donut/engine/DescriptorTableManager.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <future>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "audio/SoundScene.h"
#include "audio/SoundSystem.h"
#include "Options.h"
#include "ProjectContent.h"
#include "scene/CameraPaths.h"
#include "scene/Animation.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneUpload.h"
#include "render/ShaderBuild.h"
#include "play/CodeBuild.h"
#include "play/GameCode.h"
#include "play/GameRuntime.h"
#include "project/AssetDatabase.h"
#include "project/LicenseReport.h"
#include "project/GameGraphics.h"
#include "assets/TextureCompressQueue.h"
#include "audio/Loudness.h"
#include "audio/LoudnessQueue.h"
#include "project/GameScenes.h"
#include "project/Project.h"
#include "render/ComputePasses.h"
#include "render/GpuScene.h"
#include "render/MeshLibrary.h"
#include "editor/EditorCamera.h"
#include "render/PathTracePass.h"
#include "render/ReferencePacing.h"
#include "render/DeformPass.h"
#include "render/LeanPass.h"
#include "render/PostPass.h"
#include "render/BadValueCheck.h"
#include "render/NoiseMeter.h"
#include "render/PickPass.h"
#include "render/SelectionOutlinePass.h"
#include "render/LightingPass.h"
#include "render/OceanPass.h"
#include "render/FoamPass.h"
#include "render/RipplePass.h"
#include "render/ShorePass.h"
#include "render/SwashPass.h"
#include "render/SprayPass.h"
#include "render/ParticlePass.h"
#include "render/UiPass.h"
#include "ui/UiText.h"
#include "ui/UiInteraction.h"
#include "render/ScenePost.h"
#include "render/CausticsPass.h"
#include "render/SceneClouds.h"
#include "render/SceneOcean.h"
#include "render/SceneSky.h"
#include "render/SkyPass.h"
#include "render/DenoiserPlugin.h"
#include "render/RayDenoiserStage.h"
#include "render/Zeroed.h"
#include "scene/SceneWorld.h"
#include "scene/Theme.h"
#include "scene/ComponentReflection.h"
#include "stats/EngineStats.h"
#include "stats/GpuMemory.h"
#include "stats/Profiler.h"

namespace donut::engine
{
    class ShaderFactory;
    class Scene;
    struct LoadedTexture;
    class DescriptorTableManager;
}
namespace donut::vfs { class RootFileSystem; }

namespace ray
{
    struct CaptureFrame;   // (src/capture/CaptureFile.h)
    struct CaptureImage;
    class TerrainEditStore;
    class Viewer : public donut::app::ApplicationBase
    {
    public:
        Viewer(donut::app::DeviceManager* deviceManager, const Options& options);
        ~Viewer() override;

        // Sets up file systems, shaders and the scene. Returns false on failure.
        // `deferLoading`: open the project's assets and scene a step a frame afterwards (the editor's
        // loading screen; Loading(), LoadingText()), rather than now.
        bool Init(bool deferLoading = false);
        // Still opening the project (Init's deferred steps); what it's doing; how far along (0 to 1).
        // (A game also until its own shaders are in: their pipelines are made in the background, the splash
        // shown meanwhile.)
        [[nodiscard]] bool Loading() const { return m_loadTask.valid() || m_loadStep < kLoadSteps || GameShadersPending(); }
        [[nodiscard]] bool GameShadersPending() const { return m_options.player && (m_shaderLoading || m_pendingShaderLoad.has_value()); }
        [[nodiscard]] const std::string& LoadingText() const { return m_loadingShownText; }
        [[nodiscard]] float LoadingProgress() const { return float(m_loadStep) / float(kLoadSteps); }
        // How long the step under way has taken, in seconds (the pipelines' steps can take minutes the
        // first time on a graphics card or driver: the driver compiles them).
        [[nodiscard]] double LoadingStepSeconds() const;
        // The renderers being made on another thread just now: change nothing of the renderer's.
        [[nodiscard]] bool LoadingInBackground() const { return m_loadTask.valid(); }
        [[nodiscard]] bool LoadFailed() const { return m_loadFailed; }

        // Renders one frame into the path tracer's output without presenting (headless mode).
        void RenderOffscreenFrame();

        // Saves the current output image. Must be called with no command list open.
        bool SaveOutput(const std::string& path);
        bool SaveLinearPfm(nvrhi::ITexture* texture, const std::string& path);   // (a .pfm: linear light, floats)
        // The training-data capture (src/capture/Capture.cpp, ViewerCapture.cpp): the last frame's images
        // as a denoiser receives them, with the moment (camera, clock, jitter); a texture's bytes as the
        // GPU holds them; the picture shown, added into a running sum (floats, RGBA); and a moment held
        // (the camera put there, the clock stopped) for a frame's target.
        bool CaptureFrameImages(CaptureFrame& frame);
        bool ReadTextureBytes(nvrhi::ITexture* texture, const std::string& name, CaptureImage& image);
        bool AddOutputTo(std::vector<double>& sum, uint32_t& width, uint32_t& height);
        void HoldMoment(const float eye[3], const float forward[3], double time);
        // The Scene view's picture as it shows now, as a JPEG at most `maxWidth` wide (the MCP
        // server's capture_scene_view: agents A2). Waits for the GPU. False with `error` if there's none.
        bool CaptureSceneView(int maxWidth, std::vector<unsigned char>& jpeg, int& width, int& height, std::string& error);
        // A screenshot of the Scene view as rendered (without the selection outline or the editor's
        // drawings) into `file` (Screenshots.h: a new PNG in the Pictures folder). False with `error`.
        bool SaveScreenshot(const std::filesystem::path& file, std::string& error);

        // ---- Photos (View > Take Photo, ray::Graphics::TakePhoto; 2026-11-20: "a screenshot at max
        // resolution/quality levels") ----
        // Starts one: the graphics settings raised (PhotoGraphics), the game held still (its code, physics and
        // animation wait, as when the player's window loses focus) while the light settles, the picture
        // saved, the settings put back. Its file: a new PNG in the Pictures folder ("RayEngine", or a built
        // game's own name), "<name> Photo <date>.png". False if one is being taken already.
        bool StartPhoto();
        [[nodiscard]] bool TakingPhoto() const { return m_photo.has_value(); }
        // How far it has settled, 0 to 1.
        [[nodiscard]] float PhotoProgress() const;
        // The last photo's result, once (its file, or `error`): for the editor's notice.
        struct PhotoResult
        {
            std::filesystem::path file;
            std::string error;
        };
        std::optional<PhotoResult> TakePhotoResult() { return std::exchange(m_photoResult, std::nullopt); }

        // ---- Filming (View > Camera Path; docs/plans/video.md, ViewerRecording.cpp) ----
        // The Scene view along a path: put there now, with its lens. Asked each frame while the view follows one. False if the view was
        // moved since (then it's the editor's again, where it was moved to, with its own lens).
        bool ShowPathView(const PathView& view);
        // Back to the view as it was before.
        void LeavePathView();
        [[nodiscard]] bool ShowingPathView() const { return m_pathShown.has_value(); }
        // Films a path: one picture after another, each 1/frameRate s of the scene's time after the last however long it takes to
        // make, at the size asked for, with the graphics settings as they are. Playing or not: while playing, the game runs at the film's
        // time too. False with `error`.
        struct RecordingAsk
        {
            std::vector<PathKey> keys;
            bool easeEnds = true;
            uint32_t width = 1920, height = 1080, frameRate = 30;
            bool movie = true;
            uint32_t finalSamples = 0;   // each picture held still for this many of the Reference's samples a pixel; 0: as played
            std::string name;   // the file's, before the date
        };
        bool StartRecording(RecordingAsk ask, std::string& error);
        // Ends it now, keeping what has been filmed.
        void StopRecording();
        [[nodiscard]] bool Recording() const { return m_recording != nullptr; }
        struct RecordingProgress
        {
            uint32_t made = 0, total = 0;
            float secondsLeft = -1.f;   // (-1: not known yet)
            uint32_t samples = 0, samplesWanted = 0;   // Final: this picture's so far (0 wanted: as played, or still settling)
        };
        [[nodiscard]] RecordingProgress RecordingSoFar() const;
        // The last one's result, once: its file (or folder), or `error`; `pictures` how many were made.
        struct RecordingResult
        {
            std::filesystem::path file;
            std::string error;
            uint32_t pictures = 0;
            bool stopped = false;
        };
        std::optional<RecordingResult> TakeRecordingResult() { return std::exchange(m_recordingResult, std::nullopt); }

        // Renderer settings (the editor's View menu and keys).
        void SetRenderMode(RenderMode mode);
        [[nodiscard]] RenderMode GetRenderMode() const { return m_mode; }
        void SetDenoiser(bool on);
        [[nodiscard]] bool Denoiser() const { return m_denoiser; }
        // DLSS Ray Reconstruction as the denoiser (docs/plans/dlss-rr.md).
        [[nodiscard]] bool DlssRRAvailable() const;
        [[nodiscard]] const char* DlssRRStatus() const;
        // The installed denoiser plugin's name for the Denoiser list ("" with none); the calls above are about it.
        [[nodiscard]] const char* DenoiserPluginName() const;
        [[nodiscard]] bool UsingDlssRR() const { return m_settings.dlssRR; }
        void SetDlssRR(bool on);
        // RayDenoiser (docs/plans/raydenoiser-engine.md): the Denoiser list's fourth choice, where it can run.
        [[nodiscard]] bool UsingRayDenoiser() const { return m_settings.rayDenoiser; }
        [[nodiscard]] bool RayDenoiserAvailable() const;
        [[nodiscard]] std::string RayDenoiserStatus() const;
        void SetRayDenoiser(bool on);
        [[nodiscard]] bool RayDenoiserTrustShown() const { return m_settings.rayDenoiserTrust; }
        void ShowRayDenoiserTrust(bool on) { m_settings.rayDenoiserTrust = on; }
        // RayDenoiser's checks (Fable's review, 2026-12-04): 1 no history, 2 no memory, 4 the exposure frozen; and a
        // fixed share of the history kept after the network (0 none).
        [[nodiscard]] uint64_t RayDenoiserTests() const { return m_settings.rayDenoiserTests; }
        [[nodiscard]] float RayDenoiserUpscaleHistory() const { return m_settings.rayDenoiserUpscaleHistory; }
        void SetRayDenoiserUpscaleHistory(float frames) { m_settings.rayDenoiserUpscaleHistory = frames; }
        // Below Native, RayDenoiser's enlarging: 0 its own, 1 AMD FidelityFX Super Resolution 3.1 (2026-12-06).
        [[nodiscard]] float RayDenoiserSharpening() const { return m_settings.rayDenoiserSharpening; }
        void SetRayDenoiserSharpening(float amount) { m_settings.rayDenoiserSharpening = amount; }
        [[nodiscard]] uint32_t RayDenoiserJitterCheck() const { return m_settings.rayDenoiserJitterCheck; }
        void SetRayDenoiserJitterCheck(uint32_t check) { m_settings.rayDenoiserJitterCheck = check; }
        [[nodiscard]] bool RayDenoiserEnlargePicture() const { return m_settings.rayDenoiserEnlargePicture; }
        void SetRayDenoiserEnlargePicture(bool on) { m_settings.rayDenoiserEnlargePicture = on; }
        [[nodiscard]] uint32_t RayDenoiserEnlarger() const { return m_settings.rayDenoiserEnlarger; }
        void SetRayDenoiserEnlarger(uint32_t enlarger) { m_settings.rayDenoiserEnlarger = enlarger; }
        // Whether FSR 3.1 can run here, and what it is or why not.
        [[nodiscard]] bool FsrAvailable() const;
        [[nodiscard]] std::string FsrStatus() const;
        [[nodiscard]] float RayDenoiserAgeCap() const { return m_settings.rayDenoiserAgeCap; }
        void SetRayDenoiserAgeCap(float frames) { m_settings.rayDenoiserAgeCap = frames; }
        [[nodiscard]] float RayDenoiserHold() const { return m_settings.rayDenoiserHold; }
        void SetRayDenoiserTests(uint64_t tests, float hold) { m_settings.rayDenoiserTests = tests; m_settings.rayDenoiserHold = hold; }
        void SetMirrors(bool on);
        // The reference path tracer's ray tracing pipeline version (option B spike), where available.
        void SetRayTracingPipeline(bool on);
        // A measurement (2026-10-30): ReSTIR PT's path passes (new paths, both reuse passes) through a
        // ray tracing pipeline (each surface by its own shader's hit group) instead of compute shaders
        // holding every surface shader. Not remembered.
        void SetPathPipeline(bool on);
        [[nodiscard]] bool PathPipeline() const { return m_settings.ptPipeline; }
        // A measurement (2026-10-30): the camera's pass through a ray tracing pipeline. Not remembered.
        void SetCameraPipeline(bool on);
        // The sometimes-needed passes running now (the compute versions, the reference), and the
        // project's shaders compiled again with them if the last compile left one out (the startup
        // trim: SetCameraPipeline, SetPathPipeline, SetRayTracingPipeline, SetRenderMode).
        [[nodiscard]] ShaderPassChoice WantedPasses() const;
        // The reference path tracer's pipeline, at start and after new shaders (not mid-use).
        bool MakeReference();
        void WantPasses();
        [[nodiscard]] bool CameraPipeline() const { return m_settings.gbufferPipeline; }
        [[nodiscard]] bool RayTracingPipeline() const { return m_settings.rayTracingPipeline; }
        [[nodiscard]] bool RayTracingPipelineAvailable() const { return m_pathTrace && m_pathTrace->RayTracingPipelineAvailable(); }
        [[nodiscard]] bool Mirrors() const { return m_settings.primarySurfaceReplacement; }
        void SetDebugView(DebugView view);
        [[nodiscard]] DebugView GetDebugView() const { return DebugView(m_settings.debugView); }
        // Edit > Graphics Settings (docs/plans/performance.md): how many times light bounces after the surface
        // the camera sees, 0 to 4 (ReSTIR PT and the reference path tracer); 0: direct light only, ReSTIR
        // DI alone (there is no separate "bounce light" switch: 2026-11-25). --bounces wins over it.
        void SetMaxBounces(uint32_t bounces);
        // The real-time renderer the bounces ask for: ReSTIR, or ReSTIR DI alone at 0.
        [[nodiscard]] RenderMode RealtimeMode() const { return m_settings.maxBounces == 0 ? RenderMode::RealTimeDirect : RenderMode::RealTime; }
        [[nodiscard]] uint32_t MaxBounces() const { return m_settings.maxBounces; }
        [[nodiscard]] bool BouncesFromCommandLine() const { return m_options.maxBouncesGiven; }
        // Edit > Graphics Settings > Resolution (DLSS plan R4): render smaller and let DLSS-RR enlarge the image.
        // Only while DLSS-RR denoises the real-time renderer (ResolutionApplies); Native otherwise.
        void SetQualityResolution(QualityResolution mode) { m_resolution = mode; }
        [[nodiscard]] QualityResolution GetQualityResolution() const { return m_resolution; }
        [[nodiscard]] bool ResolutionApplies() const;
        // Edit > Graphics Settings > Resolution Scale (2026-11-09): the picture made at this
        // percentage (50 to 100) of the Scene view's or window's width and height, then stretched to fill
        // it. Any renderer, any denoiser; not --headless (its --width and --height are the picture's).
        void SetResolutionScale(uint32_t percent) { m_resolutionScale = std::clamp(percent, 50u, 100u); }
        [[nodiscard]] uint32_t ResolutionScale() const { return m_resolutionScale; }
        // A test (docs/plans/performance.md): bounce hits plain grey, to time what shading costs.
        void SetPlainBounces(bool on) { m_settings.testPlainBounces = on; }
        // View > Debug > Measurements (K4b-2): a volumetric Clouds shader drawn as the flat stand-in layer
        // instead of the panorama and the depth shadows, to see what they cost.
        void SetNoCloudCover(bool on) { m_noCloudCover = on; }
        // View > Debug > Ocean Detail (2026-11-10: the Ocean's rings' Deform and refit about
        // 1 ms): its outer rings' squares, OCEAN_DETAIL_HIGH (every ring 80 a tile), MEDIUM or LOW
        // (water/OceanSpectrum.h, OceanRingQuads). The scene is made again when it changes.
        void SetOceanDetail(uint32_t detail);
        [[nodiscard]] uint32_t OceanDetail() const { return m_oceanDetail; }
        // Caustics from half the rays (CausticsPass::SetHalfRays; on by default; View > Debug > Measurements > Caustics With Every Ray).
        void SetCausticsHalfRays(bool on);
        [[nodiscard]] bool CausticsHalfRays() const;
        void SetCloudRedrawHalfRate(bool on) { if (m_sky) m_sky->SetPanoramaHalfRate(on); }
        [[nodiscard]] bool CloudRedrawHalfRate() const { return m_sky && m_sky->PanoramaHalfRate(); }
        void SetCloudLightEveryStep(bool on) { if (m_sky) m_sky->SetPanoramaLightEveryStep(on); }
        [[nodiscard]] bool CloudLightEveryStep() const { return m_sky && m_sky->PanoramaLightEveryStep(); }
        void SetCloudRedrawDots(bool on) { if (m_sky) m_sky->SetPanoramaNoFill(on); }
        [[nodiscard]] bool CloudRedrawDots() const { return m_sky && m_sky->PanoramaNoFill(); }
        void SetCloudCoarseNear(bool on) { if (m_sky) m_sky->SetPanoramaCoarseNear(on); }
        [[nodiscard]] bool CloudCoarseNear() const { return m_sky && m_sky->PanoramaCoarseNear(); }
        [[nodiscard]] bool NoCloudCover() const { return m_noCloudCover; }
        // View > Debug > Find Bad Pixels: the Console names the first texture of a frame holding values a
        // picture never should (BadValueCheck), and where.
        void SetFindBadPixels(bool on) { m_findBadPixels = on; m_badPixelsReported.clear(); m_badPixelsReportedAt = {}; }
        [[nodiscard]] bool FindBadPixels() const { return m_findBadPixels; }
        // View > Debug > Noise Meter (its window open): the real-time renderer's signal to noise, live. Null when its shaders didn't load.
        void SetNoiseMeter(bool on);
        [[nodiscard]] NoiseMeter* NoiseLight() const { return m_noiseMeterOn ? m_noiseLight.get() : nullptr; }   // the raw diffuse light
        [[nodiscard]] NoiseMeter* NoiseIn() const { return m_noiseMeterOn ? m_noiseIn.get() : nullptr; }     // the picture the denoiser is handed
        [[nodiscard]] NoiseMeter* NoiseOut() const { return m_noiseMeterOn ? m_noiseOut.get() : nullptr; }   // and the one it gives back
        [[nodiscard]] bool ShowsReference() const { return m_mode == RenderMode::Reference; }
        void SetNoPathStopping(bool on) { m_settings.testNoPathStopping = on; }
        [[nodiscard]] bool NoPathStopping() const { return m_settings.testNoPathStopping; }
        void SetSolidCutoutBounces(bool on) { m_settings.testSolidCutoutBounces = on; }
        [[nodiscard]] bool SolidCutoutBounces() const { return m_settings.testSolidCutoutBounces; }
        // A test (performance P4): ReSTIR PT's bounces ask Cutout materials at leaf edges instead of
        // settling them from the micromaps.
        void SetExactCutoutBounces(bool on) { m_settings.testExactCutoutBounces = on; }
        [[nodiscard]] bool ExactCutoutBounces() const { return m_settings.testExactCutoutBounces; }
        [[nodiscard]] bool PlainBounces() const { return m_settings.testPlainBounces; }
        // Tests (water R7): the camera's pass looking at water, one part at a time left out or simplified.
        [[nodiscard]] PathTraceSettings& TestSettings() { return m_settings; }
        // A test (performance P4): Cutout surfaces traced without opacity micromaps (every hit asks the
        // material, as before them), to compare; the meshes are uploaded again.
        void SetMicromapsOff(bool off);
        [[nodiscard]] bool MicromapsOff() const { return m_micromapsOff; }
        // A measurement (animation A2): every character holds the pose it has (no skinning on the GPU),
        // to compare the Stats panel's Skinning rows with it on and off. Not remembered.
        void SetFreezeCharacters(bool on) { m_freezeCharacters = on; }
        [[nodiscard]] bool FreezeCharacters() const { return m_freezeCharacters; }
        // A measurement (2026-10-30): swaying meshes held still in the pose they have (the Deform
        // functions' time held), to tell what moving leaves cost from what their swayed shape costs.
        // Water's waves go on. Not remembered.
        // The measurement switch View > Debug > Measurements > Rebuild the TLAS Every Frame (GpuScene::SetTlasRefit).
        void SetTlasRebuildEveryFrame(bool on) { m_tlasRebuildEveryFrame = on; }
        [[nodiscard]] bool TlasRebuildEveryFrame() const { return m_tlasRebuildEveryFrame; }
        // View > Debug > Measurements > TLAS Built for Tracing: the TLAS built for tracing, not for
        // building quickly (GpuScene::SetTlasFastBuild). Not remembered.
        void SetTlasForTracing(bool on) { m_tlasForTracing = on; }
        [[nodiscard]] bool TlasForTracing() const { return m_tlasForTracing; }
        void SetFreezeWind(bool on);
        [[nodiscard]] bool FreezeWind() const { return m_freezeWind; }
        void SetDeformInTurn(bool on);
        [[nodiscard]] bool DeformInTurn() const { return m_deformInTurn; }
        // The measurement switch View > Debug > Measurements > Sway Everywhere: the Wind's Sway
        // Distance ignored (everything leans, at any distance). Not remembered.
        void SetSwayEverywhere(bool on) { m_swayEverywhere = on; }
        // View > Debug > Measurements > Stream Grass in Steps: while the camera travels, grass and
        // trees come and go four times a second, not every frame (GrassStreamsNow). Not remembered.
        void SetGrassInSteps(bool on) { m_grassInSteps = on; }
        [[nodiscard]] bool GrassInSteps() const { return m_grassInSteps; }
        [[nodiscard]] bool SwayEverywhere() const { return m_swayEverywhere; }
        // A measurement (particles P1): no particles simulated or drawn, to compare the frame with and
        // without them (besides their Stats rows). Not remembered.
        void SetParticlesOff(bool off) { m_particlesOff = off; }
        [[nodiscard]] bool ParticlesOff() const { return m_particlesOff; }
        // The measurement View > Debug > Measurements > Particles Not in Mirrors (P6): sharp particles
        // only drawn on screen, none for mirror rays.
        void SetParticleMirrorsOff(bool off) { m_particleMirrorsOff = off; }
        [[nodiscard]] bool ParticleMirrorsOff() const { return m_particleMirrorsOff; }
        void SetSolidParticlesOff(bool off) { m_solidParticlesOff = off; }
        [[nodiscard]] bool SolidParticlesOff() const { return m_solidParticlesOff; }

        // Animation A2: every clip the project's mesh files have (the Animator's Clip picker), worked
        // out again when the project's files change; and a clip's name for its field ("" if no file
        // lists it).
        const std::vector<ProjectContent::ClipChoice>& ClipChoices();
        std::string ClipLabel(const Guid& clip);
        // The clip's file (for showing it in the Explorer), or "".
        std::string ClipFile(const Guid& clip);
        // Animation A3: whether a mesh is skinned (a Static Mesh's Animated is shown for one), among the
        // meshes drawn (one not drawn, with no Materials, shows no Animated).
        bool MeshSkinned(const Guid& mesh);
        // Animation A4: the bones a Socket on `socket` can follow (its skeleton's, SocketMesh), and a
        // drawn skinned mesh's bones (Add Socket); empty if none.
        std::vector<std::string> SocketBones(flecs::entity socket);
        std::vector<std::string> MeshBones(const Guid& mesh);
        // A mesh file's clips (name, GUID), importing it if need be (a file dropped on a Clip field).
        std::vector<std::pair<std::string, Guid>> ClipsIn(const Guid& mesh);

        // The editor's Scene panel: the size to render at (in pixels), and the texture it shows. The
        // texture only grows, so dragging a panel edge doesn't reallocate it every frame: show the
        // part ViewportUv() gives (0,0 to that corner).
        // (While filming, the film's size stays: the panel shows it smaller.)
        void SetViewportSize(const donut::math::uint2& size) { if (!m_recording) m_viewportSize = size; }
        [[nodiscard]] donut::math::uint2 ViewportSize() const { return m_viewportSize; }
        [[nodiscard]] nvrhi::ITexture* ViewportTexture() const { return m_viewportTexture; }
        [[nodiscard]] donut::math::float2 ViewportUv() const;

        [[nodiscard]] EditorCamera& Camera() { return m_camera; }
        // The editor's isometric view (no perspective, the Scene view's 5 key): a very narrow lens from
        // far back, so parallel lines stay parallel while picking, gizmos and the renderers work as
        // ever. Grass, the sea and the like stay detailed as if the camera were at its usual distance;
        // depth of field and heat haze are left out (they'd read the camera as far away). Not while playing.
        void SetIsometric(bool on);
        [[nodiscard]] bool Isometric() const { return m_isometric; }
        // Looking through a Camera in the scene (2026-11-03: "puts the existing scene camera
        // exactly at the location of a camera in the hierarchy, and maybe overrides the scene camera's
        // FOV ... moving the scene camera would revert"): the Scene view's camera follows `camera`'s
        // place and takes its Field of View (and later Camera settings) while it stays there; moving the
        // view yourself (any of the Scene view's controls) leaves it, the view's own Field of View back.
        // False if `camera` has no Camera. Not while playing (the game looks through its own).
        bool LookThroughCamera(flecs::entity_t camera);
        void LeaveCameraView();
        // The Camera looked through (0: the Scene view's own camera).
        [[nodiscard]] flecs::entity_t CameraView() const { return m_cameraView; }

        // Picking: which instance is under a point of the Scene panel (uv 0..1 from the top left).
        // The answer comes a frame or two later from TakePick.
        struct PickHit
        {
            bool hit = false;           // anything at all (an instance, or the stage)
            flecs::entity instance;     // the placed instance, if that's what was hit
            donut::math::float3 origin = { 0.f, 0.f, 0.f };     // the ray traced (the camera's, through the point)
            donut::math::float3 direction = { 0.f, 0.f, -1.f };
            float distance = 0.f;       // along the ray to what was hit
            std::string slot;           // the material slot of the part of the instance's mesh that was hit
            donut::math::float3 normal = { 0.f, 1.f, 0.f };   // of the surface hit, in the world, facing the ray
        };
        void RequestPick(const donut::math::float2& uv) { m_pickRequest = uv; }
        [[nodiscard]] std::optional<PickHit> TakePick();

        // Placing on surfaces (step 8c): rays through points of the Scene panel (uv 0..1 from its
        // top left; at most 256), passing through the entities in `ignore` (list an instance's parts
        // too: they are what draws). The answer comes a frame or two later from TakeSurfaceHits,
        // one hit per point, tagged with `id`. A newer request replaces one not traced yet; one is
        // traced only once the previous one is answered.
        struct SurfaceQuery
        {
            uint64_t id = 0;
            std::vector<donut::math::float2> points;
            std::vector<flecs::entity_t> ignore;
        };
        void RequestSurfaceHits(SurfaceQuery query) { m_surfaceRequest = std::move(query); }
        struct SurfaceAnswer
        {
            uint64_t id = 0;
            std::vector<PickHit> hits;
        };
        [[nodiscard]] std::optional<SurfaceAnswer> TakeSurfaceHits();
        // The camera's ray through a point of the Scene panel, as picking traces it.
        void ViewportRay(const donut::math::float2& uv, donut::math::float3& origin, donut::math::float3& direction) const;
        // The tiles a drawn Terrain shows (terrain T2: what the sculpt brush follows and reads), or
        // null for one not drawn.
        [[nodiscard]] const TerrainTileSet* TerrainTilesOf(flecs::entity_t terrain) const;
        // T6c: a Terrain's tree type as placed now (its rules), by the type's id; null if it has none
        // with that id yet (not uploaded, or its trees not made yet).
        [[nodiscard]] const GrassKind* TerrainTreeKind(flecs::entity_t terrain, const std::string& id) const;

        // What the Scene panel outlines (selected entities); `version` changes when the selection
        // does, so the GPU mask is rebuilt only then. `thickness` in pixels.
        void SetOutlined(const std::vector<flecs::entity_t>& entities, uint64_t version, uint32_t thickness);
        void SetOutlineEnabled(bool on) { m_outlineEnabled = on; }
        // The dense mesh colliders the Scene panel outlines in green dashes (EditorColliders; set each frame).
        void SetColliderOutlined(const std::vector<flecs::entity_t>& entities);
        [[nodiscard]] bool OutlineEnabled() const { return m_outlineEnabled; }

        // The open scene, for the editor. Document() is null while no scene is open (no
        // project, or its scene file can't be read). SceneGeneration changes when the scene is loaded again from scratch.
        [[nodiscard]] SceneWorld& World() { return m_world; }
        [[nodiscard]] SceneDocument* Document() { return m_sceneLoaded ? m_document.get() : nullptr; }
        [[nodiscard]] uint64_t SceneGeneration() const { return m_sceneGeneration; }
        [[nodiscard]] const std::string& OpenScenePath() const { return m_openScene; }
        // A scene asked for and not opened yet: the editor shows "Opening ..." over the Scene view for a
        // frame before the load (which holds the editor until it's done) begins.
        [[nodiscard]] bool SceneOpening() const { return m_switchingScene && m_refresh == Refresh::Everything; }
        // What the opening is on ("Reading its textures and meshes: 40 of 212"), "" in its first frame.
        [[nodiscard]] std::string SceneOpeningStep() const;
        // An entity's box in the world (from its render mesh), if it draws anything.
        [[nodiscard]] std::optional<donut::math::box3> WorldBounds(flecs::entity entity) const;
        [[nodiscard]] const donut::math::box3& ContentBounds() const { return m_contentBounds; }
        [[nodiscard]] std::shared_ptr<donut::vfs::RootFileSystem> RootFs() const { return m_rootFs; }
        // An asset's path inside Assets/ ("" if the project has no asset with that GUID).
        [[nodiscard]] std::string AssetPath(const Guid& guid) const;
        // The open project's folder (empty without a project), e.g. for the editor's layout file.
        [[nodiscard]] std::filesystem::path ProjectFolder() const;
        // The project's code (gameplay G2, play/): its .cpp and .h files in Assets, built when the project opens and
        // the library loaded before the prefabs are read (so its components are known). Saving a
        // file of it builds it again and swaps the new library in (G4; a build with errors
        // leaves the old code running). The build's output goes to the Console.
        [[nodiscard]] bool HasCode() const;
        [[nodiscard]] bool CodeLoaded() const { return m_gameCode && m_gameCode->Loaded(); }
        [[nodiscard]] bool CodeBuilding() const { return m_codeBuild.Running(); }
        // The last build of the project's code had errors (the Console lists them): Play waits for one
        // that builds (Editor::StartPlay).
        [[nodiscard]] bool CodeBroken() const { return m_codeBroken; }
        [[nodiscard]] const GameCode* Code() const { return m_gameCode.get(); }
        // Changes whenever the code is loaded or reloaded.
        [[nodiscard]] uint64_t CodeVersion() const { return m_codeVersion; }
        void BuildCode();
        // AGENTS.md in the project (agents plan A1): made if `create`, else only its "This machine"
        // section refreshed if there is one.
        bool WriteAgentGuide(bool create, std::string& error);
        // The Visual Studio solution the build made (empty if none), to open the code with.
        [[nodiscard]] std::filesystem::path CodeSolution() const;
        // Play mode's game (play/GameRuntime): started and stopped by the editor's Play button, run
        // every frame between with the input the editor passes.
        void BeginPlay();
        void EndPlay();
        // A scene just opened while playing (ray::Scene::Load, or the player's first): its first frames
        // are noisy (the light's history starts over) and its grass and trees are still being placed,
        // so the screen keeps the last frame of the scene before (the player keeps its splash for the
        // first) until it settles: kSettleFrames drawn and nothing left to place, kSettleSeconds at most.
        [[nodiscard]] bool Settling() const { return m_settling; }
        // The scene's Aspect Ratio (width over height; 0: none): the editor lays its bars over the Scene view.
        [[nodiscard]] float PictureAspect() const { return m_postSettings.aspectRatio; }
        // While playing: the view through the switched-on Camera, if the scene has one (physics PH5).
        void FollowGameCamera();
        float m_fovBeforePlay = 50.f;
        // LookThroughCamera's: followed each frame, left when the view was moved since (its place then
        // isn't where it was put).
        void FollowCameraView(bool placing = false);
        flecs::entity_t m_cameraView = 0;
        float m_fovBeforeCameraView = 50.f;
        donut::math::float3 m_cameraViewEye = donut::math::float3(0.f);
        donut::math::float3 m_cameraViewForward = donut::math::float3(0.f, 0.f, 1.f);
        bool m_gameCameraWarned = false;
        [[nodiscard]] bool Playing() const { return m_gameRuntime && m_gameRuntime->Playing(); }
        // Whether the game's UI shows over the picture: in a game, while playing, and in the editor's UI
        // view; while editing otherwise, never (looking through a Camera too: one switch, the UI view,
        // decides it. 2026-11-09: after Stop, looking through a Camera, the UI stayed and the UI
        // button couldn't hide it).
        [[nodiscard]] bool ShowsUi() const { return m_options.player || Playing() || m_uiViewAspect > 0.f; }
        // The UI drawn last frame (its rectangles and elements' boxes, pixels from UiArea's corner).
        [[nodiscard]] const UiDrawList& UiList() const { return m_uiList; }
        // Where the UI was drawn in the Scene panel's picture (pixels): the picture between the Aspect
        // Ratio's bars, or in the editor's UI view the screen shape it shows.
        [[nodiscard]] PictureRect UiArea() const { return m_uiArea; }
        // The editor's UI view: the UI laid out for a screen of this shape (width over height) inside the
        // Scene panel, shown while editing; 0: off.
        void SetUiView(float aspect) { m_uiViewAspect = aspect; }
        // Game builds GB1: the game loaded another scene (ray::Scene::Load) while playing in the
        // editor. The scene Play was pressed in is kept (its unsaved changes and terrain sculpting
        // too) and opened again on Stop.
        [[nodiscard]] bool PlayingAnotherScene() const { return m_playOrigin.has_value(); }
        // The scene generation the return to it was loaded as (0: none yet): the editor's undo
        // history, put aside while the game was in other scenes, comes back with it.
        [[nodiscard]] uint64_t PlayReturnGeneration() const { return m_playReturnGeneration; }
        // The game's scenes (File > Build Settings), by GUID, in order; written to Project.json at once.
        [[nodiscard]] std::vector<Guid> GameScenes() const { return m_project ? m_project->GameScenes() : std::vector<Guid>(); }
        bool SetGameScenes(std::vector<Guid> scenes);
        // The always-loaded prefabs (File > Build Settings), the same way.
        [[nodiscard]] std::vector<Guid> AlwaysLoaded() const { return m_project ? m_project->AlwaysLoaded() : std::vector<Guid>(); }
        bool SetAlwaysLoaded(std::vector<Guid> prefabs);
        // The built game's name and icon (File > Build Settings, game builds GB4), the same way.
        // GameNameSetting: as typed (empty: the project's name, which GameName gives).
        [[nodiscard]] std::string GameName() const { return m_project ? m_project->GameName() : std::string(); }
        [[nodiscard]] std::string GameNameSetting() const { return m_project ? m_project->GameNameSetting() : std::string(); }
        bool SetGameName(std::string name);
        [[nodiscard]] Guid GameIcon() const { return m_project ? m_project->GameIcon() : Guid(); }
        bool SetGameIcon(Guid icon);
        // The game's credits: only the assets whose license asks for attribution (Project::CreditsAttributionOnly).
        [[nodiscard]] bool CreditsAttributionOnly() const { return m_project && m_project->CreditsAttributionOnly(); }
        bool SetCreditsAttributionOnly(bool only);
        // The game's splash shows an installed denoiser plugin's line (Project::PluginSplashLine).
        [[nodiscard]] bool PluginSplashLine() const { return !m_project || m_project->PluginSplashLine(); }
        bool SetPluginSplashLine(bool show);
        // AI navigation (docs/plans/navigation.md, N1): the sizes of things that walk (Window > Navigation),
        // saved in Project.json; the navigation shown: Play's own, otherwise a view of it near the camera
        // kept up to date by ShownNavigation (called each frame it's drawn).
        [[nodiscard]] std::vector<NavAgentType> NavAgentTypes() const { return m_project ? m_project->NavAgentTypes() : DefaultNavAgentTypes(); }
        bool SetNavAgentTypes(std::vector<NavAgentType> types);
        // Whether the game builds navigation (the project's; off without a project). Saved at once.
        [[nodiscard]] bool NavigationEnabled() const { return m_project && m_project->NavigationEnabled(); }
        bool SetNavigationEnabled(bool on);
        const NavWorld* ShownNavigation();
        // Where physics finds meshes (Mesh colliders), terrains' heights and their trees: Play's and the navigation view's.
        PhysicsSources MakePhysicsSources();
        void ForgetNavigationView();
        // The license report (File > License Report): every source recorded, or only the game's assets'.
        [[nodiscard]] LicenseReport MakeProjectLicenseReport(bool gameOnly) const;
        // The game's credits as a built game will have them.
        [[nodiscard]] std::string ProjectCreditsText() const;
        // The game's graphics settings the first time a player starts it (Build Settings > Graphics).
        [[nodiscard]] GameGraphics GraphicsDefaults() const { return m_project ? m_project->GraphicsDefaults() : GameGraphics(); }
        bool SetGraphicsDefaults(const GameGraphics& settings);
        // The game's mixing (Build Settings > Audio): saved in Project.json and heard at once.
        [[nodiscard]] GameAudio AudioSettings() const { return m_project ? m_project->Audio() : GameAudio(); }
        bool SetAudioSettings(const GameAudio& settings);
        // Every scene file in the project (by path), for Build Settings and ray::Scene::Load.
        [[nodiscard]] std::vector<SceneFile> ProjectScenes() const;
        // (The pointer comes over the whole panel or window: turned into where it is on the game's picture, between
        // an Aspect Ratio's bars; on a bar it isn't over the picture.)
        void SetPlayInput(const PlayInput& input);
        // How the game wants the cursor (ray::Input::SetCursor): locked (hidden and held, as the editor
        // captures it) or free (shown: the editor and the player leave it be). Free when not playing.
        [[nodiscard]] bool GameCursorLocked() const { return m_gameRuntime && m_gameRuntime->Playing() && m_gameRuntime->CursorLocked(); }
        // Pausing the game (the player, while its window has lost the focus): the game's systems and physics wait; the picture
        // goes on.
        // ---- The game's graphics settings (game builds GB5: ray::Graphics, project/GameGraphics.h) ----
        // The settings as they are now: the renderer's resolution, bounces, bounce light and fog limit,
        // and the display and vsync last set.
        [[nodiscard]] GameGraphics CurrentGraphics() const;
        // Applies them: the renderer's at once; the display and vsync are the program's (the handler).
        void ApplyGraphics(const GameGraphics& settings);
        // Called when the game's code changes them (ray::Graphics::Set), after they're applied: the
        // player switches full screen and vsync, and saves them.
        void SetGraphicsChangedHandler(std::function<void(const GameGraphics&)> handler) { m_graphicsChanged = std::move(handler); }
        // The player's bus volumes (sound S3c; RayPlayer: from their Settings.json): applied over the
        // game's defaults when play starts. Changed by the game (ray::Sound::SetBusVolume), the handler is
        // told, half a second after the last change (a slider dragged isn't a file written each frame)
        // and when play ends. Without a handler (the editor), the game's changes last until Stop.
        void SetPlayerVolumes(std::map<std::string, float> volumes) { m_playerVolumes = std::move(volumes); }
        void SetVolumesChangedHandler(std::function<void(const std::map<std::string, float>&)> handler) { m_volumesChanged = std::move(handler); }
        // The player has settings of their own (read from their file, or set by the game this run):
        // ray::Graphics::PlayerChose.
        void SetPlayerChoseGraphics(bool chose) { m_playerChoseGraphics = chose; }
        // The game changed them while playing in the editor: its Edit > Graphics Settings waits until Stop.
        [[nodiscard]] bool GameChangedGraphics() const { return m_graphicsFromGame; }
        // The game's Fog Quality (0 Low to 3 Ultra: every Fog whose Quality is Global); the editor's Edit >
        // Graphics Settings.
        void SetFogQuality(uint32_t quality) { m_fogQuality = std::min(quality, 3u); }
        [[nodiscard]] uint32_t FogQuality() const { return m_fogQuality; }
        // The game's Light Picking (2, 4, 8, 16 or 32).
        void SetLightSamples(uint32_t samples) { m_lightSamples = ClampedLightSamples(samples); }
        [[nodiscard]] uint32_t LightSamples() const { return m_lightSamples; }
        // Texture Quality (GameGraphics): 0 Full, 1 Half, 2 Quarter. Changing it reads every texture again.
        void SetTextureQuality(uint32_t quality);
        [[nodiscard]] uint32_t TextureQuality() const { return m_textureQuality; }
        // The size the real-time renderer renders at now (the Scene view's, smaller at a Resolution
        // below Native with DLSS-RR): the fog's grid is made for it.
        [[nodiscard]] donut::math::uint2 RenderSize() const;
        // The fog grid's video memory now, without the smoke's volume.
        [[nodiscard]] uint64_t FogGridOnlyBytes() const;
        void SetGamePaused(bool paused) { m_gamePaused = paused; }
        [[nodiscard]] bool GamePaused() const { return m_gamePaused; }
        bool m_gamePaused = false;
        GameGraphics m_graphics;
        std::function<void(const GameGraphics&)> m_graphicsChanged;
        std::map<std::string, float> m_playerVolumes;
        std::function<void(const std::map<std::string, float>&)> m_volumesChanged;
        bool m_volumesDirty = false;
        std::chrono::steady_clock::time_point m_volumesChangedAt;
        void SaveVolumes();
        bool m_graphicsFromGame = false;
        // A photo being taken (StartPhoto): the settings to put back, and how long it has settled.
        struct PhotoState
        {
            GameGraphics before;
            int frames = 0;
            float seconds = 0.f;
        };
        std::optional<PhotoState> m_photo;
        struct RecordingState;   // (ViewerRecording.cpp)
        std::shared_ptr<RecordingState> m_recording;
        std::optional<RecordingResult> m_recordingResult;
        // The last picture saved, the next moment set up: how much of the scene's time passes before it (0: wait).
        float UpdateRecording();
        void PlaceRecordingCamera();
        // Final: a frame of the Reference added to the moment's picture. True when it has all its samples.
        bool CountFinalSamples();
        // Whether the picture being filmed is still adding up (Final).
        [[nodiscard]] bool FilmingFinal() const;
        [[nodiscard]] uint32_t FilmFrameRate() const;
        bool m_filmHeld = false;   // filming, and no time passes this frame: the same moment again
        void EndRecording(const std::string& error, bool stopped);
        // The picture shown last, read back: `use(pixels, width, height, bytes a row)`.
        bool ReadPicture(const std::function<bool(const uint8_t*, uint32_t, uint32_t, size_t)>& use, std::string& error);
        struct PathShown
        {
            EditorCamera before;       // the view's own, to go back to
            float fovBefore = 50.f;
            donut::math::float3 eye, forward;   // as put there last: moved since, it's the editor's again
        };
        std::optional<PathShown> m_pathShown;
        void PlaceView(const PathView& view);
        bool m_viewportShrink = false;   // a film's bigger picture to be let go
        void SetViewLens(float fovDegrees);
        std::optional<PhotoResult> m_photoResult;
        void UpdatePhoto(float elapsedSeconds);
        // The game held: the player's window has lost the focus, a photo is settling, or a film's moment is held.
        [[nodiscard]] bool GameHeld() const { return m_gamePaused || m_photo.has_value() || m_filmHeld; }
        bool m_playerChoseGraphics = false;
        RenderMode m_modeBeforeGame = RenderMode::RealTime;
        uint32_t m_textureQuality = 0;              // the game's Texture Quality (GameGraphics)
        uint32_t m_lightSamples = 8;                // the game's Light Picking (GameGraphics): 2 to 32
        uint32_t m_fogQuality = 2;                  // the game's Fog Quality (GameGraphics): 0 Low to 3 Ultra, for a Global fog
        // A mesh asset's triangles as a Mesh collider uses them (physics PH3: the bodies, and the Scene
        // panel's wireframes), read once and kept; null if it can't be read.
        struct ColliderMesh
        {
            std::vector<donut::math::float3> positions;
            std::vector<uint32_t> indices;
        };
        [[nodiscard]] const ColliderMesh* ColliderMeshOf(const Guid& mesh);
        [[nodiscard]] const GameRuntime* Runtime() const { return m_gameRuntime.get(); }
        // (The Inspector's edits while playing: GameRuntime::EditField, EditPlacement.)
        [[nodiscard]] GameRuntime* Runtime() { return m_gameRuntime.get(); }
        // ray::Debug's drawing kept for the editor to draw (off in the player: the calls do nothing).
        void SetGameDebugDrawing(bool on) { m_gameRuntime->SetDebugDrawing(on); }
        // The open project's Assets folder (empty without a project).
        [[nodiscard]] std::filesystem::path AssetsFolder() const { return m_project ? m_project->AssetsFolder() : std::filesystem::path(); }
        // The project's assets (null without a project), and a number that changes whenever a file
        // in Assets/ comes, goes or changes: the Explorer rebuilds its tree then.
        [[nodiscard]] const AssetDatabase* Assets() const { return m_assets.get(); }
        // Sound (docs/plans/sound.md): the audio device and what plays through it.
        // The sound (the Inspector's preview, the Mixer): waits for its start (a thread of its own, at startup)
        // the first time. SoundReady: whether it has started, without waiting (every frame's questions).
        SoundSystem& Sound();
        bool SoundReady();
        // The editor's Mute, kept until the sound has started.
        void SetSoundMuted(bool muted);
        [[nodiscard]] bool SoundMuted() const { return m_soundMuted; }
        // A Sound asset's file, read whole (from the project's folder or a built game's pack); null,
        // with the reason, if it can't be.
        std::shared_ptr<const std::vector<uint8_t>> ReadSoundAsset(const Guid& sound, std::string& error);
        // The same, kept for the game (read once, until the project's files change).
        SoundDataRef GameSoundBytes(const Guid& sound, std::string& error);
        void LoadSceneSounds();   // (the Always Load sounds of the scene's Sound Sources, as the game starts)
        // A sound's measured loudness (S4b), from the cache (or a game's pack); false while it isn't
        // measured yet, asked for in the background in the editor when `request`.
        bool SoundLoudness(const AssetRecord& record, LoudnessMeasure& measure, bool request);
        // A sound as prepared (S4c: its import settings worked out) in the cache, the editor's; empty while
        // it's being made (`request`: asked for in the background) and in a built game.
        std::filesystem::path PreparedSound(const AssetRecord& record, bool request);
        // A sound's import settings into its sidecar (SetSoundImportCommand), kept on its record.
        bool WriteSoundImport(const Guid& sound, const SoundImportSettings& settings);
        [[nodiscard]] uint64_t AssetsVersion() const { return m_assetsVersion; }
        // The surface shaders a material can use (the engine's library, shaders/library beside the
        // executable; docs/shaders.md).
        [[nodiscard]] const SurfaceShaderLibrary& SurfaceShaders() const { return m_surfaceShaders; }
        // The engine's library alone (the Explorer's read-only "Engine Shaders").
        [[nodiscard]] const SurfaceShaderLibrary& EngineShaders() const { return m_engineShaders; }
        // Meshes, textures and sounds that appeared in Assets from outside the editor since the last
        // call (Windows' own Explorer, a sync): the Import Assistant's notice.
        std::vector<std::string> TakeAddedArt() { return std::exchange(m_addedArt, {}); }
        // A shader's file on disk (the library's beside the executable, a project's in Assets/).
        [[nodiscard]] std::filesystem::path ShaderFile(const SurfaceShader& shader) const;
        // A copy of `from`'s file in `folder` of Assets/, named `name` (Create > Shader, Copy to
        // Assets): its path, or "" (with a Console error).
        std::string CreateShader(const std::string& folder, const SurfaceShader& from, const std::string& name);
        // A project's shader renamed or duplicated in the Explorer: its [Shader] name follows the file's.
        void NameShaderAfterFile(const std::string& shaderPath);
        // A project's shaders are being compiled (or will be, once this compile is done).
        [[nodiscard]] bool ShadersCompiling() const
        {
            return m_shaderBuild.Running() || m_shadersDirty || m_shaderLoading || m_pendingShaderLoad.has_value();
        }
        // What the shaders are doing that takes a while, for a line over the Scene ("" when nothing):
        // compiling (the reference's too: minutes), or loading the new ones while the graphics driver
        // builds their pipelines (2026-11-04: "it should be made clear whenever there's a long
        // wait for something"; a frozen editor looked like a crash).
        [[nodiscard]] std::string ShaderWork() const;
        // What's wrong with a project's shader (its header, or the last compile), by its Assets path.
        [[nodiscard]] const std::vector<std::string>* ShaderProblems(const std::string& asset) const;
        [[nodiscard]] bool CanCompileShaders() const { std::string why; return m_shaderSetup.Available(why); }
        // A mesh asset's material slot names, as its sidecar lists them (empty if unknown).
        const std::vector<std::string>& MeshSlotNames(const Guid& mesh);
        // Decision 0006: the shaders a component's Shader field can hold ("Sky": Sky shaders;
        // "Water": the Water shader and copies of it), by name, the component's own first; which is
        // its own; and the settings a shader gives the component, from its header.
        std::vector<std::pair<std::string, Guid>> ShaderChoices(const std::string& fits) const;
        static Guid OwnShaderOf(const std::string& componentType);
        std::vector<ShaderFieldSpec> ShaderSettingsOf(const std::string& componentType, const Guid& shader) const;
        // The presets of the shader a component holds (null: the component's own), each its label and
        // the fields it sets ("shader.Name") with their values as the fields keep them.
        struct ShaderPresetFields
        {
            std::string label;
            std::vector<std::pair<std::string, Json::Value>> fields;
        };
        std::vector<ShaderPresetFields> ShaderPresetsOf(const std::string& componentType, const Guid& shader) const;
        // Opens another scene of the project (Assets-relative) at the next frame. Unsaved changes
        // to the open one are dropped: the editor asks first.
        void OpenScene(const std::string& path);

        // Saving (Ctrl+S). The editor says whether the open scene has unsaved changes: the window
        // title shows an asterisk, and while there are any, a change to the scene file from
        // outside doesn't reload over them (a warning says so), and a reload from scratch (a
        // prefab deleted) keeps them.
        bool SaveScene(std::string& error);
        void SetUnsavedChanges(bool unsaved);
        // True when the scene was just reloaded from scratch with its unsaved changes kept: the
        // editor's new undo history must start out "unsaved".
        [[nodiscard]] bool ReloadedWithUnsavedChanges() const { return m_reloadedWithEdits; }
        // Explorer > Create Prefab: a prefab for this mesh, next to it. The new file shows up in the
        // project on the next asset check. Returns the prefab's path, or "" (and logs why).
        std::string CreatePrefabForMesh(const std::string& meshPath);
        // Writes a new prefab file (dragging a Hierarchy row into the Explorer); see
        // ProjectContent::CreatePrefabFile. "" (and a Console error) if it couldn't.
        std::string CreatePrefabFile(const std::string& folder, const std::string& name, PrefabFileData& data, Guid& guid);
        // Explorer > Create > Scene: "New Scene.scene" in `folder` (numbered when taken), with the
        // Atmosphere, Post Processing and Sun a new project's scene has.
        // Returns its path, or "" (the Console says why).
        std::string CreateEmptyScene(const std::string& folder);
        // After the Explorer renames or duplicates a prefab: its root's name in the file follows.
        void NamePrefabAfterFile(const std::string& prefabPath);
        // After the editor changed files itself (rename, move, copy in, delete, new folder): take
        // those changes now instead of at the next poll after they settle (up to a second later).
        void RefreshAssetsNow(const std::vector<std::string>& paths);
        // While held, the folder's background listing isn't applied: a worker moving files (the Import
        // Assistant) would otherwise be caught half way, a moved file taken for a copy and given a new
        // GUID. Released: polled at once (a listing taken meanwhile is then stale and dropped).
        void HoldAssetWatch(bool hold);
        // Textures read and decoded on worker threads, then made on the GPU a few each frame, so a scene
        // opened after them finds them loaded instead of reading them all in one frame (the Import
        // Assistant's preview: a pack's 380 new textures, "the editor gets the spinning wheel"). Each is
        // an Assets path and how it's read. Progress: (done, all); done when both are equal.
        void PreloadTextures(const std::vector<std::pair<std::string, TextureUse>>& textures);
        // Meshes imported into the project's mesh cache on worker threads (each its own cache file), so a
        // scene opened after them reads the cache instead of parsing every file in one frame. Counted in
        // PreloadProgress with the textures.
        void PreloadMeshes(const std::vector<Guid>& meshes);
        [[nodiscard]] std::pair<size_t, size_t> PreloadProgress() const;

        // Prefab edit mode's stage (step 8a): a second document in the same world, holding the prefab
        // being edited (the editor's PrefabStage adds it), with every project prefab loaded; only its
        // entities are drawn while it is open, on a grey floor under a light panel (the author,
        // 2026-10-12), which fit the prefab and are never saved. The scene stays loaded underneath.
        // Opening keeps the camera to give it back on closing. A reload of the scene from scratch
        // closes the stage (SceneGeneration changes).
        SceneDocument* OpenStage();
        void CloseStage();
        [[nodiscard]] SceneDocument* StageDocument() { return m_stageDocument.get(); }
        // Frames the camera on what the stage shows (once its render meshes are made).
        void FrameStage() { m_frameStage = true; }
        // Prefab files for prefab mode: read; written (the asset database takes the change at once);
        // and how many changes elsewhere in the project (other scenes, other prefabs; the open scene
        // is counted live) point at what a deletion from `prefab` takes away.
        bool ReadPrefabFile(const std::string& path, PrefabFileData& data);
        bool WritePrefabFile(const std::string& path, const PrefabFileData& data);
        size_t CountDeletedReferences(const Guid& prefab, const PrefabDeletion& deletion, size_t& files);

        // The asset Inspector (step 8b). Materials and mesh sidecars read and written by GUID (so a
        // renamed asset is still found); writes are taken by the asset database at once, and the
        // scene updates in place as for any changed file. False (with a Console message) if not.
        bool ReadMaterial(const Guid& material, MaterialAsset& data, std::string& error);
        bool WriteMaterial(const Guid& material, const MaterialAsset& data);
        // A material's new values written straight into its property blocks, when only its numbers
        // changed (no re-upload, no restart of ReSTIR's history). False when it needs the full update.
        bool UpdateMaterialInPlace(const std::string& asset, const MaterialAsset& data);
        // Whether a mesh in what's drawn uses the material (its Assets path).
        [[nodiscard]] bool MaterialOnMeshes(const std::string& asset) const
        {
            for (const PlacedMaterial& placed : m_surfaces.materials)
                if (placed.asset == asset)
                    return true;
            return false;
        }
        bool WriteMeshMaterials(const Guid& mesh, const MetaMaterials& assignments);
        // A mesh's import settings (Pivot), into its sidecar: the mesh is read again with them.
        bool WriteMeshImport(const Guid& mesh, const MeshImportSettings& settings);
        // A mesh file's objects listed in the asset list again from its sidecar (Split objects), now
        // rather than at the next poll (the Import Assistant's drafts name them).
        void SyncMeshObjects(const std::string& meshPath);
        // Animation A5: a mesh file's body parts picked by hand (its sidecar's "humanoid").
        bool WriteMeshHumanoid(const Guid& mesh, const MetaHumanoid& choices);
        // Animation A6b: a mesh file's clips' events (its sidecar's "events").
        bool WriteMeshEvents(const Guid& mesh, const MetaEvents& events);
        // A texture's import settings into its sidecar (SetTextureImportCommand): kept on its record, and
        // what draws it made again (its compressed copies and packs follow them, made in the background).
        bool WriteTextureImport(const Guid& texture, const TextureImportSettings& settings);
        // Files' sources written into their sidecars (Edit Source): kept on their records at once, and
        // the sidecar changes not reported (a folder's worth would fill the Console). Assets-relative paths.
        void NoteSourcesWritten(const std::vector<std::string>& paths, bool hasSource);
        // A clip's timeline scrubbed in the Inspector: while editing, every Animator playing it shows that
        // moment. Call every frame it's wanted; not called for two frames, it lets go.
        void PreviewClip(const std::string& clipGuid, float seconds);
        // How many Animators in the scene play this clip (the Inspector's hint when none shows it).
        [[nodiscard]] size_t AnimatorsWithClip(const std::string& clipGuid);
        // The game UI's Themes (U4b, scene/Theme.h): read and written by GUID; a write gives every field
        // linked to it the new values at once (undo too). Explorer > Create > Theme: "New Theme.theme" in
        // `folder`, the starter values. Its path, or "".
        bool ReadTheme(const Guid& theme, ThemeData& data, std::string& error);
        bool WriteTheme(const Guid& theme, const ThemeData& data);
        std::string CreateTheme(const std::string& folder);
        // Every linked field given its Theme's values again, in the scene and the prefab being edited.
        void ReapplyThemes();
        // Explorer > Create > Material: "New Material.material" in `folder`. Its path, or "".
        std::string CreateMaterial(const std::string& folder, const std::string& name = "New Material",
            const MaterialAsset& material = MaterialAsset());
        // A mesh as imported: counts, size and its slots (file order) with their assignments. Read
        // once per change of the project's files.
        struct MeshSummary
        {
            bool ok = false;
            uint32_t vertices = 0;
            uint32_t triangles = 0;
            donut::math::box3 bounds = donut::math::box3::empty();
            std::vector<std::string> slots;
            MetaMaterials assignments;
            // Animation (A1): its bones, whether it's skinned, its clips (name, seconds, frames).
            uint32_t bones = 0;
            bool skinned = false;
            struct Clip { std::string name; float seconds = 0.f; uint32_t frames = 0; std::string guid; };
            std::vector<Clip> clips;
            // Animation A5: its skeleton, the body parts guessed from its bones' names, the sidecar's
            // choices, and the two together (what plays).
            std::vector<Bone> skeleton;
            MetaEvents events;      // its clips' events (A6b)
            MeshImportSettings import;   // its sidecar's import settings (Pivot, Split objects)
            std::vector<std::string> shapes;    // its blend shapes' names
            std::vector<std::string> objects;   // the file's objects (two or more: Split objects can be offered)
            HumanoidMap guessed;
            MetaHumanoid choices;
            HumanoidMap humanoid;
        };
        const MeshSummary& SummarizeMesh(const Guid& mesh);
        // A texture shown in the Inspector: loaded as the file is (no colour conversion, so it
        // looks as in an image viewer), outside the renderer's texture cache. Loaded again when
        // the file changes.
        struct TexturePreview
        {
            nvrhi::TextureHandle texture;
            uint32_t width = 0;
            uint32_t height = 0;
            std::string format;
            uint64_t bytes = 0;     // the file's size
        };
        const TexturePreview& PreviewTexture(const Guid& texture);
        // A texture's compressed copies in the project's Cache/Textures (the asset Inspector): whether it
        // can be compressed (not an HDR picture), and each copy made for its picture as it is now, with
        // its file's size.
        struct TextureCopies
        {
            bool compressible = false;
            std::vector<std::pair<TextureUse, uint64_t>> made;
        };
        [[nodiscard]] TextureCopies CompressedCopies(const Guid& texture) const;

        // Step 9's benchmark (Benchmark.cpp): every prefab read again and the scene updated in place
        // (what a prefab edit costs), and waiting for the GPU to finish what was sent.
        void RefreshPrefabsNow() { UpdateSceneInPlace(true); }
        void WaitForGpu() { GetDevice()->waitForIdle(); }
        [[nodiscard]] Profiler& MutableProfiler() { return *m_profiler; }

        // The stats panel's numbers.
        [[nodiscard]] const EngineStats& Stats() const { return m_stats; }
        [[nodiscard]] const Profiler& GetProfiler() const { return *m_profiler; }
        [[nodiscard]] std::shared_ptr<donut::engine::ShaderFactory> GetShaderFactory() const { return m_shaderFactory; }
        // Writes the stats as JSON (--stats). Waits for the GPU so the last frames' timings count.
        bool WriteStats(const std::string& path);

        // donut::app::ApplicationBase
        bool LoadScene(std::shared_ptr<donut::vfs::IFileSystem> fs, const std::filesystem::path& sceneFileName) override;
        void RenderScene(nvrhi::IFramebuffer* framebuffer) override;
        void RenderSplashScreen(nvrhi::IFramebuffer* framebuffer) override;
        void Animate(float elapsedSeconds) override;
        // Keep watching Assets/ while another window (a text editor, Blender) has focus, so an
        // edit is already applied when you switch back. Drawing still pauses in the background.
        bool ShouldAnimateUnfocused() override { return true; }
        // (Loading goes on behind another window: its steps follow the frames the screen is drawn in.)
        bool ShouldRenderUnfocused() override { return Loading() || DrawsUnfocused(); }
        // An agent is using the editor (Help > Connect an Agent): it is drawn behind another window
        // too for the next `seconds`, so the pictures an agent takes are of the scene as it is now
        // (2026-11-26: "the editor doesnt update while its not in focus"; he was in the desktop
        // app approving the agent's calls). Asked again with each call; without one it lapses, and a
        // background editor draws nothing, as before.
        void DrawUnfocusedFor(double seconds);
        [[nodiscard]] bool DrawsUnfocused() const;
        // Frames drawn so far (an agent's picture waits for one drawn after it was asked for).
        [[nodiscard]] uint64_t FramesDrawn() const { return m_framesDrawn; }

    private:
        void RenderToTexture(uint32_t width, uint32_t height);
        // The picture for the Scene panel: the output, or (below 100% Resolution Scale, made at `made`)
        // it stretched to the panel's size into m_stretched. Records into the open command list.
        nvrhi::ITexture* StretchedPicture(const donut::math::uint2& made);
        void PlaceDefaultCamera();
        [[nodiscard]] CameraState GetCameraState() const;
        [[nodiscard]] nvrhi::ITexture* GetOutput() const;
        void UpdateWindowTitle();
        bool OpenProject();          // the project folder itself (quick)
        bool LoadProjectAssets();    // its assets read, sample content made, the scene to open chosen
        bool ContinueLoading();      // the next loading step
        static constexpr int kLoadSteps = 7;   // the renderers (3), the project's code, the assets, the project's shaders, the scene
        std::atomic<int> m_loadStep = kLoadSteps;
        // The renderers' pipelines (steps 0 and 1) are made on another thread, so the window keeps
        // drawing the loading screen while the driver compiles them; the other steps on this one.
        std::future<bool> m_loadTask;
        std::string m_loadingShownText;                     // m_loadingText as the screen shows it (this thread's copy)
        std::chrono::steady_clock::time_point m_loadStepStart;
        void FinishLoadStep(bool ok);
        std::string m_loadingText;
        bool m_loadingShown = false;
        bool m_loadFailed = false;
        bool m_justLoaded = false;
        // UserSettings/LastScene.txt: the scene to open on the next start.
        [[nodiscard]] std::filesystem::path LastSceneFile() const;
        void PollAssets(const std::vector<std::string>& trusted = {});
        // Twice a second: the asset folder listed on another thread, then what changed handled (here).
        void WatchAssets(float elapsedSeconds);
        void HandleAssetEvents(const std::vector<AssetEvent>& events);
        std::vector<std::string> m_addedArt;   // meshes, textures, sounds that appeared from outside the editor
        // The render meshes again after the Inspector wrote a material or a mesh's slots.
        void RequestQuietRefresh();
        // The open scene's file was reported changed: should it be loaded again? Not when the text
        // is what was loaded or saved last, nor over unsaved changes (with a warning).
        bool SceneFileChanged();
        void UpdateStats();
        // The Stats panel's Memory (ViewerMemory.cpp): every part's images and buffers, by what they're for.
        void TallyMemory();
        // The project's texture each loaded file is (by the path the texture cache knows it by: a
        // compressed copy's is a number), for the Memory list's names.
        std::unordered_map<std::string, std::string> m_textureNames;
        // Timing averages start over a few frames after loading, so they cover steady frames only.
        void StartSteadyAverages() { m_framesSinceChange = 0; }

        // What to draw: the single mesh file (no project), the project's preview row, or the
        // open scene. Returns false only if nothing could be loaded at all.
        bool CollectContent(Content& content);
        // (Re)imports and uploads everything and recreates the entities. Used at startup, when
        // another scene is opened, and when the open scene's file itself changes.
        bool BuildContent();
        // The open scene after a prefab, mesh, material or texture changed: prefabs are updated in
        // place (every instance follows; none is recreated) and the render meshes uploaded again.
        void UpdateSceneInPlace(bool prefabsChanged);
        // Uploads the content's meshes, gives prefabs and placements their render meshes, and
        // starts a fresh GPU scene. Entities already in the world are kept.
        void UploadContent(const Content& content);

        Options m_options;
        SoundSystem m_sound;
        std::thread m_soundStart;                 // (opening the audio device, at startup)
        std::atomic<bool> m_soundStarted{ false };
        bool m_soundMuted = false;
        SoundScene m_soundScene;   // the scene's sounds while playing (S2)
        // Sounds the game has played, by asset: their files' bytes (the game's sounds start at once).
        std::unordered_map<Guid, SoundDataRef> m_soundCache;
        uint64_t m_soundCacheVersion = 0;
        std::shared_ptr<donut::vfs::RootFileSystem> m_rootFs;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        std::shared_ptr<donut::engine::DescriptorTableManager> m_descriptorTable;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        std::shared_ptr<donut::engine::Scene> m_scene;
        nvrhi::CommandListHandle m_commandList;
        donut::engine::BindingCache m_bindingCache;

        SceneWorld m_world;
        MeshLibrary m_meshes;
        std::unique_ptr<GpuScene> m_gpuScene;
        SurfaceShaderLibrary m_engineShaders;    // the engine's library, as built
        SurfaceShaderLibrary m_surfaceShaders;   // what the running passes were compiled with (the library, then the project's)
        // A project's own shaders, compiled while the editor runs (render/ShaderBuild, step S3).
        ShaderBuildSetup m_shaderSetup;
        ShaderBuild m_shaderBuild;
        // The project's code (gameplay G2). The runtime first: the library keeps its table of calls,
        // so the library (in m_gameCode) is unloaded before the runtime goes.
        std::unique_ptr<GameRuntime> m_gameRuntime = std::make_unique<GameRuntime>();
        // Window > Navigation's view outside Play (N1): fixed bodies of its own, and the meshes near the camera.
        std::unique_ptr<PhysicsWorld> m_navPhysics;
        std::unique_ptr<NavWorld> m_navView;
        uint64_t m_navViewKey = 0, m_navViewWanted = 0;
        uint32_t m_navViewFrame = ~0u;   // (the frame ShownNavigation last did its work)
        std::chrono::steady_clock::time_point m_navViewChanged;
        donut::math::float3 m_navViewCentre = { 0.f, 0.f, 0.f };
        std::unique_ptr<GameCode> m_gameCode = std::make_unique<GameCode>();
        CodeBuild m_codeBuild;
        bool m_codeBroken = false;
        PlayInput m_playInput;
        // Game controllers while playing (play/Gamepads), polled each game frame.
        GamepadReader m_gamepads;
        static std::array<RawGamepad, kGamepads> PollGamepads();
        std::unordered_map<Guid, std::unique_ptr<ColliderMesh>> m_colliderMeshes;   // (null: couldn't be read)
        bool m_codeBuildAtLoad = false;          // the build started while the project opens
        // The build's output to the Console, and its result taken (the library loaded if it can be).
        void PumpCodeBuild();
        // Textures compressed for the GPU (assets/TextureCompress.h): the file to load for a texture,
        // its compressed copy when made (else asked for, in the editor); the made ones swapped in.
        // (`whole`: never made smaller by Texture Quality: the game's UI.)
        std::filesystem::path TextureFile(const std::string& path, TextureUse use, bool whole = false);
        std::filesystem::path ChooseTextureFile(const std::string& path, TextureUse use, bool whole);
        // A material's packed single-value maps (texture packing B; a terrain's per layer, C): the ones
        // made, each file and its pack (the rest asked for in the background in the editor).
        std::vector<PackedTexture> PackedTextures(const ShaderHeader& header, const MaterialValues& values);
        void MountReducedTextures();
        void PumpTextureCompression(float elapsedSeconds);
        TextureCompressQueue m_textureQueue;
        LoudnessQueue m_loudnessQueue;   // (sounds' loudness, S4b)
    public:
        [[nodiscard]] uint64_t SoundsMeasured() const { return m_soundsMeasured; }   // (the Inspector reads again)
    private:
        uint64_t m_soundsMeasured = 0;
        size_t m_texturesCompressed = 0;
        bool m_textureCompressingSaid = false;
        std::unique_ptr<donut::engine::ThreadPool> m_preloadPool;   // PreloadTextures' readers
        size_t m_preloadQueued = 0, m_preloadBase = 0;             // its reads, and the cache's count before them
        std::vector<std::future<void>> m_meshPreloads;
        std::shared_ptr<std::atomic<size_t>> m_meshesPreloaded = std::make_shared<std::atomic<size_t>>(0);
        size_t m_meshPreloadsQueued = 0;
        bool m_preloading = false;
        bool m_texturesSwap = false;                          // compressed copies made: swap them in (not a full reload)
        std::vector<std::filesystem::path> m_texturesFinished;   // the pictures they were made from
        float m_textureRefreshTimer = 0.f;
        std::chrono::steady_clock::time_point m_textureBatchStart;
        bool m_compressTextures = true;
        bool m_packTextures = true;
        std::unordered_map<std::string, TexturePackLayout> m_packLayouts;   // by packed file name (never change: named by content)
    public:
        // The measurement switch (View > Debug > Packed Textures): off, materials read their maps' sources.
        void SetPackTextures(bool on);
        [[nodiscard]] bool PackTextures() const { return m_packTextures; }
        // The measurement switch (View > Debug > Compressed Textures): off, the plain pictures.
        void SetCompressTextures(bool on);
        [[nodiscard]] bool CompressTextures() const { return m_compressTextures; }
    private:
        void LoadBuiltCode(const CodeBuild::Result& result);
        // Loads the library (`atLoad`: while the project opens, before the prefabs are read), in
        // place of the one loaded (gameplay G4: rebuilding while the editor runs).
        void ReloadCode(const std::filesystem::path& library, bool atLoad);
        // Watches the code files: a save builds (and then reloads) the code.
        void WatchCode(float elapsedSeconds);
        double m_codeClock = 0.0;
        double m_codeChangedAt = 0.0;
        mutable bool m_hasCode = false;            // (HasCode, worked out once a version of the assets)
        mutable uint64_t m_hasCodeVersion = UINT64_MAX;
        mutable size_t m_hasCodeCount = 0;
        bool m_codeDirty = false;
        uint64_t m_codeVersion = 0;
        bool m_shadersDirty = false;
        ShaderPassChoice m_shadersPasses;        // the sometimes-needed passes the last compile applied had (WantPasses)
        bool m_shaderBuildWarned = false;
        std::filesystem::path m_libraryFolder;   // the engine's library beside the executable
        std::map<std::string, std::vector<std::string>> m_shaderProblems;
        std::vector<ProjectShaderFile> ProjectShaderFiles() const;
        void StartShaderBuild();
        void ApplyShaderBuild(const ShaderBuildResult& result);
        // After a compile, the ray tracing pipelines are made on a background thread (the driver can take
        // minutes), the editor drawing with the old shaders meanwhile; then the new ones are applied
        // between frames, the pipelines taken ready-made (PreparedPipeline). While it runs nothing else
        // makes or drops a pipeline (the graphics layer's table of root signatures isn't thread-safe):
        // switching the pipelines or the reference waits for it (their settings change, the apply makes them).
        void StartShaderLoad(ShaderBuildResult result);
        void FinishShaderLoad();
        std::thread m_shaderLoadThread;
        std::atomic<bool> m_shaderLoadDone = false;
        bool m_shaderLoading = false;
        std::optional<ShaderBuildResult> m_shaderLoadResult;
        std::optional<ShaderBuildResult> m_pendingShaderLoad;   // found compiled at start: loaded once the scene is open
        FogPass::ShaderPipelines m_loadedFog;
        PreparedPipeline m_loadedCamera, m_loadedPath, m_loadedReference;
        std::chrono::steady_clock::time_point m_shaderWorkStart;   // the compile's, then the loading's
        bool m_compilingReference = false;                          // this compile has the reference's passes
        bool m_swapRefreshTimed = false;                            // the scene's update after a slow swap: said, with its time
        SurfaceUpload m_surfaces;   // the materials' property blocks (SceneUpload)
        // Decals (D1, decision 0019): the scene's, packed into m_surfaces.buffer's room when they or
        // the buffer change (UpdateDecals). What the shaders are told (0: none), and for the Stats panel.
        void UpdateDecals();
        uint64_t m_decalsStamp = 0;
        uint32_t m_decalsAt = 0;
        std::set<Guid> m_decalMaterialsAsked;   // materials a refresh was asked for (once each, until the next upload)
    public:
        struct DecalStats
        {
            uint32_t drawn = 0;         // decals handed to the renderer
            uint32_t mostInCell = 0;    // the longest list a cell of the grid has
            uint32_t notDrawn = 0;      // left out: their material unreadable, or more than fit
        };
        [[nodiscard]] const DecalStats& Decals() const { return m_decalStats; }
    private:
        DecalStats m_decalStats;
        // Opacity micromaps (performance P4): the bakes, kept between uploads; View > Debug > Measurements can turn
        // them off, to compare.
        std::unique_ptr<MicromapCache> m_micromapCache;
        bool m_micromapsOff = false;
        // Surface shaders' Time (SurfaceInput.time): seconds since the start, frozen while the
        // reference path tracer accumulates (moving water would smear it), 1/60 s a frame headless.
        double m_surfaceTime = 0.0;
        bool m_holdingMoment = false;   // the capture's targets: the clock and the camera held (HoldMoment)
        float m_previousSurfaceTime = 0.f;          // the time written last frame (the engine block's previousTime)
        std::unique_ptr<PathTracePass> m_pathTrace;
        // How much of the screen the reference traces a frame, from its GPU timing (render/
        // ReferencePacing.h); not headless, where every frame traces every pixel (the same image every run).
        ReferencePacing m_referencePacing;
        uint32_t m_referenceTimingsSeen = 0;
        bool m_offscreen = false;
        std::unique_ptr<LightingPass> m_lighting;
        std::unique_ptr<PostPass> m_post;           // post effects for both renderers
        std::unique_ptr<BadValueCheck> m_badValues; // View > Debug > Find Bad Pixels (off unless asked for)
        std::unique_ptr<NoiseMeter> m_noiseLight, m_noiseIn, m_noiseOut;   // View > Debug > Noise Meter (made when first opened)
        [[nodiscard]] uint64_t DenoiserKey() const;  // changes with what the finished picture is made by, as far as it can tell
        bool m_noiseMeterOn = false;
        bool m_noiseMeterFailed = false;   // (its shaders didn't load: said once, not tried every frame)
        bool m_findBadPixels = false;
        std::string m_badPixelsReported;            // which textures had which kinds when last said
        std::chrono::steady_clock::time_point m_badPixelsReportedAt{};
        void ReportBadPixels();
        shader::SunConstants m_sunAsSet = Zeroed<shader::SunConstants>(); // this frame's sun as its Directional Light sets it (before the air)
        std::unique_ptr<LeanPass> m_lean;           // shaders' Lean functions (Deform D1)
        std::unique_ptr<DeformPass> m_deform;       // shaders' Deform functions (Deform D2)
        PostSettings m_postSettings;               // this frame's (ScenePost)
        // The post effects' pictures (the Bloom's Lens Dirt, the Colour Lookup's table), loaded when
        // the asset or its content changes (UpdatePostAssets).
        void UpdatePostAssets();
        std::string m_postDirtKey, m_postLookupKey;
        std::shared_ptr<donut::engine::LoadedTexture> m_postDirt;
        float m_frameSeconds = 1.f / 60.f;          // the last frame's time (Animate)
        bool m_resetPostExposure = true;            // Automatic exposure starts afresh (a scene just opened)
        bool m_isometric = false;
        float m_fovBeforeIsometric = 50.f;
        // Where detail follows (grass, the sea): the camera, or in the isometric view where it would be
        // with its usual lens.
        [[nodiscard]] donut::math::float3 DetailPosition() const;
        std::unique_ptr<SkyPass> m_sky;           // the procedural sky's environment map (lights and sky K2)
        // The Sky's material (lights and sky K3): its Sky shader and property block, worked out again
        // when the material changes (a different one, its file, the shaders, the textures reloaded).
        struct SkyMaterial
        {
            Guid shaderGuid;                    // the Sky's Shader and settings (decision 0006) it was made from
            Json::Value settings;
            uint64_t assetsVersion = 0;
            uint32_t shadersVersion = 0;
            bool dirty = true;
            bool texturesReloaded = false;      // the texture cache was emptied: its textures read again
            uint32_t shader = SKY_SHADER_NONE;
            bool animated = false;
            uint32_t version = 0;               // counts the changes (the sky is drawn again)
            SurfaceBlock block = {};
            // Its shader has a SkyDetail function (`detail`): run for each ray that reaches the sky, on
            // `block` in the scene's buffer (kSkyBlockOffset). `mapBlock`: the block without the settings
            // only SkyDetail reads, which `version` follows (changing those doesn't draw the map again).
            bool detail = false;
            SurfaceBlock mapBlock = {};
            SceneSkySettings air;               // its air (SkyMaterialAir): atmosphere, haze, ground
        };
        SkyMaterial m_skyMaterial;
        // The Clouds' shader and settings (lights and sky K4a; decision 0006), as the sky's: its block
        // goes into the engine's block, which every pass reads (SceneClouds.h).
        struct CloudMaterial
        {
            Guid shaderGuid;
            Json::Value settings;
            uint64_t assetsVersion = 0;
            uint32_t shadersVersion = 0;
            bool dirty = true;
            bool resolved = false;              // (once: a scene without Clouds never warns)
            uint32_t shader = CLOUD_SHADER_NONE;
            bool animated = false;
            bool volumetric = false;            // the shader fills a slab (decision 0016)
            bool coverMap = false;              // it answers the cover map's question (`covermap`)
            SurfaceBlock block = {};
        };
        CloudMaterial m_cloudMaterial;
        void ResolveCloudMaterial(const Guid& shader, const Json::Value& settings);
        donut::engine::DescriptorHandle m_clearSkyDescriptor;   // the sky without clouds, for every pass (Clouds.hlsli)
        donut::engine::DescriptorHandle m_cloudShadowDescriptor;   // the clouds' shadow map, for every pass
        donut::engine::DescriptorHandle m_cloudPanoramaDescriptor; // the volumetric clouds' panorama (K4b-2), for every pass
        donut::engine::DescriptorHandle m_cloudShapeDescriptor;    // the clouds' baked noise (K4b-2b), 3D
        donut::engine::DescriptorHandle m_cloudDetailDescriptor;
        donut::engine::DescriptorHandle m_cloudCoverDescriptors[2];   // the clouds' cover map's two copies (SkyPass)
        bool m_noCloudCover = false;   // View > Debug > Measurements: the clouds' shader works its cover out at every step
        // The simulated ocean (the Water shader, R1): its waves on the GPU, the settings its starting
        // waves were drawn for, and its textures' places in the bindless table (two sets: this
        // frame's and last frame's).
        std::unique_ptr<OceanPass> m_ocean;
        // Living foam (R3): its pass, its two textures' bindless handles, and how far the water has
        // drifted (metres, x and z, wrapped every 4 km: the foam's pattern moves with it).
        std::unique_ptr<FoamPass> m_foam;
        std::unique_ptr<RipplePass> m_ripples;   // wakes (docs/plans/water.md)
        std::array<donut::engine::DescriptorHandle, 2> m_rippleDescriptors;
        std::unordered_map<uint64_t, donut::math::float2> m_wakeLast;   // where each thing in the water was last frame
        // Waves feeling the bottom (R4a): the shore map's pass and its bindless handle.
        std::unique_ptr<ShorePass> m_shore;
        std::array<donut::engine::DescriptorHandle, 2> m_shoreDescriptors;
        std::unique_ptr<SwashPass> m_swash;
        std::unique_ptr<SprayPass> m_spray;
        // Particles (P1): the emitters' simulation and drawing, the pool's bookkeeping, and each
        // emitter's look (its shader's block, made again when its shader or settings change).
        std::unique_ptr<ParticlePass> m_particles;
        ParticleBook m_particleBook;
        struct ParticleLook
        {
            Guid shaderGuid;
            Json::Value settings;
            uint64_t assetsVersion = 0;
            uint32_t shadersVersion = 0;
            uint32_t shader = 0;
            bool made = false;
            bool ok = false;                    // a Particles shader this project has
            bool lit = false;                   // its particles take the scene's light (P2a: ParticlesLit)
            bool soft = false;                  // a `soft` shader's: smoke in the fog's grid (P3)
            bool solid = false;                 // a `solid` shader's: meshes in the scene (P4)
            SurfaceBlock block = {};
        };
        std::unordered_map<uint64_t, ParticleLook> m_particleLooks;   // by entity
        // Particles P4: each emitter's Prefab's mesh (a MeshTable index), by entity, as the content
        // last made has them (ProjectContent's particleMeshes).
        std::unordered_map<uint64_t, uint32_t> m_particleMeshes;
        const ParticleLook& ResolveParticleLook(uint64_t entity, const Guid& shader, const Json::Value& settings);
        // Simulates this frame's particles (`dt` seconds on) for the camera at `camera`.
        // Glowing particles as lights (P2b): places in the light list for this frame's emitters that light.
        void AddParticleLights(const std::vector<EmitterSeen>& running, const ParticlePlan& plan);
        // `count` places at the end of the light list for `entity`'s glow, numbered from `part` (matched between lists by both), and the
        // glowing Volumes' (decision 0025, step 3).
        void AddGlowLights(uint64_t entity, uint32_t count, uint32_t part);
        void AddVolumeLights();
        // (The scene Wind's values from the engine block: the smoke's volume follows where it carries them.)
        void SimulateParticles(const donut::math::float3& camera, float dt, float time, const SurfaceBlock& engineBlock,
            const donut::math::float3& windDirection, float windStrength, float gustStrength, float windTurbulence);
        bool m_particlesOff = false;            // the measurement (View > Debug > Measurements > No Particles)
        bool m_particleMirrorsOff = false;      // the measurement (View > Debug > Measurements > Particles Not in Mirrors)
        bool m_solidParticlesOff = false;       // the measurement (View > Debug > Measurements > No Solid Particles, P4)
        bool m_particleWarned = false;
        double m_drawUnfocusedUntil = 0.0;   // (glfwGetTime's clock: DrawUnfocusedFor)
        uint64_t m_framesDrawn = 0;
        float m_particleReach = 0.f;   // the fog's grid's reach made for particles, held steady (SteadyParticleReach)
        std::unique_ptr<CausticsPass> m_caustics;
        std::array<donut::engine::DescriptorHandle, 2> m_causticDescriptors;
        std::array<donut::engine::DescriptorHandle, 2> m_swashDescriptors;
        std::array<donut::engine::DescriptorHandle, 2> m_wetDescriptors;   // the swash's wet sand (decision 0015)
        std::array<donut::engine::DescriptorHandle, 2> m_foamDescriptors;
        double m_foamDrift[2] = { 0.0, 0.0 };
        OceanSettings m_oceanSettings;
        bool m_oceanDrawn = false;
        std::array<std::array<donut::engine::DescriptorHandle, OCEAN_CASCADES>, 2> m_oceanDisplacement, m_oceanSlopes;
        donut::engine::DescriptorHandle m_oceanGlitter;   // the sun's glitter table (water R7)
        bool m_warnedOceans = false;
        bool m_warnedClouds = false;
        uint32_t m_shadersVersion = 0;            // counts the shader builds applied (sky shaders renumbered)
        void ResolveSkyMaterial(const Guid& shader, const Json::Value& settings);
        DenoiserPlugin* m_dlss = nullptr;       // the denoiser plugin, if one is installed (render/DenoiserPlugin.h; not ours to free)
        std::unique_ptr<RayDenoiserStage> m_rayDenoiser;   // RayDenoiser, loaded at start where it can run
        QualityResolution m_resolution = QualityResolution::Native;   // Edit > Graphics Settings > Resolution (R4)
        uint32_t m_resolutionScale = 100;
        uint32_t m_oceanDetail = 2;        // View > Debug > Ocean Detail (OCEAN_DETAIL_HIGH, MEDIUM, LOW): Low by default (2026-11-10)
        uint32_t m_oceanDetailBuilt = 2;   // the detail the scene's Ocean tiles were made at (in the engine's block)                            // Edit > Graphics Settings > Resolution Scale
        RenderMode m_mode = RenderMode::Reference;
        bool m_denoiser = true;
        PathTraceSettings m_settings;

        std::optional<Project> m_project;
        std::unique_ptr<AssetDatabase> m_assets;
        int m_assetWatchHolds = 0;
        float m_assetPollTimer = 0.f;
        std::future<AssetDatabase::Listing> m_assetScan;   // the folder being listed (WatchAssets)
        uint64_t m_assetsVersion = 1;
        // What the next refresh has to redo, from least to most work.
        enum class Refresh { None, RenderMeshes, Prefabs, Everything };
        Refresh m_refresh = Refresh::None;
        // Water (water W3): an Ocean's tiles, each with its place from the Ocean's centre, and where
        // that centre is now; what the water was made from, and a change waiting to settle.
        std::vector<std::pair<flecs::entity_t, donut::math::float3>> m_oceanTiles;
        std::unordered_map<flecs::entity_t, flecs::entity_t> m_tileOwners;   // a water or terrain tile -> its Water or Terrain entity
        // Each Water and Terrain whose tiles are made: whether they're shown, and where it stood when they
        // were placed (SyncMadeOwners hides, shows and moves them in place).
        struct MadeOwner
        {
            donut::math::float3 at = { 0.f, 0.f, 0.f };
            bool drawn = true;
            bool ocean = false;
        };
        std::unordered_map<flecs::entity_t, MadeOwner> m_madeOwners;
        [[nodiscard]] MadeOwner MadeOwnerNow(flecs::entity owner) const;
        void SyncMadeOwners();
        // Sculpting (terrain T2): each drawn Terrain's tiles on the GPU, what they were made from,
        // and each tile's mesh and writable vertex buffer, so a brush stroke updates just the tiles
        // it touches, between frames (UpdateSculptedTerrain).
        struct SculptedTile
        {
            int tile = 0;               // its index in the TerrainTileSet
            uint32_t mesh = 0;          // MeshTable index
            size_t editable = 0;        // its m_surfaces.editables entry
        };
        struct TerrainOnGpu
        {
            uint64_t stepsKey = 0;
            std::string data;           // the data its tiles show (the Terrain's may have changed since)
            std::vector<SculptedTile> tiles;
            // T3: when its tiles were last rewritten for a change of steps, and how long until the
            // next may be (its own: a slow big terrain doesn't hold up a small one).
            std::chrono::steady_clock::time_point stepsRebuilt;
            double stepsWait = 0.0;
            // T4: its layers' weights (decision 0008), worked out from its rules on the CPU and
            // read by the Terrain shader as each layer's Weight Map: one texture per layer after
            // the first, with mipmaps, in the shader's weight slots (PatchTerrainWeightSlots).
            uint64_t rulesKey = 0;
            std::shared_ptr<TerrainRuleSet> rules;
            std::vector<std::vector<uint8_t>> weights;          // per layer, the rules' alone (the first's unused)
            std::vector<nvrhi::TextureHandle> weightTextures;
            std::vector<donut::engine::DescriptorHandle> weightDescriptors;
            SampleRect weightsDirty;                            // texels to work out again (ground layers)
            bool weightsAllDirty = false;                       // every texel of every layer
            std::set<size_t> paintDirty;                        // T4b: layers painted since uploaded (their rules unchanged)
            SampleRect paintTexels;                             // where (texels at the Splat Resolution)
            // Each layer's weights as on the GPU (the rules' with the painting added), every mip
            // level: a stroke changes and sends only the texels under the brush.
            std::vector<std::vector<std::vector<uint8_t>>> shown;
            std::chrono::steady_clock::time_point rulesRebuilt;
            double rulesWait = 0.0;
            // T7: changes the grass reads: the weights' uploads, and where the ground and the layers
            // changed since it last looked (metres from the corner).
            uint64_t weightsVersion = 0;
            struct Area
            {
                float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
                [[nodiscard]] bool Empty() const { return x0 > x1; }
                void Add(float ax0, float az0, float ax1, float az1)
                {
                    x0 = std::min(x0, ax0);
                    z0 = std::min(z0, az0);
                    x1 = std::max(x1, ax1);
                    z1 = std::max(z1, az1);
                }
            };
            Area grassGround, grassLayers;
        };
        std::unordered_map<flecs::entity_t, TerrainOnGpu> m_terrainsOnGpu;
        nvrhi::TextureHandle m_weightStaging;   // T4b: a brush's part of a weight texture goes through this to its place
        std::unordered_map<flecs::entity_t, std::string> m_terrainRuleWarnings;
        // T4: a Terrain's rules made (again) from its fields; its weight textures made to fit.
        void RebuildTerrainRules(nvrhi::ICommandList* commandList, flecs::entity_t owner, TerrainOnGpu& gpu, ProjectContent& project);
        // Works out the dirty weights from `set`'s heights and uploads the layers that changed, each
        // with its painting (T4b) added; a layer only painted is uploaded without its rules re-run.
        void UpdateTerrainWeights(nvrhi::ICommandList* commandList, TerrainOnGpu& gpu, const TerrainTileSet& set);
        // Sends a layer's weights (every mip level) to its texture: just each level's changed rect
        // when that's small (a brush), through m_weightStaging; every level whole otherwise.
        void UploadWeights(nvrhi::ICommandList* commandList, nvrhi::ITexture* texture, const std::vector<std::vector<uint8_t>>& levels,
            const std::vector<SampleRect>& rects, int size);
        // Puts the weight textures in the Terrain's material's weight slots (its property block).
        void PatchTerrainWeightSlots(nvrhi::ICommandList* commandList, flecs::entity_t owner, const TerrainOnGpu& gpu);
        // Terrain T3: a Terrain's height steps changed (an Inspector drag, undo, a re-exported
        // heightmap): its heights made again and every tile rewritten in place, at most this often
        // while the change goes on (a drag), and once more when it stops.
        // The wait grows with how long the last one took (twice it), so a slow one doesn't stall
        // every frame; a terrain of 2049 samples a side or more, or one whose shader deforms (the
        // whole scene uploaded again), waits until the change has held still.
        static constexpr double kTerrainStepsInterval = 0.12;   // seconds
        static constexpr double kTerrainStepsSettle = 0.3;      // seconds held still
        static constexpr int kTerrainLiveResolution = 2049;
        struct PendingSteps
        {
            uint64_t key = 0;
            std::chrono::steady_clock::time_point since;
        };
        std::unordered_map<flecs::entity_t, PendingSteps> m_terrainStepsPending;
        std::unordered_map<flecs::entity_t, std::string> m_terrainWarnings;   // said once until they change
        // Writes one tile's vertices from `set` and builds its BLAS again; recorded in `written`.
        void WriteTerrainTile(const SculptedTile& tile, const TerrainTileSet& set, std::vector<const SculptedTile*>& written, bool& rebuilt);
        donut::math::float2 m_oceanCentre = { 0.f, 0.f };
        uint64_t m_appliedWaterSignature = 0;
        uint64_t m_pendingWaterSignature = 0;
        float m_waterSettle = 0.f;
        // A Cutout material's Alpha Clip changed in place while it has opacity micromaps (baked with the
        // old one): the meshes are uploaded again once it has held for a moment (a drag bakes once).
        bool m_micromapClipPending = false;
        float m_micromapClipSettle = 0.f;
        void FollowOcean();
        // Terrain T7 (decision 0009): each drawn Terrain's grass: its field (the clumps around the
        // camera), the meshes each type places per clump, and the pool of entities the clumps show in
        // (per type, slot x parts; hidden ones are scaled to nothing, so a clump coming or going only
        // moves an entity and the GPU scene isn't rebuilt).
        struct GrassOnGpu
        {
            GrassField field;
            struct Part
            {
                uint32_t mesh = UINT32_MAX;     // MeshTable index
                Transform local;
            };
            std::vector<std::vector<Part>> parts;               // per type
            std::vector<std::vector<flecs::entity_t>> pool;     // per type
            uint64_t kindsKey = 0;
            bool readsLayers = false;
            bool saidFull = false;
            float reach = 0.f;                                  // metres its rules read around a spot (curvature)
            uint64_t weightsVersion = 0;                        // the layers its Layer images show
            TerrainOnGpu::Area pendingLayers;                   // layers changed there since its images were made
            std::vector<std::shared_ptr<const HeightImage>> images;
            std::map<std::string, std::shared_ptr<HeightImage>> layers;   // a layer's id -> how much of it shows
            std::chrono::steady_clock::time_point rebuilt;
            double wait = 0.0;
            std::vector<std::chrono::steady_clock::time_point> oversized;   // per type: since when its pool is too big
            donut::math::float3 stillAt = { 0.f, 0.f, 0.f };                // the camera, since when it's stood there
            std::chrono::steady_clock::time_point stillSince;
            bool trees = false;                                 // T6b: the Terrain's `trees` (everywhere, no thinning), not its `grass`
            donut::math::float3 streamedAt = donut::math::float3(0.f);   // the camera's spot at the last update (GrassStreamsNow)
            std::chrono::steady_clock::time_point streamedWhen;
            bool making = true;                                 // tiles still to make at the last update
        };
        std::unordered_map<flecs::entity_t, GrassOnGpu> m_grass;
        std::unordered_map<flecs::entity_t, GrassOnGpu> m_trees;   // (T6b: placed as grass is)
        std::unordered_map<uint64_t, std::string> m_grassWarnings;   // (by Terrain, twice: grass and trees)
        void UpdateScatter(flecs::entity_t owner, GrassOnGpu& grass, const Terrain& terrain, TerrainOnGpu& gpu,
            const TerrainTileSet& set, const donut::math::float3& corner, const TerrainOnGpu::Area& ground,
            const TerrainOnGpu::Area& layers, std::chrono::steady_clock::time_point now);
        // Brings each Terrain's grass up to date with its fields, its ground and the camera
        // (ViewerGrass.cpp). Every frame, before the GPU scene.
        void UpdateGrass();
        void RebuildGrassKinds(flecs::entity_t owner, GrassOnGpu& grass, const Terrain& terrain, const TerrainOnGpu& gpu,
            const TerrainTileSet& set, bool layersOnly);
        void ApplyGrassChanges(flecs::entity_t owner, GrassOnGpu& grass, const donut::math::float3& corner,
            const std::vector<GrassChange>& changes);
        void ShrinkGrass(flecs::entity_t owner, GrassOnGpu& grass, const donut::math::float3& corner,
            std::chrono::steady_clock::time_point now, std::vector<GrassChange>& changes);
        static uint64_t GrassKindsKey(const Terrain& terrain, const TerrainOnGpu& gpu, bool trees);
        // Brush strokes since the last frame (terrain T2), and height steps changed (T3): the tiles
        // they touch get their new vertices and BLASes, and the TLAS is built again. Recorded on the
        // frame's command list.
        void UpdateSculptedTerrain();
        std::unordered_map<flecs::entity_t, Json::Value> m_waterLooks;   // each Water's settings as its tiles have them
        void UpdateWaterLooks();
        // Terrain (terrain T1): what its tiles were made from (TerrainSignature, added to the water's
        // in the same settle-then-rebuild), and its look as its tiles have it.
        [[nodiscard]] uint64_t TerrainSignature();
        [[nodiscard]] uint64_t MadeContentSignature();
        std::unordered_map<flecs::entity_t, Json::Value> m_terrainLooks;
        void UpdateTerrainLooks();
        bool m_copiesRequested = false;               // Deform D5: an upload with more Per Instance copies asked for
        uint32_t m_copiesGaveUpAt = UINT32_MAX;       // the entity count when that upload still came up short
        bool m_sceneLoaded = false;                   // the open scene is in m_document
        std::vector<flecs::entity_t> m_placements;    // stage floor and light, preview entries
        std::string m_openScene;                      // Assets-relative; empty only without a project
        bool m_unsaved = false;                       // the editor holds changes the file doesn't have
        bool m_switchingScene = false;                // OpenScene: the next rebuild drops them
        // Opening a scene in the editor, before its load (which holds the editor): a frame for the note, then
        // its textures and meshes listed (on a worker) and read in the background, the old scene drawn and
        // the editor answering meanwhile (2026-11-20: 1.1 s of a 2 s load was reading textures).
        enum class OpeningStep { None, Note, Listing, Reading };
        OpeningStep m_openStage = OpeningStep::None;
        struct SceneReads
        {
            std::vector<std::pair<std::string, TextureUse>> textures;   // (listed, not read ahead: AdvanceSceneOpen)
            std::vector<Guid> meshes;   // only those not in Cache/ yet (the rest are quick to read)
        };
        std::future<SceneReads> m_openListing;   // (declared after m_assets: waited for before it goes)
        std::vector<std::string> m_refreshAfterListing;   // RefreshAssetsNow's paths, while the listing reads the database
        void AdvanceSceneOpen();
        bool m_countPlainTextures = false;   // after a swap-in: CountPlainTextures
        void CountPlainTextures();
        bool m_reloadedWithEdits = false;
        size_t m_sceneFileHash = 0;                   // the scene file's text as last loaded or saved
        std::optional<SceneFileData> m_editsToKeep;   // during a reload from scratch
        // Game builds GB1: the scene Play was pressed in, while the game is in another one.
        struct PlayOrigin
        {
            std::string path;
            bool captured = false;                      // its state below taken (as the game left it)
            bool unsaved = false;
            size_t fileHash = 0;                        // (m_sceneFileHash: its file as last loaded or saved)
            std::optional<SceneFileData> edits;         // its unsaved changes
            std::unique_ptr<TerrainEditStore> terrains; // its terrains' unsaved sculpting and painting
        };
        std::optional<PlayOrigin> m_playOrigin;
        bool m_playSceneLoad = false;                 // the next rebuild is the game's load (play goes on)
        bool m_returningToOrigin = false;             // the next rebuild opens m_playOrigin again
        uint64_t m_playReturnGeneration = 0;
        void LoadPlayScene(const std::string& path);
        // Between scenes (Settling): the frame shown meanwhile, and what decides when it's done.
        void HoldFrame();
        void StartSettling();
        void UpdateSettling();   // after each frame drawn
        nvrhi::TextureHandle m_heldFrame;             // the window's (the Scene panel keeps its own picture)
        nvrhi::CommandListHandle m_holdCommandList;
        bool m_settling = false;
        bool m_grassMaking = false;                   // grass or trees still being placed (UpdateGrass)
        bool m_grassInSteps = false;                  // View > Debug > Measurements > Stream Grass in Steps
        uint32_t m_settleFrames = 0;
        std::chrono::steady_clock::time_point m_settleStart;
        uint64_t m_appliedLookVersion = 0;            // the document's LookVersion the render meshes match
        // Animation A2: the Animator, the skinned meshes' skeletons (from the last upload) and the clips
        // it plays (loaded when first asked for; forgotten when the project's files change).
        void UpdateAnimation(float seconds);
        ClipSource PlayableClip(const std::string& clipGuid);
        AnimationSystem m_animation;
        std::unordered_map<Guid, std::vector<Bone>> m_skeletons;
        std::unordered_map<Guid, std::vector<std::string>> m_shapes;   // their blend shapes' names
        std::unordered_map<Guid, HumanoidMap> m_humanoids;           // their body parts (A5)
        std::string m_previewClip;                                   // A6b: the clip scrubbed in the Inspector
        float m_previewTime = 0.f;
        int m_previewAge = 0;                                        // frames since it was last asked for
        std::unordered_set<Guid> m_skinnedMeshes;                   // every skinned mesh drawn (A3: Animated shown)
        bool m_stillSkinned = false;                                // one is drawn still (Animated off): HeldPoseSignature
        uint64_t HeldPoseSignature();
        // Particles P4: each Particle Emitter's Prefab (its mesh is made with the content).
        uint64_t ParticlePrefabSignature();
        struct LoadedClip
        {
            bool ok = false;
            ray::AnimationClip clip;
            std::vector<Bone> bones;
            std::string file;
            HumanoidMap humanoid;   // its file's body parts (A5)
            std::vector<MetaEvent> events;   // its events (A6b)
        };
        std::unordered_map<std::string, LoadedClip> m_clips;
        uint64_t m_clipsVersion = 0;                                // the assets version m_clips were loaded at
        const ProjectContent::ClipLocation* FindClipFile(const Guid& clip);
        // Animation A3: ray::Animator's clips by name (GameRuntime::ClipHooks).
        std::string FindClipByName(const std::string& name, const std::string& nearClip, std::string& error);
        bool ClipInfo(const std::string& guid, std::string& name, float& seconds);
        std::vector<ProjectContent::ClipChoice> m_listedClips;     // the clips sidecars list (a game's, or the editor's without importing)
        uint64_t m_listedClipsVersion = UINT64_MAX;
        std::unordered_set<std::string> m_clipNamesWarned;          // (a clip name several files have: said once)
        std::unordered_map<Guid, std::optional<ProjectContent::ClipLocation>> m_clipFiles;
        uint64_t m_clipFilesVersion = UINT64_MAX;
        std::vector<ProjectContent::ClipChoice> m_clipChoices;
        uint64_t m_clipChoicesVersion = UINT64_MAX;
        bool m_freezeCharacters = false;
        bool m_freezeWind = false;
        bool m_deformInTurn = true;   // (off: View > Debug > Measurements > Bend Swaying Copies Every Frame)
        bool m_swayEverywhere = false;
        float m_swayDistance = 0.f;   // the Wind's Sway Distance this frame (SceneWind)
        bool m_animationWasPlaying = false;
        std::unordered_map<Guid, MeshSummary> m_meshSummaries;     // the asset Inspector's (cleared when assets change)
        uint64_t m_meshSummariesVersion = 0;
        std::unordered_set<std::string> m_ownWrites;               // files the Inspector just wrote: changed quietly (no Console line per drag step)
        bool m_warnedFogs = false;                                  // said that more than one Height Fog is on
        bool m_warnedPosts = false;                                 // ... more than one of a post effect
        bool m_warnedWinds = false;                                 // ... more than one Wind
        bool m_warnedSuns = false;
        bool m_warnedSkies = false;
        bool m_quietUpdate = false;                                 // the next in-place update is for those only (no Console line)
        Guid m_previewGuid;                                         // the texture the Inspector shows
        uint64_t m_previewHash = 0;
        TexturePreview m_preview;
        // Mesh slot names from sidecars, for the Inspector (cleared when assets change).
        std::unordered_map<Guid, std::vector<std::string>> m_meshSlots;
        uint64_t m_meshSlotsVersion = 0;
        std::unique_ptr<SceneDocument> m_document;    // the open scene's prefabs and instances
        RenderVariants m_variants;
        bool m_tlasRebuildEveryFrame = false;   // (a measurement: not remembered)
        bool m_tlasForTracing = false;          // (a measurement: not remembered)
        bool m_freshCommandList = false;   // a scene switch: the frame's command list made again (its pools let go)
        uint64_t m_checkedStructure = UINT64_MAX;   // the documents' structure when the prefabs in use were last checked
        std::unique_ptr<SceneDocument> m_stageDocument;
        uint64_t m_appliedStageLookVersion = 0;
        std::optional<EditorCamera> m_cameraBeforeStage;
        bool m_frameStage = false;
        donut::math::box3 m_stageBounds = donut::math::box3::empty();
        bool m_texturesDirty = false;
        std::unordered_set<std::string> m_contentSources;   // the meshes, materials and textures drawn (UploadContent)
        std::filesystem::path m_assetsFolder;   // the engine's built-in assets (the editor's fonts)
        donut::math::box3 m_contentBounds = donut::math::box3::empty();

        EditorCamera m_camera;
        donut::math::uint2 m_viewportSize = { 0, 0 };    // 0: the whole window (no editor)
        nvrhi::TextureHandle m_viewportTexture;
        // Below 100% Resolution Scale: the picture stretched to the Scene view's size, which the panel's
        // copy and the selection outline read (m_viewportTexture can't be read while it's drawn into).
        nvrhi::TextureHandle m_stretched;
        nvrhi::FramebufferHandle m_stretchedFramebuffer;
        std::unique_ptr<PickPass> m_pick;
        std::unique_ptr<PickPass> m_surfacePick;         // placing on surfaces (a separate request, so clicks don't wait)
        std::optional<SurfaceQuery> m_surfaceRequest;
        uint64_t m_surfaceId = 0;                        // the query traced, and what it was traced with
        std::vector<donut::math::float3> m_surfaceOrigins, m_surfaceDirections;
        GpuScene* m_surfaceGpuScene = nullptr;
        std::vector<uint32_t> m_ignoreBits;              // the last ignore list, as bits, and what it was made for
        size_t m_ignoreKey = 0;
        GpuScene* m_ignoreScene = nullptr;
        uint64_t m_ignoreContent = 0;
        uint64_t m_surfaceContentVersion = 0;
        // A pick result turned into a hit (the instance only if the scene is still the one traced).
        PickHit MakeHit(const shader::PickResult& result, const donut::math::float3& origin, const donut::math::float3& direction,
            GpuScene* tracedIn, uint64_t tracedVersion);
        std::optional<donut::math::float2> m_pickRequest;
        uint64_t m_pickContentVersion = 0;               // the GPU scene the pick was traced in
        GpuScene* m_pickGpuScene = nullptr;
        // Each render mesh's material slot names, one per part (geometry), for the pick's answer.
        std::unordered_map<uint32_t, std::vector<std::string>> m_meshPartSlots;
        donut::math::float3 m_pickOrigin = { 0.f, 0.f, 0.f };       // the ray the pick traced
        donut::math::float3 m_pickDirection = { 0.f, 0.f, -1.f };
        uint64_t m_sceneGeneration = 0;
        std::unique_ptr<SelectionOutlinePass> m_outline;
        // Game UI (docs/plans/ui.md): the Screens' rectangles this frame, drawn over the picture; the
        // pictures their Images show, loaded once by GUID and content.
        std::unique_ptr<UiPass> m_ui;
        UiDrawList m_uiList;
        donut::math::float2 m_uiPixels = donut::math::float2(0.f);   // the size m_uiList was laid out at
        UiInteraction m_uiInteraction;     // the controls while playing (U3a)
        int m_uiStick[2] = { 0, 0 };       // the left stick's last step (U3b: one step per push)
        PictureRect m_uiArea;
        donut::math::float2 m_uiAreaScreen = { 0.f, 0.f };   // (what m_uiArea is a part of: the panel, or the window)
        float m_uiViewAspect = 0.f;
        std::unordered_map<std::string, std::shared_ptr<donut::engine::LoadedTexture>> m_uiTextures;
        // A project's own full-screen effect (post shaders): the pass, and the first Post Shader
        // component's shader number (-1: none) and settings as a property block.
        std::unique_ptr<class PostShaderPass> m_postShader;
        // The scene's Volumes (decision 0025, step 2): filled each frame, and their shaders as last resolved.
        std::unique_ptr<class VolumePass> m_volumes;
        void UpdateVolumes(const CameraState& camera, const SurfaceBlock& engine);
        struct PostShaderLook
        {
            bool made = false;
            Guid shaderGuid;
            Json::Value settings;
            uint32_t assetsVersion = 0, shadersVersion = 0;
            int shader = -1;
            SurfaceBlock block{};
        };
        PostShaderLook m_postShaderLook;
        std::unordered_map<uint64_t, PostShaderLook> m_volumeLooks;   // by entity
        float m_volumeReach = 0.f;       // the fog's grid's reach made for them, held steady
        bool m_warnedVolumes = false;
        const PostShaderLook& ResolvePostShader();
        // A shader's settings as its property block (its textures loaded): a Post Shader's, a Compute Pass's.
        // `what` names the component in warnings.
        void FillShaderLook(PostShaderLook& look, int shaderIndex, const Json::Value& settings, const char* what);
        // The project's own compute passes (decision 0024): every Compute Pass component on, run before
        // anything is drawn; each one's shader and settings worked out again only when they change.
        std::unique_ptr<class ComputePasses> m_computePasses;
        std::unordered_map<flecs::entity_t, PostShaderLook> m_computeLooks;
        SurfaceBlock m_computeBlock{};      // this frame's compute block (kComputeBlockOffset): what every shader's ComputeTexture reads
        std::vector<ComputeRun> m_computeRuns;  // this frame's (RunComputePasses), for the later points too
        float m_computeTime = 0.f, m_computeDeltaTime = 0.f;
        SurfaceBlock m_computeEngine{};
        // Before anything is drawn: works out this frame's passes, makes what they need, runs those
        // that run then. RunComputeStage runs the later points' (decision 0024).
        void RunComputePasses(uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight,
            const donut::math::float3& camera, float time, float deltaTime, const SurfaceBlock& engine);
        void RunComputeStage(ComputeFrame frame);
        // By instance, as the instance list is now: its object and what it hangs under, for TraceScene.
        nvrhi::IBuffer* ComputeObjects();
        nvrhi::BufferHandle m_computeObjects;
        const GpuScene* m_computeObjectsScene = nullptr;
        uint64_t m_computeObjectsVersion = 0;
        // The scene's Surface Effect (surface effects, 2026-11-26): the first Surface Effect component
        // that is on, its shader's number and settings as the block every pass that shades surfaces
        // reads after the engine's (kSurfaceEffectOffset); no effect: NoSurfaceEffectBlock.
        PostShaderLook m_surfaceEffectLook;
        const PostShaderLook& ResolveSurfaceEffect();
        SurfaceBlock m_surfaceEffectWritten = NoSurfaceEffectBlock();
        // The Fog's own Shader (decision 0025), the same way; `fog`: the one that counts, null with none.
        // Its block at kVolumeBlockOffset, as last written: the reference tracer starts again when it changes.
        PostShaderLook m_fogLook;
        const PostShaderLook& ResolveFogShader(const HeightFog* fog);
        SurfaceBlock m_fogBlockWritten{};
        // The Sky's block as last written to the scene's buffer (kSkyBlockOffset): the reference tracer
        // starts again when it changes.
        SurfaceBlock m_skyDetailWritten = NoSkyDetailBlock();
        bool m_warnedSurfaceEffects = false;
        bool m_postShaderDrawn = false;     // this frame: GetOutput is its picture
        bool m_warnedPostShaders = false;
        // U6c: the textures Screens draw into, by the texture asset's GUID. Each has a render target
        // (with smaller versions down to a pixel) that the materials' bindless index for that texture
        // is pointed at while a Screen shows on it; the texture's own picture is put back after.
        struct UiTextureTarget
        {
            nvrhi::TextureHandle target;
            std::vector<nvrhi::FramebufferHandle> levels;
            nvrhi::TextureHandle original;      // the texture's own picture
            int index = -1;                     // its bindless index
            UiDrawList list;
            uint64_t hash = 0;                  // of what was last drawn
            bool drawn = false;
            std::chrono::steady_clock::time_point when;
        };
        std::unordered_map<std::string, UiTextureTarget> m_uiTargets;
        void UpdateUiTextures();
        void CollectUiList(UiDrawList& list, uint32_t width, uint32_t height, const UiWorldView& view, const std::string* onTexture);
        // Texts with a Credits component (scene/UiComponents.h) given the game's credits, once one is
        // switched on: a built game's from its pack, the editor's worked out from the project (the assets the
        // game uses), then kept until an asset changes.
        void FillCredits();
        std::string m_creditsText;
        void DrawUiList(const UiDrawList& list, nvrhi::ITexture* target, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport);
        // Text's fonts, read once each (ui/UiText), and their letters' sheet.
        std::unique_ptr<UiFonts> m_uiFonts;
        // Lays out the Screens for a picture `width` x `height` and loads the pictures they want
        // (m_commandList open); then draws them into `target` or `framebuffer` at `viewport`.
        // `fovDegrees`: the picture's upright field of view, for UI that follows places in the world
        // (U6a); 0: no camera (the UI view while editing), and it stays where it is laid out.
        void PrepareUi(uint32_t width, uint32_t height, float fovDegrees);
    public:
        // Text the player copied or cut from a Text Field this frame (UI U6b), for whoever owns the
        // clipboard (the editor, the player) to put there; false: none.
        bool TakeUiCopied(std::string& text) { return m_uiInteraction.TakeCopied(text); }
    private:
        void DrawUi(nvrhi::ITexture* target, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport);
        std::vector<flecs::entity_t> m_outlined;
        std::vector<flecs::entity_t> m_colliderOutlined;
        bool m_colliderOutlineDirty = false;
        uint64_t m_outlinedVersion = 0;
        uint64_t m_outlineMaskVersion = UINT64_MAX;      // selection version the GPU mask holds
        uint64_t m_outlineMaskContent = UINT64_MAX;      // ...and GPU scene content version
        const GpuScene* m_outlineMaskScene = nullptr;
        uint32_t m_outlineThickness = 2;
        bool m_outlineEnabled = true;
        CameraState m_lastCamera = {};
        uint64_t m_lastRenderVersion = 0;
        uint32_t m_frameCounter = 0;
        uint32_t m_moveFrame = 0;   // (--camera-to: frames moved so far)
        // The fog spikes view's Console report (ReportFogSpike).
        void ReportFogSpike();
        uint64_t m_fogSpikeSerial = 0;
        std::chrono::steady_clock::time_point m_fogSpikeReported;

        std::unique_ptr<Profiler> m_profiler;
        std::unique_ptr<GpuMemory> m_gpuMemory;
        EngineStats m_stats;
        float m_statsTimer = 0.f;
        uint32_t m_framesSinceChange = 0;
    };
}
