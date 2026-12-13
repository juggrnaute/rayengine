// RayEngine - the MCP server's transport.
// Copyright (c) 2026 RayEngine contributors.

#include "agents/McpHttp.h"

#include <httplib.h>

#include <algorithm>
#include <chrono>
#include <sstream>

namespace ray
{
    McpHttp::McpHttp(McpServer& server) : m_server(server) {}

    McpHttp::~McpHttp()
    {
        Stop();
    }

    std::string McpHttp::Url() const
    {
        return "http://127.0.0.1:" + std::to_string(m_port) + "/mcp";
    }

    bool McpHttp::Start(int port, std::string& error)
    {
        Stop();
        auto server = std::make_unique<httplib::Server>();
        // One listener a port: a second editor (or another program) on the same port is told it's in
        // use, instead of the two sharing requests (httplib's default lets them, on Linux) or one
        // taking the other's (Windows' plain reuse).
        server->set_socket_options([](socket_t sock) {
#ifdef _WIN32
            httplib::set_socket_opt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
            httplib::set_socket_opt(sock, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
        });
        server->Post("/mcp", [this](const httplib::Request& request, httplib::Response& response) {
            // Not from a web page (DNS rebinding: a site pretending to be 127.0.0.1).
            if (request.has_header("Origin"))
            {
                const std::string origin = request.get_header_value("Origin");
                if (origin.rfind("http://127.0.0.1", 0) != 0 && origin.rfind("http://localhost", 0) != 0)
                {
                    response.status = 403;
                    response.set_content("Requests from web pages aren't accepted.", "text/plain");
                    return;
                }
            }
            Json::Value message;
            Json::CharReaderBuilder reader;
            std::string parseError;
            std::istringstream in(request.body);
            if (!Json::parseFromStream(reader, in, &message, &parseError))
            {
                Json::Value failure(Json::objectValue);
                failure["jsonrpc"] = "2.0";
                failure["id"] = Json::Value();
                failure["error"]["code"] = -32700;
                failure["error"]["message"] = "not JSON: " + parseError;
                response.status = 400;
                response.set_content(Json::writeString(Json::StreamWriterBuilder(), failure), "application/json");
                return;
            }
            Json::Value reply;
            if (!Exchange(message, reply))
            {
                response.status = 503;
                response.set_content("The editor is busy (loading?); try again.", "text/plain");
                return;
            }
            if (reply.isNull())
            {
                response.status = 202;   // (a notification: accepted, nothing to say)
                return;
            }
            Json::StreamWriterBuilder writer;
            writer["indentation"] = "";
            response.set_content(Json::writeString(writer, reply), "application/json");
        });
        // No stream of server messages (MCP lets a server say no to GET).
        server->Get("/mcp", [](const httplib::Request&, httplib::Response& response) {
            response.status = 405;
            response.set_header("Allow", "POST");
        });
        server->Delete("/mcp", [](const httplib::Request&, httplib::Response& response) { response.status = 200; });
        int bound = port;
        if (port == 0)
            bound = server->bind_to_any_port("127.0.0.1");
        else if (!server->bind_to_port("127.0.0.1", port))
            bound = -1;
        if (bound <= 0)
        {
            error = "port " + std::to_string(port) + " on 127.0.0.1 is in use by another program (choose another)";
            return false;
        }
        m_port = bound;
        m_server_ = std::move(server);
        m_thread = std::thread([this] { m_server_->listen_after_bind(); });
        return true;
    }

    void McpHttp::Stop()
    {
        if (m_server_)
        {
            m_server_->stop();
            {
                // Waiting requests answered (with nothing): their threads end.
                std::lock_guard<std::mutex> lock(m_mutex);
                for (const auto& pending : m_queue)
                    pending->done = true;
                m_queue.clear();
            }
            m_answered.notify_all();
        }
        if (m_thread.joinable())
            m_thread.join();
        m_server_.reset();
    }

    bool McpHttp::Exchange(const Json::Value& message, Json::Value& reply)
    {
        auto pending = std::make_shared<Pending>();
        pending->message = message;
        std::unique_lock<std::mutex> lock(m_mutex);
        m_queue.push_back(pending);
        // (A scene load can hold the main thread a while; past this, the agent is told to retry.)
        if (!m_answered.wait_for(lock, std::chrono::seconds(30), [&] { return pending->done; }))
        {
            m_queue.erase(std::remove(m_queue.begin(), m_queue.end(), pending), m_queue.end());
            return false;
        }
        reply = pending->reply;
        return !reply.isNull() || !message.isMember("id") || message.isArray();
    }

    void McpHttp::Pump(int budget)
    {
        for (int i = 0; i < budget; ++i)
        {
            std::shared_ptr<Pending> next;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_queue.empty())
                    return;
                next = m_queue.front();
                m_queue.pop_front();
            }
            Json::Value reply = m_server.Handle(next->message);   // (the tools run here, on this thread)
            if (m_server.TakePending())
            {
                // Unfinished (a picture waiting for frames): first in line again, on from there next Pump.
                std::lock_guard<std::mutex> lock(m_mutex);
                m_queue.push_front(next);
                return;
            }
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                next->reply = std::move(reply);
                next->done = true;
            }
            m_answered.notify_all();
        }
    }
}
