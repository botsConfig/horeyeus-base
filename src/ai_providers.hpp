#pragma once
// Model providers for the AI companion: Anthropic API (BYOK), the Prowseir gateway (subscription) and local
// Ollama. Pure request building and reply parsing plus thin calls through an injectable HttpFn, so tests use canned
// JSON. Secrets are passed in by the caller for ONE request and never stored or logged here.
#include "ai_core.hpp"
#include "ai_http.hpp"
#include "passkeys.hpp" // Json

#include <cstdlib>
#include <filesystem>
#include <functional>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
extern char** environ;
#endif
#include <map>
#include <string>
#include <vector>

namespace horeyeus::ai {

using Json = passkeys::Json;

constexpr char kAnthropicUrl[] = "https://api.anthropic.com/v1/messages";
constexpr char kAnthropicVersion[] = "2026-10-21";
constexpr char kCloudModel[] = "claude-sonnet-5-5";
constexpr char kGatewayPath[] = "/api/ai/claude"; // on the account origin (default https://horeyeus.com)
constexpr char kOllamaBase[] = "http://127.0.0.1:11434";

struct ToolDef {
    std::string name, description;
    Json schema; // JSON Schema object for the arguments
};
struct ToolCall {
    std::string id, name;
    Json args = Json::object();
};
struct Turn {
    enum class Role { User, Assistant, ToolResult } role = Role::User;
    std::string text;
    std::vector<ToolCall> calls; // Assistant: tool requests
    std::string call_id;         // ToolResult: which call this answers
    std::string call_name;       // ToolResult: tool name (Ollama wants it)
};
// Gateway quota in micro-USD (1e-6 USD) per window, taken from response headers. resets are epoch seconds.
struct Quota {
    bool known = false;
    long long used_5h = 0, cap_5h = 0, reset_5h = 0;
    long long used_week = 0, cap_week = 0, reset_week = 0;
    long long used_month = 0, cap_month = 0;
};
struct Reply {
    bool ok = false;
    std::string error;
    bool cap_hit = false;       // gateway said a spend cap is reached
    std::string cap_window;     // 5h | week | month
    long long cap_reset = 0;    // epoch seconds
    std::string text;
    std::vector<ToolCall> calls;
    bool stopped_for_length = false;
    Quota quota;
};

inline Json tools_json_anthropic(const std::vector<ToolDef>& tools) {
    Json a = Json::array();
    for (const auto& t : tools) {
        Json o = Json::object();
        o.set("name", t.name).set("description", t.description).set("input_schema", t.schema);
        a.push(std::move(o));
    }
    return a;
}

// ---- Anthropic Messages API (BYOK direct, or through the gateway) -----------------------------------------------
// via_gateway: the server fixes model and effort, so the client sends neither.
inline std::string build_anthropic_body(const std::string& system, const std::vector<Turn>& turns,
                                        const std::vector<ToolDef>& tools, bool via_gateway, int max_tokens = 4096) {
    Json b = Json::object();
    if (!via_gateway) {
        b.set("model", kCloudModel);
        Json oc = Json::object();
        oc.set("effort", "medium"); // Sonnet 5.5 at medium effort (output_config.effort)
        b.set("output_config", oc);
    }
    b.set("max_tokens", max_tokens);
    b.set("system", system);
    Json msgs = Json::array();
    for (const Turn& t : turns) {
        Json m = Json::object();
        Json content = Json::array();
        if (t.role == Turn::Role::User) {
            m.set("role", "user");
            Json c = Json::object();
            c.set("type", "text").set("text", t.text);
            content.push(c);
        } else if (t.role == Turn::Role::Assistant) {
            m.set("role", "assistant");
            if (!t.text.empty()) { Json c = Json::object(); c.set("type", "text").set("text", t.text); content.push(c); }
            for (const auto& call : t.calls) {
                Json c = Json::object();
                c.set("type", "tool_use").set("id", call.id).set("name", call.name).set("input", call.args);
                content.push(c);
            }
        } else {
            m.set("role", "user");
            Json c = Json::object();
            c.set("type", "tool_result").set("tool_use_id", t.call_id).set("content", t.text);
            // all results of one assistant turn go into ONE user message
            if (!msgs.items.empty() && &t != &turns.front() && (&t - 1)->role == Turn::Role::ToolResult) {
                Json* prev_content = nullptr;
                for (auto& kv : msgs.items.back().members) if (kv.first == "content") prev_content = &kv.second;
                if (prev_content) { prev_content->push(c); continue; }
            }
            content.push(c);
        }
        m.set("content", content);
        msgs.push(std::move(m));
    }
    b.set("messages", msgs);
    if (!tools.empty()) b.set("tools", tools_json_anthropic(tools));
    return b.dump();
}

inline long long header_ll(const std::map<std::string, std::string>& h, const std::string& k) {
    auto it = h.find(k);
    if (it == h.end()) return 0;
    try { return std::stoll(it->second); } catch (...) { return 0; }
}

inline Quota parse_quota(const std::map<std::string, std::string>& h) {
    Quota q;
    if (!h.count("x-hyai-5h-cap")) return q;
    q.known = true;
    q.used_5h = header_ll(h, "x-hyai-5h-used"); q.cap_5h = header_ll(h, "x-hyai-5h-cap"); q.reset_5h = header_ll(h, "x-hyai-5h-reset");
    q.used_week = header_ll(h, "x-hyai-week-used"); q.cap_week = header_ll(h, "x-hyai-week-cap"); q.reset_week = header_ll(h, "x-hyai-week-reset");
    q.used_month = header_ll(h, "x-hyai-month-used"); q.cap_month = header_ll(h, "x-hyai-month-cap");
    return q;
}

// Never puts the response body into `error` verbatim for auth failures: bodies can echo request details.
// via_gateway: the reader has no Anthropic account, so Anthropic's own reason is not shown.
inline Reply parse_anthropic_reply(const HttpResult& r, bool via_gateway = false) {
    Reply out;
    out.quota = parse_quota(r.headers);
    Json j;
    const bool parsed = !r.body.empty() && passkeys::json_parse(r.body, j, 32) && j.is_object();
    if (r.status == 429 && parsed && j.get_string("error") == "cap") {
        out.cap_hit = true;
        out.cap_window = j.get_string("window");
        out.cap_reset = static_cast<long long>(j.get_number("reset"));
        out.error = "usage limit reached";
        return out;
    }
    if (!r.ok()) {
        if (r.status == 401 || r.status == 403) out.error = "not signed in or key rejected";
        else if (r.status == 429) {
            out.error = "rate limited, try again in a minute";
            // Direct calls: show Anthropic's own reason (it tells a real rate limit from an account or token limit).
            const Json* e = parsed && !via_gateway ? j.find("error") : nullptr;
            std::string why = e && e->is_object() ? e->get_string("message") : "";
            if (!why.empty() && why.find("sk-ant") == std::string::npos) {
                if (why.size() > 200) {
                    std::size_t n = 200;
                    while (n > 0 && (static_cast<unsigned char>(why[n]) & 0xC0) == 0x80) --n; // keep UTF-8 whole
                    why = why.substr(0, n) + "...";
                }
                out.error = "Anthropic refused the request (429): " + why;
            }
        }
        else if (r.status == 0) out.error = r.error.empty() ? "no network" : r.error;
        else {
            out.error = "AI service error " + std::to_string(r.status);
            const Json* e = parsed && !via_gateway ? j.find("error") : nullptr;
            std::string why = e && e->is_object() ? e->get_string("message") : "";
            if (why.find("credit balance is too low") != std::string::npos) {
                out.error = "Your Anthropic account has no API credit. Max, Ultra and Team plans include monthly credit: if your plan qualifies, claim it on claude.ai in the Billing settings. Or buy credit at platform.claude.com/spending/billing.";
            } else if (!why.empty() && why.find("sk-ant") == std::string::npos) {
                if (why.size() > 200) {
                    std::size_t n = 200;
                    while (n > 0 && (static_cast<unsigned char>(why[n]) & 0xC0) == 0x80) --n; // keep UTF-8 whole
                    why = why.substr(0, n) + "...";
                }
                out.error += ": " + why;
            }
        }
        return out;
    }
    if (!parsed) { out.error = "unreadable answer"; return out; }
    const Json* content = j.find("content");
    if (!content || !content->is_array()) { out.error = "unreadable answer"; return out; }
    for (const Json& blk : content->items) {
        const std::string type = blk.get_string("type");
        if (type == "text") out.text += blk.get_string("text");
        else if (type == "tool_use") {
            ToolCall c;
            c.id = blk.get_string("id");
            c.name = blk.get_string("name");
            if (const Json* in = blk.find("input"); in && in->is_object()) c.args = *in;
            out.calls.push_back(std::move(c));
        }
    }
    out.stopped_for_length = j.get_string("stop_reason") == "max_tokens";
    out.ok = true;
    return out;
}

// An OAuth access token ("sk-ant-oat01-...", from a browser sign-in such as `ant auth login` or `claude setup-token`)
// is not an API key: the API refuses it in x-api-key and takes it only as "authorization: Bearer".
inline bool is_oauth_token(const std::string& key) { return key.rfind("sk-ant-oat", 0) == 0; }
constexpr char kAnthropicOauthBeta[] = "anthropic-beta: oauth-2025-04-20";

// api_key: BYOK key (API key or OAuth token) or gateway token. It is placed in a header and wiped from the request on return.
inline Reply call_anthropic(const HttpFn& http, const std::string& api_key, bool via_gateway, const std::string& gateway_origin,
                            const std::string& body, const std::string& proxy = "") {
    HttpRequest req;
    req.method = "POST";
    req.url = via_gateway ? (gateway_origin + kGatewayPath) : std::string(kAnthropicUrl);
    req.body = body;
    req.timeout_ms = 120000;
    req.proxy = proxy;
    req.headers = {"content-type: application/json", std::string("anthropic-version: ") + kAnthropicVersion};
    const bool oauth = !via_gateway && is_oauth_token(api_key);
    if (oauth) req.headers.push_back(kAnthropicOauthBeta);
    req.headers.push_back(via_gateway || oauth ? "authorization: Bearer " + api_key : "x-api-key: " + api_key);
    Reply r = parse_anthropic_reply(http(req), via_gateway);
    if (oauth && !r.ok && r.error == "not signed in or key rejected")
        r.error = "The OAuth token was refused or has expired. OAuth tokens are short-lived: paste a fresh one in AI settings, or use an API key.";
    passkeys::secure_wipe(req.headers.back());
    return r;
}

// ---- Ollama -----------------------------------------------------------------------------------------------------
// Local models may lack native tool calling, so tools are also described in the system prompt and a reply
// containing a ```tool {"name":..,"args":{..}}``` block is accepted as a call (text_tool_call).
inline std::string tool_help_for_text_models(const std::vector<ToolDef>& tools) {
    std::string s = "\nTo use a tool, reply with ONLY a block like:\n```tool\n{\"name\":\"read_file\",\"args\":{\"path\":\"notes/a.md\"}}\n```\nTools:\n";
    for (const auto& t : tools) s += "- " + t.name + ": " + t.description + "\n";
    return s;
}

inline bool known_tool_name(const std::string& n) {
    for (const char* k : {"read_file", "write_file", "list_dir", "move_file", "make_dir", "save_note", "fetch_url", "search_web"})
        if (n == k) return true;
    return false;
}

// Small models answer with ```tool, ```json or a bare ``` block, and call the arguments "args", "arguments" or
// "parameters". Only real tool names count, so ordinary JSON in an answer is not mistaken for a call.
inline bool text_tool_call(const std::string& content, ToolCall& out) {
    std::size_t from = 0;
    while ((from = content.find("```", from)) != std::string::npos) {
        const std::size_t s = content.find('\n', from);
        if (s == std::string::npos) return false;
        const std::size_t e = content.find("```", s);
        if (e == std::string::npos) return false;
        Json j;
        if (passkeys::json_parse(content.substr(s + 1, e - s - 1), j, 8) && j.is_object() && known_tool_name(j.get_string("name"))) {
            out.name = j.get_string("name");
            out.id = "text-call";
            for (const char* k : {"args", "arguments", "parameters"})
                if (const Json* args = j.find(k); args && args->is_object()) { out.args = *args; break; }
            return true;
        }
        from = e + 3;
    }
    return false;
}

inline std::string build_ollama_body(const std::string& model, const std::string& system, const std::vector<Turn>& turns,
                                     const std::vector<ToolDef>& tools, int keep_alive_min) {
    Json b = Json::object();
    b.set("model", model).set("stream", false);
    b.set("keep_alive", std::to_string(std::max(1, keep_alive_min)) + "m");
    Json opts = Json::object();
    opts.set("num_ctx", 4096);
    b.set("options", opts);
    Json msgs = Json::array();
    Json sys = Json::object();
    sys.set("role", "system").set("content", system + tool_help_for_text_models(tools));
    msgs.push(sys);
    for (const Turn& t : turns) {
        Json m = Json::object();
        m.set("role", t.role == Turn::Role::User ? "user" : t.role == Turn::Role::Assistant ? "assistant" : "tool");
        m.set("content", t.text);
        if (t.role == Turn::Role::ToolResult) m.set("tool_name", t.call_name);
        if (t.role == Turn::Role::Assistant && !t.calls.empty()) {
            Json tcs = Json::array();
            for (const auto& c : t.calls) {
                Json fn = Json::object(), tc = Json::object();
                fn.set("name", c.name).set("arguments", c.args);
                tc.set("function", fn);
                tcs.push(tc);
            }
            m.set("tool_calls", tcs);
        }
        msgs.push(std::move(m));
    }
    b.set("messages", msgs);
    if (!tools.empty()) {
        Json arr = Json::array();
        for (const auto& t : tools) {
            Json fn = Json::object(), o = Json::object();
            fn.set("name", t.name).set("description", t.description).set("parameters", t.schema);
            o.set("type", "function").set("function", fn);
            arr.push(std::move(o));
        }
        b.set("tools", arr);
    }
    return b.dump();
}

inline Reply parse_ollama_reply(const HttpResult& r) {
    Reply out;
    if (r.status == 0) { out.error = "Ollama is not running"; return out; }
    Json j;
    if (!r.ok() || !passkeys::json_parse(r.body, j, 32) || !j.is_object()) {
        out.error = r.status == 404 ? "model is not downloaded yet" : "Ollama error " + std::to_string(r.status);
        return out;
    }
    const Json* m = j.find("message");
    if (!m || !m->is_object()) { out.error = "unreadable answer"; return out; }
    out.text = m->get_string("content");
    if (const Json* tcs = m->find("tool_calls"); tcs && tcs->is_array()) {
        int n = 0;
        for (const Json& tc : tcs->items) {
            const Json* fn = tc.find("function");
            if (!fn) continue;
            ToolCall c;
            c.name = fn->get_string("name");
            c.id = "ollama-" + std::to_string(++n);
            if (const Json* a = fn->find("arguments"); a && a->is_object()) c.args = *a;
            if (!c.name.empty()) out.calls.push_back(std::move(c));
        }
    }
    ToolCall txt;
    if (out.calls.empty() && text_tool_call(out.text, txt)) {
        out.calls.push_back(std::move(txt));
        out.text.clear();
    }
    out.ok = true;
    return out;
}

inline Reply call_ollama(const HttpFn& http, const std::string& body) {
    HttpRequest req;
    req.method = "POST";
    req.url = std::string(kOllamaBase) + "/api/chat";
    req.body = body;
    req.timeout_ms = 300000; // first call loads the model into RAM
    req.headers = {"content-type: application/json"};
    return parse_ollama_reply(http(req));
}

// ---- Finding and starting a user-installed Ollama (never installs anything) ----
inline std::string find_ollama_binary() {
    namespace fs = std::filesystem;
    std::vector<fs::path> dirs;
#if defined(_WIN32)
    const char sep = ';';
    const char* exe = "ollama.exe";
    if (const char* la = std::getenv("LOCALAPPDATA")) dirs.push_back(fs::path(la) / "Programs" / "Ollama");
#else
    const char sep = ':';
    const char* exe = "ollama";
    for (const char* d : {"/usr/local/bin", "/opt/homebrew/bin", "/usr/bin", "/Applications/Ollama.app/Contents/Resources"}) dirs.push_back(d);
#endif
    if (const char* path = std::getenv("PATH")) {
        std::string p = path;
        std::size_t i = 0;
        while (i <= p.size()) {
            const std::size_t e = p.find(sep, i);
            const std::string part = p.substr(i, e == std::string::npos ? std::string::npos : e - i);
            if (!part.empty()) dirs.insert(dirs.begin(), fs::path(part));
            if (e == std::string::npos) break;
            i = e + 1;
        }
    }
    std::error_code ec;
    for (const auto& d : dirs) {
        const fs::path f = d / exe;
        if (fs::is_regular_file(f, ec)) return f.string();
    }
    return "";
}

// Starts `ollama serve` detached (the server then outlives the browser, like when the user starts it). false + error if not possible.
inline bool start_ollama_server(const std::string& bin, std::string& error) {
    if (bin.empty()) { error = "Ollama is not installed. Install it from ollama.com, then press Set up again."; return false; }
#if defined(_WIN32)
    std::wstring cmd = L"\"" + std::filesystem::path(bin).wstring() + L"\" serve";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        error = "Could not start Ollama.";
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
#else
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);  // not tied to the browser's terminal or process group
    posix_spawnattr_setpgroup(&at, 0);
    char* argv[] = {const_cast<char*>(bin.c_str()), const_cast<char*>("serve"), nullptr};
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, bin.c_str(), &fa, &at, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (rc != 0) { error = "Could not start Ollama."; return false; }
    return true;
#endif
}

struct OllamaStatus {
    bool running = false;
    std::vector<std::string> models;
};

inline OllamaStatus ollama_status(const HttpFn& http) {
    OllamaStatus s;
    HttpRequest req;
    req.url = std::string(kOllamaBase) + "/api/tags";
    req.timeout_ms = 1500;
    req.connect_timeout_ms = 400;
    const HttpResult r = http(req);
    Json j;
    if (!r.ok() || !passkeys::json_parse(r.body, j, 16) || !j.is_object()) return s;
    s.running = true;
    if (const Json* ms = j.find("models"); ms && ms->is_array())
        for (const Json& m : ms->items) s.models.push_back(m.get_string("name"));
    return s;
}

inline bool ollama_has_model(const OllamaStatus& s, const std::string& model) {
    for (const auto& m : s.models) if (m == model || m == model + ":latest") return true;
    return false;
}

// Streams /api/pull. `progress` gets percent (0..100, or -1 when unknown) and the status text; return false to cancel.
inline bool ollama_pull(const HttpFn& http, const std::string& model, const std::function<bool(int, const std::string&)>& progress,
                        std::string& error) {
    HttpRequest req;
    req.method = "POST";
    req.url = std::string(kOllamaBase) + "/api/pull";
    Json b = Json::object();
    b.set("model", model).set("stream", true);
    req.body = b.dump();
    req.timeout_ms = 3 * 60 * 60 * 1000;
    req.headers = {"content-type: application/json"};
    std::string buf, last_error;
    bool success = false;
    req.on_data = [&](const char* p, std::size_t n) {
        buf.append(p, n);
        std::size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            Json j;
            if (passkeys::json_parse(buf.substr(0, nl), j, 8) && j.is_object()) {
                if (!j.get_string("error").empty()) last_error = j.get_string("error");
                const std::string st = j.get_string("status");
                if (st == "success") success = true;
                const double total = j.get_number("total"), done = j.get_number("completed");
                if (!progress(total > 0 ? static_cast<int>(done * 100 / total) : -1, st)) { buf.clear(); return false; }
            }
            buf.erase(0, nl + 1);
        }
        return true;
    };
    const HttpResult r = http(req);
    if (success) return true;
    error = !last_error.empty() ? last_error : (r.status == 0 ? (r.error.empty() ? "Ollama is not running" : r.error) : "download failed");
    return false;
}

// Frees the model's RAM now.
inline void ollama_unload(const HttpFn& http, const std::string& model) {
    HttpRequest req;
    req.method = "POST";
    req.url = std::string(kOllamaBase) + "/api/generate";
    Json b = Json::object();
    b.set("model", model).set("keep_alive", 0);
    req.body = b.dump();
    req.timeout_ms = 5000;
    req.headers = {"content-type: application/json"};
    http(req);
}

} // namespace horeyeus::ai
