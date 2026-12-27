#pragma once
// perow://help/, "Where is it?": the names people know from Chrome and Firefox, what they are called here, and a way
// to get there. The page changes nothing and needs no network.

#include "config.hpp"
#include "did_you_mean.hpp"
#include "keybinds.hpp"
#include "page_art.hpp"
#include "page_style.hpp"

#include <cctype>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus {

// From builtin_extra_pages.hpp, which includes this header before its own definitions.
inline std::string shortcut_kbd(const std::string& combo, bool apple);

namespace help_page {

#if defined(__APPLE__)
inline constexpr bool kMacKeys = true;
#else
inline constexpr bool kMacKeys = false;
#endif

struct Entry {
    const char* group;
    const char* theirs;       // the name in Chrome or Firefox
    const char* ours;         // the name here
    const char* text;         // one sentence
    const char* href;         // "" = no page to open
    const char* action;       // keybinds.hpp ids separated by spaces; "" = none
    const char* menu;         // the place in words, shown when there is no key
    const char* extra_words;  // more words the search finds the row by
};

inline constexpr const char* kTabs = "Tabs and windows";
inline constexpr const char* kPages = "Pages";
inline constexpr const char* kLibrary = "Bookmarks and history";
inline constexpr const char* kPrivacy = "Privacy";
inline constexpr const char* kSettings = "Settings and add-ons";
inline constexpr const char* kMissing = "Not in PEROW";

inline const std::vector<const char*>& groups() {
    static const std::vector<const char*> list = {kTabs, kPages, kLibrary, kPrivacy, kSettings, kMissing};
    return list;
}

// One row per feature, in the order of the page. Rows and sentences under #if are true of the Linux build only.
inline const std::vector<Entry>& entries() {
    static const std::vector<Entry> list = {
        // ==================== TABS AND WINDOWS ====================
        {kTabs, "Incognito window, private window", "Isolated tab",
         "It has its own cookies, and nothing goes into the history. It is a tab, not a window.", "", "new_iso_tab",
         "Menu, New, New isolated tab", "inprivate"},
        {kTabs, "Reopen closed tab, undo close tab", "Reopen closed tab", "Brings back the tab you closed last.", "", "reopen_tab",
         "Menu, New, Reopen closed tab", ""},
#if defined(__linux__)
        {kTabs, "Tab groups", "Tab groups", "Right-click a tab and choose Add to new group.", "", "", "Right-click a tab", ""},
#endif
        {kTabs, "Pin tab", "Pin tab", "Pinned tabs stay small, stand first and are not closed by accident.", "", "pin_tab",
         "Right-click a tab, Pin tab", "pinned"},
        {kTabs, "Mute site, mute tab", "Mute tab", "Turns the sound of one tab off.", "", "mute", "Menu, Tabs, Mute tab", ""},
#if defined(__linux__)
        {kTabs, "Search tabs, list all tabs", "Search open tabs", "Finds a tab by its title or address.", "perow://tabs/",
         "tab_search", "Menu, Tabs, All open tabs", ""},
#endif
        {kTabs, "Split view, side by side", "Split screen", "Shows two tabs beside each other.", "", "split", "Menu, Tabs, Split screen",
         ""},
#if defined(__linux__)
        {kTabs, "Tor window", "Tor tab",
         "Opens websites through the Tor network. Tor has to be installed or running on this computer.", "", "new_tor_tab",
         "Menu, New, New Tor tab", ""},
#endif
        // ==================== PAGES ====================
        {kPages, "Reading mode, reader view", "Reader mode", "Shows only the text and pictures of an article.", "", "reader",
         "Menu, Page, Reader mode", ""},
        {kPages, "Find, find in page", "Find in page", "Searches the page you are looking at.", "", "find", "Menu, Page, Find in page", ""},
#if defined(__linux__)
        {kPages, "Zoom", "Zoom", "PEROW remembers the zoom of each website.", "perow://site-settings/", "zoom_in zoom_out",
         "Menu, Page, Zoom in", "per site"},
#else
        {kPages, "Zoom", "Zoom", "Makes pages larger or smaller.", "", "zoom_in zoom_out", "Menu, Page, Zoom in", ""},
#endif
        {kPages, "Print, save as PDF", "Print or save as PDF", "Choose a printer or save the page as a file.", "", "print",
         "Menu, Page, Print or save as PDF", ""},
        {kPages, "Screenshot, take a screenshot", "Screenshot", "Of the visible part or the whole page.", "",
         "screenshot screenshot_full", "Menu, Page, Screenshot", ""},
#if defined(__linux__)
        {kPages, "View page source", "View page source", "Shows the code of the page.", "", "view_source",
         "Menu, Page, View page source", ""},
#endif
#if defined(__APPLE__)
        // The shortcut does not open the tools in the Mac build.
        {kPages, "Developer tools, inspect, web developer tools", "Developer tools", "For people who build websites.", "", "",
         "Right-click the page, Inspect Element", ""},
#else
        {kPages, "Developer tools, inspect, web developer tools", "Developer tools", "For people who build websites.", "", "devtools",
         "Menu, Settings and help, Developer tools", ""},
#endif
#if defined(__linux__)
        {kPages, "Site information, padlock", "Page info",
         "Connection, cookies and permissions of the page. Click the word left of the address.", "", "", "Menu, Page, Page info", ""},
#endif
        // ==================== BOOKMARKS AND HISTORY ====================
        {kLibrary, "Bookmark manager, manage bookmarks, library", "Bookmarks", "All saved pages, in folders.", "perow://bookmarks/", "",
         "", ""},
#if defined(__linux__)
        {kLibrary, "Bookmarks bar, bookmarks toolbar", "Bookmarks bar", "Show it always, only on new tabs, or never.",
         "perow://settings/?tab=browsing", "bookmarks_bar", "Settings, Tabs and browsing, Bookmarks bar", ""},
        {kLibrary, "Reading list, Pocket", "Reading list", "Pages to read later, also without a network if you save a copy.",
         "perow://reading/", "read_later", "Menu, Page, Save to reading list", ""},
        {kLibrary, "History", "History", "It is kept until you close PEROW, unless you choose a longer time.",
         "perow://settings/?tab=general#downloads", "history", "Menu, Library, History", "how long"},
        {kLibrary, "Recently closed", "Recently closed tabs", "Tabs you closed, ready to open again.", "perow://recently-closed/", "",
         "", ""},
#else
        {kLibrary, "History", "History", "Pages you visited, day by day.", "perow://history/", "history", "Menu, Library, History", ""},
#endif
        {kLibrary, "Downloads", "Downloads", "Files you downloaded and their progress.", "", "downloads", "Menu, Library, Downloads", ""},
        // ==================== PRIVACY ====================
#if defined(__linux__)
        {kPrivacy, "Site permissions, site settings", "Site settings", "Camera, location, pop-ups and zoom for single websites.",
         "perow://site-settings/", "", "", ""},
        {kPrivacy, "Notifications, permission requests", "What sites may ask for", "Refuse questions from all websites at once.",
         "perow://settings/?tab=privacy#site-asks", "", "", ""},
        {kPrivacy, "Cookies and site data", "Cookies", "Which websites stored cookies, and how to delete them.", "perow://cookies/", "",
         "", ""},
        {kPrivacy, "Clear browsing data, clear recent history", "Delete browsing data",
         "Removes history, cookies and more for a time you choose.", "perow://clear-data/", "clear_data",
         "Menu, Privacy, Delete browsing data", ""},
        {kPrivacy, "Stay signed in, exceptions for cookies", "Privacy and security", "Choose there which sites remember you.",
         "perow://settings/?tab=privacy#stay-signed-in", "", "", "staying"},
        {kPrivacy, "Ad blocker, uBlock, enhanced tracking protection", "Block ads and trackers with a filter list",
         "Works with a list file that you download yourself.", "perow://settings/?tab=privacy#cfg-filter-list", "", "",
         "blocking own"},
        {kPrivacy, "Password manager, logins and passwords", "Passwords", "Your saved logins, encrypted on this computer.",
         "perow://passwords/", "", "", ""},
#endif
        // ==================== SETTINGS AND ADD-ONS ====================
        {kSettings, "Search engine", "Search engine", "Used by the address bar and the start page.",
         "perow://settings/?tab=general#search", "", "", ""},
        {kSettings, "Home button, homepage, new tab page", "Home page and new tabs", "Choose what new windows and new tabs show.",
         "perow://settings/?tab=general#search", "", "", ""},
#if defined(__linux__)
        {kSettings, "On startup, open previous windows and tabs", "When PEROW starts", "Reopen your tabs or open chosen pages.",
         "perow://settings/?tab=general#startup", "", "", "pages at start"},
#else
        {kSettings, "On startup, open previous windows and tabs", "When PEROW starts", "Reopen the tabs you had last time.",
         "perow://settings/?tab=general#startup", "", "", "pages at start"},
#endif
        {kSettings, "Default browser", "Make PEROW the default browser", "Links from other programs then open here.",
         "perow://settings/?tab=general#search", "", "", ""},
#if defined(__linux__)
        {kSettings, "Import bookmarks and settings, import data", "Import from another browser", "Brings your bookmarks and history over.",
         "perow://import/", "", "", ""},
#endif
        {kSettings, "Firefox keyboard shortcuts", "Shortcut set", "Switches to the Firefox set of shortcuts.",
         "perow://settings/?tab=shortcuts#kb-sets", "", "", "from"},
        {kSettings, "Themes, appearance", "Theme", "Colours for the whole browser.", "perow://settings/?tab=appearance#themes", "", "",
         ""},
#if defined(__linux__)
        {kSettings, "Download location", "Download folder", "Where files are saved, and whether PEROW asks each time.",
         "perow://settings/?tab=general#downloads", "", "", "downloads folder"},
        {kSettings, "Update, about Chrome, about Firefox", "About PEROW", "Version and details for a bug report.", "perow://about/", "",
         "", "version updates"},
        {kSettings, "Add-ons, extensions, plugins", "Extensions", "Own extensions and those from the market.", "perow://extensions/", "",
         "", ""},
        {kSettings, "Flags, about:config", "Advanced", "Rarely needed settings, and the way back to the defaults.",
         "perow://settings/?tab=advanced", "", "", "reset"},
#else
        {kSettings, "Download location", "Download folder", "Where files are saved.", "perow://settings/?tab=general#downloads", "", "",
         "downloads folder"},
        {kSettings, "Add-ons, extensions, plugins", "Extensions", "Add-ons that change how PEROW works.", "perow://extensions/", "", "",
         ""},
        {kSettings, "Flags, about:config", "Advanced", "Rarely needed settings.", "perow://settings/?tab=advanced", "", "", "reset"},
#endif
        // ==================== NOT IN PEROW ====================
        {kMissing, "Sync, Chrome sync, Firefox account", "Export and import",
         "Bookmarks and history are not copied between your computers. Export your bookmarks on one and import the file on the other.",
         "perow://bookmarks/", "", "", ""},
#if defined(__linux__)
        {kMissing, "Chrome Web Store, Firefox add-ons", "Extensions market",
         "Extensions for Chrome and Firefox do not run here. PEROW has its own.", "perow://market/", "", "", ""},
#else
        {kMissing, "Chrome Web Store, Firefox add-ons", "Extensions",
         "Extensions for Chrome and Firefox do not run here. PEROW has its own.", "perow://extensions/", "", "", ""},
#endif
        // Nothing here replaces it, so there is no way to show.
        {kMissing, "Translate this page, Google Translate", "Not available", "PEROW does not translate websites.", "", "", "", ""},
        {kMissing, "Profiles, people, guest window, containers", "Isolated tabs",
         "There are no profiles. An isolated tab has its own cookies, so you can sign in with a second account.", "", "new_iso_tab",
         "Menu, New, New isolated tab", ""},
    };
    return list;
}

inline bool is_request(const std::string& url) {
    const std::string low = did_you_mean_detail::lower(url.substr(0, 13));
    return low.rfind("perow://help", 0) == 0 && (low.size() == 12 || low[12] == '/' || low[12] == '?' || low[12] == '#');
}

// What the search looks at: the old names, the new name, the sentence and the extra words, in lower case.
inline std::string find_text(const Entry& e) {
    return did_you_mean_detail::lower(std::string(e.theirs) + " " + e.ours + " " + e.text +
                                      (*e.extra_words ? std::string(" ") + e.extra_words : std::string()));
}

// The user's keys for the row's actions; "" when none of them has one.
inline std::string keys_html(const Entry& e, const keybinds::Keymap& keymap) {
    std::string out;
    std::istringstream ids(e.action);
    for (std::string id; ids >> id;) {
        if (!keybinds::find_action(id)) continue;  // not on this system
        const auto combos = keymap.combos(id);
        if (!combos.empty()) out += "<span class=\"hp-keys\">" + shortcut_kbd(keybinds::display(combos.front()), kMacKeys) + "</span>";
    }
    return out;
}

inline std::string row_html(const Entry& e, const keybinds::Keymap& keymap) {
    const auto esc = [](const std::string& s) { return did_you_mean_detail::escape(s); };
    std::string out = "<div class=\"hp-row\" data-hp data-find=\"" + esc(find_text(e)) + "\"><strong class=\"hp-old\">" + esc(e.theirs) +
                      "</strong><div><span class=\"row-title\">" + esc(e.ours) + "</span><span class=\"row-desc\">" + esc(e.text) +
                      "</span></div><div class=\"hp-way\">";
    std::string way = keys_html(e, keymap);
    if (way.empty() && *e.menu) way = "<span class=\"muted\">" + esc(e.menu) + "</span>";
    if (*e.href) {
        const bool setting = std::strncmp(e.href, "perow://settings/", std::strlen("perow://settings/")) == 0;
        const std::string label = setting ? "Open setting" : "Open";
        std::string name = e.ours;  // "Open: reading list"
        name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
        way += "<a class=\"btn btn-sm\" href=\"" + esc(e.href) + "\" aria-label=\"" + label + ": " + esc(name) + "\">" + label + "</a>";
    }
    if (way.empty()) way = "<span class=\"muted\">No replacement</span>";
    return out + way + "</div></div>";
}

inline std::string page_html(const UserConfig& cfg, const keybinds::Keymap& keymap) {
    const auto pal = cfg.palette();
    const auto& all = entries();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Where is it? // PEROW</title><style>" << page_base_css(pal)
        << ".hp-h{font-size:16px;margin:var(--s5) 0 var(--s1)}"
           ".hp-row{display:grid;grid-template-columns:220px minmax(0,1fr) auto;gap:var(--s1) var(--s4);align-items:center;"
           "padding:var(--s3) 0;border-bottom:1px solid var(--border)}"
           ".hp-row:last-child{border-bottom:0}.hp-old{font-weight:500;color:var(--muted)}"
           ".hp-way{display:flex;flex-wrap:wrap;gap:var(--s2);align-items:center;justify-content:flex-end;max-width:240px;text-align:right}"
           ".hp-keys{white-space:nowrap}"
           "@media(max-width:640px){.hp-row{grid-template-columns:minmax(0,1fr)}"
           ".hp-way{justify-content:flex-start;max-width:none;text-align:left}}"
        << "</style></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/searching", pal.is_light, 112, 91)
        << "<div><h1>Where is it?</h1>"
        << "<div class=\"muted\">Look for the name you know from Chrome or Firefox.</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"perow://pages/\">All PEROW pages</a></div></header>"
        << "<section class=\"card\"><div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"hp-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search, for example incognito\" aria-label=\"Search the help\">"
        << "<span class=\"badge\" id=\"hp-cnt\" role=\"status\" aria-live=\"polite\" style=\"flex:none;white-space:nowrap\">" << all.size()
        << " entries</span></div>";
    for (const char* group : groups()) {
        std::string rows;
        for (const Entry& e : all)
            if (std::strcmp(e.group, group) == 0) rows += row_html(e, keymap);
        if (!rows.empty()) out << "<section data-hp-group><h2 class=\"hp-h\">" << group << "</h2>" << rows << "</section>";
    }
    out << "<div class=\"empty\" id=\"hp-none\" hidden>" << art::img("empty/search", pal.is_light, 220, 132)
        << "<p class=\"empty-title\" id=\"hp-none-t\"></p>"
        << "<p class=\"muted\">Try another word, or look through <a href=\"perow://pages/\">all pages</a> or "
           "<a href=\"perow://settings/\">Settings</a>.</p>"
        << "<p class=\"muted\"><a href=\"#\" id=\"hp-clear\">Clear search</a></p></div>"
        << "</section><footer><span>PEROW &middot; Where is it?</span><span>by roman a. s. arco</span></footer></main>"
        << R"HPJS(<script>(function(){
var q=document.getElementById('hp-q'),cnt=document.getElementById('hp-cnt'),none=document.getElementById('hp-none'),
rows=Array.prototype.slice.call(document.querySelectorAll('[data-hp]')),groups=Array.prototype.slice.call(document.querySelectorAll('[data-hp-group]'));
function run(){var t=q.value.trim(),words=t.toLowerCase().split(/\s+/),n=0;
 rows.forEach(function(r){var f=r.getAttribute('data-find'),ok=!t||words.every(function(w){return f.indexOf(w)>=0;});r.style.display=ok?'':'none';if(ok)n++;});
 groups.forEach(function(g){var any=Array.prototype.some.call(g.querySelectorAll('[data-hp]'),function(r){return r.style.display!=='none';});g.style.display=any?'':'none';});
 cnt.textContent=(t?n+' of '+rows.length:rows.length)+' entries';
 none.hidden=n>0;if(!n)document.getElementById('hp-none-t').textContent='Nothing found for \u201c'+t+'\u201d';}
q.addEventListener('input',run);
document.getElementById('hp-clear').addEventListener('click',function(e){e.preventDefault();q.value='';run();q.focus();});
document.addEventListener('keydown',function(e){if(e.key!=='/'||e.ctrlKey||e.metaKey||e.altKey)return;
 var t=e.target,n=t&&t.tagName;if(n==='INPUT'||n==='TEXTAREA'||n==='SELECT'||(t&&t.isContentEditable))return;
 e.preventDefault();q.focus();q.select();});
q.addEventListener('keydown',function(e){if(e.key!=='Escape')return;e.preventDefault();if(q.value){q.value='';run();}else q.blur();});
try{q.value=new URLSearchParams(location.search||window.__pageQuery||'').get('q')||'';}catch(_){}
run();
})();</script></body></html>)HPJS";
    return out.str();
}

// The page with the shortcuts the user has now.
inline std::string page_html(const UserConfig& cfg) {
    keybinds::Keymap keymap;
    keymap.load(UserConfig::data_root_dir());
    return page_html(cfg, keymap);
}

}  // namespace help_page
}  // namespace horeyeus
