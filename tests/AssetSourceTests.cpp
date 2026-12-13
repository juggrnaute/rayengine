// RayEngine - where assets came from (project/AssetSource.h) and a mesh's Pivot import setting.

#include <doctest/doctest.h>
#include "assets/MeshData.h"
#include "project/AssetMeta.h"
#include "project/AssetSource.h"
#include "project/Guid.h"

#include <filesystem>

using namespace ray;
namespace fs = std::filesystem;

namespace
{
    struct TempAssets
    {
        fs::path root;
        TempAssets()
        {
            root = fs::temp_directory_path() / ("rayengine-source-" + Guid::Generate().ToString());
            fs::create_directories(root / "Packages" / "Ruins Kit - Moss & Stone" / "Meshes");
            fs::create_directories(root / "Environment");
        }
        ~TempAssets()
        {
            std::error_code ec;
            fs::remove_all(root, ec);
        }
        fs::path Asset(const fs::path& relative)
        {
            const fs::path file = root / relative;
            WriteTextFile(file, "x");
            std::string error;
            WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error);
            return file;
        }
    };
}

TEST_CASE("Asset sources: each file's own, in its sidecar; a folder's told from its files; mixed is fine")
{
    TempAssets assets;
    AssetSource pack;
    pack.assetName = "Ruins Kit";
    pack.author = "Moss & Stone";
    pack.link = "https://example.com/ruins-kit";
    pack.license = "Store license";
    pack.attribution = true;
    pack.attributionText = "\"Ruins Kit\" by Moss & Stone";
    pack.generativeAi = GenerativeAi::No;
    const fs::path packFolder = assets.root / "Packages" / "Ruins Kit - Moss & Stone";
    const fs::path column = assets.Asset("Packages/Ruins Kit - Moss & Stone/Meshes/SM_Column_01.fbx");
    const fs::path arch = assets.Asset("Packages/Ruins Kit - Moss & Stone/SM_Arch.fbx");
    std::vector<std::string> problems;
    CHECK(WriteFilesSource(FilesWithSidecars(packFolder), pack, problems) == 2);
    CHECK(problems.empty());

    AssetSource found;
    REQUIRE(FindAssetSource(assets.root, column, found));
    CHECK(found == pack);
    Guid guid;
    std::string error;
    CHECK(ReadMetaGuid(MetaPathFor(column), guid, error) == MetaReadResult::Ok);   // (its GUID kept)

    // A file dropped in later has none: nothing handed to it by its folder.
    const fs::path mine = assets.Asset("Packages/Ruins Kit - Moss & Stone/my_rock.png");
    CHECK_FALSE(FindAssetSource(assets.root, mine, found));
    FolderSources folder = ReadFolderSources(assets.root, packFolder);
    CHECK(folder.files == 3);
    CHECK(folder.recorded == 2);
    REQUIRE(folder.shared);        // the one its recorded files share: offered for it
    CHECK(*folder.shared == pack);

    // Mixed sources in one folder: no shared one.
    AssetSource own;
    MakeOwnWork(own);
    own.assetName = "My rock";
    REQUIRE(WriteMetaSource(MetaPathFor(mine), own, error));
    folder = ReadFolderSources(assets.root, packFolder);
    CHECK(folder.recorded == 3);
    CHECK(folder.kinds == 2);
    CHECK_FALSE(folder.shared);
    CHECK(ReadFolderSources(assets.root, assets.root / "Environment").files == 0);
}

TEST_CASE("Asset sources: an old Source.json converted into its files' sidecars, a file's own kept")
{
    TempAssets assets;
    const fs::path packFolder = assets.root / "Packages" / "Ruins Kit - Moss & Stone";
    const fs::path column = assets.Asset("Packages/Ruins Kit - Moss & Stone/Meshes/SM_Column_01.fbx");
    const fs::path loose = assets.Asset("Packages/Ruins Kit - Moss & Stone/loose.png");
    std::string error;
    AssetSource own;
    MakeOwnWork(own);
    REQUIRE(WriteMetaSource(MetaPathFor(loose), own, error));
    WriteTextFile(packFolder / kSourceFileName, R"({ "version": 1, "assetName": "Ruins Kit", "author": "Moss & Stone", "license": "CC BY" })");
    std::vector<std::string> problems;
    CHECK(ConvertSourceFiles(assets.root, problems) == 1);
    CHECK(problems.empty());
    CHECK_FALSE(fs::exists(packFolder / kSourceFileName));
    AssetSource found;
    REQUIRE(FindAssetSource(assets.root, column, found));
    CHECK(found.license == "CC BY");
    REQUIRE(FindAssetSource(assets.root, loose, found));
    CHECK(found.license == kOwnWork);   // its own, kept
}

TEST_CASE("Asset sources: Made by me, generative AI with no default, and the file's form")
{
    AssetSource source;
    source.assetName = "Music";
    source.link = "https://example.com";
    source.attribution = true;
    MakeOwnWork(source);
    CHECK(source.author == kOwnWork);
    CHECK(source.license == kOwnWork);
    CHECK(source.link.empty());
    CHECK_FALSE(source.attribution);
    CHECK(source.generativeAi == GenerativeAi::Unset);   // still asked

    source.generativeAi = GenerativeAi::Yes;
    source.generativeAiTool = "an image model";
    const AssetSource back = AssetSourceFromJson(AssetSourceJson(source));
    CHECK(back == source);
    CHECK(AssetSourceJson(AssetSource{}).getMemberNames().empty());   // nothing written for nothing said
    CHECK(AssetSourceFromJson(AssetSourceJson(AssetSource{})).generativeAi == GenerativeAi::Unset);
}
