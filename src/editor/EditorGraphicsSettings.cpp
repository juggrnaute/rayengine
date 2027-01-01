// RayEngine - Edit > Graphics Settings (2026-11-01): the editor's own (the denoiser) and every setting a game's graphics settings hold (GameGraphics, ray::Graphics), as this
// computer uses them in the editor, each with what it costs now (its Stats timing and its memory).
// The one place for them: View's Renderer, Denoiser and Quality menus went (2026-11-01; the
// reference path tracer a checkbox in View, View > Reference Path Tracer).
// Remembered with the panel layout, per project.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/GraphicsHelp.h"
#include "render/DlssMath.h"
#include "stats/EngineStats.h"
#include "stats/TimingGroups.h"

#include <imgui_internal.h>   // MarkIniSettingsDirty: remembered with the layout

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // A GPU timing's milliseconds, averaged over the last second; negative when it isn't running.
        double TimingMs(const Profiler& profiler, const char* name)
        {
            const Profiler::Timing* timing = profiler.FindGpuTiming(name);
            return timing && profiler.IsRecent(*timing) ? timing->smoothed : -1.0;
        }

        // A Stats group's total (TimingGroups.h); negative when nothing in it is running.
        double GroupMs(const Profiler& profiler, TimingGroup wanted)
        {
            std::vector<TimingRow> rows;
            for (const Profiler::Timing* timing : profiler.GpuTimes())
                rows.push_back({ timing->name, timing->smoothed, profiler.IsRecent(*timing) });
            for (const TimingGroupRows& group : GroupTimings(rows))
                if (group.group == wanted)
                    return group.anyRecent ? group.total : -1.0;
            return -1.0;
        }

        std::string Ms(double ms)
        {
            char text[32];
            std::snprintf(text, sizeof(text), "%.2f ms", ms);
            return text;
        }
    }

    void Editor::SetResolutionPref(uint32_t mode)
    {
        m_prefs.resolution = int(std::min(mode, 3u));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetResolutionScalePref(uint32_t percent)
    {
        m_prefs.resolutionScale = int(std::clamp(percent, kMinResolutionScale, 100u));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetBouncesPref(uint32_t bounces)
    {
        m_prefs.bounces = int(std::min(bounces, 4u));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetLightSamplesPref(uint32_t samples)
    {
        m_prefs.lightPicking = int(ClampedLightSamples(samples));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetFogQualityPref(uint32_t quality)
    {
        m_prefs.fogQuality = int(std::min(quality, 3u));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetMutedPref(bool muted)
    {
        m_prefs.muted = muted;
        m_viewer.SetSoundMuted(muted);
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::SetTextureQualityPref(uint32_t quality)
    {
        m_prefs.textureQuality = int(std::min(quality, 2u));
        ImGui::MarkIniSettingsDirty();
    }

    void Editor::DrawGraphicsSettings()
    {
        if (!m_prefs.graphicsSettings)
            return;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        // The height fits every row, every frame (2026-12-20: "the bottom of the window was clipping a bit"): 0 on
        // an axis is ImGui's fit to the contents; the width stays as dragged.
        ImGui::SetNextWindowSize(ImVec2(m_graphicsSettingsWidth > 0.f ? m_graphicsSettingsWidth : 760.f * m_scale, 0.f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(560.f * m_scale, 0.f), ImVec2(FLT_MAX, FLT_MAX));
        bool open = true;
        const bool shown = ImGui::Begin("Graphics Settings", &open, ImGuiWindowFlags_NoCollapse);
        m_graphicsSettingsWidth = ImGui::GetWindowWidth();
        if (!open)
        {
            m_prefs.graphicsSettings = false;   // (closed: remembered)
            ImGui::MarkIniSettingsDirty();
        }
        if (!shown)
        {
            ImGui::End();
            return;
        }
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("This computer's graphics settings in the editor: the same list a game's settings page changes "
                               "(ray::Graphics), remembered for this project here and not saved in the scene. What players start "
                               "with is in File > Build Settings > Graphics. Hover a choice for what it does; the right-hand column "
                               "is what it costs now (the Stats panel's timings, and video memory).");
        ImGui::PopTextWrapPos();
        const bool gameOwns = m_viewer.GameChangedGraphics();
        if (gameOwns)
            ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1.f), "The game set its own graphics settings while playing: yours are back on Stop.");

        const Profiler& profiler = m_viewer.GetProfiler();
        const GameGraphics defaults = m_viewer.GraphicsDefaults();
        const uint2 view = m_viewer.ViewportSize();
        const uint2 render = m_viewer.RenderSize();
        const float controlWidth = 240.f * m_scale;
        if (ImGui::BeginTable("graphics", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Setting", ImGuiTableColumnFlags_WidthFixed, 130.f * m_scale);
            ImGui::TableSetupColumn("Choice", ImGuiTableColumnFlags_WidthFixed, controlWidth + 12.f * m_scale);
            ImGui::TableSetupColumn("Costs now", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            auto row = [&](const char* name) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(controlWidth);
            };
            auto cost = [&](const std::string& text) {
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(text.c_str());
            };
            auto section = [&](const char* name) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Spacing();
                ImGui::TextDisabled("%s", name);
            };

            // In the editor only (2026-11-01: View's Denoiser moved here; the Reference Path
            // Tracer a checkbox in View): a game always runs ReSTIR, denoised.
            section("In the editor only");
            // The denoiser (2026-11-01): the editor's choice; a game takes DLSS-RR where it runs.
            {
                row("Denoiser");
                const bool on = m_viewer.Denoiser();
                const bool rr = m_viewer.UsingDlssRR();
                const bool rrAvailable = m_viewer.DlssRRAvailable();
                // RayDenoiser (raydenoiser-engine): our own, where its network is loaded and the driver runs it.
                const bool rd = m_viewer.UsingRayDenoiser();
                const bool rdAvailable = m_viewer.RayDenoiserAvailable();
                // (The third: the installed denoiser plugin, by its own name; none installed, no third row.)
                const std::string pluginName = m_viewer.DenoiserPluginName();
                const char* names[] = { "None", "RayDenoiser", pluginName.c_str() };
                const int count = pluginName.empty() ? 2 : 3;
                const int current = !on ? 0 : rd ? 1 : rr ? 2 : 0;
                if (ImGui::BeginCombo("##denoiser", names[current]))
                {
                    for (int d = 0; d < count; ++d)
                    {
                        ImGui::BeginDisabled((d == 1 && !rdAvailable) || (d == 2 && !rrAvailable));
                        if (ImGui::Selectable(names[d], d == current))
                        {
                            m_viewer.SetDenoiser(d != 0);
                            if (d == 1)
                                m_viewer.SetRayDenoiser(true);
                            else if (d == 2)
                            {
                                m_viewer.SetRayDenoiser(false);
                                m_viewer.SetDlssRR(true);
                            }
                        }
                        ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        {
                            const std::string rdTip = "RayDenoiser: the engine's own denoiser (the default where no plugin is installed): " +
                                m_viewer.RayDenoiserStatus() + ".";
                            ImGui::SetTooltip("%s", d == 0 ? "The raw image, noisy: for seeing what the renderer makes before denoising."
                                : d == 1 ? rdTip.c_str()
                                : m_viewer.DlssRRStatus());
                        }
                    }
                    ImGui::EndCombo();
                }
#ifdef __APPLE__
                ImGui::SetItemTooltip("Not a player's setting: a game uses MetalFX, the denoiser built into macOS, wherever it runs "
                                      "(macOS 26 or later). Where it can't, the picture stays noisy: the list's tooltips say why.");
#else
                ImGui::SetItemTooltip("Not a player's setting: a game takes an installed denoiser plugin where it can run, else RayDenoiser where it runs. "
                                      "Where neither can run (RayDenoiser needs its network file and a graphics driver with Shader "
                                      "Model 6.10), the picture stays noisy: the list's tooltips say why.");
#endif
                DrawPluginInstallOffer();
                // (RayDenoiser's checks and tuning, folded away (2026-12-08: "hide all those checkbox and slider settings
                // for now"): development's, not a user's; they keep whatever they were set to.)
                // (Shown only with --developer-menus, 2026-12-13: hidden for the release.)
                if (rd && m_developerMenus && ImGui::TreeNode("Development checks"))
                {
                    bool trust = m_viewer.RayDenoiserTrustShown();
                    if (ImGui::Checkbox("Show where history is trusted", &trust))
                        m_viewer.ShowRayDenoiserTrust(trust);
                    ImGui::SetItemTooltip("RayDenoiser: the picture replaced by where last frame's picture is used (white) and "
                                          "where it starts fresh (black: newly uncovered, off screen, or the depth changed).");
                    // Checks for the flicker (Fable's review, 2026-12-04): which part of the loop makes it.
                    uint64_t tests = m_viewer.RayDenoiserTests();   // (bits 32 on: the moving-caster rule's settings)
                    float hold = m_viewer.RayDenoiserHold();
                    bool changed = false;
                    auto flag = [&](const char* label, uint64_t bit, const char* tip) {
                        bool v = (tests & bit) != 0;
                        if (ImGui::Checkbox(label, &v))
                        {
                            tests = v ? (tests | bit) : (tests & ~bit);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("%s", tip);
                    };
                    flag("Check: no history", 1u, "RayDenoiser denoises every frame on its own, as at a cut: if it flickers the "
                                                   "same, it isn't using last frame's picture.");
                    flag("Check: no memory", 2u, "Its memory channels read as zero: if the flicker calms, they feed it back.");
                    flag("Check: exposure frozen", 4u, "Its brightness scale held where it is: if the flicker calms, the scale "
                                                       "pumps.");
                    flag("Check: plain depth test", 16u, "A network trained with the four-pixel depth test: the plain one instead. "
                                                         "If ghosting at edges goes, the looser test lets old surfaces through.");
                    flag("Check: depth test, half must agree", 32u, "The four-pixel depth test passing only where at least half "
                                                                    "of the blend's weight agrees, not any of it: between the "
                                                                    "plain test (shimmering edges) and the loose one (ghosting "
                                                                    "foliage).");
                    flag("Check: depth test, trust by share", 64u, "The four-pixel depth test's trust as the share of the "
                                                                   "blend's weight that agrees (0 to 1), not all or nothing: "
                                                                   "a pixel half on a leaf keeps half as much history.");
                    flag("Check: blend in linear light", 128u, "Last frame's picture and this frame's mixed in linear light, "
                                                                "not along the curve the network works in. That curve bends "
                                                                "like a log, so mixing noisy values on it reads darker, the "
                                                                "noisier the colour channel the more: a tint in dim areas.");
                    flag("Check: sharper history fetch", 256u, "Last frame's picture moved into place with a cubic over 4 x 4 "
                                                                "pixels, not a blend of the nearest four, which softens it a little "
                                                                "every frame even with the camera still. The network wasn't trained "
                                                                "with it: if the picture gets crisper without new artefacts, a "
                                                                "training run with it is worth doing.");
                    flag("Check: network blind to its history", 512u, "The network makes each frame's estimate from that frame "
                                                                        "alone, never seeing last frame's picture or its own "
                                                                        "memory; only the blend over frames keeps the past. If a "
                                                                        "still view stops drifting in slow blotches, they were "
                                                                        "the network's own errors coming back through its "
                                                                        "history. Networks trained this way have it always on.");
                    flag("Check: unfused passes", 8192u, "The exposure and the network's input are made straight from the "
                                                         "renderer's images. This brings back the pass that copied them "
                                                         "into a buffer first (about 0.1 ms slower), to compare: the picture "
                                                         "should not change at all.");
                    flag("Check: no keep when still", 4096u, "A network that blends keeps more of last frame's picture the longer "
                                                             "a pixel hasn't moved (up to about 200 frames averaged), which "
                                                             "calms the slow crawl of a still view in dim bounce light. This "
                                                             "turns that off, to compare.");
                    flag("Check: history at the jitter's shift (the old way)", 16384u, "A network trained on the jittered "
                                                                   "samples: last frame's picture fetched shifted by the "
                                                                   "jitter's change, between pixels, as before 2026-12-13, so "
                                                                   "a still view's history is smoothed again every frame (the "
                                                                   "painted look of foliage's light). To compare.");
                    flag("Check: water's reflection over the seabed (the old way)", 65536u, "Where water or glass is seen "
                                                                   "first, its reflection is divided out with what the "
                                                                   "water reflects as well as the surface under it. This "
                                                                   "divides by the surface under it alone, as before "
                                                                   "2026-12-13: the reflection read far too bright, and "
                                                                   "trees in front of it glowed. To compare.");
                    flag("Check: uncovered pixels keep old history (the old way)", 262144u, "Where something moves away and "
                                                                   "uncovers what was behind it, the uncovered pixels start "
                                                                   "afresh. This lets them take the moving object's history "
                                                                   "again, as before 2026-12-14: a trail in its colour along "
                                                                   "its outline. To compare.");
                    flag("Check: glass keeps old history (the old way)", 131072u, "Glass and water hand RayDenoiser the depth "
                                                                   "of what is behind them, so it could not see a glass "
                                                                   "object arrive or leave. It is now told how far the first "
                                                                   "glass is, and starts those pixels afresh. This turns that "
                                                                   "off, as before 2026-12-14: a glass ball moving over water "
                                                                   "leaves a ghost of itself. To compare.");
                    flag("Check: no short average", 524288u, "RayDenoiser keeps a short average of the last few frames beside "
                                                             "its long one. Where the two are further apart than the "
                                                             "picture's own frame-to-frame wobble, the light there has "
                                                             "changed, and it keeps less of the long one for a few frames, "
                                                             "so a light or a shadow that changes settles quickly. This turns "
                                                             "that off: changes of light take a second or two to settle on a "
                                                             "still view. To compare.");
                    {
                        // (The short average's rule and band while they're tuned: Tests' bits 28 to 31, Frame.hlsl.)
                        int frames = int((tests >> 28) & 3u), band = int((tests >> 30) & 3u);
                        if (ImGui::Combo("Short average", &frames, "8 frames, noise over 32\0002 frames (2026-12-20)\0008 frames (before that)\0004 frames\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 28)) | (uint64_t(frames) << 28);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("How many frames the short average covers, and how a pixel's usual noise is measured. "
                                              "The first, the default: 8 frames, against the noise of the last 32. The others measure "
                                              "the noise over the short average's own frames, as before 2026-12-25: at 2 frames "
                                              "shadows clear fast and patches of a still view in bounce light may jump; at 8 it's calm "
                                              "and shadows linger. To compare, with the summed surprise below off: with it on, the "
                                              "first is used whatever is picked.");
                        if (ImGui::Combo("Short average's band", &band, "Its own\0000.5 wobble\0001 wobble\0002 wobbles\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 30)) | (uint64_t(band) << 30);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("How far the long average may sit from the short one before less of it is kept, in "
                                              "the estimate's own frame-to-frame wobbles. Narrower: less lag left, more grain on "
                                              "a still view.");
                        // (The summed surprise beside it, to look at: bits 36 and 37, Frame.hlsl's SurpriseRule.)
                        const int kept = int((tests >> 36) & 3u);   // (0 and 2 quick, 1 calm, 3 off)
                        int surprise = kept == 1 ? 1 : kept == 3 ? 2 : 0;
                        if (ImGui::Combo("Check: summed surprise", &surprise, "Quick\0Calm\0Off (the short average alone)\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 36)) | (uint64_t(surprise == 2 ? 3 : surprise) << 36);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("Added to the short average, for changes of light on a still view too faint for it to "
                                              "catch. Each frame it notes how far the new light lands from what it expected, "
                                              "against the pixel's usual noise, and adds that up: noise cancels out, a change keeps "
                                              "growing until the old light is let go. Faint changes should clear sooner. Calm: slower to "
                                              "let go, less likely to jump. Quick, the default: the reverse. Only on pixels that aren't moving. "
                                              "Where history is trusted, with the still count shown: orange where it let go. To compare.");
                        // (The inside of a moving shadow: bits 38 and 39, Frame.hlsl's InsideFrames.)
                        int insideKeeps = int((tests >> 38) & 3u);
                        if (ImGui::Combo("Check: inside moving shadows", &insideKeeps, "8 frames\0004 frames\00016 frames\0Half a frame (the old way)\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 38)) | (uint64_t(insideKeeps) << 38);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("How much of the past is kept deep inside a moving object's shadow, where the light has been "
                                              "stopped for several frames running and little is changing. 8 frames is the default. Half a frame: noisy. "
                                              "More: calmer, and slower to follow changes in the light bounced into it. Its edges, and "
                                              "where it has just left, are as before. Where history is trusted, with the still count shown: "
                                              "pink where this holds, cyan where it doesn't. To compare.");
                    }
                    {
                        // (The network's 8-bit kernel, to time: bits 40 to 42, RayDenoiserNetwork::Kernel.)
                        int kernel = int((tests >> 40) & 7u);
                        if (ImGui::Combo("Check: network kernel", &kernel, "The quickest for each layer\0Older\0Faster, 8 rows x 16 channels\0Faster, 4 rows x 16 channels\0Faster, 8 rows x 32 channels\0Registers, 8 rows x 16 channels\0Registers, 4 rows x 16 channels\0Registers, 8 rows x 32 channels\0"))
                        {
                            tests = (tests & ~(uint64_t(7) << 40)) | (uint64_t(kernel) << 40);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("Which version of the code runs RayDenoiser's network. The picture is the same with each; the "
                                              "time may not be: compare RayDenoiser's network in Stats. --raydenoiser-kernels times them all. Registers: only where the card allows it (the log says); else the first.");
                    }
                    {
                        // (The light coupling: bits 43 and 44, RayDenoiserCouples.)
                        int coupling = int((tests >> 43) & 3u);
                        if (ImGui::Combo("Check: light coupling", &coupling, "As the network was trained\0On\0Off\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 43)) | (uint64_t(coupling) << 43);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("The broad brightness and colour of the light are taken from the noisy light itself, and only its "
                                              "detail from RayDenoiser's network, so the network's own broad errors (a room too bright, warm light "
                                              "gone grey) go. A network trained this way needs it, as the one the engine ships does: Off "
                                              "looks wrong for it, and On for one that wasn't. To see its time, compare Denoiser (RayDenoiser) in Stats with it on and off. To compare.");
                    }
                    flag("Check: depths from the full inputs", 33554432u,
                         "RayDenoiser keeps each pixel's depth in a small buffer of its own, for the next frame's test of "
                         "whether the history still belongs to the same surface. This reads them from the large buffer of last "
                         "frame's inputs instead, as before, to compare the packing's time in Stats. The picture is the same.");
                    flag("Check: network input as halves", 67108864u,
                         "RayDenoiser writes its network's input a byte a value, rounded exactly as the network's first layer "
                         "would round it on reading, so half as much is written and read. This writes it at twice the "
                         "precision, as before, to compare the packing's and the network's time in Stats. The picture should "
                         "look the same (one later layer that reads the input again rounds it a second time).");
                    flag("Check: history moved while packing (the old way)", 134217728u,
                         "RayDenoiser moves last frame's picture to where each pixel is now in the same pass that blends it in, "
                         "so nothing is handed between its passes. This moves it while packing the network's input, as before, "
                         "to compare the packing's and the picture's time in Stats. The picture is the same.");
                    flag("Check: still pixels use the depth tests (the old way)", 2097152u,
                         "RayDenoiser drops a pixel's history where its depth doesn't match last frame's, which is how it tells "
                         "that something was uncovered. A pixel that is still, with nothing round it moving last frame either, "
                         "keeps its history whatever the depths say: foliage smaller than a pixel failed the test every frame "
                         "with nothing moving (the jitter lands on one leaf, then on another or on what's behind) and stayed "
                         "grainy. This puts the tests back for those pixels, as before 2026-12-18, to compare.");
                    flag("Check: trust view shows the still count", 1048576u,
                         "With Show where history is trusted on: how many frames running each pixel has counted as still, "
                         "black at none to white at 100, which is what lets a still pixel keep a long average. Where "
                         "something set the count back this frame, a colour says what: red the depth test, magenta no "
                         "matching pixel where the history is fetched, blue the pixel counted as moving, green the short "
                         "average, cyan the moving-caster rule, pink the inside of a moving shadow, yellow off the screen.");
                    flag("Check: still pixels ask only what was moving (the old way)", 4194304u,
                         "A still pixel keeps its history past the depth test where nothing has changed. RayDenoiser asks its "
                         "own ray: the camera's jitter repeats, so with the view still each pixel's ray is the one it cast a "
                         "round of the jitter ago, and nothing has changed along it only if it finds the same depth. So an "
                         "object switched on or off, or one that starts to move or is dragged, starts afresh at once and "
                         "doesn't show through or leave its outline. This asks only what was moving last frame, as before "
                         "2026-12-20, to compare: switch an object on in front of a plain wall, or drag one.");
                    flag("Check: uncovered pixels start their average at once (the old way)", 8388608u,
                         "A wall is a little brighter right beside an object close in front of it, and that strip is what a moving "
                         "object uncovers each frame. RayDenoiser keeps next to nothing there for a few frames (as long as "
                         "Moving caster's mark lasts, below), so the average starts once the object is clear; and where an "
                         "object's foot leaves the ground, which the depth test can't tell from the object, that ground starts "
                         "afresh too. This turns both off, as before 2026-12-20, to compare: a line is left where the object's "
                         "edge was, each frame, and stripes of speckle where it stood on the ground.");
                    flag("Check: no moving-caster rule", 16777216u,
                         "The renderer tells RayDenoiser, pixel by pixel, where the light was stopped by an object that moved "
                         "this frame. There a shadow is arriving, crossing or has just left, and RayDenoiser keeps very little "
                         "of the past for a few frames, so a moving object's shadow doesn't trail. This turns that off, to "
                         "compare. (Objects that only bend, like grass in wind, don't count; a moved light is the short "
                         "average's job.)");
                    {
                        // (The rule's settings while they're tuned: bits 32 to 35, RayDenoiserTemporal::SetTests. They were bits 20 to
                        // 23 until 2026-12-20, two of them also the two checks above: picking a length ticked a check.)
                        int frames = int((tests >> 32) & 3u), restart = int((tests >> 34) & 3u);
                        if (ImGui::Combo("Moving caster's mark lasts", &frames, "4 frames\0001 frame\0002 frames\0008 frames\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 32)) | (uint64_t(frames) << 32);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("How long a pixel stays marked after the last ray a moving object stopped. Longer: "
                                              "soft shadows' edges, which only some frames' rays catch, are covered without gaps, "
                                              "and a wider strip behind a moving shadow shows grain.");
                        if (ImGui::Combo("Moving caster keeps", &restart, "Half a frame\000Nothing\0001 frame\0002 frames\0"))
                        {
                            tests = (tests & ~(uint64_t(3) << 34)) | (uint64_t(restart) << 34);
                            changed = true;
                        }
                        ImGui::SetItemTooltip("How much of the past a marked pixel keeps, as frames averaged. Less: no trail at "
                                              "all and more grain under a moving shadow; more: calmer, a faint trail.");
                    }
                    flag("Check: the other keep", 32768u, "A network that blends: how much of last frame's picture to keep "
                                                          "is the network's own, learned choice, or, for a network trained "
                                                          "with it, a simple rule (a running average of the pixel's "
                                                          "history). This swaps to the other one, to compare. Keep when "
                                                          "still works as before either way.");
                    flag("Check: fine detail from this frame", 1024u, "A network that blends: the picture takes only the broad, "
                                                                      "blurred part of the light from the blend over frames; "
                                                                      "the fine part comes from this frame's estimate. Averaging "
                                                                      "jittered frames smooths away detail finer than a rendered "
                                                                      "pixel: if leaves get crisper below Native (with a fine "
                                                                      "grain, untrained), that was the blur. Networks trained "
                                                                      "this way have it always on.");
                    flag("Check: fine detail, wider", 2048u, "The same with the blend giving a broader part only (a blur twice "
                                                             "as wide): more of the picture from this frame, more grain.");
                    bool enlargePicture = m_viewer.RayDenoiserEnlargePicture();
                    if (ImGui::Checkbox("Check: enlarge the blended picture", &enlargePicture))
                        m_viewer.SetRayDenoiserEnlargePicture(enlargePicture);
                    ImGui::SetItemTooltip("Below Native, a network trained on the jittered samples: its picture after its own "
                                          "blend over frames goes to the enlarging, not its estimate before it: steady, smooth edges; "
                                          "on by default (off, its estimate flickers).");
                    int jitterCheck = int(m_viewer.RayDenoiserJitterCheck());
                    const char* jitterChecks[] = { "as the network was trained", "at the pixel centres", "FSR's flipped" };
                    ImGui::SetNextItemWidth(200.f);
                    if (ImGui::Combo("Check: enlarging's jitter", &jitterCheck, jitterChecks, 3))
                        m_viewer.SetRayDenoiserJitterCheck(uint32_t(jitterCheck));
                    ImGui::SetItemTooltip("Where the enlarging places RayDenoiser's samples. At the pixel centres: "
                                          "if a flicker stops, the jittered network's samples aren't where its jitter says. "
                                          "FSR's flipped: if FSR's flicker stops, its jitter was the wrong way round.");
                    ImGui::SetNextItemWidth(120.f);
                    if (ImGui::SliderFloat("Check: hold", &hold, 0.f, 0.99f, "%.2f"))
                        changed = true;
                    ImGui::SetItemTooltip("A fixed share of last frame's picture kept, where it's trusted, after the network: "
                                          "0.9 keeps about 10 frames. If 0.9 calms a still view, a learned share (the plan) "
                                          "should work; if it ghosts in motion, the share must be learned. Replaces a "
                                          "blending network's own share (0.95 at most): 0.98 keeps about 50 frames. 0: off.");
                    if (changed)
                        m_viewer.SetRayDenoiserTests(tests, hold);
                    float ageCap = m_viewer.RayDenoiserAgeCap();
                    ImGui::SetNextItemWidth(120.f);
                    if (ImGui::SliderFloat("History age cap", &ageCap, 1.f, 32.f, "%.0f frames"))
                        m_viewer.SetRayDenoiserAgeCap(ageCap);
                    ImGui::SetItemTooltip("A network that reads its history's age: the age held to this many frames, so it "
                                          "never holds as long as it would on an old history. Lower: fewer locked-in "
                                          "patterns and tints in dim areas, a little more noise. 32: off.");
                    float upscaleHistory = m_viewer.RayDenoiserUpscaleHistory();
                    ImGui::SetNextItemWidth(120.f);
                    if (ImGui::SliderFloat("Enlarging's history", &upscaleHistory, 1.f, 32.f, "%.0f frames"))
                        m_viewer.SetRayDenoiserUpscaleHistory(upscaleHistory);
                    ImGui::SetItemTooltip("RayDenoiser's own enlarging (not FSR): how many frames it keeps itself, after "
                                          "RayDenoiser's own history. Fewer: less ghosting and smearing in motion, a little "
                                          "less smoothing of edges. 1: none (each frame enlarged alone). Default 16.");
                    // The enlarging itself (2026-12-06): AMD's upscaler, to see how much of Performance's blur and
                    // ghosting a top-quality upscaler fixes with no training.
                    const bool fsr = m_viewer.FsrAvailable();
                    int enlarger = fsr ? int(m_viewer.RayDenoiserEnlarger()) : 0;
                    const char* enlargers[] = { "RayDenoiser's own", "AMD FSR 3.1 (default)" };
                    ImGui::SetNextItemWidth(160.f);
                    if (ImGui::Combo("Enlarging", &enlarger, enlargers, fsr ? 2 : 1))
                        m_viewer.SetRayDenoiserEnlarger(uint32_t(enlarger));
                    // (Here, before the sharpening: a tooltip goes with the control just drawn.)
                    const std::string fsrStatus = m_viewer.FsrStatus();
                    ImGui::SetItemTooltip("How RayDenoiser's picture is enlarged to the view and its edges smoothed over frames. At "
                                          "Native too, at the same size, for the smoothing (anti-aliasing), with a network trained "
                                          "for it, as the one that comes with the engine is. AMD FidelityFX Super Resolution 3.1 (the "
                                          "default where it runs: much less ghosting, a little slower; it ignores Enlarging's "
                                          "history), or RayDenoiser's own. FSR 3.1: %s.",
                                          fsr ? "available" : fsrStatus.c_str());
                    if (fsr && enlarger == 1)
                    {
                        float sharpening = m_viewer.RayDenoiserSharpening();
                        ImGui::SetNextItemWidth(120.f);
                        if (ImGui::SliderFloat("FSR sharpening", &sharpening, 0.f, 1.f, "%.2f"))
                            m_viewer.SetRayDenoiserSharpening(sharpening);
                        ImGui::SetItemTooltip("FSR 3.1's own sharpening of its picture, 0 to 1 (1, the default; 0: off). Higher: "
                                              "crisper textures and edges, and in the end halos and more visible noise.");
                    }
                    ImGui::TreePop();
                }
#ifdef __APPLE__
                const double fxMs = TimingMs(profiler, "Denoiser (MetalFX)");
                cost(fxMs >= 0.0 ? "MetalFX " + Ms(fxMs) : std::string("(in the game: MetalFX where it runs)"));
#else
                const double rrMs = TimingMs(profiler, "Denoiser (plugin)");
                const double rdMs = TimingMs(profiler, "Denoiser (RayDenoiser)");
                cost(rd && rdMs >= 0.0 ? "RayDenoiser " + Ms(rdMs)
                     : rrMs >= 0.0 ? "Plugin " + Ms(rrMs) : std::string("(in the game: a denoiser plugin where one runs, else RayDenoiser)"));
#endif
            }
            section("The game's settings (what a player can change)");
            // Display and vsync: the built game's only.
            row("Display");
            ImGui::TextDisabled("In the game only (it starts %s)", defaults.display == GameGraphics::Display::Windowed ? "windowed" : "full screen");
            ImGui::SetItemTooltip("Full screen or windowed is the built game's (its default in File > Build Settings > Graphics; a game's "
                                  "settings page changes it). The editor draws in its window.");
            cost("");
            row("Vsync");
            ImGui::TextDisabled("In the game only (it starts with vsync %s)", defaults.vsync ? "on" : "off");
            ImGui::SetItemTooltip("Waiting for the screen's refresh is the built game's. The editor draws without it, to show the frame time.");
            cost("");

            ImGui::BeginDisabled(gameOwns);
            // Resolution Scale: the picture's size, stretched to the view (2026-11-09).
            const uint2 picture = ResolutionScaledSize(m_viewer.ResolutionScale(), view.x, view.y);
            {
                row("Resolution Scale");
                int percent = int(m_viewer.ResolutionScale());
                if (ImGui::SliderInt("##resolutionScale", &percent, int(kMinResolutionScale), 100, "%d%%", ImGuiSliderFlags_AlwaysClamp))
                    SetResolutionScalePref(uint32_t((percent + 2) / 5 * 5));   // (in steps of 5)
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", ResolutionScaleHelp(m_viewer.ResolutionScale(), view.x, view.y).c_str());
                const double stretch = TimingMs(profiler, "Resolution Scale (stretch)");
                char text[128];
                std::snprintf(text, sizeof(text), "the picture %ux%u of %ux%u%s", picture.x, picture.y, view.x, view.y,
                    m_viewer.ResolutionScale() == 100 ? " (100%: the default)" : "");
                cost(stretch >= 0.0 ? std::string(text) + "; stretching it " + Ms(stretch) : std::string(text));
            }
            // Resolution.
            {
                row("Resolution");
                const bool applies = m_viewer.ResolutionApplies();
                const uint32_t current = applies ? uint32_t(m_viewer.GetQualityResolution()) : 0u;
                if (ImGui::BeginCombo("##resolution", QualityResolutionName(QualityResolution(current))))
                {
                    for (uint32_t m = 0; m < uint32_t(QualityResolution::Count); ++m)
                    {
                        std::string label = QualityResolutionName(QualityResolution(m));
                        if (m == uint32_t(QualityResolution::Balanced))
                            label += " (default)";
                        ImGui::BeginDisabled(!applies && m != 0);
                        if (ImGui::Selectable(label.c_str(), m == current))
                            SetResolutionPref(m);
                        ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            ImGui::SetTooltip("%s", ResolutionHelp(m, picture.x, picture.y, applies).c_str());
                    }
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", ResolutionHelp(current, picture.x, picture.y, applies).c_str());
                const Profiler::Timing& frame = profiler.Frame();
                char text[128];
                std::snprintf(text, sizeof(text), "rendering %ux%u of %ux%u; the frame %.2f ms", render.x, render.y, picture.x, picture.y,
                    frame.smoothed);
                cost(text);
            }
            // Bounces (0: no bounce light. One slider where there were a checkbox and a slider: the author,
            // 2026-11-25, "thats cleaner. one less setting").
            {
                row("Bounces");
                const bool fromCommandLine = m_viewer.BouncesFromCommandLine();
                int bounces = int(m_viewer.MaxBounces());
                ImGui::BeginDisabled(fromCommandLine);
                if (ImGui::SliderInt("##bounces", &bounces, 0, 4))
                    SetBouncesPref(uint32_t(bounces));
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", fromCommandLine ? "Set by --bounces on the command line." : BouncesHelp(uint32_t(bounces)).c_str());
                const double pt = TimingMs(profiler, "Bounce light");
                cost(pt >= 0.0 ? "Bounce light " + Ms(pt) + " (3 is the default)" : std::string(bounces == 0 ? "none (direct light only)" : ""));
            }
            // Light Picking (2026-12-20).
            {
                row("Light Picking");
                int step = int(LightSamplesStep(m_viewer.LightSamples()));
                const std::string shown = std::to_string(LightSamplesAt(uint32_t(step)));
                if (ImGui::SliderInt("##lightPicking", &step, 0, int(kLightSamplesSteps) - 1, shown.c_str()))   // (five stops, as Bounces')
                    SetLightSamplesPref(LightSamplesAt(uint32_t(step)));
                ImGui::SetItemTooltip("%s", LightSamplesHelp(LightSamplesAt(uint32_t(step))).c_str());
                const double picking = TimingMs(profiler, "Primary rays, light picking");
                cost(picking >= 0.0 ? "Light picking " + Ms(picking) : std::string());
            }
            // Fog Quality.
            {
                row("Fog Quality");
                const uint32_t current = m_viewer.FogQuality();
                if (ImGui::BeginCombo("##fogQuality", FogQualityName(current)))
                {
                    for (uint32_t q = 0; q < 4; ++q)
                    {
                        const std::string label = std::string(FogQualityName(q)) + (q == 2 ? " (default)" : "");
                        if (ImGui::Selectable(label.c_str(), q == current))
                            SetFogQualityPref(q);
                        ImGui::SetItemTooltip("%s", FogQualityHelp(q, render.x, render.y).c_str());
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("%s", FogQualityHelp(current, render.x, render.y).c_str());
                const double fog = GroupMs(profiler, TimingGroup::Fog);
                const uint64_t bytes = m_viewer.FogGridOnlyBytes();
                std::string text = fog >= 0.0 ? "Fog " + Ms(fog) : std::string("no fog now");
                if (bytes)
                    text += ", grid " + FormatBytes(bytes);
                text += "  (a Fog with its own Quality keeps it)";
                cost(text);
            }
            // Texture Quality.
            {
                row("Texture Quality");
                const uint32_t current = m_viewer.TextureQuality();
                if (ImGui::BeginCombo("##textureQuality", TextureQualityName(current)))
                {
                    for (uint32_t q = 0; q < 3; ++q)
                    {
                        const std::string label = std::string(TextureQualityName(q)) + (q == 0 ? " (default)" : "");
                        if (ImGui::Selectable(label.c_str(), q == current))
                            SetTextureQualityPref(q);
                        ImGui::SetItemTooltip("%s", TextureQualityHelp(q).c_str());
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("%s", TextureQualityHelp(current).c_str());
                cost("(video memory, not frame time: the Stats panel's Memory, Textures)");
            }
            ImGui::EndDisabled();

            ImGui::EndTable();
        }

        // Between this computer's and the game's defaults.
        ImGui::Spacing();
        ImGui::BeginDisabled(gameOwns);
        if (ImGui::Button("Use the Game's Defaults"))
        {
            SetResolutionPref(defaults.resolution);
            SetResolutionScalePref(defaults.resolutionScale);
            SetBouncesPref(defaults.bounces);
            SetLightSamplesPref(defaults.lightPicking);
            SetFogQualityPref(defaults.fogQuality);
            SetTextureQualityPref(defaults.textureQuality);
        }
        ImGui::SetItemTooltip("Sets these to what a player starts with (File > Build Settings > Graphics), to see the game as they will.");
        ImGui::SameLine();
        if (ImGui::Button("Make These the Game's Defaults"))
        {
            GameGraphics g = defaults;   // (display and vsync kept)
            const GameGraphics now = m_viewer.CurrentGraphics();
            g.resolution = now.resolution;
            g.resolutionScale = now.resolutionScale;
            g.bounces = now.bounces;
            g.lightPicking = now.lightPicking;
            g.fogQuality = now.fogQuality;
            g.textureQuality = now.textureQuality;
            m_viewer.SetGraphicsDefaults(g);
        }
        ImGui::SetItemTooltip("What a player starts with becomes these (File > Build Settings > Graphics; saved in Project.json). Display "
                              "and vsync are kept.");
        ImGui::EndDisabled();
        ImGui::End();
    }
}
