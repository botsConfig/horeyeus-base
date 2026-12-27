#pragma once
// Built-in tool pages: view-source, recently closed tabs, page info, site settings, clear browsing data,
// shortcuts help, saved sessions and cookie manager (plus a QR code). Pure functions that return a complete
// HTML page; the browser decides which perow:// address shows which page and handles the messages the pages post.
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
#include "clear_data_form.hpp"
#include "page_facts.hpp"
#include "passkeys.hpp"
#include "platform.hpp"
#include "session_edit.hpp"
#include "shortcut_groups.hpp"
#include "site_settings_cards.hpp"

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
           ".ck{border-bottom:1px solid var(--border)}.ck:last-child{border-bottom:0}.ck>.row{border-bottom:0}"
           ".ck .row-title,.ck .row-desc{overflow-wrap:anywhere}"
           ".ck-list{padding:0 0 var(--s3) var(--s4)}.ck-list .row{padding:var(--s2) 0}"
           ".ck-tech>summary{cursor:pointer;color:var(--muted);font-size:13px;padding:var(--s2) 0}"
           ".ck-msg{margin:0 0 var(--s2);font-weight:500;overflow-wrap:anywhere}.ck-end{margin-top:var(--s4)}"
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
        << "<footer><span>PEROW &middot; " << esc(footer_label) << "</span><span>by roman a. s. arco</span></footer>"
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
    const std::string actions = "<a class=\"btn\" href=\"perow://home/\">Start page</a>"
                                "<a class=\"btn\" href=\"perow://history/\">History</a>";
    const std::string script =
        "function reopenClosed(b){post('reopen-closed:'+JSON.stringify({index:Number(b.dataset.index)}));"
        "b.disabled=true;b.textContent='Reopened';}";
    return d::page("Recently closed tabs", "Tabs you closed recently", actions, body.str(), script,
                   "Recently closed", cfg);
}

// ==================== A16: PAGE INFO ====================
struct PageInfoData {
    std::string url, host;  // the described address, and its site ("" when it is not a website)
    page_facts::PageKind kind = page_facts::PageKind::Other;
    page_facts::Certificate certificate;
    int cookie_count = 0;
    int tracker_count = 0;
    std::string perms_json;  // object {"camera":"allow",...}; a missing or unknown value reads as "Ask"
    int zoom = 0;            // percent; 0 = no zoom of its own
    bool reader = false;
    std::vector<std::string> refused;  // kinds refused for all sites
    bool is_private = false, is_tor = false;  // an isolated or Tor tab
};

namespace tools_pages_detail {

// The card "What this site may do", with the controls of the Site settings page. A choice is posted at once and the
// page is not drawn again, so nothing is marked "Changed".
inline std::string page_info_choices(const PageInfoData& info, int default_zoom) {
    namespace sc = site_cards;
    std::ostringstream out;
    out << "<section class=\"card\" id=\"choices\"><h2>What this site may do</h2>";
    if (info.is_private || info.is_tor) {
        out << "<p class=\"muted\">" << (info.is_tor ? "This tab uses Tor." : "This tab is isolated.")
            << " Choices for single sites are not used here.</p></section>";
        return out.str();
    }
    passkeys::Json stored;
    if (!parse(info.perms_json, stored)) stored = passkeys::Json();
    const sc::SiteView v = sc::site_view(info.host, stored);  // an unknown value is "ask", never "allow"
    out << sc::style_html() << "<p class=\"muted\">For all pages of " << esc(info.host)
        << ". Camera, microphone, location and notifications count the next time the site asks.</p><div class=\"pi-g\">";

    static const char* const kLabels[sc::kPerms] = {"Camera",        "Microphone",     "Location",
                                                    "Notifications", "Pop-up windows", "Sound and video start by themselves"};
    for (size_t i = 0; i < sc::kPerms; ++i) {
        const std::string kind = sc::perm_kind(i);
        const std::string& now = v.perms[i];
        out << "<div>" << sc::detail::field("label", kLabels[i], false) << sc::detail::select_open(info.host, kind, kLabels[i], false);
        if (kind == "autoplay") {  // playing is the normal behaviour: there is nothing to ask
            out << sc::detail::option("allow", "Allow", now != "block") << sc::detail::option("block", "Block", now == "block");
        } else {
            out << sc::detail::option("ask", kind == "popups" ? "As in Settings" : "Ask", now == "ask")
                << sc::detail::option("allow", "Allow", now == "allow") << sc::detail::option("block", "Block", now == "block");
        }
        out << "</select></label>";
        if (std::find(info.refused.begin(), info.refused.end(), kind) != info.refused.end()) {
            out << "<p class=\"muted\" style=\"margin:0 0 8px\"><span data-refused=\"" << kind << "\">"
                << (now == "allow" ? "Refused for all sites, but allowed here." : "Refused for all sites.")
                << "</span> <a href=\"perow://settings/?tab=privacy#site-asks\" aria-label=\"Open the setting for all sites: "
                << kind << "\">Open the setting</a></p>";
        }
        out << "</div>";
    }

    sc::SiteView zoom;
    zoom.host = info.host;
    zoom.zoom = zoom.default_zoom = info.zoom ? info.zoom : default_zoom;
    out << "<div>" << sc::detail::zoom_control(zoom) << "</div>";

    out << "<div>" << sc::detail::field("label", "Always open in reader mode", false)
        << "<span class=\"switch\"><input type=\"checkbox\" role=\"switch\" data-host=\"" << esc(info.host) << "\""
        << sc::detail::aria("Always open in reader mode", info.host, false) << " onchange=\"setReader(this)\""
        << (info.reader ? " checked" : "") << "><span class=\"track\"></span></span></label></div>";

    out << "</div><p class=\"muted\" id=\"pi-say\" role=\"status\" aria-live=\"polite\" style=\"min-height:20px;margin:8px 0 0\">"
           "</p></section>";
    return out.str();
}

// The card "Cookies and trackers".
inline std::string page_info_data(const PageInfoData& info) {
    const std::string host = esc(info.host);
    std::ostringstream out;
    out << "<section class=\"card\" id=\"data\"><h2>Cookies and trackers</h2><div class=\"row\">";
    if (!page_facts::is_website(info.kind) || info.host.empty()) {
        out << "<div><strong>This page has no cookies of its own.</strong></div>";
    } else if (info.is_private || info.is_tor) {
        out << "<div><strong>" << page_facts::cookies_text(info.cookie_count) << "</strong>"
            << "<p class=\"muted\" style=\"margin:4px 0 0\">They are forgotten when the tab closes.</p></div>";
    } else {
        const std::string question = esc("Delete the cookies and stored data of " + info.host + "? You are signed out there.");
        out << "<div><strong>" << page_facts::cookies_text(info.cookie_count) << "</strong>"
            << "<p class=\"muted\" style=\"margin:4px 0 0\">Deleting the data of this site signs you out there.</p></div>"
            << "<div><button type=\"button\" class=\"btn btn-sm btn-del pi-del\" data-host=\"" << host
            << "\" onclick=\"askDelete(this)\">Delete data of this site</button>"
            << "<div class=\"confirm\" role=\"group\" aria-label=\"" << question << "\" onkeydown=\"deleteKey(event,this)\"><span>"
            << question << "</span><button type=\"button\" class=\"btn btn-sm btn-del\" data-host=\"" << host
            << "\" onclick=\"clearSiteData(this)\">Delete</button>"
            << "<button type=\"button\" class=\"btn btn-sm\" onclick=\"cancelDelete(this)\">Cancel</button></div></div>";
    }
    out << "</div><div class=\"row\"><div><strong>" << page_facts::trackers_text(info.tracker_count) << "</strong></div>"
        << "<a class=\"btn btn-sm\" href=\"perow://privacy-report/\">Privacy report</a></div></section>";
    return out.str();
}

// "livepost" is the message bridge as the page got it: the built-in pages' post() is later rerouted through a reload,
// which would take away the "Deleting..." state.
inline const char* page_info_script() {
    return R"JS(
var livepost=post;
function saved(kind,host){var t='Saved. It counts the next time the site asks.';
if(kind==='popups'||kind==='zoom')t='Saved. Open tabs of '+host+' follow now.';
else if(kind==='autoplay')t='Saved. It counts when the page is loaded again.';
else if(kind==='reader')t='Saved. It counts the next time a page of '+host+' is opened.';
document.getElementById('pi-say').textContent=t;}
function setPref(s){post('site-pref-set:'+JSON.stringify({host:s.dataset.host,kind:s.dataset.kind,value:s.value}));saved(s.dataset.kind,s.dataset.host);
var n=document.querySelector('[data-refused="'+s.dataset.kind+'"]');
if(n)n.textContent=s.value==='allow'?'Refused for all sites, but allowed here.':'Refused for all sites.';}
function setReader(c){post('site-pref-set:'+JSON.stringify({host:c.dataset.host,kind:'reader',value:c.checked?'1':'0'}));saved('reader',c.dataset.host);}
function askDelete(b){b.hidden=true;var c=b.parentNode.querySelector('.confirm');c.classList.add('show');c.querySelector('button:last-child').focus();}
function cancelDelete(b){var row=b.closest('.row'),a=row.querySelector('.pi-del');row.querySelector('.confirm').classList.remove('show');a.hidden=false;a.focus();}
function deleteKey(e,el){if(e.key!=='Escape')return;e.preventDefault();cancelDelete(el);}
function clearSiteData(b){var row=b.closest('.row'),a=row.querySelector('.pi-del');row.querySelector('.confirm').classList.remove('show');
a.hidden=false;a.disabled=true;a.textContent='Deleting\u2026';
livepost('clear-site-data:'+JSON.stringify({host:b.dataset.host}));
setTimeout(function(){a.disabled=false;a.textContent='Delete data of this site';},3000);}
)JS";
}

}  // namespace tools_pages_detail

// Sends: site-pref-set:{host,kind,value} (kind camera, microphone, location, notifications, popups, autoplay, zoom or
// reader) and clear-site-data:{host}. "Site settings" and "Privacy report" are plain links.
inline std::string page_info_html(const PageInfoData& info, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    namespace pf = page_facts;
    std::ostringstream body;
    body << "<style>.top h1,.top .muted{overflow-wrap:anywhere}#connection p{overflow-wrap:anywhere}"
            ".pi-g{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:0 var(--s5)}"
            "#data .row{flex-wrap:wrap}#data .confirm span{overflow-wrap:anywhere}"
            "@media(max-width:640px){.pi-g{grid-template-columns:minmax(0,1fr)}.kv{grid-template-columns:minmax(0,1fr);gap:4px}}</style>";
    if (info.url.empty()) {
        body << "<section class=\"card\"><div class=\"empty\"><p class=\"empty-title\">There is no page to describe yet.</p>"
                "<p class=\"muted\">Open a website and choose Page info in the menu.</p></div></section>";
        return d::page("Page info", "", "", body.str(), "", "Page info", cfg);
    }
    const std::string address = pf::shown_address(info.url);

    const pf::Connection c = pf::connection_text(info.kind, info.kind == pf::PageKind::BuiltIn ? pf::builtin_name(info.url) : info.host,
                                                 info.certificate);
    body << "<section class=\"card\" id=\"connection\"><h2>Connection</h2>";
    if (!c.pill.empty()) body << "<p style=\"margin:0 0 8px\"><span class=\"" << c.pill_class << "\">" << c.pill << "</span></p>";
    body << "<p style=\"margin:0\">" << d::esc(c.text) << "</p>";
    if (!c.certificate.empty()) body << "<p class=\"muted\" style=\"margin:8px 0 0\">" << d::esc(c.certificate) << "</p>";
    body << "</section>";

    if (pf::is_website(info.kind) && !info.host.empty()) {
        const int default_zoom = cfg ? site_cards::zoom_percent(cfg->default_zoom) : 0;
        body << d::page_info_choices(info, default_zoom ? default_zoom : 100);
    }
    body << d::page_info_data(info);

    body << "<details class=\"card\"><summary>Technical details</summary><dl class=\"kv\"><dt>Address</dt><dd>" << d::esc(address) << "</dd>";
    if (info.kind == pf::PageKind::Https || info.kind == pf::PageKind::HttpsProblem) {
        const std::string until = pf::date_words(info.certificate.valid_until);
        if (!info.certificate.subject.empty()) body << "<dt>Certificate for</dt><dd>" << d::esc(info.certificate.subject) << "</dd>";
        if (!info.certificate.issuer.empty()) body << "<dt>Issued by</dt><dd>" << d::esc(info.certificate.issuer) << "</dd>";
        if (!until.empty()) body << "<dt>Valid until</dt><dd>" << until << "</dd>";
    }
    body << "</dl></details>";

    std::string actions;
    if (!info.host.empty() && !info.is_private && !info.is_tor)
        actions = "<a class=\"btn\" href=\"perow://site-settings/?site=" + d::esc(info.host) + "\">Site settings</a>";
    return d::page(info.host.empty() ? "Page info" : "Page info: " + info.host, pf::cut_text(address, 200), actions, body.str(),
                   d::page_info_script(), "Page info", cfg);
}

// ==================== A17: SITE SETTINGS ====================
// prefs_json: array of {host, zoom (number or null; percent, values of 5 or less are read as a factor), camera, microphone,
// location, notifications, popups, autoplay ("ask" | "allow" | "block"; missing or unknown shows Ask), user_agent (the full
// user-agent string, "" = default), reader (bool), hidden (count of hidden elements)} as SitePrefs::to_json() gives it; an
// object {host: {...}} is accepted too. One card per site (site_settings_cards.hpp); the reader switch and the hidden
// elements line appear when an entry has those keys.
// ua_presets: {id, label, ua} choices for the browser identity. The selected one is the preset whose ua equals the stored
// string; a stored string that matches none shows an extra "Custom" entry that cannot be chosen again; with no preset that
// has an empty ua, a leading "Default" entry with id "default" stands for the empty string. With no presets at all the
// user agent is shown as read-only text.
// Sends: site-pref-set:{host,kind,value} (value is always a string) with kind zoom (percent), camera, microphone, location,
// notifications, popups, autoplay (ask|allow|block), user_agent (the preset id), reader ("1" or "0"), hidden ("clear");
// and site-pref-clear:{host}.
inline std::string site_settings_html(const std::string& prefs_json, const std::vector<std::array<std::string, 3>>& ua_presets,
                                      const UserConfig* cfg = nullptr) {
    const std::vector<site_cards::SiteView> sites = site_cards::read_sites(prefs_json, cfg ? cfg->default_zoom : 1.0);
    const bool search = sites.size() >= site_cards::kSearchFrom;

    std::ostringstream body;
    body << site_cards::style_html();
    body << "<div class=\"empty\" id=\"no-sites\"" << (sites.empty() ? "" : " hidden")
         << "><p class=\"empty-title\">No site has its own settings yet</p>"
            "<p class=\"muted\">Tick Remember for this site when a website asks for something, change the zoom on a page, "
            "or choose Block autoplay on this site in the menu.</p></div>";
    if (!sites.empty()) {
        if (search) {
            body << "<div class=\"searchrow\"><input id=\"site-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search sites\" "
                    "aria-label=\"Search sites\" oninput=\"siteFilter()\"><span class=\"badge\" id=\"site-cnt\" role=\"status\" "
                    "aria-live=\"polite\" style=\"flex:none;white-space:nowrap\">" << sites.size() << " sites</span></div>";
        } else {
            body << "<p class=\"muted\" id=\"site-cnt\">" << sites.size() << (sites.size() == 1 ? " site" : " sites") << "</p>";
        }
        body << "<div id=\"sites\">";
        for (const auto& v : sites) body << site_cards::card_html(v, ua_presets);
        body << "</div>";
        if (search) {
            body << "<div class=\"empty\" id=\"site-nomatch\" hidden><p class=\"empty-title\" id=\"site-nomatch-t\"></p>"
                    "<p class=\"muted\"><a href=\"#\" onclick=\"siteClear();return false\">Clear search</a></p></div>"
                 << slash_focus_script("site-q");
        }
    }
    const std::string actions = "<a class=\"btn\" href=\"perow://settings/\">Settings</a>";
    return tools_pages_detail::page("Site settings", "What you changed for single websites", actions, body.str(),
                                    site_cards::script(), "Site settings", cfg);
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
    namespace f = clear_data_form;
    std::ostringstream body;
    body << "<style>.cd-h{margin-top:24px!important}.cd-row{justify-content:flex-start;gap:12px;cursor:pointer}.cd-row>div{flex:1;min-width:0}"
            ".cd-note{min-height:24px;margin:12px 0 8px;font-weight:500;color:var(--danger)}"
            ".cd-done{display:flex;align-items:center;gap:8px;border-color:var(--ok)}.cd-tick{color:var(--ok);font-weight:600}</style>"
         << "<section class=\"card cd-done\" id=\"clear-done\" role=\"status\" tabindex=\"-1\" hidden>"
         << "<span class=\"cd-tick\" aria-hidden=\"true\">&#10003;</span><span id=\"clear-done-t\"></span></section>"
         << "<form class=\"card\" id=\"clear-form\" onsubmit=\"doClear();return false\"><h2>Time range</h2>"
         << "<div class=\"segmented\" role=\"radiogroup\" aria-label=\"Time range\">";
    std::string button;
    for (const f::Range& r : f::ranges()) {
        const bool on = std::string(r.id) == f::default_range();
        if (on) button = r.button;
        body << "<label><input type=\"radio\" name=\"range\" value=\"" << r.id << "\"" << (on ? " checked" : "")
             << " onchange=\"updateClear()\">" << r.name << "</label>";
    }
    body << "</div><h2 class=\"cd-h\">What to delete</h2>";
    for (const f::Thing& t : f::things()) {
        const bool on = std::find(f::default_items().begin(), f::default_items().end(), t.id) != f::default_items().end();
        body << "<label class=\"row cd-row\"><input type=\"checkbox\" name=\"item\" value=\"" << t.id << "\"" << (on ? " checked" : "")
             << " onchange=\"updateClear()\"><div><span class=\"row-title\">" << t.name << "</span><span class=\"row-desc\">" << t.sentence
             << "</span></div></label>";
    }
    body << "<p class=\"cd-note\" id=\"clear-warn\" role=\"status\" aria-live=\"polite\"></p>"
         << "<button type=\"submit\" class=\"btn btn-del\" id=\"clear-btn\">" << button << "</button></form>"
         << "<p class=\"muted\">Bookmarks, saved passwords and downloaded files are never deleted here.</p>";
    return d::page("Delete browsing data", "Choose what to remove from this computer", "<a class=\"btn\" href=\"perow://settings/\">Settings</a>",
                   body.str(), f::script(), "Delete browsing data", cfg);
}

// ==================== A19: KEYBOARD SHORTCUTS HELP ====================
// rows_json: array of {action (or label), keys}; keys is an array of key combinations or one string.
// "Edit shortcuts" opens the Shortcuts section of Settings (perow://settings/?tab=shortcuts).
inline std::string shortcuts_help_html(const std::string& rows_json, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    namespace sg = shortcut_groups;
    struct Row {
        const keybinds::Action* known;  // nullptr: a name the table of groups cannot place
        size_t pos;
        std::string name;
        std::vector<std::string> keys;
    };
    const auto order = sg::sorted_actions();
    passkeys::Json root;
    std::vector<Row> list;
    if (d::parse(rows_json, root) && root.is_array()) {
        for (const auto& it : root.items) {
            if (!it.is_object()) continue;
            Row row{nullptr, order.size(), it.get_string("action", it.get_string("label")), {}};
            if (row.name.empty()) continue;
            if (const passkeys::Json* k = it.find("keys")) {
                if (k->is_string() && !k->string.empty()) row.keys.push_back(k->string);
                else if (k->is_array()) for (const auto& c : k->items) if (c.is_string() && !c.string.empty()) row.keys.push_back(c.string);
            }
            row.known = sg::action_by_label(row.name);
            if (row.known) row.pos = static_cast<size_t>(std::find(order.begin(), order.end(), row.known) - order.begin());
            list.push_back(std::move(row));
        }
    }
    std::stable_sort(list.begin(), list.end(), [](const Row& a, const Row& b) { return a.pos < b.pos; });
    const size_t n = list.size();
    std::ostringstream body;
    body << "<style>.sc-h{font-size:16px;margin:24px 0 4px}.sc-t{table-layout:fixed}.sc-t td{overflow-wrap:anywhere}"
            "@media print{.searchrow,.actions,.sc-t a{display:none}}</style>"
            "<section class=\"card\"><div class=\"searchrow\"><input id=\"sc-q\" type=\"search\" placeholder=\"Search shortcuts\" "
            "aria-label=\"Search shortcuts\" oninput=\"filterShortcuts()\" onkeydown=\"if(event.key==='Escape'){event.preventDefault();clearShortcuts()}\">"
            "<span class=\"badge\" id=\"sc-cnt\" role=\"status\" style=\"flex:none;white-space:nowrap\">" << n << (n == 1 ? " shortcut" : " shortcuts") << "</span></div>";
    std::string open;
    auto close = [&] {
        if (open.empty()) return;
        body << "</tbody></table>" << (open == "Tabs" ? sg::tab_number_note() : std::string()) << "</section>";
    };
    for (const Row& row : list) {
        const std::string title = row.known ? sg::group_of(row.known->id) : sg::kOther;
        if (title != open) {
            close();
            open = title;
            body << "<section data-sc-group><h2 class=\"sc-h\">" << title << "</h2><table class=\"sitegrid sc-t\">"
                    "<colgroup><col style=\"width:44%\"><col><col style=\"width:96px\"></colgroup>"
                    "<thead class=\"sr-only\"><tr><th>Action</th><th>Keys</th><th></th></tr></thead><tbody>";
        }
        std::string find, keys;
        for (const auto& k : row.keys) {
            find += (find.empty() ? "" : "|") + sg::find_text(k);
            keys += (keys.empty() ? "" : " ") + shortcut_kbd(k);
        }
        body << "<tr data-shortcut><td>" << d::esc(row.name) << "</td><td data-find=\"" << d::esc(find) << "\">"
             << (row.keys.empty() ? std::string("<span class=\"muted\">No shortcut</span>") : keys) << "</td><td>";
        if (row.known)
            body << "<a class=\"btn btn-ghost btn-sm\" href=\"perow://settings/?tab=shortcuts#kb-" << d::esc(row.known->id)
                 << "\" aria-label=\"Change the shortcut of " << d::esc(row.name) << "\">Change</a>";
        body << "</td></tr>";
    }
    close();
    if (n == 0) {
        body << "<div class=\"empty\"><p class=\"empty-title\">No shortcuts to show</p></div>";
    } else {
        body << "<div class=\"empty\" id=\"sc-none\" hidden><p class=\"empty-title\">No shortcut matches</p>"
                "<a href=\"#\" onclick=\"clearShortcuts();return false\">Clear search</a></div>";
    }
    body << "</section>";
    // ?q= fills the search field. It is only ever set as the value of the field, never written into the page.
    const std::string script =
        "function filterShortcuts(){let q=(document.getElementById('sc-q').value||'').toLowerCase().trim();"
        "if(q.length>1)q=q.replace(/\\+/g,' ').replace(/\\s+/g,' ').trim();let n=0,all=0;"
        "document.querySelectorAll('[data-shortcut]').forEach(function(r){all++;const k=r.querySelector('[data-find]');"
        "const ok=!q||r.cells[0].textContent.toLowerCase().indexOf(q)>=0||(!!k&&k.dataset.find.split('|').some(function(x){return x.indexOf(q)>=0;}));"
        "r.hidden=!ok;if(ok)n++;});"
        "document.querySelectorAll('[data-sc-group]').forEach(function(s){s.hidden=!s.querySelector('[data-shortcut]:not([hidden])');});"
        "document.getElementById('sc-cnt').textContent=q?n+' of '+all+' shortcuts':all+(all===1?' shortcut':' shortcuts');"
        "const none=document.getElementById('sc-none');if(none)none.hidden=n>0;}"
        "function clearShortcuts(){const i=document.getElementById('sc-q');i.value='';filterShortcuts();i.focus();}"
        "document.addEventListener('DOMContentLoaded',function(){let q='';"
        "try{q=new URLSearchParams(location.search||window.__pageQuery||'').get('q')||'';}catch(_){}"
        "if(q){document.getElementById('sc-q').value=q;filterShortcuts();}});";
    return d::page("Keyboard shortcuts", "Every action and the keys that run it",
                   "<a class=\"btn btn-primary\" href=\"perow://settings/?tab=shortcuts\">Edit shortcuts</a>", body.str(), script,
                   "Keyboard shortcuts", cfg);
}

// ==================== A26: SAVED SESSIONS ====================
// Sends: session-save:{name}, session-open:{name}, session-delete:{name} (after an in-page confirmation),
// session-rename:{name,to} and session-drop-tab:{name,index,url} (session_edit.hpp). The tabs of each session are read
// from `dir` (empty = <data root>/sessions); ?show=<name> opens the tab list of that session.
inline std::string sessions_html(const std::vector<std::string>& names, const UserConfig* cfg = nullptr,
                                 const std::string& dir = "") {
    namespace d = tools_pages_detail;
    namespace se = session_edit;
    constexpr size_t kRowLimit = 200;
    constexpr long long kClock = 1LL << 40;  // age_text takes two points in time; only their distance matters
    const std::string root =
        dir.empty() ? (std::filesystem::path(UserConfig::data_root_dir()) / "sessions").string() : dir;
    size_t boxes = 0;
    auto row = [&](const std::string& name) {
        const std::vector<SessionTab> tabs = load_named_session(root, name);
        const std::string n = d::esc(name), id = std::to_string(boxes++);
        std::ostringstream r;
        r << "<div class=\"s-one\" data-session data-name=\"" << n << "\" data-ask=\"" << d::esc(se::replace_question(name, tabs.size()))
          << "\"><div class=\"row s-row\"><div><strong class=\"s-name\">" << n << "</strong>";
        if (tabs.empty()) {
            r << "<span class=\"row-desc\">This session cannot be read</span>";
        } else {
            r << "<form class=\"s-edit\" onsubmit=\"return saveName(this)\" onkeydown=\"if(event.key==='Escape'){event.preventDefault();cancelName(this);}\" hidden>"
                 "<input type=\"text\" maxlength=\"80\" aria-label=\"New name for " << n << "\">"
                 "<button type=\"submit\" class=\"btn btn-sm btn-primary\">Save</button>"
                 "<button type=\"button\" class=\"btn btn-sm btn-ghost\" onclick=\"cancelName(this)\">Cancel</button>"
                 "<p role=\"alert\" style=\"flex:0 0 100%;margin:0;font-size:13px;color:var(--danger)\" hidden></p></form>";
            const long long age = se::age_seconds(se::file_of(root, name));
            r << "<span class=\"row-desc\">" << se::count_text(tabs.size());
            if (age >= 0) r << ", saved " << d::age_text(kClock, kClock - age);
            r << "</span>";
            const std::string sites = se::summary(tabs);
            if (!sites.empty()) r << "<span class=\"row-desc\">" << d::esc(sites) << "</span>";
        }
        r << "</div><div class=\"actions\">";
        if (!tabs.empty()) {
            r << "<button type=\"button\" class=\"btn btn-sm\" aria-label=\"Open session " << n << "\" onclick=\"openSession(this)\">Open</button>"
              << "<button type=\"button\" class=\"btn btn-sm btn-ghost s-show\" aria-label=\"Show the tabs of " << n
              << "\" aria-expanded=\"false\" aria-controls=\"s-box-" << id << "\" onclick=\"toggleTabs(this)\">Show tabs</button>"
              << "<button type=\"button\" class=\"btn btn-sm btn-ghost s-ren\" aria-label=\"Rename session " << n << "\" onclick=\"editName(this)\">Rename</button>";
        }
        r << "<button type=\"button\" class=\"btn btn-sm btn-del s-del\" aria-label=\"Delete session " << n << "\" onclick=\"askDelete(this)\">Delete</button>"
          << "<span class=\"confirm\"><span>Delete this session?</span>"
          << "<button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"confirmDelete(this)\">Yes, delete</button>"
          << "<button type=\"button\" class=\"btn btn-sm\" onclick=\"cancelDelete(this)\">Cancel</button></span>"
          << "</div></div>";
        if (!tabs.empty()) {
            r << "<div class=\"s-box\" id=\"s-box-" << id << "\" hidden>";
            for (size_t i = 0; i < tabs.size() && i < kRowLimit; ++i) {
                const std::string address = se::visible_url(tabs[i].url), title = se::visible_title(tabs[i]);
                const std::string shown = d::esc(title.empty() ? address : title);
                r << "<div class=\"row\" data-tab data-i=\"" << i << "\" data-url=\"" << d::esc(address) << "\"><div>";
                if (se::linkable(tabs[i].url))
                    r << "<a class=\"row-title\" target=\"_blank\" rel=\"noopener\" href=\"" << d::esc(address) << "\">" << shown << "</a>";
                else
                    r << "<span class=\"row-title\">" << shown << "</span>";
                if (!title.empty()) {
                    const std::string site = se::site_of(tabs[i].url);
                    r << "<span class=\"row-desc\">" << d::esc(site.empty() ? address : site) << "</span>";
                }
                r << "</div>";
                if (tabs[i].pinned) r << "<span class=\"badge\">Pinned</span>";
                r << "<button type=\"button\" class=\"btn btn-ghost btn-sm\" aria-label=\"Remove from this session: " << shown
                  << "\" onclick=\"removeTab(this)\"" << (tabs.size() == 1 ? " disabled title=\"Delete the session instead\"" : "")
                  << ">Remove</button></div>";
            }
            if (tabs.size() > kRowLimit) r << "<p class=\"muted\">and " << tabs.size() - kRowLimit << " more</p>";
            if (tabs.size() == 1) r << "<p class=\"muted\">Delete the session instead of removing its last tab.</p>";
            r << "<div class=\"s-replace\"><button type=\"button\" class=\"btn btn-sm s-repl\" onclick=\"askReplace(this)\">Replace with my open tabs</button>"
              << "<div class=\"s-ask\" role=\"group\" aria-labelledby=\"s-q-" << id << "\" hidden><span id=\"s-q-" << id << "\" role=\"status\">"
              << d::esc(se::replace_question(name, tabs.size())) << "</span>"
              << "<button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"replaceTabs(this)\">Replace the tabs</button>"
              << "<button type=\"button\" class=\"btn btn-sm\" data-cancel onclick=\"cancelReplace(this)\">Cancel</button></div></div></div>";
        }
        r << "</div>";
        return r.str();
    };
    std::ostringstream body;
    body << "<style>.s-row{border-bottom:0}.s-one{border-bottom:1px solid var(--border)}.s-one:last-child{border-bottom:0}"
            ".s-box{padding:0 0 12px 16px}.s-box .row{padding:8px 0}.s-box a.row-title{color:var(--fg);text-decoration:none}"
            ".s-box a.row-title:hover{color:var(--accent)}.s-box .row-title,.s-box .row-desc{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}"
            ".s-ask{display:flex;flex-wrap:wrap;align-items:center;gap:8px;padding:8px 0}.s-ask[hidden],.s-edit[hidden]{display:none}"
            ".s-edit{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.s-edit input{flex:1 1 200px;width:auto}"
            "@media(max-width:640px){.s-row{flex-wrap:wrap}}</style>"
         << "<section class=\"card\"><h2>Save current tabs</h2><div class=\"searchrow\">"
            "<input id=\"s-name\" type=\"text\" maxlength=\"80\" placeholder=\"Save current tabs as&hellip;\" aria-label=\"Session name\" "
            "oninput=\"updateSave()\" onkeydown=\"if(event.key==='Enter'){event.preventDefault();saveSession();}\">"
            "<button type=\"button\" class=\"btn btn-primary\" id=\"s-save\" onclick=\"saveSession()\" disabled style=\"flex:none\">Save</button></div>"
            "<div class=\"s-ask\" id=\"s-over\" role=\"group\" aria-labelledby=\"s-over-q\" hidden><span id=\"s-over-q\" role=\"status\"></span>"
            "<button type=\"button\" class=\"btn btn-sm btn-del\" onclick=\"overwriteSession()\">Replace the tabs</button>"
            "<button type=\"button\" class=\"btn btn-sm\" id=\"s-over-no\" onclick=\"cancelOverwrite()\">Cancel</button></div>"
            "<p class=\"muted\" style=\"margin:0\">Isolated, Tor and Driftline tabs are never saved.</p></section>"
         << "<section class=\"card\"><h2>Saved sessions</h2><div id=\"s-list\">";
    bool any = false;
    for (const auto& n : names) {
        if (n.empty()) continue;
        body << row(n);
        any = true;
    }
    body << "</div><div class=\"empty\" id=\"s-empty\"" << (any ? " hidden" : "")
         << "><p class=\"empty-title\">No saved sessions yet</p><p class=\"muted\">Save your open tabs to bring them back later.</p></div>"
         << "</section>";
    // cleanName follows sanitize_session_name, so that the page knows which name the browser will use.
    const std::string script = R"JS(
function rows(){return Array.from(document.querySelectorAll('#s-list [data-session]'));}
function findRow(name){return rows().find(function(r){return r.dataset.name===name;});}
function rowOf(b){return b.closest('[data-session]');}
function cleanName(s){let t='';for(const ch of s){const c=ch.codePointAt(0);
if(c<32||(c>=127&&c<160)||(c>=0x2028&&c<=0x202e)||(c>=0xd800&&c<=0xdfff)||'/\\:*?"<>|'.indexOf(ch)>=0)continue;t+=ch;}
t=t.replace(/^[ \t\n\r\f\v.]+/,'');let o='',n=0;
for(const ch of t){const c=ch.codePointAt(0);n+=c<128?1:c<2048?2:c<65536?3:4;if(n>60)break;o+=ch;}
return o.replace(/^[ \t\n\r\f\v]+|[ \t\n\r\f\v.]+$/g,'');}
// The page is loaded again after a change; its address says which list to open then.
function setShow(name){try{history.replaceState(null,'','?show='+encodeURIComponent(name).replace(/'/g,'%27'));}catch(_){}}
function updateSave(){document.getElementById('s-save').disabled=!document.getElementById('s-name').value.trim();document.getElementById('s-over').hidden=true;}
function syncEmpty(){document.getElementById('s-empty').hidden=!!document.querySelector('#s-list [data-session]');}
function saveSession(){const i=document.getElementById('s-name');const name=i.value.trim();if(!name)return;
const have=findRow(cleanName(name));
if(have){const q=document.getElementById('s-over');q.dataset.name=have.dataset.name;document.getElementById('s-over-q').textContent=have.dataset.ask;
q.hidden=false;document.getElementById('s-over-no').focus();return;}
post('session-save:'+JSON.stringify({name:name}));i.value='';updateSave();}
function overwriteSession(){const name=document.getElementById('s-over').dataset.name;setShow(name);
post('session-save:'+JSON.stringify({name:name,replace:'1'}));document.getElementById('s-name').value='';updateSave();}
function cancelOverwrite(){document.getElementById('s-over').hidden=true;document.getElementById('s-name').focus();}
function openSession(b){post('session-open:'+JSON.stringify({name:rowOf(b).dataset.name}));}
function askDelete(b){const r=rowOf(b);b.hidden=true;r.querySelector('.confirm').classList.add('show');}
function cancelDelete(b){const r=rowOf(b);r.querySelector('.confirm').classList.remove('show');r.querySelector('.s-del').hidden=false;}
function confirmDelete(b){const r=rowOf(b);post('session-delete:'+JSON.stringify({name:r.dataset.name}));r.remove();syncEmpty();}
function openTabs(r,on){const box=r.querySelector('.s-box');if(!box)return;const b=r.querySelector('.s-show');
box.hidden=!on;b.textContent=on?'Hide tabs':'Show tabs';b.setAttribute('aria-expanded',on?'true':'false');
b.setAttribute('aria-label',(on?'Hide':'Show')+' the tabs of '+r.dataset.name);
if(!on){box.querySelector('.s-ask').hidden=true;box.querySelector('.s-repl').hidden=false;}}
function toggleTabs(b){const r=rowOf(b);const on=r.querySelector('.s-box').hidden;rows().forEach(function(x){if(x!==r)openTabs(x,false);});openTabs(r,on);}
function showName(r,edit){r.querySelector('.s-edit').hidden=!edit;r.querySelector('.s-name').hidden=edit;r.querySelector('.actions').hidden=edit;}
function nameError(f,text){const p=f.querySelector('[role=alert]');p.textContent=text;p.hidden=!text;}
function editName(b){const r=rowOf(b);const f=r.querySelector('.s-edit');const i=f.querySelector('input');
showName(r,true);nameError(f,'');i.value=r.dataset.name;i.focus();i.select();}
function cancelName(b){const r=rowOf(b);showName(r,false);r.querySelector('.s-ren').focus();}
function saveName(f){const r=rowOf(f);const old=r.dataset.name;const to=cleanName(f.querySelector('input').value);
if(!to){nameError(f,'Enter a name.');return false;}
if(to===old){cancelName(f);return false;}
const low=to.toLowerCase();
if(rows().some(function(x){return x!==r&&x.dataset.name.toLowerCase()===low;})){nameError(f,'There is already a session with this name');return false;}
setShow(to);post('session-rename:'+JSON.stringify({name:old,to:to}));return false;}
function removeTab(b){const t=b.closest('[data-tab]');const name=rowOf(b).dataset.name;b.disabled=true;setShow(name);
post('session-drop-tab:'+JSON.stringify({name:name,index:Number(t.dataset.i),url:t.dataset.url}));}
function askReplace(b){b.hidden=true;const q=b.parentNode.querySelector('.s-ask');q.hidden=false;q.querySelector('[data-cancel]').focus();}
function cancelReplace(b){const w=b.closest('.s-replace');w.querySelector('.s-ask').hidden=true;const a=w.querySelector('.s-repl');a.hidden=false;a.focus();}
function replaceTabs(b){const name=rowOf(b).dataset.name;setShow(name);post('session-save:'+JSON.stringify({name:name,replace:'1'}));}
document.addEventListener('DOMContentLoaded',function(){let n=null;
try{n=new URLSearchParams(location.search||window.__pageQuery||'').get('show');}catch(_){}
const r=n===null?null:findRow(n);if(!r||!r.querySelector('.s-box'))return;openTabs(r,true);r.scrollIntoView({block:'start'});});
)JS";
    return d::page("Saved sessions", "Save your open tabs and bring them back later", "<a class=\"btn\" href=\"perow://home/\">Start page</a>",
                   body.str(), script, "Sessions", cfg);
}

// ==================== A37: COOKIE MANAGER ====================
// The page is built in cookies_page.hpp, which also says what it reads and what it posts.
}  // namespace horeyeus

#include "cookies_page.hpp"

namespace horeyeus {

// now: unix seconds that decide whether a cookie has ended; 0 = the clock.
inline std::string cookies_html(const std::string& rows_json, const UserConfig* cfg = nullptr, long long now = 0) {
    return cookies_page::page_html(rows_json, cfg, now > 0 ? now : static_cast<long long>(std::time(nullptr)));
}

// ==================== A61: PRIVACY REPORT ====================
// json: {"blocked_total":N,"top_blocked":[["domain",count],...],"cookie_sites":N,"cookies_total":N}. A top_blocked entry may
// also be {"domain":..,"count":..}. Plain numbers and a two-column table, no charts. Links: perow://site-settings,
// perow://cookies and perow://clear-data (nothing is posted). "cookies_only":true (only Linux sets it) words the page for
// trackers whose cookies were blocked while their requests went through.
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
    const bool cookies_only = ok && root.get_bool("cookies_only");
    const char* const done = cookies_only ? "kept from storing cookies" : "blocked";
    std::ostringstream body;
    body << "<section class=\"card\"><h2>Trackers " << done << " this session</h2>";
    if (blocked == 0 && top.empty()) {
        body << "<div class=\"empty\"><p class=\"empty-title\">Nothing has been " << done << " yet this session.</p></div>";
    } else {
        body << "<p><strong style=\"font-size:24px\">" << blocked << "</strong> <span class=\"muted\">" << done << "</span></p>";
        if (cookies_only)
            body << "<p>Their requests were not blocked. A filter list in Settings, Privacy and security, blocks those too.</p>";
        if (!top.empty()) {
            body << "<div class=\"tablewrap\"><table class=\"sitegrid\"><thead><tr><th>Domain</th><th>"
                 << (cookies_only ? "Times seen" : "Blocked") << "</th></tr></thead><tbody>";
            for (const auto& t : top) body << "<tr><td style=\"word-break:break-all\">" << d::esc(t.first) << "</td><td>" << t.second << "</td></tr>";
            body << "</tbody></table></div>";
        }
    }
    body << "</section><section class=\"card\"><h2>Cookies</h2><p>" << cookies_total << (cookies_total == 1 ? " cookie" : " cookies")
         << " from " << cookie_sites << (cookie_sites == 1 ? " site" : " sites") << "</p></section>"
         << "<section class=\"card\"><div class=\"actions\">"
         << "<a class=\"btn\" href=\"perow://site-settings\">Site settings</a>"
         << "<a class=\"btn\" href=\"perow://cookies\">Cookies</a>"
#if defined(__linux__)
         << "<a class=\"btn\" href=\"perow://storage/\">Stored on this computer</a>"
#endif
         << "<a class=\"btn btn-del\" href=\"perow://clear-data\">Delete browsing data</a></div></section>";
    return d::page("Privacy report", "What PEROW kept out and what it stored", "", body.str(), "", "Privacy report", cfg);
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
