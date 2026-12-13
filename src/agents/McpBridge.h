// RayEngine - the editor's agent connection for agents that start their tools as programs and talk to
// them over the program's input and output (MCP's stdio transport), such as the Claude desktop app,
// rather than over HTTP (docs/plans/agents.md, "The desktop app"; 2026-11-23). `RayEngine
// --mcp-bridge [port]` runs as that program: each message read from its input is passed on to the
// editor already running at http://127.0.0.1:port/mcp (agents/McpHttp), and the editor's answer
// written to its output, one message a line. It opens no window and loads nothing else.
//
// No GPU, so it is tested (tests/McpTests.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <functional>
#include <iosfwd>
#include <string>

namespace ray
{
    inline constexpr int kMcpDefaultPort = 39150;   // (McpHttp::kDefaultPort: a test keeps them the same)

    // The port after --mcp-bridge (kMcpDefaultPort without one); 0 when it isn't asked for.
    int McpBridgePort(int argc, const char* const* argv);

    // Sends a message's body to the editor: true with its HTTP status and body, false if the editor
    // can't be reached.
    using McpPost = std::function<bool(const std::string& body, int& status, std::string& reply)>;

    // One line read: what to write back (one line, without its end), or "" for nothing (a notification
    // the editor took, or a blank line). When the editor can't be reached or refuses, a request gets a
    // JSON-RPC error saying why and what to do.
    std::string McpBridgeLine(const std::string& line, const McpPost& post, int port);

    // Reads lines from `in` until it ends, writing answers to `out` (flushed after each). Returns the exit code.
    int RunMcpBridge(int port, std::istream& in, std::ostream& out, const McpPost& post);
    // The Claude desktop app's entry for the editor: "rayengine", starting `program` (this editor's
    // path) with --mcp-bridge `port`, as a line of its config's "mcpServers".
    std::string DesktopAppEntry(const std::string& program, int port);
    // `config` (the desktop app's config file's text; "" when it has none yet) with that entry set,
    // everything else in it kept. False, with why, if the text isn't a JSON object (it's left alone).
    bool AddToDesktopAppConfig(std::string& config, const std::string& program, int port, std::string& error);
    // Where the desktop app keeps its config file on this computer; empty where it has none (Linux).
    std::string DesktopAppConfigPath();
    // On Windows, given %LOCALAPPDATA% and %APPDATA%: newer installs keep the config in
    // <local>\Claude-Data\claude_<id>\ (the newest such folder with one, else the newest such folder);
    // older ones in <appData>\Claude\. Empty when both are empty.
    std::string DesktopAppConfigPathIn(const std::string& localAppData, const std::string& appData);

    // Posting to the editor over HTTP at 127.0.0.1:port.
    McpPost McpHttpPoster(int port);
    // RunMcpBridge on the program's own input and output, posting with McpHttpPoster.
    int RunMcpBridge(int port);
}
