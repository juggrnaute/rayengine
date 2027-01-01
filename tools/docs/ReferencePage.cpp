// RayEngine - the reference page (see ReferencePage.h).
// Copyright (c) 2026 RayEngine contributors.

#include "ReferencePage.h"

#include "scene/ComponentReflection.h"
#include "scene/ValueComponents.h"

#include <md4c-html.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace ray
{
    namespace
    {
        std::string ReadFile(const std::filesystem::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            std::stringstream s;
            s << file.rdbuf();
            return s.str();
        }

        std::string Trim(const std::string& s)
        {
            const size_t a = s.find_first_not_of(" \t\r");
            if (a == std::string::npos)
                return {};
            const size_t b = s.find_last_not_of(" \t\r");
            return s.substr(a, b - a + 1);
        }

        bool StartsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

        std::string Escape(const std::string& text)
        {
            std::string out;
            for (char c : text)
                switch (c)
                {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                default: out += c;
                }
            return out;
        }

        std::string Markdown(const std::string& text)
        {
            std::string html;
            md_html(text.data(), MD_SIZE(text.size()),
                [](const MD_CHAR* chunk, MD_SIZE size, void* out) { static_cast<std::string*>(out)->append(chunk, size); }, &html,
                MD_DIALECT_GITHUB, 0);
            return html;
        }

        std::string StripTags(const std::string& html)
        {
            std::string out;
            bool inTag = false;
            for (char c : html)
            {
                if (c == '<')
                    inTag = true;
                else if (c == '>')
                    inTag = false;
                else if (!inTag)
                    out += c;
            }
            // (The few entities headings hold.)
            for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
                     { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" } })
                for (size_t at; (at = out.find(from)) != std::string::npos;)
                    out.replace(at, from.size(), to);
            return out;
        }

        // One part of the page: its anchor (the prefix of its headings' anchors) and title.
        struct Part
        {
            std::string id;
            std::string title;
            std::string html;
            std::vector<std::pair<std::string, std::string>> sections;   // (anchor, text): its h2s, for the contents
            // Those of `sections` listed under the one before them: a Recipes section's recipes, each
            // its own line in the contents so a recipe is one click away (2026-11-08).
            std::set<std::string> subsections;
        };

        // The Markdown guides the page holds, by file name: the part each becomes.
        const std::vector<std::pair<std::string, std::string>>& Guides()
        {
            static const std::vector<std::pair<std::string, std::string>> guides = {
                { "welcome.md", "welcome" },
                { "getting-started.md", "getting-started" },
                { "path-tracing.md", "path-tracing" },
                { "editor.md", "editor" },
                { "code.md", "code" },
                { "assets.md", "assets" },
                { "shaders.md", "shaders" },
                { "release-notes.md", "release-notes" },
            };
            return guides;
        }

        // Gives a part's headings anchors (prefixed with the part's, so two guides can each have a
        // "Physics"), and points its links at the page: "#physics" in code.md is "#code-physics",
        // "code.md#physics" from another guide too. Links to files the page doesn't hold become
        // plain text (they're the repository's).
        void Anchor(Part& part, std::set<std::string>& anchors, std::vector<std::pair<std::string, std::string>>& links)
        {
            std::string& html = part.html;
            std::string out;
            size_t at = 0;
            std::map<std::string, int> seen;
            std::string section;   // the h2 it's under
            while (true)
            {
                const size_t open = html.find('<', at);
                if (open == std::string::npos)
                {
                    out += html.substr(at);
                    break;
                }
                out += html.substr(at, open - at);
                const size_t close = html.find('>', open);
                if (close == std::string::npos)
                {
                    out += html.substr(open);
                    break;
                }
                const std::string tag = html.substr(open, close - open + 1);
                // A heading: <h1> to <h4>.
                if (tag.size() == 4 && tag[1] == 'h' && tag[2] >= '1' && tag[2] <= '4')
                {
                    const std::string end = "</h" + std::string(1, tag[2]) + ">";
                    const size_t stop = html.find(end, close);
                    const std::string inner = html.substr(close + 1, stop - close - 1);
                    std::string anchor = HeadingAnchor(StripTags(inner));
                    if (const int n = seen[anchor]++; n > 0)
                        anchor += "-" + std::to_string(n);   // (as GitHub numbers repeats)
                    const std::string id = tag[2] == '1' ? part.id : part.id + "-" + anchor;
                    anchors.insert(id);
                    if (tag[2] == '2')
                    {
                        section = StripTags(inner);
                        part.sections.emplace_back(id, section);
                    }
                    else if (tag[2] == '3' && section == "Recipes")
                    {
                        part.sections.emplace_back(id, StripTags(inner));
                        part.subsections.insert(id);
                    }
                    out += "<h" + std::string(1, tag[2]) + " id=\"" + id + "\">" + inner + end;
                    at = stop + end.size();
                    continue;
                }
                // A link.
                if (StartsWith(tag, "<a href=\""))
                {
                    const size_t quote = tag.find('"', 9);
                    const std::string href = tag.substr(9, quote - 9);
                    std::string target;
                    if (StartsWith(href, "#"))
                        target = part.id + "-" + href.substr(1);
                    else if (href.find("://") == std::string::npos && !StartsWith(href, "mailto:"))
                    {
                        // A guide: "code.md", "docs/code.md#physics", "../code.md".
                        const size_t hash = href.find('#');
                        const std::string file = std::filesystem::path(href.substr(0, hash)).filename().string();
                        const auto guide = std::find_if(Guides().begin(), Guides().end(), [&](const auto& g) { return g.first == file; });
                        if (guide == Guides().end())
                        {
                            // (Not on the page: the link's text alone.)
                            const size_t endA = html.find("</a>", close);
                            out += html.substr(close + 1, endA - close - 1);
                            at = endA + 4;
                            continue;
                        }
                        target = hash == std::string::npos ? guide->second : guide->second + "-" + href.substr(hash + 1);
                    }
                    if (!target.empty())
                    {
                        links.emplace_back(part.id, target);
                        out += "<a href=\"#" + target + "\"" + tag.substr(quote + 1);
                        at = close + 1;
                        continue;
                    }
                }
                out += tag;
                at = close + 1;
            }
            html = std::move(out);
        }

        // ---- The public headers ---------------------------------------------------------------

        struct ApiEntry
        {
            std::string scope;          // "ray", "ray::Physics", "ray::Object"
            std::string comment;        // Markdown
            std::string code;           // the declaration (bodies left out)
            bool isType = false;
        };

        int Count(const std::string& s, char c) { return int(std::count(s.begin(), s.end(), c)); }

        // A declaration without its body: "inline float Scroll() { ... }" is "inline float Scroll();".
        std::string Signature(std::string text)
        {
            const size_t brace = text.find('{');
            if (brace != std::string::npos && !StartsWith(text, "enum") && !StartsWith(text, "struct") && !StartsWith(text, "class"))
            {
                // (A default argument's braces, "= {}", stay.)
                std::string head = text.substr(0, brace);
                const bool defaultBraces = Trim(head).back() == '=' || Trim(head).back() == ',' || Trim(head).back() == '(';
                if (!defaultBraces)
                {
                    // (A constructor's member list, ") : m_id(id)", is its workings too.)
                    if (const size_t init = head.find(") :"); init != std::string::npos)
                        head = head.substr(0, init + 1);
                    return Trim(head) + ";";
                }
            }
            // (A body on the next line: the declaration as it is, ended.)
            const std::string trimmed = Trim(text);
            if (brace == std::string::npos && !trimmed.empty() && trimmed.back() == ')' )
                return trimmed + ";";
            if (brace == std::string::npos && trimmed.size() > 6 && trimmed.compare(trimmed.size() - 6, 6, " const") == 0)
                return trimmed + ";";
            return text;
        }

        // The documented declarations of a header, in order, with the comment above each (the walk
        // the test "every public declaration says what it does" makes).
        std::vector<ApiEntry> ReadHeader(const std::string& text, std::string& intro)
        {
            std::vector<ApiEntry> entries;
            std::istringstream in(text);
            std::string raw;
            std::vector<std::string> comment;
            bool introDone = false;
            std::vector<std::pair<std::string, int>> scopes;   // (name, depth it opened at)
            int depth = 0;
            int skipUntil = -1;
            std::vector<int> privateAt;
            bool continuation = false;
            ApiEntry* open = nullptr;   // an enum or a multi-line declaration still being read
            std::string scopeName;
            auto scope = [&] {
                std::string s;
                for (const auto& [name, at] : scopes)
                    s += (s.empty() ? "" : "::") + name;
                return s;
            };
            while (std::getline(in, raw))
            {
                const std::string line = Trim(raw);
                if (!introDone)
                {
                    if (StartsWith(line, "//"))
                    {
                        std::string c = raw.size() > 3 && StartsWith(raw, "// ") ? raw.substr(3) : (raw == "//" ? "" : raw.substr(2));
                        if (StartsWith(c, "RayEngine - "))
                        {
                            c = c.substr(13);
                            if (!c.empty())
                                c[0] = char(std::toupper(static_cast<unsigned char>(c[0])));
                        }
                        if (StartsWith(c, "Copyright"))
                            continue;
                        intro += c + "\n";
                        continue;
                    }
                    introDone = true;
                }
                std::string braces = line;
                for (size_t at; (at = braces.find("{}")) != std::string::npos;)
                    braces.erase(at, 2);
                const int opens = Count(braces, '{'), closes = Count(braces, '}');
                auto advance = [&] {
                    depth += opens - closes;
                    if (skipUntil >= 0 && closes > 0 && depth <= skipUntil)
                    {
                        skipUntil = -1;
                        if (open)
                        {
                            open->code += "\n" + raw.substr(std::min(raw.size(), raw.find_first_not_of(' ')));
                            open = nullptr;
                        }
                    }
                    while (!privateAt.empty() && depth < privateAt.back())
                        privateAt.pop_back();
                    while (!scopes.empty() && depth <= scopes.back().second)
                        scopes.pop_back();
                };
                if (line.empty())
                {
                    comment.clear();
                    continue;
                }
                if (StartsWith(line, "//"))
                {
                    if (open && skipUntil >= 0)
                    {
                        open->code += "\n" + raw;
                        continue;
                    }
                    comment.push_back(line.size() > 3 ? line.substr(3) : std::string());
                    continue;
                }
                const bool inSkipped = skipUntil >= 0 || !privateAt.empty();
                if (inSkipped || continuation)
                {
                    if (open)
                        open->code += "\n" + raw;
                    continuation = !inSkipped && (line.back() == ',' || line.back() == '(' || line.back() == '\\');
                    if (open && !continuation && skipUntil < 0)
                    {
                        open->code = Signature(open->code);
                        open = nullptr;
                    }
                    advance();
                    comment.clear();
                    continue;
                }
                if (StartsWith(line, "#") && !StartsWith(line, "#define RAY_COMPONENT") && !StartsWith(line, "#define RAY_SYSTEM"))
                {
                    continuation = line.back() == '\\';
                    comment.clear();
                    continue;
                }
                if (line == "{" || line == "}" || line == "};" || StartsWith(line, "namespace ") || line == "public:")
                {
                    const int at = depth;
                    advance();
                    if (StartsWith(line, "namespace "))
                    {
                        const std::string name = Trim(line.substr(10, line.find('{') == std::string::npos ? std::string::npos : line.find('{') - 10));
                        if (name.find("detail") != std::string::npos)
                            skipUntil = at;
                        else
                        {
                            std::istringstream parts(name);
                            for (std::string piece; std::getline(parts, piece, ':');)
                                if (!piece.empty())
                                    scopes.emplace_back(piece, at);
                        }
                    }
                    comment.clear();
                    continue;
                }
                if (line == "private:" || line == "protected:")
                {
                    privateAt.push_back(depth);
                    continue;
                }
                const bool isType = StartsWith(line, "struct ") || StartsWith(line, "class ");
                const bool isEnum = StartsWith(line, "enum ");
                const int before = depth;
                continuation = line.back() == ',' || line.back() == '(' || line.back() == '\\';
                ApiEntry entry;
                entry.scope = scope();
                entry.isType = isType;
                for (const std::string& c : comment)
                    entry.comment += c + "\n";
                const size_t trailing = line.find("//");
                if (trailing != std::string::npos && entry.comment.empty())
                    entry.comment = Trim(line.substr(trailing + 2)) + "\n";
                entry.code = trailing != std::string::npos ? Trim(line.substr(0, trailing)) : line;
                comment.clear();
                entries.push_back(entry);
                advance();
                if (isType)
                {
                    std::string name = line.substr(line.find(' ') + 1);
                    name = name.substr(0, name.find_first_of(" :{;"));
                    if (depth > before)
                        scopes.emplace_back(name, before);
                    else
                        scopeName = name;   // ("{" on the next line)
                    continue;
                }
                if (depth > before || (!isEnum && opens == 0 && line.back() != ';' && !continuation))
                {
                    skipUntil = before;
                    if (isEnum)
                        open = &entries.back();
                    else
                        entries.back().code = Signature(entries.back().code);
                }
                else if (isEnum && opens == 0)
                {
                    skipUntil = before;
                    open = &entries.back();
                }
                else if (continuation)
                    open = &entries.back();
                else
                    entries.back().code = Signature(entries.back().code);
            }
            return entries;
        }

        Part ApiPart(const std::filesystem::path& source)
        {
            Part part;
            part.id = "api";
            part.title = "Code API";
            std::string html = "<h1 id=\"api\">Code API</h1>\n" + Markdown(
                "Everything a project's code can use, header by header, as the headers in `include/rayengine/` say it "
                "(they're this page's source: each declaration's comment is its description). Include them all with "
                "`#include <rayengine/RayEngine.h>`; everything is in the namespace `ray`. How to use them: "
                "[Writing a project's code](code.md).\n");
            // The headers in the order RayEngine.h includes them.
            std::vector<std::string> headers;
            std::istringstream all(ReadFile(source / "include" / "rayengine" / "RayEngine.h"));
            for (std::string line; std::getline(all, line);)
                if (StartsWith(Trim(line), "#include \"rayengine/"))
                {
                    const size_t a = line.find('/') + 1, b = line.find('"', a);
                    headers.push_back(line.substr(a, b - a));
                }
            for (const std::string& header : headers)
            {
                std::string intro;
                const std::vector<ApiEntry> entries = ReadHeader(ReadFile(source / "include" / "rayengine" / header), intro);
                const std::string anchor = "api-" + HeadingAnchor(header);
                part.sections.emplace_back(anchor, header);
                html += "<h2 id=\"" + anchor + "\"><code>" + Escape(header) + "</code></h2>\n" + Markdown(intro);
                std::string lastScope;
                for (const ApiEntry& entry : entries)
                {
                    if (entry.isType)
                    {
                        std::string name = entry.code.substr(entry.code.find(' ') + 1);
                        name = name.substr(0, name.find_first_of(" :{;"));
                        const std::string qualified = entry.scope + "::" + name;
                        html += "<h3 id=\"api-" + HeadingAnchor(qualified) + "\"><code>" + Escape(qualified) + "</code></h3>\n";
                        html += Markdown(entry.comment);
                        lastScope = qualified;
                        continue;
                    }
                    if (entry.scope != lastScope && entry.scope != "ray")
                    {
                        html += "<h3 id=\"api-" + HeadingAnchor(entry.scope) + "\"><code>" + Escape(entry.scope) + "</code></h3>\n";
                        lastScope = entry.scope;
                    }
                    html += "<div class=\"decl\"><pre><code>" + Escape(entry.code) + "</code></pre>" + Markdown(entry.comment) + "</div>\n";
                }
            }
            part.html = html;
            return part;
        }

        // ---- The shader functions ---------------------------------------------------------------

        // The files a surface shader can call into (surface/SurfaceShaders.hlsli includes them all), in
        // the order the page lists them, each with what it's for.
        struct ShaderFile
        {
            const char* path;           // under shaders/
            const char* description;    // Markdown
        };
        const std::vector<ShaderFile>& ShaderFiles()
        {
            static const std::vector<ShaderFile> files = {
                { "SceneAccess.hlsli", "Reading a material's textures: plain, with a strength for normal maps, at a "
                                       "footprint's level of detail, and parallax." },
                { "surface/Surface.hlsli", "What every surface shader has: whether a texture is set, and moving a deforming "
                                           "shader's vertices in the world." },
                { "surface/SurfaceProperties.hlsli", "The engine's values every shader can read: the time." },
                { "surface/Noise.hlsli", "Noise for patterns (clouds, breakup)." },
                { "surface/CloudNoise.hlsli", "The clouds' baked noise: 3D textures for volumetric Clouds shaders." },
                { "surface/CloudLayers.hlsli", "The library's cloud layers, shared by Clouds and Clouds Simple: a shader fills a "
                                               "layer's settings and runs them, as a volume or flat." },
                { "surface/Wind.hlsli", "The scene's Wind, for grass and trees: swaying, bending, fluttering." },
                { "surface/Waves.hlsli", "Hand-set waves and foam patterns (Water Simple's, and the Water shader's foam pattern)." },
                { "surface/Terrain.hlsli", "A Terrain's layers, blended as its rules paint them." },
                { "surface/Ocean.hlsli", "The simulated sea (`simulated` shaders, such as Water): how the water moves and "
                                         "faces, its foam, the surf, and the Ocean's rings of tiles. The engine simulates "
                                         "these; these functions read the results where a shader needs them." },
                { "water/Foam.h", "How the simulated sea's foam covers the water." },
            };
            return files;
        }

        struct ShaderFunction
        {
            std::string name;
            std::string signature;      // as declared, the body left out
            std::string comment;        // Markdown
        };

        // The functions a shader file defines at its top level, each with the comment above it.
        std::vector<ShaderFunction> ReadShaderFunctions(const std::string& text)
        {
            std::vector<ShaderFunction> functions;
            std::istringstream in(text);
            std::vector<std::string> lines;
            for (std::string line; std::getline(in, line);)
                lines.push_back(line);
            for (size_t i = 0; i < lines.size(); ++i)
            {
                const std::string& raw = lines[i];
                if (raw.empty() || raw[0] == ' ' || raw[0] == '\t' || raw[0] == '#' || StartsWith(raw, "//") || raw.find('(') == std::string::npos
                    || raw.find('=') < raw.find('(') || StartsWith(raw, "struct ") || StartsWith(raw, "static "))
                    continue;
                // "[MACRO_INLINE] type Name(": the name before the first bracket, the type before it.
                std::string head = Trim(raw.substr(0, raw.find('(')));
                for (const char* prefix : { "SHORE_INLINE ", "FOAM_INLINE ", "SWASH_INLINE ", "SPRAY_INLINE ", "inline " })
                    if (StartsWith(head, prefix))
                        head = Trim(head.substr(std::strlen(prefix)));
                const size_t space = head.find_last_of(' ');
                if (space == std::string::npos)
                    continue;
                ShaderFunction function;
                function.name = head.substr(space + 1);
                // The declaration, to its closing bracket (it may run over lines).
                std::string signature;
                int depth = 0;
                for (size_t j = i; j < lines.size(); ++j)
                {
                    std::string line = j == i ? raw : Trim(lines[j]);
                    for (const char* prefix : { "SHORE_INLINE ", "FOAM_INLINE ", "SWASH_INLINE ", "SPRAY_INLINE " })
                        if (StartsWith(line, prefix))
                            line = line.substr(std::strlen(prefix));
                    size_t end = std::string::npos;
                    for (size_t k = 0; k < line.size(); ++k)
                    {
                        if (line[k] == '(')
                            ++depth;
                        else if (line[k] == ')' && --depth == 0)
                        {
                            end = k;
                            break;
                        }
                    }
                    signature += (signature.empty() ? "" : "\n    ") + (end == std::string::npos ? line : line.substr(0, end + 1));
                    if (end != std::string::npos)
                        break;
                }
                // (Macros spelling a parameter's direction, as the shaders see them.)
                for (const auto& [macro, hlsl] : { std::pair<const char*, const char*>{ "SHORE_OUT(", "out " },
                                                   { "SHORE_INOUT(", "inout " }, { "FOAM_OUT(", "out " } })
                    for (size_t at; (at = signature.find(macro)) != std::string::npos;)
                    {
                        const size_t close = signature.find(')', at);
                        signature = signature.substr(0, at) + hlsl + signature.substr(at + std::strlen(macro), close - at - std::strlen(macro))
                            + signature.substr(close + 1);
                    }
                function.signature = signature + ";";
                // The comment right above it.
                std::vector<std::string> comment;
                for (size_t j = i; j-- > 0;)
                {
                    const std::string line = Trim(lines[j]);
                    if (!StartsWith(line, "//"))
                        break;
                    comment.insert(comment.begin(), line.size() > 3 ? line.substr(3) : std::string());
                }
                for (const std::string& c : comment)
                    function.comment += c + "\n";
                functions.push_back(function);
            }
            return functions;
        }

        // Every name followed by a bracket in `text` (a call: `Name(`), with `//` comments left out
        // when `code`.
        void Calls(const std::string& text, bool code, std::set<std::string>& calls)
        {
                std::istringstream in(text);
                for (std::string line; std::getline(in, line);)
                {
                    if (code)
                        line = line.substr(0, line.find("//"));
                    for (size_t i = 0; i < line.size(); ++i)
                    {
                        if (!(std::isalpha(static_cast<unsigned char>(line[i])) || line[i] == '_')
                            || (i > 0 && (std::isalnum(static_cast<unsigned char>(line[i - 1])) || line[i - 1] == '_')))
                            continue;
                        size_t j = i;
                        while (j < line.size() && (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_'))
                            ++j;
                        size_t k = j;
                        while (k < line.size() && line[k] == ' ')
                            ++k;
                        if (k < line.size() && line[k] == '(' && (code || k == j))
                            calls.insert(line.substr(i, j - i));
                        i = j;
                    }
                }
        }

        // Every name a library shader calls.
        std::set<std::string> LibraryCalls(const std::filesystem::path& source)
        {
            std::set<std::string> calls;
            for (const auto& entry : std::filesystem::directory_iterator(source / "shaders" / "library"))
                if (entry.path().extension() == ".hlsl")
                    Calls(ReadFile(entry.path()), true, calls);
            return calls;
        }

        // The functions the engine's library shaders call, file by file, so a shader of your own can
        // call them too: each with the comment above it in its file (they're this part's source).
        Part ShaderFunctionPart(const std::filesystem::path& source, std::vector<std::string>& problems)
        {
            Part part;
            part.id = "shader-functions";
            part.title = "Shader functions";
            std::string html = "<h1 id=\"shader-functions\">Shader functions</h1>\n" + Markdown(
                "The engine's functions a surface shader can call, file by file: every one the shaders in the engine's "
                "library call (so a copy of any of them, or a shader of your own, can do what they do), and every one "
                "the shaders guide names. Each one's "
                "description is the comment above it in its file under `shaders/` (this list is made from them). How to "
                "write a shader: [Shaders](shaders.md).\n");
            const std::set<std::string> calls = LibraryCalls(source);
            std::set<std::string> wanted = calls;
            Calls(ReadFile(source / "docs" / "shaders.md"), false, wanted);   // (the guide's `Name(`s too)
            std::set<std::string> listed;
            for (const ShaderFile& file : ShaderFiles())
            {
                std::vector<ShaderFunction> functions;
                for (ShaderFunction& function : ReadShaderFunctions(ReadFile(source / "shaders" / file.path)))
                    if (wanted.count(function.name))
                        functions.push_back(std::move(function));
                if (functions.empty())
                    continue;
                const std::string anchor = "shader-functions-" + HeadingAnchor(file.path);
                part.sections.emplace_back(anchor, file.path);
                html += "<h2 id=\"" + anchor + "\"><code>" + Escape(file.path) + "</code></h2>\n" + Markdown(file.description);
                for (const ShaderFunction& function : functions)
                {
                    if (Trim(function.comment).empty())
                        problems.push_back("the shader function " + function.name + " (shaders/" + file.path + ") has no comment saying what it does");
                    html += "<div class=\"decl\"><pre><code>" + Escape(function.signature) + "</code></pre>" + Markdown(function.comment) + "</div>\n";
                    listed.insert(function.name);
                }
            }
            // A function a library shader calls that the list's files don't define: another file to list.
            std::set<std::string> defined;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(source / "shaders"))
            {
                const std::string ext = entry.path().extension().string();
                if (ext != ".hlsli" && ext != ".h")
                    continue;
                const std::string name = entry.path().filename().string();
                if (name.find("generated") != std::string::npos)
                    continue;
                for (const ShaderFunction& function : ReadShaderFunctions(ReadFile(entry.path())))
                    defined.insert(function.name);
            }
            for (const std::string& call : calls)
                if (defined.count(call) && !listed.count(call))
                    problems.push_back("the library shaders call " + call + ", which none of the shader files the reference lists "
                                       "defines (add its file to ShaderFiles in tools/docs/ReferencePage.cpp)");
            part.html = html;
            return part;
        }

        // ---- The components --------------------------------------------------------------------

        // What each engine component is for (the fields' own descriptions are their tooltips).
        const std::map<std::string, std::string>& ComponentDescriptions()
        {
            static const std::map<std::string, std::string> descriptions = {
                { "StaticMesh", "The mesh an object draws: a mesh asset (an imported model). With **Materials**, it's what you see." },
                { "MaterialSlots", "The materials on a Static Mesh's slots, by slot name: none set, the mesh's own." },
                { "HeightFog", "Fog in the air, thicker low down: it scatters the sun's and the lights' light. Its **Shader** "
                               "gives it a shape (Patchy Mist, or your own). One per scene (the first that's on is used)." },
                { "DirectionalLight", "The sun: light from one direction, everywhere, as its object faces." },
                { "PointLight", "A light shining every way from a point: a lamp, a torch." },
                { "SpotLight", "A light shining in a cone along its object's forward." },
                { "Sky", "The sky around the scene and the light it gives: a procedural atmosphere following the sun, or a "
                         "sky shader of your own." },
                { "Clouds", "A layer of clouds high over the scene, drifting with their wind: they light the scene as part "
                            "of the sky and cast moving shadows. One per scene (the first that's on is used)." },
                { "Exposure", "How bright the picture is, as a camera's exposure." },
                { "ToneMapping", "How the scene's light becomes the screen's colours." },
                { "Bloom", "A glow around very bright things." },
                { "SoundSource", "A sound played by an object: from its place (louder near, panned), or the same everywhere "
                                 "(music); looped, faded, played on start or from code." },
                { "SoundListener", "The ears, on this object instead of at the camera (a third-person character)." },
                { "SurfaceEffect", "One look on every surface at once: rain wetting the scene and filling puddles, snow settling (Weather, "
                                   "the engine's own), or a shader of the project's with `model SurfaceEffect`. It runs after each "
                                   "surface's own shader, on everything but water, glass and materials that ignore it." },
                { "PostShader", "A full-screen effect of your own: a shader with `model Post`, run on every pixel of the finished "
                                "picture, with its settings. The engine has none of its own (the shader guide has samples)." },
                { "ComputePass", "GPU work of your own: a shader with `model Compute`, its kernels run every frame before anything is "
                                 "drawn, on textures and buffers the engine keeps for it; every shader reads its textures with "
                                 "ComputeTexture(Name). The shader guide's \"Compute shaders\" has a recipe (ripples on a pool)." },
                { "WhiteBalance", "Warmer or cooler, greener or more magenta: the light's colour evened out or pushed." },
                { "ColourAdjustments", "Contrast, a colour filter, hue shift and saturation." },
                { "ChannelMixer", "How much of the light's red, green and blue makes each colour shown." },
                { "LiftGammaGain", "Tints and brightness for the darks, the middle and the brights." },
                { "ShadowsMidtonesHighlights", "Tints and brightness for the dark, middle and bright parts of the picture." },
                { "SplitToning", "The darks and the brights leaning towards two colours." },
                { "ColourLookup", "A colour table from an image editor or grading program (a .cube file)." },
                { "Vignette", "The edges and corners darkened, as through a real lens." },
                { "ChromaticAberration", "Colour fringes towards the edges of the screen." },
                { "FilmGrain", "Fine noise over the picture, new every frame, as film's." },
                { "LensDistortion", "Straight lines bowing outward or inward towards the edges." },
                { "DepthOfField", "What's nearer or further than the focus blurred, as a camera lens does." },
                { "AspectRatio", "The picture's shape: black bars for a picture wider or narrower than the screen." },
                { "HeatHaze", "The far scene shimmering, as air over hot ground bends light." },
                { "LensFlare", "The sun's flare: the lens's iris shapes along a line through the screen, a haze and rays, faded as the sun is covered." },
                { "Wind", "The wind that sways grass and trees (their shaders read it)." },
                { "Water", "Water: a patch of a set size, or an ocean to the horizon." },
                { "ParticleEmitter", "Gives off particles (sparks, flames, embers): how many and how they move here, how "
                                     "they look in its Shader's settings. Neither simulated nor drawn beyond Max Distance." },
                { "Terrain", "Ground you sculpt and paint, with grass and trees grown by rules. Solid while playing (its "
                             "trees too, where their prefab has a Collider)." },
                { "Decal", "A box that puts its material on the surfaces inside it: dirt, grime, a stain, a painted mark. "
                           "It projects along the way the object faces." },
                { "CameraPath", "A path for the camera, for filming the scene: its children with a Camera Key are the places it goes through. "
                                "View > Camera Path plays and records it. Nothing in a game reads it." },
                { "CameraKey", "One place on a Camera Path: where the object is and faces, at a time. " },
                { "Volume", "A box of mist, smoke or glow, filled by a Volume shader and lit and shadowed like the rest of the scene. "
                            "The object's Position, Rotation and Scale are the box's." },
                { "Saved", "What a save keeps of its object besides its components' RAY_SAVED fields (which are kept on "
                           "every object, with or without this): where it stands, and whether leaving its scene and coming "
                           "back finds it as it was left. docs/code.md, Saving and loading." },
                { "MaterialPreview", "Marks an object that's there to show its material (a sphere in a material library, or in "
                                     "an import's preview): selected, the Inspector shows that material itself (its shader, "
                                     "textures and settings) above the object's components, to change it there. It has no "
                                     "settings; the object's Materials say which material." },
                { "Collider", "The shape an object collides with while playing. Alone, it's fixed in place; with a "
                              "Rigidbody, it moves." },
                { "Rigidbody", "Makes an object with a Collider move under physics while playing: it falls, gets pushed and "
                               "bounces, or (Moved By Code) goes where its code puts it and pushes things." },
                { "Character", "A capsule that walks, for a player or anything moved by code (`ray::Character::Move`): it "
                               "keeps to the ground, climbs steps and slopes, slides along walls and pushes Rigidbodies. Not "
                               "a Rigidbody, and it needs no Collider." },
                { "NavAgent", "Walks its object to a place the project's code names (`ray::NavAgent::SetDestination`), finding "
                              "the way round walls and up stairs and steering round other agents. Needs navigation on (View > "
                              "Navigation > Use Navigation); beside a Character it moves that." },
                { "Camera", "What the game looks through while playing: the switched-on one, along its object's forward "
                            "(+Z). Without one, play keeps the editor's view." },
                { "Animator", "Plays an animation clip on the skinned meshes of its object and everything under it, their "
                              "bones matched to the clip's by name. Mode Play Clip plays it (while editing too with Animate in "
                              "Editor); Hold Pose holds it at Moment, in the editor and in Play. While playing, game code changes "
                              "what plays (`ray::Animator`). A Static Mesh that isn't Animated is bent into the held pose once "
                              "and shared." },
                { "BlendShapes", "Moves a face: the blend shapes its mesh was made with (a smile, a closed eye, an open jaw), each by a "
                                 "weight, in the editor, or in Play from the game's code (`ray::BlendShapes`). What an Animator's clip does to "
                                 "the face is added to it. Its Static Mesh has to be Animated." },
                { "Socket", "Holds its object on a bone of the character it hangs under: the object follows the bone, its "
                            "Transform the offset (the grip), and whatever is under it follows too." },
                { "Screen", "The root of a game's UI (the HUD, a menu): everything under it with a **Rect** is laid out over the "
                            "whole screen, 1080 points tall, and drawn over the finished picture. Higher **Order** draws on top; "
                            "switch it off to hide all of it." },
                { "UiRect", "A UI element's size and place: per axis Fixed, Fit (its contents) or Fill (the room left); pinned "
                            "to its parent's start, centre or end, or stretched; and how it stacks its own children (a row or a "
                            "column, with a gap, padding, alignment and wrapping)." },
                { "Panel", "A rectangle drawn at its object's **Rect**: a colour, rounded corners, a border, a soft shadow." },
                { "UiImage", "A picture drawn at its object's **Rect**, tinted, at its own shape or stretched." },
                { "Label", "Text drawn at its object's **Rect**: a font, a size, a colour, how it lines up and wraps, an outline "
                           "and a shadow. Code sets what it says." },
                { "Button", "A control to click: lighter when hovered, darker and a little smaller while pressed. Code reads "
                            "when it was clicked." },
                { "Toggle", "A tick box: on or off, flipped by a click. Code reads when the player changed it." },
                { "Slider", "A value picked by dragging a handle along a track, between a least and a most. Code reads when "
                            "the player moved it." },
                { "ProgressBar", "A bar filled by how much its **Value** is, 0 to 1 (health, loading). Code sets it." },
                { "TextField", "A line of text the player types (a name, a search, a number), shown in the font of the **Text** on "
                               "the same object. Code reads what it holds and when Enter was pressed." },
                { "ScrollView", "A box whose contents scroll: its children are its contents, and what is outside its **Rect** "
                                "isn't drawn. The wheel, its bar's handle, the right stick and Page Up and Down scroll it; focus "
                                "moving to a control out of sight brings it into view." },
                { "UiList", "A long list, on a **Scroll View**: while playing, only the rows in view exist (instances of its "
                            "**Row Prefab**), reused as it scrolls. Code sets its **Count** and fills each row from its "
                            "**List Row**." },
                { "UiFollow", "Keeps a UI element over a place in the world (a name or a health bar over a character, a marker): "
                              "each frame it is moved to where its object, or its **Position**, shows in the picture." },
                { "GameCredits", "On a **Text**: the game's credits fill it, the same as the `Credits.txt` every build writes "
                                 "(the sources of the assets the game uses, NVIDIA's credit, the software the engine is built on). "
                                 "Put the Text in a **Scroll View** to scroll them. File > Build Settings, Credits, chooses every "
                                 "asset license or only those asking for attribution." },
                { "ListRow", "On each row a **List** makes: which item the row shows now. The List sets it; code reads it." },
            };
            return descriptions;
        }

        std::string KindName(const ValueField& field)
        {
            switch (field.kind)
            {
            case ValueKind::Number: return "number";
            case ValueKind::Colour: return "colour";
            case ValueKind::Toggle: return "on or off";
            case ValueKind::Whole: return "whole number";
            case ValueKind::Choice:
            {
                std::string names = field.choices;
                for (size_t at; (at = names.find('|')) != std::string::npos;)
                    names.replace(at, 1, ", ");
                return "one of: " + names;
            }
            case ValueKind::Material: return "material";
            case ValueKind::Shader: return std::string("shader (") + field.choices + ")";
            case ValueKind::Text: return "text";
            case ValueKind::Id: return "the engine's";
            case ValueKind::Texture: return "texture";
            case ValueKind::Heightmap: return "heightmap image";
            case ValueKind::List: return std::string("list of ") + (field.entryLabel[0] ? field.entryLabel : "entries");
            case ValueKind::Prefab: return "prefab";
            case ValueKind::LayerRef: return "a layer of the list";
            case ValueKind::Vector: return "three numbers";
            case ValueKind::Mesh: return "mesh";
            case ValueKind::Scene: return "scene";
            case ValueKind::Sound: return "sound";
            case ValueKind::Lookup: return "colour lookup";
            case ValueKind::Clip: return "animation clip";
            case ValueKind::Bone: return "bone name";
            }
            return "";
        }

        // A field's unit, from its format ("%.2f m": "m").
        std::string Unit(const ValueField& field)
        {
            const std::string format = field.format ? field.format : "";
            const size_t space = format.find(' ');
            return space == std::string::npos ? std::string() : format.substr(space + 1);
        }

        std::string ShowNumber(float value)
        {
            std::ostringstream s;
            s << value;
            return s.str();
        }

        std::string DefaultText(const ValueField& field)
        {
            const Json::Value value = DefaultValue(field);
            const std::string unit = Unit(field);
            if (value.isBool())
                return value.asBool() ? "on" : "off";
            if (value.isNumeric())
                return ShowNumber(value.asFloat()) + (unit.empty() ? "" : " " + unit);
            if (value.isArray() && value.size() == 3)
                return "(" + ShowNumber(value[0].asFloat()) + ", " + ShowNumber(value[1].asFloat()) + ", " + ShowNumber(value[2].asFloat()) + ")";
            if (value.isArray())
                return value.empty() ? "empty" : std::to_string(value.size()) + " entries";
            if (value.isString())
                return value.asString().empty() ? "none" : value.asString();
            return "";
        }

        std::string FieldRows(const std::vector<ValueField>& fields)
        {
            std::string html = "<table><thead><tr><th>Field</th><th>In files</th><th>What</th><th>Default</th><th>Range</th>"
                               "<th>Does</th></tr></thead><tbody>\n";
            std::string lists;
            for (const ValueField& field : fields)
            {
                if (field.kind == ValueKind::Id)
                    continue;
                std::string range;
                if ((field.kind == ValueKind::Number || field.kind == ValueKind::Whole) && field.max > field.min)
                    range = ShowNumber(field.min) + " to " + ShowNumber(field.max) + (Unit(field).empty() ? "" : " " + Unit(field));
                std::string does = Escape(field.tooltip ? field.tooltip : "");
                if (field.shownWhen && field.shownWhen[0])
                    does += " <em>(Shown when " + Escape(field.shownWhen) + ".)</em>";
                html += "<tr><td>" + Escape(field.label) + "</td><td><code>" + Escape(field.name) + "</code></td><td>" + Escape(KindName(field))
                    + "</td><td>" + Escape(DefaultText(field)) + "</td><td>" + Escape(range) + "</td><td>" + does + "</td></tr>\n";
                if (field.kind == ValueKind::List && field.entries)
                    lists += "<p>Each entry of <strong>" + Escape(field.label) + "</strong> (" + Escape(field.entryLabel) + "):</p>\n"
                        + FieldRows(*field.entries);
            }
            return html + "</tbody></table>\n" + lists;
        }

        Part ComponentPart(std::vector<std::string>& problems)
        {
            Part part;
            part.id = "components";
            part.title = "Components";
            std::string html = "<h1 id=\"components\">Components</h1>\n" + Markdown(
                "Every component the engine has (Inspector: **Add Component**), with its fields: the name the Inspector "
                "shows, the name in scene and prefab files, what kind of value it holds, its default and range, and what "
                "it does (the field's tooltip). A project's own components (`RAY_COMPONENT`) are added to the same list; "
                "see [Writing a project's code](#code). Every object also has a **Transform**: Position (metres), "
                "Rotation (degrees) and Scale, relative to its parent.\n");
            const auto& descriptions = ComponentDescriptions();
            for (const auto& [type, label] : AddableComponents())
            {
                const ValueType* value = FindValueType(type);
                if (value && value->fromProjectCode)
                    continue;
                const std::string anchor = "components-" + HeadingAnchor(label);
                part.sections.emplace_back(anchor, label);
                html += "<h2 id=\"" + anchor + "\">" + Escape(label) + "</h2>\n<p class=\"file\">In files: <code>" + Escape(type) + "</code></p>\n";
                const auto description = descriptions.find(type);
                if (description == descriptions.end())
                    problems.push_back("the component " + type + " has no description (tools/docs/ReferencePage.cpp, ComponentDescriptions)");
                else
                    html += Markdown(description->second);
                if (value)
                    html += FieldRows(value->fields);
                else if (type == "StaticMesh")
                    html += Markdown("| Field | In files | What |\n| --- | --- | --- |\n| Mesh | `mesh` | mesh |\n");
                else if (type == "MaterialSlots")
                    html += Markdown("One field per slot of the mesh, named as the slot, holding a material (none: the mesh's own).\n");
            }
            part.html = html;
            return part;
        }

        const char* kStyle = R"CSS(
:root { --bg: #ffffff; --fg: #1d1f23; --muted: #5d6470; --line: #dde1e7; --code: #f3f5f8; --accent: #2d6cdf; --nav: #f7f8fa; }
@media (prefers-color-scheme: dark) {
  :root { --bg: #1b1d21; --fg: #e3e6eb; --muted: #9aa2ae; --line: #33373e; --code: #25282e; --accent: #7aa7ff; --nav: #202328; }
}
* { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--fg); font: 15px/1.6 system-ui, -apple-system, "Segoe UI", sans-serif; }
nav { position: fixed; top: 0; left: 0; bottom: 0; width: 290px; overflow-y: auto; background: var(--nav); border-right: 1px solid var(--line); padding: 16px; }
nav input { width: 100%; padding: 6px 8px; margin-bottom: 12px; border: 1px solid var(--line); border-radius: 6px; background: var(--bg); color: var(--fg); }
nav .part { font-weight: 600; margin: 14px 0 4px; }
nav a { color: var(--fg); text-decoration: none; display: block; padding: 1px 0; }
nav .section { padding-left: 12px; font-size: 13.5px; color: var(--muted); }
nav .sub { padding-left: 26px; font-size: 13px; }
nav a:hover { color: var(--accent); }
main { margin-left: 290px; padding: 24px 48px 80px; max-width: 1100px; }
h1 { border-top: 2px solid var(--line); padding-top: 28px; margin-top: 48px; }
h1:first-child { border-top: none; margin-top: 0; }
h2 { margin-top: 36px; border-bottom: 1px solid var(--line); padding-bottom: 4px; }
a { color: var(--accent); }
code { background: var(--code); padding: 1px 4px; border-radius: 4px; font: 13px/1.5 ui-monospace, Consolas, monospace; }
pre { background: var(--code); padding: 10px 12px; border-radius: 6px; overflow-x: auto; }
pre code { padding: 0; background: none; }
pre.copyable { position: relative; }
pre .copy { position: absolute; top: 6px; right: 6px; font: 12px system-ui, sans-serif; padding: 2px 8px; border: 1px solid var(--line); border-radius: 4px; background: var(--bg); color: var(--fg); cursor: pointer; opacity: 0.75; }
pre .copy:hover { opacity: 1; color: var(--accent); }
table { border-collapse: collapse; margin: 12px 0; font-size: 14px; }
th, td { border: 1px solid var(--line); padding: 4px 8px; text-align: left; vertical-align: top; }
th { background: var(--code); }
.decl { margin: 10px 0 16px; }
.decl pre { margin: 0 0 4px; }
.decl p { margin: 0 0 4px 12px; color: var(--fg); }
.file { color: var(--muted); margin-top: -8px; }
.intro { color: var(--muted); }
@media (max-width: 800px) { nav { position: static; width: auto; } main { margin-left: 0; padding: 16px; } }
)CSS";

        const char* kScript = R"JS(
// A Copy button on each code example (2026-11-03: the recipes copied whole into a file).
function copyText(text, done) {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(text).then(done, function () { copyByHand(text); done(); });
  } else { copyByHand(text); done(); }
}
function copyByHand(text) {
  var area = document.createElement('textarea');
  area.value = text;
  document.body.appendChild(area);
  area.select();
  try { document.execCommand('copy'); } catch (e) {}
  document.body.removeChild(area);
}
document.querySelectorAll('pre > code[class^="language-"]').forEach(function (code) {
  var pre = code.parentNode;
  pre.classList.add('copyable');
  var button = document.createElement('button');
  button.className = 'copy';
  button.type = 'button';
  button.textContent = 'Copy';
  button.addEventListener('click', function () {
    copyText(code.textContent, function () {
      button.textContent = 'Copied';
      setTimeout(function () { button.textContent = 'Copy'; }, 1500);
    });
  });
  pre.appendChild(button);
});
document.getElementById('filter').addEventListener('input', function () {
  var q = this.value.toLowerCase();
  document.querySelectorAll('nav a.section').forEach(function (a) {
    a.style.display = !q || a.textContent.toLowerCase().indexOf(q) >= 0 ? '' : 'none';
  });
});
)JS";
    }

    std::string HeadingAnchor(const std::string& text)
    {
        std::string out;
        for (unsigned char c : text)
        {
            if (std::isalnum(c) || c == '-' || c == '_')
                out += char(std::tolower(c));
            else if (c == ' ')
                out += '-';
            else if (c >= 0x80)
                out += char(c);   // (letters beyond ASCII are kept, as GitHub does)
        }
        return out;
    }

    std::string BuildReferencePage(const std::filesystem::path& source, std::vector<std::string>& problems)
    {
        std::vector<Part> parts;
        std::set<std::string> anchors;
        std::vector<std::pair<std::string, std::string>> links;
        auto guide = [&](const std::string& file, const std::string& id) {
            Part part;
            part.id = id;
            part.html = Markdown(ReadFile(source / "docs" / file));
            Anchor(part, anchors, links);
            const size_t h1 = part.html.find("<h1");
            part.title = h1 == std::string::npos ? file
                                                 : StripTags(part.html.substr(h1, part.html.find("</h1>", h1) - h1));
            parts.push_back(std::move(part));
        };
        // (First: what the engine is, then a first hour with it, 2026-11-19; then how the frame's
        // time is spent, 2026-10-30.)
        guide("welcome.md", "welcome");
        guide("getting-started.md", "getting-started");
        guide("path-tracing.md", "path-tracing");
        guide("editor.md", "editor");
        guide("code.md", "code");
        {
            Part api = ApiPart(source);
            const auto sections = api.sections;
            Anchor(api, anchors, links);
            api.sections = sections;
            parts.push_back(std::move(api));
        }
        {
            Part components = ComponentPart(problems);
            for (const auto& [anchor, text] : components.sections)
                anchors.insert(anchor);
            anchors.insert("components");
            parts.push_back(std::move(components));
        }
        guide("assets.md", "assets");
        guide("shaders.md", "shaders");
        {
            Part functions = ShaderFunctionPart(source, problems);
            const auto sections = functions.sections;
            Anchor(functions, anchors, links);
            functions.sections = sections;
            parts.push_back(std::move(functions));
        }
        // (Last: what changed in each version, 2026-11-26.)
        guide("release-notes.md", "release-notes");
        // The API's and the components' own anchors (made above, not by Anchor's headings).
        for (const Part& part : parts)
            for (size_t at = 0; (at = part.html.find(" id=\"", at)) != std::string::npos; ++at)
            {
                const size_t a = at + 5;
                anchors.insert(part.html.substr(a, part.html.find('"', a) - a));
            }
        for (const auto& [from, to] : links)
            if (!anchors.count(to))
                problems.push_back("a link in the " + from + " part goes to #" + to + ", which isn't on the page");

        std::string page = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                           "<title>RayEngine Reference</title>\n<style>" + std::string(kStyle) + "</style>\n</head>\n<body>\n<nav>\n"
                           "<input id=\"filter\" type=\"search\" placeholder=\"Filter the contents\">\n";
        for (const Part& part : parts)
        {
            page += "<a class=\"part\" href=\"#" + part.id + "\">" + Escape(part.title) + "</a>\n";
            for (const auto& [anchor, text] : part.sections)
                page += std::string(part.subsections.count(anchor) ? "<a class=\"section sub\"" : "<a class=\"section\"") + " href=\"#" + anchor +
                        "\">" + Escape(text) + "</a>\n";
        }
        page += "</nav>\n<main>\n<p class=\"intro\">The RayEngine reference: how a path tracer spends its time, the editor, writing a project's code and its API, every "
                "component, assets, shaders and the functions they can call. Made from the engine's own documentation; the same text is in the "
                "<code>docs</code> folder of its source.</p>\n";
        for (const Part& part : parts)
            page += part.html + "\n";
        page += "</main>\n<script>" + std::string(kScript) + "</script>\n</body>\n</html>\n";
        return page;
    }
}
