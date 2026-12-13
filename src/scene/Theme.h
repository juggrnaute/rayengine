// RayEngine - the game UI's Theme (docs/plans/ui.md, U4b): an asset (.theme) of named values, colours,
// numbers and fonts ("Accent", "Corners", "Body"), and the links a UI component's fields make to them.
// A field linked to a Theme value takes that value wherever the component is set (SceneDocument), so
// changing Accent changes every field linked to it, in every prefab and scene. A link is saved beside
// the field, as "<field>@theme": "<the Theme's GUID>/<the value's id>" (an id that never changes, so
// renaming a value keeps its links); "" there undoes a prefab's link on an instance. What a *kind* of
// thing looks like is a prefab's business; the Theme holds only what cuts across kinds (the author,
// 2026-11-12). No GPU: tested on its own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"
#include "scene/ValueComponents.h"

#include <json/json.h>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ray
{
    // A Theme file's extension.
    inline constexpr const char* kThemeExtension = ".theme";
    // A link's field name is the linked field's with this after it: "colour@theme".
    inline constexpr const char* kThemeLinkSuffix = "@theme";

    enum class ThemeKind { Colour, Number, Font };

    struct ThemeValue
    {
        std::string id;                 // never changes (links hold it): 8 letters and digits
        std::string name;               // shown: "Accent"
        ThemeKind kind = ThemeKind::Colour;
        Json::Value value;              // [r, g, b] linear; a number; a font's GUID ("" the engine's own)
    };

    struct ThemeData
    {
        std::vector<ThemeValue> values;

        [[nodiscard]] const ThemeValue* Find(const std::string& id) const;
        // A new value of that kind, its name made unique ("Colour", "Colour 2"), with a fresh id.
        ThemeValue& Add(ThemeKind kind);
    };

    const char* ThemeKindName(ThemeKind kind);   // "colour", "number", "font" (as in files)

    // A Theme file's text, and back. Unreadable values are left out (the error says which).
    bool ParseTheme(const std::string& text, ThemeData& theme, std::string& error);
    std::string FormatTheme(const ThemeData& theme);
    bool ReadThemeFile(const std::filesystem::path& path, ThemeData& theme, std::string& error);
    bool WriteThemeFile(const std::filesystem::path& path, const ThemeData& theme, std::string& error);
    // The Theme a new project starts with, and Create > Theme makes: neutral, dark (docs/plans/ui.md).
    ThemeData StarterTheme();

    // ---- Links ----------------------------------------------------------------------------------

    // Whether a component's fields can be linked (the game UI's), and which of its fields (colours,
    // numbers, fonts).
    bool ThemableType(const ValueType& type);
    bool ThemableField(const ValueField& field);
    // The Theme value a field takes when its object's Theme is chosen (the Inspector's Theme list): the id
    // of one of the starter values Create > Theme makes ("accent00" for a Slider's fill), or null for a
    // field with none. A Theme without that value leaves the field as it is.
    // `object` is what the field's object is (a Panel on a Button takes Button, on a Toggle Control).
    enum class ThemeObject { Plain, Button, Toggle, Slider, ProgressBar };
    ThemeObject ThemeObjectOf(const std::vector<std::string>& componentTypes);
    const char* ThemeRoleOf(const ValueType& type, const ValueField& field, ThemeObject object);

    // What Hierarchy > Create > UI gives a control: its Panel's fields ("Button", "Toggle", "ProgressBar";
    // empty otherwise) and a Button's words. The starter Theme's values are these and the components'
    // defaults, so choosing it on a control just made changes nothing (2026-11-13).
    Json::Value UiCreatedPanel(const std::string& control);
    Json::Value UiCreatedButtonWords();
    // Whether a Theme value of that kind fits the field.
    bool ThemeKindFits(ThemeKind kind, const ValueField& field);
    // "<theme>/<id>", and back (false: not a link, or "").
    std::string MakeThemeLink(const Guid& theme, const std::string& id);
    bool ParseThemeLink(const std::string& link, Guid& theme, std::string& id);

    // Reads a Theme by its GUID (the editor and the player read the asset's file); false if there's none.
    using ThemeLoader = std::function<bool(const Guid& theme, ThemeData& data)>;
    // The themes links read: loaded through `loader` the first time each is asked for, then kept until
    // ForgetTheme (its file changed). One project's at a time.
    void SetThemeLoader(ThemeLoader loader);
    void ForgetTheme(const Guid& theme);
    void ForgetThemes();
    // Kept until ForgetTheme: null if the Theme can't be read.
    const ThemeData* LoadedTheme(const Guid& theme);
    // What a link points at now: null if its Theme or value is gone.
    const ThemeValue* LinkedValue(const std::string& link);

    // `fields` (a component's, as SceneDocument hands them to `set`) with every linked field given its
    // Theme value (a number kept inside the field's range), or null when nothing in it is linked (so
    // most components cost one check). A link whose value is gone, or of another kind, leaves the
    // field's own value.
    // `linked` (if given) says whether any field is linked at all, resolved or not.
    std::optional<Json::Value> WithThemeValues(const ValueType& type, const Json::Value& fields, bool* linked = nullptr);

    // On an entity whose components have links (SceneDocument marks it), so a Theme's change finds them.
    struct UsesTheme {};
}
