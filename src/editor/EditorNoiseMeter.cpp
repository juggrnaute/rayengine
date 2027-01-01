// RayEngine - the Noise panel over the Scene view (its toolbar's Noise button, or View > Debug > Noise Meter; both only with
// --developer-menus): how many still frames were measured, the signal to noise of the raw light, the signal to noise going into the denoiser and coming out of it, and
// the difference (render/NoiseMeter.h).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "Viewer.h"

#include <imgui.h>

#include <algorithm>

namespace ray
{
    void Editor::DrawSceneNoise(const ImVec2& origin, const ImVec2& size)
    {
        // In the Scene's own window, as Stats is: a window of its own was covered by the maximized Scene (2026-12-29:
        // "it disappears with the screen fullscreened"). Top left, so Stats can be read beside it.
        const float pad = 8.f * m_scale;
        const float width = std::min(230.f * m_scale, size.x - 2.f * pad);
        if (width < 120.f * m_scale || size.y < 80.f * m_scale)
            return;
        ImGui::SetCursorScreenPos(ImVec2(origin.x + pad, origin.y + pad));
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.f), ImVec2(width, size.y - 2.f * pad));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(18, 20, 24, 215));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.f * m_scale);
        if (ImGui::BeginChild("##sceneNoise", ImVec2(width, 0.f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding))
        {
            ImGui::PushTextWrapPos(0.f);
            NoiseMeter* light = m_viewer.NoiseLight();
            NoiseMeter* in = m_viewer.NoiseIn();
            NoiseMeter* out = m_viewer.NoiseOut();
            if (!light || !in || !out)
                ImGui::TextUnformatted("The noise meter's shaders didn't load: see the Console.");
            else if (m_viewer.ShowsReference())
                ImGui::TextUnformatted("It measures the real-time renderer: turn View > Reference Path Tracer off.");
            else
                DrawNoiseReadings(*light, *in, *out);
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    void Editor::DrawNoiseReadings(NoiseMeter& light, NoiseMeter& in, NoiseMeter& out)
    {
        const NoiseReading raw = ReadNoise(light.Latest());
        const NoiseReading before = ReadNoise(in.Latest());
        const NoiseReading after = ReadNoise(out.Latest());
        const auto row = [this](const char* name, const char* tooltip, bool known, const char* format, auto value) {
            ImGui::TextUnformatted(name);
            ImGui::SetItemTooltip("%s", tooltip);
            ImGui::SameLine(120.f * m_scale);
            if (known)
                ImGui::Text(format, value);
            else
                ImGui::TextDisabled("-");
        };
        row("Frames", "Still frames measured so far. It starts again when the view or a setting changes; after editing a material press "
            "Start Again.", after.frames > 1, "%u", after.frames);
        row("Raw light SNR", "The diffuse light alone, without the surfaces' textures or reflections: what the light rays bring in. A second "
            "sample a pixel gives +3 dB.", raw.Valid(), "%.1f dB", raw.Snr());
        row("Input SNR", "The picture handed to the denoiser, each frame against the one before it. Higher is cleaner: +3 dB is half the "
            "noise power.", before.Valid(), "%.1f dB", before.Snr());
        row("Output SNR", "The picture the denoiser gives back, each frame against the one before it. Noise that hardly moves from one "
            "frame to the next doesn't count.", after.Valid(), "%.1f dB", after.Snr());
        row("Gain", "Output less input: all the denoiser does, its network and its memory of earlier frames together.",
            before.Valid() && after.Valid(), "%+.1f dB", after.Snr() - before.Snr());
        if (ImGui::SmallButton("Start Again"))
        {
            light.StartAgain();
            in.StartAgain();
            out.StartAgain();
        }
    }
}
