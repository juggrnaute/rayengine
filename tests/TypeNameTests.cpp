// RayEngine - no two types of the engine share a name. C++ lets two files each define a `ray::Thing` of their own without a
// word, and the linker then keeps one version of the code both use (a std::vector of them, say): the other's is read by the
// wrong layout. That crashed the Import Assistant on the first mesh file with pictures inside (2026-12-30), where no
// test saw it, as none links both files.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    // The types a file defines straight in a named namespace ("ray::Thing"): those in a nameless one are its own.
    std::set<std::string> TypesOf(std::istream& in)
    {
        static const std::regex kNamespace(R"(^\s*(?:inline )?namespace\s*([\w:]*)\s*\{?\s*$)");
        static const std::regex kType(R"(^\s*(?:struct|class)\s+(?:alignas\(\d+\)\s+)?(\w+)(?!\w|::)[^;]*$)");
        static const std::regex kText(R"re("(?:\\.|[^"\\])*"|//.*)re");
        std::set<std::string> types;
        std::vector<std::pair<int, std::string>> spaces;   // the depth each opened at, its name
        int depth = 0;
        for (std::string line; std::getline(in, line);)
        {
            line = std::regex_replace(line, kText, "");
            std::smatch m;
            if (std::regex_match(line, m, kNamespace))
                spaces.emplace_back(depth, m[1].str());
            else if (depth == int(spaces.size()) && !spaces.empty() && std::regex_match(line, m, kType))
            {
                std::string name;
                bool own = false;
                for (const auto& [at, space] : spaces)
                {
                    own = own || space.empty();
                    name += space + "::";
                }
                if (!own)
                    types.insert(name + m[1].str());
            }
            bool closed = false;
            for (const char c : line)
            {
                depth += c == '{' ? 1 : c == '}' ? -1 : 0;
                closed = closed || c == '}';
            }
            while (closed && !spaces.empty() && depth <= spaces.back().first)
                spaces.pop_back();
        }
        return types;
    }
}

TEST_CASE("Type names: a type is found by its whole name, and a file's own aren't")
{
    std::istringstream text("namespace ray\n{\n    struct Thing\n    {\n        struct Inside\n        {\n        };\n    };\n    struct Later;\n"
                            "    namespace\n    {\n        struct Own\n        {\n        };\n    }\n    struct Thing::Hidden\n    {\n    };\n    class Last : Thing\n    {\n    };\n}\n");
    CHECK(TypesOf(text) == std::set<std::string>{ "ray::Thing", "ray::Last" });
}

TEST_CASE("Type names: no two files of the engine define a type of the same name")
{
    std::map<std::string, std::string> where;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(fs::path(RAY_SOURCE_DIR) / "src"))
    {
        const std::string extension = entry.path().extension().string();
        if (!entry.is_regular_file() || (extension != ".h" && extension != ".cpp"))
            continue;
        std::ifstream in(entry.path());
        for (const std::string& type : TypesOf(in))
        {
            const auto [first, fresh] = where.emplace(type, entry.path().filename().string());
            CHECK_MESSAGE(fresh, type << " is defined in both " << first->second << " and " << entry.path().filename().string() << ": give one another name");
        }
    }
    CHECK(where.size() > 400);
}
