// RayEngine - the license report and a game's credits (project/LicenseReport.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "TestFiles.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/LicenseReport.h"


using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    struct Fixture
    {
        TempFolder folder;
        fs::path Assets() const { return folder / "Assets"; }
        AssetDatabase Open() const { return AssetDatabase(Assets(), folder / "Cache/AssetHashes.json"); }
        void Write(const std::string& path) const { WriteFile(Assets() / path, "x"); }
    };

    AssetSource Kit()
    {
        AssetSource s;
        s.assetName = "Ruins Kit";
        s.author = "Moss & Stone";
        s.license = "CC BY";
        s.link = "https://example.com/ruins";
        s.attribution = true;
        s.generativeAi = GenerativeAi::No;
        return s;
    }
}

TEST_CASE("License report: identical sources together, missing ones listed, the unsure and AI counted")
{
    Fixture f;
    f.Write("Ruins/Column.fbx");
    f.Write("Ruins/Column_BC.png");
    f.Write("Music/theme.ogg");
    f.Write("Music/rain.ogg");
    f.Write("Levels/Main.scene");   // (a scene: never asked for a source)
    AssetDatabase db = f.Open();
    db.Refresh();
    db.Refresh();

    std::vector<std::string> problems;
    WriteFilesSource({ f.Assets() / "Ruins/Column.fbx", f.Assets() / "Ruins/Column_BC.png" }, Kit(), problems);
    AssetSource music;
    music.assetName = "Theme";
    music.author = "A Composer";
    music.license = "Not sure";
    music.generativeAi = GenerativeAi::Unknown;
    WriteFilesSource({ f.Assets() / "Music/theme.ogg" }, music, problems);
    REQUIRE(problems.empty());

    const LicenseReport report = MakeLicenseReport(f.Assets(), db);
    REQUIRE(report.groups.size() == 2);
    CHECK(report.groups[0].source.assetName == "Ruins Kit");
    CHECK(report.groups[0].paths == std::vector<std::string>{ "Ruins/Column.fbx", "Ruins/Column_BC.png" });
    CHECK(report.groups[1].paths == std::vector<std::string>{ "Music/theme.ogg" });
    CHECK(report.files == 3);
    CHECK(report.notSure == 1);
    CHECK(report.attribution == 2);
    CHECK(report.aiUnknown == 1);
    CHECK(report.unrecorded == std::vector<std::string>{ "Music/rain.ogg" });

    // Only a game's assets: a placeholder it doesn't use isn't counted.
    std::unordered_set<Guid> used = { db.FindByPath("Ruins/Column.fbx")->guid };
    const LicenseReport game = MakeLicenseReport(f.Assets(), db, &used);
    REQUIRE(game.groups.size() == 1);
    CHECK(game.groups[0].paths == std::vector<std::string>{ "Ruins/Column.fbx" });
    CHECK(game.unrecorded.empty());
}

TEST_CASE("License report: the asset database knows which files have a source")
{
    Fixture f;
    f.Write("rock.png");
    AssetDatabase db = f.Open();
    db.Refresh();
    db.Refresh();
    CHECK_FALSE(db.FindByPath("rock.png")->hasSource);
    db.SetHasSource("rock.png", true);
    CHECK(db.FindByPath("rock.png")->hasSource);

    // Read with the sidecar when the database meets the file.
    std::vector<std::string> problems;
    f.Write("tree.png");
    WriteFilesSource({ f.Assets() / "tree.png" }, Kit(), problems);   // (its sidecar made here, with its GUID)
    db.Refresh();
    db.Refresh();
    REQUIRE(db.FindByPath("tree.png"));
    CHECK(db.FindByPath("tree.png")->hasSource);
}

TEST_CASE("Credits: every license by default, or only those asking for attribution; never the team's own")
{
    LicenseReport report;
    AssetSource cc0;
    cc0.assetName = "Rocks";
    cc0.author = "Free Stuff";
    cc0.license = "CC0";
    AssetSource own;
    MakeOwnWork(own);
    own.assetName = "Our trees";
    AssetSource kit = Kit();
    kit.attributionText = "\"Ruins Kit\" by Moss & Stone, CC BY 4.0";
    report.groups = { { kit, { "a" } }, { cc0, { "b" } }, { own, { "c" } } };

    const std::string all = CreditsText("Hollow Vale", report, {});
    CHECK(all.find("Hollow Vale") != std::string::npos);
    CHECK(all.find("\"Ruins Kit\" by Moss & Stone, CC BY 4.0") != std::string::npos);   // its own words
    CHECK(all.find("\"Rocks\" by Free Stuff (CC0)") != std::string::npos);
    CHECK(all.find("Our trees") == std::string::npos);
    CHECK(all.find("NVIDIA") == std::string::npos);   // (a plugin's notice only, and Streamline only with a plugin: DenoiserPluginTests)
    CHECK(all.find("RTXDI") == std::string::npos);
    CHECK(all.find("Jolt Physics (MIT)") != std::string::npos);   // (the software it's built on)
    CHECK(all.find("cpp-httplib") == std::string::npos);          // (not the editor's own)
#ifdef __APPLE__
    CHECK(all.find("NRI (MIT)") != std::string::npos);            // (what a Mac's game is drawn through)
#else
    CHECK(all.find("NRI (MIT)") == std::string::npos);
#endif

    CreditsOptions attribution;
    attribution.attributionOnly = true;
    const std::string some = CreditsText("Hollow Vale", report, attribution);
    CHECK(some.find("Ruins Kit") != std::string::npos);
    CHECK(some.find("Rocks") == std::string::npos);
}

