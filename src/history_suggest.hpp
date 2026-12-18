#pragma once

// Address-bar recommendations from the browsing history (every platform). Pure and unit-tested:
// the UI of each port only shows what this returns.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace horeyeus {

// "https://www.Example.org/a" -> "example.org/a": what the user would type.
inline std::string history_match_key(const std::string& url) {
    std::string s;
    s.reserve(url.size());
    for (unsigned char c : url) s += static_cast<char>(std::tolower(c));
    for (const char* scheme : {"https://", "http://"}) {
        const std::string p(scheme);
        if (s.rfind(p, 0) == 0) { s.erase(0, p.size()); break; }
    }
    if (s.rfind("www.", 0) == 0) s.erase(0, 4);
    return s;
}

inline bool is_history_web_url(const std::string& url) {
    return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0;
}

// Up to `max` history URLs for what is typed, best first: start of the address, then the start of a
// word in it (after . / - ? = &), then anywhere; ties go to the more visited, then the more recent.
// `history` is oldest first, as PrivacyManager keeps it. Only http(s) pages are recommended.
inline std::vector<std::string> suggest_from_history(const std::vector<std::string>& history, const std::string& typed,
                                                     size_t max = 8) {
    std::string q;
    size_t a = 0, b = typed.size();
    while (a < b && std::isspace(static_cast<unsigned char>(typed[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(typed[b - 1]))) --b;
    q = history_match_key(typed.substr(a, b - a));
    if (q.empty() || q.size() > 256 || max == 0) return {};

    struct Hit { std::string url; int rank = 0; size_t visits = 0; size_t last = 0; };
    std::unordered_map<std::string, size_t> index;
    std::vector<Hit> hits;
    for (size_t i = 0; i < history.size(); ++i) {
        const std::string& url = history[i];
        if (!is_history_web_url(url) || url.size() > 2048) continue;
        auto it = index.find(url);
        if (it != index.end()) {
            hits[it->second].visits++;
            hits[it->second].last = i;
            continue;
        }
        const std::string key = history_match_key(url);
        const size_t at = key.find(q);
        if (at == std::string::npos) continue;
        int rank = 1;
        if (at == 0) {
            rank = 3;
        } else {
            for (size_t p = key.find(q); p != std::string::npos; p = key.find(q, p + 1)) {
                const char before = key[p - 1];
                if (before == '.' || before == '/' || before == '-' || before == '?' || before == '=' || before == '&') {
                    rank = 2;
                    break;
                }
            }
        }
        index.emplace(url, hits.size());
        hits.push_back(Hit{url, rank, 1, i});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) {
        if (x.rank != y.rank) return x.rank > y.rank;
        if (x.visits != y.visits) return x.visits > y.visits;
        return x.last > y.last;
    });
    std::vector<std::string> out;
    for (const auto& h : hits) {
        if (out.size() >= max) break;
        out.push_back(h.url);
    }
    return out;
}

// ---- Similar searches -------------------------------------------------------------------------------

// The search words of a search-engine results URL in the history ("" for any other page).
// Knows the engines the browser offers plus the common big ones.
inline std::string search_query_from_url(const std::string& url) {
    if (!is_history_web_url(url) || url.size() > 2048) return "";
    const std::string key = history_match_key(url);  // lower-case, no scheme, no www.
    const size_t slash = key.find('/');
    const std::string host = key.substr(0, slash);
    struct Engine { const char* host; const char* param; };
    static const Engine engines[] = {
        {"duckduckgo.com", "q"},      {"html.duckduckgo.com", "q"}, {"google.", "q"},        {"bing.com", "q"},
        {"search.brave.com", "q"},    {"startpage.com", "query"},   {"wikipedia.org", "search"},
        {"ecosia.org", "q"},          {"search.yahoo.com", "p"},    {"yandex.", "text"},     {"kagi.com", "q"}};
    const char* param = nullptr;
    for (const Engine& e : engines) {
        const std::string h(e.host);
        const bool suffix = h.back() != '.' && (host == h || (host.size() > h.size() && host.compare(host.size() - h.size(), h.size(), h) == 0 &&
                                                              host[host.size() - h.size() - 1] == '.'));
        const bool prefix_dot = h.back() == '.' && (host.rfind(h, 0) == 0 || host.find("." + h) != std::string::npos);
        if (suffix || prefix_dot) { param = e.param; break; }
    }
    if (!param) return "";
    // Read the parameter from the original URL (keeps the user's capitalisation).
    const size_t qpos = url.find('?');
    if (qpos == std::string::npos) return "";
    const size_t end = url.find('#', qpos);
    const std::string qs = url.substr(qpos + 1, end == std::string::npos ? std::string::npos : end - qpos - 1);
    const std::string want = std::string(param) + "=";
    size_t i = 0;
    while (i <= qs.size()) {
        size_t amp = qs.find('&', i);
        if (amp == std::string::npos) amp = qs.size();
        if (qs.compare(i, want.size(), want) == 0) {
            std::string raw = qs.substr(i + want.size(), amp - i - want.size()), out;
            for (size_t k = 0; k < raw.size(); ++k) {
                const char c = raw[k];
                auto hex = [](char h) -> int {
                    if (h >= '0' && h <= '9') return h - '0';
                    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                    return -1;
                };
                if (c == '+') out += ' ';
                else if (c == '%' && k + 2 < raw.size() && hex(raw[k + 1]) >= 0 && hex(raw[k + 2]) >= 0) {
                    out += static_cast<char>(hex(raw[k + 1]) * 16 + hex(raw[k + 2]));
                    k += 2;
                } else out += c;
            }
            // Collapse whitespace, drop control characters.
            std::string clean;
            bool space = false;
            for (unsigned char c : out) {
                if (c < 0x20 || c == 0x7f || std::isspace(c)) { space = !clean.empty(); continue; }
                if (space) { clean += ' '; space = false; }
                clean += static_cast<char>(c);
            }
            return clean.size() > 200 ? "" : clean;
        }
        i = amp + 1;
    }
    return "";
}

inline std::string suggest_lower(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (unsigned char c : s) o += static_cast<char>(std::tolower(c));
    return o;
}

inline std::vector<std::string> suggest_words(const std::string& s) {
    std::vector<std::string> w;
    std::string cur;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c >= 0x80) cur += static_cast<char>(std::tolower(c));
        else if (!cur.empty()) { w.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) w.push_back(cur);
    return w;
}

// Up to `max` earlier searches similar to what is typed, best first: searches that start with it, then
// ones containing every typed word (as word starts), then ones sharing any typed word of 2+ letters.
// Ties go to the more repeated, then the more recent. The exact typed text is not repeated back.
inline std::vector<std::string> suggest_searches(const std::vector<std::string>& history, const std::string& typed,
                                                 size_t max = 4) {
    const std::string t = suggest_lower(typed);
    std::vector<std::string> tw = suggest_words(t);
    std::string tnorm;
    for (const auto& w : tw) tnorm += (tnorm.empty() ? "" : " ") + w;
    if (tw.empty() || t.size() > 256 || max == 0) return {};
    struct Hit { std::string q; int rank = 0; size_t times = 0; size_t last = 0; };
    std::unordered_map<std::string, size_t> index;
    std::vector<Hit> hits;
    for (size_t i = 0; i < history.size(); ++i) {
        const std::string q = search_query_from_url(history[i]);
        if (q.empty()) continue;
        const std::string ql = suggest_lower(q);
        auto it = index.find(ql);
        if (it != index.end()) {
            hits[it->second].times++;
            hits[it->second].last = i;
            hits[it->second].q = q;  // newest spelling
            continue;
        }
        const std::vector<std::string> qw = suggest_words(ql);
        std::string qnorm;
        for (const auto& w : qw) qnorm += (qnorm.empty() ? "" : " ") + w;
        if (qnorm == tnorm) { index.emplace(ql, hits.size()); hits.push_back(Hit{q, 0, 1, i}); continue; }  // same as typed
        auto word_starts = [&](const std::string& w) {
            for (const auto& x : qw) if (x.rfind(w, 0) == 0) return true;
            return false;
        };
        int rank = 0;
        if (qnorm.rfind(tnorm, 0) == 0) rank = 3;
        else if (std::all_of(tw.begin(), tw.end(), word_starts)) rank = 2;
        else if (std::any_of(tw.begin(), tw.end(), [&](const std::string& w) { return w.size() >= 2 && word_starts(w); })) rank = 1;
        index.emplace(ql, hits.size());
        hits.push_back(Hit{q, rank, 1, i});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) {
        if (x.rank != y.rank) return x.rank > y.rank;
        if (x.times != y.times) return x.times > y.times;
        return x.last > y.last;
    });
    std::vector<std::string> out;
    for (const auto& h : hits) {
        if (out.size() >= max || h.rank == 0) break;
        out.push_back(h.q);
    }
    return out;
}

// One row of the address-bar dropdown. `value` is what gets opened: a URL for a visited site, the
// search words for a search (the address bar's normal search handling runs them).
struct AddressSuggestion {
    bool search = false;
    std::string label;
    std::string value;
};

// Visited sites first (search-results pages are shown as searches instead), then similar searches.
// Each part gets its share of `max`; unused room goes to the other part.
inline std::vector<AddressSuggestion> suggest_for_address_bar(const std::vector<std::string>& history,
                                                              const std::string& typed, size_t max = 8) {
    std::vector<std::string> sites;
    for (const auto& u : suggest_from_history(history, typed, max * 3)) {
        if (search_query_from_url(u).empty()) sites.push_back(u);
    }
    const std::vector<std::string> searches = suggest_searches(history, typed, max);
    size_t want_searches = std::min(searches.size(), max / 2 > 0 ? max / 2 : 1);
    size_t want_sites = std::min(sites.size(), max - std::min(max, want_searches));
    want_searches = std::min(searches.size(), max - want_sites);
    std::vector<AddressSuggestion> out;
    for (size_t i = 0; i < want_sites; ++i) out.push_back(AddressSuggestion{false, sites[i], sites[i]});
    for (size_t i = 0; i < want_searches; ++i) out.push_back(AddressSuggestion{true, searches[i], searches[i]});
    return out;
}

} // namespace horeyeus
