// RayEngine - the Stats panel.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/StatsPanel.h"

#include "editor/EditorTheme.h"
#include "stats/TimingGroups.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

namespace ray
{
    // The names column of the GPU and CPU tables: as wide as its widest name, held there a couple of
    // seconds after that name goes, so the times beside it don't jump sideways as rows come and go and
    // labels change length (a system timed only some frames, the physics line's counts: the author,
    // 2026-11-17, "CPU jitters back and forth horizontally as times change").
    struct NameColumn
    {
        float held = 0.f;        // the width used
        float thisFrame = 0.f;   // the widest name drawn this frame
        double shrinkAt = 0.0;   // when `held` may come down to what's shown
        float left = 0.f;        // the column's left edge on screen
    };
    static NameColumn s_nameColumns[2];   // GPU, CPU
    static NameColumn* s_nameColumn = nullptr;

    // A name `width` wide about to be drawn at the cursor (indented, or after a fold arrow).
    static void NoteName(float width)
    {
        if (s_nameColumn)
            s_nameColumn->thisFrame = std::max(s_nameColumn->thisFrame, ImGui::GetCursorScreenPos().x - s_nameColumn->left + width);
    }

    static void NoteName(const char* name) { NoteName(ImGui::CalcTextSize(name).x); }

    // A time in the ms column, right-aligned so the decimal points line up under each other.
    static void TimeCell(double milliseconds, bool recent)
    {
        char text[32];
        snprintf(text, sizeof(text), "%.2f ms", milliseconds);
        const float width = ImGui::CalcTextSize(text).x;
        const float column = ImGui::CalcTextSize("000.00 ms").x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(column - width, 0.f));
        if (recent)
            ImGui::TextUnformatted(text);
        else
            ImGui::Text("%s (last)", text);
    }

    static void DrawTimingRow(const Profiler& profiler, const Profiler::Timing& timing)
    {
        // Work that ran only once in a while (a rebuild after an edit) shows its last time, dimmed.
        const bool recent = profiler.IsRecent(timing);
        if (!recent)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        NoteName(timing.name.c_str());
        ImGui::TextUnformatted(timing.name.c_str());
        ImGui::TableNextColumn();
        TimeCell(timing.smoothed, recent);
        if (!recent)
            ImGui::PopStyleColor();
    }

    // The GPU timings in groups (TimingGroups.h), each a row that folds open with its total beside it
    // (2026-10-22: "Possible for categories to be collapsible with the entire category's
    // frametime added up").
    // Which groups are open (2026-11-03: "collapsed by default in both scene and maximized
    // scene, and switching from scene to maximized should retain stats configuration"): kept here, not
    // in the window's own state, which the maximized Scene view doesn't share.
    static bool s_groupOpen[size_t(TimingGroup::Count)] = {};

    static void GroupedTimingRows(const Profiler& profiler, const std::vector<const Profiler::Timing*>& timings)
    {
        std::vector<TimingRow> rows;
        rows.reserve(timings.size());
        for (const Profiler::Timing* timing : timings)
            rows.push_back({ timing->name, timing->smoothed, profiler.IsRecent(*timing) });
        for (const TimingGroupRows& group : GroupTimings(rows))
        {
            if (!group.anyRecent)
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::SetNextItemOpen(s_groupOpen[size_t(group.group)], ImGuiCond_Always);
            NoteName(ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(TimingGroupName(group.group)).x);
            const bool open = ImGui::TreeNodeEx(TimingGroupName(group.group), ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen);
            s_groupOpen[size_t(group.group)] = open;
            ImGui::TableNextColumn();
            TimeCell(group.total, group.anyRecent);
            if (!group.anyRecent)
                ImGui::PopStyleColor();
            if (!open)
                continue;
            ImGui::Indent();
            for (const size_t i : group.rows)
                DrawTimingRow(profiler, *timings[i]);
            ImGui::Unindent();
        }
    }

    // The CPU timings in groups too (2026-11-16), the physics step among the game's: its row is
    // `physicsLabel` (empty: not playing), its time `physicsMs`.
    static bool s_cpuGroupOpen[size_t(CpuTimingGroup::Count)] = {};

    static void GroupedCpuRows(const Profiler& profiler, const std::vector<const Profiler::Timing*>& timings,
        const std::string& physicsLabel, double physicsMs)
    {
        std::vector<TimingRow> rows;
        rows.reserve(timings.size() + 1);
        for (const Profiler::Timing* timing : timings)
            rows.push_back({ timing->name, timing->smoothed, profiler.IsRecent(*timing) });
        if (!physicsLabel.empty())
            rows.push_back({ "Physics", physicsMs, true });   // (drawn with its label below)
        for (const CpuTimingGroupRows& group : GroupCpuTimings(rows))
        {
            if (!group.anyRecent)
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID("cpu");
            ImGui::SetNextItemOpen(s_cpuGroupOpen[size_t(group.group)], ImGuiCond_Always);
            NoteName(ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(CpuTimingGroupName(group.group)).x);
            const bool open = ImGui::TreeNodeEx(CpuTimingGroupName(group.group), ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen);
            ImGui::PopID();
            s_cpuGroupOpen[size_t(group.group)] = open;
            ImGui::TableNextColumn();
            TimeCell(group.total, group.anyRecent);
            if (!group.anyRecent)
                ImGui::PopStyleColor();
            if (!open)
                continue;
            ImGui::Indent();
            for (const size_t i : group.rows)
            {
                if (i < timings.size())
                {
                    DrawTimingRow(profiler, *timings[i]);
                    continue;
                }
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                NoteName(physicsLabel.c_str());
                ImGui::TextUnformatted(physicsLabel.c_str());
                ImGui::TableNextColumn();
                TimeCell(physicsMs, true);
            }
            ImGui::Unindent();
        }
    }

    static bool BeginTimingTable(const char* id, NameColumn& names)
    {
        // (Rows shaded in turn, as the Hierarchy's; 2026-10-15.) Both columns as wide as what
        // they hold, so each time sits right by its name (2026-10-22: "put the entry names
        // closer to the time in ms, so its easier to read"); the names' held (NameColumn).
        names.left = ImGui::GetCursorScreenPos().x + ImGui::GetStyle().CellPadding.x;
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
            return false;
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, names.held);
        ImGui::TableSetupColumn("ms", ImGuiTableColumnFlags_WidthFixed);
        names.thisFrame = 0.f;
        s_nameColumn = &names;
        return true;
    }

    static void EndTimingTable(NameColumn& names)
    {
        ImGui::EndTable();
        s_nameColumn = nullptr;
        // Wider at once; narrower only after two seconds of not needing the width.
        const double now = ImGui::GetTime();
        const float wanted = std::ceil(names.thisFrame);
        if (wanted >= names.held)
        {
            names.held = wanted;
            names.shrinkAt = now + 2.0;
        }
        else if (now >= names.shrinkAt)
            names.held = wanted;
    }

    // A size in the second column, right-aligned so the units line up.
    static void BytesCell(uint64_t bytes, bool dim = false)
    {
        const std::string text = FormatBytes(bytes);
        const float width = ImGui::CalcTextSize(text.c_str()).x;
        const float column = ImGui::CalcTextSize("000.0 MB").x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(column - width, 0.f));
        if (dim)
            ImGui::TextDisabled("%s", text.c_str());
        else
            ImGui::TextUnformatted(text.c_str());
    }

    static void MemoryRow(const char* name, uint64_t bytes, const char* tooltip = nullptr, bool dim = false)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (dim)
            ImGui::TextDisabled("%s", name);
        else
            ImGui::TextUnformatted(name);
        if (tooltip)
            ImGui::SetItemTooltip("%s", tooltip);
        ImGui::TableNextColumn();
        BytesCell(bytes, dim);
    }

    // The graphics memory by what it's for (GpuMemoryTally), each kind a row that folds open to list
    // what's in it, biggest first (2026-11-04: "organize it into expandable menus (with them
    // closed/unexpanded by default and scene maximized + scene layout persisting)"): which are open is
    // kept here, by name, as the GPU groups' are, so the docked and the maximized Scene agree.
    static std::map<std::string, bool> s_memoryOpen;
    constexpr size_t kMemoryItemsShown = 40;   // an open kind's longest list (the rest summed on one line)

    static void DrawMemory(const EngineStats& stats)
    {
        ImGui::SeparatorText("Memory");
        if (stats.gpuMemoryKnown)
            ImGui::Text("Video %s of %s", FormatBytes(stats.gpuUsedBytes).c_str(), FormatBytes(stats.gpuBudgetBytes).c_str());
        else
            ImGui::TextDisabled("Video n/a (the graphics driver doesn't say)");
        ImGui::SameLine();
        ImGui::Text("   Process %s", FormatBytes(stats.processBytes).c_str());
        if (stats.gpuMemoryKnown && stats.gpuBudgetBytes > 0 && stats.gpuUsedBytes > stats.gpuBudgetBytes * 9 / 10)
        {
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "Video memory nearly full");
            ImGui::SetItemTooltip("Over 90%% of what the graphics card gives this program. Past it, the driver moves some of it to "
                                  "the computer's own memory, much slower to read: frames slow down, bounce light most. Texture "
                                  "Quality (Edit > Graphics Settings) halves the textures' share; reopening the editor clears "
                                  "what earlier scenes and imports left.");
        }
        if (stats.plainTexturesWithCopies > 0)
        {
            ImGui::TextColored(ImVec4(0.96f, 0.86f, 0.60f, 1.f), "%zu textures drawn uncompressed", stats.plainTexturesWithCopies);
            ImGui::SetItemTooltip("Their compressed copies are made, but the plain pictures are still what's drawn (several times "
                                  "the memory, slower to read). Reopening the scene swaps them; the Console names them.");
        }
        if (stats.memoryGroups.empty())
            return;
        PushTableRowShades();
        if (ImGui::BeginTable("memory", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg))
        {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("bytes", ImGuiTableColumnFlags_WidthFixed);
            for (const MemoryGroup& group : stats.memoryGroups)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                bool& wasOpen = s_memoryOpen[group.name];
                ImGui::SetNextItemOpen(wasOpen, ImGuiCond_Always);
                const bool open = ImGui::TreeNodeEx(group.name.c_str(), ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen);
                wasOpen = open;
                if (group.screenBytes > 0)
                    ImGui::SetItemTooltip("Of it, %s in images the size of the screen (or half): they grow with the window and the "
                                          "resolution.", FormatBytes(group.screenBytes).c_str());
                ImGui::TableNextColumn();
                BytesCell(group.bytes);
                if (!open)
                    continue;
                ImGui::Indent();
                const size_t shown = std::min(group.items.size(), kMemoryItemsShown);
                for (size_t i = 0; i < shown; ++i)
                {
                    const MemoryItem& item = group.items[i];
                    MemoryRow(item.name.c_str(), item.bytes, item.screen ? "Screen-sized: grows with the window and the resolution." : nullptr);
                }
                if (group.items.size() > shown)
                {
                    uint64_t rest = 0;
                    for (size_t i = shown; i < group.items.size(); ++i)
                        rest += group.items[i].bytes;
                    const std::string more = "... " + std::to_string(group.items.size() - shown) + " more";
                    MemoryRow(more.c_str(), rest, nullptr, true);
                }
                ImGui::Unindent();
            }
            MemoryRow("Counted", stats.memoryCounted, "Everything above.");
            MemoryRow("Of it, screen-sized images", stats.memoryScreen,
                "Images the size of the Scene view, of what's rendered, or of the window (or half of one of those): they grow with "
                "the window and Edit > Graphics Settings > Resolution.", true);
            if (stats.gpuMemoryKnown)
                MemoryRow("Not counted", UncountedBytes(stats),
                    "The video memory in use less what's counted: what the graphics driver and a denoiser plugin keep for themselves (their own "
                    "working images, the shaders, the editor's text), and anything the list doesn't know of yet.", true);
            ImGui::EndTable();
        }
        ImGui::PopStyleColor(2);
        if (stats.fogGridBytes)
        {
            ImGui::TextDisabled("Fog grid %u x %u x %u cells", stats.fogGrid[0], stats.fogGrid[1], stats.fogGrid[2]);
            ImGui::SetItemTooltip("The lit fog's cells: across, down, and slices in depth. The Fog's Quality sets them (Global: "
                                  "Edit > Graphics Settings > Fog Quality). Their memory is in Fog and smoke, with the smoke's "
                                  "volume while there is smoke (about 20 MB, shared by all smoke).");
        }
    }

    void DrawStatsPanel(const EngineStats& stats, const Profiler& profiler, const PhysicsLine* physics)
    {
        // The top lines' parts at fixed places, each as wide as its widest value, so they don't
        // shift sideways as the numbers change (2026-11-04).
        const float gap = ImGui::CalcTextSize("   ").x;
        const float left = ImGui::GetCursorPosX();
        float x = left;
        auto field = [&](const char* text, const char* widest, const char* tooltip = nullptr) {
            if (x > left)
                ImGui::SameLine(x);
            ImGui::TextUnformatted(text);
            if (tooltip)
                ImGui::SetItemTooltip("%s", tooltip);
            x += std::max(ImGui::CalcTextSize(widest).x, ImGui::CalcTextSize(text).x) + gap;
        };
        char text[128];
        const double frameMs = profiler.Frame().smoothed;
        snprintf(text, sizeof(text), "%.2f ms", frameMs);
        field(text, "000.00 ms");
        snprintf(text, sizeof(text), "(%.0f fps)", frameMs > 0.0 ? 1000.0 / frameMs : 0.0);
        field(text, "(0000 fps)");
        if (stats.renderWidth != 0 && (stats.renderWidth != stats.width || stats.renderHeight != stats.height))
            snprintf(text, sizeof(text), "%ux%u, rendered at %ux%u (%s)", stats.width, stats.height, stats.renderWidth, stats.renderHeight,
                stats.resolutionMode.c_str());
        else
            snprintf(text, sizeof(text), "%ux%u", stats.width, stats.height);
        field(text, "");
        ImGui::TextDisabled("%s", stats.renderer.c_str());
        if (!stats.gpu.empty())
        {
            ImGui::TextDisabled("%s, %s", stats.graphicsApi.c_str(), stats.gpu.c_str());
            ImGui::SetItemTooltip("The graphics API the engine draws with (Vulkan with --api vulkan) and the graphics card it draws on.");
        }
        // The frame's whole GPU and CPU work (2026-11-03), and the memory in use beside them
        // (2026-11-04: "top-level total RAM (system) and VRAM").
        const Profiler::Timing& gpu = profiler.GpuFrame();
        const Profiler::Timing& cpu = profiler.CpuFrame();
        x = left;
        if (gpu.samples || cpu.samples)
        {
            static constexpr const char* kTimes = "GPU: the frame's rendering on the graphics card, from its first pass to its last (the "
                "editor's own panels aside). CPU: the engine's work making the frame, up to handing it to the graphics card. The frame "
                "takes about the longer of the two; the rest of it is waiting (for the other, or for the screen with vsync).";
            snprintf(text, sizeof(text), "GPU %.2f ms", gpu.smoothed);
            field(text, "GPU 000.00 ms", kTimes);
            snprintf(text, sizeof(text), "CPU %.2f ms", cpu.smoothed);
            field(text, "CPU 000.00 ms", kTimes);
        }
        if (stats.gpuMemoryKnown)
        {
            snprintf(text, sizeof(text), "VRAM %s", FormatBytes(stats.gpuUsedBytes).c_str());
            field(text, "VRAM 000.00 GB", "Video memory: what the graphics card holds for the engine (the driver's figure). Memory, "
                                          "below, says what it's for, and how much the card can give before things slow down.");
        }
        snprintf(text, sizeof(text), "RAM %s", FormatBytes(stats.processBytes).c_str());
        field(text, "RAM 000.00 GB", "The computer's memory the engine uses (the editor, the scene, what's loaded).");

        ImGui::SeparatorText("GPU");
        PushTableRowShades();
        if (BeginTimingTable("gpu", s_nameColumns[0]))
        {
            GroupedTimingRows(profiler, profiler.GpuTimes());
            // What the rows above don't hold of the GPU's total (2026-11-13): read from the same
            // moment as they are, so it can be trusted where two screenshots can't.
            if (gpu.samples)
            {
                std::vector<TimingRow> rows;
                for (const Profiler::Timing* timing : profiler.GpuTimes())
                    rows.push_back({ timing->name, timing->smoothed, profiler.IsRecent(*timing) });
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                NoteName("In no row above");
                ImGui::TextUnformatted("In no row above");
                ImGui::SetItemTooltip("The GPU's total (at the top) less every row above that's part of it: work between the timed "
                                      "passes (uploads to the graphics card, switching between passes, anything not timed). The "
                                      "game's UI, the selection outline and the Resolution Scale's stretch come after the total "
                                      "and aren't counted in either.");
                ImGui::TableNextColumn();
                TimeCell(GpuTimeInNoRow(gpu.smoothed, rows), true);
            }
            EndTimingTable(s_nameColumns[0]);
        }
        ImGui::SeparatorText("CPU");
        if (BeginTimingTable("cpu", s_nameColumns[1]))
        {
            // While playing: physics (docs/plans/physics.md, PH1), measured on the CPU each frame (in the
            // CPU's list since 2026-11-03: the author), in the Game group.
            std::string physicsLabel;
            if (physics)
            {
                char label[128];
                snprintf(label, sizeof(label), "Physics (%u step%s, %u bodies, %u moving)", physics->steps, physics->steps == 1 ? "" : "s",
                    physics->bodies, physics->moving);
                physicsLabel = label;
            }
            GroupedCpuRows(profiler, profiler.CpuTimes(), physicsLabel, physics ? physics->milliseconds : 0.0);
            EndTimingTable(s_nameColumns[1]);
        }
        ImGui::PopStyleColor(2);
        DrawMemory(stats);
        int row = 0;   // (the lines below, shaded in turn too)

        ImGui::SeparatorText("Scene");
        RowShade(row++);
        ImGui::Text("%zu instances, %u entities, %zu in the TLAS", stats.instances, stats.entities, stats.gpuInstances);
        if (!stats.tlas.empty())
        {
            RowShade(row++);
            ImGui::TextUnformatted(stats.tlas.c_str());
            ImGui::SetItemTooltip("Each frame the TLAS (the ray tracing structure over every instance) is refitted, about a fifth "
                                  "of the cost: its layout kept, its boxes fitted to where things are now; or built, laid out again "
                                  "(Stats: TLAS build). It's built after things are placed, added or removed (changes), after "
                                  "instances move (moves: jumps are teleports, such as grass appearing at its Detail Distance as "
                                  "the camera travels), while solid particles fly, or with View > Debug > Measurements > Rebuild "
                                  "the TLAS Every Frame on.");
        }
        RowShade(row++);
        ImGui::Text("%zu render meshes", stats.renderMeshes);
        if (stats.decals > 0 || stats.decalsNotDrawn > 0)
        {
            RowShade(row++);
            if (stats.decalsNotDrawn > 0)
                ImGui::Text("%u decals (%u not drawn), at most %u in a cell", stats.decals, stats.decalsNotDrawn, stats.decalsMostInCell);
            else
                ImGui::Text("%u decals, at most %u in a cell", stats.decals, stats.decalsMostInCell);
            ImGui::SetItemTooltip("Decals drawn; and the most that touch one 2 m cell of the grid surfaces find them from (at most "
                                  "8 are drawn over one point). Not drawn: a decal whose material can't be read, or more than fit.");
        }
        // How the ECS has grouped the scene (spec 01, archetype fragmentation): the engine's own
        // bookkeeping, folded away unless asked for (2026-11-04: "do you think we still need
        // all this stuff in scene?"), and its fold kept as the other groups' are.
        static bool s_tablesOpen = false;
        RowShade(row++);
        char tablesLabel[96];
        snprintf(tablesLabel, sizeof(tablesLabel), "Storage tables: %zu, %s of component data###tables", stats.tables.size(),
            FormatBytes(stats.componentBytes).c_str());
        ImGui::SetNextItemOpen(s_tablesOpen, ImGuiCond_Always);
        s_tablesOpen = ImGui::TreeNodeEx(tablesLabel, ImGuiTreeNodeFlags_NoTreePushOnOpen);
        ImGui::SetItemTooltip("The scene's entities grouped by which components they have (each group a table in memory), "
                              "fullest first. Many small tables slow the engine's queries; it's for finding that.");
        if (s_tablesOpen)
        {
            const size_t shown = std::min<size_t>(stats.tables.size(), 20);
            for (size_t i = 0; i < shown; ++i)
            {
                RowShade(row++);
                ImGui::TextDisabled("  %7u x %3u bytes  %s", stats.tables[i].entities, stats.tables[i].bytesPerEntity,
                    stats.tables[i].type.c_str());
            }
            if (stats.tables.size() > shown)
            {
                RowShade(row++);
                ImGui::TextDisabled("  ... %zu more", stats.tables.size() - shown);
            }
        }
        if (stats.leaningInstances > 0 || stats.deformedCopies > 0)
        {
            RowShade(row++);
            ImGui::Text("Moving meshes: %zu leaning instances, %zu deformed mesh copies (%zu vertices)", stats.leaningInstances,
                stats.deformedCopies, stats.deformedVertices);
            ImGui::SetItemTooltip("Lean tilts whole instances (any number, cheaply). Deform moves the vertices of a few copies of "
                                  "each mesh that its instances share (a material's Copies), or one copy per instance (Per Instance). "
                                  "Their costs are the GPU timings Lean, Deform, Deform refit and TLAS build (or TLAS refit, while only swaying).");
        }
        if (stats.skinnedCopies > 0 || stats.animators > 0)
        {
            RowShade(row++);
            ImGui::Text("Characters: %zu skinned, %zu posed, %zu skinned last frame (%zu vertices), %zu Animators, %zu sockets",
                stats.skinnedCopies, stats.skinnedPosed, stats.skinnedMoving, stats.skinnedVertices, stats.animators, stats.sockets);
            ImGui::SetItemTooltip("Each placed skinned mesh has its own copy of its vertices, moved by its pose when the pose changes "
                                  "(a character holding still, or in its rest pose, costs nothing). Their costs are the GPU timings "
                                  "Skinning, Skinning refit and TLAS build. View > Debug > Measurements > Freeze Characters holds "
                                  "every pose, to compare.");
        }
        if (stats.treeEntities > 0)
        {
            RowShade(row++);
            ImGui::Text("Terrain trees: %zu standing, %zu instances kept", stats.trees, stats.treeEntities);
            ImGui::SetItemTooltip("Trees stand everywhere their rules say, all of them, at any distance (shadows and outlines far "
                                  "away). Each is one TLAS entry; trees whose materials sway move their vertices in a few shared "
                                  "copies per tree mesh (Deform).");
        }
        if (stats.soundsPlaying > 0 || stats.soundsHeld > 0)
        {
            RowShade(row++);
            ImGui::Text("Sound: %zu playing (%zu streamed), %zu files held, %s", stats.soundsPlaying, stats.soundsStreaming,
                stats.soundsHeld, FormatBytes(stats.soundBytesHeld).c_str());
            ImGui::SetItemTooltip("Sounds the game plays. A short one's file is read the first time it plays and held in memory, "
                                  "so later plays start at once (the files held, and their memory, as stored: compressed formats "
                                  "stay small). A long one (over 2 MB: music, ambience) is streamed instead, read a little ahead "
                                  "while it plays. Mixing runs on its own thread; the CPU's Sound row is the game's frame "
                                  "starting, moving and stopping them.");
        }
        if (stats.grassEntities > 0)
        {
            RowShade(row++);
            ImGui::Text("Terrain grass: %zu clumps showing, %zu instances kept", stats.grassClumps, stats.grassEntities);
            ImGui::SetItemTooltip("Grass grows in tiles around the camera, out to each Terrain's Detail Distance. Its instances "
                                  "are kept and moved as the camera goes (hidden ones scaled to nothing), so the GPU scene isn't "
                                  "rebuilt; each is one TLAS entry, leaned by the wind every frame.");
        }
        if (stats.sceneLoadMs > 0.0)
        {
            RowShade(row++);
            ImGui::Text("Loaded in %.0f ms", stats.sceneLoadMs);
            const EngineStats::LoadParts& parts = stats.sceneLoadParts;
            ImGui::SetItemTooltip("The last time the scene was opened: reading it and its meshes %.0f ms; meshes and textures to the "
                                  "graphics card %.0f ms (%.0f ms of it cut-out surfaces' opacity micromaps); ray-tracing structures "
                                  "%.0f ms. The editor can't redraw meanwhile.", parts.readMs, parts.uploadMs, parts.micromapMs, parts.blasMs);
        }
        if (!stats.lastUpdateWhat.empty())
        {
            RowShade(row++);
            ImGui::Text("Last %s: %.0f ms to reach every instance", stats.lastUpdateWhat.c_str(), stats.lastUpdateMs);
        }

    }
}
