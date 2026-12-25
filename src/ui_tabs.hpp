#pragma once
// Prowseir tab strip logic without GTK: plain-text labels for tabs and the "Recently closed" menu, what a drop on
// the tab strip means, and the ranking of the tab search (Ctrl+Shift+E). Everything that comes from a web page
// (titles, addresses, dropped text) is untrusted: it is cut to a length, stripped of control and direction
// characters and never treated as markup.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "history_suggest.hpp"

namespace horeyeus::uitabs {

constexpr size_t kTooltipTitleChars = 200;
constexpr size_t kTooltipUrlChars = 300;
constexpr size_t kRecentLabelChars = 50;
constexpr size_t kRecentMenuEntries = 10;
constexpr size_t kDropUrlMaxBytes = 2048;
constexpr size_t kDropSearchMaxChars = 500;
constexpr size_t kDropInputMaxBytes = 16384;  // anything beyond this is never looked at
constexpr size_t kTabSearchMaxResults = 50;

namespace detail {

// Length in bytes of the valid UTF-8 sequence at s[i] (1..4), or 0 when it is not valid there.
inline size_t utf8_len_at(const std::string& s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return 1;
    size_t n = 0;
    uint32_t cp = 0;
    if (c >= 0xC2 && c <= 0xDF) { n = 2; cp = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { n = 3; cp = c & 0x0F; }
    else if (c >= 0xF0 && c <= 0xF4) { n = 4; cp = c & 0x07; }
    else return 0;
    if (i + n > s.size()) return 0;
    for (size_t k = 1; k < n; ++k) {
        const unsigned char cc = static_cast<unsigned char>(s[i + k]);
        if ((cc & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (cc & 0x3F);
    }
    if (n == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return 0;
    if (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) return 0;
    return n;
}

// True for the invisible direction controls that can make an address or title read differently than it is.
inline bool is_bidi_control(const std::string& s, size_t i, size_t n) {
    if (n != 3) return false;
    const unsigned char a = static_cast<unsigned char>(s[i]), b = static_cast<unsigned char>(s[i + 1]),
                        c = static_cast<unsigned char>(s[i + 2]);
    if (a != 0xE2) return false;
    if (b == 0x80 && (c == 0x8E || c == 0x8F || (c >= 0xAA && c <= 0xAE))) return true;  // LRM RLM LRE..RLO
    if (b == 0x81 && c >= 0xA6 && c <= 0xA9) return true;                                  // LRI RLI FSI PDI
    return false;
}

}  // namespace detail

// `s` as one line of plain text with at most `max_chars` characters: control characters and line breaks become one
// space, direction controls are dropped, invalid UTF-8 becomes U+FFFD, leading and trailing spaces go. A cut text
// ends in an ellipsis (the ellipsis counts as one of the characters).
inline std::string plain_line(const std::string& s, size_t max_chars) {
    std::string out;
    size_t chars = 0;
    bool pending_space = false, cut = false;
    std::string piece;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t n = detail::utf8_len_at(s, i);
        piece.clear();
        if (n == 0) { piece = "\xEF\xBF\xBD"; n = 1; }
        else if (c < 0x20 || c == 0x7f || std::isspace(c)) { pending_space = !out.empty(); i += n; continue; }
        else if (detail::is_bidi_control(s, i, n)) { i += n; continue; }
        else if (n == 2 && c == 0xC2 && static_cast<unsigned char>(s[i + 1]) < 0xA0) { pending_space = !out.empty(); i += n; continue; }  // C1 controls
        else piece = s.substr(i, n);
        const size_t need = (pending_space ? 1 : 0) + 1;
        if (chars + need > max_chars) { cut = true; break; }
        if (pending_space) { out += ' '; ++chars; pending_space = false; }
        out += piece;
        ++chars;
        i += n;
    }
    if (cut) {
        // make room for the ellipsis
        while (chars >= max_chars && !out.empty()) {
            size_t k = out.size() - 1;
            while (k > 0 && (static_cast<unsigned char>(out[k]) & 0xC0) == 0x80) --k;
            out.erase(k);
            --chars;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        out += "\xE2\x80\xA6";
    }
    return out;
}

// ==================== TOOLTIP AND RECENTLY CLOSED LABELS ====================
// Text of a tab's tooltip: the full title, then the address on its own line. Plain text for GTK's tooltip text
// (never markup). Only the address when there is no title or it is the address.
inline std::string tab_tooltip(const std::string& title, const std::string& url) {
    const std::string t = plain_line(title, kTooltipTitleChars);
    const std::string u = plain_line(url, kTooltipUrlChars);
    if (t.empty()) return u;
    if (u.empty() || t == u) return t;
    return t + "\n" + u;
}

// Label of one "Recently closed" menu entry: the title, or the address when there is none, cut to 50 characters.
// For gtk_menu_item_new_with_label (no markup, no mnemonics: an underscore stays an underscore).
inline std::string recent_label(const std::string& title, const std::string& url) {
    std::string t = plain_line(title, kRecentLabelChars);
    if (t.empty()) t = plain_line(url, kRecentLabelChars);
    return t.empty() ? std::string("(untitled)") : t;
}

// ==================== DROP ON THE TAB STRIP ====================
struct DropAction {
    enum class Kind { None, OpenUrl, Search };
    Kind kind = Kind::None;
    std::string value;  // the address to open, or the text to search
};

inline bool ascii_ieq_prefix(const std::string& s, const char* prefix) {
    size_t i = 0;
    for (; prefix[i]; ++i) {
        if (i >= s.size()) return false;
        const char a = s[i] >= 'A' && s[i] <= 'Z' ? static_cast<char>(s[i] + 32) : s[i];
        if (a != prefix[i]) return false;
    }
    return true;
}

// Only http, https and file addresses open, and only as one token without spaces or control characters.
inline bool droppable_url(const std::string& s) {
    if (s.empty() || s.size() > kDropUrlMaxBytes) return false;
    size_t after = 0;
    if (ascii_ieq_prefix(s, "http://")) after = 7;
    else if (ascii_ieq_prefix(s, "https://")) after = 8;
    else if (ascii_ieq_prefix(s, "file://")) after = 7;
    else return false;
    if (s.size() <= after) return false;
    for (unsigned char c : s) if (c <= 0x20 || c == 0x7f) return false;
    return true;
}

// What dropping `data` (a text/uri-list, a link text or plain text) on the tab strip does. A uri-list opens its
// first address when that one is a droppable address; any other first entry, and any other text, is searched
// (cut to 500 characters, one line). Nothing for empty text.
inline DropAction classify_drop(const std::string& data) {
    DropAction out;
    const std::string in = data.size() > kDropInputMaxBytes ? data.substr(0, kDropInputMaxBytes) : data;
    // First usable line: skip blank lines and uri-list comments ("# ...").
    std::string line;
    size_t pos = 0;
    while (pos <= in.size()) {
        size_t nl = in.find_first_of("\r\n", pos);
        if (nl == std::string::npos) nl = in.size();
        std::string cand = in.substr(pos, nl - pos);
        pos = nl + 1;
        size_t b = cand.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        size_t e = cand.find_last_not_of(" \t");
        cand = cand.substr(b, e - b + 1);
        if (cand[0] == '#') continue;
        line = cand;
        break;
    }
    if (line.empty()) return out;
    if (droppable_url(line)) {
        out.kind = DropAction::Kind::OpenUrl;
        out.value = line;
        return out;
    }
    // Plain text: all of it counts (several lines become one), never an address that is not droppable on its own.
    const std::string text = plain_line(in, kDropSearchMaxChars);
    if (text.empty()) return out;
    out.kind = DropAction::Kind::Search;
    out.value = text;
    return out;
}

// ==================== TAB SEARCH ====================
struct TabEntry {
    std::string title;  // what the tab strip shows
    std::string url;
};

// Indices into `tabs` that match `query` as scattered letters (history_suggest.hpp fuzzy_score), best first, in
// the order of the tab strip for equal scores; at most `max_results`. A match in the address counts a tenth less
// than the same match in the title. An empty query lists every tab in strip order.
inline std::vector<size_t> rank_tabs(const std::string& query, const std::vector<TabEntry>& tabs,
                                     size_t max_results = kTabSearchMaxResults) {
    std::vector<std::pair<int, size_t>> hits;
    for (size_t i = 0; i < tabs.size(); ++i) {
        const int st = fuzzy_score(query, tabs[i].title);
        int su = fuzzy_score(query, suggest_url_key(tabs[i].url));
        if (su > 0) su -= su / 10;
        const int best = std::max(st, su);
        if (best < 0) continue;
        hits.emplace_back(best, i);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<size_t> out;
    for (const auto& h : hits) {
        if (out.size() >= max_results) break;
        out.push_back(h.second);
    }
    return out;
}


// ==================== TAB GROUPS (A55) ====================
constexpr size_t kGroupNameChars = 40;   // stored name
constexpr size_t kGroupChipChars = 16;   // shown on the chip
constexpr size_t kSessionTabCap = 100;   // port_common.hpp keeps at most this many tabs

// Name as typed by the user, made safe to store and show (one line, no control characters).
inline std::string clean_group_name(const std::string& typed) { return plain_line(typed, kGroupNameChars); }

// Text of the chip on a group's first tab. A group without a name still gets a readable chip.
inline std::string group_chip_label(const std::string& name) {
    const std::string t = plain_line(name, kGroupChipChars);
    return t.empty() ? std::string("Group") : t;
}

// Where a tab goes when it joins a group: `others` are the strip indexes of the group's other tabs. The tab ends up
// right behind the last of them; `cur` is returned when the group has no other tab. The result is the index the
// tab has in the strip after the move (the index to give to a "move tab to index" call).
inline size_t group_join_slot(size_t cur, const std::vector<size_t>& others) {
    if (others.empty()) return cur;
    const size_t last = *std::max_element(others.begin(), others.end());
    return cur < last ? last : last + 1;
}

// A collapsed group shows only its first tab (it carries the chip) and the tab that is open.
inline bool group_tab_visible(bool collapsed, bool first_of_group, bool is_current) {
    return !collapsed || first_of_group || is_current;
}

// The order in which a saved session lists its tabs after it is read back (port_common.hpp load_open_session):
// the tabs that may be saved, at most 100, pinned ones first. Tab groups are saved by position in this order.
struct SessionTabInfo {
    uint64_t id = 0;
    bool pinned = false;
    bool saveable = false;  // not isolated, not Tor, not a Driftline tab, and an address that is reopened
};
inline std::vector<uint64_t> session_order(const std::vector<SessionTabInfo>& strip) {
    std::vector<SessionTabInfo> keep;
    for (const auto& t : strip) if (t.saveable && keep.size() < kSessionTabCap) keep.push_back(t);
    std::vector<uint64_t> out;
    for (const auto& t : keep) if (t.pinned) out.push_back(t.id);
    for (const auto& t : keep) if (!t.pinned) out.push_back(t.id);
    return out;
}

// ==================== TAB HOVER CARD (A75) ====================
constexpr int kHoverCardDelayMs = 600;
constexpr int kHoverSnapshotSeconds = 30;  // a picture of the page is reused this long

// A picture of the page is only taken for normal tabs on web pages and local files: never for private (isolated) or
// Tor tabs, and never for built-in pages (passwords, passkeys, account, AI and the other pages may show secrets).
inline bool hover_snapshot_allowed(const std::string& url, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ascii_ieq_prefix(url, "http://") || ascii_ieq_prefix(url, "https://") || ascii_ieq_prefix(url, "file://");
}

// The host of an address for the card, as plain text; "" when there is none (a local file, about:blank).
inline std::string hover_host(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos || scheme > 12) return std::string();
    size_t b = scheme + 3;
    size_t e = url.find_first_of("/?#", b);
    std::string auth = url.substr(b, e == std::string::npos ? std::string::npos : e - b);
    const size_t at = auth.rfind('@');
    if (at != std::string::npos) auth.erase(0, at + 1);
    if (!auth.empty() && auth[0] != '[') {
        const size_t colon = auth.rfind(':');
        if (colon != std::string::npos) auth.erase(colon);
    }
    return plain_line(auth, 80);
}

// A picture taken `age_seconds` ago may be shown again (never a negative age).
inline bool hover_snapshot_fresh(long long age_seconds) { return age_seconds >= 0 && age_seconds < kHoverSnapshotSeconds; }

}  // namespace horeyeus::uitabs
