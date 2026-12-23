#pragma once

// Live search suggestions from the search provider (every platform). Plain C++: each port only starts
// fetch_web_suggestions() on a background thread and shows suggest_merge_web() of what comes back.
// Setting: UserConfig::web_suggestions_enabled (on by default). Never used while Tor mode is on: the
// typed text is not sent anywhere then, not even through the Tor proxy.

#include "config.hpp"
#include "history_suggest.hpp"
#include "updater.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus {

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
    for (const char* p : {"horeyeus://", "goudp://", "go://", "file:", "about:", "?w", "?s", "?b"}) {
        if (t.rfind(p, 0) == 0) return false;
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
    const bool ok = updater::detail::run_argv({curl_bin, "--silent", "--fail", "--proto", "=https", "--max-time", "3",
                                               "--connect-timeout", "2", "--max-filesize", "65536",
                                               "-H", "Accept: application/json", url},
                                              &body, &code);
    if (!ok || body.size() > 65536) return {};
    return parse_opensearch_suggestions(body, max);
}

}  // namespace horeyeus
