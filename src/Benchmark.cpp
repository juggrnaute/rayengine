// RayEngine - step 9's measurement.
// Copyright (c) 2026 RayEngine contributors.

#include "Benchmark.h"

#include "Viewer.h"
#include "editor/Commands.h"
#include "editor/PlacementEdits.h"
#include "project/AssetMeta.h"
#include "scene/SceneFiles.h"
#include "stats/EngineStats.h"
#include "stats/Stopwatch.h"

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <json/json.h>

#include <algorithm>
#include <filesystem>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        // One frame, waited for: what it costs from the CPU's start to the GPU's end.
        double Frame(Viewer& viewer)
        {
            Stopwatch timer;
            viewer.RenderOffscreenFrame();
            viewer.WaitForGpu();
            return timer.Milliseconds();
        }

        Json::Value Budget(double measured, double budget)
        {
            Json::Value value;
            value["ms"] = measured;
            value["budgetMs"] = budget;
            value["withinBudget"] = measured <= budget;
            return value;
        }

        void Say(const char* what, double ms, double budget)
        {
            log::info("Benchmark: %-46s %8.1f ms  (budget %.0f ms: %s)", what, ms, budget, ms <= budget ? "ok" : "OVER");
        }
    }

    bool RunBenchmark(Viewer& viewer, app::DeviceManager& deviceManager, const std::string& path)
    {
        SceneDocument* document = viewer.Document();
        if (!document)
        {
            log::error("Benchmark: no scene is open (see the messages above).");
            return false;
        }
        Json::Value out;
        out["gpu"] = deviceManager.GetRendererString();
        out["instances"] = Json::UInt64(document->InstanceCount());
        out["sceneOpenMs"] = viewer.Stats().sceneLoadMs;

        // Warm up (shaders, the first TLAS build), then a steady frame.
        for (int i = 0; i < 30; ++i)
            Frame(viewer);
        double idle = 0.0;
        const int idleFrames = 60;
        for (int i = 0; i < idleFrames; ++i)
            idle += Frame(viewer);
        out["frameMs"] = idle / idleFrames;

        // Select all and move: every scene line at the top level (what hangs under them moves with
        // them), moved 10 cm further each frame for ten frames, as a move-handle drag sends it.
        EditorScene scene(viewer.World(), *document);
        CommandHistory history;
        std::vector<SetPlacementCommand::Change> targets;
        for (const flecs::entity line : document->InstancesInOrder())
            if (document->ParentAddress(line).empty())
            {
                const SceneDocument::Placement placement = document->GetPlacement(line);
                targets.push_back({ line.get<InstanceInfo>().id, placement, placement, line.id() });
            }
        double moveTotal = 0.0, moveWorst = 0.0;
        for (int step = 1; step <= 10; ++step)
        {
            Stopwatch timer;
            std::vector<SetPlacementCommand::Change> changes = targets;
            for (SetPlacementCommand::Change& change : changes)
                change.after.position.x += 0.1f * float(step);
            history.Execute(std::make_unique<SetPlacementCommand>(std::move(changes), 1, "Move"), scene);
            viewer.RenderOffscreenFrame();
            viewer.WaitForGpu();
            const double ms = timer.Milliseconds();
            moveTotal += ms;
            moveWorst = std::max(moveWorst, ms);
        }
        history.EndGesture();
        Stopwatch undoTimer;
        history.Undo(scene);
        Frame(viewer);
        const double undoMs = undoTimer.Milliseconds();
        out["moveAll"] = Budget(moveWorst, 100.0);
        out["moveAll"]["averageMs"] = moveTotal / 10.0;
        out["moveAll"]["moved"] = Json::UInt64(targets.size());
        out["moveAllUndoMs"] = undoMs;

        // A prefab edit seen on every instance: every prefab read again, the scene updated in
        // place, and the frame that shows it.
        Stopwatch prefabTimer;
        viewer.RefreshPrefabsNow();
        Frame(viewer);
        const double prefabMs = prefabTimer.Milliseconds();
        out["prefabEdit"] = Budget(prefabMs, 1000.0);

        // Saving: the scene as text, written to a file beside the system's temporary files (the
        // scene's own file isn't touched).
        const std::filesystem::path copy = std::filesystem::temp_directory_path() / "rayengine-benchmark.scene";
        Stopwatch saveTimer;
        const bool saved = WriteTextFile(copy, FormatSceneFile(document->SaveScene()));
        const double saveMs = saveTimer.Milliseconds();
        std::error_code ec;
        std::filesystem::remove(copy, ec);
        out["save"] = Budget(saveMs, 5000.0);
        out["sceneOpen"] = Budget(viewer.Stats().sceneLoadMs, 5000.0);

        // Everything the Stats panel knows (passes, memory), for comparing machines.
        viewer.MutableProfiler().Collect();
        Json::Value stats;
        Json::CharReaderBuilder builder;
        std::string errors;
        const std::string text = FormatStatsJson(viewer.Stats(), viewer.GetProfiler());
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (reader->parse(text.data(), text.data() + text.size(), &stats, &errors))
            out["stats"] = stats;

        log::info("Benchmark on %s, %zu instances:", deviceManager.GetRendererString(), document->InstanceCount());
        Say("open the scene", viewer.Stats().sceneLoadMs, 5000.0);
        Say("select all and move (worst frame, CPU + GPU)", moveWorst, 100.0);
        log::info("Benchmark: %-46s %8.1f ms", "  (average frame of the move)", moveTotal / 10.0);
        Say("a prefab edit seen on every instance", prefabMs, 1000.0);
        Say("save the scene", saveMs, 5000.0);
        log::info("Benchmark: %-46s %8.1f ms", "a frame with nothing changing", idle / idleFrames);
        if (!saved)
            log::warning("Benchmark: the save test couldn't write %s.", ToUtf8(copy).c_str());

        Json::StreamWriterBuilder writer;
        writer["indentation"] = "  ";
        if (!WriteTextFile(FromUtf8(path), Json::writeString(writer, out) + "\n"))
        {
            log::error("Benchmark: couldn't write %s", path.c_str());
            return false;
        }
        log::info("Benchmark: written to %s", path.c_str());
        return true;
    }
}
