// RayEngine - the Stats panel's GPU timing groups.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/TimingGroups.h"

namespace ray
{
    const char* TimingGroupName(TimingGroup group)
    {
        switch (group)
        {
        case TimingGroup::Rendering: return "Rendering";
        case TimingGroup::Geometry: return "Geometry";
        case TimingGroup::SkyAndClouds: return "Sky and Clouds";
        case TimingGroup::Fog: return "Fog";
        case TimingGroup::Water: return "Water";
        case TimingGroup::Particles: return "Particles";
        case TimingGroup::Editor: return "Editor";
        default: return "Other";
        }
    }

    bool IsTimingPart(std::string_view name)
    {
        return !name.empty() && name.front() == ' ';
    }

    TimingGroup GpuTimingGroup(std::string_view name)
    {
        const auto starts = [&](std::string_view prefix) { return name.substr(0, prefix.size()) == prefix; };
        // (The names the passes give their GpuScope; a new pass's timing lands in Other until listed here.)
        if (starts("Fog") || starts("Volumes"))
            return TimingGroup::Fog;   // (its grid's passes, and the fog in reflections)
        if (starts("Sky and clouds"))
            return TimingGroup::SkyAndClouds;
        if (starts("Ocean waves") || starts("Foam") || starts("Shore") || starts("Swash") || starts("Spray") || starts("Caustics") || starts("Wakes"))
            return TimingGroup::Water;
        if (starts("Particles"))
            return TimingGroup::Particles;
        if (starts("TLAS build") || starts("TLAS refit") || starts("Deform") || starts("Lean") || starts("Skinning"))
            return TimingGroup::Geometry;
        if (starts("UI"))
            return TimingGroup::Rendering;   // (the game's UI over the picture)
        if (starts("Selection outline"))
            return TimingGroup::Editor;
        if (starts("Primary rays") || starts("Direct light") || starts("Skin light") || starts("Hair light") || starts("Bounce light") || starts("Reflection layer") || starts("Denoiser") || starts("Composite")
            || starts("Frosted glass") || starts("Post effects") || starts("Path tracing") || starts("Light positions")
            || starts("Light tiles") || starts("Light tree") || starts("Sky tiles") || starts("Resolution Scale"))
            return TimingGroup::Rendering;   // (Sky tiles: the sky's brightness table for picking light directions)
        return TimingGroup::Other;
    }

    bool IsOutsideGpuFrame(std::string_view name)
    {
        const auto starts = [&](std::string_view prefix) { return name.substr(0, prefix.size()) == prefix; };
        return starts("UI") || starts("Selection outline") || starts("Resolution Scale");
    }

    double GpuTimeInNoRow(double gpuFrame, const std::vector<TimingRow>& timings)
    {
        double rows = 0.0;
        for (const TimingRow& timing : timings)
            if (timing.recent && !IsTimingPart(timing.name) && !IsOutsideGpuFrame(timing.name))
                rows += timing.milliseconds;
        return gpuFrame > rows ? gpuFrame - rows : 0.0;
    }

    namespace
    {
        // Sorts timings into groups by `classify` (a part goes with the whole before it).
        template <typename Rows, typename Group, typename Classify>
        std::vector<Rows> GroupBy(const std::vector<TimingRow>& timings, Classify classify)
        {
            std::vector<Rows> groups(static_cast<size_t>(Group::Count));
            for (size_t g = 0; g < groups.size(); ++g)
                groups[g].group = Group(g);
            Group owner = Group::Other;
            for (size_t i = 0; i < timings.size(); ++i)
            {
                const TimingRow& timing = timings[i];
                const bool part = IsTimingPart(timing.name);
                if (!part)
                    owner = classify(timing.name);
                Rows& group = groups[size_t(owner)];
                group.rows.push_back(i);
                if (timing.recent)
                {
                    group.anyRecent = true;
                    if (!part)
                        group.total += timing.milliseconds;
                }
            }
            std::vector<Rows> shown;
            for (Rows& group : groups)
                if (!group.rows.empty())
                    shown.push_back(std::move(group));
            return shown;
        }
    }

    const char* CpuTimingGroupName(CpuTimingGroup group)
    {
        switch (group)
        {
        case CpuTimingGroup::Game: return "Game";
        case CpuTimingGroup::Scene: return "Scene";
        case CpuTimingGroup::Rendering: return "Rendering";
        case CpuTimingGroup::Editor: return "Editor";
        default: return "Other";
        }
    }

    CpuTimingGroup CpuTimingGroupOf(std::string_view name)
    {
        const auto starts = [&](std::string_view prefix) { return name.substr(0, prefix.size()) == prefix; };
        // (The names CpuScope and AddCpuTime are given; a new one lands in Other until listed here.)
        if (starts("Game code") || starts("Physics") || starts("Animation") || starts("UI") || starts("Sound") || starts("Navigation"))
            return CpuTimingGroup::Game;
        if (starts("World transforms") || starts("GPU scene") || starts("Light list") || starts("Transforms"))
            return CpuTimingGroup::Scene;
        if (starts("Record frame"))
            return CpuTimingGroup::Rendering;
        if (starts("Asset watch"))
            return CpuTimingGroup::Editor;
        return CpuTimingGroup::Other;
    }

    std::vector<CpuTimingGroupRows> GroupCpuTimings(const std::vector<TimingRow>& timings)
    {
        return GroupBy<CpuTimingGroupRows, CpuTimingGroup>(timings, CpuTimingGroupOf);
    }

    std::vector<TimingGroupRows> GroupTimings(const std::vector<TimingRow>& timings)
    {
        return GroupBy<TimingGroupRows, TimingGroup>(timings, GpuTimingGroup);
    }
}
