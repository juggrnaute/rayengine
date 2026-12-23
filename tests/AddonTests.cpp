// RayEngine - add-ons (project/Addons.h, decision 0028).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "TestFiles.h"
#include "project/Addons.h"
#include "project/AssetDatabase.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "project/LicenseReport.h"

#include <cstdlib>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
    const Guid kId = Guid::Parse("aaaa0000000000000000000000000001").value();
    const Guid kMist = Guid::Parse("aaaa0000000000000000000000000002").value();
    const Guid kGround = Guid::Parse("aaaa0000000000000000000000000003").value();
    using Names = std::vector<std::string>;

    AddonInfo Info(const std::string& version = "1.0")
    {
        AddonInfo info;
        info.id = kId;
        info.name = "Living Mist";
        info.author = "A Maker";
        info.version = version;
        info.license = "MIT";
        return info;
    }

    void WriteAsset(const fs::path& file, const std::string& text, const Guid& guid)
    {
        WriteFile(file, text);
        std::string error;
        REQUIRE(WriteMetaGuid(MetaPathFor(file), guid, error));
    }

    // An add-on in `folder`: two materials with their GUIDs, a code file.
    void WriteAddon(const fs::path& folder, const AddonInfo& info, const std::string& mist = "mist 1", const std::string& ground = "ground 1",
        const std::string& code = "// 1")
    {
        WriteFile(folder / "Addon.json", FormatAddonInfo(info));
        WriteAsset(folder / "M_Mist.material", mist, kMist);
        WriteAsset(folder / "Ground/M_Ground.material", ground, kGround);
        if (!code.empty())
            WriteFile(folder / "Code/Mist.cpp", code);
    }

    struct Fixture
    {
        TempFolder folder;
        AssetDatabase db;
        bool isAddon = false;
        fs::path Root() const { return folder / "Game"; }
        fs::path Assets() const { return Root() / "Assets"; }
        fs::path Source() const { return folder / "Downloads/mist-main"; }
        Fixture() : db(folder / "Game/Assets", folder / "Game/Cache/AssetHashes.json")
        {
            fs::create_directories(Assets());
#ifndef _WIN32
            setenv("XDG_DATA_HOME", ToUtf8(folder / "data").c_str(), 1);   // (what's recycled goes to a trash in here)
#endif
            db.Refresh();
        }
        AddonPackage Read(const fs::path& source, const std::string& engine = "0.1.1200")
        {
            ProjectNow now;
            now.root = Root();
            now.addons = ListAddons(Assets(), db);
            now.engineVersion = engine;
            now.ownerOf = [this](const Guid& g) {
                const AssetRecord* r = db.Find(g);
                return r ? r->path : std::string();
            };
            return ReadAddonPackage(now, source, {}, isAddon);
        }
        std::string Install(const AddonPackage& package)
        {
            std::string where, error;
            const bool ok = InstallAddon(Root(), package, where, error);
            REQUIRE_MESSAGE(ok, error);
            CHECK(error == "");
            db.Refresh({ where });
            return where;
        }
    };
}

TEST_CASE("Add-ons: installed into Assets with their identities, nothing in the project before that")
{
    Fixture f;
    WriteAddon(f.Source(), Info());
    CHECK(CouldBeAddon(f.Source()));
    CHECK(CouldBeAddon(f.Source().parent_path()));   // (one folder down, as a zip's often is)
    CHECK(CouldBeAddon("Mist.ZIP"));
    CHECK_FALSE(CouldBeAddon(f.Assets()));

    const AddonPackage p = f.Read(f.Source().parent_path());
    CHECK(f.isAddon);
    REQUIRE(p.error == "");
    CHECK(p.info.author == "A Maker");
    CHECK(p.files == 2);
    CHECK(p.codeFiles == 1);
    CHECK(p.replaces.empty());
    CHECK(p.notes.empty());
    CHECK(fs::is_empty(f.Assets()));
    CHECK(f.Install(p) == "Living Mist");
    CHECK_FALSE(fs::exists(f.Root() / "Cache/AddonInstall"));
    REQUIRE(f.db.Find(kMist));
    CHECK(f.db.Find(kMist)->path == "Living Mist/M_Mist.material");
    CHECK(f.db.FindByPath("Living Mist/Code/Mist.cpp")->type == AssetType::Code);

    const std::vector<Addon> addons = ListAddons(f.Assets(), f.db);
    REQUIRE(addons.size() == 1);
    CHECK(addons[0].folder == "Living Mist");
    CHECK(addons[0].code);
    CHECK(AddonOf(addons, "Living Mist/Ground/M_Ground.material") == &addons[0]);
    CHECK(AddonOf(addons, "Living Mist 2/M.material") == nullptr);
}

TEST_CASE("Add-ons: an update keeps what was changed here only, and says what it replaces")
{
    Fixture f;
    WriteAddon(f.Source(), Info());
    f.Install(f.Read(f.Source()));
    // Moved elsewhere in Assets: still the same add-on.
    std::string moved, error;
    REQUIRE(CreateAssetFolder(f.Assets(), "", moved, error));
    REQUIRE(MoveAsset(f.Assets(), "Living Mist", moved, moved, error));
    f.db.Refresh();
    f.db.Refresh();
    f.db.Refresh();
    REQUIRE(moved == "New Folder/Living Mist");
    const fs::path here = f.Assets() / moved;

    // Changed here: the ground (the update leaves it alone), the code (the update changes it too); a file added.
    WriteFile(here / "Ground/M_Ground.material", "ground mine", 5);
    WriteFile(here / "Code/Mist.cpp", "// mine", 5);
    WriteAsset(here / "Mine.material", "my own", Guid::Generate());
    f.db.Refresh({ moved });
    AddonInfo next = Info("1.1");
    next.engine = "0.1.1300";
    WriteAddon(f.Source(), next, "mist 2", "ground 1", "// 2");
    WriteFile(f.Source() / "Code/More.cpp", "// more");

    AddonPackage p = f.Read(f.Source());
    REQUIRE(p.error == "");
    CHECK(p.replaces == moved);
    CHECK(p.replacesVersion == "1.0");
    CHECK(p.kept == Names{ "Ground/M_Ground.material" });
    CHECK(p.overwritten == Names{ "Code/Mist.cpp" });
    CHECK(p.newCode == Names{ "Code/Mist.cpp", "Code/More.cpp" });
    CHECK(p.notes.size() == 1);   // (made for a newer engine)
    CHECK(f.Install(p) == moved);
    CHECK(ReadFile(here / "M_Mist.material") == "mist 2");
    CHECK(ReadFile(here / "Ground/M_Ground.material") == "ground mine");
    CHECK(ReadFile(here / "Code/Mist.cpp") == "// 2");
    CHECK(ReadFile(here / "Mine.material") == "my own");
    CHECK(fs::exists(here / "Code/More.cpp"));
    CHECK(f.db.Find(kMist)->path == moved + "/M_Mist.material");

    // The next one, without a file this one had: gone, and what was kept is still known as changed here.
    next.version = "1.2";
    fs::remove(f.Source() / "Code/More.cpp");
    WriteAddon(f.Source(), next, "mist 3", "ground 3", "// 2");
    p = f.Read(f.Source(), "0.1.1300");
    CHECK(p.notes.empty());
    CHECK(p.kept.empty());
    CHECK(p.newCode.empty());
    CHECK(p.overwritten == Names{ "Ground/M_Ground.material" });
    f.Install(p);
    CHECK_FALSE(fs::exists(here / "Code/More.cpp"));
    CHECK_FALSE(fs::exists(here / "Code/More.cpp.meta"));
    CHECK(fs::exists(here / "Mine.material"));
}

TEST_CASE("Add-ons: Addon.json, with a name a folder can have")
{
    AddonInfo info = Info(), read;
    info.link = "https://example.com";
    info.engine = "0.1.1300";
    info.credit = false;
    std::string error;
    REQUIRE(ParseAddonInfo(FormatAddonInfo(info), read, error));
    CHECK(read.name == "Living Mist");
    CHECK(read.engine == "0.1.1300");
    CHECK_FALSE(read.credit);
    CHECK_FALSE(ParseAddonInfo("{\"name\": \"Mist\"}", read, error));   // (no id)
    CHECK_FALSE(ParseAddonInfo("not json", read, error));
    for (const char* bad : { "", "..", "../Assets", "a/b", "a\\b", ".hidden", "NUL", "com1.x", "Mist ", "Mist~", "a:b" })
    {
        CAPTURE(bad);
        info.name = bad;
        CHECK_FALSE(ParseAddonInfo(FormatAddonInfo(info), read, error));
    }
    CHECK(OlderEngine("0.1.1200", "0.1.1300"));
    CHECK(OlderEngine("0.1.1200", "0.2.0"));
    CHECK_FALSE(OlderEngine("0.1.1300", "0.1.1300"));
    CHECK_FALSE(OlderEngine("0.1.0", "0.1.1300"));   // (built without git: its number isn't known)
    CHECK_FALSE(OlderEngine("0.1.1200", ""));
}

TEST_CASE("Add-ons: what can't be installed is refused before it reaches the project")
{
    Fixture f;
    // Not one at all.
    WriteFile(f.folder / "Pack/Rock.fbx", "x");
    CHECK_FALSE(f.Read(f.folder / "Pack").error.empty());
    CHECK_FALSE(f.isAddon);

    // A GUID the project has.
    WriteAddon(f.Source(), Info());
    WriteAsset(f.Assets() / "Mine.material", "{}", kMist);
    f.db.Refresh({ "Mine.material" });
    const AddonPackage clash = f.Read(f.Source());
    CHECK(clash.error.find("Mine.material") != std::string::npos);
    std::string folder, error;
    CHECK_FALSE(InstallAddon(f.Root(), clash, folder, error));
    REQUIRE(DeleteAssetFiles(f.Assets(), "Mine.material", error));
    f.db.Refresh({ "Mine.material" });

    // Something else under its name.
    fs::create_directories(f.Assets() / "Living Mist");
    CHECK(f.Read(f.Source()).error.find("isn't this add-on") != std::string::npos);
    fs::remove_all(f.Assets() / "Living Mist");

#ifndef _WIN32
    // A link in it.
    fs::create_symlink(f.folder.Path(), f.Source() / "out");
    CHECK(f.Read(f.Source()).error.find("link") != std::string::npos);
    fs::remove(f.Source() / "out");
#endif
    CHECK(f.Read(f.Source()).error == "");
}

TEST_CASE("Add-ons: credited by their Addon.json, code or assets")
{
    Fixture f;
    WriteFile(f.Assets() / "Living Mist/Addon.json", FormatAddonInfo(Info()));
    WriteFile(f.Assets() / "Living Mist/Mist.png", "x");
    f.db.Refresh({ "Living Mist" });
    const LicenseReport report = MakeLicenseReport(f.Assets(), f.db);
    CHECK(report.unrecorded.empty());
    REQUIRE(report.groups.size() == 1);
    CHECK(CreditLine(report.groups[0].source) == "\"Living Mist\" by A Maker (MIT)");
    // A game that uses none of its assets: not credited, unless its code is in it.
    const std::unordered_set<Guid> none;
    CHECK(MakeLicenseReport(f.Assets(), f.db, &none).groups.empty());
    WriteFile(f.Assets() / "Living Mist/Mist.cpp", "// one");
    f.db.Refresh({ "Living Mist" });
    CHECK(MakeLicenseReport(f.Assets(), f.db, &none).groups.size() == 1);
}
