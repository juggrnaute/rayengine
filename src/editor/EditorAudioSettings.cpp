// RayEngine - File > Build Settings > Audio (sound S3b, docs/plans/sound.md): the game's mixing. A
// project's own buses, each bus's compressor and ducking, the limiter on Master, the music's
// crossfade. Saved in Project.json and heard at once, while playing too, so a compressor can be set
// by ear.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/MixerMath.h"
#include "project/GameAudio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

namespace ray
{
    namespace
    {
        // A bus's name being typed (its row's number): applied when the field is left, so a half-typed
        // name never renames the bus (or drops it, when empty).
        std::map<size_t, std::string> s_nameEdits;
    }


    void Editor::DrawAudioSettings(float labelWidth)
    {
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextDisabled("How the game's sound is mixed. Every sound plays through a bus (a Sound Source's Bus; Effects for "
                            "ray::Sound::Play unless told otherwise); each bus can compress and duck, and all of them feed Master. "
                            "Heard at once, while playing too.");
        ImGui::PopTextWrapPos();
        GameAudio a = m_viewer.AudioSettings();
        bool changed = false;
        const float fieldWidth = std::min(220.f * m_scale, ImGui::GetContentRegionAvail().x - labelWidth * 1.6f);
        auto label = [&](const char* text, float indent = 0.f) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(text);
            ImGui::SameLine(labelWidth * 1.6f + indent);
            ImGui::SetNextItemWidth(fieldWidth);
        };

        label("Music Crossfade");
        changed |= ImGui::DragFloat("##musicCrossfade", &a.musicCrossfade, 0.05f, 0.f, 30.f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("How long ray::Sound::PlayMusic takes to fade from one track to the next, when the code gives no time "
                              "(and StopMusic to fade out).");
        label("Compression Quality");
        changed |= ImGui::SliderInt("##compressionQuality", &a.compressionQuality, 0, 10, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("The Ogg Vorbis quality of every sound a built game compresses (each sound's Compress import "
                              "setting), 0 to 10. 5: about 160 kbit/s for stereo, the same as the WAV to nearly everyone. 3: "
                              "about 112, for a smaller game. Each sound is compressed once a quality, when the game is built.");
        label("Limiter");
        changed |= ImGui::Checkbox("##limiter", &a.limiter);
        ImGui::SetItemTooltip("On Master: nothing goes out louder than the Ceiling, however many loud sounds play at once, so the "
                              "mix never clips (crackles). Peaks are turned down the instant they'd pass it, and let back up over "
                              "a tenth of a second. Costs next to nothing; leave it on.");
        if (a.limiter)
        {
            label("Ceiling");
            changed |= ImGui::SliderFloat("##ceiling", &a.limiterCeiling, -24.f, 0.f, "%.1f dB", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("The loudest the game's sound gets, in decibels below full scale (0). -1 leaves a little room for "
                                  "the player's speakers and the conversion to come.");
        }

        // Each bus: the six, then the project's own.
        const std::vector<std::string> names = a.BusNames();
        size_t removed = SIZE_MAX;
        for (size_t i = 0; i < names.size(); ++i)
        {
            const bool own = i >= 6;
            BusMixing& m = own ? a.own[i - 6].mixing : a.buses[i];
            ImGui::PushID(int(i));
            std::string heading = names[i];
            if (m.volume < 1.f)
                heading += "   " + DecibelText(m.volume);
            if (m.compress)
                heading += "   compressed";
            if (!m.duckedBy.empty())
                heading += "   ducked by " + m.duckedBy;
            if (own)
                heading += "   (into " + a.own[i - 6].feeds + ")";
            if (ImGui::TreeNodeEx("bus", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", heading.c_str()))
            {
                const float indent = 0.f;
                if (own)
                {
                    OwnBus& bus = a.own[i - 6];
                    auto edit = s_nameEdits.find(i);
                    std::string& text = edit != s_nameEdits.end() ? edit->second : (s_nameEdits[i] = bus.name);
                    char buffer[64];
                    std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
                    label("Name", indent);
                    if (ImGui::InputText("##name", buffer, sizeof(buffer)))
                        text = buffer;
                    ImGui::SetItemTooltip("What the code and a Sound Source's Own Bus call it: ray::Sound::SetBusVolume(\"%s\", 0.5f).",
                        bus.name.c_str());
                    if (ImGui::IsItemDeactivatedAfterEdit() && !text.empty() && text != bus.name
                        && std::find(names.begin(), names.end(), text) == names.end())
                    {
                        // (Ducks by the old name follow it.)
                        for (BusMixing& other : a.buses)
                            if (other.duckedBy == bus.name)
                                other.duckedBy = text;
                        for (OwnBus& other : a.own)
                            if (other.mixing.duckedBy == bus.name)
                                other.mixing.duckedBy = text;
                        bus.name = text;
                        changed = true;
                    }
                    if (!ImGui::IsItemActive())
                        s_nameEdits.erase(i);
                    label("Feeds", indent);
                    if (ImGui::BeginCombo("##feeds", bus.feeds.c_str()))
                    {
                        for (const char* engine : kEngineBusNames)
                            if (ImGui::Selectable(engine, bus.feeds == engine))
                            {
                                bus.feeds = engine;
                                changed = true;
                            }
                        ImGui::EndCombo();
                    }
                    ImGui::SetItemTooltip("The bus it plays into: its sound is then also turned up, down, faded, muffled and paused "
                                          "with that one (Footsteps into Effects: the Effects slider moves footsteps too).");
                }

                label("Volume", indent);
                float percent = m.volume * 100.f;
                if (ImGui::SliderFloat("##volume", &percent, 0.f, 100.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
                {
                    m.volume = percent / 100.f;
                    changed = true;
                }
                ImGui::SetItemTooltip("Its volume the first time a player starts the game; after that, the player's own (a "
                                      "settings menu's slider: ray::Sound::SetBusVolume, remembered). Usually 100%%.");
                ImGui::SameLine();
                ImGui::TextDisabled("%s", DecibelText(m.volume).c_str());
                label("Loudness Target", indent);
                changed |= ImGui::SliderFloat("##loudness", &m.loudness, -40.f, -6.f, "%.0f LUFS", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SetItemTooltip("How loud a sound marked Normalize (its Inspector) plays on this bus, whatever it was "
                                      "recorded at: each is measured once (LUFS, perceived loudness, as broadcast and games "
                                      "measure it) and turned up or down to this. Sounds not marked play as recorded. Games often "
                                      "use about -18 for dialogue, music a few under it, ambience lower still.");
                label("Compressor", indent);
                changed |= ImGui::Checkbox("##compress", &m.compress);
                ImGui::SetItemTooltip("Brings the loud and the quiet closer together: above the Threshold, the level rises only "
                                      "1/Ratio as fast. Evens out voices recorded on different microphones (on Voice), or keeps "
                                      "explosions from drowning everything (on Effects).");
                if (m.compress)
                {
                    label("Threshold", indent);
                    changed |= ImGui::SliderFloat("##threshold", &m.threshold, -60.f, 0.f, "%.1f dB", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("The level, in decibels below full scale, above which it starts turning down.");
                    label("Ratio", indent);
                    changed |= ImGui::SliderFloat("##ratio", &m.ratio, 1.f, 20.f, "%.1f : 1", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
                    ImGui::SetItemTooltip("How hard: 3 means 3 dB louder over the Threshold comes out 1 dB louder. 2 to 4 is gentle; "
                                          "10 and up is close to a limiter.");
                    label("Attack", indent);
                    changed |= ImGui::SliderFloat("##attack", &m.attack, 0.1f, 500.f, "%.1f ms", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
                    ImGui::SetItemTooltip("How fast it turns down once the level passes the Threshold. Short catches every peak; "
                                          "longer lets the start of each sound (a consonant, a hit) through, which keeps it crisp.");
                    label("Release", indent);
                    changed |= ImGui::SliderFloat("##release", &m.release, 5.f, 5000.f, "%.0f ms", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
                    ImGui::SetItemTooltip("How fast it lets go once the level drops. Too short and it flutters; too long and a quiet "
                                          "line after a loud one stays too quiet.");
                    label("Makeup", indent);
                    changed |= ImGui::SliderFloat("##makeup", &m.makeup, 0.f, 24.f, "%.1f dB", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("Turned up afterwards by this much, to make up for what the compressor took off.");
                }
                label("Ducked By", indent);
                if (ImGui::BeginCombo("##duckedBy", m.duckedBy.empty() ? "Nothing" : m.duckedBy.c_str()))
                {
                    if (ImGui::Selectable("Nothing", m.duckedBy.empty()))
                    {
                        m.duckedBy.clear();
                        changed = true;
                    }
                    for (size_t j = 0; j < names.size(); ++j)
                        if (j != i && ImGui::Selectable(names[j].c_str(), m.duckedBy == names[j]))
                        {
                            m.duckedBy = names[j];
                            changed = true;
                        }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("While anything plays on that bus (or a bus feeding it), this one is turned down by itself: "
                                      "Music ducked by Voice drops under dialogue and comes back after, with no code.");
                if (!m.duckedBy.empty())
                {
                    label("Duck To", indent);
                    changed |= ImGui::SliderFloat("##duckTo", &m.duckTo, -60.f, 0.f, "%.1f dB", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("How far down it goes, in decibels: -6 is half the signal, -10 sounds about half as loud, "
                                          "-20 nearly gone.");
                    label("Duck Down", indent);
                    changed |= ImGui::SliderFloat("##duckAttack", &m.duckAttack, 0.f, 10.f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("Seconds it takes to go down once the other bus sounds.");
                    label("Duck Back", indent);
                    changed |= ImGui::SliderFloat("##duckRelease", &m.duckRelease, 0.f, 10.f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SetItemTooltip("Seconds it takes to come back once the other bus is quiet.");
                }
                if (own && ImGui::Button("Remove Bus"))
                    removed = i - 6;
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        if (removed != SIZE_MAX)
        {
            a.own.erase(a.own.begin() + std::ptrdiff_t(removed));
            s_nameEdits.clear();
            changed = true;
        }
        if (ImGui::Button("Add Bus"))
        {
            OwnBus bus;
            for (int n = 1;; ++n)
            {
                bus.name = n == 1 ? "New Bus" : "New Bus " + std::to_string(n);
                if (std::find(names.begin(), names.end(), bus.name) == names.end())
                    break;
            }
            a.own.push_back(bus);
            changed = true;
        }
        ImGui::SetItemTooltip("A bus of the project's own (Footsteps, Weapons, Radio), so a settings slider, a fade or a duck can "
                              "take a part of Effects alone. Code names it by its name; a Sound Source picks it with Bus: The "
                              "Project's.");
        if (changed)
            m_viewer.SetAudioSettings(a);
    }
}
