#pragma once

// Linux side of go:// and goudp://: serves the Go interpreter to go:// pages and runs one
// horeyeus-udp helper per goudp:// tab.

#include "go_pages.hpp"
#include "gtk_webkit_abi.hpp"
#include "platform.hpp"

#include <csignal>
#include <cstdlib>
#include <dlfcn.h>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>

namespace horeyeus {

// Looks next to the browser binary, in its build/ and in ../share/horeyeus-base/. "" if missing.
inline std::string find_go_file(const char* name) {
    const std::filesystem::path dir = platform::executable_dir();
    for (const auto& path : {dir / name, dir / "build" / name, dir / ".." / "share" / "horeyeus-base" / name}) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec)) return path.string();
    }
    return {};
}

// horeyeus-go://runtime/goruntime.wasm answers only a view that is showing a go:// page.
inline void on_go_runtime_request(WebKitURISchemeRequest* request, gpointer) {
    WebKitWebView* view = webkit_uri_scheme_request_get_web_view(request);
    const gchar* page = view ? webkit_web_view_get_uri(view) : nullptr;
    const std::string origin = page ? go_origin(page) : std::string();
    const gchar* asked = webkit_uri_scheme_request_get_uri(request);
    std::string wasm;
    if (!origin.empty() && asked && std::string(asked) == "horeyeus-go://runtime/goruntime.wasm") {
        const std::string path = find_go_file("goruntime.wasm");
        if (!path.empty()) {
            std::ifstream in(path, std::ios::binary);
            std::ostringstream data;
            data << in.rdbuf();
            wasm = data.str();
        }
    }
    if (wasm.empty()) {
        GError* error = g_error_new_literal(g_quark_from_static_string("horeyeus-go"), 1, "Not found");
        webkit_uri_scheme_request_finish_error(request, error);
        g_error_free(error);
        return;
    }
    gpointer copy = g_malloc(wasm.size());
    std::memcpy(copy, wasm.data(), wasm.size());
    GInputStream* stream = g_memory_input_stream_new_from_data(copy, static_cast<gssize>(wasm.size()), g_free);
    WebKitURISchemeResponse* response = webkit_uri_scheme_response_new(stream, static_cast<gint64>(wasm.size()));
    webkit_uri_scheme_response_set_content_type(response, "application/wasm");
    SoupMessageHeaders* headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    soup_message_headers_append(headers, "Access-Control-Allow-Origin", origin.c_str());
    webkit_uri_scheme_response_set_http_headers(response, headers);  // takes the headers
    webkit_uri_scheme_request_finish_with_response(request, response);
    g_object_unref(response);
    g_object_unref(stream);
}

inline void register_go_runtime_scheme(WebKitWebContext* context) {
    webkit_web_context_register_uri_scheme(context, "horeyeus-go", on_go_runtime_request, nullptr, nullptr);
    WebKitSecurityManager* security = webkit_web_context_get_security_manager(context);
    webkit_security_manager_register_uri_scheme_as_secure(security, "horeyeus-go");
    webkit_security_manager_register_uri_scheme_as_cors_enabled(security, "horeyeus-go");
}

// The page policy does not cover <link rel=preconnect|preload|prefetch>: each can resolve a name of
// the app's choosing and so carry data out. They are WebKit features (2.42+, looked up at run time),
// switched off while a view shows a goudp:// page and back to their defaults afterwards.
inline void set_link_hints(WebKitWebView* view, bool enabled) {
    using List = void*;
    static const auto all = reinterpret_cast<List (*)()>(dlsym(RTLD_DEFAULT, "webkit_settings_get_all_features"));
    static const auto length = reinterpret_cast<size_t (*)(List)>(dlsym(RTLD_DEFAULT, "webkit_feature_list_get_length"));
    static const auto at = reinterpret_cast<void* (*)(List, size_t)>(dlsym(RTLD_DEFAULT, "webkit_feature_list_get"));
    static const auto name = reinterpret_cast<const char* (*)(void*)>(dlsym(RTLD_DEFAULT, "webkit_feature_get_identifier"));
    static const auto initial = reinterpret_cast<gboolean (*)(void*)>(dlsym(RTLD_DEFAULT, "webkit_feature_get_default_value"));
    static const auto set = reinterpret_cast<void (*)(WebKitSettings*, void*, gboolean)>(
        dlsym(RTLD_DEFAULT, "webkit_settings_set_feature_enabled"));
    WebKitSettings* settings = view ? webkit_web_view_get_settings(view) : nullptr;
    if (!settings || !all || !length || !at || !name || !initial || !set) return;
    static const List features = all();
    for (size_t i = 0; i < length(features); ++i) {
        void* feature = at(features, i);
        const std::string id = name(feature);
        if (id == "LinkPreconnect" || id == "LinkPreconnectEarlyHints" || id == "LinkPreload" || id == "LinkPrefetch" ||
            id == "SpeculationRulesPrefetch")
            set(settings, feature, enabled && initial(feature));
    }
}

struct GoUdpSession {
    WebKitWebView* view = nullptr;  // not used once stopped
    std::string url;                // the page's address, set when the helper starts
    std::string temp_dir;           // state of an isolated tab, removed with it
    GSubprocess* process = nullptr;
    GOutputStream* input = nullptr;
    GDataInputStream* output = nullptr;
    std::deque<std::string> pending;
    size_t queued = 0;
    bool writing = false, closing = false, stopped = false, exited = false, failed = false;

    ~GoUdpSession() {
        if (output) g_object_unref(output);
        if (process) g_object_unref(process);
    }
    void remove_temp() {
        std::error_code ec;
        if (!temp_dir.empty()) std::filesystem::remove_all(temp_dir, ec);
        temp_dir.clear();
    }
};
using GoUdp = std::shared_ptr<GoUdpSession>;

inline bool is_base64(const std::string& s) {
    for (unsigned char c : s)
        if (!std::isalnum(c) && c != '+' && c != '/' && c != '=') return false;
    return true;
}

// Hands one helper line to the page, and only to the page the helper was started for.
inline void go_udp_feed(const GoUdp& s, const std::string& kind, const std::string& value) {
    if (s->stopped) return;
    const gchar* now = webkit_web_view_get_uri(s->view);
    if (!now || s->url != now) return;
    std::string text;
    for (unsigned char c : value) {
        if (c == '\\' || c == '\'') text += '\\';
        text += c < 0x20 ? ' ' : static_cast<char>(c);
    }
    const std::string js = "window.horeyeusUDPFeed&&window.horeyeusUDPFeed('" + kind + "','" + text + "')";
    webkit_web_view_evaluate_javascript(s->view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

inline void go_udp_line(const GoUdp& s, const std::string& line) {
    const auto space = line.find(' ');
    const std::string kind = line.substr(0, space);
    const std::string value = space == std::string::npos ? std::string() : line.substr(space + 1);
    if (kind == "ID" || kind == "DATA" || kind == "APP" || kind == "MSG") {
        if (is_base64(value)) go_udp_feed(s, kind, value);
    } else if (kind == "STATE" || kind == "ERR") {
        s->failed = s->failed || kind == "ERR";
        go_udp_feed(s, kind, value);
    }
}

inline void go_udp_read(const GoUdp& s) {
    g_data_input_stream_read_line_async(s->output, 0, nullptr,
        +[](GObject*, GAsyncResult* result, gpointer data) {
            std::unique_ptr<GoUdp> held(static_cast<GoUdp*>(data));
            const GoUdp s = *held;
            gsize length = 0;
            char* line = g_data_input_stream_read_line_finish(s->output, result, &length, nullptr);
            if (!line) {
                s->exited = true;
                if (!s->failed) go_udp_feed(s, "ERR", "The goudp helper stopped.");
                if (s->stopped) s->remove_temp();
                return;
            }
            go_udp_line(s, std::string(line, length));
            g_free(line);
            go_udp_read(s);
        },
        new GoUdp(s));
}

// Writes the queued lines one after the other; never blocks the UI.
inline void go_udp_pump(const GoUdp& s) {
    if (s->writing || !s->input) return;
    if (s->pending.empty()) {
        if (s->closing) { g_output_stream_close(s->input, nullptr, nullptr); s->input = nullptr; }
        return;
    }
    s->writing = true;
    g_output_stream_write_all_async(s->input, s->pending.front().data(), s->pending.front().size(), 0, nullptr,
        +[](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<GoUdp> held(static_cast<GoUdp*>(data));
            const GoUdp s = *held;
            gsize written = 0;
            const bool ok = g_output_stream_write_all_finish(reinterpret_cast<GOutputStream*>(source), result, &written, nullptr);
            s->writing = false;
            s->queued -= s->pending.front().size();
            s->pending.pop_front();
            if (!ok) { s->pending.clear(); s->queued = 0; }
            go_udp_pump(s);
        },
        new GoUdp(s));
}

// "MSG <b64>" or "SAVE <b64>", checked: nothing else ever reaches the helper.
inline void go_udp_write(const GoUdp& s, const char* command, const std::string& payload) {
    const size_t limit = std::strcmp(command, "SAVE") == 0 ? 1400000 : 87400;  // base64 of 1 MiB, of 64 KiB
    if (s->stopped || s->exited || !s->input || payload.size() > limit || !is_base64(payload) ||
        s->queued > 4 * 1024 * 1024) return;
    s->pending.push_back(std::string(command) + " " + payload + "\n");
    s->queued += s->pending.back().size();
    go_udp_pump(s);
}

// Starts horeyeus-udp <url> <state-dir> without a shell. Call it for a tab that does not use Tor only.
inline void go_udp_start(const GoUdp& s, const std::string& data_dir, bool isolated) {
    if (s->process || s->stopped) return;
    const gchar* uri = webkit_web_view_get_uri(s->view);
    if (!uri || !is_valid_goudp_url(uri)) return;
    s->url = uri;
    const std::string helper = find_go_file("horeyeus-udp");
    if (helper.empty()) { go_udp_feed(s, "ERR", "horeyeus-udp is not installed (make go-udp)."); return; }
    std::string state = (std::filesystem::path(data_dir) / "udp").string();
    std::error_code ec;
    if (isolated) {
        std::string pattern = (platform::temp_root_dir() / "horeyeus-udp-XXXXXX").string();
        if (!mkdtemp(pattern.data())) { go_udp_feed(s, "ERR", "Cannot make a temporary directory."); return; }
        state = s->temp_dir = pattern;
    } else {
        std::filesystem::create_directories(data_dir, ec);
    }
    std::signal(SIGPIPE, SIG_IGN);  // a helper that died must not take the browser with it
    const gchar* argv[] = {helper.c_str(), s->url.c_str(), state.c_str(), nullptr};
    GError* error = nullptr;
    s->process = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE, &error);
    if (!s->process) {
        go_udp_feed(s, "ERR", error && error->message ? error->message : "Cannot start horeyeus-udp.");
        if (error) g_error_free(error);
        s->remove_temp();
        return;
    }
    s->input = g_subprocess_get_stdin_pipe(s->process);
    s->output = g_data_input_stream_new(g_subprocess_get_stdout_pipe(s->process));
    go_udp_read(s);
}

// Ends the helper: EOF lets it store what is queued, then it is killed. now = kill at once (Tor).
inline void go_udp_stop(const GoUdp& s, bool now) {
    if (!s || s->stopped) return;
    s->stopped = true;
    if (!s->process) { s->remove_temp(); return; }
    if (now || s->exited) {
        g_subprocess_force_exit(s->process);
        s->remove_temp();
        return;
    }
    s->closing = true;
    go_udp_pump(s);
    g_timeout_add(3000, +[](gpointer data) -> gboolean {
        std::unique_ptr<GoUdp> held(static_cast<GoUdp*>(data));
        g_subprocess_force_exit((*held)->process);
        (*held)->remove_temp();
        return 0;
    }, new GoUdp(s));
}

} // namespace horeyeus
