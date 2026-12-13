// RayEngine - the editor's MCP server, its protocol (agents plan A2, docs/plans/agents.md): the
// tools an agent can call and the JSON-RPC messages MCP (the Model Context Protocol) wraps them in.
// No sockets here (McpHttp carries the messages) and no GPU, so it is tested. The tools are thin:
// they read the scene as the editor's panels do (SceneTools), and later run its commands (A3).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <json/json.h>

#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    // What a tool gives back: text (JSON, for the agent to read) and pictures.
    struct McpResult
    {
        struct Content
        {
            std::string type = "text";      // "text" or "image"
            std::string text;               // text
            std::string data;               // image: base64
            std::string mimeType;           // image: "image/jpeg"
        };
        std::vector<Content> content;
        bool isError = false;

        static McpResult Text(const std::string& text);
        static McpResult Json(const Json::Value& value);   // pretty-printed, as text
        static McpResult Error(const std::string& message);
    };

    struct McpTool
    {
        std::string name;                   // "get_scene"
        std::string description;            // for the agent: what it does, when to use it
        Json::Value inputSchema;            // a JSON Schema object for its arguments
        bool readOnly = true;               // only reads (MCP's readOnlyHint)
        std::function<McpResult(const Json::Value& arguments)> run;
    };

    // One tool call, for the editor to show what agents did (agents plan A4).
    struct McpActivity
    {
        std::string tool;          // "place_prefab"
        std::string arguments;     // its arguments as compact JSON, cut short
        bool changes = false;      // a changing tool (not read-only)
        bool ok = true;
        std::string error;         // why not, when !ok
        double seconds = 0.0;      // when (McpServer::Now)
    };

    class McpServer
    {
    public:
        static constexpr const char* kLatestProtocol = "2025-06-18";

        void AddTool(McpTool tool);
        // Adds do_steps: several of the other tools' calls in one, run in order, stopping at the first
        // that fails. One call for the user to approve where there would be many (2026-11-26:
        // the desktop app asks before every call, "a thousand requests"). Add it after the others.
        void AddStepsTool();
        static constexpr const char* kStepsTool = "do_steps";
        static constexpr size_t kMostSteps = 50;

        // A tool that waits for something before it runs (a picture, for frames drawn since it was
        // reached: after the steps before it, so they are in it). `ready` is asked each time the tool
        // comes up, `first` the first time; while it says no, Handle leaves the call unfinished
        // (Pending): hand the same message in again later and it goes on from where it stopped, the
        // steps already run not run again.
        void SetWait(std::string tool, std::function<bool(bool first)> ready)
        {
            m_waitTool = std::move(tool);
            m_waitReady = std::move(ready);
        }
        // Whether the last Handle stopped at a waiting tool (asked once: it is cleared).
        [[nodiscard]] bool TakePending()
        {
            const bool pending = m_pending;
            m_pending = false;
            return pending;
        }
        [[nodiscard]] const std::vector<McpTool>& Tools() const { return m_tools; }
        // What the server tells an agent when it connects (MCP's "instructions").
        void SetInstructions(std::string text) { m_instructions = std::move(text); }

        // One JSON-RPC message (a request, a notification, or a batch of them): the reply, or null for
        // notifications (nothing to send back). Runs the tools: call it where they may run (the
        // editor's main thread).
        Json::Value Handle(const Json::Value& message);

        // Agents that said hello (initialize), and the last one's name ("claude-code 2.1").
        [[nodiscard]] int Connections() const { return m_connections; }
        [[nodiscard]] const std::string& LastClient() const { return m_lastClient; }
        [[nodiscard]] uint64_t Calls() const { return m_calls; }

        // The latest tool calls, oldest first (at most kActivityKept).
        static constexpr size_t kActivityKept = 50;
        [[nodiscard]] const std::deque<McpActivity>& Activity() const { return m_activity; }
        // A steady clock in seconds, for McpActivity::seconds.
        static double Now();

        // Off: tools that change something are refused with `refusal` (the user lets agents only look).
        void SetChangesAllowed(bool allowed, std::string refusal = {})
        {
            m_changesAllowed = allowed;
            m_refusal = std::move(refusal);
        }
        [[nodiscard]] bool ChangesAllowed() const { return m_changesAllowed; }

    private:
        Json::Value HandleOne(const Json::Value& message);
        Json::Value Initialize(const Json::Value& params);
        Json::Value ListTools() const;
        Json::Value CallTool(const Json::Value& params, bool& invalid, std::string& error);
        // Runs one tool by name (refused when it changes something and changes aren't allowed), and
        // notes it in the activity. False: no such tool.
        bool RunTool(const std::string& name, const Json::Value& arguments, McpResult& result);

        std::vector<McpTool> m_tools;
        std::string m_instructions;
        int m_connections = 0;
        std::string m_lastClient;
        uint64_t m_calls = 0;
        std::deque<McpActivity> m_activity;
        bool m_changesAllowed = true;
        std::string m_refusal;
        std::string m_waitTool;
        std::function<bool(bool first)> m_waitReady;
        bool m_waitAsked = false;       // (the waiting tool has been asked for and isn't ready yet)
        bool m_pending = false;
        bool m_noWaiting = false;       // (a batch of messages: answered in one go, nothing waits)
        // do_steps stopped at a waiting step: where to go on from when the same call comes again.
        struct StepsSoFar
        {
            std::string key;            // the call's arguments, as text ("" none waiting)
            unsigned next = 0;
            McpResult all;
            std::vector<std::string> ids;   // each step's result's "id" ("" none): `$n` in later steps
        };
        StepsSoFar m_steps;
    };

    // Text as base64 (an image's bytes, for McpResult::Content::data).
    std::string Base64(const std::vector<unsigned char>& bytes);
}
