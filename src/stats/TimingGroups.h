// RayEngine - the Stats panel's GPU timings sorted into groups (Rendering, Geometry, Sky and
// Clouds, Fog, Water, Particles, Editor), each with its total, so a feature's whole cost reads at a glance and
// a group can be folded away (2026-10-22). GPU-free: the panel draws what this decides.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string_view>
#include <vector>

namespace ray
{
    enum class TimingGroup
    {
        Rendering,
        Geometry,
        SkyAndClouds,
        Fog,
        Water,
        Particles,   // (particles P1)
        Editor,
        Other,   // (a timing no group names yet: shown, never lost)
        Count
    };

    [[nodiscard]] const char* TimingGroupName(TimingGroup group);

    // The group a GPU timing belongs to, by its name. A part (its name indented: "  PT: shade") goes
    // with the timing it's inside of, which the grouping takes care of.
    [[nodiscard]] TimingGroup GpuTimingGroup(std::string_view name);

    // A timing measured inside the one before it (its name starts with a space): shown indented under
    // it, and not added to its group's total again.
    [[nodiscard]] bool IsTimingPart(std::string_view name);

    struct TimingRow
    {
        std::string_view name;
        double milliseconds = 0.0;
        bool recent = true;   // measured lately (else its last time, dimmed: Profiler::IsRecent)
    };

    struct TimingGroupRows
    {
        TimingGroup group = TimingGroup::Other;
        std::vector<size_t> rows;   // indices into the timings, in the order they ran
        double total = 0.0;         // the recent, whole (not part) timings' milliseconds
        bool anyRecent = false;     // false: everything in it is a last time (the group is dimmed)
    };

    // A timing taken after the GPU frame's own measure ends (Profiler::EndGpuFrame): the game's UI, the
    // editor's selection outline, the Resolution Scale's stretch. Not part of "GPU 00.00 ms".
    [[nodiscard]] bool IsOutsideGpuFrame(std::string_view name);

    // The GPU frame's time that no row holds (2026-11-13, the performance pass: the rows of the author's
    // test frame came about 1.5 ms short of the GPU's total, read from two screenshots): `gpuFrame`
    // less the recent whole timings inside it (parts and those outside it left out). Work between
    // the timed passes: uploads, state changes, anything nobody timed. Never below 0.
    [[nodiscard]] double GpuTimeInNoRow(double gpuFrame, const std::vector<TimingRow>& timings);

    // The timings sorted into groups, in TimingGroup's order; groups with nothing in them left out.
    [[nodiscard]] std::vector<TimingGroupRows> GroupTimings(const std::vector<TimingRow>& timings);

    // The CPU timings' groups (2026-11-16: "Stats panel CPU consolidation, add dropdown
    // categories similar to GPU section"), folded as the GPU's are.
    enum class CpuTimingGroup
    {
        Game,        // the game's code (and its systems, as parts), physics, animation, its UI
        Scene,       // the scene handed to the GPU: transforms, the instance list, the light list
        Rendering,   // recording the frame's GPU work
        Editor,      // the editor's own: watching the project's files
        Other,       // (a timing no group names yet: shown, never lost)
        Count
    };
    [[nodiscard]] const char* CpuTimingGroupName(CpuTimingGroup group);
    [[nodiscard]] CpuTimingGroup CpuTimingGroupOf(std::string_view name);
    struct CpuTimingGroupRows
    {
        CpuTimingGroup group = CpuTimingGroup::Other;
        std::vector<size_t> rows;
        double total = 0.0;
        bool anyRecent = false;
    };
    // As GroupTimings, by CpuTimingGroupOf, in CpuTimingGroup's order.
    [[nodiscard]] std::vector<CpuTimingGroupRows> GroupCpuTimings(const std::vector<TimingRow>& timings);
}
