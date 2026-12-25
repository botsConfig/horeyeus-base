#pragma once

// [gaps] Pure logic for the "gaps" wiring in browser_ui.cpp (A77, A86, B91, B51, A48, A65). No GTK calls here:
// everything can be unit-tested (tests/test_logic_b.inc).

#include "ui_keys.hpp"
#include "ui_tabs.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {
namespace ui_gaps {

// ---- A77: ask before unloading a pinned tab or one that plays sound ----------------------------------------------------
// The sentence of the confirmation dialog; "" when nothing needs asking.
inline std::string unload_ask_text(bool pinned, bool playing_audio) {
    if (pinned && playing_audio) return "This tab is pinned and playing sound. Unload it anyway?\nIt loads again when you select it.";
    if (pinned) return "This tab is pinned. Unload it anyway?\nIt loads again when you select it.";
    if (playing_audio) return "This tab is playing sound. Unload it anyway?\nThe sound stops, and the page loads again when you select it.";
    return std::string();
}

// ---- B51: the address on the tab hover card and in the plain tooltip -----------------------------------------------------
constexpr size_t kTabAddressChars = 48;

// The address of a tab as one plain line for the hover card: no user name or password, control and direction characters
// dropped, cut in the middle when longer than max_chars. A built-in horeyeus:// page shows only its name (never the rest of
// the address: it can carry a token or a query), data: and javascript: addresses only their scheme. "" for an empty address.
inline std::string tab_address_line(const std::string& url, size_t max_chars = kTabAddressChars) {
    if (url.empty()) return std::string();
    auto starts = [&](const char* p) { return uitabs::ascii_ieq_prefix(url, p); };
    if (starts("horeyeus://")) {
        const size_t b = std::string("horeyeus://").size();
        const size_t e = url.find_first_of("/?#", b);
        return link_hover_text("horeyeus://" + url.substr(b, e == std::string::npos ? std::string::npos : e - b), max_chars);
    }
    if (starts("data:")) return "data:";
    if (starts("javascript:")) return "javascript:";
    if (starts("blob:")) return "blob:";
    std::string shown = url;
    const size_t scheme = shown.find("://");
    if (scheme != std::string::npos && scheme <= 12) {
        const size_t b = scheme + 3;
        const size_t e = shown.find_first_of("/?#", b);
        const size_t at = shown.rfind('@', e == std::string::npos ? std::string::npos : e);
        if (at != std::string::npos && at >= b && (e == std::string::npos || at < e)) shown.erase(b, at + 1 - b);  // user:password@
    }
    return link_hover_text(shown, max_chars);
}

// Plain tooltip (animations off): "title - address". Only the address when there is no title or it is the address.
inline std::string tab_tooltip_dash(const std::string& title, const std::string& url) {
    const std::string t = uitabs::plain_line(title, uitabs::kTooltipTitleChars);
    const std::string a = tab_address_line(url);
    if (t.empty()) return a;
    if (a.empty() || t == a || t == uitabs::plain_line(url, uitabs::kTooltipTitleChars)) return t;
    return t + " \xE2\x80\x94 " + a;
}

// ---- A86: autoplay per site has no "Ask" ---------------------------------------------------------------------------------
// Autoplay is allowed by default and a site set to Block needs a click, so "Ask" would only be a second name for "Allow".
// The Site settings page (tools_pages.hpp) renders one Ask/Allow/Block select per permission; this removes the Ask choice
// from the autoplay selects only (an Ask that was selected turns into a selected Allow). Other selects stay as they are.
inline std::string autoplay_without_ask(std::string html) {
    const std::string marker = "data-kind=\"autoplay\"";
    const std::string ask_open = "<option value=\"ask\"";
    const std::string allow_open = "<option value=\"allow\"";
    size_t pos = 0;
    while ((pos = html.find(marker, pos)) != std::string::npos) {
        pos += marker.size();
        const size_t end_sel = html.find("</select>", pos);
        const size_t ask = html.find(ask_open, pos);
        if (end_sel == std::string::npos || ask == std::string::npos || ask > end_sel) continue;
        const size_t ask_end = html.find("</option>", ask);
        if (ask_end == std::string::npos || ask_end > end_sel) continue;
        const bool was_selected = html.substr(ask, ask_end - ask).find(" selected") != std::string::npos;
        html.erase(ask, ask_end + 9 - ask);
        if (was_selected) {
            const size_t allow = html.find(allow_open, ask);
            const size_t sel_end = html.find("</select>", pos);
            if (allow != std::string::npos && sel_end != std::string::npos && allow < sel_end &&
                html.compare(allow + allow_open.size(), 9, " selected") != 0)
                html.insert(allow + allow_open.size(), " selected");
        }
    }
    return html;
}

// ---- B91: "Open" on a finished download (notification action and toast action) -------------------------------------------
// The same rule as the Downloads page: programs and scripts are never opened from here (use Show in folder).
inline bool download_openable(const std::string& file_name) {
    const size_t dot = file_name.rfind('.');
    if (dot == std::string::npos) return true;
    std::string ext = file_name.substr(dot);
    for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    static const char* const kRisky[] = {".desktop", ".sh", ".run", ".bin", ".appimage", ".jar", ".exe", ".bat", ".cmd", ".com", ".scr", ".ps1", ".command"};
    for (const char* r : kRisky) if (ext == r) return false;
    return true;
}

// Which action of a desktop notification was invoked: the keys we offer ("open", "folder") are known, anything else is ignored.
// Returns 0 = unknown / not ours, 1 = open, 2 = show in folder. "default" (a click on the body) is handled elsewhere.
inline int notice_action_kind(const std::string& key) {
    if (key == "open") return 1;
    if (key == "folder") return 2;
    return 0;
}

// ---- A48: the top blocked trackers in the privacy panel ---------------------------------------------------------------------
// Plain rows "host - N blocked" for the first `n` entries (already sorted by PrivacyManager::top_blocked). Hosts come from
// network requests: one line, capped, control characters dropped. Entries without a host or count are skipped.
inline std::vector<std::string> top_blocked_rows(const std::vector<std::pair<std::string, int>>& top, size_t n = 3) {
    std::vector<std::string> out;
    for (const auto& e : top) {
        if (out.size() >= n) break;
        const std::string host = uitabs::plain_line(e.first, 60);
        if (host.empty() || e.second <= 0) continue;
        out.push_back(host + " \xE2\x80\x94 " + std::to_string(e.second) + (e.second == 1 ? " block" : " blocks"));
    }
    return out;
}

}  // namespace ui_gaps
}  // namespace horeyeus
