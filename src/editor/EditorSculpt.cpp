// RayEngine - editor: sculpting a Terrain (terrain T2). The tools sit in the Terrain component in
// the Inspector, as Unity's do; a left drag in the Scene sculpts under the brush every frame, each
// frame's dab a SculptCommand, and a stroke one undo step. The brush follows the ground on the CPU
// (RayHitTerrain on the heights the tiles were made from), so it needs no GPU answer and has no lag.
// The Paint tool (T4b) is one of them: it paints a layer's weight instead of the height.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"

#include "Viewer.h"
#include "editor/EditorCamera.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "TerrainRules.h"
#include "scene/Components.h"

#include <donut/core/log.h>

#include <algorithm>
#include <cmath>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kMinBrushRadius = 0.5f;
        constexpr float kMaxBrushRadius = 500.f;

        TerrainGrid GridOf(const TerrainTileSet& set)
        {
            return { set.shape.width, set.shape.length, set.shape.height, set.shape.resolution };
        }

        // A layer's name as the Inspector shows it.
        std::string LayerLabel(const Json::Value& layer, int index)
        {
            const std::string name = layer["name"].isString() ? layer["name"].asString() : std::string();
            return std::to_string(index + 1) + ". " + (name.empty() ? std::string("Layer") : name);
        }

        // The index of the layer with this id (-1: none).
        int LayerIndex(const Json::Value& layers, const std::string& id)
        {
            const int count = layers.isArray() ? std::min(int(layers.size()), kTerrainLayers) : 0;
            for (int i = 0; i < count; ++i)
                if (layers[Json::ArrayIndex(i)]["id"].isString() && layers[Json::ArrayIndex(i)]["id"].asString() == id)
                    return i;
            return -1;
        }
    }

    void Editor::SetSculptTool(bool on)
    {
        if (on && InPrefabMode())
        {
            log::warning("Terrains are sculpted in the scene, not in prefab mode.");
            return;
        }
        if (on)
            SetScatterTool(false);
        if (!on && m_drag == Drag::Sculpt)
        {
            EndSculptStroke();
            m_drag = Drag::None;
        }
        m_sculptTool = on;
    }

    void Editor::DrawSculptTools(const std::string& instance, const ComponentView& component)
    {
        if (InPrefabMode())
        {
            ImGui::TextDisabled("Terrains are sculpted in the scene, not in prefab mode.");
            return;
        }
        const bool on = m_sculptTool && m_sculptInstance == instance;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f * m_scale, 3.f * m_scale));
        auto toolButton = [&](const char* label, SculptTool tool, const char* tip) {
            const bool chosen = on && m_sculpt.tool == tool;
            if (chosen)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
            if (ImGui::Button(label))
            {
                if (chosen)
                    SetSculptTool(false);   // (clicked again: back to the gizmo tools)
                else
                {
                    m_sculpt.tool = tool;
                    m_sculptInstance = instance;
                    m_sculptComponent = component.componentId;
                    SetSculptTool(true);
                }
            }
            if (chosen)
                ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", tip);
            ImGui::SameLine(0.f, 2.f * m_scale);
        };
        // Modes first (Sculpt, Paint, Grass; Trees next), then Sculpt's own tools on a row of their
        // own, so a new mode costs one button (2026-10-19: the row was getting crowded).
        const bool sculptMode = m_sculpt.tool != SculptTool::Paint && m_sculpt.tool != SculptTool::PaintGrass && m_sculpt.tool != SculptTool::Trees;
        auto modeButton = [&](const char* label, bool chosen, SculptTool tool, const char* tip) {
            chosen = chosen && on;
            if (chosen)
                ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
            if (ImGui::Button(label))
            {
                if (chosen)
                    SetSculptTool(false);   // (clicked again: back to the gizmo tools)
                else
                {
                    m_sculpt.tool = tool;
                    m_sculptInstance = instance;
                    m_sculptComponent = component.componentId;
                    SetSculptTool(true);
                }
            }
            if (chosen)
                ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", tip);
            ImGui::SameLine(0.f, 2.f * m_scale);
        };
        modeButton("Sculpt", sculptMode, sculptMode ? m_sculpt.tool : m_lastSculptTool,
            "Shape the ground: raise and lower, smooth, flatten, set a height (the tools below)");
        modeButton("Paint", m_sculpt.tool == SculptTool::Paint, SculptTool::Paint,
            "Paint a layer by hand on top of its rules: it shows under the brush even where a layer above would cover it. "
            "Shift paints it away; " RAY_CTRL " takes the painting back to the rules alone");
        modeButton("Grass", m_sculpt.tool == SculptTool::PaintGrass, SculptTool::PaintGrass,
            "Paint a grass type by hand on top of its rules: more grass under the brush (up to its Density), Shift for "
            "less (none at full strength); " RAY_CTRL " takes the painting back to the rules alone");
        modeButton("Trees", m_sculpt.tool == SculptTool::Trees, SculptTool::Trees,
            "Place trees of a type by hand, wherever its rules say or not, each at least most of its Spacing from the next; "
            "Shift erases trees (the rules' trees stay gone whatever the rules do); " RAY_CTRL " takes the brush's circle back to "
            "the rules alone");
        if (on && sculptMode)
        {
            ImGui::NewLine();
            toolButton("Raise / Lower", SculptTool::Raise, "Raise the ground under the brush, most in the middle; hold Shift to lower it");
            toolButton("Smooth", SculptTool::Smooth, "Soften bumps and edges: each point moves towards the average of its neighbours");
            toolButton("Flatten", SculptTool::Flatten, "Pull the ground towards the height under the brush where the stroke began");
            toolButton("Set Height", SculptTool::SetHeight, "Pull the ground towards the Height below");
            m_lastSculptTool = m_sculpt.tool;
        }
        ImGui::NewLine();
        ImGui::PopStyleVar();
        if (!on)
            return;

        // Paint: which layer (kept by its id, so reordering the layers keeps it).
        const flecs::entity entity = m_scene ? m_scene->Document().Find(instance) : flecs::entity();
        const Terrain* terrain = entity ? entity.try_get<Terrain>() : nullptr;
        const int layerCount = terrain && terrain->layers.isArray() ? std::min(int(terrain->layers.size()), kTerrainLayers) : 0;
        if (m_sculpt.tool == SculptTool::Paint && terrain)
        {
            if (LayerIndex(terrain->layers, m_paintLayer) < 0 && layerCount > 0)
            {
                const int pick = layerCount > 1 ? 1 : 0;
                const Json::Value& id = terrain->layers[Json::ArrayIndex(pick)]["id"];
                m_paintLayer = id.isString() ? id.asString() : std::string();
            }
            if (layerCount < 2)
                ImGui::TextWrapped("Painting shows one layer over another: add a second layer to the Layers list first.");
        }
        // Grass: which type (kept by its id).
        const int grassCount = terrain && terrain->grass.isArray() ? int(terrain->grass.size()) : 0;
        auto grassIndex = [&](const std::string& id) {
            for (int i = 0; i < grassCount; ++i)
                if (terrain->grass[Json::ArrayIndex(i)]["id"].isString() && terrain->grass[Json::ArrayIndex(i)]["id"].asString() == id)
                    return i;
            return -1;
        };
        auto grassLabel = [&](int i) {
            const Json::Value& entry = terrain->grass[Json::ArrayIndex(i)];
            const std::string name = entry["name"].isString() ? entry["name"].asString() : std::string();
            return name.empty() ? "Grass " + std::to_string(i + 1) : name;
        };
        // Trees: which type (kept by its id).
        const int treeCount = terrain && terrain->trees.isArray() ? int(terrain->trees.size()) : 0;
        auto treeIndex = [&](const std::string& id) {
            for (int i = 0; i < treeCount; ++i)
                if (terrain->trees[Json::ArrayIndex(i)]["id"].isString() && terrain->trees[Json::ArrayIndex(i)]["id"].asString() == id)
                    return i;
            return -1;
        };
        auto treeLabel = [&](int i) {
            const Json::Value& entry = terrain->trees[Json::ArrayIndex(i)];
            const std::string name = entry["name"].isString() ? entry["name"].asString() : std::string();
            return name.empty() ? "Tree " + std::to_string(i + 1) : name;
        };
        if (m_sculpt.tool == SculptTool::Trees && terrain)
        {
            if (treeIndex(m_treeType) < 0)
            {
                m_treeType.clear();
                for (int i = 0; i < treeCount && m_treeType.empty(); ++i)
                    if (terrain->trees[Json::ArrayIndex(i)]["id"].isString())
                        m_treeType = terrain->trees[Json::ArrayIndex(i)]["id"].asString();
            }
            if (m_treeType.empty())
                ImGui::TextWrapped("Add a tree type to the Terrain's Trees list first (and edit it once, so it gets its id).");
        }
        if (m_sculpt.tool == SculptTool::PaintGrass && terrain)
        {
            if (grassIndex(m_paintGrass) < 0)
            {
                m_paintGrass.clear();
                for (int i = 0; i < grassCount && m_paintGrass.empty(); ++i)
                    if (terrain->grass[Json::ArrayIndex(i)]["id"].isString())
                        m_paintGrass = terrain->grass[Json::ArrayIndex(i)]["id"].asString();
            }
            if (m_paintGrass.empty())
                ImGui::TextWrapped("Add a grass type to the Terrain's Grass list first (and edit it once, so it gets its id).");
        }
        if (widgets::BeginProperties("sculpt"))
        {
            auto number = [&](const char* label, float* value, float speed, float lo, float hi, const char* format, const char* tip,
                              ImGuiSliderFlags flags = 0) {
                widgets::PropertyLabel(label);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", tip);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::DragFloat((std::string("##") + label).c_str(), value, speed, lo, hi, format, ImGuiSliderFlags_AlwaysClamp | flags);
            };
            number("Brush Size", &m_sculpt.radius, 0.25f, kMinBrushRadius, kMaxBrushRadius, "%.1f m",
                "The brush's radius. [ and ] change it too.", ImGuiSliderFlags_Logarithmic);
            number("Strength", &m_sculpt.strength, 0.005f, 0.f, 1.f, "%.2f", "How fast the brush works while held.");
            number("Falloff", &m_sculpt.falloff, 0.005f, 0.f, 1.f, "%.2f",
                "How much of the brush softens towards its edge: 0 a hard edge, 1 soft from the middle out.");
            if (m_sculpt.tool == SculptTool::SetHeight)
                number("Height", &m_sculpt.height, 0.1f, 0.f, 100000.f, "%.1f m",
                    "The height Set Height pulls towards, in metres above the Terrain's position (within its Height).");
            if (m_sculpt.tool == SculptTool::Paint && terrain && layerCount > 0)
            {
                widgets::PropertyLabel("Layer");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("The layer to paint. Painting it raises it and lowers the layers above it, so it shows.");
                ImGui::SetNextItemWidth(-FLT_MIN);
                const int chosen = LayerIndex(terrain->layers, m_paintLayer);
                const std::string preview = chosen >= 0 ? LayerLabel(terrain->layers[Json::ArrayIndex(chosen)], chosen) : std::string();
                if (ImGui::BeginCombo("##paintLayer", preview.c_str()))
                {
                    for (int i = 0; i < layerCount; ++i)
                    {
                        const Json::Value& layer = terrain->layers[Json::ArrayIndex(i)];
                        ImGui::PushID(i);
                        if (ImGui::Selectable(LayerLabel(layer, i).c_str(), i == chosen) && layer["id"].isString())
                            m_paintLayer = layer["id"].asString();
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            if (m_sculpt.tool == SculptTool::Trees && terrain && treeCount > 0)
            {
                widgets::PropertyLabel("Tree");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("The tree type to place or erase.");
                ImGui::SetNextItemWidth(-FLT_MIN);
                const int chosen = treeIndex(m_treeType);
                const std::string preview = chosen >= 0 ? treeLabel(chosen) : std::string();
                if (ImGui::BeginCombo("##treeType", preview.c_str()))
                {
                    for (int i = 0; i < treeCount; ++i)
                    {
                        const Json::Value& id = terrain->trees[Json::ArrayIndex(i)]["id"];
                        ImGui::PushID(i);
                        if (ImGui::Selectable(treeLabel(i).c_str(), i == chosen) && id.isString())
                            m_treeType = id.asString();
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            if (m_sculpt.tool == SculptTool::PaintGrass && terrain && grassCount > 0)
            {
                widgets::PropertyLabel("Grass");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("The grass type to paint.");
                ImGui::SetNextItemWidth(-FLT_MIN);
                const int chosen = grassIndex(m_paintGrass);
                const std::string preview = chosen >= 0 ? grassLabel(chosen) : std::string();
                if (ImGui::BeginCombo("##paintGrass", preview.c_str()))
                {
                    for (int i = 0; i < grassCount; ++i)
                    {
                        const Json::Value& id = terrain->grass[Json::ArrayIndex(i)]["id"];
                        ImGui::PushID(i);
                        if (ImGui::Selectable(grassLabel(i).c_str(), i == chosen) && id.isString())
                            m_paintGrass = id.asString();
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            }
            widgets::EndProperties();
        }
        const bool paintTool = m_sculpt.tool == SculptTool::Paint || m_sculpt.tool == SculptTool::PaintGrass;
        ImGui::TextDisabled(m_sculpt.tool == SculptTool::Trees ? "Drag in the Scene to place trees (Shift erases, " RAY_CTRL " restores the rules). A stroke is one undo step."
            : paintTool ? "Drag in the Scene to paint. A stroke is one undo step."
                        : "Drag in the Scene to sculpt. A stroke is one undo step.");
    }

    void Editor::UpdateSculptBrush(const ImVec2& origin, const ImVec2& size)
    {
        if (!m_sculptTool || !m_scene)
            return;
        if (InPrefabMode())
        {
            SetSculptTool(false);
            return;
        }
        // The tool belongs to the Terrain it was picked on: selecting something else puts it away.
        const std::vector<std::string>& selection = m_scene->Selection();
        if (m_drag != Drag::Sculpt && (selection.empty() || selection.back() != m_sculptInstance))
        {
            SetSculptTool(false);
            return;
        }
        const flecs::entity entity = m_scene->Document().Find(m_sculptInstance);
        const Terrain* terrain = entity ? entity.try_get<Terrain>() : nullptr;
        const WorldTransform* transform = entity ? entity.try_get<WorldTransform>() : nullptr;
        const TerrainTileSet* set = entity ? m_viewer.TerrainTilesOf(entity.id()) : nullptr;
        if (!terrain || !transform || !set || !set->base || set->heights.empty())
            return;   // (not drawn: disabled, or not made yet)

        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 mouse = io.MousePos;
        const bool inside = mouse.x >= origin.x && mouse.y >= origin.y && mouse.x < origin.x + size.x && mouse.y < origin.y + size.y;
        const bool sculpting = m_drag == Drag::Sculpt;
        if (!inside && !sculpting)
            return;

        // The ground under the cursor, in the terrain's own metres (from its corner).
        const TerrainGrid grid = GridOf(*set);
        const float3 corner = transform->value.m_translation;
        float3 rayOrigin, direction;
        m_viewer.ViewportRay(float2((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y), rayOrigin, direction);
        const std::optional<float3> hit = RayHitTerrain(grid, set->heights, corner, rayOrigin, direction);
        if (!hit)
            return;
        const float2 centre(hit->x - corner.x, hit->z - corner.z);

        // The brush's circle on the ground, in the accent colour (red while lowering or painting away).
        const bool painting = m_sculpt.tool == SculptTool::Paint || m_sculpt.tool == SculptTool::PaintGrass || m_sculpt.tool == SculptTool::Trees;
        const bool lowering = (m_sculpt.tool == SculptTool::Raise || painting) && io.KeyShift;
        {
            const EditorCamera& camera = m_viewer.Camera();
            const ImU32 colour = lowering ? IM_COL32(230, 90, 80, 255)
                : painting && io.KeyCtrl ? IM_COL32(200, 200, 200, 255) : kEditorAccent;
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            constexpr int kSegments = 64;
            ImVec2 points[kSegments];
            int count = 0;
            for (int i = 0; i < kSegments; ++i)
            {
                const float turn = 2.f * PI_f * float(i) / float(kSegments);
                const float2 at = centre + m_sculpt.radius * float2(std::cos(turn), std::sin(turn));
                const float3 world = corner + float3(at.x, HeightAt(grid, set->heights, at), at.y);
                float2 pixel;
                if (!ProjectToViewport(camera.Position(), camera.Forward(), camera.Up(), camera.verticalFovDegrees,
                        float2(size.x, size.y), world, pixel))
                    continue;
                points[count++] = ImVec2(origin.x + pixel.x, origin.y + pixel.y);
            }
            if (count == kSegments)
                drawList->AddPolyline(points, count, colour, 2.f * m_scale, ImDrawFlags_Closed);
            drawList->AddCircleFilled(mouse, 2.f * m_scale, colour);
        }
        if (!sculpting || m_sculptStroke.failed)
            return;

        // This frame's dab.
        TerrainEditStore& store = Terrains();
        const int n = grid.resolution;
        const bool first = !m_sculptStroke.started;
        if (first)
        {
            // Copy on write (decision 0007): a terrain without data, or whose data another Terrain
            // also shows (a duplicate), gets data of its own with the stroke's first dab.
            const std::string current = terrain->data;
            bool shared = current.empty() || Terrains().Unreadable(current);   // (an unreadable file is never written over)
            if (!shared)
                m_scene->World().World().each([&](flecs::entity other, const Terrain& otherTerrain) {
                    shared = shared || (other != entity && otherTerrain.data == current && !other.has<Stage>());
                });
            m_sculptStroke.fromData = current;
            m_sculptStroke.makesData = shared;
            m_sculptStroke.data = shared ? NewTerrainDataId() : current;
            m_sculptStroke.target = HeightAt(grid, set->heights, centre);   // (Flatten's)
            m_sculptStroke.started = true;
        }
        if (painting)
        {
            if (m_sculpt.tool == SculptTool::Trees)
                TreeDab(entity, *terrain, *set, centre, lowering, io.KeyCtrl);
            else if (m_sculpt.tool == SculptTool::PaintGrass)
                PaintGrassDab(entity, *terrain, *set, centre, lowering, io.KeyCtrl);
            else
                PaintDab(entity, *terrain, *set, centre, lowering, io.KeyCtrl);
            return;
        }
        // Read from the data as it is now: before the first dab makes the new data, the old one.
        const std::string& readFrom = first && m_sculptStroke.makesData ? m_sculptStroke.fromData : m_sculptStroke.data;
        const SampleRect rect = grid.Around(centre, m_sculpt.radius);
        if (rect.Empty())
            return;
        std::vector<float> wholeCopy;
        const std::vector<float>* whole = nullptr;
        const TerrainEdits* edits = readFrom.empty() ? nullptr : store.Find(readFrom);
        if (edits && edits->resolution == n && edits->sculpt.size() == size_t(n) * size_t(n))
            whole = &edits->sculpt;
        else
        {
            wholeCopy = readFrom.empty() ? std::vector<float>(size_t(n) * size_t(n), 0.f) : store.Sculpt(readFrom, n, { 0, 0, n, n });
            whole = &wholeCopy;
        }
        SculptBrush brush = m_sculpt;
        brush.invert = lowering;
        brush.height = std::clamp(brush.height, 0.f, grid.height);
        const float seconds = std::clamp(io.DeltaTime, 0.f, 0.1f);   // (a stall doesn't make one huge dab)

        SculptCommand::Dab dab;
        dab.instance = m_sculptInstance;
        dab.componentId = m_sculptComponent;
        dab.data = m_sculptStroke.data;
        dab.resolution = n;
        dab.rect = rect;
        dab.before = readFrom.empty() ? std::vector<float>(size_t(rect.x1 - rect.x0) * size_t(rect.z1 - rect.z0), 0.f)
                                      : store.Sculpt(readFrom, n, rect);
        dab.after = ray::ApplyBrush(brush, grid, *set->base, *whole, centre, seconds, m_sculptStroke.target, rect);
        dab.makesData = first && m_sculptStroke.makesData;
        dab.fromData = m_sculptStroke.fromData;
        Execute(std::make_unique<SculptCommand>(std::move(dab), m_sculptStroke.gesture));
        if (first && m_sculptStroke.makesData && entity.get<Terrain>().data != m_sculptStroke.data)
        {
            log::warning("Couldn't give this Terrain data of its own to sculpt into; the stroke stops.");
            m_sculptStroke.failed = true;
        }
    }

    void Editor::PaintDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, float2 centre,
        bool less, bool clear)
    {
        // One command per layer the dab changes (the painted one and those above it), sharing the
        // stroke's gesture; the first of the first dab makes the data when the stroke needs its own.
        TerrainEditStore& store = Terrains();
        const int resolution = TerrainWeightResolution(terrain.splatResolution);
        const int count = terrain.layers.isArray() ? std::min(int(terrain.layers.size()), kTerrainLayers) : 0;
        const SampleRect texels = PaintTexels(set.shape.width, set.shape.length, resolution, centre, m_sculpt.radius);
        if (texels.Empty() || count < 2)
            return;
        const float seconds = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
        // (The ids copied first: the first command sets the Terrain's Data field, rewriting the component.)
        std::vector<std::string> ids;
        for (int i = 0; i < count; ++i)
        {
            const Json::Value& id = terrain.layers[Json::ArrayIndex(i)]["id"];
            ids.push_back(id.isString() ? id.asString() : std::string());
        }
        for (const auto& [index, direction] : PaintPlan(LayerIndex(terrain.layers, m_paintLayer), count, less, clear))
        {
            if (ids[size_t(index)].empty())
                continue;
            const bool makes = m_sculptStroke.makesData && !m_sculptStroke.dataMade;
            const std::string& readFrom = makes ? m_sculptStroke.fromData : m_sculptStroke.data;
            SculptCommand::Dab dab;
            dab.instance = m_sculptInstance;
            dab.componentId = m_sculptComponent;
            dab.data = m_sculptStroke.data;
            dab.layer = ids[size_t(index)];
            dab.resolution = resolution;
            dab.rect = texels;
            dab.before = readFrom.empty() ? std::vector<float>(size_t(texels.x1 - texels.x0) * size_t(texels.z1 - texels.z0), 0.f)
                                          : store.Paint(readFrom, dab.layer, resolution, texels);
            dab.after = ApplyPaint(m_sculpt, set.shape.width, set.shape.length, resolution, dab.before, centre, seconds, texels, direction);
            if (dab.after == dab.before && !makes)
                continue;   // (Shift on a layer with nothing to take away here, say)
            dab.makesData = makes;
            dab.fromData = m_sculptStroke.fromData;
            Execute(std::make_unique<SculptCommand>(std::move(dab), m_sculptStroke.gesture));
            if (makes)
            {
                m_sculptStroke.dataMade = true;
                if (entity.get<Terrain>().data != m_sculptStroke.data)
                {
                    log::warning("Couldn't give this Terrain data of its own to paint into; the stroke stops.");
                    m_sculptStroke.failed = true;
                    return;
                }
            }
        }
    }

    void Editor::PaintGrassDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, float2 centre,
        bool less, bool clear)
    {
        // One grass type's painting (T7b), at the Detail Resolution, kept beside the layers' under
        // GrassPaintKey; a stroke is one undo step, as the layers'.
        if (m_paintGrass.empty())
            return;
        TerrainEditStore& store = Terrains();
        const int resolution = std::max(terrain.detailResolution, 16);
        const SampleRect texels = PaintTexels(set.shape.width, set.shape.length, resolution, centre, m_sculpt.radius);
        if (texels.Empty())
            return;
        const float seconds = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
        const bool makes = m_sculptStroke.makesData && !m_sculptStroke.dataMade;
        const std::string& readFrom = makes ? m_sculptStroke.fromData : m_sculptStroke.data;
        SculptCommand::Dab dab;
        dab.instance = m_sculptInstance;
        dab.componentId = m_sculptComponent;
        dab.data = m_sculptStroke.data;
        dab.layer = GrassPaintKey(m_paintGrass);
        dab.resolution = resolution;
        dab.rect = texels;
        dab.before = readFrom.empty() ? std::vector<float>(size_t(texels.x1 - texels.x0) * size_t(texels.z1 - texels.z0), 0.f)
                                      : store.Paint(readFrom, dab.layer, resolution, texels);
        const PaintDirection direction = clear ? PaintDirection::Clear : less ? PaintDirection::Less : PaintDirection::More;
        dab.after = ApplyPaint(m_sculpt, set.shape.width, set.shape.length, resolution, dab.before, centre, seconds, texels, direction);
        if (dab.after == dab.before && !makes)
            return;
        dab.makesData = makes;
        dab.fromData = m_sculptStroke.fromData;
        Execute(std::make_unique<SculptCommand>(std::move(dab), m_sculptStroke.gesture));
        if (makes)
        {
            m_sculptStroke.dataMade = true;
            if (entity.get<Terrain>().data != m_sculptStroke.data)
            {
                log::warning("Couldn't give this Terrain data of its own to paint into; the stroke stops.");
                m_sculptStroke.failed = true;
            }
        }
    }

    void Editor::TreeDab(const flecs::entity& entity, const Terrain& terrain, const TerrainTileSet& set, float2 centre,
        bool erase, bool restore)
    {
        // One tree type's hand edits (T6c), changed by this dab; a stroke is one undo step.
        const GrassKind* kind = m_treeType.empty() ? nullptr : m_viewer.TerrainTreeKind(entity.id(), m_treeType);
        if (!kind)
            return;
        TreeBrush mode = restore ? TreeBrush::Restore : erase ? TreeBrush::Erase : TreeBrush::Place;
        uint32_t attempts = 0;
        if (mode == TreeBrush::Place)
        {
            // Placing builds up while held, faster at higher Strength (a short click places one or two).
            m_treeAttempts += std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f) * (2.f + 30.f * m_sculpt.strength);
            attempts = uint32_t(m_treeAttempts);
            m_treeAttempts -= float(attempts);
        }
        TerrainEditStore& store = Terrains();
        const bool makes = m_sculptStroke.makesData && !m_sculptStroke.dataMade;
        const std::string& readFrom = makes ? m_sculptStroke.fromData : m_sculptStroke.data;
        TreeEditCommand::Dab dab;
        dab.instance = m_sculptInstance;
        dab.componentId = m_sculptComponent;
        dab.data = m_sculptStroke.data;
        dab.type = m_treeType;
        dab.before = readFrom.empty() ? TerrainTreeEdits() : store.Trees(readFrom, m_treeType);
        dab.after = ApplyTreeBrush(*kind, set.shape, set.heights, dab.before, centre, m_sculpt.radius, mode, attempts,
            uint64_t(m_gesture) * 0x9e3779b97f4a7c15ull ^ uint64_t(ImGui::GetFrameCount()));
        if (dab.after == dab.before && !makes)
            return;
        const float r = m_sculpt.radius + kind->spacing;
        dab.x0 = centre.x - r;
        dab.z0 = centre.y - r;
        dab.x1 = centre.x + r;
        dab.z1 = centre.y + r;
        dab.makesData = makes;
        dab.fromData = m_sculptStroke.fromData;
        Execute(std::make_unique<TreeEditCommand>(std::move(dab), m_sculptStroke.gesture));
        if (makes)
        {
            m_sculptStroke.dataMade = true;
            if (entity.get<Terrain>().data != m_sculptStroke.data)
            {
                log::warning("Couldn't give this Terrain data of its own to place trees in; the stroke stops.");
                m_sculptStroke.failed = true;
            }
        }
    }

    void Editor::BeginSculptStroke()
    {
        m_sculptStroke = {};
        m_sculptStroke.gesture = ++m_gesture;
        m_treeAttempts = 1.f;   // (a click places at least one tree)
    }

    void Editor::EndSculptStroke()
    {
        m_history.EndGesture();
        m_sculptStroke = {};
    }
}
