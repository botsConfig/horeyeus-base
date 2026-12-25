// macOS port of the 2.7.0 features of part 1 (see /home/noxer/.cache/prowseir-port/part01): three-dots menu entries, "Forget this
// site", tab menu (unload, groups, per-site user agent, extensions per site), recently closed tabs, tab groups, lazy restore,
// crash recovery, autosave, memory saver, close confirmation, tab drops (A96), tab tooltips (B51), page context menu (A44),
// Cmd+wheel zoom (B61) and the hovered-link bar (A31).
//
// Included ONCE by browser_ui_macos.mm at global scope, directly after the @end of `@implementation HoreyeusBaseMacController`
// (so every method of the controller is visible here). The category `HoreyeusBaseMacController (Part1)` is declared in
// browser_ui_macos.mm, its methods are defined below. Page-message names are NOT handled here (this part adds only `link_hover:`,
// which is matched in the port file itself).
//
// Dependencies on the other mac parts (merger: set the macro to 1 once that part's code is above this include):
//   PORT_MAC_P0_DEPS  part 0 defines: g_closed_tabs, closed_tab_storable, closed_tabs_save/load, g_site_prefs, site_prefs_save/load,
//                     memory_saver_unsaved_js, memory_saver_now, g_history_titles (all inside namespace horeyeus or global).
//   PORT_MAC_P2_DEPS  part 2 defines: tab_groups_save/tab_groups_load (saving groups next to the session).
// With the macros at 0 this file brings its own small versions (namespace horeyeus::hyp1) so it stands alone.
#include "closed_tabs_store.hpp"
#include "sessions_store.hpp"
#include "site_prefs.hpp"
#include "tab_groups.hpp"
#include "ui_data.hpp"
#include "ui_fix3.hpp"
#include "ui_fix4.hpp"
#include "ui_gaps.hpp"
#include "ui_keys.hpp"
#include "ui_life.hpp"
#include "ui_tabs.hpp"

#include <objc/runtime.h>

#include <cerrno>
#include <csignal>
#include <ctime>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef PORT_MAC_P0_DEPS
#define PORT_MAC_P0_DEPS 0
#endif
#ifndef PORT_MAC_P2_DEPS
#define PORT_MAC_P2_DEPS 0
#endif

// ==================== PART 1: C++ STATE AND HELPERS ====================
namespace horeyeus {
namespace hyp1 {

#if !PORT_MAC_P0_DEPS
// ---- stand-in for part 0 (closed tabs, site prefs, memory saver script) ----
ClosedTabsStore g_closed_tabs;
std::string g_closed_tabs_path;
const UserConfig* g_closed_tabs_cfg = nullptr;
bool closed_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ui_life::closed_tab_address_ok(uri);
}
bool closed_tabs_may_persist() {
    return g_closed_tabs_cfg && ui_life::closed_tabs_may_persist(g_closed_tabs_cfg->restore_tabs, g_closed_tabs_cfg->tor_whole_browser);
}
void closed_tabs_save() {
    if (g_closed_tabs_path.empty()) return;
    std::error_code ec;
    if (!closed_tabs_may_persist() || (g_closed_tabs.items().empty() && g_closed_tabs.windows().empty())) {
        fs::remove(g_closed_tabs_path, ec);
        return;
    }
    fs::create_directories(fs::path(g_closed_tabs_path).parent_path(), ec);
    platform::write_private_file(g_closed_tabs_path, g_closed_tabs.serialize());
}
void closed_tabs_load(const std::string& root, const UserConfig& cfg) {
    g_closed_tabs_path = (fs::path(root) / "closed_tabs.txt").string();
    g_closed_tabs_cfg = &cfg;
    if (!closed_tabs_may_persist()) {
        std::error_code ec;
        fs::remove(g_closed_tabs_path, ec);
        return;
    }
    std::ifstream in(g_closed_tabs_path, std::ios::binary);
    if (!in) return;
    g_closed_tabs = ClosedTabsStore::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
}
SitePrefs g_site_prefs;
std::string g_site_prefs_path;
void site_prefs_save() {
    if (g_site_prefs_path.empty()) return;
    std::error_code ec;
    fs::create_directories(fs::path(g_site_prefs_path).parent_path(), ec);
    platform::write_private_file(g_site_prefs_path, g_site_prefs.serialize());
}
void site_prefs_load(const std::string& root) {
    g_site_prefs_path = (fs::path(root) / "site_prefs.ini").string();
    std::ifstream in(g_site_prefs_path, std::ios::binary);
    if (!in) return;
    g_site_prefs = SitePrefs::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
}
// True when a text field or an editable area of the page holds typed-in text (the tab is then not unloaded).
std::string memory_saver_unsaved_js() {
    return "(function(){try{var e=document.querySelectorAll('input:not([type=hidden]):not([type=submit]):not([type=button])"
           ":not([type=checkbox]):not([type=radio]):not([type=search]),textarea,[contenteditable=true]');"
           "for(var i=0;i<e.length;i++){var x=e[i];if(x.isContentEditable){if(String(x.innerText||'').length>0&&x===document.activeElement)return true;continue}"
           "if(x.value!==undefined&&String(x.value).length>0&&x.value!==x.defaultValue)return true}}catch(_){}return false})()";
}
int64_t memory_saver_now() { return static_cast<int64_t>(std::time(nullptr)); }
#else
// Part 0 defines these (namespace horeyeus, possibly in an unnamed namespace); the merger adjusts the names if they differ.
using ::horeyeus::g_closed_tabs;
using ::horeyeus::closed_tab_storable;
using ::horeyeus::closed_tabs_save;
using ::horeyeus::closed_tabs_load;
using ::horeyeus::g_site_prefs;
using ::horeyeus::site_prefs_save;
using ::horeyeus::site_prefs_load;
using ::horeyeus::memory_saver_unsaved_js;
using ::horeyeus::memory_saver_now;
#endif

// ---- per tab state (keyed by the WKWebView; erased when the tab is removed) ----
struct TabState {
    uint64_t id = 0;
    bool lazy = false;      // restored in the background, the page was never loaded
    bool sleeping = false;  // unloaded by the user or the memory saver
    std::string pending_url, pending_title;
    int64_t last_active = 0;
};
inline std::map<const void*, TabState>& states() {
    static std::map<const void*, TabState> m;
    return m;
}
inline uint64_t& next_tab_id() {
    static uint64_t n = 0;
    return n;
}
inline TabState& state_of(WKWebView* wv) {
    TabState& s = states()[(__bridge const void*)wv];
    if (s.id == 0) {
        s.id = ++next_tab_id();
        s.last_active = static_cast<int64_t>(std::time(nullptr));
    }
    return s;
}
inline bool unloaded(WKWebView* wv) {
    auto it = states().find((__bridge const void*)wv);
    return it != states().end() && (it->second.lazy || it->second.sleeping);
}
inline bool g_suppress_wake = false;  // while a lazy tab is added, its own selection must not load it

inline TabGroups g_groups;  // tab groups (A55); ids are TabState::id

inline std::string sessions_dir() { return (fs::path(UserConfig::data_root_dir()) / "sessions").string(); }
inline bool session_url_ok(const std::string& u) {
    return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0);
}
inline std::string str_of(NSString* s) { return s ? std::string(s.UTF8String ?: "") : std::string(); }
inline NSString* ns_of(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

// Process start time (micro seconds since the epoch) for the crash lock: a reused pid has another start time.
inline long long proc_start(long long pid) {
    struct kinfo_proc kp;
    size_t len = sizeof(kp);
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(pid)};
    if (sysctl(mib, 4, &kp, &len, nullptr, 0) != 0 || len == 0) return -1;
    return static_cast<long long>(kp.kp_proc.p_starttime.tv_sec) * 1000000LL + kp.kp_proc.p_starttime.tv_usec;
}
inline bool pid_exists(long long pid) { return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM; }
inline std::string lock_path_current;
inline std::string lock_last_text;

inline std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else { out.push_back('%'); out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]); }
    }
    return out;
}

}  // namespace hyp1
}  // namespace horeyeus

// ==================== PART 1: OBJC HELPERS ====================
// A menu item that runs a block (NSMenuItem keeps no strong target, so the item holds the helper as representedObject).
@interface HoreyeusP1Act : NSObject
@property (nonatomic, copy) void (^block)(void);
- (void)fire:(id)sender;
@end

@implementation HoreyeusP1Act
- (void)fire:(id)sender {
    if (self.block) self.block();
}
@end

static NSMenuItem* p1_add(NSMenu* m, NSString* title, void (^blk)(void)) {
    HoreyeusP1Act* a = [[HoreyeusP1Act alloc] init];
    a.block = blk;
    NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:@selector(fire:) keyEquivalent:@""];
    it.target = a;
    it.representedObject = a;
    [m addItem:it];
    return it;
}

// Modal question with Cancel (default) and an action button; true = the action. One at a time.
static BOOL p1_confirm(NSString* title, NSString* text, NSString* action) {
    static BOOL asking = NO;
    if (asking) return NO;
    asking = YES;
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = title;
    a.informativeText = text;
    [a addButtonWithTitle:@"Cancel"];
    [a addButtonWithTitle:action];
    const NSModalResponse r = [a runModal];
    asking = NO;
    return r == NSAlertSecondButtonReturn;
}

// Website data (cookies, storage, caches) of one site and its subdomains, then `done` on the main queue.
static void p1_delete_site_data(horeyeus::BrowserApp::Impl* impl, const std::string& site, std::function<void()> done) {
    NSSet<NSString*>* kinds = [WKWebsiteDataStore allWebsiteDataTypes];
    NSArray<WKWebsiteDataStore*>* stores = impl->data_stores().allObjects;
    __block NSUInteger pending = stores.count;
    if (pending == 0) { if (done) done(); return; }
    for (WKWebsiteDataStore* store in stores) {
        [store fetchDataRecordsOfTypes:kinds completionHandler:^(NSArray<WKWebsiteDataRecord*>* records) {
            NSMutableArray<WKWebsiteDataRecord*>* hit = [NSMutableArray array];
            for (WKWebsiteDataRecord* r in records) {
                std::string d = horeyeus::hyp1::str_of(r.displayName);
                for (auto& c : d) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (d.rfind("www.", 0) == 0) d.erase(0, 4);
                auto ends = [](const std::string& a, const std::string& b) { return a.size() > b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0; };
                if (d == site || ends(site, "." + d) || ends(d, "." + site)) [hit addObject:r];
            }
            auto finish = ^{
                if (--pending == 0 && done) done();
            };
            if (hit.count) [store removeDataOfTypes:kinds forDataRecords:hit completionHandler:^{ dispatch_async(dispatch_get_main_queue(), finish); }];
            else dispatch_async(dispatch_get_main_queue(), finish);
        }];
    }
}

static NSColor* p1_group_color(int idx) {
    static const char* hex[8] = {"#4C8DF6", "#E5534B", "#3FB950", "#D29922", "#A371F7", "#DB61A2", "#39C5CF", "#8B949E"};
    return horeyeus::hy_color(hex[(idx % 8 + 8) % 8]);
}

// ==================== PART 1: CONTEXT MENU, CMD+WHEEL (A44, B61) ====================
// The hovered-link script (A31) is added in makeWebViewIsolated:tor:; it posts `link_hover:<href>`.

@implementation HoreyeusP1WebView {
    double _wheelAcc;
}
// Page context menu (A44): entries after WebKit's own. The link under the pointer is the last one the hover script reported.
- (void)willOpenMenu:(NSMenu*)menu withEvent:(NSEvent*)event {
    [super willOpenMenu:menu withEvent:event];
    HoreyeusBaseMacController* c = self.controller;
    if (!c) return;
    horeyeus::BrowserApp::Impl* impl = c.impl;
    if (!impl) return;
    const std::string link = horeyeus::hyp1::str_of(self.hoverHref);
    const size_t i = impl->index_of(self);
    const bool iso = i < impl->tab_isolated.size() && impl->tab_isolated[i];
    const bool tor = i < impl->tab_tor.size() && impl->tab_tor[i];
    const bool app = i < impl->tab_goudp.size() && impl->tab_goudp[i];
    if (app || i >= impl->tabs.size()) return;
    const std::string link_ok = (link.rfind("http://", 0) == 0 || link.rfind("https://", 0) == 0) ? link : std::string();
    __weak HoreyeusP1WebView* weak_self = self;
    __weak HoreyeusBaseMacController* weak_c = c;
    [menu addItem:[NSMenuItem separatorItem]];
    if (!link_ok.empty()) {
        // "Open Link in New Tab" keeps the privacy mode of this tab (ui_life::inherited_tab_mode).
        const horeyeus::ui_life::TabMode mode = horeyeus::ui_life::inherited_tab_mode(iso, tor, impl->config.tor_whole_browser);
        p1_add(menu, @"Open Link in New Tab", ^{
            HoreyeusBaseMacController* cc = weak_c;
            if (cc) [cc createTabWithUrl:horeyeus::hyp1::ns_of(link_ok) isolated:mode.isolated tor:mode.tor];
        });
        if (!mode.isolated && !mode.tor && !impl->config.tor_whole_browser)
            p1_add(menu, @"Open Link in Isolated Tab", ^{
                HoreyeusBaseMacController* cc = weak_c;
                if (cc) [cc createTabWithUrl:horeyeus::hyp1::ns_of(link_ok) isolated:YES tor:NO];
            });
    }
    // Selected text: the entry has a generic label (the selection is read when it is used, as on Linux).
    p1_add(menu, horeyeus::hyp1::ns_of(horeyeus::ui_fix4::search_selection_generic_label(impl->config.search_engine)), ^{
        HoreyeusP1WebView* me = weak_self;
        HoreyeusBaseMacController* cc = weak_c;
        if (!me || !cc) return;
        [me evaluateJavaScript:horeyeus::hyp1::ns_of(horeyeus::ui_fix4::selection_js()) completionHandler:^(id result, NSError* err) {
            HoreyeusBaseMacController* c2 = weak_c;
            if (!c2 || err || ![result isKindOfClass:[NSString class]]) return;
            const std::string q = horeyeus::ui_fix4::pick_search_phrase(true, horeyeus::hyp1::str_of(result), "");
            if (q.empty()) return;
            [c2 createTabWithUrl:horeyeus::hyp1::ns_of(c2.impl->config.search_url_for(horeyeus::hyp1::url_encode(q)))
                        isolated:NO tor:NO];
        }];
    });
    if (link_ok.empty()) {
        p1_add(menu, @"View Page Source", ^{ HoreyeusBaseMacController* cc = weak_c; if (cc) [cc runAction:"view_source"]; });
        p1_add(menu, @"Page Info", ^{ HoreyeusBaseMacController* cc = weak_c; if (cc) [cc runAction:"page_info"]; });
    }
}

// Cmd + wheel zooms the page (B61): ui_keys.hpp turns the wheel distance into whole steps.
- (void)scrollWheel:(NSEvent*)event {
    if ((event.modifierFlags & NSEventModifierFlagCommand) && self.controller) {
        // ui_keys.hpp counts a wheel moved down as positive (GDK); AppKit reports content moving down as positive.
        const int steps = horeyeus::wheel_zoom_steps(&_wheelAcc, -event.scrollingDeltaY * (event.hasPreciseScrollingDeltas ? 0.1 : 1.0));
        if (steps != 0) [self.controller applyZoomDelta:0.1 * steps];
        return;
    }
    [super scrollWheel:event];
}
@end

// ==================== PART 1: CONTROLLER CATEGORY ====================
@implementation HoreyeusBaseMacController (Part1)

// ---- three-dots menu (items appended inside the sections the Linux menu has them in) ----
- (void)p1MenuPageItems:(NSMenu*)m {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    const std::string uri = horeyeus::hyp1::str_of(wv.URL.absoluteString);
    const bool web = uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
    const size_t ai = impl->active_index();
    const bool priv = ai < impl->tab_isolated.size() && (impl->tab_isolated[ai] || impl->tab_tor[ai] || impl->tab_goudp[ai]);
    const std::string host = horeyeus::SitePrefs::host_of(uri);
    if (!priv && !impl->config.tor_whole_browser && web && !host.empty()) {
        // [save] A86: autoplay per site (the same switch as in Site settings); a blocked site needs a click before media plays.
        const bool blocked = horeyeus::hyp1::g_site_prefs.permission(host, "autoplay") == horeyeus::Perm::Block;
        p1_add(m, blocked ? @"Allow autoplay on this site" : @"Block autoplay on this site", ^{
            using horeyeus::hyp1::g_site_prefs;
            g_site_prefs.set_permission(host, "autoplay", blocked ? horeyeus::Perm::Allow : horeyeus::Perm::Block);
            horeyeus::hyp1::site_prefs_save();
            impl->show_toast(blocked ? "Autoplay allowed on " + host
                                     : "Autoplay blocked on " + host + " (media starts after a click; reload the page)");
        });
    }
    if (impl->config.autofill_enabled && !impl->config.autofill_profile.empty() && web)
        p1_add(m, @"Fill address form", ^{ [self runAction:"fill_address"]; });
    p1_add(m, @"Save page for offline reading", ^{ [self runAction:"save_offline"]; });
    p1_add(m, @"Hide an element on this page", ^{ [self runAction:"hide_element"]; });
    p1_add(m, @"Copy link to selected text", ^{ [self runAction:"copy_text_link"]; });
    p1_add(m, @"Print selection", ^{ [self runAction:"print_selection"]; });
    p1_add(m, @"Copy page as Markdown", ^{ [self runAction:"copy_markdown"]; });
    p1_add(m, @"Add search keyword from the focused search box", ^{ [self runAction:"add_search_keyword"]; });
}

// Replaces "Delete browsing data..." (settings link) and adds the pages and the forget entry of the Privacy section.
- (void)p1MenuPrivacyItems:(NSMenu*)m {
    auto* impl = self.impl;
    auto page = ^(NSString* title, NSString* url) {
        p1_add(m, title, ^{ impl->navigate(horeyeus::hyp1::str_of(url)); });
    };
    page(@"Site settings (zoom, permissions, user agent)", @"horeyeus://site-settings/");
    page(@"Cookie manager", @"horeyeus://cookies/");
    page(@"Privacy report", @"horeyeus://privacy-report/");
    WKWebView* wv = impl->active_view();
    const std::string host = horeyeus::PrivacyManager::extract_site_host(horeyeus::hyp1::str_of(wv.URL.absoluteString));
    p1_add(m, horeyeus::hyp1::ns_of("Forget this site" + std::string(host.empty() ? " (open a site first)" : (": " + host))), ^{
        [self p1ForgetSiteAtIndex:static_cast<NSInteger>(impl->active_index())];
    });
    p1_add(m, @"Delete browsing data\xE2\x80\xA6", ^{ [self runAction:"clear_data"]; });
}

- (void)p1MenuHelpItems:(NSMenu*)m {
    auto* impl = self.impl;
    p1_add(m, @"Saved sessions", ^{ impl->navigate("horeyeus://sessions/"); });
    if (horeyeus::last_autosave(horeyeus::hyp1::sessions_dir())) {
        p1_add(m, @"Restore previous session", ^{
            const auto prev = horeyeus::last_autosave(horeyeus::hyp1::sessions_dir());
            if (!prev) { impl->show_toast("No previous session saved."); return; }
            size_t opened = 0;
            for (const auto& st : *prev) {  // opened in the background, each tab loads when first selected (A76)
                if (opened >= 100) break;
                if (!horeyeus::hyp1::session_url_ok(st.url)) continue;
                WKWebView* nt = [self p1OpenLazy:horeyeus::hyp1::ns_of(st.url)];
                if (nt && st.pinned) [self setPinned:YES atIndex:static_cast<NSInteger>(impl->index_of(nt)) announce:NO];
                ++opened;
            }
            if (opened) impl->show_toast("Restored previous session (" + std::to_string(opened) + " tabs)");
            else impl->show_toast("The previous session has no tabs to open.");
        });
    }
    p1_add(m, @"Keyboard shortcuts", ^{ impl->navigate("horeyeus://shortcuts/"); });
}

// ---- Forget this site (A49) ----
- (void)p1ForgetSiteAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    WKWebView* tab = impl->tabs[static_cast<size_t>(idx)];
    const std::string site = horeyeus::SitePrefs::host_of(horeyeus::hyp1::str_of(tab.URL.absoluteString));
    if (site.empty()) { impl->show_toast("Open a website first: this tab has no site to forget."); return; }
    if (!p1_confirm(@"Forget this site",
                    horeyeus::hyp1::ns_of("Forget " + site + "?\nIts history, cookies and stored data, its site settings and its recently closed tabs are deleted. Bookmarks stay."),
                    @"Forget this site"))
        return;
    using namespace horeyeus::hyp1;
    const size_t history_removed = impl->privacy.remove_history_for_host(site);
#if PORT_MAC_P0_DEPS
    horeyeus::g_history_titles.keep_only(impl->privacy.history());  // [fix4] 3
#endif
    for (const auto& h : horeyeus::ui_data::site_prefs_hosts_for(g_site_prefs, site)) g_site_prefs.clear(h);
    site_prefs_save();
    g_closed_tabs = horeyeus::ui_data::closed_tabs_without_host(g_closed_tabs, site);
    closed_tabs_save();
    for (WKWebView* v : impl->tabs) {
        const std::string u = str_of(v.URL.absoluteString);
        if (u.rfind("horeyeus://history", 0) == 0) [v loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"horeyeus://history/"]]];
    }
    impl->show_toast("Forgot " + site + ": " + std::to_string(history_removed) + (history_removed == 1 ? " history entry" : " history entries") + " removed.");
    __weak WKWebView* weak_tab = tab;
    p1_delete_site_data(impl, site, [weak_tab]() {
        WKWebView* t = weak_tab;
        if (t) [t reload];
    });
}

// ---- tab menu additions (unload, groups, user agent, extensions) ----
- (void)p1TabMenuExtras:(NSMenu*)m index:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    const size_t i = static_cast<size_t>(idx);
    WKWebView* wv = impl->tabs[i];
    const std::string uri = [self p1AddressOfView:wv];
    const bool iso = impl->tab_isolated[i], tor = impl->tab_tor[i], app = impl->tab_goudp[i] != nil;
    const std::string site = horeyeus::SitePrefs::host_of(uri);
    __weak WKWebView* weak = wv;
    if (!iso && !tor && !app && !impl->config.tor_whole_browser && !site.empty()) {
        // Per-site user agent: stored in Site settings and used for every visit to this site.
        NSMenu* sub = [[NSMenu alloc] initWithTitle:@"User agent"];
        const std::string cur_ua = horeyeus::hyp1::g_site_prefs.user_agent(site);
        for (const auto& up_ref : horeyeus::ua_presets()) {
            const horeyeus::UaPreset up = up_ref;  // the block keeps its own copy
            const bool on = up.ua == cur_ua;
            p1_add(sub, horeyeus::hyp1::ns_of(std::string(on ? "\xE2\x97\x8F " : "\xE2\x97\x8B ") + up.label), ^{
                horeyeus::hyp1::g_site_prefs.set_user_agent(site, up.ua);
                horeyeus::hyp1::site_prefs_save();
                WKWebView* t = weak;
                if (!t) return;
                t.customUserAgent = horeyeus::hyp1::ns_of(up.ua.empty() ? impl->build_user_agent() : up.ua);
                impl->show_toast("User agent for " + site + ": " + up.label);
                [t reload];
            });
        }
        NSMenuItem* head = [[NSMenuItem alloc] initWithTitle:@"User agent" action:nil keyEquivalent:@""];
        head.submenu = sub;
        [m addItem:head];
    }
    if (!app && horeyeus::ui_data::extension_site_menu_applies(uri)) {  // [data] A90
        std::vector<std::pair<std::string, std::string>> enabled_exts;
        for (const auto& e : impl->extensions.all()) if (e.enabled) enabled_exts.emplace_back(e.id, e.name);
        if (!enabled_exts.empty()) {
            NSMenu* sub = [[NSMenu alloc] initWithTitle:@"Extensions on this site"];
            for (const auto& pr : enabled_exts) {
                const std::string ext_id = pr.first;
                p1_add(sub, horeyeus::hyp1::ns_of(horeyeus::ui_data::extension_site_label(pr.second, impl->extensions.is_extension_allowed(ext_id, uri))), ^{
                    WKWebView* t = weak;
                    if (!t) return;
                    const std::string u = [self p1AddressOfView:t];
                    const bool run_here = impl->extensions.is_extension_allowed(ext_id, u);
                    if (!impl->extensions.set_extension_excluded(ext_id, u, run_here)) {
                        impl->show_toast("The extension setting could not be saved.");
                        return;
                    }
                    if (const auto* up = impl->extensions.find(ext_id)) {
                        NSString* njs = horeyeus::hyp1::ns_of(horeyeus::ExtensionsManager::build_live_apply_script(*up));
                        for (WKWebView* v : impl->web_tabs()) [v evaluateJavaScript:njs completionHandler:nil];
                    }
                    impl->show_toast(run_here ? "Extension turned off on this site." : "Extension turned on for this site.");
                    [t reload];  // an applied script is gone only after a reload
                });
            }
            NSMenuItem* head = [[NSMenuItem alloc] initWithTitle:@"Extensions on this site" action:nil keyEquivalent:@""];
            head.submenu = sub;
            [m addItem:head];
        }
    }
    p1_add(m, @"Unload tab", ^{ WKWebView* t = weak; if (t) [self p1UnloadTab:t]; });
    if (!impl->tab_pinned[i]) {  // [tabs] A55: a pinned tab is never grouped
        [m addItem:[NSMenuItem separatorItem]];
        p1_add(m, @"Add to new group...", ^{ WKWebView* t = weak; if (t) [self p1GroupNewForView:t]; });
        const std::vector<int> group_ids = horeyeus::hyp1::g_groups.groups();
        if (!group_ids.empty()) {
            NSMenu* sub = [[NSMenu alloc] initWithTitle:@"Add to group"];
            size_t shown = 0;
            for (int g : group_ids) {
                if (++shown > 20) break;
                p1_add(sub, horeyeus::hyp1::ns_of(horeyeus::uitabs::group_chip_label(horeyeus::hyp1::g_groups.name(g))), ^{
                    WKWebView* t = weak;
                    if (t) [self p1GroupAssign:t group:g];
                });
            }
            NSMenuItem* head = [[NSMenuItem alloc] initWithTitle:@"Add to group" action:nil keyEquivalent:@""];
            head.submenu = sub;
            [m addItem:head];
        }
        if (horeyeus::hyp1::g_groups.group_of(horeyeus::hyp1::state_of(wv).id))
            p1_add(m, @"Remove from group", ^{
                WKWebView* t = weak;
                if (!t) return;
                horeyeus::hyp1::g_groups.unassign(horeyeus::hyp1::state_of(t).id);
                [self rebuildTabStrip];
            });
    }
}

// The address of a tab as a session would keep it: an unloaded tab reports its pending address.
- (std::string)p1AddressOfView:(WKWebView*)wv {
    const std::string view_uri = horeyeus::hyp1::str_of(wv.URL.absoluteString);
    auto it = horeyeus::hyp1::states().find((__bridge const void*)wv);
    const bool unl = it != horeyeus::hyp1::states().end() && (it->second.lazy || it->second.sleeping);
    return horeyeus::ui_life::session_address(view_uri, unl ? it->second.pending_url : std::string(), unl, view_uri);
}

// "Reload tab" of an unloaded tab shows it (which loads it). True = handled.
- (BOOL)p1SelectIfUnloaded:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return NO;
    if (!horeyeus::hyp1::unloaded(impl->tabs[static_cast<size_t>(idx)])) return NO;
    [self selectTabAtIndex:idx];
    return YES;
}

// ---- unload (A77) and the memory saver ----
- (void)p1PutToSleep:(WKWebView*)wv {
    using namespace horeyeus::hyp1;
    TabState& s = state_of(wv);
    s.pending_url = str_of(wv.URL.absoluteString);
    s.pending_title = str_of(wv.title);
    s.sleeping = true;
    [wv stopLoading];
    [wv loadHTMLString:@"" baseURL:nil];
    [self rebuildTabStrip];
}

// Loads what an unloaded or never loaded tab stands for. Called when the tab is shown.
- (void)p1Wake:(WKWebView*)wv {
    using namespace horeyeus::hyp1;
    auto it = states().find((__bridge const void*)wv);
    if (it == states().end() || !(it->second.lazy || it->second.sleeping)) return;
    const std::string url = it->second.pending_url;
    it->second.lazy = false;
    it->second.sleeping = false;
    it->second.pending_url.clear();
    it->second.pending_title.clear();
    it->second.last_active = static_cast<int64_t>(std::time(nullptr));
    NSURL* u = url.empty() ? nil : [NSURL URLWithString:ns_of(url)];
    if (u) [wv loadRequest:[NSURLRequest requestWithURL:u]];
    [self rebuildTabStrip];
}

- (void)p1TabShown:(WKWebView*)wv {
    if (!wv || horeyeus::hyp1::g_suppress_wake) return;
    if (self.impl->link_bar) self.impl->link_bar.hidden = YES;  // the hovered-link bar belongs to the tab that was shown
    horeyeus::hyp1::state_of(wv).last_active = static_cast<int64_t>(std::time(nullptr));
    self.impl->apply_bookmarks_bar();  // the bar's "new tab only" mode follows the shown tab (config.bookmarks_bar_mode_effective)
    if (horeyeus::hyp1::unloaded(wv)) {
        __weak WKWebView* weak = wv;
        dispatch_async(dispatch_get_main_queue(), ^{ WKWebView* t = weak; if (t) [self p1Wake:t]; });  // after the selection finished
    }
}

- (void)p1UnloadTab:(WKWebView*)wv {
    using namespace horeyeus;
    auto* impl = self.impl;
    const size_t at = impl->index_of(wv);
    if (at >= impl->tabs.size()) return;
    auto facts_for = [=](bool asked) {
        ui_life::UnloadFacts f;
        const std::string u = horeyeus::hyp1::str_of(wv.URL.absoluteString);
        f.web_page = u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0;
        f.private_tab = impl->tab_isolated[at] || impl->tab_tor[at] || impl->tab_goudp[at] || impl->config.tor_whole_browser;
        f.pinned = impl->tab_pinned[at] && !asked;
        f.playing_audio = [impl->playing_views containsObject:wv] && !asked;
        f.loading = wv.loading;
        f.already_unloaded = horeyeus::hyp1::unloaded(wv);
        f.split_pane = impl->split_view == wv;
        f.current = impl->active_view() == wv;
        f.tab_count = impl->tabs.size();
        return f;
    };
    ui_life::UnloadVerdict v = ui_life::unload_verdict(facts_for(false));
    if (v == ui_life::UnloadVerdict::Pinned || v == ui_life::UnloadVerdict::PlayingAudio) {
        // [gaps] A77: a pinned tab or one that plays sound is not refused: the user is asked first.
        const std::string ask = ui_gaps::unload_ask_text(impl->tab_pinned[at], [impl->playing_views containsObject:wv]);
        if (!p1_confirm(@"Unload tab", horeyeus::hyp1::ns_of(ask), @"Unload tab")) return;
        v = ui_life::unload_verdict(facts_for(true));
    }
    if (v != ui_life::UnloadVerdict::Ok) { impl->show_toast(ui_life::unload_refusal_text(v)); return; }
    __weak WKWebView* weak = wv;
    [wv evaluateJavaScript:horeyeus::hyp1::ns_of(horeyeus::hyp1::memory_saver_unsaved_js()) completionHandler:^(id result, NSError* err) {
        WKWebView* t = weak;
        if (!t) return;
        const size_t now_at = impl->index_of(t);
        if (now_at >= impl->tabs.size()) return;
        if ([result isKindOfClass:[NSNumber class]] && [result boolValue]) { impl->show_toast(ui_life::unsaved_input_refusal_text()); return; }
        if (impl->active_view() == t) {
            std::vector<bool> sleeping;
            for (WKWebView* x : impl->tabs) sleeping.push_back(horeyeus::hyp1::unloaded(x));
            const int next = ui_life::neighbour_to_select(now_at, sleeping);
            if (next < 0) { impl->show_toast(ui_life::unload_refusal_text(ui_life::UnloadVerdict::OnlyTab)); return; }
            [self selectTabAtIndex:next];
            if (impl->active_view() == t) return;
        }
        [self p1PutToSleep:t];
        impl->show_toast("Tab unloaded. It loads again when you select it.");
    }];
}

// ---- closed tabs (life item 1, A45) ----
// Called by removeTabAtIndex: before the tab is torn down.
- (void)p1RecordClosedTab:(size_t)i {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    if (i >= impl->tabs.size()) return;
    WKWebView* wv = impl->tabs[i];
    const bool priv = impl->tab_isolated[i] || impl->tab_tor[i] || impl->tab_goudp[i] || impl->config.tor_whole_browser;
    const std::string uri = [self p1AddressOfView:wv];
    if (!closed_tab_storable(uri, impl->tab_isolated[i], impl->tab_tor[i] || impl->tab_goudp[i] || impl->config.tor_whole_browser) || priv) return;
    TabState& s = state_of(wv);
    std::string title = (s.sleeping || s.lazy) ? s.pending_title : str_of(wv.title);
    g_closed_tabs.push({uri, title, static_cast<bool>(impl->tab_pinned[i]), static_cast<int>(i), static_cast<int64_t>(std::time(nullptr))});
    closed_tabs_save();
}

// The tab was removed: its group membership and state go.
- (void)p1TabRemoved:(WKWebView*)wv {
    using namespace horeyeus::hyp1;
    auto it = states().find((__bridge const void*)wv);
    if (it == states().end()) return;
    g_groups.unassign(it->second.id);
    states().erase(it);
}

- (void)p1ReopenClosedTab {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    std::optional<horeyeus::ClosedTab> ct = g_closed_tabs.pop();
    if (!ct) { impl->show_toast("No recently closed tabs"); return; }
    closed_tabs_save();
    [self p1ReopenEntry:*ct];
}

- (void)p1ReopenEntry:(const horeyeus::ClosedTab&)ct {
    auto* impl = self.impl;
    WKWebView* t = [self createTabWithUrl:horeyeus::hyp1::ns_of(ct.url) isolated:NO tor:NO];
    const size_t at = impl->index_of(t);
    if (t && at < impl->tabs.size()) {
        if (ct.pinned) [self setPinned:YES atIndex:static_cast<NSInteger>(at) announce:NO];
        else if (ct.index >= 0 && static_cast<size_t>(ct.index) < impl->tabs.size() && static_cast<size_t>(ct.index) != at)
            [self moveTabFrom:at to:static_cast<size_t>(ct.index) animate:NO];
    }
    impl->show_toast("REOPENED TAB: " + ct.url);
}

// [tabs] A45: "Recently closed" menu (last 10 entries) on the empty strip and the + button.
- (void)p1ShowRecentClosedMenu:(NSEvent*)event {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Recently closed"];
    NSMenu* sub = [[NSMenu alloc] initWithTitle:@"Recently closed"];
    const auto& items = g_closed_tabs.items();
    const size_t n = std::min(items.size(), horeyeus::uitabs::kRecentMenuEntries);
    for (size_t i = 0; i < n; ++i) {
        const horeyeus::ClosedTab c = items[i];
        NSMenuItem* mi = p1_add(sub, ns_of(horeyeus::uitabs::recent_label(c.title, c.url)), ^{ [self p1RestoreClosedEntry:c]; });
        mi.toolTip = ns_of(horeyeus::uitabs::tab_tooltip(c.title, c.url));
    }
    if (n == 0) {
        NSMenuItem* none = [[NSMenuItem alloc] initWithTitle:@"No recently closed tabs" action:nil keyEquivalent:@""];
        none.enabled = NO;
        [sub addItem:none];
    }
    sub.autoenablesItems = NO;
    NSMenuItem* head = [[NSMenuItem alloc] initWithTitle:@"Recently closed" action:nil keyEquivalent:@""];
    head.submenu = sub;
    [menu addItem:head];
    if (event) [NSMenu popUpContextMenu:menu withEvent:event forView:impl->tab_strip];
}

// Reopens one entry (found again by what identifies it: the list may have changed while the menu was open).
- (void)p1RestoreClosedEntry:(horeyeus::ClosedTab)want {
    using namespace horeyeus::hyp1;
    const auto& items = g_closed_tabs.items();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].url != want.url || items[i].closed_at != want.closed_at || items[i].index != want.index) continue;
        const horeyeus::ClosedTab ct = items[i];
        g_closed_tabs.remove_at(i);
        closed_tabs_save();
        [self p1ReopenEntry:ct];
        return;
    }
    self.impl->show_toast("That tab is no longer in the list.");
}

// A press on the empty part of the strip (kind 0 mouse down, 1 other button up, 2 right button). True = used up.
- (BOOL)p1StripMouse:(NSEvent*)event kind:(int)kind {
    auto* impl = self.impl;
    NSStackView* strip = impl->tab_strip;
    if (!strip || impl->tabs.empty()) return NO;
    NSView* hit = [strip hitTest:[strip.superview convertPoint:event.locationInWindow fromView:nil]];
    for (NSView* v = hit; v && v != strip; v = v.superview)
        if ([v isKindOfClass:[HoreyeusTabPill class]] || [v isKindOfClass:[NSButton class]]) return NO;
    if (kind == 0 && event.clickCount == 2) {
        [self createTabWithUrl:horeyeus::hyp1::ns_of(impl->config.new_tab_url()) isolated:NO tor:NO];
        return YES;
    }
    if (kind == 1 && event.buttonNumber == 2) {
        [self createTabWithUrl:horeyeus::hyp1::ns_of(impl->config.new_tab_url()) isolated:NO tor:NO];
        return YES;
    }
    if (kind == 2) { [self p1ShowRecentClosedMenu:event]; return YES; }
    return NO;
}

// Right click on the + button lists the recently closed tabs as well.
- (void)p1PlusRightClick:(NSClickGestureRecognizer*)g {
    [self p1ShowRecentClosedMenu:NSApp.currentEvent];
}
- (void)p1AttachPlusRightClick:(NSButton*)b {
    NSClickGestureRecognizer* g = [[NSClickGestureRecognizer alloc] initWithTarget:self action:@selector(p1PlusRightClick:)];
    g.buttonMask = 0x2;
    [b addGestureRecognizer:g];
}

// ---- dropped links and text on the strip (A96) ----
- (BOOL)p1CanTakeDrop:(id<NSDraggingInfo>)info {
    NSPasteboard* pb = [info draggingPasteboard];
    return [pb availableTypeFromArray:@[NSPasteboardTypeURL, NSPasteboardTypeString]] != nil;
}

- (BOOL)p1TabDrop:(id<NSDraggingInfo>)info {
    using namespace horeyeus;
    auto* impl = self.impl;
    NSPasteboard* pb = [info draggingPasteboard];
    NSString* raw = [pb stringForType:NSPasteboardTypeURL] ?: [pb stringForType:NSPasteboardTypeString];
    if (!raw.length) return NO;
    std::string data = hyp1::str_of(raw);
    if (data.size() > uitabs::kDropInputMaxBytes) data.resize(uitabs::kDropInputMaxBytes);
    const uitabs::DropAction act = uitabs::classify_drop(data);
    if (act.kind == uitabs::DropAction::Kind::None) return NO;
    const std::string target = act.kind == uitabs::DropAction::Kind::OpenUrl ? act.value : impl->config.search_url_for(hyp1::url_encode(act.value));
    NSStackView* strip = impl->tab_strip;
    const NSPoint pt = [strip convertPoint:[info draggingLocation] fromView:nil];
    for (size_t i = 0; i < impl->tab_pills.size() && i < impl->tabs.size(); ++i) {
        NSView* pill = impl->tab_pills[i];
        if (pill.hidden || !NSPointInRect(pt, pill.frame)) continue;
        if (i < impl->tab_goudp.size() && impl->tab_goudp[i]) break;  // a Driftline app tab keeps its page: the link opens beside it
        [self selectTabAtIndex:static_cast<NSInteger>(i)];
        NSURL* u = [NSURL URLWithString:hyp1::ns_of(target)];
        if (u) [impl->tabs[i] loadRequest:[NSURLRequest requestWithURL:u]];
        return YES;
    }
    [self createTabWithUrl:hyp1::ns_of(target) isolated:NO tor:NO];
    return YES;
}

// ---- tab pills: pending title of an unloaded tab (A76), tooltip (B51) ----
- (NSString*)p1TitleForView:(WKWebView*)wv {
    auto it = horeyeus::hyp1::states().find((__bridge const void*)wv);
    if (it == horeyeus::hyp1::states().end() || !(it->second.lazy || it->second.sleeping)) return nil;
    const std::string t = it->second.pending_title.empty() ? horeyeus::ui_life::lazy_tab_title(it->second.pending_url) : it->second.pending_title;
    return horeyeus::hyp1::ns_of(t);
}
- (NSString*)p1TooltipForView:(WKWebView*)wv title:(NSString*)title {
    return horeyeus::hyp1::ns_of(horeyeus::ui_gaps::tab_tooltip_dash(horeyeus::hyp1::str_of(title), [self p1AddressOfView:wv]));
}

// ---- tab groups (A55) ----
// Called at the end of rebuildTabStrip: collapsed groups hide their tabs, the first tab of a group gets a chip.
- (void)p1DecorateStrip {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    NSStackView* strip = impl->tab_strip;
    if (!strip || impl->tab_pills.size() != impl->tabs.size()) return;
    const size_t active = impl->active_index();
    for (size_t i = 0; i < impl->tabs.size(); ++i)
        if (impl->tab_pinned[i] && g_groups.group_of(state_of(impl->tabs[i]).id)) g_groups.unassign(state_of(impl->tabs[i]).id);
    std::set<int> met;
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        NSView* pill = impl->tab_pills[i];
        const std::optional<int> g = g_groups.group_of(state_of(impl->tabs[i]).id);
        if (!g) { pill.hidden = NO; continue; }
        const bool first = met.insert(*g).second;
        const bool collapsed = g_groups.collapsed(*g);
        pill.hidden = !horeyeus::uitabs::group_tab_visible(collapsed, first, i == active);
        if (!first) continue;
        const int gid = *g;
        const std::string label = horeyeus::fix3::chip_text(horeyeus::uitabs::group_chip_label(g_groups.name(gid)), collapsed);
        NSButton* chip = [NSButton buttonWithTitle:ns_of(label) target:nil action:nil];
        chip.bordered = NO;
        chip.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
        chip.contentTintColor = p1_group_color(g_groups.color_index(gid));
        chip.attributedTitle = [[NSAttributedString alloc] initWithString:ns_of(label) attributes:@{
            NSForegroundColorAttributeName: p1_group_color(g_groups.color_index(gid)),
            NSFontAttributeName: [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold]}];
        chip.toolTip = @"Collapse or expand this group";
        chip.translatesAutoresizingMaskIntoConstraints = NO;
        HoreyeusP1Act* act = [[HoreyeusP1Act alloc] init];
        act.block = ^{
            g_groups.set_collapsed(gid, !g_groups.collapsed(gid));
            [self rebuildTabStrip];
        };
        chip.target = act;
        chip.action = @selector(fire:);
        objc_setAssociatedObject(chip, "p1act", act, OBJC_ASSOCIATION_RETAIN_NONATOMIC);  // the button's target is not retained
        const NSUInteger at = [strip.arrangedSubviews indexOfObject:pill];
        if (at != NSNotFound) [strip insertArrangedSubview:chip atIndex:at];
    }
}

- (void)p1GroupAssign:(WKWebView*)wv group:(int)group {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    const size_t cur = impl->index_of(wv);
    if (cur >= impl->tabs.size() || impl->tab_pinned[cur]) return;
    const uint64_t id = state_of(wv).id;
    g_groups.assign(id, group);
    const std::optional<int> now = g_groups.group_of(id);
    if (!now || *now != group) return;  // the group is gone
    std::vector<size_t> others;
    for (size_t i = 0; i < impl->tabs.size(); ++i)
        if (i != cur && g_groups.group_of(state_of(impl->tabs[i]).id) == group) others.push_back(i);
    const size_t slot = horeyeus::uitabs::group_join_slot(cur, others);
    if (slot != cur && slot < impl->tabs.size()) [self moveTabFrom:cur to:slot animate:NO];
    else [self rebuildTabStrip];
}

- (void)p1GroupNewForView:(WKWebView*)wv {
    using namespace horeyeus::hyp1;
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = @"New group";
    a.informativeText = @"Group name";
    NSTextField* f = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 240, 24)];
    f.placeholderString = @"Group name";
    a.accessoryView = f;
    [a addButtonWithTitle:@"Create"];
    [a addButtonWithTitle:@"Cancel"];
    a.window.initialFirstResponder = f;
    if ([a runModal] != NSAlertFirstButtonReturn) return;
    const std::string name = horeyeus::uitabs::clean_group_name(str_of(f.stringValue));
    const int g = g_groups.create(name);
    if (g > 0) [self p1GroupAssign:wv group:g];
}

// ---- opening tabs without loading them (A76) ----
- (WKWebView*)p1OpenLazy:(NSString*)url {
    using namespace horeyeus::hyp1;
    auto* impl = self.impl;
    WKWebView* prev = impl->active_view();
    WKWebView* wv = [self makeWebViewIsolated:NO tor:NO];
    TabState& s = state_of(wv);
    s.lazy = true;
    s.pending_url = str_of(url);
    s.pending_title = horeyeus::ui_life::lazy_tab_title(s.pending_url);
    g_suppress_wake = true;
    [self addTabWithView:wv isolated:NO tor:NO];
    g_suppress_wake = false;
    const size_t back = prev ? impl->index_of(prev) : impl->tabs.size();
    if (back < impl->tabs.size()) [self selectTabAtIndex:static_cast<NSInteger>(back)];
    return wv;
}

// ---- start-up: restored tabs, first run, start page (init_ui calls this instead of its own block) ----
- (void)p1OpenInitialTabs:(const std::string&)initial_url start:(const std::string&)start_url reopen:(std::vector<std::string>*)reopen_out {
    using namespace horeyeus;
    auto* impl = self.impl;
    const bool first_run = !impl->config.beta.prompted;
    const std::string root = UserConfig::data_root_dir();
    if (!impl->config.restore_tabs) {  // with "reopen my tabs" off, no saved tab groups are left behind
        std::error_code gec;
        fs::remove(fs::path(root) / "open-tab-groups.txt", gec);
    }
    hyp1::closed_tabs_load(root, impl->config);
    hyp1::site_prefs_load(root);
    const std::vector<port::SavedTab> saved = initial_url.empty() ? port::load_open_session(impl->config, root) : std::vector<port::SavedTab>{};
    std::vector<std::string> reopen;
    for (const auto& t : saved) reopen.push_back(t.url);
    *reopen_out = reopen;
    if (!initial_url.empty()) {
        [self createTabWithUrl:hyp1::ns_of(start_url) isolated:NO tor:NO];
    } else if (!reopen.empty()) {
        // The tab that was selected at exit comes back selected; only that tab loads, the others load when first selected.
        const size_t want_sel = fix3::read_selected(port::open_tabs_path(root), reopen.size()).value_or(0);
        WKWebView* sel = nil;
        for (size_t i = 0; i < reopen.size(); ++i) {
            WKWebView* t = (i == want_sel) ? [self createTabWithUrl:hyp1::ns_of(reopen[i]) isolated:NO tor:NO]
                                           : [self p1OpenLazy:hyp1::ns_of(reopen[i])];
            if (i == want_sel) sel = t;
            if (t && saved[i].pinned) [self setPinned:YES atIndex:static_cast<NSInteger>(impl->index_of(t)) announce:NO];
        }
        const size_t at = sel ? impl->index_of(sel) : impl->tabs.size();
        if (at < impl->tabs.size()) [self selectTabAtIndex:static_cast<NSInteger>(at)];
    } else if (!first_run) {
        // Settings -> General "Open this page at start-up" replaces the home page (reopened tabs still win above).
        const std::string url = (!impl->config.startup_url.empty() && UserConfig::valid_startup_url(impl->config.startup_url)) ? impl->config.startup_url : start_url;
        [self createTabWithUrl:hyp1::ns_of(url) isolated:NO tor:NO];
    }
    // First run: only the onboarding page opens, so a fresh start is not busy.
    if (first_run) {
        WKWebView* prev = impl->active_view();
        [self createTabWithUrl:@"horeyeus://reskins/" isolated:NO tor:NO];
        if (!initial_url.empty() && prev) [self selectTabAtIndex:static_cast<NSInteger>(impl->index_of(prev))];
    }
}

// The AI choice opens by itself once per options revision (fix3 item 8), never on the first run.
- (void)p1MaybeAiOnboarding:(const std::vector<std::string>&)reopen {
    using namespace horeyeus;
    auto* impl = self.impl;
    if (!impl->config.beta.prompted) return;
    if (!fix3::ai_autoopen_due(ai::needs_onboarding(impl->config.ai_onboarded_version), impl->config.ai_autoopen_shown, ai::kOnboardingRevision) ||
        port::opens_page(reopen, "horeyeus://ai"))
        return;
    WKWebView* prev = impl->active_view();
    [self createTabWithUrl:@"horeyeus://ai/" isolated:NO tor:NO];
    if (prev) [self selectTabAtIndex:static_cast<NSInteger>(impl->index_of(prev))];
    impl->config.ai_autoopen_shown = ai::onboarding_done_value();
    impl->config.save();
}

// ---- clean exit: the open session (also unloaded tabs), the selected tab, the crash lock ----
- (void)p1SaveSessionAtExit {
    using namespace horeyeus;
    auto* impl = self.impl;
    std::vector<port::SavedTab> urls;
    size_t selected = 0;
    bool selected_known = false;
    const size_t active = impl->active_index();
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        const bool iso = i < impl->tab_isolated.size() && impl->tab_isolated[i];
        const bool tor = i < impl->tab_tor.size() && impl->tab_tor[i];
        const bool app = i < impl->tab_goudp.size() && impl->tab_goudp[i];
        const std::string u = [self p1AddressOfView:impl->tabs[i]];
        if (iso || tor || app || u.empty()) continue;
        if (i == active) { selected = urls.size(); selected_known = true; }
        urls.push_back({u, i < impl->tab_pinned.size() && impl->tab_pinned[i]});
    }
    port::save_open_session(impl->config, urls, UserConfig::data_root_dir());
    if (selected_known && urls.size() > 1)
        fix3::append_selected(port::open_tabs_path(UserConfig::data_root_dir()), selected);
    [self p1RecoveryEnd];
}

// ---- crash recovery (B92) ----
- (void)p1RecoveryWrite:(BOOL)force {
    using namespace horeyeus;
    auto* impl = self.impl;
    if (hyp1::lock_path_current.empty() || impl->config.tor_whole_browser) return;
    std::vector<ui_life::RecoveryTab> tabs;
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        if (impl->tab_isolated[i] || impl->tab_tor[i] || impl->tab_goudp[i]) continue;
        const std::string u = [self p1AddressOfView:impl->tabs[i]];
        if (!ui_life::closed_tab_address_ok(u)) continue;
        tabs.push_back({u, static_cast<bool>(impl->tab_pinned[i])});
    }
    const long long pid = static_cast<long long>(::getpid());
    const std::string text = ui_life::serialize_recovery_lock(pid, hyp1::proc_start(pid), tabs);
    if (!force && text == hyp1::lock_last_text) return;
    std::error_code ec;
    fs::create_directories(fs::path(hyp1::lock_path_current).parent_path(), ec);
    const std::string tmp = hyp1::lock_path_current + ".tmp";
    if (platform::write_private_file(tmp, text)) {
        fs::rename(tmp, hyp1::lock_path_current, ec);
        if (!ec) hyp1::lock_last_text = text;
        else fs::remove(tmp, ec);
    }
}

- (void)p1RecoveryEnd {
    if (horeyeus::hyp1::lock_path_current.empty()) return;
    std::error_code ec;
    fs::remove(horeyeus::hyp1::lock_path_current, ec);
    fs::remove(horeyeus::hyp1::lock_path_current + ".tmp", ec);
    horeyeus::hyp1::lock_path_current.clear();
}

- (void)p1RecoveryStart {
    using namespace horeyeus;
    auto* impl = self.impl;
    const std::string root = UserConfig::data_root_dir();
    const long long me = static_cast<long long>(::getpid());
    std::vector<ui_life::RecoveryTab> found;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const long long pid = ui_life::recovery_lock_pid(it->path().filename().string());
        if (pid <= 0 || pid == me) continue;
        std::error_code e2;
        if (!fs::is_regular_file(fs::symlink_status(it->path(), e2)) || e2 || fs::file_size(it->path(), e2) > (1u << 20)) continue;
        std::ifstream in(it->path(), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        const ui_life::RecoveryLock lock = ui_life::parse_recovery_lock(text);
        if (lock.valid && ui_life::lock_owner_alive(hyp1::pid_exists(pid), lock.start, hyp1::proc_start(pid))) continue;  // another window runs
        found.insert(found.end(), lock.tabs.begin(), lock.tabs.end());
        fs::remove(it->path(), e2);  // read once: whatever the answer, the addresses leave the disk now
    }
    if (!impl->config.tor_whole_browser) hyp1::lock_path_current = (fs::path(root) / ui_life::recovery_lock_name(me)).string();
    [self p1RecoveryWrite:YES];
    std::vector<std::string> open_urls;
    for (WKWebView* v : impl->tabs) open_urls.push_back(hyp1::str_of(v.URL.absoluteString));
    const std::vector<ui_life::RecoveryTab> offer = ui_life::recovery_to_offer(found, open_urls);
    if (offer.empty()) return;
    auto alive = impl->alive;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (!alive || !alive->load()) return;
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = hyp1::ns_of(ui_life::recovery_offer_text(offer.size()));
        [a addButtonWithTitle:@"Restore"];
        [a addButtonWithTitle:@"Not now"];
        [a beginSheetModalForWindow:impl->window completionHandler:^(NSModalResponse r) {
            if (r != NSAlertFirstButtonReturn || !alive->load()) return;
            bool first = true;
            for (const auto& t : offer) {
                WKWebView* nt = first ? [self createTabWithUrl:hyp1::ns_of(t.url) isolated:NO tor:NO] : [self p1OpenLazy:hyp1::ns_of(t.url)];
                if (nt && t.pinned) [self setPinned:YES atIndex:static_cast<NSInteger>(impl->index_of(nt)) announce:NO];
                first = false;
            }
            impl->show_toast("Restored " + std::to_string(offer.size()) + (offer.size() == 1 ? " tab" : " tabs"));
        }];
    });
}

// ---- timers: crash lock every 20 s, autosave and memory saver every 60 s ----
- (void)p1StartTimers {
    using namespace horeyeus;
    auto* impl = self.impl;
    [self p1RecoveryStart];
    auto alive = impl->alive;
    __weak HoreyeusBaseMacController* weak_self = self;
    [NSTimer scheduledTimerWithTimeInterval:20.0 repeats:YES block:^(NSTimer* t) {
        HoreyeusBaseMacController* me = weak_self;
        if (!alive || !alive->load() || !me) { [t invalidate]; return; }
        [me p1RecoveryWrite:NO];
    }];
    // [data] A59: crash-safe autosave once a minute (http/https tabs of normal tabs only), while ui_data::autosave_wanted(cfg).
    [NSTimer scheduledTimerWithTimeInterval:60.0 repeats:YES block:^(NSTimer* t) {
        HoreyeusBaseMacController* me = weak_self;
        if (!alive || !alive->load() || !me) { [t invalidate]; return; }
        auto* im = me.impl;
        if (!ui_data::autosave_wanted(im->config)) return;
        std::vector<SessionTab> tabs;
        for (size_t i = 0; i < im->tabs.size(); ++i) {
            if (im->tab_goudp[i]) continue;
            const std::string u = [me p1AddressOfView:im->tabs[i]];
            if (!ui_data::autosave_tab_storable(u, im->tab_isolated[i], im->tab_tor[i] || im->config.tor_whole_browser)) continue;
            if (!hyp1::session_url_ok(u)) continue;
            std::string title = hyp1::str_of(im->tabs[i].title);
            if (title.size() > 300) title.resize(300);
            tabs.push_back({u, title, static_cast<bool>(im->tab_pinned[i])});
        }
        autosave_session(hyp1::sessions_dir(), tabs);
    }];
    // Memory saver (Settings -> Browsing): background web tabs idle for the chosen time are unloaded.
    [NSTimer scheduledTimerWithTimeInterval:60.0 repeats:YES block:^(NSTimer* t) {
        HoreyeusBaseMacController* me = weak_self;
        if (!alive || !alive->load() || !me) { [t invalidate]; return; }
        auto* im = me.impl;
        const int64_t now = hyp1::memory_saver_now();
        const int minutes = im->config.unload_idle_tabs_minutes;
        std::vector<port::TabActivity> acts;
        std::vector<WKWebView*> by_id;  // TabActivity::id - 1
        WKWebView* cur = im->active_view();
        for (size_t i = 0; i < im->tabs.size(); ++i) {
            WKWebView* v = im->tabs[i];
            hyp1::TabState& ex = hyp1::state_of(v);
            if (v == cur) ex.last_active = now;
            if (!UserConfig::valid_unload_idle_minutes(minutes) || minutes <= 0) continue;
            const std::string u = hyp1::str_of(v.URL.absoluteString);
            // Never: goudp:// tabs, isolated and Tor tabs, built-in pages, a page that is loading or the split-screen pane.
            if (im->tab_goudp[i] || im->tab_isolated[i] || im->tab_tor[i] || !(u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0) ||
                v == im->split_view || v.loading)
                continue;
            port::TabActivity a;
            a.id = by_id.size() + 1;
            a.last_active = ex.last_active;
            a.pinned = im->tab_pinned[i];
            a.playing_audio = [im->playing_views containsObject:v];
            a.loaded = !(ex.sleeping || ex.lazy);
            a.is_current = v == cur;
            acts.push_back(a);
            by_id.push_back(v);
        }
        for (uint64_t id : port::tabs_to_unload(acts, now, minutes)) {
            if (id == 0 || id > by_id.size()) continue;
            __weak WKWebView* weak = by_id[id - 1];
            [by_id[id - 1] evaluateJavaScript:hyp1::ns_of(hyp1::memory_saver_unsaved_js()) completionHandler:^(id result, NSError* err) {
                WKWebView* v = weak;
                HoreyeusBaseMacController* me2 = weak_self;
                if (!v || !me2 || !alive->load()) return;
                if ([result isKindOfClass:[NSNumber class]] && [result boolValue]) return;  // typed-in text stays loaded
                auto* im2 = me2.impl;
                const size_t at = im2->index_of(v);
                if (at >= im2->tabs.size() || v == im2->active_view() || v == im2->split_view || im2->tab_pinned[at] || v.loading ||
                    [im2->playing_views containsObject:v])
                    return;
                [me2 p1PutToSleep:v];
            }];
        }
    }];
}

// ---- closing the window with several tabs (Settings: confirm closing many tabs) ----
- (BOOL)windowShouldClose:(NSWindow*)sender {
    auto* impl = self.impl;
    static BOOL asking = NO;
    if (asking || !impl->config.confirm_close_tabs || impl->config.restore_tabs || impl->tabs.size() < 2) return YES;
    asking = YES;
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = horeyeus::hyp1::ns_of("Close " + std::to_string(impl->tabs.size()) + " tabs?");
    a.showsSuppressionButton = YES;
    a.suppressionButton.title = @"Don't ask again";
    [a addButtonWithTitle:@"Cancel"];
    [a addButtonWithTitle:@"Close tabs"];
    const NSModalResponse r = [a runModal];
    const BOOL never = a.suppressionButton.state == NSControlStateValueOn;
    asking = NO;
    if (r != NSAlertSecondButtonReturn) return NO;  // cancelled: keep the window
    if (never) { impl->config.confirm_close_tabs = false; impl->config.save(); }
    return YES;
}

// ---- camera and microphone requests of web pages (permission-request, A66) ----
// A stored site choice decides; otherwise one question per request (at most 6 waiting), optionally remembered in Site settings.
// Isolated tabs ask every time and remember nothing; Tor, Driftline and built-in pages never get the devices.
// Notifications and location have no WKWebView delegate on macOS: they stay with the system (LINUX-ONLY here).
- (void)webView:(WKWebView*)webView requestMediaCapturePermissionForOrigin:(WKSecurityOrigin*)origin initiatedByFrame:(WKFrameInfo*)frame
           type:(WKMediaCaptureType)type decisionHandler:(void (^)(WKPermissionDecision decision))decisionHandler API_AVAILABLE(macos(12.0)) {
    using namespace horeyeus;
    auto* impl = self.impl;
    const std::string scheme = hyp1::str_of(origin.protocol);
    if (scheme != "http" && scheme != "https") { decisionHandler(WKPermissionDecisionPrompt); return; }  // built-in pages: WebKit's default
    const size_t at = impl->index_of(webView);
    std::string host = hyp1::str_of(origin.host);
    host = SitePrefs::host_of(scheme + "://" + host + "/");
    const bool private_tab = at >= impl->tabs.size() || impl->tab_tor[at] || impl->tab_goudp[at] || impl->config.tor_whole_browser;
    std::vector<std::string> kinds;
    std::string what;
    if (type == WKMediaCaptureTypeCamera) { kinds = {"camera"}; what = "use your camera"; }
    else if (type == WKMediaCaptureTypeMicrophone) { kinds = {"microphone"}; what = "use your microphone"; }
    else { kinds = {"camera", "microphone"}; what = "use your camera and microphone"; }
    if (private_tab || host.empty()) { decisionHandler(WKPermissionDecisionDeny); return; }
    const bool store = !impl->tab_isolated[at];
    bool any_block = false, all_allow = store;
    if (store) {
        for (const auto& k : kinds) {
            const Perm p = hyp1::g_site_prefs.permission(host, k);
            if (p == Perm::Block) any_block = true;
            if (p != Perm::Allow) all_allow = false;
        }
    }
    if (any_block) { decisionHandler(WKPermissionDecisionDeny); return; }
    if (all_allow) { decisionHandler(WKPermissionDecisionGrant); return; }
    static int waiting = 0;
    if (waiting >= 6 || !impl->window) { decisionHandler(WKPermissionDecisionDeny); return; }
    ++waiting;
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = hyp1::ns_of(host + " wants to " + what);
    [a addButtonWithTitle:@"Allow"];
    [a addButtonWithTitle:@"Block"];
    if (store) {
        a.showsSuppressionButton = YES;
        a.suppressionButton.title = @"Remember this choice for this site";
        a.suppressionButton.state = NSControlStateValueOn;
    }
    auto alive = impl->alive;
    [a beginSheetModalForWindow:impl->window completionHandler:^(NSModalResponse r) {
        --waiting;
        const bool allow = r == NSAlertFirstButtonReturn;
        if (alive && alive->load() && store && a.suppressionButton.state == NSControlStateValueOn) {
            for (const auto& k : kinds) hyp1::g_site_prefs.set_permission(host, k, allow ? Perm::Allow : Perm::Block);
            hyp1::site_prefs_save();
        }
        decisionHandler(allow ? WKPermissionDecisionGrant : WKPermissionDecisionDeny);
    }];
}

// ---- link hover bar (A31) ----
// A small label at the bottom left of the pages; it shows the address of the link under the pointer.
- (void)p1AddLinkBar {
    auto* impl = self.impl;
    if (!impl->tab_view || impl->link_bar) return;
    NSTextField* bar = [NSTextField labelWithString:@""];
    bar.translatesAutoresizingMaskIntoConstraints = NO;
    bar.font = [NSFont systemFontOfSize:11];
    bar.textColor = [NSColor labelColor];
    bar.lineBreakMode = NSLineBreakByTruncatingMiddle;
    bar.maximumNumberOfLines = 1;
    bar.wantsLayer = YES;
    bar.layer.cornerRadius = 4;
    bar.layer.backgroundColor = [[NSColor windowBackgroundColor] colorWithAlphaComponent:0.94].CGColor;
    bar.hidden = YES;
    [impl->tab_view addSubview:bar positioned:NSWindowAbove relativeTo:nil];
    [NSLayoutConstraint activateConstraints:@[
        [bar.leadingAnchor constraintEqualToAnchor:impl->tab_view.leadingAnchor],
        [bar.bottomAnchor constraintEqualToAnchor:impl->tab_view.bottomAnchor],
        [bar.trailingAnchor constraintLessThanOrEqualToAnchor:impl->tab_view.trailingAnchor constant:-40],
    ]];
    impl->link_bar = bar;
}

- (void)p1LinkHover:(WKWebView*)wv href:(const std::string&)href {
    auto* impl = self.impl;
    if ([wv isKindOfClass:[HoreyeusP1WebView class]]) ((HoreyeusP1WebView*)wv).hoverHref = href.empty() ? nil : horeyeus::hyp1::ns_of(href);
    if (wv != impl->active_view() || !impl->link_bar) return;
    const std::string text = href.empty() ? std::string() : horeyeus::link_hover_text(href);
    impl->link_bar.stringValue = horeyeus::hyp1::ns_of(text);
    impl->link_bar.hidden = text.empty();
}

@end
