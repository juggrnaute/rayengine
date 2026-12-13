// RayEngine - the Inspector's list fields (terrain T1): a component's list of entries (a Terrain's
// Layers and Height steps), each a foldout of its own fields, with add, remove and reorder. A list is
// edited and overridden whole (ValueComponents.h, ValueKind::List): every change sends the new list,
// so undo, prefab overrides and multi-editing work as for any field.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "Viewer.h"

#include "editor/EditorWidgets.h"
#include "scene/ValueComponents.h"

#include <donut/core/log.h>
#include <imgui_internal.h>   // (ImGuiKeyOwner_Any: Esc closes the picker while typing)

#include <algorithm>
#include <cctype>
#include <cstring>
#include <random>

using namespace donut;

namespace ray
{
    namespace
    {
        bool ContainsNoCase(const std::string& text, const char* part)
        {
            const std::string needle = part;
            if (needle.empty())
                return true;
            return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); })
                != text.end();
        }

        // Whether an asset can go in an entry's field: a texture; for a heightmap, also a .raw or .r16 file.
        bool Fits(const AssetRecord& record, ValueKind kind)
        {
            if (kind == ValueKind::Prefab)
                return record.type == AssetType::Prefab;
            if (record.type == AssetType::Texture)
                return true;
            if (kind != ValueKind::Heightmap)
                return false;
            std::string path = record.path;
            std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return path.size() > 4 && (path.compare(path.size() - 4, 4, ".raw") == 0 || path.compare(path.size() - 4, 4, ".r16") == 0);
        }

        void Tooltip(const char* text)
        {
            if (!text || !text[0])
                return;
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    std::optional<std::string> Editor::EntryAssetField(const ValueField& field, const std::string& value)
    {
        // As the Inspector's other asset fields: the asset's name in a box (drop one on it), a picker.
        std::optional<std::string> chosen;
        const widgets::AssetFieldClick click = widgets::AssetField("asset", AssetLabel(value).c_str());
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
            if (field.tooltip[0])
                ImGui::TextUnformatted(field.tooltip);
            const std::optional<Guid> guid = value.empty() ? std::nullopt : Guid::Parse(value);
            const std::string path = guid ? m_viewer.AssetPath(*guid) : std::string();
            ImGui::TextDisabled("%s", value.empty() ? "None" : path.empty() ? value.c_str() : path.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        if (click == widgets::AssetFieldClick::Field && !value.empty())
            if (const std::optional<Guid> guid = Guid::Parse(value))
                RevealAsset(m_viewer.AssetPath(*guid));
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
                if (record && Fits(*record, field.kind))
                    chosen = record->guid.ToString();
                else
                    log::warning("%s can't go in %s: it takes %s.", path.c_str(), field.label,
                        field.kind == ValueKind::Heightmap ? "an image (PNG, TGA, JPG) or a .raw or .r16 file"
                        : field.kind == ValueKind::Prefab ? "a prefab" : "a texture");
            }
            ImGui::EndDragDropTarget();
        }
        if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("assetMenu");
        if (ImGui::BeginPopup("assetMenu"))
        {
            if (ImGui::MenuItem("Clear", nullptr, false, !value.empty()))
                chosen = std::string();
            ImGui::EndPopup();
        }
        if (click == widgets::AssetFieldClick::Picker)
        {
            m_pickerFilter[0] = 0;
            ImGui::OpenPopup("assetPicker");
        }
        if (ImGui::BeginPopup("assetPicker"))
        {
            ImGui::SetNextItemWidth(260.f * m_scale);
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            if (ImGui::InputTextWithHint("##search", "Search", m_pickerFilter, sizeof(m_pickerFilter)) || ImGui::IsWindowAppearing())
                m_pickerCursor = -1;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, ImGuiKeyOwner_Any))
                ImGui::CloseCurrentPopup();
            ImGui::BeginChild("assets", ImVec2(260.f * m_scale, 220.f * m_scale));
            widgets::PickerKeys keys(m_pickerCursor);
            const int noneLit = keys.Next();
            if (ImGui::Selectable("None", value.empty(), noneLit) || keys.Enter())
            {
                chosen = std::string();
                ImGui::CloseCurrentPopup();
            }
            if (const AssetDatabase* assets = m_viewer.Assets())
                for (const auto& [path, guid] : assets->Paths())
                {
                    const AssetRecord* record = assets->Find(guid);
                    if (!record || !Fits(*record, field.kind) || !ContainsNoCase(path, m_pickerFilter) || PickerHides(path, record->type))
                        continue;
                    const int lit = keys.Next();
                    if (widgets::PickerRow(path, value == guid.ToString(), lit) || keys.Enter())
                    {
                        chosen = guid.ToString();
                        ImGui::CloseCurrentPopup();
                    }
                }
            ImGui::EndChild();
            ImGui::EndPopup();
        }
        return chosen;
    }

    void Editor::DrawListField(const ComponentView& component, const FieldView& field, bool labelHovered,
        const std::function<void(const Json::Value&, uint64_t)>& setValue)
    {
        const ValueField* spec = field.spec;

        // The list's own row (its label already drawn): how many entries, Add.
        if (labelHovered && spec)
            Tooltip(spec->tooltip);
        if (field.mixed || !field.value.isArray() || !spec)
        {
            ImGui::TextDisabled("%s", field.mixed ? "Differs between the selected" : "Unreadable");
            if (labelHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("field");
            if (ImGui::BeginPopup("field"))
            {
                if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                    setValue(Json::Value(), 0);
                ImGui::EndPopup();
            }
            return;
        }
        // Entries written without an id (by hand, or by an older engine) get one with the first edit,
        // so it stays with the entry when the list is reordered: the one the component already
        // reads them by ("entry" and its place, MendList), so what's kept by it (a terrain layer's
        // painting) stays with it; a new one only if another entry has that id.
        Json::Value list = field.value;
        GiveListIds(*spec, list);
        // (A grass rule's Layer field offers the component's layers: decision 0009.)
        m_listLayers = Json::Value(Json::arrayValue);
        for (const FieldView& other : component.fields)
            if (other.name == "layers" && other.value.isArray())
                m_listLayers = other.value;
        DrawListAdd(*spec, list, setValue);
        if (labelHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("field");
        if (ImGui::BeginPopup("field"))
        {
            if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                setValue(Json::Value(), 0);
            ImGui::EndPopup();
        }
        DrawListEntries(*spec, list, field.value, setValue, 0);
    }

    void Editor::DrawListAdd(const ValueField& spec, const Json::Value& list, const std::function<void(const Json::Value&, uint64_t)>& setValue)
    {
        const std::string entryLabel = spec.entryLabel[0] ? spec.entryLabel : "Entry";
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%u", list.size());
        ImGui::SameLine();
        // Entries of several kinds (a terrain's height steps by Type, a layer's rules by Input): Add
        // asks which.
        const ValueField* kindField = nullptr;
        if (spec.entries)
            for (const ValueField& sub : *spec.entries)
                if ((std::string(sub.name) == "type" || std::string(sub.name) == "input") && sub.kind == ValueKind::Choice
                    && ChoiceNames(sub).size() > 1)
                    kindField = &sub;
        auto add = [&](const std::string& kind) {
            Json::Value next = list;
            Json::Value entry = NewListEntry(spec);
            if (kindField && !kind.empty())
            {
                entry[kindField->name] = kind;
                if (kindField->choiceChanged)
                    kindField->choiceChanged(entry);
            }
            next.append(entry);
            m_valueGestureOpen = false;
            setValue(next, 0);
        };
        if (ImGui::SmallButton(("Add " + entryLabel).c_str()))
        {
            if (kindField)
                ImGui::OpenPopup("add");
            else
                add({});
        }
        if (kindField && ImGui::BeginPopup("add"))
        {
            for (const std::string& kind : ChoiceNames(*kindField))
                if (ImGui::MenuItem(kind.c_str()))
                    add(kind);
            ImGui::EndPopup();
        }
    }

    void Editor::DrawListEntries(const ValueField& spec, const Json::Value& list, const Json::Value& written,
        const std::function<void(const Json::Value&, uint64_t)>& setValue, int depth)
    {
        const std::vector<ValueField>* entries = spec.entries;
        if (!entries)
            return;
        const std::string entryLabel = spec.entryLabel[0] ? spec.entryLabel : "Entry";
        const float indent = float(depth) * 16.f * m_scale;

        // Each entry: a foldout row (its name, and up, down and remove), then its fields.
        for (Json::ArrayIndex i = 0; i < list.size(); ++i)
        {
            const Json::Value& entry = list[i];
            // (Keyed by the entry's id while it has one written, so its foldout stays open as it moves.)
            const std::string key = written.isArray() && i < written.size() && written[i]["id"].isString()
                && !written[i]["id"].asString().empty() ? written[i]["id"].asString() : std::to_string(i);
            ImGui::PushID(key.c_str());
            const std::string name = entry["name"].isString() && !entry["name"].asString().empty() ? entry["name"].asString()
                : entry["type"].isString() ? entry["type"].asString()
                : entry["input"].isString() ? entry["input"].asString() : std::string();
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Indent(8.f * m_scale + indent);
            const std::string title = entryLabel + " " + std::to_string(i + 1) + (name.empty() ? "" : ": " + name);
            ImGuiStorage* storage = ImGui::GetStateStorage();
            const ImGuiID openKey = ImGui::GetID("open");
            bool open = storage->GetBool(openKey, list.size() <= 4);
            if (ImGui::ArrowButton("##fold", open ? ImGuiDir_Down : ImGuiDir_Right))
                storage->SetBool(openKey, open = !open);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(title.c_str());
            ImGui::Unindent(8.f * m_scale + indent);
            ImGui::TableNextColumn();
            auto moved = [&](Json::ArrayIndex from, Json::ArrayIndex to) {
                Json::Value next(Json::arrayValue);
                std::vector<Json::Value> items(list.begin(), list.end());
                std::swap(items[from], items[to]);
                for (const Json::Value& item : items)
                    next.append(item);
                return next;
            };
            ImGui::BeginDisabled(i == 0);
            if (ImGui::SmallButton("Up"))
            {
                m_valueGestureOpen = false;
                setValue(moved(i, i - 1), 0);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(i + 1 >= list.size());
            if (ImGui::SmallButton("Down"))
            {
                m_valueGestureOpen = false;
                setValue(moved(i, i + 1), 0);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove"))
            {
                Json::Value next(Json::arrayValue);
                for (Json::ArrayIndex k = 0; k < list.size(); ++k)
                    if (k != i)
                        next.append(list[k]);
                m_valueGestureOpen = false;
                setValue(next, 0);
                ImGui::PopID();
                return;   // (the list changed under the loop)
            }
            if (!open)
            {
                ImGui::PopID();
                continue;
            }

            // Its fields: each change sends the whole list with this entry changed.
            for (const ValueField& sub : *entries)
            {
                if (!EntryFieldShown(spec, sub, entry))
                    continue;   // (another type's: a Noise step's Seed on a Heightmap step)
                ImGui::PushID(sub.name);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Indent(24.f * m_scale + indent);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(sub.label);
                if (ImGui::IsItemHovered())
                    Tooltip(sub.tooltip);
                ImGui::Unindent(24.f * m_scale + indent);
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                const Json::Value current = entry.isMember(sub.name) ? entry[sub.name] : DefaultValue(sub);
                Json::Value value;
                bool edited = false;
                std::string textureBefore, textureFile;   // (a texture just set, for textureChanged)
                bool gesture = false;   // (a drag: one undo step for the whole drag)
                switch (sub.kind)
                {
                case ValueKind::Number:
                {
                    float v = current.isNumeric() ? current.asFloat() : sub.defaults[0];
                    if (ImGui::DragFloat("##value", &v, sub.speed, sub.min, sub.max, sub.format, ImGuiSliderFlags_AlwaysClamp))
                    {
                        value = v;
                        edited = gesture = true;
                    }
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                        m_wantCursorLock = true;
                    break;
                }
                case ValueKind::Whole:
                {
                    int v = int(std::clamp(current.isNumeric() ? current.asDouble() : double(sub.defaults[0]), double(sub.min), double(sub.max)));
                    const bool seed = std::string(sub.name) == "seed";
                    if (seed)   // (room for New beside it)
                        ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("New").x
                            - ImGui::GetStyle().FramePadding.x * 2.f - ImGui::GetStyle().ItemSpacing.x, 20.f));
                    if (ImGui::DragInt("##value", &v, sub.speed, int(sub.min), int(sub.max), sub.format, ImGuiSliderFlags_AlwaysClamp))
                    {
                        value = v;
                        edited = gesture = true;
                    }
                    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                        m_wantCursorLock = true;
                    if (seed)
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("New"))
                        {
                            // A seed picked at random (one undo step): other ground, the same character.
                            std::uniform_int_distribution<int> pick(int(sub.min), int(sub.max));
                            value = pick(m_scatterRandom);
                            edited = true;
                        }
                        ImGui::SetItemTooltip("A new seed, picked at random: another pattern with the same settings");
                    }
                    break;
                }
                case ValueKind::Toggle:
                {
                    bool on = current.isBool() ? current.asBool() : sub.defaults[0] != 0.f;
                    if (ImGui::Checkbox("##value", &on))
                    {
                        value = on;
                        edited = true;
                    }
                    break;
                }
                case ValueKind::Text:
                {
                    // Applied when typing ends, so a name is one undo step.
                    char text[128] = {};
                    const std::string now = current.isString() ? current.asString() : std::string();
                    std::strncpy(text, now.c_str(), sizeof(text) - 1);
                    ImGui::InputText("##value", text, sizeof(text));
                    if (ImGui::IsItemDeactivatedAfterEdit() && now != text)
                    {
                        value = std::string(text);
                        edited = true;
                    }
                    break;
                }
                case ValueKind::Choice:
                {
                    const std::vector<std::string> names = ChoiceNames(sub);
                    const std::string now = current.isString() ? current.asString() : std::string();
                    if (ImGui::BeginCombo("##value", now.c_str()))
                    {
                        for (const std::string& option : names)
                            if (ImGui::Selectable(option.c_str(), option == now) && option != now)
                            {
                                value = option;
                                edited = true;
                            }
                        ImGui::EndCombo();
                    }
                    break;
                }
                case ValueKind::LayerRef:
                {
                    // The component's layers by name, kept by id.
                    const std::string now = current.isString() ? current.asString() : std::string();
                    auto layerName = [&](const Json::Value& layer, Json::ArrayIndex at) {
                        const std::string named = layer["name"].isString() ? layer["name"].asString() : std::string();
                        return named.empty() ? "Layer " + std::to_string(at + 1) : named;
                    };
                    std::string shown = now.empty() ? std::string("None") : std::string("(removed layer)");
                    for (Json::ArrayIndex l = 0; l < m_listLayers.size(); ++l)
                        if (m_listLayers[l]["id"].isString() && m_listLayers[l]["id"].asString() == now)
                            shown = layerName(m_listLayers[l], l);
                    if (ImGui::BeginCombo("##value", shown.c_str()))
                    {
                        for (Json::ArrayIndex l = 0; l < m_listLayers.size(); ++l)
                        {
                            const std::string id = m_listLayers[l]["id"].isString() ? m_listLayers[l]["id"].asString() : std::string();
                            if (id.empty())
                                continue;   // (an entry without an id yet gets one with the list's next edit)
                            ImGui::PushID(int(l));
                            if (ImGui::Selectable(layerName(m_listLayers[l], l).c_str(), id == now) && id != now)
                            {
                                value = id;
                                edited = true;
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }
                    break;
                }
                case ValueKind::Texture:
                case ValueKind::Heightmap:
                case ValueKind::Prefab:
                    if (const std::optional<std::string> chosen = EntryAssetField(sub, current.isString() ? current.asString() : std::string()))
                    {
                        value = *chosen;
                        edited = true;
                        // (Fields that suit the texture, by its name: a terrain layer's ORM fills its
                        // Roughness and Metallic Maps, each with its channel.)
                        if (sub.textureChanged)
                        {
                            const std::optional<Guid> guid = Guid::Parse(*chosen);
                            const AssetRecord* record = guid && m_viewer.Assets() ? m_viewer.Assets()->Find(*guid) : nullptr;
                            textureBefore = current.isString() ? current.asString() : std::string();
                            textureFile = record ? record->path : std::string();
                        }
                    }
                    break;
                case ValueKind::List:
                {
                    // A list inside this entry (a layer's Rules): its count and Add here, its entries
                    // below, one level in; a change to it is a change to this entry.
                    const Json::Value inner = current.isArray() ? current : Json::Value(Json::arrayValue);
                    auto setInner = [&](const Json::Value& changed, uint64_t innerGesture) {
                        Json::Value next = list;
                        next[i][sub.name] = changed;
                        setValue(next, innerGesture);
                    };
                    DrawListAdd(sub, inner, setInner);
                    const Json::Value writtenInner = written.isArray() && i < written.size() ? written[i][sub.name] : Json::Value();
                    DrawListEntries(sub, inner, writtenInner, setInner, depth + 1);
                    break;
                }
                default:
                    ImGui::TextDisabled("(not editable here)");
                    break;
                }
                if (edited)
                {
                    Json::Value next = list;
                    next[i][sub.name] = value;
                    if (sub.kind == ValueKind::Choice && sub.choiceChanged)
                        sub.choiceChanged(next[i]);   // (a rule's range to suit its new input)
                    if (sub.textureChanged)
                        sub.textureChanged(next[i], sub.name, textureBefore, textureFile);
                    if (gesture)
                    {
                        if (!m_valueGestureOpen)
                        {
                            ++m_gesture;
                            m_valueGestureOpen = true;
                        }
                        setValue(next, m_gesture);
                    }
                    else
                    {
                        m_valueGestureOpen = false;
                        setValue(next, 0);
                    }
                }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
    }
}
