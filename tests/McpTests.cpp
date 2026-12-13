// RayEngine - the editor's MCP server (docs/plans/agents.md, A2): its protocol, its reading tools on
// a scene, its HTTP on this machine (refusing web pages), and the JPEG it sends pictures as.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "agents/EditTools.h"
#include "agents/ImageEncode.h"
#include "agents/McpBridge.h"
#include "agents/McpHttp.h"
#include "agents/McpServer.h"
#include "agents/SceneTools.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "editor/EditorScene.h"

#include <httplib.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ray;
using namespace donut::math;

namespace
{
    Json::Value Request(int id, const std::string& method, const Json::Value& params = Json::Value(Json::objectValue))
    {
        Json::Value r(Json::objectValue);
        r["jsonrpc"] = "2.0";
        r["id"] = id;
        r["method"] = method;
        r["params"] = params;
        return r;
    }

    Json::Value Call(McpServer& server, const std::string& tool, const Json::Value& arguments = Json::Value(Json::objectValue))
    {
        Json::Value params(Json::objectValue);
        params["name"] = tool;
        params["arguments"] = arguments;
        return server.Handle(Request(7, "tools/call", params));
    }

    // A tool's text as JSON.
    Json::Value Text(const Json::Value& reply)
    {
        Json::Value out;
        Json::CharReaderBuilder reader;
        std::string error;
        std::istringstream in(reply["result"]["content"][0]["text"].asString());
        Json::parseFromStream(reader, in, &out, &error);
        return out;
    }

    const Guid kCratePrefab = Guid::Parse("6c000001a1b24c3d8e9f0a1b2c3d4e5f").value();
}

TEST_CASE("MCP: the protocol: hello, the tools' list, calls, notifications and mistakes")
{
    McpServer server;
    server.SetInstructions("Be careful.");
    server.AddTool({ "echo", "Says it back.", Json::Value(Json::objectValue), true,
        [](const Json::Value& args) { return McpResult::Text(args["say"].asString()); } });
    Json::Value hello(Json::objectValue);
    hello["protocolVersion"] = "2025-03-26";
    hello["clientInfo"]["name"] = "test-agent";
    hello["clientInfo"]["version"] = "1.0";
    const Json::Value init = server.Handle(Request(1, "initialize", hello));
    CHECK(init["id"].asInt() == 1);
    CHECK(init["result"]["protocolVersion"].asString() == "2025-03-26");   // (the client's, known)
    CHECK(init["result"]["serverInfo"]["name"].asString() == "RayEngine");
    CHECK(init["result"]["capabilities"].isMember("tools"));
    CHECK(init["result"]["instructions"].asString() == "Be careful.");
    CHECK(server.Connections() == 1);
    CHECK(server.LastClient() == "test-agent 1.0");
    hello["protocolVersion"] = "1999-01-01";
    CHECK(server.Handle(Request(2, "initialize", hello))["result"]["protocolVersion"].asString() == McpServer::kLatestProtocol);

    Json::Value note(Json::objectValue);
    note["jsonrpc"] = "2.0";
    note["method"] = "notifications/initialized";
    CHECK(server.Handle(note).isNull());

    const Json::Value list = server.Handle(Request(3, "tools/list"));
    REQUIRE(list["result"]["tools"].size() == 1);
    CHECK(list["result"]["tools"][0]["name"].asString() == "echo");
    CHECK(list["result"]["tools"][0]["inputSchema"]["type"].asString() == "object");
    CHECK(list["result"]["tools"][0]["annotations"]["readOnlyHint"].asBool());

    Json::Value args(Json::objectValue);
    args["say"] = "hi";
    const Json::Value echoed = Call(server, "echo", args);
    CHECK(echoed["result"]["content"][0]["text"].asString() == "hi");
    CHECK_FALSE(echoed["result"]["isError"].asBool());
    CHECK(Call(server, "nope")["error"]["code"].asInt() == -32602);
    CHECK(server.Handle(Request(4, "resources/list"))["error"]["code"].asInt() == -32601);
    CHECK(server.Handle(Json::Value("junk"))["error"]["code"].asInt() == -32600);
    CHECK(server.Handle(Request(5, "ping"))["result"].isObject());

    // A batch: the requests answered, the notification not.
    Json::Value batch(Json::arrayValue);
    batch.append(Request(10, "ping"));
    batch.append(note);
    batch.append(Request(11, "tools/list"));
    const Json::Value replies = server.Handle(batch);
    REQUIRE(replies.isArray());
    CHECK(replies.size() == 2);
}

TEST_CASE("MCP: the reading tools on a scene (objects, an object's components, assets missing, the reference, the Console)")
{
    SceneWorld world;
    SceneDocument document{ world };
    PrefabFileData crate;
    PrefabEntityData root;
    root.id = "c0ffee00";
    root.name = "Crate";
    ComponentData box{ "Collider#7a01" };
    box.fields["size"] = Json::Value(Json::arrayValue);
    for (int i = 0; i < 3; ++i)
        box.fields["size"].append(2.0);
    root.components = { box, ComponentData{ "Rigidbody#7a02" } };
    crate.entities.push_back(root);
    document.SetPrefab(kCratePrefab, "Prefabs/Crate.prefab", crate);
    const flecs::entity a = document.AddInstance(kCratePrefab, float3(1.f, 2.f, 3.f));
    const flecs::entity b = document.AddInstance(kCratePrefab, float3(0.f), float3(0.f, 90.f, 0.f), float3(1.f), document.AddressOf(a), "Lid");
    world.UpdateTransforms();

    McpServer server;
    McpContext context;
    context.document = [&]() -> SceneDocument* { return &document; };
    context.scenePath = [] { return std::string("Scenes/Test.scene"); };
    context.selection = [&] { return std::vector<std::string>{ document.AddressOf(b) }; };
    context.console = [] {
        std::vector<ConsoleLog::Message> m(3);
        m[0].text = "hello";
        m[1].level = ConsoleLog::Level::Warning;
        m[1].text = "careful";
        m[2].level = ConsoleLog::Level::Error;
        m[2].text = "broken";
        return m;
    };
    context.playing = [] { return false; };
    AddSceneTools(server, context);

    const Json::Value scene = Text(Call(server, "get_scene"));
    CHECK(scene["scene"].asString() == "Scenes/Test.scene");
    CHECK(scene["instances"].asInt() == 2);
    REQUIRE(scene["objects"].size() == 1);   // (the lid is under the crate)
    CHECK(scene["objects"][0]["name"].asString() == "Crate");
    CHECK(scene["objects"][0]["prefab"].asString() == "Crate");
    REQUIRE(scene["objects"][0]["children"].size() == 1);
    CHECK(scene["objects"][0]["children"][0]["name"].asString() == "Lid");
    Json::Value shallow(Json::objectValue);
    shallow["depth"] = 0;
    CHECK(Text(Call(server, "get_scene", shallow))["objects"][0]["childCount"].asInt() == 1);

    Json::Value which(Json::objectValue);
    which["id"] = document.AddressOf(a);
    const Json::Value object = Text(Call(server, "get_object", which));
    CHECK(object["name"].asString() == "Crate");
    CHECK(object["transform"]["position"][1].asFloat() == doctest::Approx(2.f));
    bool collider = false;
    for (const Json::Value& c : object["components"])
        if (c["type"].asString() == "Collider")
        {
            collider = true;
            CHECK(c["fields"]["size"]["value"][0].asFloat() == doctest::Approx(2.f));
            CHECK(c["fields"]["shape"]["value"].asString() == "Box");
        }
    CHECK(collider);
    CHECK(object["children"].size() == 1);
    which["id"] = "nothing";
    CHECK(Call(server, "get_object", which)["result"]["isError"].asBool());

    CHECK(Text(Call(server, "get_selection"))["selection"][0].asString() == document.AddressOf(b));
    CHECK(Call(server, "list_assets")["result"]["isError"].asBool());   // (no project in this test)

    Json::Value only(Json::objectValue);
    only["component"] = "Character";
    const Json::Value reference = Text(Call(server, "get_components_reference", only));
    REQUIRE(reference["components"].size() == 1);
    CHECK(reference["components"][0]["fields"][0]["name"].asString() == "height");
    CHECK(Text(Call(server, "get_components_reference"))["components"].size() > 10);

    Json::Value warnings(Json::objectValue);
    warnings["level"] = "warning";
    const Json::Value console = Text(Call(server, "get_console", warnings));
    REQUIRE(console["messages"].size() == 2);
    CHECK(console["messages"][1]["text"].asString() == "broken");
    CHECK(Text(Call(server, "get_state"))["playing"].asBool() == false);
    CHECK(Call(server, "capture_scene_view")["result"]["isError"].asBool());   // (no Scene view here)
}

TEST_CASE("MCP: over HTTP on 127.0.0.1, answered on the thread that pumps; web pages refused")
{
    McpServer server;
    server.AddTool({ "echo", "Says it back.", Json::Value(Json::objectValue), true,
        [](const Json::Value& args) { return McpResult::Text(args["say"].asString()); } });
    McpHttp http(server);
    std::string error;
    REQUIRE_MESSAGE(http.Start(0, error), error);
    CHECK(http.Port() > 0);
    CHECK(http.Url() == "http://127.0.0.1:" + std::to_string(http.Port()) + "/mcp");

    std::atomic<bool> done{ false };
    int initStatus = 0, callStatus = 0, noteStatus = 0, webStatus = 0, getStatus = 0;
    std::string callBody;
    std::thread agent([&] {
        httplib::Client client("127.0.0.1", http.Port());
        client.set_read_timeout(10, 0);
        if (auto r = client.Post("/mcp", R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})",
                "application/json"))
            initStatus = r->status;
        if (auto r = client.Post("/mcp", R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"echo","arguments":{"say":"over http"}}})",
                "application/json"))
        {
            callStatus = r->status;
            callBody = r->body;
        }
        if (auto r = client.Post("/mcp", R"({"jsonrpc":"2.0","method":"notifications/initialized"})", "application/json"))
            noteStatus = r->status;
        httplib::Headers fromPage = { { "Origin", "http://evil.example" } };
        if (auto r = client.Post("/mcp", fromPage, R"({"jsonrpc":"2.0","id":3,"method":"ping"})", "application/json"))
            webStatus = r->status;
        if (auto r = client.Get("/mcp"))
            getStatus = r->status;
        done = true;
    });
    // The editor's frames: pumping until the agent is done.
    for (int i = 0; i < 2000 && !done; ++i)
    {
        http.Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    agent.join();
    CHECK(initStatus == 200);
    CHECK(callStatus == 200);
    CHECK(callBody.find("over http") != std::string::npos);
    CHECK(noteStatus == 202);
    CHECK(webStatus == 403);
    CHECK(getStatus == 405);
    CHECK(server.Connections() == 1);
    http.Stop();
    CHECK_FALSE(http.Running());

    // The port taken: says so.
    McpHttp first(server), second(server);
    REQUIRE(first.Start(0, error));
    CHECK_FALSE(second.Start(first.Port(), error));
    CHECK(error.find("in use") != std::string::npos);
}

TEST_CASE("MCP: the bridge (--mcp-bridge): lines in, the editor's answers out; says why when it can't reach it")
{
    const char* plain[] = { "RayEngine" };
    const char* asked[] = { "RayEngine", "--mcp-bridge" };
    const char* withPort[] = { "RayEngine", "--mcp-bridge", "40000" };
    CHECK(McpBridgePort(1, plain) == 0);
    CHECK(McpBridgePort(2, asked) == kMcpDefaultPort);
    CHECK(McpBridgePort(3, withPort) == 40000);
    CHECK(kMcpDefaultPort == McpHttp::kDefaultPort);

    // Not reached: a request is told why and what to do; a notification gets nothing; blank lines nothing.
    const McpPost unreachable = [](const std::string&, int&, std::string&) { return false; };
    const std::string failed = McpBridgeLine(R"({"jsonrpc":"2.0","id":5,"method":"tools/list"})", unreachable, 39150);
    CHECK(failed.find("\"id\":5") != std::string::npos);
    CHECK(failed.find("Connect an Agent") != std::string::npos);
    CHECK(McpBridgeLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})", unreachable, 39150).empty());
    CHECK(McpBridgeLine("   ", unreachable, 39150).empty());
    CHECK(McpBridgeLine("not json", unreachable, 39150).find("-32700") != std::string::npos);
    // The editor busy (503, plain text): passed on as an error for that request.
    const McpPost busy = [](const std::string&, int& status, std::string& reply) {
        status = 503;
        reply = "The editor is busy (loading?); try again.";
        return true;
    };
    CHECK(McpBridgeLine(R"({"jsonrpc":"2.0","id":"a","method":"ping"})", busy, 39150).find("busy") != std::string::npos);

    // Through the real thing: the editor's HTTP endpoint, pumped here; the bridge on its own thread.
    McpServer server;
    server.AddTool({ "echo", "Says it back.", Json::Value(Json::objectValue), true,
        [](const Json::Value& args) { return McpResult::Text(args["say"].asString()); } });
    McpHttp http(server);
    std::string error;
    REQUIRE_MESSAGE(http.Start(0, error), error);
    std::istringstream in(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})" "\n"
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"echo","arguments":{"say":"through the bridge"}}})" "\n");
    std::ostringstream out;
    std::atomic<bool> done{ false };
    std::thread bridge([&] {
        RunMcpBridge(http.Port(), in, out, McpHttpPoster(http.Port()));
        done = true;
    });
    for (int i = 0; i < 2000 && !done; ++i)
    {
        http.Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    bridge.join();
    http.Stop();
    // Two answers (the notification has none), a line each.
    std::istringstream lines(out.str());
    std::string first, second, third;
    std::getline(lines, first);
    std::getline(lines, second);
    CHECK_FALSE(std::getline(lines, third));
    CHECK(first.find("\"id\":1") != std::string::npos);
    CHECK(first.find("protocolVersion") != std::string::npos);
    CHECK(second.find("through the bridge") != std::string::npos);
}

TEST_CASE("MCP: the desktop app's config: the editor's entry added, everything else kept; a broken file left alone")
{
    std::string config;
    std::string error;
    REQUIRE(AddToDesktopAppConfig(config, "C:\\Ray\\RayEngine.exe", 39150, error));
    CHECK(config.find("\"mcpServers\"") != std::string::npos);
    CHECK(config.find("--mcp-bridge") != std::string::npos);
    CHECK(config.find("39150") != std::string::npos);

    config = R"({ "mcpServers": { "files": { "command": "npx" } }, "theme": "dark" })";
    REQUIRE(AddToDesktopAppConfig(config, "/opt/ray/RayEngine", 40000, error));
    CHECK(config.find("\"files\"") != std::string::npos);   // (its other servers and settings kept)
    CHECK(config.find("\"theme\"") != std::string::npos);
    CHECK(config.find("40000") != std::string::npos);
    const std::string once = config;
    REQUIRE(AddToDesktopAppConfig(config, "/opt/ray/RayEngine", 40000, error));
    CHECK(config == once);   // (added again: the same file)

    std::string broken = "{ not json";
    CHECK_FALSE(AddToDesktopAppConfig(broken, "/opt/ray/RayEngine", 39150, error));
    CHECK(broken == "{ not json");
    CHECK(DesktopAppEntry("/opt/ray/RayEngine", 39150).rfind("\"rayengine\": {", 0) == 0);
}

TEST_CASE("MCP: the desktop app's config file: in Claude-Data\\claude_<id> when the app has one, else the older place")
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "rayengine-desktop-config-test";
    fs::remove_all(root);
    const fs::path local = root / "Local", roaming = root / "Roaming";
    fs::create_directories(local);
    CHECK(DesktopAppConfigPathIn(local.string(), roaming.string()) == (roaming / "Claude" / "claude_desktop_config.json").string());
    CHECK(DesktopAppConfigPathIn("", "").empty());

    const fs::path folder = local / "Claude-Data" / "claude_pzs8sxrjxfjjc";   // (the id differs per install)
    fs::create_directories(folder);
    fs::create_directories(local / "Claude-Data" / "other");
    const std::string expected = (folder / "claude_desktop_config.json").string();
    CHECK(DesktopAppConfigPathIn(local.string(), roaming.string()) == expected);   // (no file yet: the folder's)
    std::ofstream(folder / "claude_desktop_config.json") << "{}";
    CHECK(DesktopAppConfigPathIn(local.string(), roaming.string()) == expected);
    fs::remove_all(root);
}

TEST_CASE("MCP: pictures as JPEG, scaled down to a width, never up")
{
    std::vector<uint8_t> rgba(8 * 4 * 4, 0);
    for (size_t i = 0; i < rgba.size(); i += 4)
        rgba[i] = 255;   // (red)
    std::vector<unsigned char> jpeg;
    int w = 0, h = 0;
    REQUIRE(EncodeJpeg(rgba.data(), 8, 4, 8 * 4, 4, 85, jpeg, w, h));
    CHECK(w == 4);
    CHECK(h == 2);
    REQUIRE(jpeg.size() > 4);
    CHECK(jpeg[0] == 0xFF);
    CHECK(jpeg[1] == 0xD8);
    REQUIRE(EncodeJpeg(rgba.data(), 8, 4, 8 * 4, 1000, 85, jpeg, w, h));
    CHECK(w == 8);
    CHECK_FALSE(EncodeJpeg(nullptr, 8, 4, 32, 4, 85, jpeg, w, h));
    CHECK(Base64({ 'M', 'a', 'n' }) == "TWFu");
    CHECK(Base64({ 'M', 'a' }) == "TWE=");
    CHECK(Base64({ 'M' }) == "TQ==");
}

TEST_CASE("MCP: the changing tools run the editor's commands, each an undo step named for the agent (agents A3)")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    std::string blocked;
    bool playing = false;
    int saveAsked = 0;
    McpServer server;
    EditContext context;
    context.scene = [&]() -> EditorScene* { return &scene; };
    context.editBlocked = [&] { return blocked; };
    context.execute = [&](std::unique_ptr<Command> command) { return history.Execute(std::move(command), scene); };
    context.playing = [&] { return playing; };
    context.setPlaying = [&](bool play, std::string&) {
        playing = play;
        return true;
    };
    context.requestSave = [&](std::string&) {
        ++saveAsked;
        return true;
    };
    AddEditTools(server, context);
    for (const McpTool& tool : server.Tools())
        CHECK_FALSE(tool.readOnly);

    // A light, made as Hierarchy > Create does.
    Json::Value make(Json::objectValue);
    make["name"] = "Lamp";
    make["component"] = "PointLight";
    const Json::Value made = Text(Call(server, "create_object", make));
    const std::string lamp = made["id"].asString();
    REQUIRE(document.Find(lamp));
    REQUIRE(history.NextUndo());
    CHECK(history.NextUndo()->Name() == "Agent: Create Lamp");
    CHECK(history.NextUndo()->Describe()["by"].asString() == "agent");

    // Moved, a field set, a Collider added and its size set, renamed, switched off.
    Json::Value move(Json::objectValue);
    move["id"] = lamp;
    move["position"] = Json::Value(Json::arrayValue);
    for (float v : { 1.f, 2.f, 3.f })
        move["position"].append(v);
    CHECK_FALSE(Call(server, "set_transform", move)["result"]["isError"].asBool());
    CHECK(document.GetPlacement(document.Find(lamp)).position.z == doctest::Approx(3.f));

    Json::Value field(Json::objectValue);
    field["id"] = lamp;
    field["component"] = "PointLight";
    field["field"] = "intensity";
    field["value"] = 42.0;
    CHECK_FALSE(Call(server, "set_field", field)["result"]["isError"].asBool());
    CHECK(document.Find(lamp).get<PointLight>().intensity == doctest::Approx(42.f));
    field["value"] = "bright";   // (not a number)
    CHECK(Call(server, "set_field", field)["result"]["isError"].asBool());

    Json::Value add(Json::objectValue);
    add["id"] = lamp;
    add["component"] = "Collider";
    CHECK_FALSE(Call(server, "add_component", add)["result"]["isError"].asBool());
    CHECK(document.Find(lamp).has<Collider>());
    field["component"] = "Collider";
    field["field"] = "size";
    field["value"] = Json::Value(Json::arrayValue);
    for (float v : { 2.f, 2.f, 2.f })
        field["value"].append(v);
    CHECK_FALSE(Call(server, "set_field", field)["result"]["isError"].asBool());
    CHECK(document.Find(lamp).get<Collider>().size.x == doctest::Approx(2.f));
    add["component"] = "Nothing";
    CHECK(Call(server, "add_component", add)["result"]["isError"].asBool());

    Json::Value rename(Json::objectValue);
    rename["id"] = lamp;
    rename["name"] = "Porch Lamp";
    Call(server, "rename", rename);
    CHECK(SceneDocument::NameOf(document.Find(lamp)) == "Porch Lamp");
    Json::Value off(Json::objectValue);
    off["ids"].append(lamp);
    off["active"] = false;
    Call(server, "set_active", off);
    CHECK_FALSE(SceneDocument::IsActive(document.Find(lamp)));

    // Each was one step: undone one by one, back to before the rename.
    history.Undo(scene);
    CHECK(SceneDocument::IsActive(document.Find(lamp)));
    history.Undo(scene);
    CHECK(SceneDocument::NameOf(document.Find(lamp)) == "Lamp");

    // While the editor says no (playing, prefab mode): refused, with why.
    blocked = "The game is playing.";
    const Json::Value refused = Call(server, "set_transform", move);
    CHECK(refused["result"]["isError"].asBool());
    CHECK(refused["result"]["content"][0]["text"].asString() == "The game is playing.");
    blocked.clear();

    // Deleted, and back with undo; Play and Stop; saving asks the user.
    Json::Value del(Json::objectValue);
    del["ids"].append(lamp);
    CHECK_FALSE(Call(server, "delete_objects", del)["result"]["isError"].asBool());
    CHECK_FALSE(document.Find(lamp));
    history.Undo(scene);
    CHECK(document.Find(lamp));
    Json::Value play(Json::objectValue);
    Call(server, "play", play);
    CHECK(playing);
    play["play"] = false;
    Call(server, "play", play);
    CHECK_FALSE(playing);
    Call(server, "save_scene");
    CHECK(saveAsked == 1);
    // A prefab without an asset database: says so.
    Json::Value place(Json::objectValue);
    place["prefab"] = "Prefabs/Coin.prefab";
    CHECK(Call(server, "place_prefab", place)["result"]["isError"].asBool());
}

TEST_CASE("MCP: files (agents A4): a prefab from an object, a new material, deleting asks; only looking; what agents did")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    McpServer server;
    EditContext context;
    context.scene = [&]() -> EditorScene* { return &scene; };
    context.execute = [&](std::unique_ptr<Command> command) { return history.Execute(std::move(command), scene); };
    std::string prefabFolder, materialFolder, materialName;
    MaterialAsset made;
    std::vector<std::string> deleteAsked;
    context.createPrefab = [&](const std::string&, const std::string& folder, bool, std::string& path, std::string&) {
        prefabFolder = folder;
        path = folder + "/Lamp.prefab";
        return true;
    };
    context.createMaterial = [&](const std::string& folder, const std::string& name, const MaterialAsset& material, std::string& path,
                                 std::string&) {
        materialFolder = folder;
        materialName = name;
        made = material;
        path = folder + "/" + name + ".material";
        return true;
    };
    context.requestDelete = [&](const std::vector<std::string>& paths, std::string&) {
        deleteAsked = paths;
        return true;
    };
    AddEditTools(server, context);

    Json::Value make(Json::objectValue);
    make["name"] = "Lamp";
    make["component"] = "PointLight";
    const std::string lamp = Text(Call(server, "create_object", make))["id"].asString();

    // A prefab: the folder tidied ("Assets/" and backslashes as the user might write them).
    Json::Value prefab(Json::objectValue);
    prefab["id"] = lamp;
    prefab["folder"] = "Assets\\Prefabs\\";
    const Json::Value prefabReply = Call(server, "create_prefab", prefab);
    CHECK_FALSE(prefabReply["result"]["isError"].asBool());
    CHECK(prefabFolder == "Prefabs");
    CHECK(Text(prefabReply)["path"].asString() == "Prefabs/Lamp.prefab");
    prefab["id"] = "nobody";
    CHECK(Call(server, "create_prefab", prefab)["result"]["isError"].asBool());
    prefab["id"] = lamp;
    prefab["folder"] = "../Outside";   // (not under Assets/)
    CHECK(Call(server, "create_prefab", prefab)["result"]["isError"].asBool());

    // A material with values; a name that isn't a file name is made one.
    Json::Value material(Json::objectValue);
    material["name"] = "M_Gold?";
    material["folder"] = "Materials";
    material["properties"]["Metallic"] = 1.0;
    material["properties"]["BaseColor"] = Json::Value(Json::arrayValue);
    for (float v : { 1.f, 0.75f, 0.2f })
        material["properties"]["BaseColor"].append(v);
    CHECK_FALSE(Call(server, "create_material", material)["result"]["isError"].asBool());
    CHECK(materialName == "M_Gold_");
    CHECK(materialFolder == "Materials");
    CHECK(made.values.count("Metallic") == 1);
    CHECK(made.values.count("BaseColor") == 1);
    material["properties"] = "shiny";   // (not an object)
    CHECK(Call(server, "create_material", material)["result"]["isError"].asBool());

    // Deleting asks the user; nothing outside Assets/, not Assets itself.
    Json::Value del(Json::objectValue);
    del["paths"].append("Prefabs/Lamp.prefab");
    CHECK_FALSE(Call(server, "delete_assets", del)["result"]["isError"].asBool());
    CHECK(deleteAsked == std::vector<std::string>{ "Prefabs/Lamp.prefab" });
    del["paths"][0] = "C:/Windows";
    CHECK(Call(server, "delete_assets", del)["result"]["isError"].asBool());
    del["paths"][0] = "Assets";
    CHECK(Call(server, "delete_assets", del)["result"]["isError"].asBool());

    // Only looking: every changing tool refused with the editor's note; reading isn't affected.
    server.SetChangesAllowed(false, "Only looking.");
    const size_t steps = history.UndoCount();
    const Json::Value refused = Call(server, "create_object", make);
    CHECK(refused["result"]["isError"].asBool());
    CHECK(refused["result"]["content"][0]["text"].asString() == "Only looking.");
    CHECK(history.UndoCount() == steps);
    server.SetChangesAllowed(true);
    CHECK_FALSE(Call(server, "create_object", make)["result"]["isError"].asBool());

    // What agents did: each call, newest last, refusals with why.
    const std::deque<McpActivity>& activity = server.Activity();
    REQUIRE(activity.size() >= 3);
    CHECK(activity.back().tool == "create_object");
    CHECK(activity.back().ok);
    CHECK(activity.back().changes);
    CHECK(activity.back().arguments.find("\"Lamp\"") != std::string::npos);
    const McpActivity& before = activity[activity.size() - 2];
    CHECK_FALSE(before.ok);
    CHECK(before.error == "Only looking.");
    for (int i = 0; i < 60; ++i)
        Call(server, "rename", make);
    CHECK(server.Activity().size() == McpServer::kActivityKept);
}

TEST_CASE("MCP: an agent's asset paths stay under Assets/")
{
    std::string tidy, why;
    CHECK(AgentAssetPath("", tidy, why));
    CHECK(tidy.empty());
    CHECK(AgentAssetPath("Assets/Prefabs/Coins/", tidy, why));
    CHECK(tidy == "Prefabs/Coins");
    CHECK(AgentAssetPath("Prefabs\\Coin.prefab", tidy, why));
    CHECK(tidy == "Prefabs/Coin.prefab");
    for (const char* outside : { "../Code", "Prefabs/../../x", "/etc", "C:/Users", "Prefabs//Coin", "./Prefabs" })
        CHECK_FALSE(AgentAssetPath(outside, tidy, why));
}

TEST_CASE("MCP: do_steps runs several tools in one call, in order; it stops at the first that fails; only looking still holds")
{
    // (2026-11-26: the desktop app asks before every call, and setting up one emitter was twenty.)
    McpServer server;
    std::vector<std::string> ran;
    server.AddTool({ "look", "Reads.", Json::Value(Json::objectValue), true,
        [&](const Json::Value& args) { ran.push_back("look " + args["at"].asString()); return McpResult::Text("saw " + args["at"].asString()); } });
    server.AddTool({ "change", "Changes.", Json::Value(Json::objectValue), false,
        [&](const Json::Value& args) {
            if (args["to"].asString() == "bad")
                return McpResult::Error("can't be bad");
            ran.push_back("change " + args["to"].asString());
            return McpResult::Text("done");
        } });
    server.AddTool({ "picture", "A picture.", Json::Value(Json::objectValue), true, [&](const Json::Value&) {
            McpResult result;
            McpResult::Content image;
            image.type = "image";
            image.data = "QUJD";
            image.mimeType = "image/jpeg";
            result.content.push_back(image);
            return result;
        } });
    server.AddStepsTool();
    const Json::Value list = server.Handle(Request(1, "tools/list"));
    const Json::Value& described = list["result"]["tools"][list["result"]["tools"].size() - 1];
    CHECK(described["name"].asString() == McpServer::kStepsTool);
    CHECK_FALSE(described["annotations"]["readOnlyHint"].asBool());
    CHECK(described["inputSchema"]["required"][0].asString() == "steps");

    auto step = [](const char* tool, const char* key = nullptr, const char* value = nullptr) {
        Json::Value s(Json::objectValue);
        s["tool"] = tool;
        if (key)
            s["arguments"][key] = value;
        return s;
    };
    Json::Value args(Json::objectValue);
    args["steps"].append(step("change", "to", "red"));
    args["steps"].append(step("look", "at", "it"));
    args["steps"].append(step("picture"));
    Json::Value reply = Call(server, McpServer::kStepsTool, args);
    CHECK_FALSE(reply["result"]["isError"].asBool());
    CHECK(ran == std::vector<std::string>{ "change red", "look it" });
    // Each step's result, headed by which it was; a picture passed on with a line saying so.
    const Json::Value& content = reply["result"]["content"];
    REQUIRE(content.size() == 4);
    CHECK(content[0]["text"].asString() == "Step 1 of 3, change {\"to\":\"red\"}:\ndone");
    CHECK(content[1]["text"].asString() == "Step 2 of 3, look {\"at\":\"it\"}:\nsaw it");
    CHECK(content[2]["text"].asString() == "Step 3 of 3, picture:\ndone");
    CHECK(content[3]["type"].asString() == "image");
    // What agents did: each step by its own name, not the wrapper.
    REQUIRE(server.Activity().size() == 3);
    CHECK(server.Activity()[0].tool == "change");
    CHECK(server.Activity()[0].changes);
    CHECK(server.Activity()[2].tool == "picture");

    // A step fails: those before it stay done, those after aren't run.
    ran.clear();
    args["steps"] = Json::Value(Json::arrayValue);
    args["steps"].append(step("change", "to", "blue"));
    args["steps"].append(step("change", "to", "bad"));
    args["steps"].append(step("change", "to", "green"));
    reply = Call(server, McpServer::kStepsTool, args);
    CHECK(reply["result"]["isError"].asBool());
    CHECK(ran == std::vector<std::string>{ "change blue" });
    const Json::Value& failed = reply["result"]["content"];
    CHECK(failed[1]["text"].asString().find("can't be bad") != std::string::npos);
    CHECK(failed[failed.size() - 1]["text"].asString() == "Stopped at step 2: the 1 before it are done, the 1 after it were not run.");

    // A step fails after a picture was taken: not marked as an error, or the agent's app would show
    // only the text and the picture would be lost; it says first and last that it stopped.
    ran.clear();
    args["steps"] = Json::Value(Json::arrayValue);
    args["steps"].append(step("picture"));
    args["steps"].append(step("change", "to", "bad"));
    args["steps"].append(step("change", "to", "green"));
    reply = Call(server, McpServer::kStepsTool, args);
    CHECK_FALSE(reply["result"]["isError"].asBool());
    CHECK(ran.empty());
    const Json::Value& kept = reply["result"]["content"];
    CHECK(kept[0]["text"].asString() == "Stopped at step 2: the 1 before it are done, the 1 after it were not run.");
    CHECK(kept[kept.size() - 1]["text"].asString() == kept[0]["text"].asString());
    bool picture = false;
    for (const Json::Value& one : kept)
        picture = picture || one["type"].asString() == "image";
    CHECK(picture);

    // Mistakes: no steps, an unknown tool, itself as a step, too many.
    CHECK(Call(server, McpServer::kStepsTool)["result"]["isError"].asBool());
    args["steps"] = Json::Value(Json::arrayValue);
    args["steps"].append(step("nope"));
    CHECK(Call(server, McpServer::kStepsTool, args)["result"]["content"][0]["text"].asString().find("no tool named \"nope\"") != std::string::npos);
    args["steps"][0] = step(McpServer::kStepsTool);
    CHECK(Call(server, McpServer::kStepsTool, args)["result"]["content"][0]["text"].asString().find("can't be do_steps itself") != std::string::npos);
    args["steps"] = Json::Value(Json::arrayValue);
    for (size_t i = 0; i < McpServer::kMostSteps + 1; ++i)
        args["steps"].append(step("look", "at", "it"));
    CHECK(Call(server, McpServer::kStepsTool, args)["result"]["isError"].asBool());

    // Only looking: the reading steps run, a changing one is refused, by its own rule.
    ran.clear();
    server.SetChangesAllowed(false, "Only looking.");
    args["steps"] = Json::Value(Json::arrayValue);
    args["steps"].append(step("look", "at", "it"));
    args["steps"].append(step("change", "to", "red"));
    reply = Call(server, McpServer::kStepsTool, args);
    CHECK(reply["result"]["isError"].asBool());
    CHECK(ran == std::vector<std::string>{ "look it" });
    CHECK(reply["result"]["content"][1]["text"].asString().find("Only looking.") != std::string::npos);
}

TEST_CASE("MCP: a picture waits for frames, alone or as a step: the steps before it run once, the ones after once it's taken")
{
    // (the author's agentTest, 2026-11-26: a picture as the last step of a batch showed the scene from
    // before the batch. It waited before the batch ran, not before the picture.)
    McpServer server;
    std::vector<std::string> ran;
    int frames = 0, askedAtFrame = 0;
    server.AddTool({ "change", "Changes.", Json::Value(Json::objectValue), false,
        [&](const Json::Value& args) { ran.push_back("change " + args["to"].asString()); return McpResult::Text("done"); } });
    server.AddTool({ "capture_scene_view", "A picture.", Json::Value(Json::objectValue), true,
        [&](const Json::Value&) { ran.push_back("picture at frame " + std::to_string(frames)); return McpResult::Text("a picture"); } });
    server.AddStepsTool();
    server.SetWait("capture_scene_view", [&](bool first) {
        if (first)
            askedAtFrame = frames;
        return frames >= askedAtFrame + 3;   // (three frames drawn since it was reached)
    });
    auto step = [](const char* tool, const char* to = nullptr) {
        Json::Value s(Json::objectValue);
        s["tool"] = tool;
        if (to)
            s["arguments"]["to"] = to;
        return s;
    };
    Json::Value args(Json::objectValue);
    args["steps"].append(step("change", "red"));
    args["steps"].append(step("capture_scene_view"));
    args["steps"].append(step("change", "blue"));
    args["steps"].append(step("capture_scene_view"));
    Json::Value reply;
    int handed = 0;
    for (; handed < 20; ++handed)
    {
        reply = Call(server, McpServer::kStepsTool, args);
        if (!server.TakePending())
            break;
        ++frames;   // (the editor draws a frame, then hands the same call in again)
    }
    CHECK(ran == std::vector<std::string>{ "change red", "picture at frame 3", "change blue", "picture at frame 6" });
    CHECK(handed == 6);
    CHECK_FALSE(reply["result"]["isError"].asBool());
    REQUIRE(reply["result"]["content"].size() == 4);
    CHECK(reply["result"]["content"][1]["text"].asString() == "Step 2 of 4, capture_scene_view:\na picture");
    CHECK(server.Activity().size() == 4);   // (each step once)

    // Alone: the same wait.
    ran.clear();
    for (handed = 0; handed < 20; ++handed)
    {
        reply = Call(server, "capture_scene_view");
        if (!server.TakePending())
            break;
        ++frames;
    }
    CHECK(handed == 3);
    CHECK(ran.size() == 1);
    CHECK(reply["result"]["content"][0]["text"].asString() == "a picture");

    // Over HTTP: the call stays first in line while it waits, then is answered.
    McpHttp http(server);
    std::string error;
    REQUIRE_MESSAGE(http.Start(0, error), error);
    std::atomic<bool> done{ false };
    std::string body;
    std::thread agent([&] {
        httplib::Client client("127.0.0.1", http.Port());
        client.set_read_timeout(10, 0);
        if (auto r = client.Post("/mcp", R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"capture_scene_view"}})", "application/json"))
            body = r->body;
        done = true;
    });
    ran.clear();
    for (int i = 0; i < 2000 && !done; ++i)
    {
        http.Pump();
        ++frames;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    agent.join();
    CHECK(ran.size() == 1);
    CHECK(body.find("a picture") != std::string::npos);
    http.Stop();
}

TEST_CASE("MCP: do_steps: a later step uses the id an earlier one gave, as \"$n\"")
{
    // (the author's agentTest: a lamp made and then moved took two calls, the id known only after the first.)
    McpServer server;
    std::vector<std::string> moved;
    int made = 0;
    server.AddTool({ "create_object", "Makes one.", Json::Value(Json::objectValue), false, [&](const Json::Value&) {
            Json::Value out(Json::objectValue);
            out["done"] = "Create";
            out["id"] = "obj" + std::to_string(++made);
            return McpResult::Json(out);
        } });
    server.AddTool({ "move", "Moves them.", Json::Value(Json::objectValue), false, [&](const Json::Value& args) {
            if (args["id"].isString())
                moved.push_back(args["id"].asString());
            for (const Json::Value& id : args["ids"])
                moved.push_back(id.asString());
            return McpResult::Text("done");
        } });
    server.AddStepsTool();
    auto step = [](const char* tool) {
        Json::Value s(Json::objectValue);
        s["tool"] = tool;
        return s;
    };
    Json::Value args(Json::objectValue);
    args["steps"].append(step("create_object"));
    args["steps"].append(step("create_object"));
    Json::Value one = step("move");
    one["arguments"]["id"] = "$2";
    args["steps"].append(one);
    Json::Value both = step("move");
    both["arguments"]["ids"].append("$1");
    both["arguments"]["ids"].append("$2");
    both["arguments"]["ids"].append("$100 is a price, not a step");   // (only a whole "$n" is a reference)
    args["steps"].append(both);
    Json::Value reply = Call(server, McpServer::kStepsTool, args);
    CHECK_FALSE(reply["result"]["isError"].asBool());
    CHECK(moved == std::vector<std::string>{ "obj2", "obj1", "obj2", "$100 is a price, not a step" });
    // The heading shows the id it stood for.
    CHECK(reply["result"]["content"][2]["text"].asString().find("move {\"id\":\"obj2\"}") != std::string::npos);

    // A step that gave no id, a later step, or itself: said, and it stops there.
    for (const char* bad : { "$3", "$4", "$9", "$0" })
    {
        CAPTURE(bad);
        moved.clear();
        args["steps"] = Json::Value(Json::arrayValue);
        args["steps"].append(step("create_object"));
        args["steps"].append(step("create_object"));
        args["steps"].append(step("move"));
        Json::Value wrong = step("move");
        wrong["arguments"]["id"] = bad;
        args["steps"].append(wrong);
        reply = Call(server, McpServer::kStepsTool, args);
        CHECK(reply["result"]["isError"].asBool());
        CHECK(moved.empty());
        CHECK(reply["result"]["content"][3]["text"].asString().find("isn't an earlier step whose result has an id") != std::string::npos);
    }
}

TEST_CASE("MCP: the Scene view's camera: where it is, put somewhere, put on objects; refused with the editor's reason")
{
    // (the author's agentTest: what the agent made was out of view, and it had no way to look at it but
    // to add a Camera and press Play.)
    McpServer server;
    McpContext context;
    float3 at(1.f, 2.f, 3.f), forward(0.f, 0.f, 1.f);
    std::vector<std::string> framed;
    bool playing = false;
    context.view = [&](float3& position, float3& way, std::string&) {
        position = at;
        way = forward;
        return true;
    };
    context.setView = [&](const float3& position, const float3& lookAt, std::string& why) {
        if (playing)
        {
            why = "The game is playing.";
            return false;
        }
        at = position;
        forward = normalize(lookAt - position);
        return true;
    };
    context.frame = [&](const std::vector<std::string>& ids, std::string&) {
        framed = ids;
        return true;
    };
    AddSceneTools(server, context);
    Json::Value view = Text(Call(server, "get_view"));
    CHECK(view["position"][1].asFloat() == 2.f);
    CHECK(view["forward"][2].asFloat() == 1.f);

    Json::Value args(Json::objectValue);
    for (float v : { 0.f, 5.f, -10.f })
        args["position"].append(v);
    for (float v : { 0.f, 5.f, 0.f })
        args["look_at"].append(v);
    CHECK_FALSE(Call(server, "set_view", args)["result"]["isError"].asBool());
    CHECK(at.z == -10.f);
    CHECK(forward.z == doctest::Approx(1.f));
    // Mistakes: no point, the camera's own place; and the editor's reason passed on.
    CHECK(Call(server, "set_view")["result"]["isError"].asBool());
    args["look_at"] = args["position"];
    CHECK(Call(server, "set_view", args)["result"]["content"][0]["text"].asString().find("away from it") != std::string::npos);
    args["look_at"][2] = 0.0;
    playing = true;
    CHECK(Call(server, "set_view", args)["result"]["content"][0]["text"].asString() == "The game is playing.");

    Json::Value ids(Json::objectValue);
    ids["ids"].append("a1");
    ids["ids"].append("b2");
    CHECK(Text(Call(server, "frame_objects", ids))["done"].asString() == "Framed 2");
    CHECK(framed == std::vector<std::string>{ "a1", "b2" });
    CHECK(Text(Call(server, "frame_objects"))["done"].asString() == "Framed the scene");
    CHECK(framed.empty());
    // Looking, not changing: allowed while the user lets agents only look.
    for (const McpTool& tool : server.Tools())
        if (tool.name == "get_view" || tool.name == "set_view" || tool.name == "frame_objects")
            CHECK(tool.readOnly);
}
