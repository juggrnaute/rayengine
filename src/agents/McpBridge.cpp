// RayEngine - the agent connection over a program's input and output (McpBridge.h).
// Copyright (c) 2026 RayEngine contributors.

#include "agents/McpBridge.h"

#include <httplib.h>
#include <json/json.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <sstream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace ray
{
    namespace
    {
        std::string OneLine(const Json::Value& value)
        {
            Json::StreamWriterBuilder writer;
            writer["indentation"] = "";
            return Json::writeString(writer, value);
        }

        std::string Failure(const Json::Value& id, int code, const std::string& message)
        {
            Json::Value failure(Json::objectValue);
            failure["jsonrpc"] = "2.0";
            failure["id"] = id;
            failure["error"]["code"] = code;
            failure["error"]["message"] = message;
            return OneLine(failure);
        }
    }

    int McpBridgePort(int argc, const char* const* argv)
    {
        for (int i = 1; i < argc; ++i)
            if (std::strcmp(argv[i], "--mcp-bridge") == 0)
            {
                if (i + 1 < argc)
                {
                    char* end = nullptr;
                    const long port = std::strtol(argv[i + 1], &end, 10);
                    if (end && *end == '\0' && port >= 1 && port <= 65535)
                        return int(port);
                }
                return kMcpDefaultPort;
            }
        return 0;
    }

    std::string McpBridgeLine(const std::string& line, const McpPost& post, int port)
    {
        if (line.find_first_not_of(" \t\r\n") == std::string::npos)
            return {};
        // Its id, to answer a request the editor can't (none: a notification, which gets no answer).
        Json::Value message;
        {
            Json::CharReaderBuilder reader;
            std::string error;
            std::istringstream in(line);
            if (!Json::parseFromStream(reader, in, &message, &error))
                return Failure(Json::Value(), -32700, "not JSON: " + error);
        }
        const bool request = message.isObject() && message.isMember("id");
        const Json::Value id = request ? message["id"] : Json::Value();
        int status = 0;
        std::string reply;
        if (!post || !post(line, status, reply))
            return request ? Failure(id, -32000, "RayEngine's editor isn't answering at http://127.0.0.1:" + std::to_string(port)
                                                  + "/mcp. Open the project in the editor, then Help > Connect an Agent > Let agents connect "
                                                    "to this project (and check the Port matches).")
                           : std::string();
        if (status == 202 || reply.empty())
            return {};
        if (status >= 400 || (reply.front() != '{' && reply.front() != '['))
            return request ? Failure(id, -32000, "The editor said: " + reply) : std::string();
        // (One line: the editor writes no line breaks, but a message must never span two.)
        for (char& c : reply)
            if (c == '\n' || c == '\r')
                c = ' ';
        return reply;
    }

    int RunMcpBridge(int port, std::istream& in, std::ostream& out, const McpPost& post)
    {
        std::string line;
        while (std::getline(in, line))
        {
            const std::string answer = McpBridgeLine(line, post, port);
            if (!answer.empty())
                out << answer << '\n' << std::flush;
        }
        return 0;
    }

    namespace
    {
        Json::Value DesktopAppServer(const std::string& program, int port)
        {
            Json::Value server(Json::objectValue);
            server["command"] = program;
            server["args"] = Json::Value(Json::arrayValue);
            server["args"].append("--mcp-bridge");
            server["args"].append(std::to_string(port));
            return server;
        }
    }

    std::string DesktopAppEntry(const std::string& program, int port)
    {
        return "\"rayengine\": " + OneLine(DesktopAppServer(program, port));
    }

    bool AddToDesktopAppConfig(std::string& config, const std::string& program, int port, std::string& error)
    {
        Json::Value root(Json::objectValue);
        if (config.find_first_not_of(" \t\r\n") != std::string::npos)
        {
            Json::CharReaderBuilder reader;
            std::istringstream in(config);
            std::string parseError;
            if (!Json::parseFromStream(reader, in, &root, &parseError) || !root.isObject())
            {
                error = "its config file isn't valid JSON, so it was left alone: " + parseError;
                return false;
            }
        }
        if (!root["mcpServers"].isObject())
            root["mcpServers"] = Json::Value(Json::objectValue);
        root["mcpServers"]["rayengine"] = DesktopAppServer(program, port);
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "  ";
        config = Json::writeString(writer, root) + "\n";
        return true;
    }

    std::string DesktopAppConfigPathIn(const std::string& localAppData, const std::string& appData)
    {
        // the author's install (2026-11-23) read its config from Claude-Data\claude_<id>\ and never saw the one
        // in %APPDATA%\Claude, so the app showed "No servers added".
        namespace fs = std::filesystem;
        const char* name = "claude_desktop_config.json";
        if (!localAppData.empty())
        {
            std::error_code ec;
            fs::path withConfig, anyFolder;
            fs::file_time_type withConfigTime{}, anyFolderTime{};
            for (const fs::directory_entry& entry : fs::directory_iterator(fs::path(localAppData) / "Claude-Data", ec))
            {
                if (!entry.is_directory(ec) || entry.path().filename().string().rfind("claude_", 0) != 0)
                    continue;
                const fs::path config = entry.path() / name;
                if (fs::exists(config, ec))
                {
                    const fs::file_time_type time = fs::last_write_time(config, ec);
                    if (withConfig.empty() || time > withConfigTime)
                        withConfig = config, withConfigTime = time;
                }
                const fs::file_time_type time = fs::last_write_time(entry.path(), ec);
                if (anyFolder.empty() || time > anyFolderTime)
                    anyFolder = config, anyFolderTime = time;
            }
            if (!withConfig.empty())
                return withConfig.string();
            if (!anyFolder.empty())
                return anyFolder.string();
        }
        if (!appData.empty())
            return (fs::path(appData) / "Claude" / name).string();
        return {};
    }

    std::string DesktopAppConfigPath()
    {
#if defined(_WIN32)
        const char* local = std::getenv("LOCALAPPDATA");
        const char* roaming = std::getenv("APPDATA");
        return DesktopAppConfigPathIn(local ? local : "", roaming ? roaming : "");
#elif defined(__APPLE__)
        if (const char* home = std::getenv("HOME"); home && *home)
            return std::string(home) + "/Library/Application Support/Claude/claude_desktop_config.json";
#endif
        return {};
    }

    McpPost McpHttpPoster(int port)
    {
        auto client = std::make_shared<httplib::Client>("127.0.0.1", port);
        client->set_connection_timeout(3, 0);
        client->set_read_timeout(600, 0);   // (a build or a long Play can take a while to answer)
        client->set_keep_alive(true);
        return [client](const std::string& body, int& status, std::string& reply) {
            const httplib::Headers headers = { { "Accept", "application/json, text/event-stream" } };
            const httplib::Result result = client->Post("/mcp", headers, body, "application/json");
            if (!result)
                return false;
            status = result->status;
            reply = result->body;
            return true;
        };
    }

    int RunMcpBridge(int port)
    {
#ifdef _WIN32
        // (Lines end in \n alone, as the agent writes them.)
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        return RunMcpBridge(port, std::cin, std::cout, McpHttpPoster(port));
    }
}
