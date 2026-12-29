// RayEngine - filming a camera path (View > Camera Path; docs/plans/video.md): the scene drawn one picture at a time at the film's size, its
// time going on by one picture's worth each, so the film plays smoothly however slowly it was made.
// Copyright (c) 2026 RayEngine contributors.

#include "Viewer.h"

#include "Screenshots.h"
#include "project/AssetMeta.h"   // ToUtf8
#include "render/LightingPass.h"
#include "render/PathTracePass.h"
#include "video/VideoWriter.h"

#include <chrono>
#include <ctime>
#include <donut/core/log.h>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        // Pictures made and thrown away at the first key before the film starts: the light, the denoiser's history and the exposure settle.
        // Time runs during them, so water, wind and smoke are already moving.
        constexpr int kSettlePictures = 60;
        // Final: a held moment's first frames are drawn and thrown away, so what is made a frame late (the shore's waves, the sun's light
        // through the water) is this moment's too; then nothing starts the picture over.
        constexpr uint32_t kMomentFrames = 2;
    }

    struct Viewer::RecordingState
    {
        RecordingAsk ask;
        std::unique_ptr<VideoWriter> writer;
        std::filesystem::path file;
        int next = -kSettlePictures - 1;     // the picture being drawn (below 0: settling)
        uint32_t total = 0;
        uint32_t made = 0;
        uint64_t drawnBefore = 0;            // m_framesDrawn at the last look
        std::chrono::steady_clock::time_point started;   // the first picture's
        EditorCamera camera;                 // the view's own, to go back to
        float fov = 50.f;
        uint2 panel = uint2(0u);
        RenderMode mode = RenderMode::RealTime;   // the view's own
        float resolutionScale = 1.f;
        // Final: the moment being added up.
        uint32_t frames = 0;                 // drawn of it, the thrown away ones too
        double samples = 0.0;                // each pixel's so far (a frame may trace one pixel in 4 to 256)
        bool done = false;

        // The Reference adding up a picture (not while the light settles: that's the real-time renderer).
        [[nodiscard]] bool Final() const { return ask.finalSamples > 0 && next >= 0; }
    };

    bool Viewer::FilmingFinal() const
    {
        return m_recording && m_recording->Final() && m_mode == RenderMode::Reference;
    }

    uint32_t Viewer::FilmFrameRate() const
    {
        return m_recording ? m_recording->ask.frameRate : 60u;
    }

    bool Viewer::CountFinalSamples()
    {
        RecordingState& state = *m_recording;
        // (Started over, by a new size or shaders just arrived: counted again from there.)
        if (m_pathTrace->GetAccumulatedFrames() <= 1)
            state.samples = 0.0;
        state.samples += 1.0 / (double(m_referencePacing.step) * m_referencePacing.step);
        state.done = state.frames >= kMomentFrames && state.samples >= double(state.ask.finalSamples) - 1e-6;
        return state.done;
    }

    void Viewer::SetViewLens(float fovDegrees)
    {
        if (m_settings.verticalFovDegrees == fovDegrees && m_camera.verticalFovDegrees == fovDegrees)
            return;
        m_settings.verticalFovDegrees = fovDegrees;
        m_camera.verticalFovDegrees = fovDegrees;
        if (m_pathTrace)
            m_pathTrace->ResetAccumulation();   // (the camera's place is compared each frame; its lens isn't)
    }

    void Viewer::PlaceView(const PathView& view)
    {
        m_camera.LookAt(view.eye, view.eye + view.forward * std::max(m_camera.Distance(), 1.f));
        SetViewLens(view.fieldOfView);
    }

    bool Viewer::ShowPathView(const PathView& view)
    {
        if (Playing() || m_recording)
            return true;   // (the game's camera, or the film's: the path waits)
        if (m_pathShown)
        {
            if (length(m_camera.Position() - m_pathShown->eye) > 1e-4f || length(m_camera.Forward() - m_pathShown->forward) > 1e-4f)
            {
                const float fov = m_pathShown->fovBefore;
                m_pathShown.reset();
                SetViewLens(fov);
                return false;
            }
        }
        else
        {
            if (m_isometric)
                SetIsometric(false);
            LeaveCameraView();
            m_pathShown = PathShown{ m_camera, m_settings.verticalFovDegrees, float3(0.f), float3(0.f) };
        }
        PlaceView(view);
        m_pathShown->eye = m_camera.Position();
        m_pathShown->forward = m_camera.Forward();
        return true;
    }

    void Viewer::LeavePathView()
    {
        if (!m_pathShown)
            return;
        const PathShown before = *m_pathShown;
        m_pathShown.reset();
        m_camera = before.before;
        SetViewLens(before.fovBefore);
        if (m_lighting)
            m_lighting->ResetHistory();
    }

    bool Viewer::StartRecording(RecordingAsk ask, std::string& error)
    {
        if (m_recording || m_photo)
        {
            error = m_photo ? "a photo is being taken" : "it's recording already";
            return false;
        }
        if (ask.keys.empty())
        {
            error = "the path has no keys: fly to a view and press Add Key";
            return false;
        }
        if (Loading())
        {
            error = "the scene is still loading";
            return false;
        }
        if (ask.finalSamples > 0 && !m_pathTrace)
        {
            error = "Final needs the Reference Path Tracer, which can't run here";
            return false;
        }
        if (ask.finalSamples == 0 && m_mode == RenderMode::Reference)
        {
            error = "the Reference renderer adds up one still picture: switch it off first (View > Reference Path Tracer), or set Quality to Final";
            return false;
        }
        const std::filesystem::path folder = VideoFolder();
        if (folder.empty())
        {
            error = "no Videos folder was found";
            return false;
        }
        const std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        auto state = std::make_shared<RecordingState>();
        state->ask = std::move(ask);
        const bool movie = state->ask.movie && CanWriteMovies();
        if (state->ask.movie && !movie)
            log::warning("Camera Path: this system can't make an MP4, so the film is saved as pictures.");
        const VideoFormat format{ state->ask.width, state->ask.height, state->ask.frameRate };
        std::filesystem::path file = ScreenshotFile(folder, state->ask.name.empty() ? "Film" : state->ask.name, local);   // (its name and date; the ending is ours)
        file.replace_extension(movie ? ".mp4" : "");
        state->writer = movie ? MakeMovieWriter(file, format, error) : MakePictureWriter(file, format, error);
        if (!state->writer)
            return false;
        state->file = file;
        state->total = PathFrames(PathSeconds(state->ask.keys), state->ask.frameRate);
        state->drawnBefore = m_framesDrawn;
        LeavePathView();
        LeaveCameraView();
        if (m_isometric)
            SetIsometric(false);
        state->camera = m_camera;
        state->fov = m_settings.verticalFovDegrees;
        state->panel = m_viewportSize;
        state->mode = m_mode;
        state->resolutionScale = m_resolutionScale;
        m_recording = std::move(state);
        m_viewportSize = uint2(m_recording->ask.width, m_recording->ask.height);
        if (m_recording->ask.finalSamples > 0)
        {
            SetResolutionScale(1.f);
            SetRenderMode(RealtimeMode());   // (the light settles in it, then the Reference takes over)
        }
        PlaceRecordingCamera();
        log::info("Camera Path: recording %u pictures at %u x %u, %u a second%s.", m_recording->total, m_recording->ask.width,
            m_recording->ask.height, m_recording->ask.frameRate,
            m_recording->ask.finalSamples > 0 ? (", " + std::to_string(m_recording->ask.finalSamples) + " samples a pixel").c_str() : "");
        return true;
    }

    void Viewer::PlaceRecordingCamera()
    {
        if (!m_recording)
            return;
        const float seconds = float(std::max(m_recording->next, 0)) / float(m_recording->ask.frameRate);
        PlaceView(PathViewAt(m_recording->ask.keys, seconds, m_recording->ask.easeEnds));
    }

    float Viewer::UpdateRecording()
    {
        RecordingState& state = *m_recording;
        DrawUnfocusedFor(5.0);   // (another window in front mustn't stop it)
        const bool drawn = m_framesDrawn != state.drawnBefore;
        state.drawnBefore = m_framesDrawn;
        // (Nothing drawn, or drawn while something was still on its way: the same moment again.)
        if (!drawn || m_preloading || m_settling || !ShaderWork().empty())
            return 0.f;
        if (state.Final())
        {
            if (m_mode != RenderMode::Reference)
            {
                EndRecording("the Reference Path Tracer was switched off", false);
                return 0.f;
            }
            if (!state.done)
            {
                if (state.made == 0 && state.frames == 0)
                    state.started = std::chrono::steady_clock::now();   // (the Reference's shaders may have taken minutes)
                ++state.frames;
                if (state.frames <= kMomentFrames)
                    m_pathTrace->ResetAccumulation();
                else
                    m_pathTrace->KeepAdding(true);
                return 0.f;
            }
        }
        if (state.next >= 0)
        {
            std::string error;
            bool size = true;
            const bool ok = ReadPicture([&](const uint8_t* pixels, uint32_t width, uint32_t height, size_t pitch) {
                size = width == state.ask.width && height == state.ask.height;
                return size && state.writer->Add(pixels, pitch, error);
            }, error);
            if (!ok)
            {
                EndRecording(size ? error : "the picture came out at another size", false);
                return 0.f;
            }
            ++state.made;
        }
        ++state.next;
        if (state.next == 0)
            state.started = std::chrono::steady_clock::now();
        if (state.next >= int(state.total))
        {
            EndRecording("", false);
            return 0.f;
        }
        if (state.Final())
        {
            m_pathTrace->KeepAdding(false);
            if (state.next == 0)
            {
                SetRenderMode(RenderMode::Reference);
                m_resetPostExposure = true;   // (measured on its first picture, not carried over from the real-time one's)
            }
            m_pathTrace->ResetAccumulation();
            state.frames = 0;
            state.samples = 0.0;
            state.done = false;
        }
        PlaceRecordingCamera();
        return 1.f / float(state.ask.frameRate);
    }

    Viewer::RecordingProgress Viewer::RecordingSoFar() const
    {
        RecordingProgress progress;
        if (!m_recording)
            return progress;
        progress.made = m_recording->made;
        progress.total = m_recording->total;
        if (m_recording->Final())
        {
            progress.samplesWanted = m_recording->ask.finalSamples;
            progress.samples = m_recording->frames > kMomentFrames ? std::min(uint32_t(m_recording->samples), progress.samplesWanted) : 0u;
        }
        if (m_recording->made >= (m_recording->Final() ? 1u : 5u))
        {
            const float taken = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_recording->started).count();
            progress.secondsLeft = taken / float(m_recording->made) * float(m_recording->total - m_recording->made);
        }
        return progress;
    }

    void Viewer::StopRecording()
    {
        if (m_recording)
            EndRecording("", true);
    }

    void Viewer::EndRecording(const std::string& why, bool stopped)
    {
        const std::shared_ptr<RecordingState> state = std::exchange(m_recording, nullptr);
        RecordingResult result;
        result.pictures = state->made;
        result.stopped = stopped;
        result.error = why;
        // (Stopped before the first picture: nothing worth keeping. An MP4 with none in it can't be finished.)
        std::string finish;
        const bool finished = state->made > 0 && state->writer->Finish(finish);
        state->writer.reset();
        if (finished)
            result.file = state->file;
        else
        {
            if (result.error.empty() && state->made > 0)
                result.error = finish;
            std::error_code ec;
            std::filesystem::remove(state->file, ec);   // (a file that can't be played, or an empty folder)
        }
        // The view, its lens and the panel's size as they were; the game's camera takes over again by itself.
        m_camera = state->camera;
        SetViewLens(state->fov);
        m_viewportSize = state->panel;
        m_viewportShrink = true;
        if (state->ask.finalSamples > 0)
        {
            m_pathTrace->KeepAdding(false);
            SetRenderMode(state->mode);
            SetResolutionScale(state->resolutionScale);
            m_resetPostExposure = true;
        }
        if (m_lighting)
            m_lighting->ResetHistory();
        if (!result.error.empty())
            log::warning("Camera Path: the film stopped after %u of %u pictures: %s.", state->made, state->total, result.error.c_str());
        else if (state->made > 0)
            log::info("Camera Path: filmed %u pictures: %s", state->made, ToUtf8(state->file).c_str());
        m_recordingResult = std::move(result);
    }
}
