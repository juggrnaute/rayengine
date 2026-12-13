// RayEngine - the MCP server's transport (agents plan A2): HTTP on this machine only (127.0.0.1),
// MCP's "streamable HTTP" with plain JSON replies: an agent POSTs a JSON-RPC message to /mcp and gets
// the reply in the response. Requests from web pages are refused (a browser sends an Origin; an
// agent doesn't), so a site open in a browser can't reach the editor. The server's thread only
// carries messages: each waits for the main thread's Pump, which runs the tools where the scene can
// be read safely. No GPU, so it is tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "agents/McpServer.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace httplib
{
    class Server;
}

namespace ray
{
    class McpHttp
    {
    public:
        static constexpr int kDefaultPort = 39150;

        explicit McpHttp(McpServer& server);
        ~McpHttp();
        McpHttp(const McpHttp&) = delete;
        McpHttp& operator=(const McpHttp&) = delete;

        // Listens on 127.0.0.1:`port` (0: any free port; Port() says which). False with `error` if
        // it can't (the port taken by another program).
        bool Start(int port, std::string& error);
        void Stop();
        [[nodiscard]] bool Running() const { return m_server_ != nullptr; }
        [[nodiscard]] int Port() const { return m_port; }
        // The address an agent connects to: "http://127.0.0.1:39150/mcp".
        [[nodiscard]] std::string Url() const;

        // Runs the messages waiting (on the calling thread: the editor's main one, each frame), at
        // most `budget` of them.
        // A call the server leaves unfinished (McpServer::TakePending: a picture waiting for frames to be
        // drawn) stays first in line, and is handed in again by the next Pump.
        void Pump(int budget = 16);

    private:
        struct Pending
        {
            Json::Value message;
            Json::Value reply;
            bool done = false;
        };
        // From the server's thread: hands the message to Pump and waits for its reply (or gives up).
        bool Exchange(const Json::Value& message, Json::Value& reply);

        McpServer& m_server;
        std::unique_ptr<httplib::Server> m_server_;
        std::thread m_thread;
        int m_port = 0;
        std::mutex m_mutex;
        std::condition_variable m_answered;
        std::deque<std::shared_ptr<Pending>> m_queue;
    };
}
