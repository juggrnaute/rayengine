// RayEngine - View > Audio Mixer (sound S3c, docs/plans/sound.md; "Mixer" until 2026-11-19, ambiguous): every bus as a strip while the game
// plays: its level live (a meter, with the loudest of the last second held), how much its compressor
// or limiter is taking off, a fader in decibels, Mute and Solo. For mixing while testing: nothing here
// is saved into the game, and Stop puts it all back; a fader's right-click menu keeps its volume as the
// game's starting volume (Build Settings > Audio).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "audio/SoundSystem.h"
#include "editor/MixerMath.h"
#include "project/GameAudio.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ray
{
    namespace
    {
        // A meter as drawn: its level falling back smoothly (as a desk's does), and the loudest of the
        // last second held as a line.
        struct Meter
        {
            float level = 0.f;
            float held = 0.f;
            double heldAt = 0.0;
        };
        std::vector<Meter> s_meters;
    }

    void Editor::DrawMixer()
    {
        if (!m_showMixer)
            return;
        ImGui::SetNextWindowSize(ImVec2(620.f * m_scale, 380.f * m_scale), ImGuiCond_FirstUseEver);
        // (Its ID stays "Mixer": where it was docked is kept.)
        if (!ImGui::Begin("Audio Mixer###Mixer", &m_showMixer))
        {
            ImGui::End();
            return;
        }
        if (!m_viewer.SoundReady())
        {
            ImGui::TextDisabled("The sound is starting...");
            ImGui::End();
            return;
        }
        SoundSystem& sound = m_viewer.Sound();
        const bool playing = m_viewer.Playing();
        if (!playing)
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("Press Play: the meters move and the faders change the mix while the game runs. Nothing here is "
                                "saved into the game (Stop puts it back); a strip's Set as Default keeps its volume as the game's starting volume.");
            ImGui::PopTextWrapPos();
        }
        const int count = sound.BusCount();
        s_meters.resize(size_t(std::max(count, 0)));
        const double now = ImGui::GetTime();
        const float dt = ImGui::GetIO().DeltaTime;
        const float stripWidth = 76.f * m_scale;
        const float meterHeight = std::max(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 5.f, 80.f * m_scale);
        // A bus's starting volume in Build Settings > Audio (what a player hears before changing it).
        auto defaultVolume = [&](int bus) {
            const GameAudio& audio = m_viewer.AudioSettings();
            if (bus < kBusCount)
                return audio.buses[bus].volume;
            return size_t(bus - kBusCount) < audio.own.size() ? audio.own[size_t(bus - kBusCount)].mixing.volume : 1.f;
        };
        auto keepAsDefault = [&](int bus) {
            GameAudio audio = m_viewer.AudioSettings();
            const float volume = std::min(sound.BusVolume(bus), 1.f);
            if (bus < kBusCount)
                audio.buses[bus].volume = volume;
            else if (size_t(bus - kBusCount) < audio.own.size())
                audio.own[size_t(bus - kBusCount)].mixing.volume = volume;
            m_viewer.SetAudioSettings(audio);
        };
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImGui::BeginDisabled(!playing);
        for (int bus = 0; bus < count; ++bus)
        {
            if (bus > 0)
                ImGui::SameLine();
            ImGui::PushID(bus);
            ImGui::BeginGroup();
            const std::string name = sound.BusName(bus);
            ImGui::TextUnformatted(name.c_str());
            ImGui::SetItemTooltip("%s%s", name.c_str(),
                bus == kBusMaster ? ": everything (the limiter is here)" : bus >= kBusCount ? ": the project's own" : "");

            // The meter (falling 24 dB a second) beside the fader.
            Meter& meter = s_meters[size_t(bus)];
            const float peak = playing ? sound.TakeBusPeak(bus) : 0.f;
            const float fallen = DecibelsToVolume(VolumeToDecibels(meter.level) - 24.f * dt);
            meter.level = std::max(peak, fallen);
            if (peak >= meter.held || now - meter.heldAt > 1.0)
            {
                meter.held = peak;
                meter.heldAt = now;
            }
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float meterWidth = 10.f * m_scale;
            draw->AddRectFilled(at, ImVec2(at.x + meterWidth, at.y + meterHeight), IM_COL32(20, 20, 20, 255));
            const float fill = MeterFill(meter.level);
            const float zero = MeterFill(1.f), warn = MeterFill(DecibelsToVolume(-6.f));
            auto y = [&](float f) { return at.y + meterHeight * (1.f - f); };
            // Green up to -6 dB, yellow to 0, red over (a clip, but for the limiter on Master).
            draw->AddRectFilled(ImVec2(at.x, y(std::min(fill, warn))), ImVec2(at.x + meterWidth, at.y + meterHeight), IM_COL32(70, 190, 90, 255));
            if (fill > warn)
                draw->AddRectFilled(ImVec2(at.x, y(std::min(fill, zero))), ImVec2(at.x + meterWidth, y(warn)), IM_COL32(220, 200, 60, 255));
            if (fill > zero)
                draw->AddRectFilled(ImVec2(at.x, y(fill)), ImVec2(at.x + meterWidth, y(zero)), IM_COL32(230, 70, 60, 255));
            if (meter.held > 0.f)
                draw->AddLine(ImVec2(at.x, y(MeterFill(meter.held))), ImVec2(at.x + meterWidth, y(MeterFill(meter.held))), IM_COL32(240, 240, 240, 255));
            draw->AddLine(ImVec2(at.x - 2.f, y(zero)), ImVec2(at.x + meterWidth + 2.f, y(zero)), IM_COL32(150, 150, 150, 255));   // (0 dB)
            ImGui::Dummy(ImVec2(meterWidth, meterHeight));
            ImGui::SetItemTooltip("Its level: %s now, %s the loudest in the last second (0 dB is full scale; over it the "
                                  "limiter on Master holds it down).",
                DecibelText(meter.level).c_str(), DecibelText(meter.held).c_str());
            ImGui::SameLine();
            float decibels = VolumeToDecibels(sound.BusVolume(bus));
            if (ImGui::VSliderFloat("##fader", ImVec2(stripWidth - meterWidth - 20.f * m_scale, meterHeight), &decibels, kFaderFloorDb,
                    kFaderTopDb, decibels <= kFaderFloorDb ? "off" : "%.1f"))
                sound.SetBusVolume(bus, DecibelsToVolume(SnapFader(decibels)));
            // Double-click: back to 0 dB (as a desk's fader is reset). Right-click: the strip's menu.
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                sound.SetBusVolume(bus, 1.f);
            ImGui::SetItemTooltip("Its volume, in decibels (0: as set, -6: half the signal, -10: about half as loud to the ear); it "
                                  "catches at 0 dB as it passes. Double-click: back to 0 dB. While testing only: Stop puts it back "
                                  "(Set as Default, below, keeps it).");
            if (ImGui::BeginPopupContextItem("strip"))
            {
                if (ImGui::MenuItem("Back to 0 dB"))
                    sound.SetBusVolume(bus, 1.f);
                if (ImGui::MenuItem("Set as Default"))
                    keepAsDefault(bus);
                ImGui::SetItemTooltip("Writes this volume into Build Settings > Audio: what a player hears the first time they "
                                      "start the game, before they change it (100%% at most).");
                ImGui::EndPopup();
            }
            // What its compressor or limiter is taking off.
            const float reduction = playing ? sound.BusReduction(bus) : 0.f;
            if (reduction < -0.1f)
                ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1.f), "%.1f dB", reduction);
            else
                ImGui::TextDisabled("-");
            ImGui::SetItemTooltip("How much its compressor (or, on Master, the limiter) is turning it down right now.");
            bool muted = sound.BusMuted(bus), soloed = sound.BusSoloed(bus);
            if (ImGui::Selectable("M", muted, 0, ImVec2(18.f * m_scale, 0.f)))
                sound.SetBusMuted(bus, !muted);
            ImGui::SetItemTooltip("Mute: silent (and every bus feeding it), while testing.");
            ImGui::SameLine();
            if (ImGui::Selectable("S", soloed, 0, ImVec2(18.f * m_scale, 0.f)))
                sound.SetBusSoloed(bus, !soloed);
            ImGui::SetItemTooltip("Solo: only the soloed buses heard (with what feeds them and what they feed), while testing.");
            // Set as Default (2026-11-19): the fader's volume kept as the bus's default.
            const bool isDefault = std::abs(std::min(sound.BusVolume(bus), 1.f) - defaultVolume(bus)) < 1e-4f;
            ImGui::BeginDisabled(isDefault);
            if (ImGui::Button("Set as Default", ImVec2(stripWidth - 8.f * m_scale, 0.f)))   // (always this label: a bare "Default" read as "reset", 2026-11-17)
                keepAsDefault(bus);
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Sets this bus's default volume in Build Settings > Audio to the fader's value (%s now; 100%% "
                                  "at most): what a player hears the first time they start the game, before they change it.%s",
                DecibelText(sound.BusVolume(bus)).c_str(), isDefault ? " (It's the default already.)" : "");
            ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        ImGui::End();
    }
}
