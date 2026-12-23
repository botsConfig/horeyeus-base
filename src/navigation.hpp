#pragma once
// Turns what the user types in the address bar into a URL or search, and parses web addresses (all platforms).

#include "config.hpp"
#include "go_pages.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

// ==================== WEB ADDRESS PARSING ====================
struct WebAddress {
    std::string scheme;
    std::string host;
    std::string port;
    std::string path;
    bool valid = false;
};

inline bool is_browser_ipv6_host(const std::string& host) {
    if (host.size() < 4 || host.front() != '[' || host.back() != ']') return false;
    const std::string address = host.substr(1, host.size() - 2);
    const auto compressed = address.find("::");
    if (address.find(":::") != std::string::npos ||
        (compressed != std::string::npos && address.find("::", compressed + 2) != std::string::npos)) return false;
    if (compressed == std::string::npos && (address.front() == ':' || address.back() == ':')) return false;
    size_t groups = 0;
    for (size_t start = 0; start < address.size();) {
        const auto end = address.find(':', start);
        const auto group = address.substr(start, end == std::string::npos ? end : end - start);
        if (!group.empty()) {
            if (group.find('.') != std::string::npos) {
                if (end != std::string::npos || group.back() == '.') return false;
                size_t octets = 0;
                for (size_t offset = 0; offset < group.size();) {
                    const auto dot = group.find('.', offset);
                    const auto octet = group.substr(offset, dot == std::string::npos ? dot : dot - offset);
                    if (octet.empty() || octet.size() > 3 || (octet.size() > 1 && octet.front() == '0') ||
                        !std::all_of(octet.begin(), octet.end(), [](unsigned char c) { return std::isdigit(c); }) ||
                        std::stoul(octet) > 255) return false;
                    ++octets;
                    if (dot == std::string::npos) break;
                    offset = dot + 1;
                }
                if (octets != 4) return false;
                groups += 2;
                break;
            }
            if (group.size() > 4 || !std::all_of(group.begin(), group.end(),
                    [](unsigned char c) { return std::isxdigit(c); })) return false;
            ++groups;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return compressed == std::string::npos ? groups == 8 : groups < 8;
}

inline bool is_browser_domain(const std::string& host) {
    if (host.empty() || host.size() > 253 || host.find('.') == std::string::npos || host.back() == '.') return false;
    for (size_t start = 0; start < host.size();) {
        const auto end = host.find('.', start);
        const auto label = host.substr(start, end == std::string::npos ? end : end - start);
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-' ||
            !std::all_of(label.begin(), label.end(), [](unsigned char c) {
                return std::isalnum(c) || c == '-';
            })) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

inline WebAddress parse_web_address(const std::string& raw) {
    static const std::regex re(
        R"(^(https?)://(\[[0-9a-fA-F:.]+\]|[A-Za-z0-9.-]+)(?::([0-9]{1,5}))?([^\s\\]*)$)",
        std::regex::icase);
    std::smatch m;
    WebAddress u;
    if (!std::regex_match(raw, m, re)) return u;
    u.scheme = m[1];
    u.host = m[2];
    u.port = m[3];
    u.path = m[4];
    for (char& c : u.scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : u.host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!u.port.empty()) {
        try {
            unsigned long p = std::stoul(u.port);
            if (p < 1 || p > 65535) return u;
        } catch (...) {
            return u;
        }
    }
    if (u.host.empty()) return u;
    if (u.host.front() == '[') {
        if (!is_browser_ipv6_host(u.host)) return u;
    } else if (u.host != "localhost" && u.host != "127.0.0.1" && !is_browser_domain(u.host)) {
        return u;
    }
    if (!u.path.empty() && u.path.front() != '/' && u.path.front() != '?' && u.path.front() != '#') {
        return u;
    }
    const size_t qh = u.path.find_first_of("?#");
    if (qh != std::string::npos) u.path = u.path.substr(0, qh);
    if (u.path.empty()) u.path = "/";
    if ((u.port == "80" && u.scheme == "http") || (u.port == "443" && u.scheme == "https")) {
        u.port.clear();
    }
    u.valid = true;
    return u;
}

// ==================== ORIGIN AND TRACKING PARAMETERS ====================
inline std::string url_origin_of(const std::string& raw) {
    WebAddress u = parse_web_address(raw);
    if (!u.valid) return {};
    return u.scheme + "://" + u.host + (u.port.empty() ? "" : (":" + u.port));
}

inline std::string strip_tracking_parameters(const std::string& url) {
    const size_t q = url.find('?');
    if (q == std::string::npos) return url;
    const size_t h = url.find('#', q);
    std::string out = url.substr(0, q);
    std::istringstream in(url.substr(q + 1, h == std::string::npos ? h : h - q - 1));
    std::string part;
    bool first = true;
    while (std::getline(in, part, '&')) {
        if (part.empty()) continue;
        std::string key = part.substr(0, part.find('='));
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (key.rfind("utm_", 0) == 0 || key.rfind("mc_", 0) == 0 ||
            key == "fbclid" || key == "gclid" || key == "dclid" ||
            key == "msclkid" || key == "igshid" || key == "yclid") {
            continue;
        }
        out += (first ? "?" : "&") + part;
        first = false;
    }
    if (h != std::string::npos) out += url.substr(h);
    return out;
}

// ==================== ADDRESS BAR INPUT ====================
// The address bar on every native platform uses the same routing rules.
inline std::string normalize_browser_input(const std::string& raw, const UserConfig& cfg) {
    const auto first = raw.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) return "horeyeus://home/";
    // Old bookmarks/history/links from pre-rename builds use prowseir:// and the old origin.
    const std::string s = migrate_legacy_url(raw.substr(first, raw.find_last_not_of(" \t\r\n\f\v") - first + 1));
    std::string lower = s;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    for (const char* page : {"home", "bookmarks", "reading", "settings", "extensions", "notes", "passwords", "ai"}) {
        const std::string p(page);
        if (p == "ai" && !kAiCompanionAvailable) continue;
        if (lower == p || lower == "about:" + p || lower == "horeyeus://" + p)
            return "horeyeus://" + p + "/";
        if (lower.rfind("horeyeus://" + p + "/", 0) == 0)
            return "horeyeus://" + p + "/" + s.substr(("horeyeus://" + p + "/").size());
        if (lower.rfind("horeyeus://" + p + "?", 0) == 0)
            return "horeyeus://" + p + "/" + s.substr(("horeyeus://" + p).size());
    }
    const std::array<std::pair<const char*, const char*>, 5> shortcuts = {{
        {"?w", "https://en.wikipedia.org/w/index.php?search="},
        {"?s", "https://scholar.google.com/scholar?q="},
        {"?b", "https://search.brave.com/search?q="},
        {"?ddg", "https://duckduckgo.com/?q="},
        {"?sp", "https://www.startpage.com/sp/search?query="}
    }};
    for (const auto& [bang, target] : shortcuts) {
        const std::string key(bang);
        if (lower.rfind(key, 0) == 0 && s.size() > key.size() &&
            std::isspace(static_cast<unsigned char>(s[key.size()]))) {
            const auto query = s.find_first_not_of(" \t\r\n\f\v", key.size());
            return std::string(target) + url_encode(query == std::string::npos ? "" : s.substr(query));
        }
    }
    for (const char* scheme : {"file://", "horeyeus://"}) {
        if (lower.rfind(scheme, 0) == 0) return s;
    }
    if (lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0) {
        if (parse_web_address(s).valid && s.find_first_of(" \t\r\n\f\v<>\"'\\") == std::string::npos) {
            return cfg.strip_tracking_params ? strip_tracking_parameters(s) : s;
        }
        return cfg.search_url_for(url_encode(s));
    }
    if (is_go_url(s)) return go_target_url(s).empty() ? cfg.search_url_for(url_encode(s)) : s;
    if (is_goudp_url(s)) return is_valid_goudp_url(s) ? s : cfg.search_url_for(url_encode(s));
    if (lower == "about:blank") return s;

    std::error_code ec;
    if (s.front() == '/' && std::filesystem::exists(s, ec)) return "file://" + s;

    const auto authority_end = lower.find_first_of("/?#");
    std::string host = lower.substr(0, authority_end);
    if (host.empty()) return cfg.search_url_for(url_encode(s));
    bool local = false;
    bool valid_port = true;
    const auto colon = host.rfind(':');
    const bool bracketed = host.front() == '[' && host.find(']') != std::string::npos;
    if (colon != std::string::npos && (!bracketed || colon > host.find(']'))) {
        const auto port = host.substr(colon + 1);
        valid_port = !port.empty() && port.size() <= 5 &&
                     std::all_of(port.begin(), port.end(), [](unsigned char c) { return std::isdigit(c); });
        if (valid_port) valid_port = std::stoul(port) > 0 && std::stoul(port) <= 65535;
        host.resize(colon);
    }
    const bool ipv6 = is_browser_ipv6_host(host);
    local = host == "localhost" || host == "[::1]" || host == "127.0.0.1";
    const bool domain = is_browser_domain(host);
    if (valid_port && s.find_first_of(" \t\r\n\f\v<>\"'\\") == std::string::npos &&
        (local || domain || ipv6)) {
        const std::string resolved = std::string(local ? "http://" : "https://") + s;
        return cfg.strip_tracking_params ? strip_tracking_parameters(resolved) : resolved;
    }

    // Unknown protocols (including javascript:/data:) are search text, never executable URLs.
    return cfg.search_url_for(url_encode(s));
}

} // namespace horeyeus
