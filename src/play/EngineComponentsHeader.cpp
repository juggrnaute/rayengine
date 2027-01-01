// RayEngine - the engine's settings components as plain structs for a project's code.
// Copyright (c) 2026 RayEngine contributors.

#include "play/EngineComponentsHeader.h"

#include <cctype>
#include <cstdio>
#include <set>
#include <sstream>

namespace ray
{
    namespace
    {
        // Engine components left out (docs/plans/engine-components-in-code.md, "Not covered"): a
        // Terrain (nearly everything about it remakes it), a Socket (a bone's name), Credits (no fields:
        // the engine fills its Text), a Material Preview (no fields: the editor's, to show a material), Saved (read when saving).
        const std::set<std::string> kLeftOut = { "Terrain", "Socket", "GameCredits", "MaterialPreview", "Saved" };
        // Components with calls of their own besides their fields (Rigidbody.h, Character.h,
        // Animator.h, ParticleEmitter.h, ComputePass.h, BlendShapes.h).
        const std::set<std::string> kWithCalls = { "Rigidbody", "Character", "NavAgent", "Animator", "ParticleEmitter", "ComputePass", "BlendShapes", "Button", "Toggle", "Slider", "TextField", "SoundSource" };
        // Fields left out: changing them makes the thing again (seconds of work) rather than
        // adjusting it.
        bool LeftOutField(const std::string& type, const std::string& field)
        {
            if (type == "Water")
                return field == "mode" || field == "width" || field == "length";   // its tiles made again
            return false;
        }
        // Fields the engine can't yet apply while playing to what it built when Play started.
        bool LiveField(const std::string& type, const std::string& field)
        {
            if (type == "Collider" || type == "Character")
                return false;   // the physics shape is made when Play starts (a follow-up: remade when changed)
            if (type == "Animator")
                return false;   // while playing, what it plays is ray::Animator's (Play, CrossFade, SetSpeed)
            if (type == "Rigidbody")
                return field != "motion";   // Moving or Moved By Code: what kind of body it is
            return true;
        }

        std::string Identifier(const std::string& name)
        {
            std::string out;
            bool upper = true;
            for (char c : name)
            {
                if (std::isalnum(static_cast<unsigned char>(c)))
                {
                    out += upper ? char(std::toupper(static_cast<unsigned char>(c))) : c;
                    upper = false;
                }
                else
                    upper = true;
            }
            return out;
        }

        std::string Float(float value)
        {
            char text[48];
            std::snprintf(text, sizeof text, "%.9g", double(value));
            std::string s = text;
            if (s.find_first_of(".eEn") == std::string::npos)
                s += ".0";
            return s + "f";
        }

        std::string Plain(float value)
        {
            char text[32];
            std::snprintf(text, sizeof text, "%g", double(value));
            return text;
        }

        // A comment's text wrapped at about 100 columns, each line starting with `indent` "// ".
        std::string Comment(const std::string& text, const std::string& indent)
        {
            std::string out, line;
            std::istringstream words(text);
            std::string word;
            while (words >> word)
            {
                if (!line.empty() && indent.size() + 3 + line.size() + 1 + word.size() > 104)
                {
                    out += indent + "// " + line + "\n";
                    line.clear();
                }
                line += (line.empty() ? "" : " ") + word;
            }
            if (!line.empty())
                out += indent + "// " + line + "\n";
            return out;
        }

        std::vector<EngineComponentType> Build()
        {
            std::vector<EngineComponentType> list;
            for (const ValueType& type : ValueTypes())
            {
                if (type.fromProjectCode || type.retired || kLeftOut.count(type.type))
                    continue;
                EngineComponentType t;
                t.type = &type;
                t.structName = type.type;
                t.hasCalls = kWithCalls.count(type.type) != 0;
                for (const ValueField& field : type.fields)
                {
                    if (LeftOutField(type.type, field.name))
                        continue;
                    EngineField f;
                    f.field = &field;
                    f.live = LiveField(type.type, field.name);
                    switch (field.kind)
                    {
                    case ValueKind::Number: f.as = EngineField::As::Float; break;
                    case ValueKind::Whole: f.as = EngineField::As::Int; break;
                    case ValueKind::Toggle: f.as = EngineField::As::Bool; break;
                    case ValueKind::Colour: f.as = EngineField::As::Color; break;
                    case ValueKind::Vector: f.as = EngineField::As::Vec3; break;
                    case ValueKind::Text: f.as = EngineField::As::Text; break;
                    case ValueKind::Choice:
                        f.as = EngineChoiceEnumNames(field).empty() ? EngineField::As::Int : EngineField::As::Choice;
                        break;
                    default:
                        continue;   // an asset, a text, a list: not offered (yet)
                    }
                    t.fields.push_back(f);
                }
                // Laid out as the compiler does: bool 1 byte, float, int and enums 4 (aligned to 4),
                // Color and Vec3 12 (aligned to 4), then the object (8, aligned to 8).
                uint32_t at = 0;
                for (EngineField& f : t.fields)
                {
                    const uint32_t size = f.Size();
                    const uint32_t align = f.as == EngineField::As::Bool || f.as == EngineField::As::Text ? 1u : 4u;
                    at = (at + align - 1) / align * align;
                    f.offset = at;
                    at += size;
                }
                at = (at + 7) / 8 * 8;
                t.objectOffset = at;
                t.size = at + 8;
                list.push_back(std::move(t));
            }
            return list;
        }
    }

    std::vector<std::string> EngineChoiceEnumNames(const ValueField& field)
    {
        std::vector<std::string> names;
        for (const std::string& name : ChoiceNames(field))
        {
            const std::string id = Identifier(name);
            if (id.empty() || !std::isalpha(static_cast<unsigned char>(id[0])))
                return {};
            names.push_back(id);
        }
        return names;
    }

    const std::vector<EngineComponentType>& EngineComponentTypes()
    {
        static const std::vector<EngineComponentType> list = Build();
        return list;
    }

    const EngineComponentType* FindEngineComponentType(const std::string& type)
    {
        for (const EngineComponentType& t : EngineComponentTypes())
            if (type == t.type->type)
                return &t;
        return nullptr;
    }

    std::string MakeEngineComponentsHeader()
    {
        std::string h;
        h += "// RayEngine - the engine's own settings components as plain structs: read and change them while\n"
             "// playing as a project's own components are, `self.Get<ray::PointLight>()`, `ray::Find<ray::Vignette>()`,\n"
             "// or a system's parameter (`ray::PointLight& light`). The engine copies each one's values in when\n"
             "// asked for and writes changes back after each system (clamped to the Inspector's ranges); Stop\n"
             "// puts them back. Fields are named as in scene files and the reference page (Help > Documentation,\n"
             "// Components). Rigidbody, Character, Animator and Particle Emitter have calls of their own too\n"
             "// (AddForce, Move, Play, Burst): their fields are here, the calls in their own headers.\n"
             "// Made by the engine from its own components (src/play/EngineComponentsHeader.cpp): don't edit.\n"
             "#pragma once\n\n"
             "#include \"rayengine/Math.h\"\n"
             "#include \"rayengine/Text.h\"\n"
             "#include \"rayengine/detail/Api.h\"\n\n"
             "#include <cstddef>\n"
             "#include <cstdint>\n\n"
             "namespace ray\n{\n";
        bool first = true;
        for (const EngineComponentType& t : EngineComponentTypes())
        {
            if (!first)
                h += "\n";
            first = false;
            const std::string name = t.hasCalls ? "detail::" + t.structName + "Fields" : t.structName;
            const std::string bare = t.hasCalls ? t.structName + "Fields" : t.structName;
            if (t.hasCalls)
                h += "    namespace detail\n    {\n";
            const std::string in = t.hasCalls ? "    " : "";
            h += Comment(std::string("The ") + t.type->label + " component (in files: " + t.type->type + ")" +
                             (t.hasCalls ? ": its fields (ray::" + t.structName + " adds its calls)." : "."), in + "    ");
            h += in + "    struct " + bare + "\n" + in + "    {\n";
            for (const EngineField& f : t.fields)
            {
                const ValueField& field = *f.field;
                std::string enumName;
                if (f.as == EngineField::As::Choice)
                {
                    // (The enum first, with a comment of its own, so the field's comment sits on the field.)
                    const std::vector<std::string> names = EngineChoiceEnumNames(field);
                    enumName = Identifier(field.name);
                    if (t.hasCalls && enumName == "RootMotion")
                        enumName = "RootMotionMode";   // (Animator::RootMotion() is a call)
                    std::string values;
                    for (size_t i = 0; i < names.size(); ++i)
                        values += (i ? ", " : "") + names[i];
                    h += Comment(std::string("The choices for ") + field.label + ".", in + "        ");
                    h += in + "        enum class " + enumName + " : int32_t { " + values + " };\n";
                }
                std::string note = std::string(field.label) + ".";
                if (field.tooltip && *field.tooltip)
                    note += std::string(" ") + field.tooltip;
                if ((field.kind == ValueKind::Number || field.kind == ValueKind::Whole) && field.max > field.min)
                    note += " (" + Plain(field.min) + " to " + Plain(field.max) + ")";
                if (!f.live)
                    note += " Read only while playing.";
                h += Comment(note, in + "        ");
                const std::string member = field.name;
                switch (f.as)
                {
                case EngineField::As::Float:
                    h += in + "        float " + member + " = " + Float(field.defaults[0]) + ";\n";
                    break;
                case EngineField::As::Int:
                    if (field.kind == ValueKind::Choice)
                    {
                        std::string choices;
                        int i = 0;
                        for (const std::string& c : ChoiceNames(field))
                            {
                            // (One step each: in one expression, compilers differ in which `i` comes first.)
                            choices += (i ? ", " : "") + std::to_string(i) + " " + c;
                            ++i;
                        }
                        h += Comment("One of: " + choices + ".", in + "        ");
                    }
                    h += in + "        int " + member + " = " + std::to_string(int(field.defaults[0])) + ";\n";
                    break;
                case EngineField::As::Bool:
                    h += in + "        bool " + member + " = " + (field.defaults[0] != 0.f ? "true" : "false") + ";\n";
                    break;
                case EngineField::As::Color:
                    h += in + "        Color " + member + " = { " + Float(field.defaults[0]) + ", " + Float(field.defaults[1]) + ", " +
                         Float(field.defaults[2]) + " };\n";
                    break;
                case EngineField::As::Vec3:
                    h += in + "        Vec3 " + member + " = { " + Float(field.defaults[0]) + ", " + Float(field.defaults[1]) + ", " +
                         Float(field.defaults[2]) + " };\n";
                    break;
                case EngineField::As::Text:
                {
                    std::string quoted;
                    for (const char* c = field.defaultText ? field.defaultText : ""; *c; ++c)
                        quoted += *c == '"' || *c == '\\' ? std::string("\\") + *c : std::string(1, *c);
                    h += in + "        Text " + member + " = \"" + quoted + "\";\n";
                    break;
                }
                case EngineField::As::Choice:
                {
                    const std::vector<std::string> names = EngineChoiceEnumNames(field);
                    const size_t index = size_t(field.defaults[0]) < names.size() ? size_t(field.defaults[0]) : 0;
                    h += in + "        " + enumName + " " + member + " = " + enumName + "::" + names[index] + ";\n";
                    break;
                }
                }
            }
            h += in + "        // The engine's: which object these values are (set when it hands them out).\n";
            h += in + "        uint64_t rayObject = 0;\n";
            h += in + "    };\n";
            if (!t.hasCalls)
                h += "    namespace detail\n    {\n";
            // Its fields for the engine: names, types, where each is.
            h += "    inline const FieldDesc " + bare + "_rayFields[] = {\n";
            for (const EngineField& f : t.fields)
            {
                const char* type = f.as == EngineField::As::Float ? "Float" : f.as == EngineField::As::Bool ? "Bool"
                                 : f.as == EngineField::As::Color ? "Color" : f.as == EngineField::As::Vec3 ? "Vec3"
                                 : f.as == EngineField::As::Text ? "Text" : "Int";
                h += std::string("        { \"") + f.field->name + "\", FieldType::" + type + ", static_cast<uint32_t>(offsetof(" + (t.hasCalls ? bare : "ray::" + name) +
                     ", " + f.field->name + ")) },\n";
            }
            h += "        { nullptr, FieldType::Float, 0 } };\n";
            const std::string qualified = t.hasCalls ? bare : "ray::" + name;
            h += "    static_assert(sizeof(" + qualified + ") == " + std::to_string(t.size) + " && offsetof(" + qualified + ", rayObject) == " +
                 std::to_string(t.objectOffset) + ", \"the engine lays " + t.structName + " out this way\");\n";

            h += "    inline ComponentDesc " + bare + "_rayDesc = { \"engine:" + std::string(t.type->type) + "\", static_cast<uint32_t>(sizeof(" +
                 qualified + ")),\n        static_cast<uint32_t>(alignof(" + qualified + ")), nullptr, " + bare + "_rayFields, " +
                 std::to_string(t.fields.size()) + ", nullptr };\n";
            h += "    }\n";
            if (!t.hasCalls)
                h += "    // (The engine's: what " + name + " is, for Get<" + name + ">.)\n    inline detail::ComponentDesc* RayComponentDesc(" + name +
                     "*) { return &detail::" + name + "_rayDesc; }\n";
        }
        h += "\n    namespace detail\n    {\n        // Every one above, for the engine's tests.\n        inline const ComponentDesc* const kEngineComponents[] = {\n";
        for (const EngineComponentType& t : EngineComponentTypes())
            h += "            &" + (t.hasCalls ? t.structName + "Fields" : t.structName) + "_rayDesc,\n";   // (all in detail)
        h += "        };\n    }\n}\n";
        return h;
    }
}
