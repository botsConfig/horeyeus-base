#pragma once
// Built-in tool pages: view-source, recently closed tabs, page info, site settings, clear browsing data,
// shortcuts help, saved sessions and cookie manager (plus a QR code). Pure functions that return a complete
// HTML page; the browser decides which horeyeus:// address shows which page and handles the messages the pages post.
//
// Every builder takes an optional trailing `const UserConfig* cfg`. With it the page uses the theme palette and the
// bridge token of that configuration (so its buttons reach the browser); without it the page uses the default palette
// and posts without a token (used by tests and previews). All input is untrusted: values are HTML-escaped, and values
// that must reach JavaScript travel through data-* attributes and are posted with JSON.stringify.
//
// Messages posted (format "name:<json>"; names are on the whitelist in page_messages.hpp):
//   reopen-closed:{index}  clear-site-data:{host}  site-pref-set:{host,kind,value}  site-pref-clear:{host}
//   clear-data:{items:[...],range}  session-save:{name}  session-open:{name}  session-delete:{name}
//   cookie-delete:{domain,name?}  clear_cookies (no payload; delete all cookies)

#include "builtin_extra_pages.hpp"
#include "passkeys.hpp"
#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

namespace tools_pages_detail {

inline std::string esc(const std::string& s) { return extra_html_escape(s); }

// Page-specific layout only; colours, spacing tokens and controls come from the shared page stylesheet.
inline const char* extra_css() {
    return "[hidden]{display:none!important}"
           ".src{width:100%;border-collapse:collapse;font:12px/1.5 ui-monospace,'DejaVu Sans Mono',monospace}"
           ".src td{padding:0 8px;vertical-align:top}"
           ".src td.n{width:1%;text-align:right;color:var(--muted);user-select:none;-webkit-user-select:none;white-space:nowrap}"
           ".src td.n::before{content:attr(data-n)}"
           ".src td.c{white-space:pre;tab-size:4}"
           ".src.wrap-on td.c{white-space:pre-wrap;word-break:break-word}"
           ".src-card{overflow:auto;padding:8px 0}"
           ".kv{display:grid;grid-template-columns:max-content 1fr;gap:8px 24px;margin:0}"
           ".kv dt{color:var(--muted)}.kv dd{margin:0;word-break:break-word}"
           ".opts{display:flex;flex-direction:column;gap:8px;margin-bottom:16px}"
           ".opts label{display:flex;gap:8px;align-items:center;cursor:pointer}"
           ".sitegrid{width:100%;border-collapse:collapse;font-size:13px}"
           ".sitegrid th{text-align:left;color:var(--muted);font-weight:500;padding:8px;border-bottom:1px solid var(--border);white-space:nowrap}"
           ".sitegrid td{padding:8px;border-bottom:1px solid var(--border);vertical-align:middle}"
           ".sitegrid tr:last-child td{border-bottom:0}.sitegrid select{min-height:32px;line-height:30px}"
           ".tablewrap{overflow-x:auto}"
           ".confirm{display:none;gap:8px;align-items:center;flex-wrap:wrap}.confirm.show{display:flex}"
           ".ck summary{cursor:pointer;display:flex;gap:12px;align-items:center;justify-content:space-between;padding:8px 0}"
           ".ck-list{padding:0 0 8px 16px}"
           ".searchrow{display:flex;gap:8px;align-items:center;margin-bottom:12px}";
}

// Whole page: head (title, shared stylesheet, bridge helper), header with title and actions, body, footer.
//   actions_html : buttons for the header (already escaped HTML)
//   body_html    : the page content
//   script       : page JavaScript (without <script> tags)
inline std::string page(const std::string& title, const std::string& subtitle, const std::string& actions_html,
                        const std::string& body_html, const std::string& script, const std::string& footer_label,
                        const UserConfig* cfg) {
    const UserConfig fallback;
    const UserConfig& c = cfg ? *cfg : fallback;
    const std::string prefix = (cfg && !cfg->bridge_token.empty()) ? "@internal:" + cfg->bridge_token + ":" : std::string();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>" << esc(title) << "</title><style>" << build_extra_page_css(c.palette()) << extra_css()
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(prefix) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << script
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\"><div><h1>" << esc(title) << "</h1>";
    if (!subtitle.empty()) out << "<div class=\"muted\">" << esc(subtitle) << "</div>";
    out << "</div></div>";
    if (!actions_html.empty()) out << "<div class=\"actions\">" << actions_html << "</div>";
    out << "</header>" << body_html
        << "<footer><span>Prowseir &middot; " << esc(footer_label) << "</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

// Parses text as JSON; false for malformed input.
inline bool parse(const std::string& text, passkeys::Json& out) {
    return passkeys::json_parse(text, out, 16);
}

// "just now", "5 min ago", "3 h ago", "2 d ago", "4 w ago" ...
inline std::string age_text(long long now, long long then) {
    if (then <= 0) return "";
    const long long d = now - then;
    if (d < 60) return "just now";
    if (d < 3600) return std::to_string(d / 60) + " min ago";
    if (d < 86400) return std::to_string(d / 3600) + " h ago";
    if (d < 86400LL * 14) return std::to_string(d / 86400) + " d ago";
    if (d < 86400LL * 90) return std::to_string(d / (86400LL * 7)) + " w ago";
    if (d < 86400LL * 730) return std::to_string(d / (86400LL * 30)) + " mo ago";
    return std::to_string(d / (86400LL * 365)) + " y ago";
}

// "2026-12-25 14:30 UTC" from unix seconds.
inline std::string utc_text(long long t) {
    if (t <= 0) return "";
    std::time_t tt = static_cast<std::time_t>(t);
    std::tm tmv{};
    if (!platform::utc_time_safe(tt, tmv)) return "";
    char buf[40];
    if (std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M UTC", &tmv) == 0) return "";
    return buf;
}

}  // namespace tools_pages_detail

// ==================== A7: VIEW SOURCE ====================
inline std::string source_view_html(const std::string& url, const std::string& source,
                                    const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    std::ostringstream body;
    body << "<section class=\"card src-card\"><table class=\"src\" id=\"src\" aria-label=\"Page source\"><tbody>";
    size_t start = 0;
    size_t n = 0;
    while (start <= source.size()) {
        size_t nl = source.find('\n', start);
        const bool last = nl == std::string::npos;
        if (last && start == source.size() && n > 0) break;  // trailing newline: no extra empty line
        std::string line = source.substr(start, last ? std::string::npos : nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++n;
        body << "<tr><td class=\"n\" data-n=\"" << n << "\"></td><td class=\"c\">" << d::esc(line) << "</td></tr>";
        if (last) break;
        start = nl + 1;
    }
    body << "</tbody></table></section>";
    const std::string actions =
        "<button type=\"button\" class=\"btn\" id=\"wrap-btn\" aria-pressed=\"false\" onclick=\"toggleWrap(this)\">Wrap lines</button>";
    const std::string script =
        "function toggleWrap(b){const on=document.getElementById('src').classList.toggle('wrap-on');"
        "b.setAttribute('aria-pressed',on?'true':'false');b.classList.toggle('on',on);}";
    const std::string title = "Source of " + url;
    return d::page(title, std::to_string(n) + (n == 1 ? " line" : " lines"), actions, body.str(), script, "View source", cfg);
}

// ==================== A8: RECENTLY CLOSED TABS ====================
// items_json: array of {index, url, title, closed_at (unix seconds)}, newest first (ClosedTabsStore::to_json()). "Reopen"
// posts reopen-closed:{index} with the item's own `index` field, or its position in the array when it has none (the button
// then turns into "Reopened", so the numbers stay valid until the page is drawn again). `now` (unix seconds, 0 = current
// time) only decides the "5 min ago" text.
inline std::string recently_closed_html(const std::string& items_json, long long now = 0,
                                        const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    if (now <= 0) now = static_cast<long long>(std::time(nullptr));
    passkeys::Json root;
    const passkeys::Json* list = nullptr;
    if (d::parse(items_json, root)) {
        if (root.is_array()) list = &root;
        else if (root.is_object()) {
            const passkeys::Json* it = root.find("items");
            if (it && it->is_array()) list = it;
        }
    }
    size_t shown = 0;
    std::ostringstream rows;
    if (list) {
        for (size_t i = 0; i < list->items.size(); ++i) {
            const passkeys::Json& it = list->items[i];
            if (!it.is_object()) continue;
            const std::string url = it.get_string("url");
            std::string title = it.get_string("title");
            if (title.empty()) title = url;
            if (title.empty() && url.empty()) continue;
            const std::string age = d::age_text(now, static_cast<long long>(it.get_number("closed_at")));
            const long long index = (it.find("index") && it.find("index")->is_number() && it.find("index")->number >= 0)
                                        ? static_cast<long long>(it.find("index")->number) : static_cast<long long>(i);
            rows << "<div class=\"row\" data-closed><div><strong>" << d::esc(title) << "</strong>"
                 << "<div class=\"muted\" style=\"word-break:break-all;margin-top:4px;\">" << d::esc(url);
            if (!age.empty()) rows << " &middot; " << d::esc(age);
            rows << "</div></div><div class=\"actions\"><button type=\"button\" class=\"btn btn-sm\" data-index=\"" << index
                 << "\" onclick=\"reopenClosed(this)\">Reopen</button></div></div>";
            ++shown;
        }
    }
    std::ostringstream body;
    body << "<section class=\"card\">";
    if (shown == 0) {
        body << "<div class=\"empty\"><p class=\"empty-title\">No recently closed tabs</p>"
                "<p class=\"muted\">Tabs you close show up here so you can bring them back.</p></div>";
    } else {
        body << "<h2>Closed tabs (" << shown << ")</h2>" << rows.str();
    }
    body << "</section>";
    const std::string actions = "<a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
                                "<a class=\"btn\" href=\"horeyeus://history/\">History</a>";
    const std::string script =
        "function reopenClosed(b){post('reopen-closed:'+JSON.stringify({index:Number(b.dataset.index)}));"
        "b.disabled=true;b.textContent='Reopened';}";
    return d::page("Recently closed tabs", "Tabs you closed recently", actions, body.str(), script,
                   "Recently closed", cfg);
}

// ==================== A16: PAGE INFO ====================
struct PageInfoData {
    std::string url, host, tls_summary;
    int cookie_count = 0;
    int tracker_count = 0;
    std::string perms_json;  // object {"camera":"allow",...} or array [{"kind":"camera","value":"allow"},...]
    bool secure = false;
};

namespace tools_pages_detail {
// "camera" -> "Camera", "user_agent" -> "User agent".
inline std::string kind_label(std::string k) {
    for (char& c : k) if (c == '_' || c == '-') c = ' ';
    if (!k.empty() && k[0] >= 'a' && k[0] <= 'z') k[0] = static_cast<char>(k[0] - 'a' + 'A');
    return k;
}
inline std::string state_label(const std::string& v) {
    if (v == "allow") return "Allowed";
    if (v == "block") return "Blocked";
    if (v == "ask" || v.empty()) return "Ask";
    return v;
}
}  // namespace tools_pages_detail

// Sends: clear-site-data:{host}. "Site settings" is a plain link to horeyeus://site-settings.
inline std::string page_info_html(const PageInfoData& info, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    std::ostringstream body;
    body << "<section class=\"card\"><dl class=\"kv\">"
         << "<dt>Address</dt><dd>" << d::esc(info.url) << "</dd>"
         << "<dt>Connection</dt><dd>";
    if (info.secure) {
        body << "<span class=\"badge badge-ok\">Secure</span>";
        if (!info.tls_summary.empty()) body << " " << d::esc(info.tls_summary);
    } else {
        body << "<strong style=\"color:var(--danger)\">Not secure - information you send can be read by others</strong>";
    }
    body << "</dd><dt>Cookies</dt><dd>" << info.cookie_count << (info.cookie_count == 1 ? " cookie" : " cookies") << "</dd>"
         << "<dt>Trackers blocked</dt><dd>" << info.tracker_count << "</dd>"
         << "<dt>Permissions</dt><dd>";
    std::vector<std::pair<std::string, std::string>> perms;
    passkeys::Json pj;
    if (!info.perms_json.empty() && d::parse(info.perms_json, pj)) {
        if (pj.is_object()) {
            for (const auto& m : pj.members) {
                if (m.second.is_string()) perms.emplace_back(m.first, m.second.string);
            }
        } else if (pj.is_array()) {
            for (const auto& it : pj.items) {
                if (!it.is_object()) continue;
                std::string k = it.get_string("kind", it.get_string("name"));
                if (!k.empty()) perms.emplace_back(k, it.get_string("value", it.get_string("state")));
            }
        }
    }
    if (perms.empty()) {
        body << "<span class=\"muted\">No special permissions set for this site</span>";
    } else {
        for (const auto& p : perms) {
            body << "<div>" << d::esc(d::kind_label(p.first)) << ": <strong>" << d::esc(d::state_label(p.second))
                 << "</strong></div>";
        }
    }
    body << "</dd></dl></section>"
         << "<section class=\"card\"><div class=\"actions\">"
         << "<a class=\"btn\" href=\"horeyeus://site-settings\">Site settings</a>"
         << "<button type=\"button\" class=\"btn btn-del\" data-host=\"" << d::esc(info.host) << "\" onclick=\"clearSiteData(this)\""
         << (info.host.empty() ? " disabled" : "") << ">Clear data for this site</button></div></section>";
    const std::string script =
        "function clearSiteData(b){post('clear-site-data:'+JSON.stringify({host:b.dataset.host}));"
        "b.disabled=true;b.textContent='Clearing\\u2026';}";
    return d::page(info.host.empty() ? "Page info" : "Page info: " + info.host, "", "", body.str(), script, "Page info", cfg);
}

// ==================== A17: SITE SETTINGS ====================
// prefs_json: array of {host, zoom (number or null; percent, values of 5 or less are read as a factor), camera, microphone,
// location, notifications, popups, autoplay ("ask" | "allow" | "block"; missing or unknown shows Ask), user_agent (the full
// user-agent string, "" = default), reader (bool), hidden (count of hidden elements)} as SitePrefs::to_json() gives it; an
// object {host: {...}} is accepted too. The "Reader view" and "Hidden elements" columns appear when an entry has those keys.
// ua_presets: {id, label, ua} choices for the user-agent select. The selected one is the preset whose ua equals the stored
// string; a stored string that matches none shows an extra "Custom" entry that cannot be chosen again; with no preset that
// has an empty ua, a leading "Default" entry with id "default" stands for the empty string. With no presets at all the
// user agent is shown as read-only text.
// Sends: site-pref-set:{host,kind,value} (value is always a string) with kind zoom (percent), camera, microphone, location,
// notifications, popups, autoplay (ask|allow|block), user_agent (the preset id), reader ("1" or "0"), hidden ("clear");
// and site-pref-clear:{host}.
inline std::string site_settings_html(const std::string& prefs_json, const std::vector<std::array<std::string, 3>>& ua_presets,
                                      const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    struct Entry { std::string host; passkeys::Json prefs; };
    std::vector<Entry> entries;
    passkeys::Json root;
    if (d::parse(prefs_json, root)) {
        if (root.is_object()) {
            for (const auto& m : root.members) if (!m.first.empty()) entries.push_back({m.first, m.second});
        } else if (root.is_array()) {
            for (const auto& it : root.items) {
                if (!it.is_object()) continue;
                const std::string h = it.get_string("host");
                if (!h.empty()) entries.push_back({h, it});
            }
        }
    }
    bool any_reader = false, any_hidden = false;
    for (const auto& e : entries) {
        if (e.prefs.is_object() && e.prefs.find("reader")) any_reader = true;
        if (e.prefs.is_object() && e.prefs.find("hidden")) any_hidden = true;
    }
    static const char* const kPermKinds[] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
    static const char* const kPermLabels[] = {"Camera", "Microphone", "Location", "Notifications", "Pop-ups", "Autoplay"};
    static const int kZooms[] = {50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300};

    auto select_open = [&](const std::string& host, const char* kind, const std::string& label) {
        return "<select data-host=\"" + d::esc(host) + "\" data-kind=\"" + kind + "\" aria-label=\"" + d::esc(label + " for " + host) +
               "\" onchange=\"setPref(this)\">";
    };
    auto option = [](const std::string& value, const std::string& text, bool on) {
        return "<option value=\"" + d::esc(value) + "\"" + (on ? " selected" : "") + ">" + d::esc(text) + "</option>";
    };
    bool has_default_preset = false;
    for (const auto& p : ua_presets) if (p[2].empty()) has_default_preset = true;

    std::ostringstream body;
    body << "<section class=\"card\">";
    body << "<div class=\"empty\" id=\"no-sites\"" << (entries.empty() ? "" : " hidden")
         << "><p class=\"empty-title\">No site-specific settings yet</p>"
            "<p class=\"muted\">Zoom levels and permissions you choose for a single site are listed here.</p></div>";
    body << "<div class=\"tablewrap\"" << (entries.empty() ? " hidden" : "") << " id=\"sites-wrap\"><table class=\"sitegrid\"><thead><tr><th>Site</th><th>Zoom</th>";
    for (const char* l : kPermLabels) body << "<th>" << l << "</th>";
    body << "<th>User agent</th>";
    if (any_reader) body << "<th>Reader view</th>";
    if (any_hidden) body << "<th>Hidden elements</th>";
    body << "<th></th></tr></thead><tbody id=\"sites\">";
    for (const auto& e : entries) {
        const bool obj = e.prefs.is_object();
        body << "<tr data-host=\"" << d::esc(e.host) << "\"><td><strong style=\"word-break:break-all\">" << d::esc(e.host) << "</strong></td>";
        double z = obj ? e.prefs.get_number("zoom", 100.0) : 100.0;
        if (z <= 5.0) z *= 100.0;
        int zoom = static_cast<int>(z + 0.5);
        if (zoom < 25 || zoom > 500) zoom = 100;
        body << "<td>" << select_open(e.host, "zoom", "Zoom");
        bool zoom_listed = false;
        for (int zv : kZooms) if (zv == zoom) zoom_listed = true;
        for (int zv : kZooms) {
            if (!zoom_listed && zv > zoom) { body << option(std::to_string(zoom), std::to_string(zoom) + "%", true); zoom_listed = true; }
            body << option(std::to_string(zv), std::to_string(zv) + "%", zv == zoom);
        }
        if (!zoom_listed) body << option(std::to_string(zoom), std::to_string(zoom) + "%", true);
        body << "</select></td>";
        for (size_t i = 0; i < 6; ++i) {
            std::string v = obj ? e.prefs.get_string(kPermKinds[i]) : std::string();
            if (v != "allow" && v != "block") v = "ask";
            body << "<td>" << select_open(e.host, kPermKinds[i], kPermLabels[i])
                 << option("ask", "Ask", v == "ask") << option("allow", "Allow", v == "allow") << option("block", "Block", v == "block")
                 << "</select></td>";
        }
        const std::string ua = obj ? e.prefs.get_string("user_agent") : std::string();
        body << "<td>";
        if (ua_presets.empty()) {
            body << "<span class=\"muted\" style=\"word-break:break-all\">" << (ua.empty() ? "Default" : d::esc(ua)) << "</span>";
        } else {
            body << select_open(e.host, "user_agent", "User agent");
            bool matched = false;
            if (!has_default_preset) { body << option("default", "Default", ua.empty()); matched = ua.empty(); }
            for (const auto& p : ua_presets) {
                const bool on = !matched && p[2] == ua;
                if (on) matched = true;
                body << option(p[0], p[1], on);
            }
            if (!matched) body << "<option value=\"\" selected disabled>Custom</option>";
            body << "</select>";
        }
        body << "</td>";
        if (any_reader) {
            body << "<td><input type=\"checkbox\" data-host=\"" << d::esc(e.host) << "\" aria-label=\"Reader view for " << d::esc(e.host)
                 << "\" onchange=\"setReader(this)\"" << (obj && e.prefs.get_bool("reader") ? " checked" : "") << "></td>";
        }
        if (any_hidden) {
            const long long n = obj ? static_cast<long long>(e.prefs.get_number("hidden", 0)) : 0;
            body << "<td><span class=\"h-n\">" << (n > 0 ? n : 0) << "</span>";
            if (n > 0) body << " <button type=\"button\" class=\"btn btn-sm\" onclick=\"showHidden(this)\">Show all again</button>";
            body << "</td>";
        }
        body << "<td><button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"resetSite(this)\">Reset</button></td></tr>";
    }
    body << "</tbody></table></div></section>";
    const std::string actions = "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a>";
    const std::string script =
        "function setPref(s){post('site-pref-set:'+JSON.stringify({host:s.dataset.host,kind:s.dataset.kind,value:s.value}));}"
        "function setReader(c){post('site-pref-set:'+JSON.stringify({host:c.dataset.host,kind:'reader',value:c.checked?'1':'0'}));}"
        "function showHidden(b){const r=b.closest('tr');post('site-pref-set:'+JSON.stringify({host:r.dataset.host,kind:'hidden',value:'clear'}));"
        "r.querySelector('.h-n').textContent='0';b.remove();}"
        "function resetSite(b){const r=b.closest('tr');post('site-pref-clear:'+JSON.stringify({host:r.dataset.host}));r.remove();"
        "if(!document.querySelector('#sites tr')){document.getElementById('sites-wrap').hidden=true;document.getElementById('no-sites').hidden=false;}}";
    return d::page("Site settings", "Zoom, permissions and user agent for individual sites", actions, body.str(), script,
                   "Site settings", cfg);
}
inline std::string site_settings_html(const std::string& prefs_json, const UserConfig* cfg = nullptr,
                                      const std::vector<std::array<std::string, 3>>& ua_presets = {}) {
    return site_settings_html(prefs_json, ua_presets, cfg);
}

// ==================== A18: CLEAR BROWSING DATA ====================
// Sends: clear-data:{"items":[...],"range":"hour|day|week|all"}.
// Items: history, cookies (cookies and site data), cache, downloads (the download list), closed_tabs.
inline const std::vector<std::string>& clear_data_items() {
    static const std::vector<std::string> v = {"history", "cookies", "cache", "downloads", "closed_tabs"};
    return v;
}
inline const std::vector<std::string>& clear_data_ranges() {
    static const std::vector<std::string> v = {"hour", "day", "week", "all"};
    return v;
}

// True only for {"items":[known, ...] (at least one, no repeats),"range":known} and nothing else.
inline bool valid_clear_data_payload(const std::string& json) {
    passkeys::Json j;
    if (!passkeys::json_parse(json, j, 8) || !j.is_object()) return false;
    for (const auto& m : j.members) if (m.first != "items" && m.first != "range") return false;
    const passkeys::Json* items = j.find("items");
    const passkeys::Json* range = j.find("range");
    if (!items || !items->is_array() || items->items.empty() || !range || !range->is_string()) return false;
    bool range_ok = false;
    for (const auto& r : clear_data_ranges()) if (r == range->string) range_ok = true;
    if (!range_ok) return false;
    std::set<std::string> seen;
    for (const auto& it : items->items) {
        if (!it.is_string()) return false;
        bool known = false;
        for (const auto& k : clear_data_items()) if (k == it.string) known = true;
        if (!known || !seen.insert(it.string).second) return false;
    }
    return true;
}

inline std::string clear_data_html(const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    static const char* const kLabels[][2] = {{"history", "Browsing history"},
                                             {"cookies", "Cookies and site data"},
                                             {"cache", "Cached images and files"},
                                             {"downloads", "Download list"},
                                             {"closed_tabs", "Recently closed tabs"}};
    static const char* const kRanges[][2] = {{"hour", "Last hour"}, {"day", "Last 24 hours"}, {"week", "Last 7 days"}, {"all", "All time"}};
    std::ostringstream body;
    body << "<section class=\"card\"><h2>What to clear</h2><div class=\"opts\">";
    for (const auto& it : kLabels) {
        body << "<label><input type=\"checkbox\" name=\"item\" value=\"" << it[0] << "\" onchange=\"updateClear()\"> " << it[1] << "</label>";
    }
    body << "</div><h2>Time range</h2><div class=\"opts\">";
    for (const auto& r : kRanges) {
        body << "<label><input type=\"radio\" name=\"range\" value=\"" << r[0] << "\"" << (std::string(r[0]) == "hour" ? " checked" : "")
             << "> " << r[1] << "</label>";
    }
    body << "</div><div class=\"actions\"><button type=\"button\" class=\"btn btn-del\" id=\"clear-btn\" onclick=\"doClear()\" disabled>Clear</button>"
         << "<span class=\"muted\" id=\"clear-status\" role=\"status\" aria-live=\"polite\">Tick at least one item to clear.</span></div></section>";
    const std::string script =
        "function picked(){return Array.prototype.map.call(document.querySelectorAll('input[name=item]:checked'),function(e){return e.value;});}"
        "function updateClear(){document.getElementById('clear-btn').disabled=picked().length===0;}"
        "function doClear(){const items=picked();if(!items.length)return;const r=document.querySelector('input[name=range]:checked');"
        "post('clear-data:'+JSON.stringify({items:items,range:r?r.value:'hour'}));"
        "document.getElementById('clear-status').textContent='Request sent to the browser.';}";
    return d::page("Clear browsing data", "Choose what to remove from this computer", "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a>",
                   body.str(), script, "Clear browsing data", cfg);
}

// ==================== A19: KEYBOARD SHORTCUTS HELP ====================
// rows_json: array of {action (or label), keys}; keys is an array of key combinations or one string.
// "Edit shortcuts" opens the Shortcuts section of Settings (horeyeus://settings/?tab=shortcuts).
inline std::string shortcuts_help_html(const std::string& rows_json, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    passkeys::Json root;
    std::ostringstream rows;
    size_t n = 0;
    if (d::parse(rows_json, root) && root.is_array()) {
        for (const auto& it : root.items) {
            if (!it.is_object()) continue;
            std::string action = it.get_string("action", it.get_string("label"));
            if (action.empty()) continue;
            std::vector<std::string> keys;
            if (const passkeys::Json* k = it.find("keys")) {
                if (k->is_string() && !k->string.empty()) keys.push_back(k->string);
                else if (k->is_array()) for (const auto& c : k->items) if (c.is_string() && !c.string.empty()) keys.push_back(c.string);
            }
            rows << "<tr data-shortcut><td>" << d::esc(action) << "</td><td>";
            if (keys.empty()) rows << "<span class=\"muted\">No shortcut</span>";
            for (size_t i = 0; i < keys.size(); ++i) rows << (i ? " " : "") << "<kbd>" << d::esc(keys[i]) << "</kbd>";
            rows << "</td></tr>";
            ++n;
        }
    }
    std::ostringstream body;
    body << "<section class=\"card\"><div class=\"searchrow\"><input id=\"sc-q\" type=\"search\" placeholder=\"Search shortcuts\" "
            "aria-label=\"Search shortcuts\" oninput=\"filterShortcuts()\">"
            "<span class=\"badge\" id=\"sc-cnt\" style=\"flex:none;white-space:nowrap\">" << n << (n == 1 ? " shortcut" : " shortcuts") << "</span></div>";
    if (n == 0) {
        body << "<div class=\"empty\"><p class=\"empty-title\">No shortcuts to show</p></div>";
    } else {
        body << "<div class=\"tablewrap\"><table class=\"sitegrid\"><thead><tr><th>Action</th><th>Keys</th></tr></thead><tbody>"
             << rows.str() << "</tbody></table></div><div class=\"empty\" id=\"sc-none\" hidden><p class=\"empty-title\">No shortcut matches</p></div>";
    }
    body << "</section>";
    const std::string script =
        "function filterShortcuts(){const q=(document.getElementById('sc-q').value||'').toLowerCase().trim();let n=0;"
        "document.querySelectorAll('[data-shortcut]').forEach(function(r){const ok=!q||r.textContent.toLowerCase().indexOf(q)>=0;r.hidden=!ok;if(ok)n++;});"
        "document.getElementById('sc-cnt').textContent=n+(n===1?' shortcut':' shortcuts');"
        "const none=document.getElementById('sc-none');if(none)none.hidden=n>0;}";
    return d::page("Keyboard shortcuts", "Every action and the keys that run it",
                   "<a class=\"btn btn-primary\" href=\"horeyeus://settings/?tab=shortcuts\">Edit shortcuts</a>", body.str(), script,
                   "Keyboard shortcuts", cfg);
}

// ==================== A26: SAVED SESSIONS ====================
// Sends: session-save:{name}, session-open:{name}, session-delete:{name} (after an in-page confirmation).
inline std::string sessions_html(const std::vector<std::string>& names, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    auto row = [&](const std::string& name) {
        std::ostringstream r;
        r << "<div class=\"row\" data-session data-name=\"" << d::esc(name) << "\"><div><strong class=\"s-name\">" << d::esc(name)
          << "</strong></div><div class=\"actions\">"
          << "<button type=\"button\" class=\"btn btn-sm\" onclick=\"openSession(this)\">Open</button>"
          << "<button type=\"button\" class=\"btn btn-sm btn-del s-del\" onclick=\"askDelete(this)\">Delete</button>"
          << "<span class=\"confirm\"><span>Delete this session?</span>"
          << "<button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"confirmDelete(this)\">Yes, delete</button>"
          << "<button type=\"button\" class=\"btn btn-sm\" onclick=\"cancelDelete(this)\">Cancel</button></span>"
          << "</div></div>";
        return r.str();
    };
    std::ostringstream body;
    body << "<section class=\"card\"><h2>Save current tabs</h2><div class=\"searchrow\">"
            "<input id=\"s-name\" type=\"text\" maxlength=\"80\" placeholder=\"Save current tabs as&hellip;\" aria-label=\"Session name\" "
            "oninput=\"updateSave()\" onkeydown=\"if(event.key==='Enter')saveSession()\">"
            "<button type=\"button\" class=\"btn btn-primary\" id=\"s-save\" onclick=\"saveSession()\" disabled style=\"flex:none\">Save</button></div></section>"
         << "<section class=\"card\"><h2>Saved sessions</h2><div id=\"s-list\">";
    for (const auto& n : names) if (!n.empty()) body << row(n);
    bool any = false;
    for (const auto& n : names) if (!n.empty()) any = true;
    body << "</div><div class=\"empty\" id=\"s-empty\"" << (any ? " hidden" : "")
         << "><p class=\"empty-title\">No saved sessions yet</p><p class=\"muted\">Save your open tabs to bring them back later.</p></div>"
         << "</section><template id=\"s-tpl\">" << row("") << "</template>";
    const std::string script =
        "function updateSave(){document.getElementById('s-save').disabled=!document.getElementById('s-name').value.trim();}"
        "function syncEmpty(){document.getElementById('s-empty').hidden=!!document.querySelector('#s-list [data-session]');}"
        "function saveSession(){const i=document.getElementById('s-name');const name=i.value.trim();if(!name)return;"
        "post('session-save:'+JSON.stringify({name:name}));"
        "let have=false;document.querySelectorAll('#s-list [data-session]').forEach(function(r){if(r.dataset.name===name)have=true;});"
        "if(!have){const n=document.getElementById('s-tpl').content.firstElementChild.cloneNode(true);n.dataset.name=name;"
        "n.querySelector('.s-name').textContent=name;document.getElementById('s-list').appendChild(n);}"
        "i.value='';updateSave();syncEmpty();}"
        "function rowOf(b){return b.closest('[data-session]');}"
        "function openSession(b){post('session-open:'+JSON.stringify({name:rowOf(b).dataset.name}));}"
        "function askDelete(b){const r=rowOf(b);b.hidden=true;r.querySelector('.confirm').classList.add('show');}"
        "function cancelDelete(b){const r=rowOf(b);r.querySelector('.confirm').classList.remove('show');r.querySelector('.s-del').hidden=false;}"
        "function confirmDelete(b){const r=rowOf(b);post('session-delete:'+JSON.stringify({name:r.dataset.name}));r.remove();syncEmpty();}";
    return d::page("Saved sessions", "Save your open tabs and bring them back later", "<a class=\"btn\" href=\"horeyeus://home/\">Start page</a>",
                   body.str(), script, "Sessions", cfg);
}

// ==================== A37: COOKIE MANAGER ====================
// rows_json: groups as cookies_to_json gives them, [{"site":S,"cookies":[{domain,name,path,expires (unix seconds, 0 or
// missing = session),secure,httpOnly}]}], rendered as given. A flat array of cookies {domain,name,expires,secure,
// http_only|httpOnly,same_site} is accepted too and grouped by domain. Cookie values are never shown.
// Sends cookie-delete:{domain} (whole site: the group's site), cookie-delete:{domain,name} (one cookie: its own domain,
// else the site) and, after an in-page confirmation, clear_cookies (all cookies; the message the privacy page already uses).
inline std::string cookies_html(const std::string& rows_json, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    struct Cookie { std::string name, domain, expires, flags; };
    struct Site { std::string key; std::vector<Cookie> cookies; };
    std::vector<Site> sites;
    passkeys::Json root;
    size_t total = 0;
    auto make_cookie = [&](const passkeys::Json& it) {
        Cookie c;
        c.name = it.get_string("name");
        c.domain = it.get_string("domain");
        const passkeys::Json* ex = it.find("expires");
        if (ex && ex->is_number() && ex->number > 0) c.expires = d::utc_text(static_cast<long long>(ex->number));
        else if (ex && ex->is_string() && !ex->string.empty()) c.expires = ex->string;
        if (c.expires.empty()) c.expires = "Session";
        std::string flags;
        auto add = [&](const std::string& f) { flags += (flags.empty() ? "" : ", ") + f; };
        if (it.get_bool("secure")) add("Secure");
        if (it.get_bool("http_only", it.get_bool("httpOnly"))) add("HttpOnly");
        const std::string ss = it.get_string("same_site", it.get_string("sameSite"));
        if (!ss.empty()) add("SameSite=" + ss);
        c.flags = flags.empty() ? "none" : flags;
        return c;
    };
    if (d::parse(rows_json, root) && root.is_array()) {
        for (const auto& it : root.items) {
            if (!it.is_object()) continue;
            const passkeys::Json* group = it.find("cookies");
            if (group && group->is_array()) {  // already grouped: keep the groups as given
                const std::string site = it.get_string("site");
                if (site.empty()) continue;
                Site s;
                s.key = site;
                for (const auto& c : group->items) {
                    if (!c.is_object()) continue;
                    s.cookies.push_back(make_cookie(c));
                    ++total;
                }
                sites.push_back(std::move(s));
                continue;
            }
            const std::string domain = it.get_string("domain");
            if (domain.empty()) continue;
            auto at = std::find_if(sites.begin(), sites.end(), [&](const Site& s) { return s.key == domain; });
            if (at == sites.end()) { sites.push_back({domain, {}}); at = sites.end() - 1; }
            at->cookies.push_back(make_cookie(it));
            ++total;
        }
    }
    auto lower = [](std::string s) { for (char& ch : s) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a'); return s; };
    std::ostringstream body;
    body << "<section class=\"card\"><div class=\"searchrow\"><input id=\"ck-q\" type=\"search\" placeholder=\"Search sites and cookies\" "
            "aria-label=\"Search cookies\" oninput=\"filterCookies()\"><span class=\"badge\" id=\"ck-cnt\" style=\"flex:none;white-space:nowrap\">"
         << sites.size() << (sites.size() == 1 ? " site" : " sites") << " &middot; " << total << (total == 1 ? " cookie" : " cookies") << "</span></div>";
    if (sites.empty()) {
        body << "<div class=\"empty\" id=\"ck-empty\"><p class=\"empty-title\">No cookies stored</p></div>";
    } else {
        body << "<div id=\"ck-list\">";
        for (const auto& s : sites) {
            std::string q = lower(s.key);
            for (const auto& c : s.cookies) q += " " + lower(c.name);
            body << "<details class=\"ck\" data-site data-domain=\"" << d::esc(s.key) << "\" data-q=\"" << d::esc(q) << "\">"
                 << "<summary><span><strong style=\"word-break:break-all\">" << d::esc(s.key) << "</strong> <span class=\"muted ck-n\">"
                 << s.cookies.size() << (s.cookies.size() == 1 ? " cookie" : " cookies") << "</span></span>"
                 << "<button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"event.preventDefault();delSite(this)\">Delete</button></summary>"
                 << "<div class=\"ck-list\">";
            for (const auto& c : s.cookies) {
                body << "<div class=\"row\" data-cookie data-name=\"" << d::esc(c.name) << "\" data-domain=\"" << d::esc(c.domain.empty() ? s.key : c.domain)
                     << "\"><div><strong>" << d::esc(c.name.empty() ? "(no name)" : c.name)
                     << "</strong><div class=\"muted\">Expires: " << d::esc(c.expires) << " &middot; Flags: " << d::esc(c.flags) << "</div></div>"
                     << "<div class=\"actions\"><button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"delCookie(this)\">Delete</button></div></div>";
            }
            body << "</div></details>";
        }
        body << "</div><div class=\"empty\" id=\"ck-empty\" hidden><p class=\"empty-title\">No cookies stored</p></div>";
    }
    body << "</section>";
    std::string actions =
        "<span id=\"all-ask\"><button type=\"button\" class=\"btn btn-del\" onclick=\"askAll(true)\">Delete all</button></span>"
        "<span class=\"confirm\" id=\"all-confirm\"><span>Delete all cookies?</span>"
        "<button type=\"button\" class=\"btn btn-del\" onclick=\"confirmAll()\">Yes, delete all</button>"
        "<button type=\"button\" class=\"btn\" onclick=\"askAll(false)\">Cancel</button></span>";
    const std::string script =
        "function counts(){const s=document.querySelectorAll('#ck-list [data-site]');let c=0;"
        "s.forEach(function(e){const n=e.querySelectorAll('[data-cookie]').length;c+=n;e.querySelector('.ck-n').textContent=n+(n===1?' cookie':' cookies');});"
        "document.getElementById('ck-cnt').textContent=s.length+(s.length===1?' site':' sites')+' \\u00b7 '+c+(c===1?' cookie':' cookies');"
        "document.getElementById('ck-empty').hidden=s.length>0;}"
        "function filterCookies(){const q=(document.getElementById('ck-q').value||'').toLowerCase().trim();"
        "document.querySelectorAll('#ck-list [data-site]').forEach(function(e){e.hidden=!!q&&e.dataset.q.indexOf(q)<0;});}"
        "function delSite(b){const s=b.closest('[data-site]');post('cookie-delete:'+JSON.stringify({domain:s.dataset.domain}));s.remove();counts();}"
        "function delCookie(b){const r=b.closest('[data-cookie]');const s=r.closest('[data-site]');"
        "post('cookie-delete:'+JSON.stringify({domain:r.dataset.domain||s.dataset.domain,name:r.dataset.name}));r.remove();"
        "if(!s.querySelector('[data-cookie]'))s.remove();counts();}"
        "function askAll(on){document.getElementById('all-confirm').classList.toggle('show',on);document.getElementById('all-ask').hidden=on;}"
        "function confirmAll(){post('clear_cookies');document.querySelectorAll('#ck-list [data-site]').forEach(function(e){e.remove();});askAll(false);counts();}";
    return d::page("Cookies", "Sites that stored cookies in this browser", actions, body.str(), script, "Cookies", cfg);
}

// ==================== A61: PRIVACY REPORT ====================
// json: {"blocked_total":N,"top_blocked":[["domain",count],...],"cookie_sites":N,"cookies_total":N}. A top_blocked entry may
// also be {"domain":..,"count":..}. Plain numbers and a two-column table, no charts. Links: horeyeus://site-settings,
// horeyeus://cookies and horeyeus://clear-data (nothing is posted).
inline std::string privacy_report_html(const std::string& json, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    passkeys::Json root;
    const bool ok = d::parse(json, root) && root.is_object();
    auto num = [&](const char* key) {
        const long long n = ok ? static_cast<long long>(root.get_number(key, 0)) : 0;
        return n < 0 ? 0LL : n;
    };
    std::vector<std::pair<std::string, long long>> top;
    if (ok) {
        if (const passkeys::Json* t = root.find("top_blocked"); t && t->is_array()) {
            for (const auto& it : t->items) {
                std::string dom;
                long long n = 0;
                if (it.is_array() && it.items.size() >= 2 && it.items[0].is_string() && it.items[1].is_number()) {
                    dom = it.items[0].string;
                    n = static_cast<long long>(it.items[1].number);
                } else if (it.is_object()) {
                    dom = it.get_string("domain");
                    n = static_cast<long long>(it.get_number("count"));
                }
                if (!dom.empty()) top.emplace_back(dom, n < 0 ? 0 : n);
            }
        }
    }
    const long long blocked = num("blocked_total");
    const long long cookie_sites = num("cookie_sites");
    const long long cookies_total = num("cookies_total");
    std::ostringstream body;
    body << "<section class=\"card\"><h2>Trackers blocked this session</h2>";
    if (blocked == 0 && top.empty()) {
        body << "<div class=\"empty\"><p class=\"empty-title\">Nothing has been blocked yet this session.</p></div>";
    } else {
        body << "<p><strong style=\"font-size:24px\">" << blocked << "</strong> <span class=\"muted\">blocked</span></p>";
        if (!top.empty()) {
            body << "<div class=\"tablewrap\"><table class=\"sitegrid\"><thead><tr><th>Domain</th><th>Blocked</th></tr></thead><tbody>";
            for (const auto& t : top) body << "<tr><td style=\"word-break:break-all\">" << d::esc(t.first) << "</td><td>" << t.second << "</td></tr>";
            body << "</tbody></table></div>";
        }
    }
    body << "</section><section class=\"card\"><h2>Cookies</h2><p>" << cookies_total << (cookies_total == 1 ? " cookie" : " cookies")
         << " from " << cookie_sites << (cookie_sites == 1 ? " site" : " sites") << "</p></section>"
         << "<section class=\"card\"><div class=\"actions\">"
         << "<a class=\"btn\" href=\"horeyeus://site-settings\">Site settings</a>"
         << "<a class=\"btn\" href=\"horeyeus://cookies\">Cookies</a>"
         << "<a class=\"btn btn-del\" href=\"horeyeus://clear-data\">Clear browsing data</a></div></section>";
    return d::page("Privacy report", "What Prowseir kept out and what it stored", "", body.str(), "", "Privacy report", cfg);
}

// ==================== A52: QR CODE (SVG) ====================
// Byte mode, error correction level M, versions 1-10 (up to 213 bytes of text), Reed-Solomon over GF(256) with
// polynomial 0x11D, all eight masks scored with the four standard penalty rules, format and version information.
namespace qr_detail {

struct VersionInfo { int total_cw, ec_per_block, g1_blocks, g1_data, g2_blocks, g2_data; };

// Level M block structure for versions 1..10 (ISO/IEC 18004 table 9).
inline const VersionInfo& version_info(int v) {
    static const VersionInfo t[10] = {
        {26, 10, 1, 16, 0, 0},  {44, 16, 1, 28, 0, 0},  {70, 26, 1, 44, 0, 0},  {100, 18, 2, 32, 0, 0},
        {134, 24, 2, 43, 0, 0}, {172, 16, 4, 27, 0, 0}, {196, 18, 4, 31, 0, 0}, {242, 22, 2, 38, 2, 39},
        {292, 22, 3, 36, 2, 37}, {346, 26, 4, 43, 1, 44}};
    return t[v - 1];
}
inline int data_codewords(int v) {
    const VersionInfo& i = version_info(v);
    return i.g1_blocks * i.g1_data + i.g2_blocks * i.g2_data;
}
// Bytes of text that fit: 4 bits mode, 8 (versions 1-9) or 16 (version 10) bits of length, then 8 bits per byte.
inline int byte_capacity(int v) { return (data_codewords(v) * 8 - 4 - (v < 10 ? 8 : 16)) / 8; }

struct Gf {
    unsigned char exp[512];
    unsigned char log[256];
    Gf() {
        int x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[i] = static_cast<unsigned char>(x);
            log[x] = static_cast<unsigned char>(i);
            x <<= 1;
            if (x & 0x100) x ^= 0x11D;
        }
        for (int i = 255; i < 512; ++i) exp[i] = exp[i - 255];
        log[0] = 0;
    }
    int mul(int a, int b) const { return (a == 0 || b == 0) ? 0 : exp[log[a] + log[b]]; }
};
inline const Gf& gf() { static const Gf g; return g; }

// Reed-Solomon: the `ec` check bytes of `data` (generator polynomial prod (x - 2^i), i = 0..ec-1).
inline std::vector<unsigned char> rs_remainder(const std::vector<unsigned char>& data, int ec) {
    const Gf& g = gf();
    std::vector<unsigned char> gen(static_cast<size_t>(ec), 0);
    gen[static_cast<size_t>(ec) - 1] = 1;
    int root = 1;
    for (int i = 0; i < ec; ++i) {
        for (int j = 0; j < ec; ++j) {
            gen[static_cast<size_t>(j)] = static_cast<unsigned char>(g.mul(gen[static_cast<size_t>(j)], root));
            if (j + 1 < ec) gen[static_cast<size_t>(j)] ^= gen[static_cast<size_t>(j) + 1];
        }
        root = g.mul(root, 2);
    }
    std::vector<unsigned char> rem(static_cast<size_t>(ec), 0);
    for (unsigned char b : data) {
        const int factor = b ^ rem[0];
        rem.erase(rem.begin());
        rem.push_back(0);
        for (int j = 0; j < ec; ++j) rem[static_cast<size_t>(j)] ^= static_cast<unsigned char>(g.mul(gen[static_cast<size_t>(j)], factor));
    }
    return rem;
}

// 15 format bits for level M and mask 0..7 (BCH(15,5), generator 0x537, XOR mask 0x5412). Level M is 00.
inline unsigned format_bits(int mask) {
    const unsigned data = static_cast<unsigned>(mask);  // (00 << 3) | mask
    unsigned rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    return ((data << 10) | rem) ^ 0x5412;
}
// 18 version bits (BCH(18,6), generator 0x1F25), versions 7 and up.
inline unsigned version_bits(int v) {
    unsigned rem = static_cast<unsigned>(v);
    for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    return (static_cast<unsigned>(v) << 12) | rem;
}

// Smallest version (1-10) that holds `bytes` bytes at level M, or 0 when it does not fit.
inline int version_for_length(size_t bytes) {
    for (int v = 1; v <= 10; ++v) if (bytes <= static_cast<size_t>(byte_capacity(v))) return v;
    return 0;
}

using Grid = std::vector<std::vector<unsigned char>>;

struct Builder {
    int ver, size;
    Grid dark, fn;  // fn marks function modules (never masked, never carry data)
    explicit Builder(int v) : ver(v), size(17 + 4 * v), dark(size_t(17 + 4 * v), std::vector<unsigned char>(size_t(17 + 4 * v), 0)),
                              fn(size_t(17 + 4 * v), std::vector<unsigned char>(size_t(17 + 4 * v), 0)) {}
    void set_fn(int x, int y, bool d) {
        dark[size_t(y)][size_t(x)] = d ? 1 : 0;
        fn[size_t(y)][size_t(x)] = 1;
    }
    void finder(int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int x = cx + dx, y = cy + dy;
                if (x < 0 || y < 0 || x >= size || y >= size) continue;
                const int dist = std::max(std::abs(dx), std::abs(dy));
                set_fn(x, y, dist != 2 && dist != 4);
            }
    }
    void alignment(int cx, int cy) {
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) set_fn(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
    }
    std::vector<int> align_centers() const {
        static const int t[10][3] = {{0, 0, 0}, {6, 18, 0}, {6, 22, 0}, {6, 26, 0}, {6, 30, 0}, {6, 34, 0}, {6, 22, 38}, {6, 24, 42}, {6, 26, 46}, {6, 28, 50}};
        std::vector<int> c;
        for (int i = 0; i < 3; ++i) if (t[ver - 1][i]) c.push_back(t[ver - 1][i]);
        return c;
    }
    void draw_function_patterns() {
        for (int i = 0; i < size; ++i) { set_fn(6, i, i % 2 == 0); set_fn(i, 6, i % 2 == 0); }
        finder(3, 3); finder(size - 4, 3); finder(3, size - 4);
        const std::vector<int> c = align_centers();
        for (size_t a = 0; a < c.size(); ++a)
            for (size_t b = 0; b < c.size(); ++b) {
                if ((a == 0 && b == 0) || (a == 0 && b + 1 == c.size()) || (a + 1 == c.size() && b == 0)) continue;  // finder corners
                alignment(c[a], c[b]);
            }
        draw_format(0);  // reserve the format areas; real bits are written per mask
        if (ver >= 7) {
            const unsigned bits = version_bits(ver);
            for (int i = 0; i < 18; ++i) {
                const bool d = ((bits >> i) & 1) != 0;
                const int a = size - 11 + i % 3, b = i / 3;
                set_fn(a, b, d);
                set_fn(b, a, d);
            }
        }
    }
    void draw_format(int mask) {
        const unsigned bits = format_bits(mask);
        auto bit = [&](int i) { return ((bits >> i) & 1) != 0; };
        for (int i = 0; i <= 5; ++i) set_fn(8, i, bit(i));
        set_fn(8, 7, bit(6));
        set_fn(8, 8, bit(7));
        set_fn(7, 8, bit(8));
        for (int i = 9; i < 15; ++i) set_fn(14 - i, 8, bit(i));
        for (int i = 0; i < 8; ++i) set_fn(size - 1 - i, 8, bit(i));
        for (int i = 8; i < 15; ++i) set_fn(8, size - 15 + i, bit(i));
        set_fn(8, size - 8, true);  // the always-dark module
    }
    void place_data(const std::vector<unsigned char>& cw) {
        size_t i = 0;
        for (int right = size - 1; right >= 1; right -= 2) {
            if (right == 6) right = 5;
            for (int vert = 0; vert < size; ++vert)
                for (int j = 0; j < 2; ++j) {
                    const int x = right - j;
                    const bool upward = ((right + 1) & 2) == 0;
                    const int y = upward ? size - 1 - vert : vert;
                    if (!fn[size_t(y)][size_t(x)] && i < cw.size() * 8) {
                        dark[size_t(y)][size_t(x)] = static_cast<unsigned char>((cw[i >> 3] >> (7 - (i & 7))) & 1);
                        ++i;
                    }
                }
        }
    }
    static bool mask_hit(int mask, int x, int y) {
        switch (mask) {
            case 0: return (x + y) % 2 == 0;
            case 1: return y % 2 == 0;
            case 2: return x % 3 == 0;
            case 3: return (x + y) % 3 == 0;
            case 4: return (x / 3 + y / 2) % 2 == 0;
            case 5: return x * y % 2 + x * y % 3 == 0;
            case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
            default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
        }
    }
    void apply_mask(int mask) {
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (!fn[size_t(y)][size_t(x)] && mask_hit(mask, x, y)) dark[size_t(y)][size_t(x)] ^= 1;
    }
    // The four penalty rules of ISO/IEC 18004 section 7.8.3.
    int penalty() const {
        int total = 0;
        auto at = [&](int x, int y) { return dark[size_t(y)][size_t(x)] != 0; };
        for (int pass = 0; pass < 2; ++pass) {  // rows, then columns: N1 (runs of 5 or more) and N3 (finder-like 1:1:3:1:1)
            for (int a = 0; a < size; ++a) {
                // Run lengths along the line, alternating light, dark, light ... (r[0] = -1 when the line starts dark).
                std::vector<int> r(static_cast<size_t>(size) + 2, 0);
                auto px = [&](int b) { return pass == 0 ? at(b, a) : at(a, b); };
                int head = 0;
                if (px(0)) { r[0] = -1; head = 1; }
                r[static_cast<size_t>(head)] = 1;
                for (int b = 1; b < size; ++b) {
                    if (px(b) != px(b - 1)) r[static_cast<size_t>(++head)] = 1;
                    else ++r[static_cast<size_t>(head)];
                }
                const int length = head + 1;
                for (int k = 0; k < length; ++k) {
                    const int len = r[static_cast<size_t>(k)];
                    if (len >= 5) total += 3 + (len - 5);
                    if ((k & 1) && k >= 3 && k < length - 2 && len % 3 == 0) {  // a dark run that could be the "3" of 1:1:3:1:1
                        const int unit = len / 3;
                        if (r[size_t(k - 2)] == unit && r[size_t(k - 1)] == unit && r[size_t(k + 1)] == unit && r[size_t(k + 2)] == unit) {
                            const bool light_before = k == 3 || r[size_t(k - 3)] >= 4 * unit;  // line start counts as light
                            const bool light_after = k + 4 >= length || r[size_t(k + 3)] >= 4 * unit;
                            if (light_before || light_after) total += 40;
                        }
                    }
                }
            }
        }
        for (int y = 0; y + 1 < size; ++y)  // N2: 2x2 blocks of one colour
            for (int x = 0; x + 1 < size; ++x) {
                const bool c = at(x, y);
                if (at(x + 1, y) == c && at(x, y + 1) == c && at(x + 1, y + 1) == c) total += 3;
            }
        long long darks = 0;  // N4: balance of dark and light
        for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) if (at(x, y)) ++darks;
        const long long n = static_cast<long long>(size) * size;
        const long long dev = std::llabs(darks * 100 - 50 * n);
        total += static_cast<int>(dev / (5 * n)) * 10;
        return total;
    }
};

inline std::vector<unsigned char> codewords_for(const std::string& text, int v) {
    // bit stream: mode 0100, length, bytes, terminator, byte padding, 0xEC/0x11 filler
    std::vector<unsigned char> bits;
    auto put = [&](unsigned value, int count) { for (int i = count - 1; i >= 0; --i) bits.push_back(static_cast<unsigned char>((value >> i) & 1)); };
    put(4, 4);
    put(static_cast<unsigned>(text.size()), v < 10 ? 8 : 16);
    for (unsigned char c : text) put(c, 8);
    const size_t cap_bits = static_cast<size_t>(data_codewords(v)) * 8;
    for (int i = 0; i < 4 && bits.size() < cap_bits; ++i) bits.push_back(0);
    while (bits.size() % 8) bits.push_back(0);
    std::vector<unsigned char> data;
    for (size_t i = 0; i < bits.size(); i += 8) {
        unsigned b = 0;
        for (size_t k = 0; k < 8; ++k) b = (b << 1) | bits[i + k];
        data.push_back(static_cast<unsigned char>(b));
    }
    for (unsigned char pad = 0xEC; data.size() < static_cast<size_t>(data_codewords(v)); pad = pad == 0xEC ? 0x11 : 0xEC) data.push_back(pad);

    // split into blocks, add Reed-Solomon bytes, interleave
    const VersionInfo& vi = version_info(v);
    std::vector<std::vector<unsigned char>> blocks, ecs;
    size_t at = 0;
    for (int b = 0; b < vi.g1_blocks + vi.g2_blocks; ++b) {
        const size_t len = static_cast<size_t>(b < vi.g1_blocks ? vi.g1_data : vi.g2_data);
        blocks.emplace_back(data.begin() + static_cast<long>(at), data.begin() + static_cast<long>(at + len));
        at += len;
        ecs.push_back(rs_remainder(blocks.back(), vi.ec_per_block));
    }
    std::vector<unsigned char> out;
    const size_t longest = static_cast<size_t>(std::max(vi.g1_data, vi.g2_data));
    for (size_t i = 0; i < longest; ++i)
        for (const auto& b : blocks) if (i < b.size()) out.push_back(b[i]);
    for (int i = 0; i < vi.ec_per_block; ++i)
        for (const auto& e : ecs) out.push_back(e[static_cast<size_t>(i)]);
    return out;
}

}  // namespace qr_detail

// The QR module matrix (true = dark) for `text`, chosen version smallest that fits; empty when text is longer than 213
// bytes. `mask_out`/`version_out` (optional) report the chosen mask and version; `force_mask` 0-7 skips the penalty
// scoring and uses that mask (for tests).
inline std::vector<std::vector<bool>> qr_matrix(const std::string& text, int* version_out = nullptr, int* mask_out = nullptr,
                                                int force_mask = -1) {
    namespace q = qr_detail;
    if (text.empty()) return {};
    const int v = q::version_for_length(text.size());
    if (v == 0) return {};
    q::Builder base(v);
    base.draw_function_patterns();
    base.place_data(q::codewords_for(text, v));
    int best = -1, best_score = 0;
    for (int m = 0; m < 8; ++m) {
        if (force_mask >= 0 && m != force_mask) continue;
        q::Builder t = base;
        t.apply_mask(m);
        t.draw_format(m);
        const int score = t.penalty();
        if (best < 0 || score < best_score) { best = m; best_score = score; }
    }
    base.apply_mask(best);
    base.draw_format(best);
    if (version_out) *version_out = v;
    if (mask_out) *mask_out = best;
    std::vector<std::vector<bool>> out(static_cast<size_t>(base.size), std::vector<bool>(static_cast<size_t>(base.size)));
    for (int y = 0; y < base.size; ++y)
        for (int x = 0; x < base.size; ++x) out[size_t(y)][size_t(x)] = base.dark[size_t(y)][size_t(x)] != 0;
    return out;
}

// Inline SVG of the QR code (black on white, four-module quiet zone), "" when the text is too long (over 213 bytes).
inline std::string qr_svg(const std::string& text) {
    const auto m = qr_matrix(text);
    if (m.empty()) return "";
    const int n = static_cast<int>(m.size());
    const int total = n + 8;
    std::ostringstream s;
    s << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " << total << " " << total
      << "\" width=\"" << total * 4 << "\" height=\"" << total * 4 << "\" shape-rendering=\"crispEdges\" role=\"img\" aria-label=\"QR code\">"
      << "<rect width=\"" << total << "\" height=\"" << total << "\" fill=\"#fff\"/><path fill=\"#000\" d=\"";
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n;) {
            if (!m[size_t(y)][size_t(x)]) { ++x; continue; }
            int e = x;
            while (e < n && m[size_t(y)][size_t(e)]) ++e;
            s << "M" << x + 4 << " " << y + 4 << "h" << e - x << "v1h-" << e - x << "z";
            x = e;
        }
    }
    s << "\"/></svg>";
    return s.str();
}

} // namespace horeyeus
