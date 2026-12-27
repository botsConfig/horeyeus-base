#pragma once
// [life] Pure logic for how tabs are created, loaded, unloaded and restored, link clicks and the page context menu.
// No GTK, no WebKit, no I/O: src/browser_ui.cpp calls these and tests/test_logic_c.inc checks them.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus::ui_life {

// ==================== CLOSED TABS ON DISK (privacy) ====================
// The recently closed tabs and windows are written to <data_root>/closed_tabs.txt only while the user keeps tabs across
// restarts (restore_tabs). With it off, or with Tor for the whole browser, the list lives in memory only and no file stays.
inline bool closed_tabs_may_persist(bool restore_tabs, bool tor_whole_browser) { return restore_tabs && !tor_whole_browser; }

// Only ordinary web and file addresses go on the recently-closed list: no internal pages (reopening the start page or the
// settings is pointless and some show secrets), no goudp://, go://, data:, javascript: or about: addresses.
inline bool closed_tab_address_ok(const std::string& uri) {
    if (uri.empty() || uri.size() > 4096) return false;
    for (unsigned char c : uri)
        if (c < 0x20 || c == 0x7f) return false;
    auto starts = [&](const char* p) { return uri.rfind(p, 0) == 0; };
    if (!(starts("https://") || starts("http://") || starts("file://"))) return false;
    return uri.find("@internal:") == std::string::npos;
}

// ==================== UNLOAD A TAB BY HAND (A77) ====================
struct UnloadFacts {
    bool web_page = false;       // an http(s) page (not a built-in page)
    bool private_tab = false;    // isolated, Tor or goudp:// tab: its session lives only in the view
    bool pinned = false;
    bool playing_audio = false;
    bool loading = false;
    bool already_unloaded = false;
    bool split_pane = false;
    bool current = false;
    size_t tab_count = 1;
};
enum class UnloadVerdict { Ok, AlreadyUnloaded, NotWebPage, PrivateTab, Pinned, PlayingAudio, Loading, SplitPane, OnlyTab };

// The memory saver's rules, for the menu entry: the current tab can only go when another tab can be shown instead.
inline UnloadVerdict unload_verdict(const UnloadFacts& f) {
    if (f.already_unloaded) return UnloadVerdict::AlreadyUnloaded;
    if (!f.web_page) return UnloadVerdict::NotWebPage;
    if (f.private_tab) return UnloadVerdict::PrivateTab;
    if (f.pinned) return UnloadVerdict::Pinned;
    if (f.playing_audio) return UnloadVerdict::PlayingAudio;
    if (f.loading) return UnloadVerdict::Loading;
    if (f.split_pane) return UnloadVerdict::SplitPane;
    if (f.current && f.tab_count < 2) return UnloadVerdict::OnlyTab;
    return UnloadVerdict::Ok;
}
inline const char* unload_refusal_text(UnloadVerdict v) {
    switch (v) {
        case UnloadVerdict::Ok: return "";
        case UnloadVerdict::AlreadyUnloaded: return "This tab is already unloaded.";
        case UnloadVerdict::NotWebPage: return "Only web pages can be unloaded.";
        case UnloadVerdict::PrivateTab: return "Private and Tor tabs are never unloaded: they would lose their page.";
        case UnloadVerdict::Pinned: return "Pinned tabs are not unloaded. Unpin the tab first.";
        case UnloadVerdict::PlayingAudio: return "This tab is playing sound and stays loaded.";
        case UnloadVerdict::Loading: return "Wait until the page has finished loading.";
        case UnloadVerdict::SplitPane: return "A tab in split screen stays loaded.";
        case UnloadVerdict::OnlyTab: return "This is the only tab: there is nothing else to show.";
    }
    return "";
}
inline const char* unsaved_input_refusal_text() { return "This page has text you typed in. It stays loaded so nothing is lost."; }

// Which tab to show when the current one is unloaded: the nearest loaded neighbour (right side first), else the nearest
// neighbour of any kind. -1 when there is no other tab. `sleeping[i]` is true for tabs that are already unloaded.
inline int neighbour_to_select(size_t index, const std::vector<bool>& sleeping) {
    const size_t n = sleeping.size();
    if (n < 2 || index >= n) return -1;
    for (size_t d = 1; d < n; ++d) {
        if (index + d < n && !sleeping[index + d]) return static_cast<int>(index + d);
        if (index >= d && !sleeping[index - d]) return static_cast<int>(index - d);
    }
    return index + 1 < n ? static_cast<int>(index + 1) : static_cast<int>(index - 1);
}

// ==================== LAZY RESTORE (A76) ====================
// A tab restored from a session starts unloaded unless it is the one shown. Only addresses the session store writes.
inline bool starts_unloaded(bool is_shown, bool is_private, bool restoring_session) { return restoring_session && !is_shown && !is_private; }

// Title shown while the page is not loaded: the site name, or the address when there is none. Plain text, short.
inline std::string lazy_tab_title(const std::string& url) {
    size_t b = url.find("://");
    std::string rest = b == std::string::npos ? url : url.substr(b + 3);
    size_t e = rest.find_first_of("/?#");
    std::string host = rest.substr(0, e);
    const size_t at = host.rfind('@');
    if (at != std::string::npos) host.erase(0, at + 1);  // never show user:password
    std::string out;
    for (unsigned char c : host) out.push_back(c < 0x20 || c == 0x7f ? ' ' : static_cast<char>(c));
    if (out.size() > 60) out.resize(60);
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();  // not mid-character (rare)
    if (out.empty()) return "New Tab";
    if (out.rfind("www.", 0) == 0 && out.size() > 4) out.erase(0, 4);
    return out;
}

// The address a session file must hold for a tab. An unloaded tab keeps its pending address (an unloaded view shows
// about:blank, which is never written). `view_uri` is what the view reports now, `tab_uri` what the tab remembers.
inline std::string session_address(const std::string& tab_uri, const std::string& pending_uri, bool unloaded, const std::string& view_uri) {
    auto blank = [](const std::string& u) { return u.empty() || u == "about:blank"; };
    if (unloaded && !blank(pending_uri)) return pending_uri;
    if (!blank(tab_uri)) return tab_uri;
    if (!blank(view_uri)) return view_uri;
    return std::string();
}

// ==================== CRASH RECOVERY OFFER (B92) ====================
// <data_root>/running-<pid>.lock exists while a window process runs and is removed at a clean exit. It holds
//   PWLOCK 1 / pid <n> / start <process start ticks> / one line per open web tab ("pin <address>" when pinned).
// Only http, https and file addresses of ordinary tabs; never isolated, Tor or goudp:// tabs.
struct RecoveryTab {
    std::string url;
    bool pinned = false;
};
struct RecoveryLock {
    bool valid = false;
    long long pid = 0;
    long long start = 0;
    std::vector<RecoveryTab> tabs;
};
constexpr size_t kMaxRecoveryTabs = 100;

inline std::string recovery_lock_name(long long pid) { return "running-" + std::to_string(pid) + ".lock"; }
// pid from a file name "running-<digits>.lock", 0 for any other name.
inline long long recovery_lock_pid(const std::string& name) {
    const std::string pre = "running-", post = ".lock";
    if (name.size() <= pre.size() + post.size() || name.rfind(pre, 0) != 0 || name.compare(name.size() - post.size(), post.size(), post) != 0) return 0;
    const std::string digits = name.substr(pre.size(), name.size() - pre.size() - post.size());
    if (digits.empty() || digits.size() > 10) return 0;
    long long v = 0;
    for (char c : digits) {
        if (c < '0' || c > '9') return 0;
        v = v * 10 + (c - '0');
    }
    return v;
}
inline std::string serialize_recovery_lock(long long pid, long long start, const std::vector<RecoveryTab>& tabs) {
    std::string out = "PWLOCK 1\npid " + std::to_string(pid) + "\nstart " + std::to_string(start) + "\n";
    size_t n = 0;
    for (const auto& t : tabs) {
        if (n >= kMaxRecoveryTabs) break;
        if (!closed_tab_address_ok(t.url) || t.url.rfind("file://", 0) == 0 || t.url.find('\n') != std::string::npos) continue;
        out += (t.pinned ? "pin " : "") + t.url + "\n";
        ++n;
    }
    return out;
}
inline RecoveryLock parse_recovery_lock(const std::string& text) {
    RecoveryLock r;
    size_t pos = 0;
    int stage = 0;  // 0 magic, 1 pid, 2 start, 3 tabs
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto num = [&](const char* key, long long& out) {
            const std::string k = std::string(key) + " ";
            if (line.rfind(k, 0) != 0) return false;
            const std::string d = line.substr(k.size());
            if (d.empty() || d.size() > 19) return false;
            long long v = 0;
            for (char c : d) {
                if (c < '0' || c > '9') return false;
                v = v * 10 + (c - '0');
            }
            out = v;
            return true;
        };
        if (stage == 0) { if (line != "PWLOCK 1") return RecoveryLock(); ++stage; }
        else if (stage == 1) { if (!num("pid", r.pid)) return RecoveryLock(); ++stage; }
        else if (stage == 2) { if (!num("start", r.start)) return RecoveryLock(); ++stage; r.valid = true; }
        else {
            if (r.tabs.size() >= kMaxRecoveryTabs) break;
            RecoveryTab t;
            if (line.rfind("pin ", 0) == 0) { t.pinned = true; line.erase(0, 4); }
            if (!closed_tab_address_ok(line) || line.rfind("file://", 0) == 0) continue;
            t.url = line;
            r.tabs.push_back(std::move(t));
        }
    }
    return r;
}
// Field 22 of /proc/<pid>/stat (start time in ticks since boot); -1 when the text does not parse. The command name
// (field 2) may hold spaces and parentheses, so fields count from the LAST ')'.
inline long long parse_proc_start_time(const std::string& stat) {
    const size_t rp = stat.rfind(')');
    if (rp == std::string::npos) return -1;
    size_t i = rp + 1;
    int field = 2;  // the field that ended at ')'
    while (i < stat.size()) {
        while (i < stat.size() && stat[i] == ' ') ++i;
        if (i >= stat.size()) break;
        size_t j = i;
        while (j < stat.size() && stat[j] != ' ' && stat[j] != '\n') ++j;
        ++field;
        if (field == 22) {
            const std::string tok = stat.substr(i, j - i);
            if (tok.empty() || tok.size() > 19) return -1;
            long long v = 0;
            for (char c : tok) {
                if (c < '0' || c > '9') return -1;
                v = v * 10 + (c - '0');
            }
            return v;
        }
        i = j;
    }
    return -1;
}
// The process that wrote a lock is still running when its pid exists and has the same start time (a reused pid does not).
inline bool lock_owner_alive(bool pid_exists, long long stored_start, long long current_start) {
    if (!pid_exists) return false;
    if (stored_start <= 0 || current_start <= 0) return true;  // cannot tell: assume it runs, never offer by mistake
    return stored_start == current_start;
}
// Tabs worth offering: not already open, no duplicates, capped. Empty = no offer.
inline std::vector<RecoveryTab> recovery_to_offer(const std::vector<RecoveryTab>& recovered, const std::vector<std::string>& open_urls) {
    std::vector<RecoveryTab> out;
    for (const auto& t : recovered) {
        if (out.size() >= kMaxRecoveryTabs) break;
        if (!closed_tab_address_ok(t.url)) continue;
        if (std::find(open_urls.begin(), open_urls.end(), t.url) != open_urls.end()) continue;
        bool dup = false;
        for (const auto& o : out) if (o.url == t.url) { dup = true; break; }
        if (!dup) out.push_back(t);
    }
    return out;
}
inline std::string recovery_offer_text(size_t tabs) {
    return "PEROW closed unexpectedly. Restore your " + (tabs == 1 ? std::string("tab") : std::to_string(tabs) + " tabs") + "?";
}

// ==================== BACKGROUND TABS FROM LINKS (A43) ====================
enum class LinkOpen { Normal, Background, Foreground };
constexpr unsigned kModShift = 1u << 0, kModCtrl = 1u << 2, kModAlt = 1u << 3, kModSuper = 1u << 26;
// A user click on a link: Ctrl+click or middle-click opens a background tab, with Shift in front. Ctrl+Enter on the focused
// link comes as button 0 and counts like Ctrl+click. Alt or Super with the click, other buttons and everything that is not a
// user's link click stay as they are.
inline LinkOpen link_open_mode(bool link_clicked, bool user_gesture, unsigned button, unsigned modifiers) {
    if (!link_clicked || !user_gesture) return LinkOpen::Normal;
    if (modifiers & (kModAlt | kModSuper)) return LinkOpen::Normal;
    const bool shift = (modifiers & kModShift) != 0, ctrl = (modifiers & kModCtrl) != 0;
    if (button == 2) return shift ? LinkOpen::Foreground : LinkOpen::Background;
    if ((button == 1 || button == 0) && ctrl) return shift ? LinkOpen::Foreground : LinkOpen::Background;
    return LinkOpen::Normal;
}
struct TabMode {
    bool isolated = false;
    bool tor = false;
};
// A tab opened from a page keeps the source tab's privacy: isolation and Tor are inherited and never dropped.
inline TabMode inherited_tab_mode(bool src_isolated, bool src_tor, bool tor_whole_browser) {
    TabMode m;
    m.tor = src_tor;
    m.isolated = src_isolated || src_tor || tor_whole_browser;
    return m;
}

// ==================== PAGE CONTEXT MENU (A44) ====================
constexpr size_t kMaxSearchChars = 200;  // the selected text sent to the search engine
constexpr size_t kMaxMenuLabelChars = 40;  // the part of it shown in a menu label

inline size_t utf8_len_at(const std::string& s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return 1;
    size_t n = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xC2 && c < 0xE0 ? 2 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    unsigned cp = n == 2 ? (c & 0x1Fu) : n == 3 ? (c & 0x0Fu) : (c & 0x07u);
    for (size_t k = 1; k < n; ++k) {
        const unsigned char cc = static_cast<unsigned char>(s[i + k]);
        if ((cc & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (cc & 0x3Fu);
    }
    if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return n;
}

// Selected page text as one clean line: invalid bytes and control characters go, runs of white space become one space,
// the ends are trimmed, and at most `max_chars` characters (not bytes) are kept.
inline std::string clean_selection(const std::string& raw, size_t max_chars = kMaxSearchChars) {
    std::string out;
    size_t chars = 0;
    bool space = false;
    for (size_t i = 0; i < raw.size() && chars < max_chars;) {
        const size_t n = utf8_len_at(raw, i);
        if (n == 0) { ++i; continue; }
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        const bool ws = c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v' ||
                        (n == 2 && c == 0xC2 && static_cast<unsigned char>(raw[i + 1]) == 0xA0);  // no-break space
        if (ws) {
            space = !out.empty();
            i += n;
            continue;
        }
        if (n == 1 && (c < 0x20 || c == 0x7f)) { i += 1; continue; }
        if (space) { out.push_back(' '); ++chars; space = false; if (chars >= max_chars) break; }
        out.append(raw, i, n);
        ++chars;
        i += n;
    }
    return out;
}

// Text from a page inside a menu label: plain text, no mnemonic underscores (replaced by spaces), cut to `max_chars`
// characters with an ellipsis. Page text is untrusted, so nothing here is ever read as markup or as a shortcut key.
inline std::string menu_label_text(const std::string& untrusted, size_t max_chars = kMaxMenuLabelChars) {
    std::string clean = clean_selection(untrusted, kMaxSearchChars);
    std::string out;
    size_t chars = 0;
    bool cut = false;
    for (size_t i = 0; i < clean.size();) {
        const size_t n = utf8_len_at(clean, i);
        if (n == 0) { ++i; continue; }
        if (chars >= max_chars) { cut = true; break; }
        if (n == 1 && clean[i] == '_') out.push_back(' ');
        else out.append(clean, i, n);
        ++chars;
        i += n;
    }
    if (cut) out += "\xE2\x80\xA6";
    return out;
}

inline std::string search_engine_label(const std::string& engine) {
    std::string e;
    for (unsigned char c : engine) e.push_back(static_cast<char>(std::tolower(c)));
    if (e == "brave") return "Brave";
    if (e == "startpage") return "Startpage";
    if (e == "wikipedia" || e == "wiki") return "Wikipedia";
    if (e == "scholar") return "Scholar";
    if (e == "custom") return "your search engine";
    return "DuckDuckGo";
}
// "Search DuckDuckGo for “text”": the engine name is ours, the quoted part is untrusted and shortened.
inline std::string search_selection_label(const std::string& engine, const std::string& selection) {
    return "Search " + search_engine_label(engine) + " for \xE2\x80\x9C" + menu_label_text(selection) + "\xE2\x80\x9D";
}

}  // namespace horeyeus::ui_life
