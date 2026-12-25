#pragma once
// Windows port of Linux 2.7.0 "part 0": namespace-scope state and helpers (the Impl members are in port_win_part0.inc).
// Included by browser_ui_windows.cpp inside `namespace horeyeus { namespace { ... } }`, just before `struct WinTab`.
// The names are the ones browser_ui.cpp uses (g_closed_tabs, closed_tabs_save, g_site_prefs, TabExtra, ...), so
// code ported from the other parts links after the merge. Logic is in the shared headers; this is only the glue.

std::wstring to_wide(const std::string& s);  // defined further down in browser_ui_windows.cpp
std::string to_utf8(const std::wstring& w);

struct WinTab;

constexpr UINT kMsgNoticeIcon = WM_APP + 30;  // lParam low word: the NIN_* balloon notification (Impl::notice_icon_event)

// Opens a path or address with the shell (detached).
void open_path_detached(const std::string& path) {
    ShellExecuteW(nullptr, L"open", to_wide(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// Only ordinary web pages (http, https): the places force dark, per-site rules and permission prompts apply.
bool is_web_uri(const std::string& uri) { return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0; }

// ==================== RECENTLY CLOSED TABS (kept across restarts) ====================
// One store per process, saved to <profile>/closed_tabs.txt after every change.
ClosedTabsStore g_closed_tabs;
std::string g_closed_tabs_path;

// Never stored: private (isolated / Tor) tabs, and every address that is not an ordinary web or file address.
[[maybe_unused]] bool closed_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ui_life::closed_tab_address_ok(uri);  // [life] item 1: http, https and file only
}

// [life] item 1: the list is written to disk only while the user keeps tabs across restarts (restore_tabs).
const UserConfig* g_closed_tabs_cfg = nullptr;
bool closed_tabs_may_persist() {
    return g_closed_tabs_cfg && ui_life::closed_tabs_may_persist(g_closed_tabs_cfg->restore_tabs, g_closed_tabs_cfg->tor_whole_browser);
}

[[maybe_unused]] void closed_tabs_save() {
    if (g_closed_tabs_path.empty()) return;
    std::error_code ec;
    if (!closed_tabs_may_persist() || (g_closed_tabs.items().empty() && g_closed_tabs.windows().empty())) {
        fs::remove(UserConfig::path_from_utf8(g_closed_tabs_path), ec);  // memory only, or nothing left to remember: no file stays
        return;
    }
    fs::create_directories(UserConfig::path_from_utf8(g_closed_tabs_path).parent_path(), ec);
    platform::write_private_file(UserConfig::path_from_utf8(g_closed_tabs_path), g_closed_tabs.serialize());
}

void closed_tabs_load(const std::string& root, const UserConfig& cfg) {
    g_closed_tabs_path = UserConfig::path_to_utf8(UserConfig::path_from_utf8(root) / "closed_tabs.txt");
    g_closed_tabs_cfg = &cfg;
    if (!closed_tabs_may_persist()) {  // a file left by an earlier setting goes now
        std::error_code ec;
        fs::remove(UserConfig::path_from_utf8(g_closed_tabs_path), ec);
        return;
    }
    std::ifstream in(UserConfig::path_from_utf8(g_closed_tabs_path), std::ios::binary);
    if (!in) return;
    g_closed_tabs = ClosedTabsStore::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    // Older versions also stored internal pages: drop them now (the list keeps only web and file addresses).
    ClosedTabsStore kept;
    for (auto it = g_closed_tabs.items().rbegin(); it != g_closed_tabs.items().rend(); ++it)
        if (ui_life::closed_tab_address_ok(it->url)) kept.push(*it);
    for (auto it = g_closed_tabs.windows().rbegin(); it != g_closed_tabs.windows().rend(); ++it) {
        std::vector<ClosedTab> w;
        for (const auto& t : *it) if (ui_life::closed_tab_address_ok(t.url)) w.push_back(t);
        kept.push_window(std::move(w));
    }
    g_closed_tabs = std::move(kept);
}

// ==================== PER-SITE PREFERENCES (zoom memory, permissions, user agent) ====================
// <profile>/site_prefs.ini. Isolated and Tor tabs neither read nor write it.
SitePrefs g_site_prefs;
std::string g_site_prefs_path;

void site_prefs_save() {
    if (g_site_prefs_path.empty()) return;
    std::error_code ec;
    fs::create_directories(UserConfig::path_from_utf8(g_site_prefs_path).parent_path(), ec);
    platform::write_private_file(UserConfig::path_from_utf8(g_site_prefs_path), g_site_prefs.serialize());
}

void site_prefs_load(const std::string& root) {
    g_site_prefs_path = UserConfig::path_to_utf8(UserConfig::path_from_utf8(root) / "site_prefs.ini");
    std::ifstream in(UserConfig::path_from_utf8(g_site_prefs_path), std::ios::binary);
    if (!in) return;
    g_site_prefs = SitePrefs::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
}

// The user agent a site has of its own ("" = the browser's). Private tabs never have one.
std::string site_ua_for(const std::string& url, bool private_tab) {
    if (private_tab || !is_web_uri(url)) return std::string();
    return g_site_prefs.user_agent(SitePrefs::host_of(url));
}

// ==================== DOWNLOAD LIVE NUMBERS ====================
// Set by the downloads code: sends the current download list to every open downloads tab. force=false is throttled.
std::function<void(bool)> g_downloads_push;
// Total size and speed of the running downloads (id -> live numbers), for the downloads page. Memory only.
DownloadLiveMap g_download_live;
std::map<uint64_t, std::pair<int64_t, uint64_t>> g_download_sample;  // id -> time (monotonic us) and bytes of the last sample
std::set<uint64_t> g_download_private;  // downloads that ran in an isolated or Tor tab (never retried elsewhere)
[[maybe_unused]] void download_live_forget(uint64_t id) { g_download_live.erase(id); g_download_sample.erase(id); }

// ==================== PER-VIEW MEMORY-ONLY STATE ====================
// Scroll offsets seen per page address, whether the navigation now under way is a back/forward step, and the memory saver
// state. Freed with the tab; never written to disk.
struct TabExtra {
    std::map<std::string, int> scroll;
    bool back_forward = false;
    int64_t last_active = 0;      // steady-clock seconds when the tab was last the shown one (0 = not yet seen)
    int64_t last_pw_ms = 0;       // password-generate: from the page, rate limit
    int64_t last_gesture_ms = 0;  // [save] A81: gesture:* from the page, rate limit
    int64_t picker_until_ms = 0;  // the element picker was started from the menu: hide-element: is accepted until then
    bool sleeping = false;        // [life] A77: the page is suspended (WebView2 TrySuspend); the tab label is dimmed
    bool lazy = false;            // [life] A76: restored from a session and never loaded yet; WinTab::url is its pending address
    bool grouped = false;         // [tabs] A55: the tab belongs to a group; the strip draws an accent top border
    std::wstring autoplay_script;  // id of the document-created script that blocks autoplay for the page being loaded
    std::string tls_summary;       // subject / issuer of the page certificate (from DevTools Security events), "" when unknown
};
int64_t memory_saver_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// [fix3] 4: true while a session is restored with a selected tab other than the first: no tab counts as the shown one yet.
bool g_restore_defer_shown = false;

// A page with typed-in text (fields changed from their defaults, editable areas) stays loaded.
[[maybe_unused]] const char* memory_saver_unsaved_js() {
    return "(function(){try{var e=document.querySelectorAll('input,textarea,[contenteditable]');for(var i=0;i<e.length;i++){var x=e[i];"
           "if(x.tagName==='INPUT'){var t=(x.type||'text').toLowerCase();if(t==='checkbox'||t==='radio'){if(x.checked!==x.defaultChecked)return true;}"
           "else if(t!=='hidden'&&t!=='submit'&&t!=='button'&&t!=='reset'&&t!=='image'&&x.value!==x.defaultValue)return true;}"
           "else if(x.tagName==='TEXTAREA'){if(x.value!==x.defaultValue)return true;}"
           "else if(x.isContentEditable&&(x.textContent||'').trim().length>0)return true;}return false;}catch(_){return true;}})()";
}

// ==================== FORCED DARK MODE, PAGE SCRIPT HELPERS ====================
bool g_force_dark_on = false;

std::string force_dark_apply_js() {
    return "(function(){try{var D=document;if(window.__horeyeusFD)return;var css=" +
           content_scripts_detail::js_literal(force_dark_css()) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);window.__horeyeusFD=sh;return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);window.__horeyeusFD=s;}catch(_){}})()";
}
std::string force_dark_remove_js() {
    return "(function(){try{var h=window.__horeyeusFD;if(!h)return;"
           "if(typeof CSSStyleSheet!=='undefined'&&h instanceof CSSStyleSheet){document.adoptedStyleSheets=document.adoptedStyleSheets.filter(function(x){return x!==h;});}"
           "else if(h.parentNode){h.parentNode.removeChild(h);}window.__horeyeusFD=null;}catch(_){}})()";
}

// A user script that runs only on web pages (the shared user scripts also reach built-in pages).
std::string web_pages_only_js(const std::string& script) {
    return "if(/^https?:$/.test(location.protocol)){" + script + "\n}";
}

// Collects the string members of a JSON object text (false for anything else: not an object, other value types, too deep).
[[maybe_unused]] bool json_string_members(const std::string& payload, std::map<std::string, std::string>& out) {
    passkeys::Json j;
    if (payload.size() > 4096 || !passkeys::json_parse(payload, j, 4) || !j.is_object()) return false;
    for (const auto& m : j.members) {
        if (!m.second.is_string()) return false;
        out[m.first] = m.second.string;
    }
    return true;
}

// Adds one style sheet to the page (the page's own policy cannot stop an adopted sheet). Used for hidden elements.
[[maybe_unused]] std::string site_css_js(const std::string& css) {
    return "(function(){try{var D=document,css=" + content_scripts_detail::js_literal(css) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);}catch(_){}})()";
}

// Blocks autoplay for a site set to Block: play() is refused until the user has clicked or pressed a key on the page.
// (WebView2 has no per-view autoplay switch like WebKitGTK's media-playback-requires-user-gesture.)
std::string autoplay_block_js() {
    return "(function(){try{var P=HTMLMediaElement.prototype,o=P.play;"
           "function ok(){return !!(navigator.userActivation&&navigator.userActivation.hasBeenActive);}"
           "P.play=function(){if(ok())return o.apply(this,arguments);"
           "return Promise.reject(new DOMException('play() is blocked until the page is clicked','NotAllowedError'));};"
           "document.addEventListener('play',function(e){if(!ok()){try{e.target.pause();}catch(_){}}},true);}catch(_){}})();";
}

// Decodes the JSON text DevTools / ExecuteScript hand back for a string value ("abc\n" -> abc). Anything else is returned as is.
std::string json_unquote(const std::string& j) {
    if (j.size() < 2 || j.front() != '"' || j.back() != '"') return j;
    std::string out;
    for (size_t i = 1; i + 1 < j.size(); ++i) {
        char c = j[i];
        if (c != '\\' || i + 2 >= j.size()) { out.push_back(c); continue; }
        const char n = j[++i];
        switch (n) {
            case 'n': out.push_back('\n'); break;
            case 't': out.push_back('\t'); break;
            case 'r': out.push_back('\r'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'u':
                if (i + 4 < j.size()) {
                    const unsigned cp = static_cast<unsigned>(std::strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp < 0x80) out.push_back(static_cast<char>(cp));
                    else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                    else { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                }
                break;
            default: out.push_back(n);
        }
    }
    return out;
}

// ==================== PAGE INFO, VIEW SOURCE, SESSION-ONLY TOGGLES ====================
// Page info target, picked at the click and checked again when the page is served.
std::string g_page_info_target, g_page_info_tls;
int g_page_info_cookies = 0;
bool g_page_info_failed = false;

// View source: the text of the last page asked for. Memory only, replaced by the next request, 5 MB at most.
std::string g_source_url, g_source_text;
constexpr size_t kSourceCap = 5u * 1024u * 1024u;
// Only ordinary web and file pages show their source. Built-in pages hold passwords and accounts, goudp pages are chats.
[[maybe_unused]] bool source_viewable(const std::string& url) {
    return url.size() < 2048 && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("file://", 0) == 0);
}

// [keys] A85 / A87 / A95: session-only toggles and the address shown on horeyeus://qr/ (memory only, never written to disk).
// Caret browsing and "zoom text only" have no WebView2 switch: the flags exist so shared code links, nothing reads them here.
bool g_caret_browsing = false, g_zoom_text_only = false;
std::string g_qr_url;

// Named sessions live in <data_root>/sessions. Only ordinary web and file tabs are saved: never isolated, Tor, goudp or
// built-in pages.
[[maybe_unused]] std::string sessions_dir() { return UserConfig::path_to_utf8(UserConfig::path_from_utf8(UserConfig::data_root_dir()) / "sessions"); }
[[maybe_unused]] bool session_url_ok(const std::string& u) {
    return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0);
}

// Cookie manager. The site key of a cookie is its domain without leading dots and "www.", lower-case.
std::string cookie_site_key(const char* domain) {
    std::string d = domain ? domain : "";
    while (!d.empty() && d.front() == '.') d.erase(d.begin());
    for (auto& ch : d) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (d.rfind("www.", 0) == 0) d.erase(0, 4);
    return d;
}
[[maybe_unused]] bool cookie_domain_under(const std::string& key, const std::string& site) {
    return key == site || (key.size() > site.size() && key.compare(key.size() - site.size(), site.size(), site) == 0 &&
                           key[key.size() - site.size() - 1] == '.');
}

// Set around the reader started by a stored per-site choice: no CSS fallback (a page without an article stays as it is).
bool g_reader_auto = false;

// [fix] item 3: Settings -> smallest text size. WebView2 has no minimum-font setting; the value is kept for shared code.
int g_min_font_px = 0;

// ==================== SITE PERMISSION PROMPTS (camera, microphone, location, notifications) ====================
// One question at a time; further requests wait their turn. A dismissed menu, a navigation away or a closed tab denies.
// Nothing is ever allowed without the stored choice of the user or a click on Allow.
struct PermPending {
    Microsoft::WRL::ComPtr<ICoreWebView2PermissionRequestedEventArgs> args;
    Microsoft::WRL::ComPtr<ICoreWebView2Deferral> deferral;
    WinTab* tab = nullptr;
    std::shared_ptr<bool> tab_alive;
    std::string host;
    std::vector<std::string> kinds;  // site_prefs kinds to remember
    std::string what;                // "use your camera" (verb phrase after "wants to")
    bool can_remember = false;
};
std::deque<PermPending> g_perm_queue;
// [fix3] 3: a click on Allow WITHOUT "remember" is not stored, but the page was told "granted": its notifications must still
// show for this page. (tab id, host) pairs allowed for the current document; dropped when the tab commits another page or closes.
std::set<std::pair<int, std::string>> g_notif_session_allow;  // WinTab::id

// ==================== OFFLINE COPIES ====================
// Removes an offline reading copy, only when it is a regular .mhtml file directly inside the offline folder.
void delete_offline_copy(const std::string& dir, const std::string& path) {
    if (path.empty() || dir.empty()) return;
    std::error_code ec;
    const fs::path p = UserConfig::path_from_utf8(path).lexically_normal();
    if (p.parent_path() != UserConfig::path_from_utf8(dir).lexically_normal() || p.extension() != ".mhtml") return;
    if (fs::is_regular_file(fs::symlink_status(p, ec)) && !ec) fs::remove(p, ec);
}

// ==================== ADDRESS-BAR SUGGESTION STATE ====================
// [sugg] B93/B63/B83/B86: state of the address-bar suggestion wiring (there is one address bar per process).
struct SuggState {
    std::string prev_text;             // entry text before the change being handled
    bool setting = false;              // true while we insert an inline completion ourselves
    std::string completed_full;        // entry text right after a completion ("" = none)
    size_t completed_typed_chars = 0;  // characters of it the user typed
    unsigned long long idle_gen = 0;   // newest scheduled completion; older ones are dropped
    std::vector<bool> switch_rows;     // per row of the list now shown: "Switch to tab"
    std::string last_raw, last_url;    // last typed address and what it became (error page search link)
    long long last_at = 0;
    bool intranet_bar_shown = false;   // the ask bar now shows our "Did you mean" question
};
SuggState g_sugg;
// What the user typed in the address bar: the edit text without a still-selected inline completion. `sel_start` and `sel_end`
// are the selection in characters (code points) of `now`.
[[maybe_unused]] std::string sugg_typed_text(const std::string& now_text, size_t sel_start, size_t sel_end) {
    std::string now = now_text;
    if (!g_sugg.completed_full.empty() && now == g_sugg.completed_full && sel_start == g_sugg.completed_typed_chars &&
        sel_end == sugg_codepoints(now)) {
        size_t bytes = 0, chars = 0;
        while (bytes < now.size() && chars < g_sugg.completed_typed_chars) {
            ++bytes;
            while (bytes < now.size() && (static_cast<unsigned char>(now[bytes]) & 0xC0) == 0x80) ++bytes;
            ++chars;
        }
        now.resize(bytes);
    }
    return now;
}

// Short keyword for a search address: the name part of the host ("search.brave.com" -> "brave"), lower case, letters, digits
// and '-', at most 12, made unique among the existing keys.
[[maybe_unused]] std::string keyword_key_for_host(const std::string& host, const std::vector<SearchKeyword>& existing) {
    std::vector<std::string> labels;
    std::string cur;
    for (char c : host) { if (c == '.') { labels.push_back(cur); cur.clear(); } else cur.push_back(c); }
    labels.push_back(cur);
    std::string base = labels.size() >= 2 ? labels[labels.size() - 2] : labels[0];
    if (labels.size() >= 3 && labels.back().size() == 2 && base.size() <= 3) base = labels[labels.size() - 3];
    std::string key;
    for (char c : base) {
        const char l = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '-') key.push_back(l);
    }
    if (key.size() > 12) key.resize(12);
    if (key.empty()) key = "site";
    auto taken = [&](const std::string& k) { for (const auto& e : existing) if (e.key == k) return true; return false; };
    std::string out = key;
    for (int n = 2; taken(out) && n < 100; ++n) out = key + std::to_string(n);
    return taken(out) ? std::string() : out;
}
