// RayEngine - the MCP server's protocol.
// Copyright (c) 2026 RayEngine contributors.

#include "agents/McpServer.h"

#include <sstream>

#include <algorithm>
#include <chrono>

namespace ray
{
    namespace
    {
        // JSON-RPC's error codes.
        constexpr int kInvalidRequest = -32600;
        constexpr int kMethodNotFound = -32601;
        constexpr int kInvalidParams = -32602;

        Json::Value Reply(const Json::Value& id, const Json::Value& result)
        {
            Json::Value r(Json::objectValue);
            r["jsonrpc"] = "2.0";
            r["id"] = id;
            r["result"] = result;
            return r;
        }

        Json::Value Failure(const Json::Value& id, int code, const std::string& message)
        {
            Json::Value r(Json::objectValue);
            r["jsonrpc"] = "2.0";
            r["id"] = id;
            r["error"]["code"] = code;
            r["error"]["message"] = message;
            return r;
        }
    }

    McpResult McpResult::Text(const std::string& text)
    {
        McpResult r;
        r.content.push_back({ "text", text, {}, {} });
        return r;
    }

    McpResult McpResult::Json(const Json::Value& value)
    {
        Json::StreamWriterBuilder writer;
        writer["indentation"] = " ";
        return Text(Json::writeString(writer, value));
    }

    McpResult McpResult::Error(const std::string& message)
    {
        McpResult r = Text(message);
        r.isError = true;
        return r;
    }

    void McpServer::AddTool(McpTool tool)
    {
        const auto same = std::find_if(m_tools.begin(), m_tools.end(), [&](const McpTool& t) { return t.name == tool.name; });
        if (same != m_tools.end())
            *same = std::move(tool);
        else
            m_tools.push_back(std::move(tool));
    }

    Json::Value McpServer::Handle(const Json::Value& message)
    {
        if (message.isArray())
        {
            // A batch: each answered, notifications not.
            Json::Value replies(Json::arrayValue);
            m_noWaiting = true;   // (answered in one go: a call left unfinished would run the others again)
            for (const Json::Value& one : message)
            {
                const Json::Value reply = HandleOne(one);
                if (!reply.isNull())
                    replies.append(reply);
            }
            m_noWaiting = false;
            if (message.empty())
                return Failure(Json::Value(), kInvalidRequest, "an empty batch");
            return replies.empty() ? Json::Value() : replies;
        }
        return HandleOne(message);
    }

    Json::Value McpServer::HandleOne(const Json::Value& message)
    {
        if (!message.isObject() || !message["method"].isString())
        {
            // A reply to something we never asked (we ask nothing) is ignored; anything else is wrong.
            if (message.isObject() && (message.isMember("result") || message.isMember("error")))
                return Json::Value();
            return Failure(message.isObject() ? message["id"] : Json::Value(), kInvalidRequest, "not a JSON-RPC request");
        }
        const std::string method = message["method"].asString();
        const bool notification = !message.isMember("id");
        const Json::Value& id = message["id"];
        const Json::Value& params = message["params"];
        if (notification)
            return Json::Value();   // (notifications/initialized, cancelled, ...: nothing to answer)
        if (method == "initialize")
            return Reply(id, Initialize(params));
        if (method == "ping")
            return Reply(id, Json::Value(Json::objectValue));
        if (method == "tools/list")
            return Reply(id, ListTools());
        if (method == "tools/call")
        {
            bool invalid = false;
            std::string error;
            const Json::Value result = CallTool(params, invalid, error);
            return invalid ? Failure(id, kInvalidParams, error) : Reply(id, result);
        }
        return Failure(id, kMethodNotFound, "this server doesn't offer " + method);
    }

    Json::Value McpServer::Initialize(const Json::Value& params)
    {
        // The client's protocol version if we know it, else ours (the client then decides).
        static const char* const kKnown[] = { "2025-06-18", "2025-03-26", "2024-11-05" };
        std::string version = kLatestProtocol;
        if (params["protocolVersion"].isString())
            for (const char* known : kKnown)
                if (params["protocolVersion"].asString() == known)
                    version = known;
        ++m_connections;
        const Json::Value& info = params["clientInfo"];
        m_lastClient = info["name"].isString() ? info["name"].asString() : std::string("an agent");
        if (info["version"].isString())
            m_lastClient += " " + info["version"].asString();

        Json::Value result(Json::objectValue);
        result["protocolVersion"] = version;
        result["capabilities"]["tools"]["listChanged"] = false;
        result["serverInfo"]["name"] = "RayEngine";
        result["serverInfo"]["version"] = "1";
        if (!m_instructions.empty())
            result["instructions"] = m_instructions;
        return result;
    }

    Json::Value McpServer::ListTools() const
    {
        Json::Value list(Json::arrayValue);
        for (const McpTool& tool : m_tools)
        {
            Json::Value t(Json::objectValue);
            t["name"] = tool.name;
            t["description"] = tool.description;
            t["inputSchema"] = tool.inputSchema.isObject() ? tool.inputSchema : Json::Value(Json::objectValue);
            if (!t["inputSchema"].isMember("type"))
                t["inputSchema"]["type"] = "object";
            t["annotations"]["readOnlyHint"] = tool.readOnly;
            list.append(t);
        }
        Json::Value result(Json::objectValue);
        result["tools"] = list;
        return result;
    }

    double McpServer::Now()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    bool McpServer::RunTool(const std::string& name, const Json::Value& arguments, McpResult& result)
    {
        const auto tool = std::find_if(m_tools.begin(), m_tools.end(), [&](const McpTool& t) { return t.name == name; });
        if (tool == m_tools.end())
            return false;
        // A tool that waits (a picture: for frames drawn since it was reached): not run until it's ready.
        if (name == m_waitTool && m_waitReady && !m_noWaiting)
        {
            const bool first = !m_waitAsked;
            m_waitAsked = true;
            if (!m_waitReady(first))
            {
                m_pending = true;
                return true;
            }
            m_waitAsked = false;
        }
        ++m_calls;
        if (!tool->readOnly && !m_changesAllowed && name != kStepsTool)   // (do_steps: each of its steps is asked)
            result = McpResult::Error(m_refusal.empty() ? std::string("The user lets agents only look for now.") : m_refusal);
        else
            try
            {
                result = tool->run(arguments);
            }
            catch (const std::exception& e)
            {
                result = McpResult::Error(std::string("the tool failed: ") + e.what());
            }
        if (name == kStepsTool)
            return true;   // (its steps are in the activity, each by its own name)

        McpActivity activity;
        activity.tool = name;
        Json::StreamWriterBuilder compact;
        compact["indentation"] = "";
        activity.arguments = arguments.empty() ? std::string() : Json::writeString(compact, arguments);
        if (activity.arguments.size() > 120)
            activity.arguments = activity.arguments.substr(0, 117) + "...";
        activity.changes = !tool->readOnly;
        activity.ok = !result.isError;
        if (result.isError && !result.content.empty())
            activity.error = result.content.front().text;
        activity.seconds = Now();
        m_activity.push_back(std::move(activity));
        while (m_activity.size() > kActivityKept)
            m_activity.pop_front();
        return true;
    }

    void McpServer::AddStepsTool()
    {
        Json::Value step(Json::objectValue);
        step["type"] = "object";
        step["properties"]["tool"]["type"] = "string";
        step["properties"]["tool"]["description"] = "The tool's name, e.g. \"set_field\"";
        step["properties"]["arguments"]["type"] = "object";
        step["properties"]["arguments"]["description"] = "Its arguments, as that tool takes them";
        step["required"].append("tool");
        Json::Value schema(Json::objectValue);
        schema["type"] = "object";
        schema["properties"]["steps"]["type"] = "array";
        schema["properties"]["steps"]["description"] = "The calls, in the order to run them (at most " + std::to_string(kMostSteps) + ")";
        schema["properties"]["steps"]["items"] = step;
        schema["required"].append("steps");
        AddTool({ kStepsTool,
            "Runs several of these tools in one call, in order, and gives each one's result. Use it whenever you have more "
            "than one thing to do and know the steps (set a dozen fields, move an object, then capture_scene_view): the user "
            "may be asked to approve every call, so one call of many steps is one question for them, not many. It stops at "
            "the first step that fails (the ones before it stay done: each is its own undo step) and says which. A later "
            "step can use the id an earlier one gave (the object create_object or place_prefab made): write \"$1\" for step "
            "1's id, \"$2\" for step 2's, wherever an id goes. A capture_scene_view step shows the scene as the steps before "
            "it left it. If a step fails after a picture was taken, the result isn't marked as an error (so the pictures reach you): its first line says \"Stopped at step n\". A step can't be do_steps itself.",
            schema, false, [this](const Json::Value& args) {
                const Json::Value& steps = args["steps"];
                if (!steps.isArray() || steps.empty())
                    return McpResult::Error("`steps` is a list of { \"tool\": name, \"arguments\": { ... } }, at least one");
                if (steps.size() > kMostSteps)
                    return McpResult::Error("at most " + std::to_string(kMostSteps) + " steps in one call (" + std::to_string(steps.size()) + " given)");
                Json::StreamWriterBuilder compact;
                compact["indentation"] = "";
                // The same call again after a step that waited: on from that step.
                const std::string key = Json::writeString(compact, args);
                if (m_steps.key != key)
                    m_steps = StepsSoFar{ key, 0, McpResult(), {} };
                McpResult& all = m_steps.all;
                for (Json::ArrayIndex i = m_steps.next; i < steps.size(); ++i)
                {
                    const std::string name = steps[i]["tool"].isString() ? steps[i]["tool"].asString() : std::string();
                    Json::Value arguments = steps[i]["arguments"].isObject() ? steps[i]["arguments"] : Json::Value(Json::objectValue);
                    McpResult one;
                    // "$n": the id step n's result gave (an object it made or placed).
                    std::string badReference;
                    const std::function<void(Json::Value&)> fill = [&](Json::Value& value) {
                        if (value.isString())
                        {
                            const std::string text = value.asString();
                            if (text.size() < 2 || text[0] != '$' || text.find_first_not_of("0123456789", 1) != std::string::npos)
                                return;
                            const size_t n = size_t(std::stoul(text.substr(1)));
                            if (n < 1 || n > m_steps.ids.size() || m_steps.ids[n - 1].empty())
                                badReference = text;
                            else
                                value = m_steps.ids[n - 1];
                        }
                        else if (value.isArray() || value.isObject())
                            for (Json::Value& inner : value)
                                fill(inner);
                    };
                    fill(arguments);
                    const std::string heading = "Step " + std::to_string(i + 1) + " of " + std::to_string(steps.size()) + ", " + name
                        + (arguments.empty() ? std::string() : " " + Json::writeString(compact, arguments)) + ":\n";
                    if (!badReference.empty())
                        one = McpResult::Error(badReference + " isn't an earlier step whose result has an id (a step that made or placed an object)");
                    else if (name == kStepsTool)
                        one = McpResult::Error("a step can't be do_steps itself");
                    else if (!RunTool(name, arguments, one))
                        one = McpResult::Error("no tool named \"" + name + "\"");
                    if (m_pending)
                    {
                        m_steps.next = i;   // (this step again when the call comes back)
                        return McpResult();
                    }
                    // Its id, for later steps' "$n".
                    std::string id;
                    if (!one.isError && !one.content.empty() && one.content.front().type == "text")
                    {
                        Json::Value parsed;
                        Json::CharReaderBuilder reader;
                        std::string errors;
                        std::istringstream in(one.content.front().text);
                        if (Json::parseFromStream(reader, in, &parsed, &errors) && parsed.isObject() && parsed["id"].isString())
                            id = parsed["id"].asString();
                    }
                    m_steps.ids.push_back(id);
                    bool headed = false;
                    const size_t count = one.content.size();
                    for (McpResult::Content& content : one.content)
                    {
                        if (content.type == "text" && !headed)
                        {
                            content.text = heading + content.text;
                            headed = true;
                        }
                        all.content.push_back(std::move(content));
                    }
                    if (!headed)
                    {
                        McpResult::Content text;
                        text.text = heading + (one.isError ? "failed" : "done");
                        all.content.insert(all.content.end() - std::ptrdiff_t(count), std::move(text));
                    }
                    if (one.isError)
                    {
                        McpResult::Content stopped;
                        stopped.text = "Stopped at step " + std::to_string(i + 1) + ": the " + std::to_string(i) + " before it are done, the "
                            + std::to_string(steps.size() - i - 1) + " after it were not run.";
                        // An agent's app shows only the text of a result marked as an error, so the
                        // pictures the earlier steps took would be lost (the author's agentTest, 2026-11-26:
                        // a batch stopped at step 9, its two pictures never arrived). With a picture
                        // taken, the result is an ordinary one that says first and last that it stopped.
                        bool pictures = false;
                        for (const McpResult::Content& content : all.content)
                            pictures = pictures || content.type == "image";
                        all.isError = !pictures;
                        if (pictures)
                            all.content.insert(all.content.begin(), stopped);
                        all.content.push_back(std::move(stopped));
                        break;
                    }
                }
                McpResult done = std::move(all);
                m_steps = StepsSoFar();
                return done;
            } });
    }

    Json::Value McpServer::CallTool(const Json::Value& params, bool& invalid, std::string& error)
    {
        const std::string name = params["name"].isString() ? params["name"].asString() : std::string();
        const Json::Value arguments = params["arguments"].isObject() ? params["arguments"] : Json::Value(Json::objectValue);
        McpResult result;
        if (!RunTool(name, arguments, result))
        {
            invalid = true;
            error = "no tool named \"" + name + "\" (tools/list has them)";
            return Json::Value();
        }
        Json::Value out(Json::objectValue);
        out["content"] = Json::Value(Json::arrayValue);
        for (const McpResult::Content& c : result.content)
        {
            Json::Value item(Json::objectValue);
            item["type"] = c.type;
            if (c.type == "image")
            {
                item["data"] = c.data;
                item["mimeType"] = c.mimeType;
            }
            else
                item["text"] = c.text;
            out["content"].append(item);
        }
        out["isError"] = result.isError;
        return out;
    }

    std::string Base64(const std::vector<unsigned char>& bytes)
    {
        static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((bytes.size() + 2) / 3 * 4);
        size_t i = 0;
        for (; i + 2 < bytes.size(); i += 3)
        {
            const uint32_t v = (uint32_t(bytes[i]) << 16) | (uint32_t(bytes[i + 1]) << 8) | bytes[i + 2];
            out += kAlphabet[(v >> 18) & 63];
            out += kAlphabet[(v >> 12) & 63];
            out += kAlphabet[(v >> 6) & 63];
            out += kAlphabet[v & 63];
        }
        if (i < bytes.size())
        {
            const uint32_t v = (uint32_t(bytes[i]) << 16) | (i + 1 < bytes.size() ? uint32_t(bytes[i + 1]) << 8 : 0u);
            out += kAlphabet[(v >> 18) & 63];
            out += kAlphabet[(v >> 12) & 63];
            out += i + 1 < bytes.size() ? kAlphabet[(v >> 6) & 63] : '=';
            out += '=';
        }
        return out;
    }
}
