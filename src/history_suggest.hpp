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

} // namespace horeyeus
