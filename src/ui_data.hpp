#pragma once

// [data] Pure logic for the data pages wiring in browser_ui.cpp (passwords, bookmarks, privacy, extensions, reading).
// No GTK calls here: everything can be unit-tested (tests/test_pkg4.inc).

#include "closed_tabs_store.hpp"
#include "config.hpp"
#include "data_import.hpp"
#include "site_prefs.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {
namespace ui_data {

// ---- A59: crash-safe autosave ----------------------------------------------------------------------------------------
// The one question "should the 60 s autosave timer run (and keep its file)?". Today: only while "restore tabs" is on.
// NOTE for the merger: coder `life` (B92, offer recovery after a crash) may need the autosave too; if so widen this one
// function (for example `return cfg.restore_tabs || recovery_offer_enabled(cfg);`) and nothing else has to change.
inline bool autosave_wanted(const UserConfig& cfg) { return cfg.restore_tabs; }

// A tab may go into an autosave only when it is a plain http(s) page of a normal (not isolated, not Tor) tab.
inline bool autosave_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return uri.rfind("https://", 0) == 0 || uri.rfind("http://", 0) == 0;
}

// ---- A49: forget this site -------------------------------------------------------------------------------------------
// True when `host` is `site` or a subdomain of it (both lower-case, no leading "www." expected on `site`).
inline bool site_host_matches(const std::string& host, const std::string& site) {
    if (host.empty() || site.empty()) return false;
    if (host == site) return true;
    return host.size() > site.size() + 1 && host.compare(host.size() - site.size(), std::string::npos, site) == 0 &&
           host[host.size() - site.size() - 1] == '.';
}

// The site-prefs hosts that belong to `site` (the site itself and its subdomains).
inline std::vector<std::string> site_prefs_hosts_for(const SitePrefs& prefs, const std::string& site) {
    std::vector<std::string> out;
    for (const auto& h : prefs.hosts())
        if (site_host_matches(h, site)) out.push_back(h);
    return out;
}

// A copy of the closed-tabs store without the tabs of `site` and its subdomains (a window loses just those tabs; a
// window that becomes empty disappears). Newest first order is kept.
inline ClosedTabsStore closed_tabs_without_host(const ClosedTabsStore& in, const std::string& site) {
    ClosedTabsStore out;
    auto keep = [&](const ClosedTab& t) { return !site_host_matches(SitePrefs::host_of(t.url), site); };
    for (auto it = in.items().rbegin(); it != in.items().rend(); ++it)  // oldest first, push() puts it in front
        if (keep(*it)) out.push(*it);
    for (auto it = in.windows().rbegin(); it != in.windows().rend(); ++it) {
        std::vector<ClosedTab> w;
        for (const auto& t : *it) if (keep(t)) w.push_back(t);
        out.push_window(std::move(w));
    }
    return out;
}

// ---- A61/A48: privacy report ------------------------------------------------------------------------------------------
inline std::string json_escape_min(const std::string& s) {
    std::string o;
    for (const unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c < 0x20 || c == 0x7f || c == '<' || c == '>' || c == '&') {
            static const char* kHex = "0123456789abcdef";
            o += "\\u00"; o += kHex[c >> 4]; o += kHex[c & 15];
        } else o += static_cast<char>(c);
    }
    return o;
}

inline std::string privacy_report_json(const std::vector<std::pair<std::string, int>>& top, int cookie_sites, int cookies_total,
                                       size_t blocked_total_hint = 0, bool cookies_only = false) {
    long long total = static_cast<long long>(blocked_total_hint);
    if (total == 0) for (const auto& t : top) total += t.second;
    std::string j = "{\"blocked_total\":" + std::to_string(total) + ",\"top_blocked\":[";
    for (size_t i = 0; i < top.size(); ++i) {
        if (i) j += ",";
        j += "[\"" + json_escape_min(top[i].first) + "\"," + std::to_string(top[i].second) + "]";
    }
    j += "],\"cookie_sites\":" + std::to_string(std::max(0, cookie_sites)) + ",\"cookies_total\":" + std::to_string(std::max(0, cookies_total));
    if (cookies_only) j += ",\"cookies_only\":true";  // the hosts' cookies were blocked, their requests were not
    j += "}";
    return j;
}

// ---- A47: reading time -----------------------------------------------------------------------------------------------
// Evaluated in the page: the number of words of document.body.innerText, 0 when the text is over 5 MB (not counted) or
// there is none. The result is capped again on this side (reading_words_clamped).
inline std::string word_count_js() {
    return "(function(){try{var b=document.body;if(!b)return 0;var t=b.innerText||'';if(t.length>5000000)return 0;"
           "var m=t.match(/\\S+/g);return m?m.length:0;}catch(e){return 0;}})()";
}

constexpr int kMaxCountedWords = 1000000;
inline int reading_words_clamped(double raw) {
    if (!(raw >= 1.0)) return 0;
    return raw > kMaxCountedWords ? kMaxCountedWords : static_cast<int>(raw);
}

// ---- B59: onboarding import step --------------------------------------------------------------------------------------
// Display names of the other browsers that have bookmarks or history to bring over (each name once, in found order).
inline std::vector<std::string> import_browser_names(const std::vector<data_import::SourceProfile>& profiles) {
    std::vector<std::string> out;
    for (const auto& p : profiles) {
        if (!p.has_bookmarks && !p.has_history) continue;
        if (p.browser.empty() || std::find(out.begin(), out.end(), p.browser) != out.end()) continue;
        out.push_back(p.browser);
    }
    return out;
}

// ---- B50: open all bookmarks as tabs -----------------------------------------------------------------------------------
constexpr size_t kOpenAllMax = 50;
inline bool open_all_address_ok(const std::string& url) {
    if (url.empty() || url.size() > 4096) return false;
    return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("file://", 0) == 0;
}
// The first kOpenAllMax acceptable addresses, in order, without repeats.
inline std::vector<std::string> open_all_filter(const std::vector<std::string>& urls) {
    std::vector<std::string> out;
    for (const auto& u : urls) {
        if (out.size() >= kOpenAllMax) break;
        if (!open_all_address_ok(u)) continue;
        if (std::find(out.begin(), out.end(), u) != out.end()) continue;
        out.push_back(u);
    }
    return out;
}

// One click on "Open all in tabs" makes a burst of window.open calls. At most kOpenAllMax of a burst get a tab; a pause of
// more than kOpenAllGapMs between two calls starts a new burst.
constexpr int64_t kOpenAllGapMs = 3000;
struct OpenAllBurst {
    size_t count = 0;
    int64_t last_ms = 0;
    bool allow(int64_t now_ms) {
        if (count == 0 || now_ms - last_ms > kOpenAllGapMs) count = 0;
        last_ms = now_ms;
        if (count >= kOpenAllMax) return false;
        ++count;
        return true;
    }
};
// True for the built-in bookmarks page as the opener of a window request (an address web pages cannot have).
inline bool is_bookmarks_page_uri(const std::string& uri) {
    return uri == "perow://bookmarks" || uri.rfind("perow://bookmarks/", 0) == 0 || uri.rfind("perow://bookmarks?", 0) == 0 ||
           uri.rfind("perow://bookmarks#", 0) == 0;
}

// ---- A90: extensions per site ----------------------------------------------------------------------------------------
// Menu text for one extension on the current site: a check mark when it runs there.
inline std::string extension_site_label(const std::string& name, bool allowed) {
    std::string n = name.empty() ? std::string("(unnamed)") : name;
    if (n.size() > 40) n.resize(40);
    return n + (allowed ? "  \xE2\x9C\x93" : "  (off here)");
}
// Only real web pages: never internal pages, never an empty address.
inline bool extension_site_menu_applies(const std::string& uri) {
    return uri.rfind("https://", 0) == 0 || uri.rfind("http://", 0) == 0;
}

}  // namespace ui_data
}  // namespace horeyeus
