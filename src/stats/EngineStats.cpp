// RayEngine - engine stats.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/EngineStats.h"
#include "stats/TimingGroups.h"

#include <json/json.h>
#include <cmath>
#include <cstdio>

namespace ray
{
    std::string FormatBytes(uint64_t bytes)
    {
        char text[32];
        if (bytes >= 1024ull * 1024 * 1024)
            std::snprintf(text, sizeof(text), "%.2f GB", double(bytes) / (1024.0 * 1024 * 1024));
        else if (bytes >= 1024ull * 1024)
            std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / (1024.0 * 1024));
        else if (bytes >= 1024)
            std::snprintf(text, sizeof(text), "%.0f KB", double(bytes) / 1024.0);
        else
            std::snprintf(text, sizeof(text), "%llu bytes", static_cast<unsigned long long>(bytes));
        return text;
    }

    static Json::Value Milliseconds(double value)
    {
        return std::round(value * 1000.0) / 1000.0;   // microsecond precision is plenty
    }

    static Json::Value Timings(const std::vector<const Profiler::Timing*>& timings)
    {
        Json::Value list(Json::arrayValue);
        for (const Profiler::Timing* timing : timings)
        {
            Json::Value entry;
            entry["name"] = timing->name;
            if (timing->totalSamples > 0)
            {
                entry["recentMs"] = Milliseconds(timing->smoothed);
                entry["averageMs"] = Milliseconds(timing->Average());
                entry["samples"] = timing->totalSamples;
            }
            else
                entry["lastMs"] = Milliseconds(timing->smoothed);   // ran only now and then (after an edit), not every frame
            list.append(entry);
        }
        return list;
    }

    std::string GraphicsCardName(std::string name)
    {
        for (const char* mark : { "(R)", "(TM)", "(r)", "(tm)" })
            for (size_t at; (at = name.find(mark)) != std::string::npos;)
                name.erase(at, std::string(mark).size());
        while (!name.empty() && name.back() == ' ')
            name.pop_back();
        auto starts = [&](const char* s) { return name.rfind(s, 0) == 0; };
        auto has = [&](const char* s) { return name.find(s) != std::string::npos; };
        const char* maker = has("GeForce") || has("Quadro") || has("TITAN") || starts("RTX ") || starts("Tesla") ? "NVIDIA"
            : has("Radeon") || has("FirePro") ? "AMD"
            : has("Arc") || has("Iris") || has("UHD Graphics") ? "Intel"
            : starts("M1") || starts("M2") || starts("M3") || starts("M4") || starts("M5") ? "Apple"
            : nullptr;
        if (maker && !starts(maker) && !(std::string(maker) == "AMD" && starts("ATI")))
            name = std::string(maker) + " " + name;
        return name;
    }

    std::string FormatStatsJson(const EngineStats& stats, const Profiler& profiler)
    {
        Json::Value root;
        root["renderer"] = stats.renderer;
        root["graphicsApi"] = stats.graphicsApi;
        root["graphicsCard"] = stats.gpu;
        root["resolution"] = std::to_string(stats.width) + "x" + std::to_string(stats.height);
        root["renderResolution"] = std::to_string(stats.renderWidth) + "x" + std::to_string(stats.renderHeight);
        root["resolutionMode"] = stats.resolutionMode;
        root["bounces"] = stats.bounces;

        Json::Value& frame = root["frame"];
        frame["recentMs"] = Milliseconds(profiler.Frame().smoothed);
        frame["averageMs"] = Milliseconds(profiler.Frame().Average());
        frame["frames"] = profiler.Frame().totalSamples;
        // (The GPU frame's whole time, and what no row holds of it: stats/TimingGroups.)
        frame["gpuMs"] = Milliseconds(profiler.GpuFrame().smoothed);
        {
            std::vector<TimingRow> rows;
            for (const Profiler::Timing* timing : profiler.GpuTimes())
                rows.push_back({ timing->name, timing->smoothed, profiler.IsRecent(*timing) });
            frame["gpuInNoRowMs"] = Milliseconds(GpuTimeInNoRow(profiler.GpuFrame().smoothed, rows));
        }
        root["gpu"] = Timings(profiler.GpuTimes());
        root["cpu"] = Timings(profiler.CpuTimes());

        Json::Value& scene = root["scene"];
        scene["instances"] = Json::UInt64(stats.instances);
        scene["entities"] = stats.entities;
        scene["gpuInstances"] = Json::UInt64(stats.gpuInstances);
        scene["renderMeshes"] = Json::UInt64(stats.renderMeshes);
        scene["componentBytes"] = Json::UInt64(stats.componentBytes);
        scene["leaningInstances"] = Json::UInt64(stats.leaningInstances);
        scene["deformedCopies"] = Json::UInt64(stats.deformedCopies);
        scene["deformedVertices"] = Json::UInt64(stats.deformedVertices);
        scene["loadMs"] = Milliseconds(stats.sceneLoadMs);
        if (!stats.lastUpdateWhat.empty())
        {
            scene["lastUpdate"] = stats.lastUpdateWhat;
            scene["lastUpdateMs"] = Milliseconds(stats.lastUpdateMs);
        }
        Json::Value& tables = scene["tables"];
        tables = Json::Value(Json::arrayValue);
        for (const SceneWorld::TableInfo& table : stats.tables)
        {
            Json::Value entry;
            entry["components"] = table.type;
            entry["entities"] = table.entities;
            entry["bytesPerEntity"] = table.bytesPerEntity;
            tables.append(entry);
        }

        Json::Value& memory = root["memory"];
        memory["processBytes"] = Json::UInt64(stats.processBytes);
        if (stats.gpuMemoryKnown)
        {
            memory["gpuUsedBytes"] = Json::UInt64(stats.gpuUsedBytes);
            memory["gpuBudgetBytes"] = Json::UInt64(stats.gpuBudgetBytes);
        }
        if (stats.fogGridBytes)
        {
            memory["fogGrid"] = std::to_string(stats.fogGrid[0]) + "x" + std::to_string(stats.fogGrid[1]) + "x" + std::to_string(stats.fogGrid[2]);
            memory["fogGridBytes"] = Json::UInt64(stats.fogGridBytes);
        }
        if (!stats.memoryGroups.empty())
        {
            memory["countedBytes"] = Json::UInt64(stats.memoryCounted);
            memory["screenSizedBytes"] = Json::UInt64(stats.memoryScreen);
            if (stats.gpuMemoryKnown)
                memory["uncountedBytes"] = Json::UInt64(UncountedBytes(stats));
            Json::Value& groups = memory["groups"];
            groups = Json::Value(Json::arrayValue);
            for (const MemoryGroup& group : stats.memoryGroups)
            {
                Json::Value entry;
                entry["name"] = group.name;
                entry["bytes"] = Json::UInt64(group.bytes);
                entry["screenSizedBytes"] = Json::UInt64(group.screenBytes);
                Json::Value& items = entry["items"];
                items = Json::Value(Json::arrayValue);
                for (const MemoryItem& item : group.items)
                {
                    Json::Value line;
                    line["name"] = item.name;
                    line["bytes"] = Json::UInt64(item.bytes);
                    if (item.screen)
                        line["screenSized"] = true;
                    items.append(line);
                }
                groups.append(entry);
            }
        }

        Json::StreamWriterBuilder writer;
        writer["indentation"] = "  ";
        return Json::writeString(writer, root) + "\n";
    }

    uint64_t UncountedBytes(const EngineStats& stats)
    {
        return stats.gpuMemoryKnown && stats.gpuUsedBytes > stats.memoryCounted ? stats.gpuUsedBytes - stats.memoryCounted : 0;
    }
}
