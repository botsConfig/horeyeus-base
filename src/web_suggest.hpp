#pragma once

// Live search suggestions from the search provider (every platform). Plain C++: each port only starts
// fetch_web_suggestions() on a background thread and shows suggest_merge_web() of what comes back.
// Setting: UserConfig::web_suggestions_enabled (on by default). Never used while Tor mode is on: the
// typed text is not sent anywhere then, not even through the Tor proxy.

#include "config.hpp"
#include "history_suggest.hpp"
#include "updater.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus {

// How long one live-suggestion request may take in all before the answer is no longer worth showing.
inline constexpr int kWebSuggestTimeoutMs = 800;

// The provider's suggestion address for an already URL-encoded query. Every one answers in OpenSearch
// form: ["typed",["a","b",...]]. Engines without an open suggestion service use DuckDuckGo's.
inline std::string web_suggest_url(const std::string& engine, const std::string& encoded_query) {
    if (engine == "brave") return "https://search.brave.com/api/suggest?q=" + encoded_query;
    if (engine == "wikipedia" || engine == "wiki")
        return "https://en.wikipedia.org/w/api.php?action=opensearch&limit=8&search=" + encoded_query;
    return "https://duckduckgo.com/ac/?type=list&q=" + encoded_query;
}

namespace web_suggest_detail {

inline void skip_ws(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

inline int hex4(const std::string& s, size_t i) {
    if (i + 4 > s.size()) return -1;
    int v = 0;
    for (size_t k = 0; k < 4; ++k) {
        const char c = s[i + k];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        v = v * 16 + d;
    }
    return v;
}

inline void put_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// A JSON string starting at s[i] == '"'. False on anything malformed; i ends after the closing quote.
inline bool read_string(const std::string& s, size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if (c != '\\') { out += c; continue; }
        if (i >= s.size()) return false;
        const char e = s[i++];
        switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                int cp = hex4(s, i);
                if (cp < 0) return false;
                i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {  // high surrogate: needs its low half
                    if (i + 6 > s.size() || s[i] != '\\' || s[i + 1] != 'u') return false;
                    const int lo = hex4(s, i + 2);
                    if (lo < 0xDC00 || lo > 0xDFFF) return false;
                    i += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return false;
                }
                put_utf8(out, static_cast<unsigned>(cp));
                break;
            }
            default: return false;
        }
    }
    return false;  // no closing quote
}

inline bool entry_ok(const std::string& e) {
    if (e.empty() || e.size() > 200) return false;
    for (unsigned char c : e) if (c < 0x20 || c == 0x7f) return false;
    return true;
}

// Typed text (already suggest_normalize()d) that is an internal address or a search shortcut: never sent out.
inline bool blocked_prefix(const std::string& t) {
    for (const char* p : {"perow://", "goudp://", "go://", "file:", "about:", "?w", "?s", "?b"}) {
        if (t.rfind(p, 0) == 0) return true;
    }
    return false;
}

inline bool is_alpha(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }

// "scheme://..." or one of the opaque schemes (mailto:, data:, javascript:, ...).
inline bool has_scheme(const std::string& t) {
    size_t i = 0;
    if (t.empty() || !is_alpha(static_cast<unsigned char>(t[0]))) return false;
    while (i < t.size() && (is_alpha(static_cast<unsigned char>(t[i])) || is_digit(static_cast<unsigned char>(t[i])) ||
                            t[i] == '+' || t[i] == '-' || t[i] == '.')) ++i;
    if (i >= t.size() || t[i] != ':') return false;
    if (t.compare(i, 3, "://") == 0) return true;
    if (i + 1 < t.size() && t[i + 1] == ' ') return false;  // "data: structures" is a search, not an address
    const std::string scheme = t.substr(0, i);
    for (const char* p : {"mailto", "tel", "data", "javascript", "blob", "view-source", "magnet", "ftp", "wss",
                          "http", "https", "ipfs", "sftp"}) {
        if (scheme == p) return true;
    }
    return false;
}

// The part before the first '/', '?' or '#': host, optional ":port".
inline std::string host_part(const std::string& token) {
    const size_t e = token.find_first_of("/?#");
    return e == std::string::npos ? token : token.substr(0, e);
}

// Typed text as one token (no spaces) that reads as an address: host.tld, www.x, IPv4 (also a prefix of one),
// IPv6, localhost, host:port, each with or without a path.
inline bool looks_like_address(const std::string& token) {
    if (token.empty()) return false;
    std::string h = host_part(token);
    if (h.empty()) return false;
    // IPv6 in brackets, or bare hex-and-colons with at least two colons
    if (h[0] == '[') return h.find(':') != std::string::npos;
    size_t colons = 0;
    bool hexish = true;
    for (char c : h) {
        if (c == ':') ++colons;
        else if (!(is_digit(static_cast<unsigned char>(c)) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) hexish = false;
    }
    if (colons >= 2 && hexish) return true;
    // optional :port
    const size_t colon = h.rfind(':');
    bool had_port = false;
    if (colon != std::string::npos) {
        const std::string port = h.substr(colon + 1);
        if (port.empty() || port.size() > 5) return false;
        for (char c : port)
            if (!is_digit(static_cast<unsigned char>(c))) return false;
        h = h.substr(0, colon);
        had_port = true;
        if (h.empty()) return false;
    }
    if (h == "localhost" || (!had_port && h.size() > 9 && h.compare(h.size() - 10, 10, ".localhost") == 0)) return true;
    if (h.rfind("www.", 0) == 0) return true;
    // digits and dots only: IPv4, complete or still being typed (two dots or more)
    bool digits_dots = true;
    size_t dots = 0;
    for (char c : h) {
        if (c == '.') ++dots;
        else if (!is_digit(static_cast<unsigned char>(c))) digits_dots = false;
    }
    if (digits_dots) return dots >= 2 || (dots == 1 && had_port);
    // host.tld: labels of letters, digits, '-', '_' or non-ASCII bytes; last label is a 2+ letter TLD or xn--
    size_t last_dot = h.rfind('.');
    if (last_dot == std::string::npos) return had_port;  // "intranet:8080"
    if (last_dot == 0) return false;
    size_t label = 0;
    for (size_t i = 0; i < h.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(h[i]);
        if (c == '.') {
            if (label == 0) return false;
            label = 0;
            continue;
        }
        if (!(is_alpha(c) || is_digit(c) || c == '-' || c == '_' || c >= 0x80)) return false;
        ++label;
    }
    const std::string tld = h.substr(last_dot + 1);
    if (tld.empty()) return false;  // "example." still being typed
    if (tld.rfind("xn--", 0) == 0) return true;
    if (tld.size() < 2) return false;
    for (unsigned char c : tld)
        if (!is_alpha(c)) return false;
    return true;
}

// A token that looks like a secret, API key, hash or session id.
inline bool looks_like_secret(const std::string& token) {
    if (token.size() >= 20) {
        bool letter = false, digit = false;
        for (unsigned char c : token) {
            if (is_alpha(c)) letter = true;
            else if (is_digit(c)) digit = true;
        }
        if (letter && digit) return true;
    }
    if (token.size() >= 32) {
        bool hex = true, b64 = true, marker = false;
        for (unsigned char c : token) {
            if (!(is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) hex = false;
            if (!(is_alpha(c) || is_digit(c) || c == '+' || c == '/' || c == '=' || c == '_' || c == '-')) b64 = false;
            if (is_digit(c) || c == '+' || c == '/' || c == '=') marker = true;
        }
        if (hex || (b64 && marker)) return true;
    }
    return false;
}

}  // namespace web_suggest_detail

// Pure parser for ["typed",["a","b",...]] (anything after the inner list is ignored). Empty on anything
// malformed. Entries that are empty, longer than 200 bytes or hold control characters are dropped.
inline std::vector<std::string> parse_opensearch_suggestions(const std::string& json, size_t max = 8) {
    using namespace web_suggest_detail;
    std::vector<std::string> out;
    if (json.size() > 65536 || max == 0) return {};
    size_t i = 0;
    std::string str;
    skip_ws(json, i);
    if (i >= json.size() || json[i] != '[') return {};
    ++i;
    skip_ws(json, i);
    if (!read_string(json, i, str)) return {};
    skip_ws(json, i);
    if (i >= json.size() || json[i] != ',') return {};
    ++i;
    skip_ws(json, i);
    if (i >= json.size() || json[i] != '[') return {};
    ++i;
    skip_ws(json, i);
    if (i < json.size() && json[i] == ']') return {};
    for (;;) {
        skip_ws(json, i);
        if (!read_string(json, i, str)) return {};
        if (entry_ok(str) && out.size() < max) out.push_back(str);
        skip_ws(json, i);
        if (i >= json.size()) return {};
        if (json[i] == ',') { ++i; continue; }
        if (json[i] == ']') return out;
        return {};
    }
}

// Whether typed text may be sent to the search provider. `tor_active`: Tor routing of the tab the text is
// typed in (whole-browser Tor is read from the config). Tor mode on: never. Custom search address: never, it
// has no known suggestion service and the text must not go to another company.
inline bool web_suggest_wanted(const UserConfig& cfg, const std::string& typed, bool tor_active = false) {
    if (!cfg.web_suggestions_enabled || cfg.tor_whole_browser || tor_active || cfg.search_engine == "custom") return false;
    const std::string t = suggest_normalize(typed);
    if (t.size() < 2 || t.size() > 256) return false;
    if (web_suggest_detail::blocked_prefix(t)) return false;
    if (quick_answers::answer(typed)) return false;  // answered on this computer: nothing to ask
    return true;
}

// Whether the typed text itself is fit to leave the machine as a search query, whatever the settings say
// (call it next to web_suggest_wanted(), which holds the settings). False for: a private (isolated or Tor) tab;
// text under 2 characters or over 200 bytes; internal addresses and search shortcuts; anything URL-like (scheme,
// host.tld, IP address, localhost, host:port, with or without a path); anything with "@" (email, credentials);
// and anything holding a long token that looks like a secret (20+ letters-and-digits, or 32+ hex/base64
// characters). Ordinary multi-word searches are fine.
inline bool should_query_web_suggest(const std::string& input, bool is_private_tab) {
    using namespace web_suggest_detail;
    if (is_private_tab || input.size() > 200) return false;
    const std::string t = suggest_normalize(input);
    size_t chars = 0;
    for (unsigned char c : t) if ((c & 0xC0) != 0x80) ++chars;
    if (chars < 2) return false;
    if (blocked_prefix(t)) return false;
    if (t.find('@') != std::string::npos) return false;
    if (has_scheme(t)) return false;
    size_t start = 0;
    bool single = t.find(' ') == std::string::npos;
    while (start < t.size()) {
        size_t sp = t.find(' ', start);
        const std::string token = t.substr(start, sp == std::string::npos ? std::string::npos : sp - start);
        if (looks_like_secret(token)) return false;
        if (single && looks_like_address(token)) return false;
        if (sp == std::string::npos) break;
        start = sp + 1;
    }
    return true;
}

// Local rows plus the provider's: the local Past/Page/Bookmark rows in their order (at most 4), then the
// web rows as Recommended, `max` rows in all. Web rows equal (ASCII case-insensitively) to the typed text or
// to a row already present are skipped. The local starter rows go whenever a web row is shown; with no web
// row to show, `local` is returned unchanged. Mirrored in the start page script (hyWebSug) -- change both.
inline std::vector<Suggestion> suggest_merge_web(const std::vector<Suggestion>& local, const std::vector<std::string>& web,
                                                 const std::string& typed, size_t max = 8) {
    std::vector<Suggestion> out;
    std::vector<std::string> seen = {suggest_normalize(typed)};
    for (const Suggestion& s : local) {
        if (s.kind == SuggestKind::Recommended || out.size() >= 4 || out.size() >= max) continue;
        out.push_back(s);
        seen.push_back(suggest_normalize(s.label));
        seen.push_back(suggest_normalize(s.value));
    }
    size_t added = 0;
    for (const std::string& w : web) {
        if (out.size() >= max) break;
        const std::string key = suggest_normalize(w);
        if (key.empty() || std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
        seen.push_back(key);
        out.push_back(Suggestion{SuggestKind::Recommended, w, w});
        ++added;
    }
    return added ? out : local;
}

// Blocking: asks the provider of `engine` for suggestions (curl through the updater's argv runner, no
// shell, no console window on Windows). Empty on any failure. Call web_suggest_wanted() first and run
// this off the UI thread. The browser has no proxy setting other than Tor, and Tor mode never gets here,
// so there is no proxy argument.
inline std::vector<std::string> fetch_web_suggestions(const std::string& engine, const std::string& typed, size_t max = 8) {
    const std::string q = suggest_normalize(typed);
    if (q.size() < 2 || q.size() > 256) return {};
    const std::string url = web_suggest_url(engine, url_encode(q));
    if (!updater::is_safe_update_url(url)) return {};
#if defined(_WIN32)
    const std::string curl_bin = "curl.exe";
#else
    const std::string curl_bin = "curl";
#endif
    std::string body;
    int code = -1;
    // curl takes seconds with a fraction: 800 ms -> "0.800"
    const std::string max_time = std::to_string(kWebSuggestTimeoutMs / 1000) + "." +
                                 std::string(3 - std::to_string(kWebSuggestTimeoutMs % 1000).size(), '0') +
                                 std::to_string(kWebSuggestTimeoutMs % 1000);
    const bool ok = updater::detail::run_argv({curl_bin, "--silent", "--fail", "--proto", "=https", "--max-time", max_time,
                                               "--connect-timeout", max_time, "--max-filesize", "65536",
                                               "-H", "Accept: application/json", url},
                                              &body, &code);
    if (!ok || body.size() > 65536) return {};
    return parse_opensearch_suggestions(body, max);
}

}  // namespace horeyeus
