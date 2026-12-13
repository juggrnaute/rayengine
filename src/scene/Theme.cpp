// RayEngine - the game UI's Theme (Theme.h).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/Theme.h"

#include "project/AssetMeta.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <unordered_map>

namespace ray
{
    namespace
    {
        std::string NewValueId()
        {
            static std::mt19937 random{ std::random_device{}() };
            static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789";
            std::string id;
            for (int i = 0; i < 8; ++i)
                id += letters[random() % 36];
            return id;
        }

        bool KindFromName(const std::string& name, ThemeKind& kind)
        {
            for (ThemeKind k : { ThemeKind::Colour, ThemeKind::Number, ThemeKind::Font })
                if (name == ThemeKindName(k))
                {
                    kind = k;
                    return true;
                }
            return false;
        }

        bool ValueFits(ThemeKind kind, const Json::Value& value)
        {
            switch (kind)
            {
            case ThemeKind::Colour:
                return value.isArray() && value.size() == 3 && value[0].isNumeric() && value[1].isNumeric() && value[2].isNumeric();
            case ThemeKind::Number: return value.isNumeric();
            case ThemeKind::Font: return value.isString() && (value.asString().empty() || Guid::Parse(value.asString()));
            }
            return false;
        }

        Json::Value DefaultOf(ThemeKind kind)
        {
            switch (kind)
            {
            case ThemeKind::Colour:
            {
                Json::Value c(Json::arrayValue);
                c.append(0.5), c.append(0.5), c.append(0.5);
                return c;
            }
            case ThemeKind::Number: return 0.0;
            case ThemeKind::Font: return "";
            }
            return Json::Value();
        }
    }

    const char* ThemeKindName(ThemeKind kind)
    {
        switch (kind)
        {
        case ThemeKind::Colour: return "colour";
        case ThemeKind::Number: return "number";
        case ThemeKind::Font: return "font";
        }
        return "colour";
    }

    const ThemeValue* ThemeData::Find(const std::string& id) const
    {
        for (const ThemeValue& v : values)
            if (v.id == id)
                return &v;
        return nullptr;
    }

    ThemeValue& ThemeData::Add(ThemeKind kind)
    {
        ThemeValue v;
        v.kind = kind;
        v.value = DefaultOf(kind);
        const std::string base = kind == ThemeKind::Colour ? "Colour" : kind == ThemeKind::Number ? "Number" : "Font";
        v.name = base;
        for (int n = 2;; ++n)
        {
            const bool taken = std::any_of(values.begin(), values.end(), [&](const ThemeValue& o) { return o.name == v.name; });
            if (!taken)
                break;
            v.name = base + " " + std::to_string(n);
        }
        do
            v.id = NewValueId();
        while (Find(v.id));
        values.push_back(std::move(v));
        return values.back();
    }

    bool ParseTheme(const std::string& text, ThemeData& theme, std::string& error)
    {
        theme = ThemeData();
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::string parseError;
        std::istringstream in(text);
        if (!Json::parseFromStream(builder, in, &root, &parseError) || !root.isObject())
        {
            error = "not a Theme file (JSON with \"values\"): " + parseError;
            return false;
        }
        const Json::Value& values = root["values"];
        if (!values.isNull() && !values.isArray())
        {
            error = "\"values\" is a list";
            return false;
        }
        for (const Json::Value& v : values)
        {
            ThemeValue value;
            if (!v.isObject() || !v["id"].isString() || v["id"].asString().empty() || !v["name"].isString() || !v["kind"].isString()
                || !KindFromName(v["kind"].asString(), value.kind) || !ValueFits(value.kind, v["value"]))
            {
                error = "a value isn't {\"id\", \"name\", \"kind\": colour|number|font, \"value\"} (left out)";
                continue;
            }
            value.id = v["id"].asString();
            value.name = v["name"].asString();
            value.value = v["value"];
            if (theme.Find(value.id))
            {
                error = "two values have the id " + value.id + " (the second left out)";
                continue;
            }
            theme.values.push_back(std::move(value));
        }
        return true;
    }

    std::string FormatTheme(const ThemeData& theme)
    {
        Json::Value root(Json::objectValue);
        root["values"] = Json::Value(Json::arrayValue);
        for (const ThemeValue& v : theme.values)
        {
            Json::Value entry(Json::objectValue);
            entry["id"] = v.id;
            entry["name"] = v.name;
            entry["kind"] = ThemeKindName(v.kind);
            entry["value"] = v.value;
            root["values"].append(entry);
        }
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        return Json::writeString(builder, root) + "\n";
    }

    bool ReadThemeFile(const std::filesystem::path& path, ThemeData& theme, std::string& error)
    {
        std::string text;
        if (!ReadTextFile(path, text))
        {
            error = "couldn't read it";
            return false;
        }
        return ParseTheme(text, theme, error);
    }

    bool WriteThemeFile(const std::filesystem::path& path, const ThemeData& theme, std::string& error)
    {
        if (WriteTextFile(path, FormatTheme(theme)))
            return true;
        error = "couldn't write it";
        return false;
    }

    ThemeData StarterTheme()
    {
        // Exactly what Create > UI makes and the components' defaults, named (2026-11-13: "make
        // the default theme that gets created exactly match the defualt components"): choosing it on a
        // new control changes nothing; restyle from there.
        ThemeData theme;
        auto colour = [&](const char* id, const char* name, float r, float g, float b) {
            Json::Value c(Json::arrayValue);
            c.append(r), c.append(g), c.append(b);
            theme.values.push_back({ id, name, ThemeKind::Colour, c });
        };
        auto number = [&](const char* id, const char* name, double n) { theme.values.push_back({ id, name, ThemeKind::Number, n }); };
        colour("accent00", "Accent", 0.25f, 0.5f, 0.85f);
        colour("button00", "Button", 0.12f, 0.22f, 0.42f);
        colour("control0", "Control", 0.12f, 0.12f, 0.14f);
        colour("panel000", "Panel", 0.09f, 0.09f, 0.1f);
        colour("border00", "Border", 0.4f, 0.4f, 0.42f);
        colour("text0000", "Text", 1.f, 1.f, 1.f);
        colour("mark0000", "Mark", 0.9f, 0.9f, 0.92f);
        colour("track000", "Track", 0.2f, 0.2f, 0.22f);
        theme.values.push_back({ "bodyfont", "Body Font", ThemeKind::Font, "" });
        number("bodysize", "Body Size", 32.0);
        number("btnsize0", "Button Text Size", 28.0);
        number("titlesiz", "Title Size", 48.0);
        number("corners0", "Corners", 8.0);
        return theme;
    }

    // ---- Links ----------------------------------------------------------------------------------

    bool ThemableType(const ValueType& type)
    {
        static const char* const types[] = { "UiRect", "Panel", "UiImage", "Label", "Button", "Toggle", "Slider", "ProgressBar", "ScrollView" };
        if (type.fromProjectCode)
            return false;
        for (const char* t : types)
            if (std::strcmp(type.type, t) == 0)
                return true;
        return false;
    }

    bool ThemableField(const ValueField& field)
    {
        return field.kind == ValueKind::Colour || field.kind == ValueKind::Number || field.kind == ValueKind::Whole
            || field.kind == ValueKind::Font;
    }

    ThemeObject ThemeObjectOf(const std::vector<std::string>& componentTypes)
    {
        for (const std::string& type : componentTypes)
        {
            if (type == "Button")
                return ThemeObject::Button;
            if (type == "Toggle")
                return ThemeObject::Toggle;
            if (type == "Slider")
                return ThemeObject::Slider;
            if (type == "ProgressBar")
                return ThemeObject::ProgressBar;
        }
        return ThemeObject::Plain;
    }

    const char* ThemeRoleOf(const ValueType& type, const ValueField& field, ThemeObject object)
    {
        // Which starter value goes where (StarterTheme), so each matches what Create > UI makes: a
        // Button's Panel the Button colour, a Toggle's box and a Progress Bar's background Control, a
        // plain Panel Panel (and square: Corners only on the controls); a Button's words Button Text
        // Size. Title Size is there to link by hand.
        const bool control = object == ThemeObject::Button || object == ThemeObject::Toggle || object == ThemeObject::ProgressBar;
        const std::string t = type.fromProjectCode ? std::string() : std::string(type.type), f = field.name;
        if (t == "Panel" && f == "colour")
            return object == ThemeObject::Button ? "button00" : control ? "control0" : "panel000";
        if (t == "Panel" && f == "borderColour")
            return "border00";
        if (t == "Panel" && f == "cornerRadius")
            return control ? "corners0" : nullptr;
        if (t == "Label" && f == "colour")
            return "text0000";
        if (t == "Label" && f == "size")
            return object == ThemeObject::Button ? "btnsize0" : "bodysize";
        if (t == "Label" && f == "font")
            return "bodyfont";
        if (t == "Toggle" && f == "markColour")
            return "mark0000";
        if (t == "Slider" && f == "trackColour")
            return "track000";
        if ((t == "Slider" || t == "ProgressBar") && f == "fillColour")
            return "accent00";
        if (t == "ScrollView" && f == "barColour")
            return "track000";
        if (t == "Slider" && f == "handleColour")
            return "mark0000";
        return nullptr;
    }

    Json::Value UiCreatedPanel(const std::string& control)
    {
        auto colour = [](float r, float g, float b) {
            Json::Value c(Json::arrayValue);
            c.append(r), c.append(g), c.append(b);
            return c;
        };
        Json::Value panel(Json::objectValue);
        if (control == "Button")
        {
            panel["colour"] = colour(0.12f, 0.22f, 0.42f);
            panel["cornerRadius"] = 8.0;
        }
        else if (control == "Toggle")
        {
            panel["colour"] = colour(0.12f, 0.12f, 0.14f);
            panel["cornerRadius"] = 8.0;   // (6 before the Theme: 8 as every control's, 2026-11-13)
            panel["borderWidth"] = 1.5;
        }
        else if (control == "ProgressBar")
        {
            panel["colour"] = colour(0.12f, 0.12f, 0.14f);
            panel["cornerRadius"] = 8.0;
        }
        return panel;
    }

    Json::Value UiCreatedButtonWords()
    {
        Json::Value words(Json::objectValue);
        words["text"] = "Button";
        words["size"] = 28.0;
        words["align"] = "Centre";
        words["alignDown"] = "Middle";
        words["wrap"] = false;
        return words;
    }

    bool ThemeKindFits(ThemeKind kind, const ValueField& field)
    {
        switch (kind)
        {
        case ThemeKind::Colour: return field.kind == ValueKind::Colour;
        case ThemeKind::Number: return field.kind == ValueKind::Number || field.kind == ValueKind::Whole;
        case ThemeKind::Font: return field.kind == ValueKind::Font;
        }
        return false;
    }

    std::string MakeThemeLink(const Guid& theme, const std::string& id)
    {
        return theme.ToString() + "/" + id;
    }

    bool ParseThemeLink(const std::string& link, Guid& theme, std::string& id)
    {
        const size_t slash = link.find('/');
        if (slash == std::string::npos || slash + 1 >= link.size())
            return false;
        const std::optional<Guid> guid = Guid::Parse(link.substr(0, slash));
        if (!guid || guid->IsNull())
            return false;
        theme = *guid;
        id = link.substr(slash + 1);
        return true;
    }

    namespace
    {
        struct Themes
        {
            std::mutex mutex;
            ThemeLoader loader;
            std::unordered_map<Guid, std::unique_ptr<ThemeData>> loaded;   // null: couldn't be read
        };
        Themes& AllThemes()
        {
            static Themes themes;
            return themes;
        }
    }

    void SetThemeLoader(ThemeLoader loader)
    {
        Themes& themes = AllThemes();
        const std::lock_guard<std::mutex> lock(themes.mutex);
        themes.loader = std::move(loader);
        themes.loaded.clear();
    }

    void ForgetTheme(const Guid& theme)
    {
        Themes& themes = AllThemes();
        const std::lock_guard<std::mutex> lock(themes.mutex);
        themes.loaded.erase(theme);
    }

    void ForgetThemes()
    {
        Themes& themes = AllThemes();
        const std::lock_guard<std::mutex> lock(themes.mutex);
        themes.loaded.clear();
    }

    const ThemeData* LoadedTheme(const Guid& theme)
    {
        Themes& themes = AllThemes();
        const std::lock_guard<std::mutex> lock(themes.mutex);
        auto found = themes.loaded.find(theme);
        if (found == themes.loaded.end())
        {
            auto data = std::make_unique<ThemeData>();
            if (!themes.loader || !themes.loader(theme, *data))
                data.reset();
            found = themes.loaded.emplace(theme, std::move(data)).first;
        }
        return found->second.get();   // (kept until forgotten: pointers stay good till then)
    }

    const ThemeValue* LinkedValue(const std::string& link)
    {
        Guid theme;
        std::string id;
        if (!ParseThemeLink(link, theme, id))
            return nullptr;
        const ThemeData* data = LoadedTheme(theme);
        return data ? data->Find(id) : nullptr;
    }

    std::optional<Json::Value> WithThemeValues(const ValueType& type, const Json::Value& fields, bool* linked)
    {
        if (linked)
            *linked = false;
        if (!fields.isObject() || !ThemableType(type))
            return std::nullopt;
        std::optional<Json::Value> out;
        for (const ValueField& field : type.fields)
        {
            if (!ThemableField(field))
                continue;
            const std::string linkName = std::string(field.name) + kThemeLinkSuffix;
            const Json::Value* link = fields.find(linkName.data(), linkName.data() + linkName.size());
            if (!link || !link->isString() || link->asString().empty())
                continue;
            if (linked)
                *linked = true;
            const ThemeValue* value = LinkedValue(link->asString());
            if (!value || !ThemeKindFits(value->kind, field))
                continue;
            if (!out)
                out = fields;
            Json::Value v = value->value;
            if ((field.kind == ValueKind::Number || field.kind == ValueKind::Whole) && field.max > field.min)
                v = std::clamp(v.asDouble(), double(field.min), double(field.max));
            if (field.kind == ValueKind::Whole)
                v = int(std::lround(v.asDouble()));
            (*out)[field.name] = v;
        }
        return out;
    }
}
