#pragma once
// Turns what the user types in the address bar into a URL or search, and parses web addresses (all platforms).

#include "config.hpp"
#include "go_pages.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <optional>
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

// ==================== SEARCH ENGINE NAMES ====================
// The names a person can type for the search engine setting (case-insensitive; "wiki" is the short form of wikipedia).
inline bool is_known_engine(const std::string& name) {
    std::string n;
    for (unsigned char c : name) n += static_cast<char>(std::tolower(c));
    for (const char* e : {"ddg", "wikipedia", "wiki", "scholar", "brave", "startpage", "custom"}) {
        if (n == e) return true;
    }
    return false;
}

inline std::string known_engines_hint() { return "ddg, wikipedia, scholar, brave, startpage, custom"; }

// ==================== ADDRESS BAR HELPERS ====================
inline bool is_ipv4_literal(const std::string& host) {
    size_t octets = 0;
    for (size_t offset = 0; offset <= host.size();) {
        const auto dot = host.find('.', offset);
        const auto octet = host.substr(offset, dot == std::string::npos ? std::string::npos : dot - offset);
        if (octet.empty() || octet.size() > 3 ||
            !std::all_of(octet.begin(), octet.end(), [](unsigned char c) { return std::isdigit(c); }) ||
            std::stoul(octet) > 255) return false;
        ++octets;
        if (dot == std::string::npos) break;
        offset = dot + 1;
    }
    return octets == 4;
}

// Names that only exist on the local network (name.local, printer.lan): these rarely have a certificate.
inline bool is_local_network_host(const std::string& host) {
    for (const char* suffix : {".local", ".localhost", ".lan"}) {
        const std::string sfx(suffix);
        if (host.size() > sfx.size() && host.compare(host.size() - sfx.size(), sfx.size(), sfx) == 0) return true;
    }
    return false;
}

// A path on this computer as a file:// address; characters that would end the path in a URL are escaped.
inline std::string file_url_for_path(const std::string& path) {
    std::string out = "file://";
    for (unsigned char c : path) {
        if (c == ' ') out += "%20";
        else if (c == '#') out += "%23";
        else if (c == '?') out += "%3F";
        else if (c == '%') out += "%25";
        else out += static_cast<char>(c);
    }
    return out;
}

// "/home/u/a.html": absolute, no spaces or markup, at least two parts and a file extension on the last one.
inline bool looks_like_absolute_file_path(const std::string& s) {
    if (s.size() < 3 || s[0] != '/' || s[1] == '/') return false;
    if (s.find_first_of(" \t\r\n\f\v<>\"'\\") != std::string::npos) return false;
    const auto slash = s.rfind('/');
    if (slash == 0) return false;
    const auto dot = s.find('.', slash + 1);
    return dot != std::string::npos && dot > slash + 1 && dot + 1 < s.size();
}

// Common mistakes in the start of an address: "htps://x.org", "http//x.org", "http:/x.org", "http:x.org".
// Returns the corrected address, or "" when `s` has no such mistake (or what follows does not look like an address).
inline std::string fix_scheme_typo(const std::string& s) {
    std::string lower = s;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    struct Typo { const char* prefix; bool secure; };
    static const Typo typos[] = {
        {"htp://", false}, {"htps://", true}, {"hhtp://", false}, {"hhtps://", true},
        {"http//", false}, {"https//", true}, {"http:/", false}, {"https:/", true},
        {"http:", false}, {"https:", true}};
    for (const Typo& t : typos) {
        const std::string prefix(t.prefix);
        if (lower.rfind(prefix, 0) != 0) continue;
        const std::string rest = s.substr(prefix.size());
        if (rest.empty() || rest[0] == '/' || std::isspace(static_cast<unsigned char>(rest[0]))) continue;
        if (!std::isalnum(static_cast<unsigned char>(rest[0])) && rest[0] != '[') continue;
        if (rest.find_first_of(" \t\r\n\f\v<>\"'\\") != std::string::npos) continue;
        std::string authority = rest.substr(0, rest.find_first_of("/?#"));
        const auto colon = authority.rfind(':');
        if (colon != std::string::npos && authority.front() != '[') authority.resize(colon);
        std::string host_lower = authority;
        for (char& c : host_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const bool host_ok = host_lower == "localhost" || is_browser_domain(host_lower) || is_browser_ipv6_host(host_lower);
        if (!host_ok) continue;
        return std::string(t.secure ? "https://" : "http://") + rest;
    }
    return {};
}

// What to put in the address bar after a paste: one clean address or one line of text.
//  - a URL broken over several long lines is joined;
//  - a longer text that contains a URL gives that URL (the first one);
//  - anything else is trimmed, with line breaks turned into single spaces.
inline std::string clean_pasted_input(const std::string& clipboard) {
    const char* ws = " \t\r\n\f\v";
    const auto a = clipboard.find_first_not_of(ws);
    if (a == std::string::npos) return {};
    const std::string t = clipboard.substr(a, clipboard.find_last_not_of(ws) - a + 1);
    if (t.find_first_of("\r\n") == std::string::npos && t.find_first_of(" \t") == std::string::npos) return t;

    auto lower_of = [](std::string x) {
        for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    const std::string lower = lower_of(t);
    auto has_scheme_at = [&](size_t p) {
        return lower.compare(p, 7, "http://") == 0 || lower.compare(p, 8, "https://") == 0;
    };

    // Lines of the text, trimmed, without empty ones.
    std::vector<std::string> lines;
    {
        std::string line;
        for (size_t i = 0; i <= t.size(); ++i) {
            if (i == t.size() || t[i] == '\n' || t[i] == '\r') {
                const auto b = line.find_first_not_of(" \t");
                if (b != std::string::npos) lines.push_back(line.substr(b, line.find_last_not_of(" \t") - b + 1));
                line.clear();
            } else {
                line += t[i];
            }
        }
    }

    // A URL wrapped over lines: starts with a scheme, no spaces anywhere, every line but the last is long
    // (a short first line is more likely a URL followed by a word on its own line), no second scheme.
    if (lines.size() > 1 && has_scheme_at(0)) {
        bool wrapped = true;
        std::string joined;
        for (size_t i = 0; i < lines.size() && wrapped; ++i) {
            if (lines[i].find_first_of(" \t") != std::string::npos) wrapped = false;
            if (i + 1 < lines.size() && lines[i].size() < 30) wrapped = false;
            if (i > 0 && (lines[i].find("://") != std::string::npos)) wrapped = false;
            joined += lines[i];
        }
        if (wrapped) return joined;
    }

    // The first URL inside a longer text.
    for (size_t p = 0; p < lower.size(); ++p) {
        if ((p == 0 || !std::isalnum(static_cast<unsigned char>(lower[p - 1]))) && has_scheme_at(p)) {
            size_t e = t.find_first_of(" \t\r\n\f\v<>\"'", p);
            if (e == std::string::npos) e = t.size();
            std::string url = t.substr(p, e - p);
            while (!url.empty()) {
                const char c = url.back();
                if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == ']' || c == '}') url.pop_back();
                else if (c == ')' && std::count(url.begin(), url.end(), '(') < std::count(url.begin(), url.end(), ')')) url.pop_back();
                else break;
            }
            if (url.size() > (lower.compare(p, 8, "https://") == 0 ? 8u : 7u)) return url;
        }
    }

    // Plain words: one line.
    std::string out;
    bool in_break = false;
    for (char c : t) {
        if (c == '\n' || c == '\r') {
            while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
            in_break = true;
            continue;
        }
        if (in_break && (c == ' ' || c == '\t')) continue;
        if (in_break) { out += ' '; in_break = false; }
        out += c;
    }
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
    // "? text" and "?example.org" force a search of what follows. ("?word" without a dot stays a plain search of
    // everything typed, as before.)
    if (s.size() > 1 && s[0] == '?') {
        const auto query = s.find_first_not_of(" \t\r\n\f\v", 1);
        if (query != std::string::npos && (query > 1 || s.find_first_of(".:/", 1) != std::string::npos))
            return cfg.search_url_for(url_encode(s.substr(query)));
    }
    for (const char* scheme : {"file://", "horeyeus://"}) {
        if (lower.rfind(scheme, 0) == 0) return s;
    }
    {
        const std::string fixed = fix_scheme_typo(s);
        if (!fixed.empty()) return normalize_browser_input(fixed, cfg);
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
    if (s.front() == '/' && (std::filesystem::exists(s, ec) || looks_like_absolute_file_path(s))) return file_url_for_path(s);
    // "intranet/": one word and a slash is a machine on the local network.
    if (s.size() > 2 && s.back() == '/' && std::isalpha(static_cast<unsigned char>(s.front())) && std::all_of(s.begin(), s.end() - 1, [](unsigned char c) { return std::isalnum(c) || c == '-'; }) &&
        s.front() != '-') {
        return "http://" + s;
    }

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
    const bool ipv4 = is_ipv4_literal(host);
    // Numbers with dots that are not an IPv4 address ("3.14") are not a web address.
    const bool numeric = !host.empty() && std::all_of(host.begin(), host.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; });
    const bool domain = is_browser_domain(host) && (!numeric || ipv4);
    if (valid_port && s.find_first_of(" \t\r\n\f\v<>\"'\\") == std::string::npos &&
        (local || domain || ipv6)) {
        const bool plain_http = local || ipv4 || is_local_network_host(host);
        const std::string resolved = std::string(plain_http ? "http://" : "https://") + s;
        return cfg.strip_tracking_params ? strip_tracking_parameters(resolved) : resolved;
    }

    // Unknown protocols (including javascript:/data:) are search text, never executable URLs.
    return cfg.search_url_for(url_encode(s));
}

// ==================== HTTPS FIRST, FALLBACK, INTRANET HINT, HISTORY RULE ====================
// What the address bar does today with input that has no scheme (unchanged by these helpers): a web address
// ("example.org", "example.org:8443/x") becomes https://...; localhost, [::1], 127.0.0.1, any IPv4 literal and
// names ending in .local, .localhost or .lan become http://...; "word/" becomes http://word/; everything else
// is a search. An explicit http:// or https:// typed by the user is kept as typed.
//
// https_first(typed): the address a scheme-less web address opens, per those rules, and nothing else: input that
// already has a scheme (http://, https://, file://, ...), searches, and internal pages come back exactly as typed.
inline std::string https_first(const std::string& typed_url) {
    const auto first = typed_url.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) return typed_url;
    const std::string t = typed_url.substr(first, typed_url.find_last_not_of(" \t\r\n\f\v") - first + 1);
    const auto scheme_end = t.find("://");
    if (scheme_end != std::string::npos && t.find_first_of("/?#") >= scheme_end) return typed_url;  // explicit scheme
    if (t.find_first_of(" \t\r\n\f\v<>\"'\\") != std::string::npos) return typed_url;
    if (t.front() == '?') return typed_url;
    const UserConfig cfg;  // the default configuration: tracking parameters untouched
    const std::string resolved = normalize_browser_input(t, cfg);
    if (resolved == cfg.search_url_for(url_encode(t))) return typed_url;  // it would be a search
    if (resolved.rfind("https://", 0) == 0 || resolved.rfind("http://", 0) == 0) return resolved;
    return typed_url;
}

// http_fallback_for(https_url, error_domain, error_code, tls_error, message): when an https:// address that the
// browser chose by itself (a scheme-less address, see https_first) could not be reached, the http:// address to
// offer instead; nullopt when no fallback is allowed. Allowed only for connection-level failures:
//   GIO errors (domain "g-io-error-quark"): CONNECTION_REFUSED 39, TIMED_OUT 24, HOST_UNREACHABLE 37,
//   NETWORK_UNREACHABLE 38. Any other domain counts only when `message` says refused / timed out / unreachable
//   (WebKitGTK reports libsoup failures that way) and says nothing about TLS, SSL, certificates or handshakes.
// Never when `tls_error` is true, never for an address with a port other than 443, never for a name that does not
// parse as a web address. The caller must call this only for the original https:// address of a navigation and only
// once: the result is an http:// address, and an http:// address gives nullopt, so a fallback is never repeated.
// The caller must not use it for an https:// address the user typed explicitly.
inline std::optional<std::string> http_fallback_for(const std::string& https_url, const std::string& error_domain,
                                                    int error_code, bool tls_error, const std::string& message = {}) {
    if (tls_error) return std::nullopt;
    if (https_url.size() < 9 || !std::equal(https_url.begin(), https_url.begin() + 8, "https://",
            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; })) return std::nullopt;
    const WebAddress a = parse_web_address(https_url);
    if (!a.valid || !a.port.empty()) return std::nullopt;  // the parser drops :443; any other port stays
    auto lower = [](std::string x) {
        for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    const std::string d = lower(error_domain), m = lower(message);
    auto has = [&](const char* needle) { return m.find(needle) != std::string::npos; };
    const bool tls_words = has("tls") || has("ssl") || has("certificate") || has("handshake") || has("secure connection");
    if (tls_words) return std::nullopt;
    bool connection_level = false;
    if (d.find("g-io") != std::string::npos || d.find("gio") != std::string::npos) {
        connection_level = error_code == 39 || error_code == 24 || error_code == 37 || error_code == 38;
    } else {
        connection_level = has("connection refused") || has("timed out") || has("timeout") || has("unreachable");
    }
    if (!connection_level) return std::nullopt;
    // Same address with http://, without a ":443" that would now point at the wrong port.
    std::string rest = https_url.substr(8);
    const auto auth_end = rest.find_first_of("/?#");
    std::string authority = rest.substr(0, auth_end);
    const std::string tail = auth_end == std::string::npos ? std::string() : rest.substr(auth_end);
    if (authority.size() > 4 && authority.compare(authority.size() - 4, 4, ":443") == 0) authority.resize(authority.size() - 4);
    return "http://" + authority + tail;
}

// intranet_candidate(input): for a single lowercase word (letters, digits, hyphens; 2 to 63 characters; starts with
// a letter, does not end with a hyphen; no dots, no spaces) the address "http://<word>/", so that a results page can
// offer "Did you mean http://router/?". It only suggests: it never changes where the input goes.
inline std::optional<std::string> intranet_candidate(const std::string& input) {
    const auto a = input.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return std::nullopt;
    const std::string w = input.substr(a, input.find_last_not_of(" \t\r\n\f\v") - a + 1);
    if (w.size() < 2 || w.size() > 63 || !(w.front() >= 'a' && w.front() <= 'z') || w.back() == '-') return std::nullopt;
    for (char c : w) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return std::nullopt;
    }
    return "http://" + w + "/";
}

// should_record_history(url, is_isolated_or_tor): pages of normal tabs on the web (http, https) and local files
// (file) are written to the history; isolated and Tor tabs, internal pages (horeyeus://, the old prowseir://),
// goudp://, go://, about:, data:, blob:, javascript:, view-source:, empty addresses and unknown schemes are not.
inline bool should_record_history(const std::string& url, bool is_isolated_or_tor) {
    if (is_isolated_or_tor || url.empty()) return false;
    std::string lower;
    for (size_t i = 0; i < url.size() && i < 16; ++i) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(url[i])));
    return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0 || lower.rfind("file://", 0) == 0;
}

} // namespace horeyeus
