#pragma once
// Prowseir built-in market & forum: native connection to the project API (by roman a. s. arco).
// The built-in pages (horeyeus://market/, horeyeus://forum/) never talk to the network themselves.
// They call same-origin horeyeus://<page>/__api/<endpoint>?t=<bridge token>..., and the browser makes
// the request natively (curl, like the updater): it identifies as the Prowseir client (the server's
// gate only serves this client), adds the signed-in account token from a private temp header file
// (never on the command line, never visible to the page), and follows whole-browser Tor when on.

#include "updater.hpp"

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace horeyeus::community {

// ==================== REQUEST VALIDATION ====================
inline bool allowed_endpoint(const std::string& e) { return e == "extensions" || e == "forum"; }

// Query strings are forwarded only when they use plain URL characters.
inline bool safe_query(const std::string& q) {
    if (q.size() > 2048) return false;
    for (char c : q) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '~' || c == '%' ||
              c == '=' || c == '&' || c == '+'))
            return false;
    }
    return true;
}

inline std::string client_token(const std::string& theme) {
    static const char* kThemes[] = {"obsidian", "oled", "light", "cyberpunk", "solarized", "emerald", "crimson"};
    std::string t = "obsidian";
    for (const char* k : kThemes) if (theme == k) t = theme;
    return std::string("Horeyeus/") + updater::kHorEyeUsVersion + " (Base; Theme/" + t + ")";
}

// ==================== NATIVE REQUEST ====================
struct Response {
    int status = 0;
    std::string body;
    std::string error;
};

inline Response request(const std::string& origin, const std::string& endpoint, const std::string& query,
                        const std::string& post_json, const std::string& account_token, const std::string& theme,
                        const std::string& proxy_uri, const std::string& tmp_dir) {
    Response r;
    if (!allowed_endpoint(endpoint) || !safe_query(query)) { r.status = 400; r.error = "invalid request"; return r; }
    if (post_json.size() > 1024 * 1024) { r.status = 413; r.error = "request too large"; return r; }
    const std::string url = origin + "/api/" + endpoint + (query.empty() ? "" : "?" + query);
    if (!updater::is_safe_update_url(url)) { r.status = 400; r.error = "unsafe address"; return r; }
#if defined(_WIN32)
    const std::string curl_bin = "curl.exe";
#else
    const std::string curl_bin = "curl";
#endif
    const std::string client = client_token(theme);
    std::vector<std::string> args = {curl_bin, "--silent", "--show-error", "--max-time", "15", "--connect-timeout", "6",
                                     "-H", "User-Agent: " + client, "-H", "X-Horeyeus-Client: " + client,
                                     "-H", "Accept: application/json", "-w", "\n__HX_STATUS__%{http_code}"};
    std::filesystem::path auth_file, body_file;
    std::error_code ec;
    std::random_device rd;
    const std::string rnd = std::to_string(rd()) + std::to_string(rd());
    if (!account_token.empty() && !tmp_dir.empty()) {
        std::filesystem::create_directories(tmp_dir, ec);
        auth_file = std::filesystem::path(tmp_dir) / (".hx_auth_" + rnd);
        { std::ofstream(auth_file, std::ios::trunc) << "Authorization: Bearer " << account_token << "\n"; }
        std::filesystem::permissions(auth_file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::replace, ec);
        args.push_back("-H");
        args.push_back("@" + auth_file.string());
    }
    if (!post_json.empty()) {
        std::filesystem::create_directories(tmp_dir, ec);
        body_file = std::filesystem::path(tmp_dir) / (".hx_body_" + rnd);
        { std::ofstream(body_file, std::ios::binary | std::ios::trunc) << post_json; }
        args.insert(args.end(), {"-H", "Content-Type: application/json", "--data-binary", "@" + body_file.string()});
    }
    if (!proxy_uri.empty() && (proxy_uri.rfind("socks5://127.0.0.1:", 0) == 0 || proxy_uri.rfind("socks5h://127.0.0.1:", 0) == 0)) {
        args.push_back("--proxy");
        args.push_back("socks5h://" + proxy_uri.substr(proxy_uri.find("://") + 3));
    }
    args.push_back(url);
    int code = -1;
    std::string out;
    updater::detail::run_argv(args, &out, &code);
    if (!auth_file.empty()) std::filesystem::remove(auth_file, ec);
    if (!body_file.empty()) std::filesystem::remove(body_file, ec);
    const size_t mark = out.rfind("\n__HX_STATUS__");
    if (mark == std::string::npos) {
        r.status = 502;
        r.error = (code == 6 || code == 7) ? "Can't reach horeyeus.com (offline?)" : "The request failed.";
        return r;
    }
    try { r.status = std::stoi(out.substr(mark + 14)); } catch (...) { r.status = 502; }
    r.body = out.substr(0, mark);
    if (r.status == 0) { r.status = 502; r.error = "Can't reach horeyeus.com (offline?)"; }
    return r;
}

// JSON for the page when the native request itself failed.
inline std::string error_json(const std::string& message) {
    std::string esc;
    for (char c : message) { if (c == '"' || c == '\\') esc.push_back('\\'); if (static_cast<unsigned char>(c) >= 0x20) esc.push_back(c); }
    return "{\"error\":\"" + esc + "\"}";
}

} // namespace horeyeus::community
