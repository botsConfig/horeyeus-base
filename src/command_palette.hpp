#pragma once
// Prowseir "Quick find" command palette: the pure matching and ranking (by roman a. s. arco).
// No GTK in here, so it is unit-tested; browser_ui.cpp builds the candidate rows and shows the result.
//
// Query:   an optional one-character prefix picks one kind of result ('>' actions, '@' tabs, '*' bookmarks,
//          '#' history), the rest is the text to find. Several words must ALL match.
// Score:   per word, best first: prefix of the text (1000) > start of a word inside it (700) > substring (400)
//          > letters in order, with gaps (150, titles only). A candidate's address counts a little less than its
//          title (scheme and "www." are ignored). Equal scores keep the order the caller gave (source order).

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace horeyeus::palette {

enum class Filter { All, Actions, Tabs, Bookmarks, History };

struct Query {
    Filter filter = Filter::All;
    std::string text;  // what is left after the prefix, trimmed
};

inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ">close" -> {Actions, "close"}; "@" -> {Tabs, ""}; "plain" -> {All, "plain"}.
inline Query parse_query(const std::string& raw) {
    Query q;
    const std::string t = trim(raw);
    if (t.empty()) return q;
    switch (t[0]) {
        case '>': q.filter = Filter::Actions; break;
        case '@': q.filter = Filter::Tabs; break;
        case '*': q.filter = Filter::Bookmarks; break;
        case '#': q.filter = Filter::History; break;
        default: q.text = t; return q;
    }
    q.text = trim(t.substr(1));
    return q;
}

// One candidate. `detail` is its address (tabs, bookmarks, history) or empty. `floor_score` > 0 keeps a
// row that another ranker already chose (address-bar suggestions) in the list even if our rules do not
// match it; it then ranks as that score.
struct Item {
    std::string title;
    std::string detail;
    int floor_score = 0;
};

constexpr int kScorePrefix = 1000;
constexpr int kScoreWordStart = 700;
constexpr int kScoreSubstring = 400;
constexpr int kScoreFuzzy = 150;
constexpr size_t kMaxResults = 30;

inline bool is_word_char(unsigned char c) { return std::isalnum(c) != 0 || c >= 0x80; }

// Address without scheme and "www." so that typing "git" finds github.com first, not "https".
inline std::string strip_address(const std::string& url) {
    std::string s = url;
    const size_t scheme = s.find("://");
    if (scheme != std::string::npos && scheme < 12) s.erase(0, scheme + 3);
    if (s.compare(0, 4, "www.") == 0) s.erase(0, 4);
    return s;
}

// Score of one lower-case word in one lower-case text; 0 = no match.
inline int word_score(const std::string& hay, const std::string& word, bool allow_fuzzy) {
    if (word.empty()) return kScorePrefix;
    if (hay.compare(0, word.size(), word) == 0) return kScorePrefix;
    for (size_t pos = hay.find(word); pos != std::string::npos; pos = hay.find(word, pos + 1)) {
        if (pos == 0 || !is_word_char(static_cast<unsigned char>(hay[pos - 1]))) return kScoreWordStart;
    }
    if (hay.find(word) != std::string::npos) return kScoreSubstring;
    if (allow_fuzzy && word.size() >= 2) {
        size_t w = 0;
        for (char c : hay) if (w < word.size() && c == word[w]) ++w;
        if (w == word.size()) return kScoreFuzzy;
    }
    return 0;
}

inline std::vector<std::string> split_words(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) { if (!cur.empty()) out.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Score of an item for a query text: every word must match the title or the address; 0 = not a match.
// An empty text matches everything with the same score (so source order decides).
inline int score(const Item& item, const std::string& text) {
    const std::vector<std::string> words = split_words(lower(text));
    if (words.empty()) return 1;
    const std::string title = lower(item.title);
    const std::string addr = lower(strip_address(item.detail));
    int total = 0;
    for (const auto& w : words) {
        int best = word_score(title, w, true);
        if (!addr.empty()) {
            const int a = word_score(addr, w, false);
            best = std::max(best, a - a / 10);  // an address match counts a tenth less than the same title match
        }
        if (best == 0) return item.floor_score > 0 ? item.floor_score : 0;
        total += best;
    }
    return std::max(total / static_cast<int>(words.size()), item.floor_score);
}

// Indices into `items`, best first, at most `cap`. Ties keep the order of `items`.
inline std::vector<size_t> rank(const std::vector<Item>& items, const std::string& text, size_t cap = kMaxResults) {
    struct Hit { size_t index; int score; };
    std::vector<Hit> hits;
    for (size_t i = 0; i < items.size(); ++i) {
        const int s = score(items[i], text);
        if (s > 0) hits.push_back({i, s});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });
    std::vector<size_t> out;
    for (const auto& h : hits) {
        if (out.size() >= cap) break;
        out.push_back(h.index);
    }
    return out;
}

}  // namespace horeyeus::palette

// ==================== ADDRESS BAR SECURITY BADGE ====================
// Which state the badge next to the address bar shows. A page that failed to load (no connection, TLS
// error, the built-in error page) keeps the address of the site it could not reach, so the address alone
// must never decide: a failed load is never "Secure".
namespace horeyeus::addrbar {

enum class Security { Driftline, Secure, Local, NotSecure };

// `uri` is the address shown for the tab (go:// already resolved to its target by the caller).
inline Security security_state(const std::string& uri, bool load_failed) {
    if (load_failed) return Security::NotSecure;
    const auto starts = [&uri](const char* p) { return uri.rfind(p, 0) == 0; };
    if (starts("goudp://")) return Security::Driftline;
    if (starts("https://")) return Security::Secure;
    if (starts("horeyeus://") || starts("file://") || starts("about:")) return Security::Local;
    return Security::NotSecure;
}

}  // namespace horeyeus::addrbar
