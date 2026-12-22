// RayEngine - the public headers a project's code uses (include/rayengine, decision 0012): their
// math, their layout as the engine relies on it, and their documentation: every public declaration
// has a comment saying what it does, and every compiled example in the guide (docs/code.md, the
// ```cpp blocks) is in tests/code, which the test library builds.
// (Only the public headers here: the engine's own ray::Transform has the same name.)
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include <rayengine/RayEngine.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    bool Near(const ray::Vec3& a, const ray::Vec3& b) { return (a - b).Length() < 1e-5f; }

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

    int Count(const std::string& s, char c)
    {
        int n = 0;
        for (char x : s)
            n += x == c;
        return n;
    }

    // The public declarations in a header without a comment above them (or after them on the
    // line): "Name.h:12: <the line>". Function bodies, private members, enum values and
    // continuation lines are skipped.
    std::vector<std::string> Undocumented(const std::filesystem::path& path)
    {
        std::vector<std::string> problems;
        std::istringstream in(ReadFile(path));
        std::string raw;
        std::string previous;       // the previous meaningful line (trimmed)
        int line = 0;
        int depth = 0;              // braces open
        int skipUntil = -1;         // inside a body or an enum: skip until depth falls back to this
        std::vector<int> privateAt; // depths at which a class's private part began
        bool continuation = false;
        while (std::getline(in, raw))
        {
            ++line;
            const std::string text = Trim(raw);
            // (Empty braces, `= {}`, open nothing.)
            std::string braces = text;
            for (size_t at; (at = braces.find("{}")) != std::string::npos;)
                braces.erase(at, 2);
            const int opens = Count(braces, '{'), closes = Count(braces, '}');
            auto advance = [&] {
                depth += opens - closes;
                if (skipUntil >= 0 && closes > 0 && depth <= skipUntil)
                    skipUntil = -1;
                while (!privateAt.empty() && depth < privateAt.back())
                    privateAt.pop_back();
            };
            if (text.empty())
                continue;
            if (StartsWith(text, "//"))
            {
                previous = text;
                continue;
            }
            const bool inSkipped = skipUntil >= 0 || !privateAt.empty();
            if (inSkipped || continuation)
            {
                continuation = !inSkipped && (text.back() == ',' || text.back() == '(' || text.back() == '\\');
                advance();
                previous = text;
                continue;
            }
            if (StartsWith(text, "#") && !StartsWith(text, "#define RAY_COMPONENT") && !StartsWith(text, "#define RAY_SYSTEM"))
            {
                // (#define continuation lines end with a backslash.)
                continuation = text.back() == '\\';
                continue;
            }
            if (text == "{" || text == "}" || text == "};" || StartsWith(text, "namespace ") || text == "public:")
            {
                // (The headers' own workings, in a detail namespace, aren't for gameplay code.)
                const int at = depth;
                advance();
                if (StartsWith(text, "namespace ") && text.find("detail") != std::string::npos)
                    skipUntil = at;
                previous = text;
                continue;
            }
            if (text == "private:" || text == "protected:")
            {
                privateAt.push_back(depth);
                previous = text;
                continue;
            }
            // A declaration: documented by the line above, or a comment after it.
            const bool documented = StartsWith(previous, "//") || text.find("//") != std::string::npos;
            if (!documented)
                problems.push_back(path.filename().string() + ":" + std::to_string(line) + ": " + text);
            const bool isType = StartsWith(text, "struct ") || StartsWith(text, "class ");
            const bool isEnum = StartsWith(text, "enum ");
            const int before = depth;
            continuation = text.back() == ',' || text.back() == '(' || text.back() == '\\';
            advance();
            // A function's body (or an enum's values) that stays open: skipped until it closes.
            if (!isType && depth > before)
                skipUntil = before;
            else if (!isType && !isEnum && opens == 0 && text.back() != ';' && !continuation)
                skipUntil = before;   // (the body's brace is on the next line)
            if (isEnum && (depth > before || opens == 0))
                skipUntil = before;   // (its values: the enum's comment covers them)
            previous = text;
        }
        return problems;
    }
}

TEST_CASE("Public headers: Transform is laid out as the engine stores it")
{
    static_assert(sizeof(ray::Transform) == 40);
    static_assert(offsetof(ray::Transform, position) == 0);
    static_assert(offsetof(ray::Transform, rotation) == 12);
    static_assert(offsetof(ray::Transform, scale) == 28);
    static_assert(offsetof(ray::Quat, w) == 0);   // (w first, as the engine's quaternions)
    CHECK(true);
}

TEST_CASE("Public headers: keys are numbered as the engine fills them")
{
    static_assert(int(ray::Key::A) == 1 && int(ray::Key::W) == 23 && int(ray::Key::Num0) == 27 && int(ray::Key::Space) == 37);
    static_assert(int(ray::Key::Count) <= 256);
    CHECK(true);
}

TEST_CASE("Public headers: rotations")
{
    // (Decision 0017: an unturned object faces +Z, its right -X.)
    CHECK(Near(ray::Transform().Forward(), { 0.f, 0.f, 1.f }));
    CHECK(Near(ray::Transform().Right(), { -1.f, 0.f, 0.f }));
    // Turning left (counter-clockwise from above) a quarter: forward becomes its old left (+X).
    ray::Transform t;
    t.Rotate(ray::Vec3::Up(), 90.f);
    CHECK(Near(t.Forward(), { 1.f, 0.f, 0.f }));
    CHECK(Near(t.Right(), { 0.f, 0.f, 1.f }));
    // Rotate turns around the parent's axis, RotateLocal around its own.
    ray::Transform tilted;
    tilted.Rotate(ray::Vec3::Right(), 90.f);   // its front now faces up
    CHECK(Near(tilted.Forward(), { 0.f, 1.f, 0.f }));
    ray::Transform a = tilted, b = tilted;
    a.Rotate(ray::Vec3::Up(), 90.f);           // around the world's up: its front still faces up
    b.RotateLocal(ray::Vec3::Up(), 90.f);      // around its own up (now the world's -Z)
    CHECK(Near(a.Forward(), { 0.f, 1.f, 0.f }));
    CHECK(Near(b.Forward(), { 1.f, 0.f, 0.f }));
    // Euler angles as the Inspector's: Z, then X, then Y (GameCodeTests checks the engine agrees); a
    // positive X tilts the front down.
    CHECK(ray::Quat::Euler({ 30.f, 0.f, 0.f }).Rotate(ray::Vec3::Forward()).y == doctest::Approx(-0.5f));
    CHECK(Near(ray::Quat::Euler({ 90.f, 90.f, 0.f }).Rotate(ray::Vec3::Forward()), { 0.f, -1.f, 0.f }));
    CHECK(Near(ray::Quat::Euler({ 0.f, 90.f, 0.f }).Rotate(ray::Vec3::Forward()), { 1.f, 0.f, 0.f }));
}

TEST_CASE("Public headers: vectors")
{
    const ray::Vec3 v{ 3.f, 0.f, 4.f };
    CHECK(v.Length() == doctest::Approx(5.f));
    CHECK(Near(v.Normalized(), { 0.6f, 0.f, 0.8f }));
    CHECK(Near(ray::Cross(ray::Vec3::Right(), ray::Vec3::Up()), { 0.f, 0.f, -1.f }));   // (right x up: backwards)
    CHECK(ray::Dot(ray::Vec3::Up(), ray::Vec3::Forward()) == 0.f);
    CHECK(Near(ray::Lerp({ 0.f, 0.f, 0.f }, { 2.f, 4.f, 6.f }, 0.5f), { 1.f, 2.f, 3.f }));
    CHECK(Near(2.f * ray::Vec3::Up(), { 0.f, 2.f, 0.f }));
    // Without the engine (no library loaded), the calls are harmless.
    CHECK(ray::Time::Delta() == 0.f);
    CHECK_FALSE(ray::Input::Held(ray::Key::W));
    CHECK_FALSE(ray::Object::Find("anything").Valid());
}

TEST_CASE("Public headers: the math helpers (gameplay G5)")
{
    CHECK(ray::Distance({ 0.f, 0.f, 0.f }, { 3.f, 4.f, 0.f }) == doctest::Approx(5.f));
    CHECK(ray::Angle(ray::Vec3::Up(), ray::Vec3::Forward()) == doctest::Approx(90.f));
    CHECK(Near(ray::MoveTowards({ 0.f, 0.f, 0.f }, { 10.f, 0.f, 0.f }, 3.f), { 3.f, 0.f, 0.f }));
    CHECK(Near(ray::MoveTowards({ 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, 3.f), { 1.f, 0.f, 0.f }));   // (never past)
    CHECK(ray::Clamp(5.f, 0.f, 1.f) == 1.f);
    CHECK(ray::Clamp(-2, 0, 10) == 0);
    CHECK(ray::InverseLerp(10.f, 20.f, 15.f) == doctest::Approx(0.5f));
    CHECK(ray::MoveTowards(0.f, 1.f, 0.25f) == doctest::Approx(0.25f));
    CHECK(ray::MoveTowards(1.f, 0.f, 5.f) == 0.f);
    CHECK(ray::SmoothStep(0.5f) == doctest::Approx(0.5f));

    // LookRotation faces its +Z along the direction, its top up; looking straight up works too.
    for (const ray::Vec3& d : { ray::Vec3{ 1.f, 0.f, 0.f }, ray::Vec3{ -3.f, 1.f, 2.f }, ray::Vec3{ 0.f, 1.f, 0.f }, ray::Vec3{ 0.f, 0.f, -1.f } })
    {
        const ray::Quat q = ray::Quat::LookRotation(d);
        CHECK(Near(q.Rotate(ray::Vec3::Forward()), d.Normalized()));
        CHECK(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z == doctest::Approx(1.f));
    }
    CHECK(ray::Quat::LookRotation({ 1.f, 0.f, 0.f }).Rotate(ray::Vec3::Up()).y == doctest::Approx(1.f));
    // Slerp half way between no turn and a quarter turn: an eighth; RotateTowards at most its step.
    const ray::Quat quarter = ray::Quat::AxisAngle(ray::Vec3::Up(), 90.f);
    CHECK(ray::Quat::Angle(ray::Quat::Identity(), ray::Quat::Slerp(ray::Quat::Identity(), quarter, 0.5f)) == doctest::Approx(45.f).epsilon(1e-3));
    CHECK(ray::Quat::Angle(ray::Quat::Identity(), ray::Quat::RotateTowards(ray::Quat::Identity(), quarter, 10.f)) == doctest::Approx(10.f).epsilon(1e-3));
    CHECK(Near((quarter.Inverse() * quarter).Rotate(ray::Vec3::Forward()), ray::Vec3::Forward()));

    // Transform::LookAt: its front towards the point.
    ray::Transform looking;
    looking.position = { 1.f, 0.f, 1.f };
    looking.LookAt({ 1.f, 0.f, 5.f });
    CHECK(Near(looking.Forward(), ray::Vec3::Forward()));
    looking.LookAt({ -3.f, 0.f, 1.f });
    CHECK(Near(looking.Forward(), { -1.f, 0.f, 0.f }));

    // Random: in range, the same after the same seed, every face of a die.
    ray::Random::Seed(7);
    const float first = ray::Random::Value();
    ray::Random::Seed(7);
    CHECK(ray::Random::Value() == first);
    bool faces[7] = {};
    for (int i = 0; i < 1000; ++i)
    {
        const float v = ray::Random::Range(2.f, 3.f);
        CHECK((v >= 2.f && v < 3.f));
        const int die = ray::Random::Range(1, 6);
        REQUIRE((die >= 1 && die <= 6));
        faces[die] = true;
        CHECK(ray::Random::InsideSphere(2.f).Length() <= 2.0001f);
        CHECK(ray::Random::Direction().Length() == doctest::Approx(1.f));
    }
    for (int face = 1; face <= 6; ++face)
        CHECK(faces[face]);
}

TEST_CASE("Public headers: every public declaration says what it does")
{
    const std::filesystem::path folder = std::filesystem::path(RAY_SOURCE_DIR) / "include" / "rayengine";
    std::vector<std::string> problems;
    int headers = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder))
        if (entry.path().extension() == ".h")
        {
            ++headers;
            for (const std::string& p : Undocumented(entry.path()))
                problems.push_back(p);
        }
    CHECK(headers >= 8);
    std::string list;
    for (const std::string& p : problems)
        list += p + "\n";
    CHECK_MESSAGE(problems.empty(), "Undocumented (a // comment above each, in plain words: docs/code.md):\n" << list);
}

TEST_CASE("Public headers: the guide's examples are compiled")
{
    // Every ```cpp block in docs/code.md, line for line, in the test library's sources.
    const std::string guide = ReadFile(std::filesystem::path(RAY_SOURCE_DIR) / "docs" / "code.md");
    REQUIRE_FALSE(guide.empty());
    std::string sources;
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(RAY_SOURCE_DIR) / "tests" / "code"))
        sources += ReadFile(entry.path());
    auto squash = [](const std::string& s) {
        std::string out;
        std::istringstream in(s);
        std::string l;
        while (std::getline(in, l))
            if (const std::string t = Trim(l); !t.empty())
                out += t + "\n";
        return out;
    };
    const std::string compiled = squash(sources);
    int blocks = 0;
    size_t at = 0;
    while ((at = guide.find("```cpp\n", at)) != std::string::npos)
    {
        const size_t start = at + 7;
        const size_t end = guide.find("```", start);
        REQUIRE(end != std::string::npos);
        // (A recipe's include line, so it can be copied whole into a file: every file of the test
        // library has it once, at its top.)
        std::string text = guide.substr(start, end - start);
        const std::string include = "#include <rayengine/RayEngine.h>\n";
        // A block that makes a component or a system is a file someone copies: it starts with the
        // include, so it compiles as pasted (2026-11-17: "make sure that is on all the recipes
        // (now and in the future)").
        if (text.find("RAY_COMPONENT") != std::string::npos || text.find("RAY_SYSTEM") != std::string::npos)
            CHECK_MESSAGE(text.rfind(include, 0) == 0, "This example in docs/code.md makes a component or system: start it with "
                                                     "#include <rayengine/RayEngine.h> so it compiles as pasted:\n" << text.substr(0, 200));
        if (text.rfind(include, 0) == 0)
            text = text.substr(include.size());
        const std::string block = squash(text);
        ++blocks;
        CHECK_MESSAGE(compiled.find(block) != std::string::npos,
            "This example in docs/code.md isn't in tests/code (copy it there so it's compiled):\n" << block);
        at = end + 3;
    }
    CHECK(blocks >= 3);
}

// A game's code is built by another compiler's standard library (Visual Studio's), whose headers include
// each other differently: a public header that uses something from <algorithm> includes it itself
// (2026-12-20: Graphics.h's std::clamp built here through another header and failed in Visual Studio).
TEST_CASE("Public headers: each includes <algorithm> itself where it uses it")
{
    const char* const uses[] = { "std::clamp(", "std::min(", "std::max(", "std::sort(", "std::find(", "std::swap(" };
    for (const auto& entry : std::filesystem::recursive_directory_iterator(std::filesystem::path(RAY_SOURCE_DIR) / "include" / "rayengine"))
    {
        if (entry.path().extension() != ".h")
            continue;
        const std::string text = ReadFile(entry.path());
        for (const char* use : uses)
        {
            INFO(entry.path().filename().string() << " uses " << use);
            CHECK((text.find(use) == std::string::npos || text.find("#include <algorithm>") != std::string::npos));
        }
    }
}

TEST_CASE("Public headers: a Compute Pass's ReadBack gives the numbers its texture holds (half floats, bytes, whole numbers)")
{
    static ray::detail::ComputeReadData given;
    ray::detail::EngineApi api{};
    api.computeRead = [](void*, uint64_t, const char*, ray::detail::ComputeReadData* out) {
        *out = given;
        return given.data ? 1 : 0;
    };
    const ray::detail::EngineApi* before = ray::detail::g_api;
    ray::detail::g_api = &api;
    ray::ComputePass pass;
    pass.rayObject = 1;

    given = {};
    CHECK_FALSE(pass.ReadBack("Height"));   // (nothing arrived)
    CHECK(pass.ReadBack("Height").Sample({ 0.5f, 0.5f }) == 0.f);

    // 2 x 2 of rg16f: 1, -2 | 0.5, the smallest | 65504, infinity | 3, not a number.
    const uint16_t halves[8] = { 0x3C00, 0xC000, 0x3800, 0x0001, 0x7BFF, 0x7C00, 0x4200, 0x7E00 };
    given = { halves, 2, 2, 2, ray::detail::kComputeHalf };
    const ray::ComputeRead h = pass.ReadBack("Height");
    REQUIRE(h);
    CHECK(h.At(0, 0, 0) == 1.f);
    CHECK(h.At(0, 0, 1) == -2.f);
    CHECK(h.At(1, 0, 0) == 0.5f);
    CHECK(h.At(1, 0, 1) == doctest::Approx(5.9604645e-8f));
    CHECK(h.At(0, 1, 0) == 65504.f);
    CHECK(h.At(0, 1, 1) == 65504.f);
    CHECK(h.At(1, 1, 1) == 0.f);
    CHECK(h.At(2, 0) == 0.f);
    CHECK(h.At(0, 0, 2) == 0.f);
    CHECK(h.Sample({ 0.5f, 0.f }) == doctest::Approx(0.75f));   // (halfway between 1 and 0.5)
    CHECK(h.Sample({ -5.f, 0.f }) == 1.f);                      // (the edge's)
    CHECK(h.Sample({ 0.25f, 0.25f }) == 1.f);                   // (a texel's middle)

    const uint8_t bytes[4] = { 0, 51, 255, 128 };
    given = { bytes, 1, 1, 4, ray::detail::kComputeByte };
    CHECK(pass.ReadBack("Mask").At(0, 0, 1) == doctest::Approx(0.2f));
    CHECK(pass.ReadBack("Mask").At(0, 0, 2) == 1.f);
    const uint32_t counts[2] = { 7u, 4000000001u };
    given = { counts, 2, 1, 1, ray::detail::kComputeUint };
    CHECK(pass.ReadBack("Counts").WholeAt(1) == 4000000001ll);
    CHECK(pass.ReadBack("Counts").At(0) == 7.f);
    const int32_t whole[1] = { -5 };
    given = { whole, 1, 1, 1, ray::detail::kComputeInt };
    CHECK(pass.ReadBack("Score").WholeAt(0) == -5);
    ray::detail::g_api = before;
}
