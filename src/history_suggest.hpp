#pragma once

// Address-bar recommendations from the browsing history (every platform). Pure and unit-tested:
// the UI of each port only shows what this returns.

#include "quick_answers.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace horeyeus {

// ==================== HISTORY MATCHING ====================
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

// The same page under different spellings has one key: "http://www.a.org/x/", "https://a.org/x" -> "a.org/x".
// Differences in scheme, a leading "www.", letter case of the whole address and trailing slashes do not count.
inline std::string history_dedupe_key(const std::string& url) {
    std::string k = history_match_key(url);
    while (k.size() > 1 && k.back() == '/') k.pop_back();
    return k;
}

// Up to `max` history URLs for what is typed, best first: start of the address, then the start of a
// word in it (after . / - ? = &), then anywhere; ties go to the more visited, then the more recent.
// Spellings of one page (http/https, "www.", a trailing slash) show once: the one visited most, then the newest.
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
    // Fold spellings of one page into one hit: the shown address is the most visited spelling (then the newest),
    // the ranking uses the best rank, the total visits and the newest visit of all spellings.
    {
        std::unordered_map<std::string, size_t> by_page;
        std::vector<Hit> merged;
        for (const Hit& h : hits) {
            auto it = by_page.find(history_dedupe_key(h.url));
            if (it == by_page.end()) {
                by_page.emplace(history_dedupe_key(h.url), merged.size());
                merged.push_back(h);
                continue;
            }
            Hit& m = merged[it->second];
            const bool better_spelling = h.visits > m.visits || (h.visits == m.visits && h.last > m.last);
            const size_t visits = m.visits + h.visits;
            const size_t last = std::max(m.last, h.last);
            const int rank = std::max(m.rank, h.rank);
            if (better_spelling) m.url = h.url;
            m.visits = visits;
            m.last = last;
            m.rank = rank;
        }
        hits.swap(merged);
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

// ==================== SIMILAR SEARCHES ====================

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

// ==================== ADDRESS BAR SUGGESTIONS ====================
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

// ==================== COMBINED SUGGESTIONS ====================
//
// ONE RULE, written here once and mirrored line for line in the start page script (builtin_pages.hpp,
// home_suggest_script) -- change both together.
//   needle  = typed text, trimmed, whitespace collapsed, ASCII lower-case (over 256 bytes: nothing).
//   url key = needle without "http(s)://" and "www." (history_match_key); used against page and bookmark addresses.
//   rank    = 3 when the haystack starts with the needle, 2 when it occurs at the start of a word (the
//             character before is not a letter/digit), 1 when it occurs anywhere, 0 when it does not.
//   past search: rank(lower-case query, needle); the exact typed search is not repeated back.
//   page:        rank(url key, url key of needle).
//   bookmark:    the better of rank(lower-case title, needle) and rank(url key, url key of needle).
//   recommended: rank(starter query, needle). Starters that match are mixed into the same list, only
//                slightly below the user's own data (see Order). If nothing else matched and no starter
//                matches either, all of them are shown, but only for a single word that does not look like
//                an address (no space, and none of "://", ".", "/", ":"); a multi-word search is left alone.
//   Order (one list, no groups): higher rank first; at the same rank past searches, then pages, then
//   bookmarks, then recommended; then most recent first. So a recommended prefix match beats a history
//   substring match, but never a history match of the same rank.
//   Cap: 8 rows. So one kind cannot crowd the rest out, a kind is taken at most 4 / 4 / 3 / 2 times
//   (past / pages / bookmarks / recommended) on the first pass; rows left over are then filled from what
//   was skipped, best first. Nothing here talks to the network: only history and bookmarks are read.
enum class SuggestKind { Past, Page, Bookmark, Recommended };

struct Suggestion {
    SuggestKind kind = SuggestKind::Page;
    std::string label;  // what is shown
    std::string value;  // what is opened/searched
};

struct SuggestBookmark {
    std::string url;
    std::string title;
};

// A candidate row: `key` is the lower-case match text, `url_key` (bookmarks only) the address match text.
struct SuggestEntry {
    SuggestKind kind = SuggestKind::Page;
    std::string key;
    std::string url_key;
    std::string label;
    std::string value;
};

inline const std::vector<std::string>& suggest_recommended_queries() {
    static const std::vector<std::string> q = {"weather today", "latest news", "translate text", "currency converter",
                                               "world clock", "open source software"};
    return q;
}

inline bool suggest_is_alnum_byte(unsigned char c) { return std::isalnum(c) != 0 || c >= 0x80; }

inline std::string suggest_ascii_lower(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (unsigned char c : s) o += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c);
    return o;
}

// Trimmed, whitespace-collapsed, ASCII lower-case.
inline std::string suggest_normalize(const std::string& typed) {
    std::string o;
    bool space = false;
    for (unsigned char c : typed) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') { space = !o.empty(); continue; }
        if (space) { o += ' '; space = false; }
        o += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : static_cast<char>(c);
    }
    return o;
}

// "https://www.Example.org/a" -> "example.org/a" (ASCII lower-case only, same as the start page script).
inline std::string suggest_url_key(const std::string& s) {
    std::string k = suggest_ascii_lower(s);
    if (k.rfind("https://", 0) == 0) k.erase(0, 8);
    else if (k.rfind("http://", 0) == 0) k.erase(0, 7);
    if (k.rfind("www.", 0) == 0) k.erase(0, 4);
    return k;
}

// 3 = starts with, 2 = starts a word, 1 = contains, 0 = no match.
inline int suggest_rank(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return 0;
    size_t p = hay.find(needle);
    if (p == std::string::npos) return 0;
    if (p == 0) return 3;
    for (; p != std::string::npos; p = hay.find(needle, p + 1)) {
        if (!suggest_is_alnum_byte(static_cast<unsigned char>(hay[p - 1]))) return 2;
    }
    return 1;
}

inline bool suggest_looks_like_address(const std::string& t) {
    if (t.find(' ') != std::string::npos) return false;
    return t.find("://") != std::string::npos || t.find('.') != std::string::npos || t.find('/') != std::string::npos ||
           t.find(':') != std::string::npos;
}

// ==================== ENTRY BUILDING AND RANKING ====================
// Candidate rows for the start page and the address bar, most recent first inside each kind: bookmarks
// (newest saved first, at most 100), then the history newest first with repeated searches/pages folded.
// `history` is oldest first (PrivacyManager); `bookmarks` is in saved order. At most `limit` rows plus the
// recommended starters, which are always appended last.
inline std::vector<SuggestEntry> suggest_entries(const std::vector<std::string>& history,
                                                 const std::vector<SuggestBookmark>& bookmarks, size_t limit = 500) {
    std::vector<SuggestEntry> out;
    std::unordered_map<std::string, int> seen;  // "b|url" / "p|url" / "s|query"
    size_t nb = 0;
    for (size_t i = bookmarks.size(); i-- > 0 && nb < 100 && out.size() < limit;) {
        const SuggestBookmark& b = bookmarks[i];
        if (!is_history_web_url(b.url) || b.url.size() > 2048 || b.title.size() > 512) continue;
        if (!seen.emplace("b|" + b.url, 1).second) continue;
        SuggestEntry e;
        e.kind = SuggestKind::Bookmark;
        e.label = b.title.empty() ? b.url : b.title;
        e.key = suggest_ascii_lower(b.title.empty() ? b.url : b.title);
        e.url_key = suggest_url_key(b.url);
        e.value = b.url;
        out.push_back(std::move(e));
        ++nb;
    }
    // One row per page even when it was visited as http/https, with or without "www." or a trailing slash:
    // shown as the spelling visited most (then the newest); the row sits where the newest visit of any spelling is.
    std::unordered_map<std::string, std::string> page_spelling;
    {
        struct Seen { size_t visits = 0, last = 0; };
        std::unordered_map<std::string, Seen> per_url;
        for (size_t i = 0; i < history.size(); ++i) {
            const std::string& url = history[i];
            if (!is_history_web_url(url) || url.size() > 2048 || !search_query_from_url(url).empty()) continue;
            Seen& sn = per_url[url];
            ++sn.visits;
            sn.last = i;
        }
        std::unordered_map<std::string, Seen> best;
        for (const auto& [url, sn] : per_url) {
            const std::string key = history_dedupe_key(url);
            auto it = best.find(key);
            if (it == best.end() || sn.visits > it->second.visits || (sn.visits == it->second.visits && sn.last > it->second.last)) {
                best[key] = sn;
                page_spelling[key] = url;
            }
        }
    }
    std::unordered_map<std::string, int> bookmarked;  // dedupe keys of bookmarked addresses
    for (const auto& b : bookmarks) if (is_history_web_url(b.url)) bookmarked.emplace(history_dedupe_key(b.url), 1);
    for (size_t i = history.size(); i-- > 0 && out.size() < limit;) {
        const std::string& url = history[i];
        if (!is_history_web_url(url) || url.size() > 2048) continue;
        const std::string q = search_query_from_url(url);
        SuggestEntry e;
        if (!q.empty()) {
            e.kind = SuggestKind::Past;
            e.key = suggest_ascii_lower(q);
            if (!seen.emplace("s|" + e.key, 1).second) continue;
            e.label = q;
            e.value = q;
        } else {
            const std::string page_key = history_dedupe_key(url);
            if (seen.count("b|" + url) || bookmarked.count(page_key) || !seen.emplace("p|" + page_key, 1).second) continue;
            const auto spelling = page_spelling.find(page_key);
            const std::string& shown = spelling == page_spelling.end() ? url : spelling->second;
            e.kind = SuggestKind::Page;
            e.key = suggest_url_key(shown);
            e.label = shown;
            e.value = shown;
        }
        out.push_back(std::move(e));
    }
    for (const std::string& q : suggest_recommended_queries()) {
        SuggestEntry e;
        e.kind = SuggestKind::Recommended;
        e.key = suggest_ascii_lower(q);
        e.label = q;
        e.value = q;
        out.push_back(std::move(e));
    }
    return out;
}

// The rows to show for what is typed (rules above). `entries` come from suggest_entries().
inline std::vector<Suggestion> suggest_rank_entries(const std::vector<SuggestEntry>& entries, const std::string& typed,
                                                    size_t max = 8) {
    const std::string t = suggest_normalize(typed);
    if (t.empty() || t.size() > 256 || max == 0) return {};
    const std::string u = suggest_url_key(t);
    struct Hit { int rank; const SuggestEntry* e; };
    std::vector<Hit> by[4];
    for (const SuggestEntry& e : entries) {
        int r = 0;
        switch (e.kind) {
            case SuggestKind::Past: r = e.key == t ? 0 : suggest_rank(e.key, t); break;
            case SuggestKind::Page: r = suggest_rank(e.key, u); break;
            case SuggestKind::Bookmark: r = std::max(suggest_rank(e.key, t), suggest_rank(e.url_key, u)); break;
            case SuggestKind::Recommended: r = suggest_rank(e.key, t); break;
        }
        if (r > 0) by[static_cast<int>(e.kind)].push_back(Hit{r, &e});
    }
    std::vector<Hit> all;
    for (auto& v : by) all.insert(all.end(), v.begin(), v.end());
    const size_t total_real = by[0].size() + by[1].size() + by[2].size();
    std::vector<Suggestion> out;
    auto push = [&](const Hit& h) { out.push_back(Suggestion{h.e->kind, h.e->label, h.e->value}); };
    if (total_real == 0) {
        if (!by[3].empty()) {
            for (const Hit& h : by[3]) if (out.size() < std::min<size_t>(max, 6)) push(h);
        } else if (t.find(' ') == std::string::npos && !suggest_looks_like_address(t)) {
            for (const SuggestEntry& e : entries) {
                if (e.kind == SuggestKind::Recommended && out.size() < std::min<size_t>(max, 6))
                    out.push_back(Suggestion{e.kind, e.label, e.value});
            }
        }
        return out;
    }
    // Best first: rank, then kind (Past, Page, Bookmark, Recommended), then the entries' own order (recency).
    std::stable_sort(all.begin(), all.end(), [](const Hit& a, const Hit& b) {
        if (a.rank != b.rank) return a.rank > b.rank;
        return static_cast<int>(a.e->kind) < static_cast<int>(b.e->kind);
    });
    static const size_t cap[4] = {4, 4, 3, 2};
    size_t taken[4] = {0, 0, 0, 0};
    std::vector<char> pick(all.size(), 0);
    size_t used = 0;
    for (size_t i = 0; i < all.size() && used < max; ++i) {
        const int k = static_cast<int>(all[i].e->kind);
        if (taken[k] >= cap[k]) continue;
        ++taken[k];
        pick[i] = 1;
        ++used;
    }
    for (size_t i = 0; i < all.size() && used < max; ++i) if (!pick[i]) { pick[i] = 1; ++used; }
    for (size_t i = 0; i < all.size(); ++i) if (pick[i]) push(all[i]);
    return out;
}

inline std::vector<Suggestion> suggest_combined(const std::vector<std::string>& history,
                                                const std::vector<SuggestBookmark>& bookmarks, const std::string& typed,
                                                size_t max = 8) {
    std::vector<Suggestion> rows = suggest_rank_entries(suggest_entries(history, bookmarks), typed, max);
    // A sum or a conversion has its answer as the first row; choosing it does what Enter does.
    if (const auto a = quick_answers::answer(typed); a && max > 0) {
        rows.insert(rows.begin(), Suggestion{SuggestKind::Recommended, a->label, typed});
        if (rows.size() > max) rows.resize(max);
    }
    return rows;
}

// ==================== FUZZY MATCH (tab search) ====================
// How well `query` matches `text` as scattered letters in order, case-insensitive (ASCII); spaces in the query are
// ignored. -1 when some letter is missing, 0 for an empty query, otherwise higher is better: every matched letter
// counts, a letter at the start of a word counts extra, letters that follow each other count extra, and letters
// skipped between the first and the last match cost a little. The best way to place the letters is chosen.
inline int fuzzy_score(const std::string& query, const std::string& text) {
    std::string q;
    for (unsigned char c : query) {
        if (std::isspace(c)) continue;
        q += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (q.size() >= 64) break;
    }
    if (q.empty()) return 0;
    std::string t;
    for (unsigned char c : text) {
        t += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (t.size() >= 1024) break;
    }
    if (t.size() < q.size()) return -1;
    constexpr int kNone = -1000000;
    constexpr int kMatch = 10, kWordStart = 8, kRun = 6;
    const size_t n = t.size();
    auto word_start = [&](size_t i) { return i == 0 || !suggest_is_alnum_byte(static_cast<unsigned char>(t[i - 1])); };
    std::vector<int> prev(n, kNone), cur(n, kNone);
    for (size_t i = 0; i < n; ++i) {
        if (t[i] == q[0]) prev[i] = kMatch + (word_start(i) ? kWordStart : 0);
    }
    for (size_t j = 1; j < q.size(); ++j) {
        std::fill(cur.begin(), cur.end(), kNone);
        int run_max = kNone;  // best prev[k] + k over k <= i - 2 (a gap of i - k - 1 letters costs that much)
        for (size_t i = 1; i < n; ++i) {
            if (i >= 2 && prev[i - 2] > kNone) run_max = std::max(run_max, prev[i - 2] + static_cast<int>(i - 2));
            if (t[i] != q[j]) continue;
            int best = kNone;
            if (prev[i - 1] > kNone) best = prev[i - 1] + kRun;
            if (run_max > kNone) best = std::max(best, run_max - static_cast<int>(i - 1));
            if (best > kNone) cur[i] = best + kMatch + (word_start(i) ? kWordStart : 0);
        }
        prev.swap(cur);
    }
    int best = kNone;
    for (size_t i = 0; i < n; ++i) best = std::max(best, prev[i]);
    return best > kNone ? std::max(best, 0) : -1;
}

// ==================== HISTORY SEARCH OPERATORS ====================
// The history page (shared by all ports) filters in its own JavaScript, histParse / histMatch in builtin_extra_pages.hpp,
// with the same rules. These C++ functions are the reference for those rules and for a native history list; no port calls them yet.
// What a person typed in the history search box: plain words plus `site:example.com`, `before:YYYY-MM-DD` and
// `after:YYYY-MM-DD`. Words that are not a valid operator (a bad date, an empty site:) stay in `text`.
// `after` is the start of that day, `before` too: a visit matches `after` when it happened at or after the start
// of the day, `before` when it happened before the start of the day. Both are unix seconds, 0 = not set.
struct HistoryQuery {
    std::string text;
    std::string site;
    int64_t before = 0;
    int64_t after = 0;
    std::string title;  // title:word terms, space separated; every one must occur in the page title
};

// Seconds since 1970-01-01 00:00 UTC of local midnight on a calendar day, for a zone `utc_offset_seconds` east of
// UTC; 0 when the date is not a real day from 1970 to 9999 (or lies before the epoch).
inline int64_t history_day_start(const std::string& ymd, int utc_offset_seconds = 0) {
    if (ymd.size() != 10 || ymd[4] != '-' || ymd[7] != '-') return 0;
    for (size_t i = 0; i < ymd.size(); ++i) {
        if (i != 4 && i != 7 && !std::isdigit(static_cast<unsigned char>(ymd[i]))) return 0;
    }
    const int y = std::stoi(ymd.substr(0, 4)), m = std::stoi(ymd.substr(5, 2)), d = std::stoi(ymd.substr(8, 2));
    if (y < 1970 || m < 1 || m > 12 || d < 1) return 0;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (d > days[m - 1] + (m == 2 && leap ? 1 : 0)) return 0;
    // Days from civil (Howard Hinnant's algorithm).
    const int yy = m <= 2 ? y - 1 : y;
    const int era = yy / 400;
    const int yoe = yy - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t day = static_cast<int64_t>(era) * 146097 + doe - 719468;
    const int64_t t = day * 86400 - utc_offset_seconds;
    return t > 0 ? t : 0;
}

inline HistoryQuery parse_history_query(const std::string& typed, int utc_offset_seconds = 0) {
    HistoryQuery q;
    std::string word, rest;
    auto lower = [](std::string x) {
        for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    std::string title_words;
    auto keep = [&rest](const std::string& w) { if (!rest.empty()) rest += ' '; rest += w; };
    auto handle = [&](const std::string& w) {
        const auto colon = w.find(':');
        if (colon != std::string::npos && colon > 0 && colon + 1 < w.size()) {
            const std::string key = lower(w.substr(0, colon)), value = w.substr(colon + 1);
            if (key == "site") {
                std::string host = lower(value);
                const auto scheme = host.find("://");
                if (scheme != std::string::npos) host.erase(0, scheme + 3);
                host.erase(host.find_first_of("/?#") == std::string::npos ? host.size() : host.find_first_of("/?#"));
                if (host.rfind("www.", 0) == 0 && host.size() > 4) host.erase(0, 4);
                if (!host.empty() && host.find_first_of("@ ") == std::string::npos) { q.site = host; return; }
            } else if (key == "title") {
                if (!title_words.empty()) title_words += ' ';
                title_words += value;
                return;
            } else if (key == "before" || key == "after") {
                const int64_t t = history_day_start(value, utc_offset_seconds);
                if (t > 0) { (key == "before" ? q.before : q.after) = t; return; }
            }
        }
        keep(w);
    };
    for (char c : typed) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!word.empty()) { handle(word); word.clear(); }
        } else {
            word += c;
        }
    }
    if (!word.empty()) handle(word);
    q.text = rest;
    q.title = title_words;
    return q;
}

// Does one history entry fit the query? `site` matches the host of `url` and its subdomains; every word of `text`
// must occur in the url or the title, every word of `title` in the title, ignoring case; `before` / `after` need a known visit time (visited_at > 0).
inline bool history_query_matches(const HistoryQuery& q, const std::string& url, const std::string& title, int64_t visited_at) {
    if (q.before > 0 && !(visited_at > 0 && visited_at < q.before)) return false;
    if (q.after > 0 && !(visited_at > 0 && visited_at >= q.after)) return false;
    auto lower = [](std::string x) {
        for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    const std::string u = lower(url);
    if (!q.site.empty()) {
        size_t a = u.find("://");
        a = a == std::string::npos ? 0 : a + 3;
        size_t b = u.find_first_of("/?#", a);
        std::string host = u.substr(a, b == std::string::npos ? std::string::npos : b - a);
        const auto at = host.rfind('@');
        if (at != std::string::npos) host.erase(0, at + 1);
        if (!host.empty() && host.front() != '[') {
            const auto colon = host.find(':');
            if (colon != std::string::npos) host.resize(colon);
        }
        const bool same = host == q.site;
        const bool sub = host.size() > q.site.size() + 1 && host.compare(host.size() - q.site.size(), q.site.size(), q.site) == 0 &&
                         host[host.size() - q.site.size() - 1] == '.';
        if (!same && !sub) return false;
    }
    const std::string t = lower(title);
    std::string word;
    for (size_t i = 0; i <= q.title.size(); ++i) {
        if (i == q.title.size() || std::isspace(static_cast<unsigned char>(q.title[i]))) {
            if (!word.empty() && t.find(lower(word)) == std::string::npos) return false;
            word.clear();
        } else {
            word += q.title[i];
        }
    }
    auto found = [&](const std::string& w) { return u.find(w) != std::string::npos || t.find(w) != std::string::npos; };
    for (size_t i = 0; i <= q.text.size(); ++i) {
        if (i == q.text.size() || std::isspace(static_cast<unsigned char>(q.text[i]))) {
            if (!word.empty() && !found(lower(word))) return false;
            word.clear();
        } else {
            word += q.text[i];
        }
    }
    return true;
}

// ==================== INLINE ADDRESS COMPLETION ====================
// The host to complete into the address bar while typing: the most visited host (visits of all its pages added up)
// that starts with the typed text, as "github.com/" for "git". Scheme and a leading "www." are ignored when
// matching and the case does not matter; a typed "www." stays in front of the answer. Nothing for text with a
// space, a scheme ("://") or a "/", shorter than 2 characters, or when no visited host starts with it.
// `url_visit_counts` pairs an address with its number of visits; only http and https addresses count; on a tie the
// host listed first wins.
inline std::optional<std::string> inline_completion(const std::string& input,
                                                    const std::vector<std::pair<std::string, int>>& url_visit_counts) {
    if (input.size() < 2 || input.find_first_of(" \t\r\n/") != std::string::npos || input.find("://") != std::string::npos)
        return std::nullopt;
    std::string typed;
    for (unsigned char c : input) typed += static_cast<char>(std::tolower(c));
    std::string www;
    if (typed.rfind("www.", 0) == 0) { www = "www."; typed.erase(0, 4); }
    if (typed.empty()) return std::nullopt;
    std::vector<std::pair<std::string, long long>> hosts;  // in first-seen order
    for (const auto& [url, count] : url_visit_counts) {
        std::string k = suggest_ascii_lower(url);
        if (k.rfind("https://", 0) == 0) k.erase(0, 8);
        else if (k.rfind("http://", 0) == 0) k.erase(0, 7);
        else continue;
        if (k.rfind("www.", 0) == 0) k.erase(0, 4);
        k.erase(k.find_first_of("/?#") == std::string::npos ? k.size() : k.find_first_of("/?#"));
        if (k.empty() || k.find('@') != std::string::npos) continue;
        auto it = std::find_if(hosts.begin(), hosts.end(), [&](const auto& h) { return h.first == k; });
        if (it == hosts.end()) hosts.emplace_back(k, std::max(count, 0));
        else it->second += std::max(count, 0);
    }
    const std::pair<std::string, long long>* best = nullptr;
    for (const auto& h : hosts) {
        if (h.first.compare(0, typed.size(), typed) != 0) continue;
        if (!best || h.second > best->second) best = &h;
    }
    if (!best) return std::nullopt;
    return www + best->first + "/";
}

// ==================== SWITCH-TO-TAB MARKS ====================
// For each suggestion address: is the same page already open in a tab? Compared with history_dedupe_key, so
// http/https, "www.", letter case and a trailing slash do not matter, and a #fragment is ignored.
inline std::vector<bool> mark_open_tabs(const std::vector<std::string>& suggestion_urls, const std::vector<std::string>& open_urls) {
    auto key = [](const std::string& u) { return history_dedupe_key(u.substr(0, u.find('#'))); };
    std::unordered_map<std::string, int> open;
    for (const std::string& u : open_urls) open.emplace(key(u), 1);
    std::vector<bool> out;
    out.reserve(suggestion_urls.size());
    for (const std::string& u : suggestion_urls) out.push_back(open.count(key(u)) != 0);
    return out;
}

} // namespace horeyeus
