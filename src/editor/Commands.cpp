// RayEngine - editor commands and their history.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Commands.h"

#include "scene/ComponentReflection.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace ray
{
    // ---- EditorScene ----------------------------------------------------------------------------

    bool EditorScene::IsSelected(const std::string& id) const
    {
        return std::find(m_selection.begin(), m_selection.end(), id) != m_selection.end();
    }

    flecs::entity EditorScene::ActiveInstance() const
    {
        return m_selection.empty() ? flecs::entity() : m_document->Find(m_selection.back());
    }

    void EditorScene::DropMissingFromSelection()
    {
        std::erase_if(m_selection, [&](const std::string& id) { return !m_document->Find(id); });
        ++m_selectionVersion;
    }

    bool ContainsIgnoringCase(const std::string& text, const std::string& search)
    {
        if (search.empty())
            return true;
        const auto lower = [](unsigned char c) { return char(std::tolower(c)); };
        return std::search(text.begin(), text.end(), search.begin(), search.end(),
                   [&](char a, char b) { return lower(uint8_t(a)) == lower(uint8_t(b)); })
            != text.end();
    }

    std::vector<std::string> SelectRange(const std::vector<std::string>& rows, const std::string& anchor, const std::string& clicked)
    {
        const auto to = std::find(rows.begin(), rows.end(), clicked);
        if (to == rows.end())
            return {};
        auto from = anchor.empty() ? rows.end() : std::find(rows.begin(), rows.end(), anchor);
        if (from == rows.end())
            return { clicked };
        std::vector<std::string> range;
        if (from <= to)
            range.assign(from, to + 1);
        else
            range.assign(std::make_reverse_iterator(from + 1), std::make_reverse_iterator(to));
        return range;
    }

    std::vector<std::string> ClickSelection(const std::vector<std::string>& selection, const std::vector<std::string>& rows,
        std::string& anchor, const std::string& clicked, bool toggle, bool range)
    {
        if (range)
        {
            // The anchor is the last plain or Ctrl click; if the selection has changed since by
            // other means (a duplicate, a pick in the Scene), the range starts at the active one.
            if (!selection.empty() && std::find(selection.begin(), selection.end(), anchor) == selection.end())
                anchor = selection.back();
            std::vector<std::string> result = SelectRange(rows, anchor, clicked);
            if (result.size() <= 1)
                anchor = clicked;   // no usable anchor yet: this row is one from now on
            return result.empty() ? std::vector<std::string>{ clicked } : result;
        }
        anchor = clicked;
        if (!toggle)
            return { clicked };
        std::vector<std::string> result = selection;
        const auto it = std::find(result.begin(), result.end(), clicked);
        if (it != result.end())
            result.erase(it);
        else
            result.push_back(clicked);
        return result;
    }

    // ---- History --------------------------------------------------------------------------------

    uint64_t CommandHistory::SceneState() const
    {
        // The newest scene-changing command still applied identifies the scene's state.
        for (auto it = m_undo.rbegin(); it != m_undo.rend(); ++it)
            if (it->command->ChangesScene())
                return it->serial;
        return 0;
    }

    bool CommandHistory::Execute(std::unique_ptr<Command> command, EditorScene& scene)
    {
        if (!command->Do(scene))
            return false;
        m_redo.clear();
        const uint64_t key = command->MergeKey();
        if (key != 0 && m_gestureOpen && !m_undo.empty() && m_undo.back().command->MergeKey() == key
            && m_undo.back().command->Absorb(*command))
        {
            m_undo.back().serial = m_nextSerial++;   // a new state, even if the saved one was mid-gesture
            return true;
        }
        m_undo.push_back({ std::move(command), m_nextSerial++ });
        m_gestureOpen = key != 0;
        return true;
    }

    void CommandHistory::ReplaceSince(size_t mark, std::unique_ptr<Command> applied)
    {
        if (m_undo.size() > mark)
            m_undo.resize(mark);
        m_redo.clear();
        m_gestureOpen = false;
        m_undo.push_back({ std::move(applied), m_nextSerial++ });
    }

    bool CommandHistory::ChangesSince(size_t mark) const
    {
        for (size_t i = mark; i < m_undo.size(); ++i)
            if (m_undo[i].command->ChangesScene())
                return true;
        return false;
    }

    void CommandHistory::DropSince(size_t mark)
    {
        if (m_undo.size() > mark)
            m_undo.resize(mark);
        m_gestureOpen = false;
    }

    bool CommandHistory::Undo(EditorScene& scene)
    {
        if (m_undo.empty())
            return false;
        m_gestureOpen = false;
        Entry entry = std::move(m_undo.back());
        m_undo.pop_back();
        entry.command->Undo(scene);
        m_redo.push_back(std::move(entry));
        return true;
    }

    bool CommandHistory::Redo(EditorScene& scene)
    {
        if (m_redo.empty())
            return false;
        m_gestureOpen = false;
        Entry entry = std::move(m_redo.back());
        m_redo.pop_back();
        entry.command->Do(scene);
        m_undo.push_back(std::move(entry));
        return true;
    }

    void CommandHistory::Clear()
    {
        m_undo.clear();
        m_redo.clear();
        m_gestureOpen = false;
        m_savedState = 0;   // the scene as loaded counts as saved
    }

    // ---- Select ---------------------------------------------------------------------------------

    static Json::Value IdList(const std::vector<std::string>& ids)
    {
        Json::Value list(Json::arrayValue);
        for (const std::string& id : ids)
            list.append(id);
        return list;
    }

    Json::Value SelectCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "select";
        value["ids"] = IdList(m_after);
        return value;
    }

    bool SelectCommand::Do(EditorScene& scene)
    {
        m_before = scene.Selection();
        if (m_before == m_after)
            return false;
        scene.SetSelection(m_after);
        return true;
    }

    void SelectCommand::Undo(EditorScene& scene)
    {
        scene.SetSelection(m_before);
    }

    // ---- Set placement --------------------------------------------------------------------------

    std::string SetPlacementCommand::Name() const
    {
        return m_changes.size() == 1 ? m_verb : m_verb + " " + std::to_string(m_changes.size()) + " instances";
    }

    static Json::Value Vector(const donut::math::float3& v)
    {
        Json::Value list(Json::arrayValue);
        list.append(v.x);
        list.append(v.y);
        list.append(v.z);
        return list;
    }

    Json::Value SetPlacementCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setPlacement";
        Json::Value& list = value["instances"];
        list = Json::Value(Json::arrayValue);
        for (const Change& change : m_changes)
        {
            Json::Value entry;
            entry["id"] = change.id;
            entry["position"] = Vector(change.after.position);
            entry["rotation"] = Vector(change.after.rotationDegrees);
            entry["scale"] = Vector(change.after.scale);
            list.append(entry);
        }
        return value;
    }

    bool SetPlacementCommand::Do(EditorScene& scene)
    {
        bool changed = false;
        const flecs::world& world = scene.World().World();
        for (const Change& change : m_changes)
            if (flecs::entity instance = change.entity && world.is_alive(change.entity) ? flecs::entity(world, change.entity)
                                                                                         : scene.Document().Find(change.id))
                if (!(scene.Document().GetPlacement(instance) == change.after))
                {
                    scene.Document().SetPlacement(instance, change.after);
                    changed = true;
                }
        return changed;
    }

    void SetPlacementCommand::Undo(EditorScene& scene)
    {
        for (const Change& change : m_changes)
            if (flecs::entity instance = scene.Document().Find(change.id))
                scene.Document().SetPlacement(instance, change.before);
    }

    bool SetPlacementCommand::Absorb(const Command& newer)
    {
        // Same gesture: keep where each instance started, take where it ended up.
        const auto* next = dynamic_cast<const SetPlacementCommand*>(&newer);
        if (!next)
            return false;
        // Usually the same instances in the same order (a gizmo drag of the selection, every
        // frame): match by position, so dragging 100,000 instances stays cheap.
        bool sameOrder = next->m_changes.size() == m_changes.size();
        for (size_t i = 0; sameOrder && i < m_changes.size(); ++i)
            sameOrder = m_changes[i].id == next->m_changes[i].id;
        if (sameOrder)
        {
            for (size_t i = 0; i < m_changes.size(); ++i)
                m_changes[i].after = next->m_changes[i].after;
            return true;
        }
        std::unordered_map<std::string, size_t> index;
        for (size_t i = 0; i < m_changes.size(); ++i)
            index.emplace(m_changes[i].id, i);
        for (const Change& change : next->m_changes)
        {
            auto it = index.find(change.id);
            if (it != index.end())
                m_changes[it->second].after = change.after;
            else
            {
                index.emplace(change.id, m_changes.size());
                m_changes.push_back(change);
            }
        }
        return true;
    }

    // ---- Override -------------------------------------------------------------------------------

    std::string OverrideCommand::Name() const
    {
        const bool reverting = std::all_of(m_changes.begin(), m_changes.end(), [](const Change& c) { return c.after.isNull(); });
        std::unordered_set<std::string> instances;
        for (const Change& change : m_changes)
            instances.insert(change.id);
        return (reverting ? "Revert " : "Override ") + m_label
            + (instances.size() > 1 ? " on " + std::to_string(instances.size()) + " instances" : std::string());
    }

    Json::Value OverrideCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "override";
        Json::Value& list = value["fields"];
        list = Json::Value(Json::arrayValue);
        for (const Change& change : m_changes)
        {
            Json::Value entry;
            entry["id"] = change.id;
            entry["component"] = change.componentId;
            entry["field"] = change.field;
            entry["value"] = change.after;   // null: revert
            list.append(entry);
        }
        return value;
    }

    bool OverrideCommand::Apply(SceneDocument& document, flecs::entity instance, const std::string& componentId,
        const std::string& field, const Json::Value& value)
    {
        if (value.isNull())
        {
            document.RevertOverride(instance, componentId, field);
            return true;
        }
        std::string error;
        return document.SetOverride(instance, componentId, field, value, error);
    }

    bool OverrideCommand::Do(EditorScene& scene)
    {
        bool changed = false;
        for (Change& change : m_changes)
        {
            flecs::entity instance = scene.Document().Find(change.id);
            if (!instance)
                continue;
            change.before = OverrideOf(instance, change.componentId, change.field);
            // An added component has no prefab value to go back to: undo puts its value back.
            if (change.before.isNull())
                for (const auto& [id, fields] : SceneDocument::AddedComponents(instance))
                    if (id == change.componentId)
                        // (A shader setting it never had (decision 0006): undo takes it out again, so it reads
                        // as the shader's default rather than "".)
                        change.before = fields.isMember(change.field) ? fields[change.field]
                            : change.field.rfind(kShaderFieldPrefix, 0) == 0 || change.field.rfind(kShapeFieldPrefix, 0) == 0 ? Json::Value() : Json::Value("");
            if (change.before == change.after)
                continue;
            changed = Apply(scene.Document(), instance, change.componentId, change.field, change.after) || changed;
        }
        return changed;
    }

    bool OverrideCommand::Absorb(const Command& newer)
    {
        // The same fields of the same instances (a drag): keep where each began, take where it ended.
        const auto* next = dynamic_cast<const OverrideCommand*>(&newer);
        if (!next || next->m_changes.size() != m_changes.size())
            return false;
        for (size_t i = 0; i < m_changes.size(); ++i)
            if (m_changes[i].id != next->m_changes[i].id || m_changes[i].componentId != next->m_changes[i].componentId
                || m_changes[i].field != next->m_changes[i].field)
                return false;
        for (size_t i = 0; i < m_changes.size(); ++i)
            m_changes[i].after = next->m_changes[i].after;
        return true;
    }

    void OverrideCommand::Undo(EditorScene& scene)
    {
        for (auto it = m_changes.rbegin(); it != m_changes.rend(); ++it)
            if (flecs::entity instance = scene.Document().Find(it->id))
                Apply(scene.Document(), instance, it->componentId, it->field, it->before);
    }

    // ---- Place ----------------------------------------------------------------------------------

    Json::Value PlaceInstanceCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "place";
        value["prefab"] = m_prefab.ToString();
        value["position"] = Vector(m_placement.position);
        value["rotation"] = Vector(m_placement.rotationDegrees);
        value["scale"] = Vector(m_placement.scale);
        if (!m_parent.empty())
            value["parent"] = m_parent;
        if (!m_name.empty())
            value["name"] = m_name;
        if (!m_snapshot.data.id.empty())
            value["id"] = m_snapshot.data.id;
        return value;
    }

    bool PlaceInstanceCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        flecs::entity instance;
        if (m_snapshot.data.id.empty())
        {
            if (!document.Prefab(m_prefab))
                return false;   // not a prefab this scene knows
            if (!m_parent.empty() && !document.Find(m_parent))
                return false;   // what it was to hang under is gone
            instance = document.AddInstance(m_prefab, m_placement.position, m_placement.rotationDegrees, m_placement.scale,
                m_parent, m_name);
            m_snapshot = document.TakeSnapshot(instance);
        }
        else
            instance = document.RestoreInstance(m_snapshot);   // redo: the same instance again
        if (!instance)
            return false;
        m_selectionBefore = scene.Selection();
        scene.SetSelection({ m_snapshot.data.id });
        return true;
    }

    void PlaceInstanceCommand::Undo(EditorScene& scene)
    {
        if (flecs::entity instance = scene.Document().FindInstance(m_snapshot.data.id))
            scene.Document().RemoveInstance(instance);
        scene.SetSelection(m_selectionBefore);
    }

    // ---- Create (a Group with a component) -------------------------------------------------------

    Json::Value CreateObjectCommand::Describe() const
    {
        Json::Value d(Json::objectValue);
        d["command"] = "CreateObject";
        d["component"] = m_type;
        d["name"] = m_name;
        d["placed"] = m_place.PlacedId();
        return d;
    }

    bool CreateObjectCommand::Do(EditorScene& scene)
    {
        if (!m_place.Do(scene))
            return false;
        if (!m_add)
            m_add = std::make_unique<ComponentCommand>(ComponentCommand::Action::Add, std::vector<std::string>{ m_place.PlacedId() }, m_type, m_name);
        if (!m_add->Do(scene))
        {
            m_place.Undo(scene);
            return false;
        }
        SetFieldsOf(scene, m_type, m_fields);
        for (size_t i = 0; i < m_more.size(); ++i)
        {
            More& more = m_more[i];
            if (!more.add)
                more.add = std::make_unique<ComponentCommand>(ComponentCommand::Action::Add, std::vector<std::string>{ m_place.PlacedId() },
                    more.type, more.label);
            if (!more.add->Do(scene))
            {
                for (size_t j = i; j-- > 0;)
                    m_more[j].add->Undo(scene);
                m_add->Undo(scene);
                m_place.Undo(scene);
                return false;
            }
            SetFieldsOf(scene, more.type, more.fields);
        }
        scene.SetSelection({ m_place.PlacedId() });
        return true;
    }

    bool CreateObjectCommand::SetFieldsOf(EditorScene& scene, const std::string& type, const Json::Value& fields)
    {
        if (!fields.isObject() || fields.empty())
            return true;
        const flecs::entity entity = scene.Document().Find(m_place.PlacedId());
        if (!entity)
            return false;
        for (const ComponentView& view : InspectInstance(entity, nullptr))
            if (view.type == type)
                for (const std::string& field : fields.getMemberNames())
                {
                    std::string error;
                    scene.Document().SetOverride(entity, view.componentId, field, fields[field], error);
                }
        return true;
    }

    void CreateObjectCommand::Undo(EditorScene& scene)
    {
        for (size_t i = m_more.size(); i-- > 0;)
            if (m_more[i].add)
                m_more[i].add->Undo(scene);
        if (m_add)
            m_add->Undo(scene);
        m_place.Undo(scene);
    }

    // ---- Create several objects (Create > Recipes) ------------------------------------------------

    CreateObjectsCommand::CreateObjectsCommand(const Guid& groupPrefab, PrefabFileData objects, std::string name, std::string parent,
        const SceneDocument::Placement& placement)
        : m_group(groupPrefab), m_objects(std::move(objects)), m_name(std::move(name)), m_parent(std::move(parent)),
          m_placement(placement)
    {
    }

    Json::Value CreateObjectsCommand::Describe() const
    {
        Json::Value d(Json::objectValue);
        d["command"] = "CreateObjects";
        d["name"] = m_name;
        d["objects"] = Json::UInt(m_objects.entities.size());
        d["placed"] = PlacedId();
        return d;
    }

    bool CreateObjectsCommand::Do(EditorScene& scene)
    {
        // An object field naming another of these objects ("~/<id>"): set once they're all made.
        auto isLink = [](const Json::Value& value) { return value.isString() && value.asString().rfind("~/", 0) == 0; };
        std::unordered_map<std::string, size_t> index;
        for (size_t i = 0; i < m_objects.entities.size(); ++i)
            index[m_objects.entities[i].id] = i;
        const bool first = m_made.empty();
        m_done = 0;
        for (size_t i = 0; i < m_objects.entities.size(); ++i)
        {
            const PrefabEntityData& object = m_objects.entities[i];
            if (first)
            {
                if (object.components.empty())
                    return Undo(scene), false;   // (an Empty needs a component to make it with)
                // Under its parent among these (made before it), the root under m_parent.
                std::string parent = m_parent;
                SceneDocument::Placement placement = m_placement;
                if (i > 0)
                {
                    // (Another at the top, beside the root, when it names no parent: the third-person
                    // player's camera.)
                    const auto found = index.find(object.parent);
                    if (!object.parent.empty() && (found == index.end() || found->second >= i))
                        return Undo(scene), false;
                    parent = object.parent.empty() ? std::string() : m_made[found->second]->PlacedId();
                    placement = {};
                    placement.position = object.position;
                    placement.rotationDegrees = object.rotation;
                    placement.scale = object.scale;
                }
                auto fieldsOf = [&](const ComponentData& component) {
                    Json::Value fields(Json::objectValue);
                    for (const std::string& field : component.fields.getMemberNames())
                        if (!isLink(component.fields[field]))
                            fields[field] = component.fields[field];
                    return fields;
                };
                auto labelOf = [](const std::string& type) {
                    const ValueType* known = FindValueType(type);
                    return known ? std::string(known->label) : type;
                };
                const ComponentData& main = object.components.front();
                auto make = std::make_unique<CreateObjectCommand>(m_group, main.Type(), i == 0 ? m_name : object.name, parent, placement);
                make->SetFields(fieldsOf(main));
                for (size_t c = 1; c < object.components.size(); ++c)
                    make->AlsoAdd(object.components[c].Type(), labelOf(object.components[c].Type()), fieldsOf(object.components[c]));
                m_made.push_back(std::move(make));
            }
            if (!m_made[i]->Do(scene))
            {
                Undo(scene);
                return false;
            }
            m_done = i + 1;
        }
        // The links, now every object exists; then the ones made switched off.
        SceneDocument& document = scene.Document();
        for (size_t i = 0; i < m_objects.entities.size(); ++i)
        {
            const flecs::entity from = document.Find(m_made[i]->PlacedId());
            if (!from)
                continue;
            for (const ComponentData& component : m_objects.entities[i].components)
            {
                std::string componentId;
                for (const ComponentView& view : InspectInstance(from, nullptr))
                    if (view.type == component.Type())
                        componentId = view.componentId;
                for (const std::string& field : component.fields.getMemberNames())
                {
                    const Json::Value& value = component.fields[field];
                    if (!isLink(value) || componentId.empty())
                        continue;
                    const auto target = index.find(value.asString().substr(2));
                    if (target == index.end())
                        continue;
                    const flecs::entity to = document.Find(m_made[target->second]->PlacedId());
                    std::string error;
                    if (to)
                        document.SetOverride(from, componentId, field, Json::Value(document.ReferenceTo(from, to)), error);
                }
            }
        }
        for (size_t i = 0; i < m_objects.entities.size(); ++i)
            if (!m_objects.entities[i].active)
                if (const flecs::entity made = document.Find(m_made[i]->PlacedId()))
                    document.SetActive(made, false);
        scene.SetSelection({ PlacedId() });
        return true;
    }

    void CreateObjectsCommand::Undo(EditorScene& scene)
    {
        // (The children first: each one's undo takes its object out.)
        for (size_t i = m_done; i-- > 0;)
            m_made[i]->Undo(scene);
        m_done = 0;
    }

    // ---- Sculpt (terrain T2) -----------------------------------------------------------------------

    SculptCommand::SculptCommand(Dab dab, uint64_t gesture, TerrainEditStore& store)
        : m_instance(std::move(dab.instance)), m_componentId(std::move(dab.componentId)), m_data(std::move(dab.data)),
          m_fromData(std::move(dab.fromData)), m_layer(std::move(dab.layer)), m_resolution(dab.resolution), m_makesData(dab.makesData),
          m_paints(!m_layer.empty()), m_gesture(gesture), m_store(&store)
    {
        const int n = m_resolution;
        const SampleRect& r = dab.rect;
        const size_t rw = size_t(std::max(r.x1 - r.x0, 0));
        if (n < (m_paints ? 1 : 2) || r.Empty() || dab.before.size() != rw * size_t(r.z1 - r.z0) || dab.after.size() != dab.before.size())
            return;
        // Each square the dab touches, whole: the dab's samples from it, the rest as the data has
        // them now (before the dab, which hasn't run yet; the first dab reads the data it copies).
        const std::string& source = m_makesData ? m_fromData : m_data;
        constexpr int c = kTerrainChunkSamples;
        for (int cz = std::max(r.z0, 0) / c; cz * c < std::min(r.z1, n); ++cz)
            for (int cx = std::max(r.x0, 0) / c; cx * c < std::min(r.x1, n); ++cx)
            {
                Square square;
                square.rect = { cx * c, cz * c, std::min(cx * c + c, n), std::min(cz * c + c, n) };
                const SampleRect& q = square.rect;
                square.before = source.empty() ? std::vector<float>(size_t(q.x1 - q.x0) * size_t(q.z1 - q.z0), 0.f)
                    : m_paints ? m_store->Paint(source, m_layer, n, q) : m_store->Sculpt(source, n, q);
                square.after = square.before;
                for (int z = std::max(q.z0, r.z0); z < std::min(q.z1, r.z1); ++z)
                    for (int x = std::max(q.x0, r.x0); x < std::min(q.x1, r.x1); ++x)
                    {
                        const size_t i = size_t(z - q.z0) * size_t(q.x1 - q.x0) + size_t(x - q.x0);
                        const size_t j = size_t(z - r.z0) * rw + size_t(x - r.x0);
                        square.before[i] = dab.before[j];
                        square.after[i] = dab.after[j];
                    }
                m_squares.emplace(std::make_tuple(m_layer, cx, cz), std::move(square));
            }
    }

    Json::Value SculptCommand::Describe() const
    {
        Json::Value d(Json::objectValue);
        d["command"] = m_paints ? "PaintTerrain" : "SculptTerrain";
        d["instance"] = m_instance;
        d["data"] = m_data;
        d["squares"] = Json::UInt(m_squares.size());
        return d;
    }

    bool SculptCommand::Do(EditorScene& scene)
    {
        if (m_data.empty() || m_squares.empty())
            return false;
        if (m_makesData)
        {
            // Its own data from now on: a copy of what it had (once; redo keeps the copy).
            if (!m_cloned)
            {
                m_store->Clone(m_fromData, m_data);
                m_cloned = true;
            }
            if (!m_dataField)
                m_dataField = std::make_unique<OverrideCommand>(
                    std::vector<OverrideCommand::Change>{ { m_instance, m_componentId, "data", Json::Value(m_data) } }, "Data");
            if (!m_dataField->Do(scene))
                return false;
        }
        for (const auto& [key, square] : m_squares)
            if (m_paints)
                m_store->SetPaint(m_data, std::get<0>(key), m_resolution, square.rect, square.after);
            else
                m_store->SetSculpt(m_data, m_resolution, square.rect, square.after);
        return true;
    }

    void SculptCommand::Undo(EditorScene& scene)
    {
        for (const auto& [key, square] : m_squares)
            if (m_paints)
                m_store->SetPaint(m_data, std::get<0>(key), m_resolution, square.rect, square.before);
            else
                m_store->SetSculpt(m_data, m_resolution, square.rect, square.before);
        if (m_dataField)
            m_dataField->Undo(scene);
    }

    bool SculptCommand::Absorb(const Command& newer)
    {
        // The next dab of the same stroke: each square keeps where it began (the first dab that
        // touched it) and takes where it ended (the latest).
        const auto* next = dynamic_cast<const SculptCommand*>(&newer);
        if (!next || next->m_data != m_data || next->m_resolution != m_resolution || next->m_makesData || next->m_paints != m_paints)
            return false;
        for (const auto& [key, square] : next->m_squares)
        {
            auto [it, added] = m_squares.emplace(key, square);
            if (!added)
                it->second.after = square.after;
        }
        return true;
    }

    // ---- Trees (terrain T6c) ----------------------------------------------------------------------

    Json::Value TreeEditCommand::Describe() const
    {
        Json::Value d(Json::objectValue);
        d["command"] = "EditTrees";
        d["instance"] = m_dab.instance;
        d["data"] = m_dab.data;
        d["type"] = m_dab.type;
        d["placed"] = Json::UInt(m_dab.after.placed.size());
        d["erased"] = Json::UInt(m_dab.after.erased.size());
        return d;
    }

    bool TreeEditCommand::Do(EditorScene& scene)
    {
        if (m_dab.data.empty() || m_dab.type.empty())
            return false;
        if (m_dab.makesData)
        {
            if (!m_cloned)
            {
                m_store->Clone(m_dab.fromData, m_dab.data);
                m_cloned = true;
            }
            if (!m_dataField)
                m_dataField = std::make_unique<OverrideCommand>(
                    std::vector<OverrideCommand::Change>{ { m_dab.instance, m_dab.componentId, "data", Json::Value(m_dab.data) } }, "Data");
            if (!m_dataField->Do(scene))
                return false;
        }
        m_store->SetTrees(m_dab.data, m_dab.type, m_dab.after, m_dab.x0, m_dab.z0, m_dab.x1, m_dab.z1);
        return true;
    }

    void TreeEditCommand::Undo(EditorScene& scene)
    {
        m_store->SetTrees(m_dab.data, m_dab.type, m_dab.before, m_dab.x0, m_dab.z0, m_dab.x1, m_dab.z1);
        if (m_dataField)
            m_dataField->Undo(scene);
    }

    bool TreeEditCommand::Absorb(const Command& newer)
    {
        // The next dab of the same stroke: where the stroke began, where it ended, and all it covered.
        const auto* next = dynamic_cast<const TreeEditCommand*>(&newer);
        if (!next || next->m_dab.data != m_dab.data || next->m_dab.type != m_dab.type || next->m_dab.makesData)
            return false;
        m_dab.after = next->m_dab.after;
        m_dab.x0 = std::min(m_dab.x0, next->m_dab.x0);
        m_dab.z0 = std::min(m_dab.z0, next->m_dab.z0);
        m_dab.x1 = std::max(m_dab.x1, next->m_dab.x1);
        m_dab.z1 = std::max(m_dab.z1, next->m_dab.z1);
        return true;
    }

    // ---- Delete ---------------------------------------------------------------------------------

    std::string DeleteInstancesCommand::Name() const
    {
        const size_t top = m_deleted.empty() ? m_ids.size() : m_topCount;
        const size_t children = m_deleted.size() > m_topCount ? m_deleted.size() - m_topCount : 0;
        std::string name = top == 1 && !m_singleName.empty() ? "Delete " + m_singleName : "Delete " + std::to_string(top) + " instances";
        if (children > 0)
            name += " and " + std::to_string(children) + (children == 1 ? " child" : " children");
        return name;
    }

    Json::Value DeleteInstancesCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "delete";
        value["ids"] = IdList(m_ids);
        return value;
    }

    // Of the scene lines named, those not hung (at any depth) under another one of them.
    static std::vector<flecs::entity> TopLines(const SceneDocument& document, const std::vector<std::string>& ids, size_t* parts)
    {
        std::unordered_set<flecs::entity_t> named;
        std::vector<flecs::entity> lines;
        for (const std::string& id : ids)
        {
            const flecs::entity entity = document.Find(id);
            if (!entity)
                continue;
            if (SceneDocument::IsPart(entity))
            {
                if (parts)
                    ++*parts;
                continue;
            }
            if (named.insert(entity.id()).second)
                lines.push_back(entity);
        }
        std::vector<flecs::entity> top;
        for (flecs::entity line : lines)
        {
            bool under = false;
            for (flecs::entity parent = SceneWorld::ParentOf(line); parent && !under; parent = SceneWorld::ParentOf(parent))
                under = named.count(SceneDocument::OwnerOf(parent).id()) != 0;
            if (!under)
                top.push_back(line);
        }
        return top;
    }

    bool DeleteInstancesCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        m_deleted.clear();
        m_skippedParts = 0;
        m_selectionBefore = scene.Selection();
        const std::vector<flecs::entity> top = TopLines(document, m_ids, &m_skippedParts);
        m_topCount = top.size();
        for (flecs::entity line : top)
        {
            if (m_deleted.empty())
                m_singleName = SceneDocument::NameOf(line);
            m_deleted.push_back(document.TakeSnapshot(line));
            for (flecs::entity below : document.Descendants(line))
                m_deleted.push_back(document.TakeSnapshot(below));
        }
        if (m_deleted.empty())
            return false;
        for (flecs::entity line : top)
            document.RemoveInstance(line);   // with what hangs under it
        // What's gone can't stay selected (nor its parts).
        std::vector<std::string> selection = m_selectionBefore;
        std::erase_if(selection, [&](const std::string& id) { return !document.Find(id); });
        scene.SetSelection(std::move(selection));
        return true;
    }

    void DeleteInstancesCommand::Undo(EditorScene& scene)
    {
        for (const SceneDocument::Snapshot& snapshot : m_deleted)   // parents first
            scene.Document().RestoreInstance(snapshot);
        scene.SetSelection(m_selectionBefore);
    }

    // ---- Duplicate ------------------------------------------------------------------------------

    std::string DuplicateInstancesCommand::Name() const
    {
        const size_t count = !m_topCopies.empty() ? m_topCopies.size() : !m_sources.empty() ? m_sources.size() : m_ids.size();
        return count == 1 ? m_verb : m_verb + " " + std::to_string(count) + " instances";
    }

    Json::Value DuplicateInstancesCommand::Describe() const
    {
        Json::Value value;
        value["command"] = m_sources.empty() ? "duplicate" : "paste";
        std::vector<std::string> ids = m_ids;
        for (const SceneDocument::Snapshot& source : m_sources)
            ids.push_back(source.data.id);
        value["ids"] = IdList(ids);
        std::vector<std::string> copies;
        for (const SceneDocument::Snapshot& copy : m_copies)
            copies.push_back(copy.data.id);
        value["copies"] = IdList(copies);
        return value;
    }

    bool DuplicateInstancesCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (m_copies.empty())
        {
            // In the order they were selected, so the active one's copy ends up active; each with
            // what hangs under it.
            std::vector<SceneDocument::Snapshot> sources = m_sources;
            for (flecs::entity line : TopLines(document, m_ids, nullptr))
            {
                sources.push_back(document.TakeSnapshot(line));
                for (flecs::entity below : document.Descendants(line))
                    sources.push_back(document.TakeSnapshot(below));
            }
            // New IDs; parents inside the copied set point at the copies.
            std::unordered_map<std::string, std::string> renamed;
            for (const SceneDocument::Snapshot& source : sources)
                if (!renamed.count(source.data.id))
                {
                    std::string id;
                    do
                        id = document.NewInstanceId();
                    while (std::any_of(renamed.begin(), renamed.end(), [&](const auto& r) { return r.second == id; }));
                    renamed[source.data.id] = id;
                }
            uint32_t order = document.NextOrder();
            for (SceneDocument::Snapshot copy : sources)
            {
                const auto slash = copy.data.parent.find('/');
                const std::string parentLine = copy.data.parent.substr(0, slash);
                const bool inside = !copy.data.parent.empty() && renamed.count(parentLine);
                if (inside)
                    copy.data.parent = renamed[parentLine] + (slash == std::string::npos ? "" : copy.data.parent.substr(slash));
                else if (!copy.data.parent.empty() && !document.Find(copy.data.parent))
                    copy.data.parent.clear();   // pasted after its parent went: at the top level
                copy.data.id = renamed[copy.data.id];
                copy.order = order++;
                if (document.RestoreInstance(copy))
                {
                    if (!inside)
                        m_topCopies.push_back(copy.data.id);
                    m_copies.push_back(std::move(copy));
                }
            }
            if (m_copies.empty())
                return false;
        }
        else
            for (const SceneDocument::Snapshot& copy : m_copies)
                document.RestoreInstance(copy);
        m_selectionBefore = scene.Selection();
        scene.SetSelection(m_topCopies);
        return true;
    }

    void DuplicateInstancesCommand::Undo(EditorScene& scene)
    {
        for (auto it = m_copies.rbegin(); it != m_copies.rend(); ++it)   // children first
            if (flecs::entity instance = scene.Document().FindInstance(it->data.id))
                scene.Document().RemoveInstance(instance);
        scene.SetSelection(m_selectionBefore);
    }

    // ---- Set active -----------------------------------------------------------------------------

    std::string SetActiveCommand::Name() const
    {
        const size_t count = m_changed.empty() ? m_ids.size() : m_changed.size();
        return std::string(m_active ? "Activate" : "Deactivate") + (count > 1 ? " " + std::to_string(count) + " instances" : "");
    }

    Json::Value SetActiveCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setActive";
        value["ids"] = IdList(m_ids);
        value["active"] = m_active;
        return value;
    }

    bool SetActiveCommand::Do(EditorScene& scene)
    {
        m_changed.clear();
        for (const std::string& id : m_ids)
            if (flecs::entity instance = scene.Document().Find(id); instance && SceneDocument::IsActive(instance) != m_active)
            {
                scene.Document().SetActive(instance, m_active);
                m_changed.push_back(id);
            }
        return !m_changed.empty();
    }

    void SetActiveCommand::Undo(EditorScene& scene)
    {
        for (const std::string& id : m_changed)
            if (flecs::entity instance = scene.Document().Find(id))
                scene.Document().SetActive(instance, !m_active);
    }

    // ---- Replace prefab -------------------------------------------------------------------------

    std::string ReplacePrefabCommand::Name() const
    {
        const size_t count = m_swaps.empty() ? m_ids.size() : m_swaps.size();
        return "Replace Prefab with " + m_prefabName + (count > 1 ? " on " + std::to_string(count) + " instances" : "");
    }

    Json::Value ReplacePrefabCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "replacePrefab";
        value["ids"] = IdList(m_ids);
        value["prefab"] = m_prefab.ToString();
        return value;
    }

    static void Swap(SceneDocument& document, const SceneDocument::Snapshot& to)
    {
        // Same ID, same place in the file: removed and made again from the other prefab. What hangs
        // under it comes back too (under the parts the other prefab has; the rest at the top level).
        std::vector<SceneDocument::Snapshot> below;
        if (flecs::entity instance = document.FindInstance(to.data.id))
        {
            for (flecs::entity line : document.Descendants(instance))
                below.push_back(document.TakeSnapshot(line));
            document.RemoveInstance(instance);
        }
        document.RestoreInstance(to);
        for (const SceneDocument::Snapshot& snapshot : below)
            document.RestoreInstance(snapshot);
    }

    bool ReplacePrefabCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (m_swaps.empty())
        {
            if (!document.Prefab(m_prefab))
                return false;
            for (const std::string& id : m_ids)
            {
                const flecs::entity instance = document.FindInstance(id);   // scene lines only, not parts
                if (!instance || instance.get<InstanceInfo>().prefab == m_prefab)
                    continue;
                Swap swap;
                swap.before = document.TakeSnapshot(instance);
                swap.after = swap.before;
                swap.after.data.prefab = m_prefab;
                swap.after.data.prefabPath.clear();   // written from the prefab on save
                size_t dropped = 0;
                swap.after.data.overrides = document.CarryOverrides(swap.before.data.prefab, m_prefab, swap.before.data.overrides, dropped);
                // Components added or removed: they belonged to the old prefab's entities.
                dropped += swap.after.data.added.size() + swap.after.data.removed.size();
                swap.after.data.added.clear();
                swap.after.data.removed.clear();
                m_dropped += dropped;
                m_swaps.push_back(std::move(swap));
            }
            if (m_swaps.empty())
                return false;
        }
        for (const Swap& swap : m_swaps)
            ray::Swap(document, swap.after);
        scene.SetSelection(scene.Selection());   // same IDs, new entities: views of the selection refresh
        return true;
    }

    void ReplacePrefabCommand::Undo(EditorScene& scene)
    {
        for (const Swap& swap : m_swaps)
            ray::Swap(scene.Document(), swap.before);
        scene.SetSelection(scene.Selection());
    }

    // ---- Swap a nested prefab -------------------------------------------------------------------

    std::string SwapNestedPrefabCommand::Name() const
    {
        return "Swap to " + m_prefabName + (m_lines.size() > 1 ? " on " + std::to_string(m_lines.size()) + " instances" : "");
    }

    Json::Value SwapNestedPrefabCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "swapNestedPrefab";
        value["parts"] = IdList(m_parts);
        value["prefab"] = m_prefab.ToString();
        return value;
    }

    static void Rebuild(SceneDocument& document, const SceneDocument::Snapshot& line, const std::vector<SceneDocument::Snapshot>& below)
    {
        // Same ID, same place in the file: removed with what's inside it, made again. What was
        // inside it before may stand elsewhere now (moved out by the swap): taken from there too.
        if (flecs::entity instance = document.FindInstance(line.data.id))
            document.RemoveInstance(instance);
        for (const SceneDocument::Snapshot& snapshot : below)
            if (flecs::entity instance = document.FindInstance(snapshot.data.id))
                document.RemoveInstance(instance);
        document.RestoreInstance(line);
        for (const SceneDocument::Snapshot& snapshot : below)
            document.RestoreInstance(snapshot);
    }

    bool SwapNestedPrefabCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (m_lines.empty())
        {
            std::vector<std::string> refused;
            if (!document.Prefab(m_prefab))
                refused.push_back("that prefab isn't in the project");
            const flecs::entity newRoot = document.Prefab(m_prefab);
            const PrefabInfo* newInfo = newRoot ? newRoot.try_get<PrefabInfo>() : nullptr;
            std::map<std::string, size_t> lineIndex;   // several parts of one instance: one rebuild
            for (const std::string& address : m_parts)
            {
                const flecs::entity part = document.Find(address);
                if (!newInfo || !part || !SceneDocument::IsPart(part))
                    continue;
                const flecs::entity node = part.target(flecs::IsA);
                const PrefabInfo* oldInfo = node ? node.try_get<PrefabInfo>() : nullptr;
                if (!oldInfo || oldInfo->nestedPrefab.IsNull())
                {
                    refused.push_back(SceneDocument::NameOf(part) + " is part of its prefab, not a nested prefab");
                    continue;
                }
                if (oldInfo->nestedPrefab == m_prefab)
                    continue;   // already that one
                const flecs::entity owner = SceneDocument::OwnerOf(part);
                const Guid linePrefab = owner.get<InstanceInfo>().prefab;
                if (document.PrefabContains(m_prefab, linePrefab))
                {
                    refused.push_back(m_prefabName + " contains " + document.PrefabName(linePrefab) + ", so it can't go inside it");
                    continue;
                }
                const std::string key = SceneDocument::PartKey(part);
                const std::string lineId = owner.get<InstanceInfo>().id;
                auto [at, fresh] = lineIndex.try_emplace(lineId, m_lines.size());
                if (fresh)
                {
                    Line line;
                    line.before = document.TakeSnapshot(owner);
                    line.after = line.before;
                    for (flecs::entity below : document.Descendants(owner))
                        line.belowBefore.push_back(document.TakeSnapshot(below));
                    line.belowAfter = line.belowBefore;
                    m_lines.push_back(std::move(line));
                }
                Line& line = m_lines[at->second];
                InstanceData& data = line.after.data;
                const std::string inside = key + "/";

                // Its own entity override: the swap (or none, back to the prefab's own); placement,
                // name and active state stay.
                Json::Value own = data.overrides.count(key) ? data.overrides[key] : Json::Value(Json::objectValue);
                own.removeMember("prefab");
                own.removeMember("prefabPath");
                if (m_prefab != document.NestedPrefabAt(linePrefab, key))
                {
                    own["prefab"] = PrefabReference(m_prefab);
                    if (const std::string path = newInfo->path; BuiltinPrefabName(m_prefab).empty())
                        own["prefabPath"] = path;
                }
                std::map<std::string, Json::Value> overrides;
                for (const auto& [addr, fields] : data.overrides)
                {
                    if (addr == key || addr.rfind(inside, 0) != 0)
                    {
                        if (addr != key)
                            overrides[addr] = fields;
                        continue;
                    }
                    // Inside the old part: its own components' overrides follow by type.
                    std::string target;
                    if (IsComponentAddress(addr) && AddressHead(addr) == key)
                        for (const auto& [type, id] : oldInfo->componentIds)
                            if (id == AddressLast(addr))
                                if (const auto match = newInfo->componentIds.find(type); match != newInfo->componentIds.end())
                                    target = JoinAddress(key, match->second);
                    if (target.empty())
                    {
                        ++m_dropped;
                        continue;
                    }
                    for (const std::string& field : fields.getMemberNames())
                        overrides[target][field] = fields[field];
                }
                if (!own.empty())
                    overrides[key] = own;
                data.overrides = std::move(overrides);
                // Components added or removed inside it belonged to the old prefab's entities.
                std::erase_if(data.removed, [&](const std::string& addr) {
                    const bool gone = addr.rfind(inside, 0) == 0;
                    m_dropped += gone ? 1 : 0;
                    return gone;
                });
                for (auto it = data.added.begin(); it != data.added.end();)
                    if (it->first == key || it->first.rfind(inside, 0) == 0)
                    {
                        m_dropped += it->second.size();
                        it = data.added.erase(it);
                    }
                    else
                        ++it;
                // Instances placed inside the old part's contents (not on the part itself, which
                // stays): to the top level, where they stand in the world.
                const std::string under = lineId + "/" + inside;
                for (SceneDocument::Snapshot& below : line.belowAfter)
                    if (below.data.parent.rfind(under, 0) == 0)
                    {
                        const flecs::entity entity = document.FindInstance(below.data.id);
                        donut::math::float3 position, rotation, scale;
                        DecomposeTransform(document.WorldOf(entity), below.data.rotation, position, rotation, scale);
                        below.data.parent.clear();
                        below.data.position = position;
                        below.data.rotation = rotation;
                        below.data.scale = scale;
                        ++m_movedOut;
                    }
            }
            if (m_lines.empty())
            {
                if (m_report)
                {
                    m_report->clear();
                    for (const std::string& why : refused)
                        *m_report += (m_report->empty() ? "" : "; ") + why;
                }
                return false;
            }
        }
        for (const Line& line : m_lines)
            Rebuild(document, line.after, line.belowAfter);
        scene.SetSelection(scene.Selection());   // same addresses, new entities
        return true;
    }

    void SwapNestedPrefabCommand::Undo(EditorScene& scene)
    {
        for (const Line& line : m_lines)
            Rebuild(scene.Document(), line.before, line.belowBefore);
        scene.SetSelection(scene.Selection());
    }

    // ---- Replace an instance -------------------------------------------------------------------

    Json::Value ReplaceInstanceCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "replaceInstance";
        value["id"] = m_before.data.id;
        value["prefab"] = PrefabReference(m_after.data.prefab);
        return value;
    }

    bool ReplaceInstanceCommand::Do(EditorScene& scene)
    {
        m_selectionBefore = scene.Selection();
        Rebuild(scene.Document(), m_after, m_afterBelow);
        scene.SetSelection({ m_after.data.id });
        return true;
    }

    void ReplaceInstanceCommand::Undo(EditorScene& scene)
    {
        Rebuild(scene.Document(), m_before, m_below);
        scene.SetSelection(m_selectionBefore);
    }

    Json::Value ApplyToPrefabCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "applyToPrefab";
        value["prefab"] = PrefabReference(m_prefab);
        value["instance"] = m_replace ? m_replace->Describe()["id"] : Json::Value();
        return value;
    }

    bool ApplyToPrefabCommand::Do(EditorScene& scene)
    {
        if (!m_write(m_prefab, m_after))
            return false;
        if (m_replace && !m_replace->Do(scene))
        {
            m_write(m_prefab, m_before);
            return false;
        }
        return true;
    }

    void ApplyToPrefabCommand::Undo(EditorScene& scene)
    {
        if (m_replace)
            m_replace->Undo(scene);
        m_write(m_prefab, m_before);
    }

    // ---- A group -----------------------------------------------------------------------------

    Json::Value CommandGroup::Describe() const
    {
        Json::Value out(Json::objectValue);
        out["command"] = "group";
        out["name"] = m_name;
        Json::Value steps(Json::arrayValue);
        for (const auto& step : m_steps)
            steps.append(step->Describe());
        out["steps"] = steps;
        return out;
    }

    bool CommandGroup::Do(EditorScene& scene)
    {
        for (size_t i = 0; i < m_steps.size(); ++i)
            if (!m_steps[i]->Do(scene))
            {
                while (i-- > 0)
                    m_steps[i]->Undo(scene);
                return false;
            }
        return true;
    }

    void CommandGroup::Undo(EditorScene& scene)
    {
        for (size_t i = m_steps.size(); i-- > 0;)
            m_steps[i]->Undo(scene);
    }

    // ---- Reorder --------------------------------------------------------------------------------

    std::string ReorderInstancesCommand::Name() const
    {
        return m_ids.size() == 1 ? "Reorder" : "Reorder " + std::to_string(m_ids.size()) + " instances";
    }

    Json::Value ReorderInstancesCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "reorder";
        value["ids"] = IdList(m_ids);
        value["target"] = m_target;
        value["after"] = m_after;
        return value;
    }

    bool ReorderInstancesCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (m_after_.empty())
        {
            // The new order: everything else as it is, the moved ones (in file order) at the drop.
            const std::unordered_set<std::string> moving(m_ids.begin(), m_ids.end());
            if (moving.count(m_target))
                return false;   // dropped on itself
            std::vector<flecs::entity> rest, moved;
            for (flecs::entity instance : document.InstancesInOrder())
                (moving.count(instance.get<InstanceInfo>().id) ? moved : rest).push_back(instance);
            if (moved.empty())
                return false;
            auto at = std::find_if(rest.begin(), rest.end(), [&](flecs::entity e) { return e.get<InstanceInfo>().id == m_target; });
            if (at == rest.end())
                return false;
            if (m_after)
                ++at;
            rest.insert(at, moved.begin(), moved.end());
            // Number them again; only those whose number changes are touched.
            for (uint32_t order = 0; order < rest.size(); ++order)
            {
                const InstanceInfo& info = rest[order].get<InstanceInfo>();
                if (info.order != order)
                {
                    m_before.push_back({ info.id, info.order });
                    m_after_.push_back({ info.id, order });
                }
            }
            if (m_after_.empty())
                return false;   // already there
        }
        for (const auto& [id, order] : m_after_)
            if (flecs::entity instance = document.FindInstance(id))
                document.SetOrder(instance, order);
        return true;
    }

    void ReorderInstancesCommand::Undo(EditorScene& scene)
    {
        for (const auto& [id, order] : m_before)
            if (flecs::entity instance = scene.Document().FindInstance(id))
                scene.Document().SetOrder(instance, order);
    }

    // ---- Parent ---------------------------------------------------------------------------------

    std::string ParentInstancesCommand::Name() const
    {
        const size_t count = m_moves.empty() ? m_ids.size() : m_moves.size();
        const std::string what = count == 1 ? "1 instance" : std::to_string(count) + " instances";
        if (m_parent.empty())
            return "Move " + what + " to the top level";
        return "Move " + what + " into " + (m_parentName.empty() ? m_parent : m_parentName);
    }

    Json::Value ParentInstancesCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "parent";
        value["ids"] = IdList(m_ids);
        value["parent"] = m_parent;
        if (!m_sibling.empty())
        {
            value["sibling"] = m_sibling;
            value["after"] = m_after;
        }
        return value;
    }

    void ParentInstancesCommand::Apply(EditorScene& scene, bool forward)
    {
        SceneDocument& document = scene.Document();
        if (forward)
        {
            for (const Move& move : m_moves)
                if (flecs::entity line = document.FindInstance(move.id))
                {
                    document.SetParent(line, move.after.parent, false);
                    document.SetPlacement(line, move.after.placement);
                }
            for (const auto& [id, order] : m_orderAfter)
                if (flecs::entity line = document.FindInstance(id))
                    document.SetOrder(line, order);
            return;
        }
        for (auto it = m_moves.rbegin(); it != m_moves.rend(); ++it)
            if (flecs::entity line = document.FindInstance(it->id))
            {
                document.SetParent(line, it->before.parent, false);
                document.SetPlacement(line, it->before.placement);
            }
        for (const auto& [id, order] : m_orderBefore)
            if (flecs::entity line = document.FindInstance(id))
                document.SetOrder(line, order);
    }

    bool ParentInstancesCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (!m_moves.empty())
        {
            Apply(scene, true);
            return true;
        }
        if (!m_parent.empty())
        {
            const flecs::entity parent = document.Find(m_parent);
            if (!parent)
            {
                m_refused = "there's nothing at " + m_parent;
                return false;
            }
            m_parentName = SceneDocument::NameOf(parent);
        }
        // Only the moved ones on top: one inside another moves with it.
        size_t parts = 0;
        std::vector<flecs::entity> lines = TopLines(document, m_ids, &parts);
        if (parts > 0)
            m_refused = "parts of a prefab stay where the prefab puts them (open the prefab to rearrange it, step 8)";
        for (flecs::entity line : lines)
        {
            Move move;
            move.id = line.get<InstanceInfo>().id;
            move.before = { document.ParentAddress(line), document.GetPlacement(line), line.get<InstanceInfo>().order };
            std::string why;
            if (!document.SetParent(line, m_parent, true, &why))
            {
                m_refused = SceneDocument::NameOf(line) + ": " + why;
                continue;
            }
            move.after = { document.ParentAddress(line), document.GetPlacement(line), move.before.order };
            m_moves.push_back(std::move(move));
        }
        if (m_report)
            *m_report = m_refused;
        m_report = nullptr;   // told once; the caller's string doesn't outlive this call
        if (m_moves.empty())
            return false;

        // Where they go among their new siblings: next to `sibling`, or last. Siblings are in file
        // order, so they move in the file: just before or after the sibling, or to the end.
        std::unordered_set<std::string> moving;
        for (const Move& move : m_moves)
            moving.insert(move.id);
        std::vector<flecs::entity> rest, moved;
        for (flecs::entity line : document.InstancesInOrder())
            (moving.count(line.get<InstanceInfo>().id) ? moved : rest).push_back(line);
        auto at = rest.end();
        if (!m_sibling.empty())
        {
            at = std::find_if(rest.begin(), rest.end(), [&](flecs::entity e) { return e.get<InstanceInfo>().id == m_sibling; });
            if (at != rest.end() && m_after)
                ++at;
        }
        rest.insert(at, moved.begin(), moved.end());
        for (uint32_t order = 0; order < rest.size(); ++order)
        {
            const InstanceInfo& info = rest[order].get<InstanceInfo>();
            if (info.order != order)
            {
                m_orderBefore.push_back({ info.id, info.order });
                m_orderAfter.push_back({ info.id, order });
            }
        }
        for (const auto& [id, order] : m_orderAfter)
            if (flecs::entity line = document.FindInstance(id))
                document.SetOrder(line, order);
        return true;
    }

    void ParentInstancesCommand::Undo(EditorScene& scene)
    {
        Apply(scene, false);
    }

    // ---- Rename ---------------------------------------------------------------------------------

    Json::Value RenameCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "rename";
        value["id"] = m_id;
        value["name"] = m_after;
        return value;
    }

    // The name an instance has of its own ("" when it shows its prefab's).
    static std::string OwnName(flecs::entity entity)
    {
        return entity.owns<ray::Name>() ? entity.get<ray::Name>().value : std::string();
    }

    bool RenameCommand::Do(EditorScene& scene)
    {
        const flecs::entity entity = scene.Document().Find(m_id);
        if (!entity)
            return false;
        m_before = OwnName(entity);
        if (m_before == m_after || (m_after.empty() == m_before.empty() && SceneDocument::NameOf(entity) == m_after))
            return false;
        scene.Document().SetName(entity, m_after);
        return true;
    }

    void RenameCommand::Undo(EditorScene& scene)
    {
        if (const flecs::entity entity = scene.Document().Find(m_id))
            scene.Document().SetName(entity, m_before);
    }

    // ---- Add, remove, restore components --------------------------------------------------------

    std::string ComponentCommand::Name() const
    {
        const char* verb = m_action == Action::Add ? "Add " : m_action == Action::Remove ? "Remove " : "Restore ";
        const size_t count = m_changed ? m_changed : m_ids.size();
        return verb + m_label + (count > 1 ? " on " + std::to_string(count) + " instances" : std::string());
    }

    Json::Value ComponentCommand::Describe() const
    {
        Json::Value value;
        value["command"] = m_action == Action::Add ? "addComponent" : m_action == Action::Remove ? "removeComponent" : "restoreComponent";
        value["ids"] = IdList(m_ids);
        value["type"] = m_type;
        return value;
    }

    bool ComponentCommand::Do(EditorScene& scene)
    {
        SceneDocument& document = scene.Document();
        if (!m_edits.empty())
        {
            for (const auto& [line, edits] : m_edits)
                if (flecs::entity entity = document.FindInstance(line))
                    document.SetEdits(entity, edits.second);
            return true;
        }
        std::unordered_map<std::string, size_t> owners;
        for (const std::string& id : m_ids)
        {
            const flecs::entity entity = document.Find(id);
            if (!entity)
                continue;
            const flecs::entity owner = SceneDocument::OwnerOf(entity);
            const std::string lineId = owner.get<InstanceInfo>().id;
            const InstanceEdits before = document.GetEdits(owner);
            bool done = false;
            std::string error;
            // The prefab's component of this type, if it has one.
            std::string prefabId;
            const flecs::entity node = entity.target(flecs::IsA);
            if (const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr)
                if (const auto it = info->componentIds.find(m_type); it != info->componentIds.end())
                    prefabId = it->second;
            switch (m_action)
            {
            case Action::Add:
                done = !document.AddComponent(entity, m_type, error).empty();
                if (!done)
                    m_refused = error;
                break;
            case Action::Remove:
            {
                std::string target;
                for (const auto& [added, fields] : SceneDocument::AddedComponents(entity))
                    if (ComponentData{ added }.Type() == m_type)
                        target = added;
                if (target.empty() && !prefabId.empty() && !SceneDocument::IsRemoved(entity, prefabId))
                    target = prefabId;
                if (!target.empty())
                {
                    m_erased += document.RemoveComponent(entity, target);
                    done = true;
                }
                break;
            }
            case Action::Restore:
                done = !prefabId.empty() && document.RestoreComponent(entity, prefabId);
                break;
            }
            if (!done)
                continue;
            ++m_changed;
            const auto [it, fresh] = owners.try_emplace(lineId, m_edits.size());
            if (fresh)
                m_edits.push_back({ lineId, { before, InstanceEdits() } });
            m_edits[it->second].second.second = document.GetEdits(owner);
        }
        if (m_edits.empty() && m_refused.empty())
            m_refused = "nothing selected has that component";
        if (m_report)
            *m_report = m_edits.empty() ? m_refused : std::string();
        m_report = nullptr;   // told once; the caller's string doesn't outlive this call
        return !m_edits.empty();
    }

    void ComponentCommand::Undo(EditorScene& scene)
    {
        for (auto it = m_edits.rbegin(); it != m_edits.rend(); ++it)
            if (flecs::entity entity = scene.Document().FindInstance(it->first))
                scene.Document().SetEdits(entity, it->second.first);
    }

    std::string UniqueInstanceName(const SceneDocument& document, const std::string& base)
    {
        std::unordered_set<std::string> taken;
        for (flecs::entity line : document.InstancesInOrder())
            taken.insert(SceneDocument::NameOf(line));
        std::string name = base;
        for (int n = 1; taken.count(name); ++n)
            name = base + " " + std::to_string(n);
        return name;
    }
}
