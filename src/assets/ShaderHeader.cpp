// RayEngine - a surface shader's header.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/ShaderHeader.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace ray
{
    namespace
    {
        // A header line's words: plain words, "quoted labels" and (parenthesised, groups) kept whole.
        bool Tokenize(std::string_view line, std::vector<std::string>& tokens, std::string& error)
        {
            size_t i = 0;
            while (i < line.size())
            {
                const char c = line[i];
                if (std::isspace(static_cast<unsigned char>(c)))
                {
                    ++i;
                    continue;
                }
                if (c == '"')
                {
                    const size_t end = line.find('"', i + 1);
                    if (end == std::string_view::npos)
                    {
                        error = "a label's closing quote is missing";
                        return false;
                    }
                    tokens.emplace_back(line.substr(i, end - i + 1));
                    i = end + 1;
                    continue;
                }
                if (c == '(')
                {
                    const size_t end = line.find(')', i + 1);
                    if (end == std::string_view::npos)
                    {
                        error = "a closing bracket is missing";
                        return false;
                    }
                    tokens.emplace_back(line.substr(i, end - i + 1));
                    i = end + 1;
                    continue;
                }
                size_t end = i;
                while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end])) && line[end] != '"'
                    && line[end] != '(')
                    ++end;
                tokens.emplace_back(line.substr(i, end - i));
                i = end;
            }
            return true;
        }

        bool IsLabel(const std::string& token)
        {
            return token.size() >= 2 && token.front() == '"' && token.back() == '"';
        }

        bool IsIdentifier(const std::string& token)
        {
            if (token.empty() || !(std::isalpha(static_cast<unsigned char>(token[0])) || token[0] == '_'))
                return false;
            for (char c : token)
                if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_'))
                    return false;
            return true;
        }

        bool ParseNumber(const std::string& text, float& value)
        {
            if (text.empty())
                return false;
            char* end = nullptr;
            value = std::strtof(text.c_str(), &end);
            return end && *end == '\0';
        }

        // "(a, b, c)" (or "(a, b)") into numbers.
        bool ParseGroup(const std::string& token, std::vector<float>& values)
        {
            if (token.size() < 2 || token.front() != '(' || token.back() != ')')
                return false;
            std::string inner = token.substr(1, token.size() - 2);
            size_t start = 0;
            while (start <= inner.size())
            {
                size_t comma = inner.find(',', start);
                if (comma == std::string::npos)
                    comma = inner.size();
                std::string part = inner.substr(start, comma - start);
                while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front())))
                    part.erase(part.begin());
                while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back())))
                    part.pop_back();
                float v = 0.f;
                if (!ParseNumber(part, v))
                    return false;
                values.push_back(v);
                start = comma + 1;
            }
            return true;
        }

        bool ParseShaderLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            bool named = false;
            for (size_t i = 1; i < tokens.size(); ++i)
            {
                if (tokens[i] == "name" && i + 1 < tokens.size() && IsLabel(tokens[i + 1]))
                {
                    header.name = tokens[i + 1].substr(1, tokens[i + 1].size() - 2);
                    named = !header.name.empty();
                    ++i;
                }
                else if (tokens[i] == "id" && i + 1 < tokens.size() && IsLabel(tokens[i + 1]))
                {
                    const std::optional<Guid> id = Guid::Parse(tokens[i + 1].substr(1, tokens[i + 1].size() - 2));
                    if (!id)
                    {
                        error = "the id is 32 hex digits in quotes";
                        return false;
                    }
                    header.id = *id;
                    ++i;
                }
                else if (tokens[i] == "cutout")
                {
                    header.cutout = true;
                    if (i + 2 < tokens.size() && tokens[i + 1] == "from")
                    {
                        if (!IsIdentifier(tokens[i + 2]))
                        {
                            error = "`cutout from` names the texture property Opacity reads the alpha of: cutout from BaseColorMap";
                            return false;
                        }
                        header.opacityTexture = tokens[i + 2];
                        i += 2;
                        if (i + 1 < tokens.size() && tokens[i + 1] == "or")
                        {
                            if (i + 2 >= tokens.size() || !IsIdentifier(tokens[i + 2]))
                            {
                                error = "`or` names the opacity map Opacity reads instead where it's set: cutout from BaseColorMap or OpacityMap";
                                return false;
                            }
                            header.opacityMap = tokens[i + 2];
                            i += 2;
                        }
                    }
                }
                else if (tokens[i] == "animated")
                    header.animated = true;
                else if (tokens[i] == "simulated")
                    header.simulated = true;
                else if (tokens[i] == "volumetric")
                    header.volumetric = true;
                else if (tokens[i] == "covermap")
                    header.coverMap = true;
                else if (tokens[i] == "atmosphere")
                    header.atmosphere = true;
                else if (tokens[i] == "detail")
                    header.skyDetail = true;
                else if (tokens[i] == "lean")
                    header.lean = true;
                else if (tokens[i] == "deform")
                    header.deform = true;
                else if (tokens[i] == "soft")
                    header.soft = true;
                else if (tokens[i] == "solid")
                    header.solid = true;
                else if (tokens[i] == "terrain")
                    header.terrain = true;
                else if (tokens[i] == "model" && i + 1 < tokens.size())
                {
                    if (tokens[i + 1] == "Standard")
                        header.model = ShadingModel::Standard;
                    else if (tokens[i + 1] == "Translucent")
                        header.model = ShadingModel::Translucent;
                    else if (tokens[i + 1] == "Cloth")
                        header.model = ShadingModel::Cloth;
                    else if (tokens[i + 1] == "Hair")
                        header.model = ShadingModel::Hair;
                    else if (tokens[i + 1] == "HairSimple")
                        header.model = ShadingModel::HairSimple;
                    else if (tokens[i + 1] == "Skin")
                        header.model = ShadingModel::Skin;
                    else if (tokens[i + 1] == "Transparent")
                        header.model = ShadingModel::Transparent;
                    else if (tokens[i + 1] == "Sky")
                        header.model = ShadingModel::Sky;
                    else if (tokens[i + 1] == "Clouds")
                        header.model = ShadingModel::Clouds;
                    else if (tokens[i + 1] == "Particles")
                        header.model = ShadingModel::Particles;
                    else if (tokens[i + 1] == "Decal")
                        header.model = ShadingModel::Decal;
                    else if (tokens[i + 1] == "Post")
                        header.model = ShadingModel::Post;
                    else if (tokens[i + 1] == "SurfaceEffect")
                        header.model = ShadingModel::SurfaceEffect;
                    else if (tokens[i + 1] == "Compute")
                        header.model = ShadingModel::Compute;
                    else if (tokens[i + 1] == "Volume")
                        header.model = ShadingModel::Volume;
                    else
                    {
                        error = "unknown shading model \"" + tokens[i + 1] + "\" (the engine has: Standard, Translucent, Cloth, Skin, Hair, HairSimple, Transparent, Sky, Clouds, Particles, Decal, Post, SurfaceEffect, Compute, Volume)";
                        return false;
                    }
                    ++i;
                }
                else
                {
                    error = "unexpected \"" + tokens[i] + "\" (a [Shader] line is: name \"Name\" [id \"...\"] model Standard [cutout [from Texture]] [lean] [deform] [animated] [atmosphere] [detail] [simulated] [volumetric] [covermap] [terrain] [soft] [solid])";
                    return false;
                }
            }
            if (!named)
            {
                error = "the [Shader] line needs a name: name \"Name\"";
                return false;
            }
            const char* notSurface = header.model == ShadingModel::Sky ? "a Sky shader"
                : header.model == ShadingModel::Clouds                  ? "a Clouds shader"
                : header.model == ShadingModel::Decal                   ? "a Decal shader"
                : header.model == ShadingModel::Post                    ? "a Post shader"
                : header.model == ShadingModel::SurfaceEffect                   ? "a Surface Effect shader"
                : header.model == ShadingModel::Compute                 ? "a Compute shader"
                : header.model == ShadingModel::Volume                  ? "a Volume shader"
                                                                        : "a Particles shader";
            if (!IsSurfaceModel(header.model) && header.cutout)
            {
                error = std::string(notSurface) + " can't be `cutout` (it has no surface)";
                return false;
            }
            if (!IsSurfaceModel(header.model) && header.lean)
            {
                error = std::string(notSurface) + " can't `lean` (it has no object to tilt)";
                return false;
            }
            if (!IsSurfaceModel(header.model) && header.deform)
            {
                error = std::string(notSurface) + " can't `deform` (it has no vertices to move)";
                return false;
            }
            if (header.simulated && (header.model != ShadingModel::Transparent || !header.deform))
            {
                error = "`simulated` is for a water shader: model Transparent with `deform` (its waves move the surface)";
                return false;
            }
            if (header.volumetric && header.model != ShadingModel::Clouds)
            {
                error = "`volumetric` is for a Clouds shader (model Clouds)";
                return false;
            }
            if (header.soft && header.model != ShadingModel::Particles)
            {
                error = "`soft` is for a Particles shader (model Particles)";
                return false;
            }
            if (header.solid && header.model != ShadingModel::Particles)
            {
                error = "`solid` is for a Particles shader (model Particles)";
                return false;
            }
            if (header.solid && header.soft)
            {
                error = "a Particles shader is `soft` or `solid`, not both";
                return false;
            }
            if (header.coverMap && header.model != ShadingModel::Clouds)
            {
                error = "`covermap` is for a Clouds shader (model Clouds)";
                return false;
            }
            if (header.atmosphere && header.model != ShadingModel::Sky)
            {
                error = "`atmosphere` is for a Sky shader (model Sky)";
                return false;
            }
            if (header.skyDetail && header.model != ShadingModel::Sky)
            {
                error = "`detail` is for a Sky shader (model Sky)";
                return false;
            }
            if (header.terrain && (header.model != ShadingModel::Standard || header.cutout || header.lean || header.deform))
            {
                error = "a `terrain` shader is model Standard, without cutout, lean or deform";
                return false;
            }
            return true;
        }

        // [Preset] "Label" Name=value Name=(r, g, b) ...: added to the preset of that label (one is made
        // if it's new). The names are checked once every property is read (ParseShaderHeader).
        bool ParsePresetLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            if (tokens.size() < 3 || !IsLabel(tokens[1]) || tokens[1].size() < 3)
            {
                error = "a [Preset] line is: \"Label\" Name=value [Name=value ...]";
                return false;
            }
            const std::string label = tokens[1].substr(1, tokens[1].size() - 2);
            ShaderPreset* preset = nullptr;
            for (ShaderPreset& existing : header.presets)
                if (existing.label == label)
                    preset = &existing;
            if (!preset)
            {
                header.presets.push_back({ label, {} });
                preset = &header.presets.back();
            }
            for (size_t i = 2; i < tokens.size(); ++i)
            {
                const size_t equals = tokens[i].find('=');
                if (equals == std::string::npos || equals == 0)
                {
                    error = "a preset's value is Name=value: \"" + tokens[i] + "\"";
                    return false;
                }
                const std::string name = tokens[i].substr(0, equals);
                std::string value = tokens[i].substr(equals + 1);
                if (value.empty() && i + 1 < tokens.size())
                    value = tokens[++i];   // (a colour's bracketed group, a token of its own)
                donut::math::float3 v(0.f);
                if (value == "true" || value == "false")
                    v.x = value == "true" ? 1.f : 0.f;
                else if (!value.empty() && value.front() == '(')
                {
                    std::vector<float> values;
                    if (!ParseGroup(value, values) || values.size() != 3)
                    {
                        error = "a preset's colour is Name=(r, g, b): " + name;
                        return false;
                    }
                    v = donut::math::float3(values[0], values[1], values[2]);
                }
                else
                {
                    char* end = nullptr;
                    v.x = std::strtof(value.c_str(), &end);
                    if (value.empty() || !end || *end != '\0')
                    {
                        error = "a preset's value isn't a number: " + name + "=" + value;
                        return false;
                    }
                }
                preset->values.emplace_back(name, v);
            }
            return true;
        }

        bool ParseCount(const std::string& text, uint32_t& value)
        {
            if (text.empty() || text.size() > 9 || text.find_first_not_of("0123456789") != std::string::npos)
                return false;
            value = uint32_t(std::stoul(text));
            return value > 0;
        }

        // A name a Compute shader gives a kernel or a resource: one the generated code doesn't use.
        bool ComputeName(const std::string& name, const char* what, std::string& error)
        {
            if (!IsIdentifier(name))
            {
                error = std::string(what) + " \"" + name + "\" isn't a name the shader can use (letters, digits and _, not starting with a digit)";
                return false;
            }
            if (name == "main" || name.rfind("Ray", 0) == 0 || name.rfind("Compute", 0) == 0)
            {
                error = std::string(what) + " \"" + name + "\": names starting with Ray or Compute, and main, are the engine's";
                return false;
            }
            return true;
        }

        // [Texture] Name format width height | [Texture] Name format screen
        bool ParseTextureLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            const char* form = "a [Texture] line is: Name format width height (or screen); formats r32f, rg32f, rgba32f, r16f, rg16f, rgba16f, rgba8, r32ui";
            if (tokens.size() < 4 || tokens.size() > 5)
            {
                error = form;
                return false;
            }
            ComputeTexture texture;
            if (!ComputeName(tokens[1], "texture", error))
                return false;
            texture.name = tokens[1];
            bool known = false;
            for (int f = 0; f <= int(ComputeFormat::R32UI); ++f)
                if (tokens[2] == ComputeFormatName(ComputeFormat(f)))
                {
                    texture.format = ComputeFormat(f);
                    known = true;
                }
            if (!known)
            {
                error = "unknown texture format \"" + tokens[2] + "\" (r32f, rg32f, rgba32f, r16f, rg16f, rgba16f, rgba8, r32ui)";
                return false;
            }
            if (tokens.size() == 4 && tokens[3] == "screen")
                texture.screen = true;
            else if (tokens.size() != 5 || !ParseCount(tokens[3], texture.width) || !ParseCount(tokens[4], texture.height)
                     || texture.width > 16384 || texture.height > 16384)
            {
                error = std::string(form) + " (sizes 1 to 16384)";
                return false;
            }
            header.computeTextures.push_back(texture);
            return true;
        }

        // [Buffer] Name type count
        bool ParseBufferLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            if (tokens.size() != 4)
            {
                error = "a [Buffer] line is: Name type count; types float, float2, float3, float4, uint, uint2, uint3, uint4, int, int2, int3, int4";
                return false;
            }
            ComputeBuffer buffer;
            if (!ComputeName(tokens[1], "buffer", error))
                return false;
            buffer.name = tokens[1];
            bool known = false;
            for (int e = 0; e <= int(ComputeElement::Int4); ++e)
                if (tokens[2] == ComputeElementName(ComputeElement(e)))
                {
                    buffer.element = ComputeElement(e);
                    known = true;
                }
            if (!known)
            {
                error = "unknown buffer type \"" + tokens[2] + "\" (float, float2, float3, float4, uint, uint2, uint3, uint4, int, int2, int3, int4)";
                return false;
            }
            if (!ParseCount(tokens[3], buffer.count) || buffer.count > (1u << 26))
            {
                error = "a [Buffer]'s count is a whole number from 1 to 67108864";
                return false;
            }
            header.computeBuffers.push_back(buffer);
            return true;
        }

        // [Kernel] Name over (Resource | screen | N | WxH) [threads x [y [z]]] [once]
        bool ParseKernelLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            const char* form = "a [Kernel] line is: Name over Resource (or screen, a count, or WxH) [threads x [y [z]]] [once]";
            if (tokens.size() < 4 || tokens[2] != "over")
            {
                error = form;
                return false;
            }
            ComputeKernel kernel;
            if (!ComputeName(tokens[1], "kernel", error))
                return false;
            kernel.name = tokens[1];
            const std::string& over = tokens[3];
            const size_t x = over.find('x');
            if (!over.empty() && std::isdigit(static_cast<unsigned char>(over[0])))
            {
                const bool sized = x == std::string::npos ? ParseCount(over, kernel.sizeX)
                                                          : ParseCount(over.substr(0, x), kernel.sizeX) && ParseCount(over.substr(x + 1), kernel.sizeY);
                if (!sized)
                {
                    error = "`over` takes a count (1024) or a size (256x256)";
                    return false;
                }
            }
            else if (over == "screen" || IsIdentifier(over))
                kernel.over = over;
            else
            {
                error = form;
                return false;
            }
            for (size_t i = 4; i < tokens.size(); ++i)
            {
                if (tokens[i] == "once")
                    kernel.once = true;
                else if (tokens[i] == "threads")
                {
                    int n = 0;
                    while (n < 3 && i + 1 < tokens.size() && !tokens[i + 1].empty() && std::isdigit(static_cast<unsigned char>(tokens[i + 1][0])))
                    {
                        if (!ParseCount(tokens[i + 1], kernel.threads[n]))
                        {
                            error = "`threads` takes one to three whole numbers";
                            return false;
                        }
                        ++n;
                        ++i;
                    }
                    if (n == 0)
                    {
                        error = "`threads` takes one to three whole numbers";
                        return false;
                    }
                    for (int k = n; k < 3; ++k)
                        kernel.threads[k] = 1;
                    if (uint64_t(kernel.threads[0]) * kernel.threads[1] * kernel.threads[2] > 1024 || kernel.threads[2] > 64)
                    {
                        error = "a thread group holds at most 1024 threads (and at most 64 in its third number)";
                        return false;
                    }
                }
                else
                {
                    error = "unexpected \"" + tokens[i] + "\" (" + form + ")";
                    return false;
                }
            }
            header.kernels.push_back(kernel);
            return true;
        }

        bool ParsePropertyLine(const std::vector<std::string>& tokens, ShaderHeader& header, std::string& error)
        {
            // [Property] <type> <Name> [= default] [range(a, b)] "Label" [flags]
            if (tokens.size() < 4)
            {
                error = "a [Property] line is: type Name [= default] [range(min, max)] \"Label\" [flags]";
                return false;
            }
            ShaderProperty p;
            const std::string& type = tokens[1];
            if (type == "texture")
                p.type = ShaderPropertyType::Texture;
            else if (type == "float")
                p.type = ShaderPropertyType::Float;
            else if (type == "color")
                p.type = ShaderPropertyType::Color;
            else if (type == "toggle")
                p.type = ShaderPropertyType::Toggle;
            else
            {
                error = "unknown property type \"" + type + "\" (texture, float, color or toggle)";
                return false;
            }
            if (!IsIdentifier(tokens[2]))
            {
                error = "\"" + tokens[2] + "\" isn't a name the shader can use (letters, digits and _, not starting with a digit)";
                return false;
            }
            // The functions' names: the generated code renames them per shader, so a property with one
            // of these names would break every pass's compile.
            for (const char* reserved : { "Surface", "Opacity", "Lean", "Deform", "Sky", "SkyDetail", "Clouds", "Particle", "Post", "SurfaceEffect", "Volume", "main" })
                if (tokens[2] == reserved)
                {
                    error = "\"" + tokens[2] + "\" is the name of a shader function; give the property another name";
                    return false;
                }
            p.name = tokens[2];
            if (p.type == ShaderPropertyType::Color)
                p.defaults = { 1.f, 1.f, 1.f };
            size_t i = 3;
            if (tokens[i] == "=")
            {
                if (p.type == ShaderPropertyType::Texture)
                {
                    error = "a texture has no \"= default\"; say what it reads as when none is set: white, black or normal";
                    return false;
                }
                if (i + 1 >= tokens.size())
                {
                    error = "\"=\" needs a default value";
                    return false;
                }
                const std::string& value = tokens[i + 1];
                if (p.type == ShaderPropertyType::Float)
                {
                    if (!ParseNumber(value, p.defaults.x))
                    {
                        error = "\"" + value + "\" isn't a number";
                        return false;
                    }
                }
                else if (p.type == ShaderPropertyType::Toggle)
                {
                    if (value != "true" && value != "false")
                    {
                        error = "a toggle's default is true or false";
                        return false;
                    }
                    p.defaults.x = value == "true" ? 1.f : 0.f;
                }
                else
                {
                    std::vector<float> values;
                    if (!ParseGroup(value, values) || values.size() != 3)
                    {
                        error = "a color's default is (r, g, b)";
                        return false;
                    }
                    p.defaults = { values[0], values[1], values[2] };
                }
                i += 2;
            }
            if (i < tokens.size() && tokens[i].rfind("range", 0) == 0)
            {
                std::vector<float> values;
                const std::string group = tokens[i] == "range" && i + 1 < tokens.size() ? tokens[++i] : tokens[i].substr(5);
                if (p.type != ShaderPropertyType::Float || !ParseGroup(group, values) || values.size() != 2 || values[0] > values[1])
                {
                    error = "a range is range(min, max), for a float";
                    return false;
                }
                p.hasRange = true;
                p.min = values[0];
                p.max = values[1];
                ++i;
            }
            if (i >= tokens.size() || !IsLabel(tokens[i]))
            {
                error = "the property needs a label in quotes, as the Inspector shows it: \"Base Color\"";
                return false;
            }
            p.label = tokens[i].substr(1, tokens[i].size() - 2);
            // A second text in quotes: what the property does, the Inspector's tooltip.
            if (i + 1 < tokens.size() && IsLabel(tokens[i + 1]))
            {
                ++i;
                p.tooltip = tokens[i].substr(1, tokens[i].size() - 2);
            }
            for (++i; i < tokens.size(); ++i)
            {
                const std::string& flag = tokens[i];
                if (p.type == ShaderPropertyType::Texture && flag == "srgb")
                    p.srgb = true;
                else if (p.type == ShaderPropertyType::Texture && flag == "white")
                    p.fallback = TextureFallback::White;
                else if (p.type == ShaderPropertyType::Texture && flag == "black")
                    p.fallback = TextureFallback::Black;
                else if (p.type == ShaderPropertyType::Texture && flag == "normal")
                    p.fallback = TextureFallback::FlatNormal;
                else if (p.type == ShaderPropertyType::Texture && flag == "channel")
                    p.channel = true;
                else if (p.type == ShaderPropertyType::Color && flag == "hdr")
                    p.hdr = true;
                else if ((p.type == ShaderPropertyType::Color || p.type == ShaderPropertyType::Float) && flag == "emission")
                    p.emission = true;
                else if ((p.type == ShaderPropertyType::Color || p.type == ShaderPropertyType::Float) && flag == "lit")
                    p.lit = true;
                else if (p.type == ShaderPropertyType::Float && flag == "motion")
                    p.motion = true;
                else if (flag == "detail")
                {
                    if (!header.skyDetail)
                    {
                        error = "`detail` on a property is for a Sky shader with `detail` on its [Shader] line";
                        return false;
                    }
                    p.detail = true;
                }
                else if ((p.type == ShaderPropertyType::Color || p.type == ShaderPropertyType::Float) && flag == "ignoredWhen")
                {
                    // (The tokenizer keeps "(SceneWind)" as the next word.)
                    const std::string group = i + 1 < tokens.size() ? tokens[i + 1] : std::string();
                    if (group.size() < 3 || group.front() != '(' || group.back() != ')')
                    {
                        error = "ignoredWhen needs the toggle property in brackets: ignoredWhen(SceneWind)";
                        return false;
                    }
                    ++i;
                    p.ignoredWhen = group.substr(1, group.size() - 2);
                    while (!p.ignoredWhen.empty() && std::isspace(static_cast<unsigned char>(p.ignoredWhen.back())))
                        p.ignoredWhen.pop_back();
                    while (!p.ignoredWhen.empty() && std::isspace(static_cast<unsigned char>(p.ignoredWhen.front())))
                        p.ignoredWhen.erase(p.ignoredWhen.begin());
                    const ShaderProperty* toggle = header.Find(p.ignoredWhen);
                    if (!toggle || toggle->type != ShaderPropertyType::Toggle)
                    {
                        error = "ignoredWhen(" + p.ignoredWhen + ") must name a toggle property declared above it";
                        return false;
                    }
                }
                else if ((p.type == ShaderPropertyType::Color || p.type == ShaderPropertyType::Float || p.type == ShaderPropertyType::Toggle)
                    && flag == "ignoredUnless")
                {
                    // (The tokenizer keeps "(ShoreWaves)" as the next word.)
                    const std::string group = i + 1 < tokens.size() ? tokens[i + 1] : std::string();
                    if (group.size() < 3 || group.front() != '(' || group.back() != ')')
                    {
                        error = "ignoredUnless needs the toggle property in brackets: ignoredUnless(ShoreWaves)";
                        return false;
                    }
                    ++i;
                    p.ignoredUnless = group.substr(1, group.size() - 2);
                    while (!p.ignoredUnless.empty() && std::isspace(static_cast<unsigned char>(p.ignoredUnless.back())))
                        p.ignoredUnless.pop_back();
                    while (!p.ignoredUnless.empty() && std::isspace(static_cast<unsigned char>(p.ignoredUnless.front())))
                        p.ignoredUnless.erase(p.ignoredUnless.begin());
                    const ShaderProperty* toggle = header.Find(p.ignoredUnless);
                    if (!toggle || toggle->type != ShaderPropertyType::Toggle)
                    {
                        error = "ignoredUnless(" + p.ignoredUnless + ") must name a toggle property declared above it";
                        return false;
                    }
                }
                else if ((p.type == ShaderPropertyType::Color || p.type == ShaderPropertyType::Float) && flag == "ignoredWith")
                {
                    // (The tokenizer keeps "(RoughnessMap)" as the next word.)
                    const std::string group = i + 1 < tokens.size() ? tokens[i + 1] : std::string();
                    if (group.size() < 3 || group.front() != '(' || group.back() != ')')
                    {
                        error = "ignoredWith needs the texture property in brackets: ignoredWith(RoughnessMap)";
                        return false;
                    }
                    ++i;
                    p.ignoredWith = group.substr(1, group.size() - 2);
                    while (!p.ignoredWith.empty() && std::isspace(static_cast<unsigned char>(p.ignoredWith.back())))
                        p.ignoredWith.pop_back();
                    while (!p.ignoredWith.empty() && std::isspace(static_cast<unsigned char>(p.ignoredWith.front())))
                        p.ignoredWith.erase(p.ignoredWith.begin());
                    const ShaderProperty* map = header.Find(p.ignoredWith);
                    if (!map || map->type != ShaderPropertyType::Texture)
                    {
                        error = "ignoredWith(" + p.ignoredWith + ") must name a texture property declared above it";
                        return false;
                    }
                }
                else
                {
                    error = "\"" + flag + "\" doesn't apply to a " + type
                        + " (textures: srgb, white, black, normal, channel; colors: hdr; colors and floats: emission, lit, ignoredWith(Map), "
                          "ignoredWhen(Toggle); colors, floats and toggles: ignoredUnless(Toggle))";
                    return false;
                }
            }
            if (p.type == ShaderPropertyType::Float && p.hasRange && (p.defaults.x < p.min || p.defaults.x > p.max))
            {
                error = "the default is outside the range";
                return false;
            }
            if (header.Find(p.name))
            {
                error = "\"" + p.name + "\" is already a property";
                return false;
            }
            header.properties.push_back(std::move(p));
            return true;
        }
    }

    const ShaderProperty* ShaderHeader::Find(std::string_view property) const
    {
        for (const ShaderProperty& p : properties)
            if (p.name == property)
                return &p;
        return nullptr;
    }

    bool ShaderHeader::IsSectionSwitch(std::string_view property) const
    {
        for (const ShaderProperty& p : properties)
            if (!p.sectionSwitch.empty() && p.sectionSwitch == property)
                return true;
        return false;
    }

    bool ParseShaderHeader(std::string_view text, ShaderHeader& header, std::vector<std::string>& errors)
    {
        header = ShaderHeader();
        header.volumeGlows = text.find(".emission") != std::string_view::npos;
        for (const char* moving : { ".time", "SurfaceTime", "Wind", "ComputeTexture", "ComputeBuffer" })
            header.volumeMoves = header.volumeMoves || text.find(moving) != std::string_view::npos;
        bool sawShader = false;
        int lineNumber = 0;
        std::string pendingSection;   // a [Section] line's label, for the next property
        bool pendingClosed = false;
        std::string pendingSwitch;
        size_t start = 0;
        while (start <= text.size())
        {
            size_t end = text.find('\n', start);
            if (end == std::string_view::npos)
                end = text.size();
            std::string_view line = text.substr(start, end - start);
            start = end + 1;
            ++lineNumber;
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            // Header lines: "// [Shader] ...", "// [Property] ..." or "// [Section] ...".
            size_t at = 0;
            while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at])))
                ++at;
            if (line.substr(at, 2) != "//")
                continue;
            at += 2;
            while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at])))
                ++at;
            const std::string_view rest = line.substr(at);
            const bool shaderLine = rest.rfind("[Shader]", 0) == 0;
            const bool propertyLine = rest.rfind("[Property]", 0) == 0;
            const bool sectionLine = rest.rfind("[Section]", 0) == 0;
            const bool presetLine = rest.rfind("[Preset]", 0) == 0;
            const bool textureLine = rest.rfind("[Texture]", 0) == 0;
            const bool bufferLine = rest.rfind("[Buffer]", 0) == 0;
            const bool kernelLine = rest.rfind("[Kernel]", 0) == 0;
            if (!shaderLine && !propertyLine && !sectionLine && !presetLine && !textureLine && !bufferLine && !kernelLine)
                continue;
            std::vector<std::string> tokens;
            std::string error;
            if (Tokenize(rest, tokens, error))
            {
                if (shaderLine)
                {
                    if (sawShader)
                        error = "a second [Shader] line";
                    else if (ParseShaderLine(tokens, header, error))
                        sawShader = true;
                }
                else if (presetLine)
                    ParsePresetLine(tokens, header, error);
                else if (textureLine || bufferLine || kernelLine)
                {
                    // (These may end with a comment: // [Texture] Height rg16f 512 512   // now and a frame ago)
                    for (size_t t = 1; t < tokens.size(); ++t)
                        if (tokens[t].rfind("//", 0) == 0)
                        {
                            tokens.resize(t);
                            break;
                        }
                    if (textureLine)
                        ParseTextureLine(tokens, header, error);
                    else if (bufferLine)
                        ParseBufferLine(tokens, header, error);
                    else
                        ParseKernelLine(tokens, header, error);
                }
                else if (sectionLine)
                {
                    // [Section] "Label" [closed] [switch Name]: a heading before the next property.
                    bool closed = false;
                    std::string switchName;
                    bool good = tokens.size() >= 2 && IsLabel(tokens[1]) && tokens[1].size() >= 3;
                    for (size_t t = 2; good && t < tokens.size(); ++t)
                        if (tokens[t] == "closed" && !closed)
                            closed = true;
                        else if (tokens[t] == "switch" && switchName.empty() && t + 1 < tokens.size())
                            switchName = tokens[++t];
                        else
                            good = false;
                    if (!good)
                        error = "a [Section] line is: \"Label\" [closed] [switch ToggleName]";
                    else
                    {
                        pendingSection = tokens[1].substr(1, tokens[1].size() - 2);
                        pendingClosed = closed;
                        pendingSwitch = switchName;
                    }
                }
                else
                {
                    const size_t before = header.properties.size();
                    ParsePropertyLine(tokens, header, error);
                    if (header.properties.size() > before && !pendingSection.empty())
                    {
                        header.properties.back().section = pendingSection;
                        header.properties.back().sectionClosed = pendingClosed;
                        header.properties.back().sectionSwitch = pendingSwitch;
                        pendingSection.clear();
                        pendingSwitch.clear();
                    }
                }
            }
            if (!error.empty())
                errors.push_back("line " + std::to_string(lineNumber) + ": " + error);
        }
        if (!sawShader && errors.empty())
            errors.push_back("no [Shader] line: a shader file starts with // [Shader] name \"Name\" model Standard");
        // A Compute shader's lines (decision 0024): only on one, which has at least one kernel; names
        // used once (among its properties too); a kernel's `over` one of its resources.
        const bool computeLines = !header.computeTextures.empty() || !header.computeBuffers.empty() || !header.kernels.empty();
        if (sawShader && header.model != ShadingModel::Compute && computeLines)
            errors.push_back("[Texture], [Buffer] and [Kernel] lines are for a Compute shader (model Compute)");
        header.traces = header.model == ShadingModel::Compute
            && (text.find("TraceScene") != std::string_view::npos || text.find("#include") != std::string_view::npos);
        if (sawShader && header.model == ShadingModel::Compute && errors.empty())
        {
            if (header.kernels.empty())
                errors.push_back("a Compute shader needs a kernel: // [Kernel] Name over Resource");
            if (header.computeTextures.size() > kMaxComputeTextures || header.computeBuffers.size() > kMaxComputeBuffers
                || header.kernels.size() > kMaxComputeKernels)
                errors.push_back("a Compute shader has at most " + std::to_string(kMaxComputeTextures) + " textures, "
                    + std::to_string(kMaxComputeBuffers) + " buffers and " + std::to_string(kMaxComputeKernels) + " kernels");
            std::vector<std::string> names;
            for (const ShaderProperty& p : header.properties)
                names.push_back(p.name);
            auto once = [&](const std::string& name, const char* what) {
                if (std::find(names.begin(), names.end(), name) != names.end())
                    errors.push_back(std::string(what) + " \"" + name + "\": the name is used twice in this shader");
                names.push_back(name);
            };
            for (const ComputeTexture& t : header.computeTextures)
                once(t.name, "texture");
            for (const ComputeBuffer& b : header.computeBuffers)
                once(b.name, "buffer");
            for (const ComputeKernel& k : header.kernels)
            {
                once(k.name, "kernel");
                if (!k.over.empty() && k.over != "screen" && !header.FindComputeTexture(k.over) && !header.FindComputeBuffer(k.over))
                    errors.push_back("kernel " + k.name + ": `over " + k.over + "` names no [Texture] or [Buffer] of this shader");
            }
        }
        // A preset's names: its shader's own properties (numbers, colours, toggles), not engine-filled ones.
        for (const ShaderPreset& preset : header.presets)
            for (const auto& [name, value] : preset.values)
            {
                // (A Particles shader's preset may set its emitter's fields too: checked against the
                // component where it's used, Viewer::ShaderPresetsOf.)
                if (header.model == ShadingModel::Particles && name.rfind(kEmitterPresetPrefix, 0) == 0
                    && name.size() > std::string(kEmitterPresetPrefix).size())
                    continue;
                const ShaderProperty* property = header.Find(name);
                if (!property || property->engine || property->type == ShaderPropertyType::Texture)
                    errors.push_back("preset \"" + preset.label + "\": the shader has no number, colour or toggle property " + name);
            }
        // A section's switch: one of its toggle properties.
        for (const ShaderProperty& property : header.properties)
            if (!property.sectionSwitch.empty())
            {
                const ShaderProperty* toggle = header.Find(property.sectionSwitch);
                if (!toggle || toggle->type != ShaderPropertyType::Toggle)
                    errors.push_back("section \"" + property.section + "\": `switch " + property.sectionSwitch
                        + "` names no toggle property of the shader");
            }
        // `cutout from X`: X is one of its texture properties.
        if (!header.opacityTexture.empty() && errors.empty())
        {
            const ShaderProperty* texture = header.Find(header.opacityTexture);
            if (!texture || texture->type != ShaderPropertyType::Texture)
                errors.push_back("`cutout from " + header.opacityTexture + "`: the shader has no texture property called that");
            const ShaderProperty* map = header.opacityMap.empty() ? nullptr : header.Find(header.opacityMap);
            if (!header.opacityMap.empty() && (!map || map->type != ShaderPropertyType::Texture || !map->channel))
                errors.push_back("`or " + header.opacityMap + "`: the shader has no texture property called that with `channel`");
        }
        // A Clouds shader's block is half a block (the engine's block holds it, after its own values:
        // every pass reads it there; kCloudBlockWords): its properties must fit.
        if (header.model == ShadingModel::Clouds && errors.empty())
        {
            uint32_t words = 2;   // (the shader's number and a spare word, as every block starts)
            for (const ShaderProperty& property : header.properties)
                words += property.type == ShaderPropertyType::Color ? 3u : 1u;
            if (words > kCloudBlockWords)
                errors.push_back("a Clouds shader's properties take " + std::to_string(words) + " words; they must fit in "
                    + std::to_string(kCloudBlockWords) + " (a colour takes three, everything else one)");
        }
        // A Terrain shader's layers, after its own properties (engine-filled; kTerrainLayers).
        if (header.terrain && errors.empty())
        {
            for (const ShaderProperty& own : header.properties)
                if (own.name.rfind("Layer", 0) == 0)
                {
                    errors.push_back("\"" + own.name + "\": a terrain shader's own properties can't start with \"Layer\" (the engine's layer properties do)");
                    return false;
                }
            for (const char* name : { "LayerCount", "TerrainWidth", "TerrainLength" })
            {
                ShaderProperty p;
                p.name = name;
                p.label = name;
                p.engine = true;
                header.properties.push_back(p);
            }
            for (int layer = 0; layer < kTerrainLayers; ++layer)
                for (int f = 0; f < kTerrainLayerFieldCount; ++f)
                {
                    ShaderProperty p;
                    p.name = TerrainLayerProperty(layer, kTerrainLayerFields[f]);
                    p.label = "Layer " + std::to_string(layer) + " " + kTerrainLayerFields[f];
                    p.engine = true;
                    if (f < 5 || f == 8)
                    {
                        p.type = ShaderPropertyType::Texture;
                        p.srgb = f == 0;
                        p.fallback = f == 1 ? TextureFallback::FlatNormal : f == 4 ? TextureFallback::Black : TextureFallback::White;
                        p.channel = f == 2 || f == 3 || f == 8;   // (roughness, height, metallic)
                    }
                    else
                        p.defaults.x = f == 5 ? 4.f : 0.f;   // (Tiling: 4 m)
                    header.properties.push_back(std::move(p));
                }
        }
        return errors.empty();
    }

    const ComputeTexture* ShaderHeader::FindComputeTexture(std::string_view name) const
    {
        for (const ComputeTexture& t : computeTextures)
            if (t.name == name)
                return &t;
        return nullptr;
    }

    const ComputeBuffer* ShaderHeader::FindComputeBuffer(std::string_view name) const
    {
        for (const ComputeBuffer& b : computeBuffers)
            if (b.name == name)
                return &b;
        return nullptr;
    }

    void ShaderHeader::KernelGrid(const ComputeKernel& kernel, uint32_t screenWidth, uint32_t screenHeight, uint32_t grid[3]) const
    {
        grid[0] = kernel.sizeX;
        grid[1] = kernel.sizeY;
        grid[2] = 1;
        if (kernel.over == "screen")
        {
            grid[0] = screenWidth;
            grid[1] = screenHeight;
        }
        else if (const ComputeTexture* t = FindComputeTexture(kernel.over))
        {
            grid[0] = t->screen ? screenWidth : t->width;
            grid[1] = t->screen ? screenHeight : t->height;
        }
        else if (const ComputeBuffer* b = FindComputeBuffer(kernel.over))
        {
            grid[0] = b->count;
            grid[1] = 1;
        }
    }

    void ShaderHeader::KernelThreads(const ComputeKernel& kernel, uint32_t threads[3]) const
    {
        if (kernel.threads[0] != 0)
        {
            for (int i = 0; i < 3; ++i)
                threads[i] = kernel.threads[i];
            return;
        }
        // (A picture's grid: 8 by 8; a line's: 64.)
        const bool picture = kernel.over == "screen" || FindComputeTexture(kernel.over) || (kernel.over.empty() && kernel.sizeY > 1);
        threads[0] = picture ? 8 : 64;
        threads[1] = picture ? 8 : 1;
        threads[2] = 1;
    }

    const char* ComputeFormatName(ComputeFormat format)
    {
        switch (format)
        {
        case ComputeFormat::R32F: return "r32f";
        case ComputeFormat::RG32F: return "rg32f";
        case ComputeFormat::RGBA32F: return "rgba32f";
        case ComputeFormat::R16F: return "r16f";
        case ComputeFormat::RG16F: return "rg16f";
        case ComputeFormat::RGBA8: return "rgba8";
        case ComputeFormat::R32UI: return "r32ui";
        case ComputeFormat::RGBA16F:
        default: return "rgba16f";
        }
    }

    uint32_t ComputeFormatChannels(ComputeFormat format)
    {
        switch (format)
        {
        case ComputeFormat::R32F:
        case ComputeFormat::R16F:
        case ComputeFormat::R32UI: return 1;
        case ComputeFormat::RG32F:
        case ComputeFormat::RG16F: return 2;
        default: return 4;
        }
    }

    const char* ComputeElementName(ComputeElement element)
    {
        static const char* names[] = { "float", "float2", "float3", "float4", "uint", "uint2", "uint3", "uint4", "int", "int2", "int3", "int4" };
        return names[int(element)];
    }

    uint32_t ComputeElementBytes(ComputeElement element)
    {
        return 4u * (uint32_t(element) % 4u + 1u);
    }

    std::string TerrainLayerProperty(int layer, const char* field)
    {
        return "Layer" + std::to_string(layer) + field;
    }

    const char* ShadingModelName(ShadingModel model)
    {
        switch (model)
        {
        case ShadingModel::Translucent:
            return "Translucent";
        case ShadingModel::Cloth:
            return "Cloth";
        case ShadingModel::Hair:
            return "Hair";
        case ShadingModel::HairSimple:
            return "HairSimple";
        case ShadingModel::Skin:
            return "Skin";
        case ShadingModel::Transparent:
            return "Transparent";
        case ShadingModel::Sky:
            return "Sky";
        case ShadingModel::Clouds:
            return "Clouds";
        case ShadingModel::Particles:
            return "Particles";
        case ShadingModel::Decal:
            return "Decal";
        case ShadingModel::Post:
            return "Post";
        case ShadingModel::SurfaceEffect:
            return "SurfaceEffect";
        case ShadingModel::Compute:
            return "Compute";
        case ShadingModel::Volume:
            return "Volume";
        case ShadingModel::Standard:
        default:
            return "Standard";
        }
    }
}
