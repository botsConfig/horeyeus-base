// port_mac_part2.inc: macOS port of the 2.7.0 Linux-only features, part 2 (tabs, keys, suggestions, data, life, save, gaps).
// Objective-C++ (ARC). Included from browser_ui_macos.mm at four places; PORT_MAC_P2_SECTION picks the piece:
//   0  global scope, after the other #includes: headers and the small block helper class
//   1  inside namespace horeyeus, right before `struct BrowserApp::Impl`: shared state and pure helpers (namespace p2)
//   2  inside `struct BrowserApp::Impl` (at its end): member functions
//   3  global scope, right after the HoreyeusBaseMacController @interface: the (Part2) category declaration
//   4  global scope, after the controller @implementation: the (Part2) category implementation
// The logic stays in the shared headers (ui_tabs / ui_gaps / ui_sugg / ui_keys / ui_data / ui_fix3 / ui_save ...); this file
// only wires it to WKWebView and AppKit, with the Linux function names where there is a Linux counterpart.
#ifndef PORT_MAC_P2_SECTION
#error "port_mac_part2.inc must be included with PORT_MAC_P2_SECTION defined"
#endif

// ==================================================================================================================
#if PORT_MAC_P2_SECTION == 0

#include "ui_tabs.hpp"
#include "ui_gaps.hpp"
#include "ui_sugg.hpp"
#include "ui_keys.hpp"
#include "ui_data.hpp"
#include "ui_fix3.hpp"
#include "ui_save.hpp"
#include "search_keywords.hpp"
#include "site_prefs.hpp"
#include "closed_tabs_store.hpp"
#include "content_scripts.hpp"
#include "tab_groups.hpp"
#include "tools_pages.hpp"
#include <optional>

// The quick find palette is in tab-search mode (Cmd+Shift+E): set by -p2ToggleTabSearch, cleared by -closePalette.
static BOOL gP2TabSearch = NO;

// A button / menu target that runs a block (toast action button).
@interface HoreyeusP2Block : NSObject
@property (nonatomic, copy) void (^block)(void);
- (void)fire:(id)sender;
@end

@implementation HoreyeusP2Block
- (void)fire:(id)sender {
    void (^b)(void) = self.block;
    if (b) b();
}
@end

// ==================================================================================================================
#elif PORT_MAC_P2_SECTION == 1

// ---- CROSS-PART DECLARATIONS -------------------------------------------------------------------------------------
// Names that Linux defines in browser_ui.cpp outside part 2 and that the other mac parts port with the same names.
// MERGER: delete each line whose definition already comes earlier in this file (parts 0 / 1); keep nothing twice.
//   part 0: g_site_prefs, site_prefs_save, g_closed_tabs, closed_tab_storable, closed_tabs_save, keyword_key_for_host,
//           Impl::life_recovery_end (called in applicationWillTerminate)
//   part 1: Impl::tab_groups_ (TabGroups), Impl::tab_groups_refresh() (called from tab_groups_load)
extern SitePrefs g_site_prefs;                                                                  // defined in part 0
void site_prefs_save();                                                                         // defined in part 0
extern ClosedTabsStore g_closed_tabs;                                                           // defined in part 0
bool closed_tab_storable(const std::string& uri, bool isolated, bool tor);                      // defined in part 0
void closed_tabs_save();                                                                        // defined in part 0
std::string keyword_key_for_host(const std::string& host, const std::vector<SearchKeyword>& existing);  // defined in part 0

namespace p2 {

inline bool is_web_uri(const std::string& u) { return u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0; }

// Only ordinary web and file pages show their source (built-in pages hold passwords and chats).
constexpr size_t kSourceCap = 5u * 1024u * 1024u;
inline bool source_viewable(const std::string& url) {
    return url.size() < 2048 && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("file://", 0) == 0);
}
// View source: the text of the last page asked for. Memory only, replaced by the next request (served as horeyeus://source/).
inline std::string g_source_url, g_source_text;

inline int64_t now_ms() {
    return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Element picker ("Hide element" action): one view may post hide-element: for a few minutes after the picker was started.
// The bridge handler for "hide-element:" (part 3) calls picker_take(view) and drops the message when it returns false.
inline const void* g_picker_view = nullptr;
inline int64_t g_picker_until_ms = 0;
inline void picker_start(const void* view) { g_picker_view = view; g_picker_until_ms = now_ms() + 120000; }
inline bool picker_take(const void* view) {
    if (!view || view != g_picker_view || g_picker_until_ms == 0 || now_ms() > g_picker_until_ms) return false;
    g_picker_until_ms = 0;  // one click per start
    return true;
}

// Live numbers of the running downloads (total size and speed), for the downloads page. Memory only.
inline DownloadLiveMap g_download_live;
inline std::map<uint64_t, std::pair<int64_t, uint64_t>> g_download_sample;  // id -> time (ms) and bytes of the last sample
inline std::set<uint64_t> g_download_private;                                // downloads of isolated or Tor tabs
inline void download_live_forget(uint64_t id) { g_download_live.erase(id); g_download_sample.erase(id); }
inline void download_live_update(uint64_t id, uint64_t bytes, uint64_t total_units, double fraction) {
    DownloadLive& live = g_download_live[id];
    if (total_units > 0) live.total = total_units;
    else if (live.total == 0 && fraction > 0.01 && fraction < 1.0) live.total = static_cast<uint64_t>(static_cast<double>(bytes) / fraction);
    const int64_t t = now_ms();
    auto& smp = g_download_sample[id];
    if (smp.first == 0) smp = {t, bytes};
    else if (t - smp.first >= 500) {
        const double inst = static_cast<double>(bytes - smp.second) * 1000.0 / static_cast<double>(t - smp.first);
        live.speed = live.speed > 0 ? live.speed * 0.6 + inst * 0.4 : inst;
        smp = {t, bytes};
    }
}

// [data] B50 / [save] B91: open a finished download, or show it in Finder. Programs and scripts are never opened from here.
inline void open_download(const std::string& path, bool reveal) {
    if (path.empty()) return;
    NSString* p = [NSString stringWithUTF8String:path.c_str()];
    if (!p) return;
    NSURL* u = [NSURL fileURLWithPath:p];
    if (reveal || !ui_gaps::download_openable(fs::path(path).filename().string())) {
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[u]];
        return;
    }
    [[NSWorkspace sharedWorkspace] openURL:u];
}

// A desktop notification (file name only) for a finished download while the window is not in front. NSUserNotification is
// looked up by name at run time: it is deprecated, and nothing here may stop the build or the app if it is gone.
inline void notify_download(const std::string& file_name) {
    const NoticeText n = download_notice_text(file_name);
    Class cNote = NSClassFromString(@"NSUserNotification");
    Class cCenter = NSClassFromString(@"NSUserNotificationCenter");
    if (!cNote || !cCenter) { [NSApp requestUserAttention:NSInformationalRequest]; return; }
    id note = [[cNote alloc] init];
    [note setValue:[NSString stringWithUTF8String:n.summary.c_str()] forKey:@"title"];
    [note setValue:[NSString stringWithUTF8String:n.body.c_str()] forKey:@"informativeText"];
    id center = [cCenter performSelector:NSSelectorFromString(@"defaultUserNotificationCenter")];
    if (center) [center performSelector:NSSelectorFromString(@"deliverNotification:") withObject:note];
}

// [sugg] A97 / A35: a typed "keyword words" or bookmark keyword becomes the address it stands for. `expanded` tells whether it did.
inline std::string expand_typed(const std::string& raw, const UserConfig& cfg, const BookmarkManager& bm, bool& expanded) {
    expanded = false;
    const std::optional<std::string> kw = expand_keyword(parse_keywords(cfg.search_keywords), raw);
    if (kw) { expanded = true; return *kw; }
    // A bookmark keyword counts only on an exact first-word match and after the search keywords.
    const std::optional<std::string> bk = bm.expand_keyword(raw);
    if (bk) { expanded = true; return normalize_browser_input(*bk, cfg); }
    return raw;
}

// ---- toast with an action button (Linux show_status_toast_action) --------------------------------------------------
// The button lives inside the existing toast label (created once); a plain toast hides it again.
inline NSButton* g_toast_btn = nil;
inline HoreyeusP2Block* g_toast_target = nil;
inline unsigned long long g_toast_gen = 0;
inline void toast_action_hide() {
    ++g_toast_gen;
    if (g_toast_btn) g_toast_btn.hidden = YES;
}
inline void toast_action_show(NSTextField* label, const std::string& action_label, std::function<void()> fn, int duration_ms) {
    if (!label || !fn) return;
    if (!g_toast_btn) {
        g_toast_target = [[HoreyeusP2Block alloc] init];
        g_toast_btn = [NSButton buttonWithTitle:@"" target:g_toast_target action:@selector(fire:)];
        g_toast_btn.bezelStyle = NSBezelStyleInline;
        g_toast_btn.controlSize = NSControlSizeSmall;
        g_toast_btn.translatesAutoresizingMaskIntoConstraints = NO;
        [label addSubview:g_toast_btn];
        [NSLayoutConstraint activateConstraints:@[
            [g_toast_btn.trailingAnchor constraintEqualToAnchor:label.trailingAnchor constant:-4],
            [g_toast_btn.centerYAnchor constraintEqualToAnchor:label.centerYAnchor],
        ]];
    }
    NSString* title = [NSString stringWithUTF8String:action_label.c_str()];
    g_toast_btn.title = title ?: @"OK";
    std::function<void()> run = std::move(fn);
    g_toast_target.block = ^{
        toast_action_hide();
        if (run) run();
    };
    g_toast_btn.hidden = NO;
    const unsigned long long gen = ++g_toast_gen;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(std::max(1, duration_ms)) * static_cast<int64_t>(NSEC_PER_MSEC)),
                   dispatch_get_main_queue(), ^{
        if (gen == g_toast_gen && g_toast_btn) g_toast_btn.hidden = YES;
    });
}

// ---- page scripts: evaluate and hand back the result as text / bool ------------------------------------------------
// The view is not touched after the app is gone (alive flag), the same rule as the other async callbacks.
inline void eval_js_text(WKWebView* wv, const std::string& js, std::shared_ptr<std::atomic<bool>> alive,
                         std::function<void(bool has_value, std::string text)> done) {
    NSString* src = [NSString stringWithUTF8String:js.c_str()];
    if (!wv || !src) { if (done) done(false, std::string()); return; }
    [wv evaluateJavaScript:src completionHandler:^(id result, NSError* error) {
        if (!alive || !alive->load()) return;
        bool has = false;
        std::string text;
        if (!error && [result isKindOfClass:[NSString class]]) { has = true; text = std::string(((NSString*)result).UTF8String ?: ""); }
        else if (!error && [result isKindOfClass:[NSNumber class]]) { has = true; text = std::string(((NSNumber*)result).stringValue.UTF8String ?: ""); }
        if (done) done(has, text);
    }];
}
inline void eval_js_bool(WKWebView* wv, const std::string& js, std::shared_ptr<std::atomic<bool>> alive, std::function<void(bool)> done) {
    NSString* src = [NSString stringWithUTF8String:js.c_str()];
    if (!wv || !src) { if (done) done(false); return; }
    [wv evaluateJavaScript:src completionHandler:^(id result, NSError* error) {
        if (!alive || !alive->load()) return;
        const bool yes = !error && [result isKindOfClass:[NSNumber class]] && [(NSNumber*)result boolValue];
        if (done) done(yes);
    }];
}

// ---- reading list offline copies -----------------------------------------------------------------------------------
// Removes an offline copy that lies inside `dir` (never anything else).
inline void delete_offline_copy(const std::string& dir, const std::string& path) {
    std::error_code ec;
    const fs::path base = fs::weakly_canonical(fs::path(dir), ec);
    const fs::path file = fs::weakly_canonical(fs::path(path), ec);
    if (ec || base.empty() || file.empty()) return;
    const std::string b = base.string(), f = file.string();
    if (f.size() <= b.size() || f.compare(0, b.size(), b) != 0 || f[b.size()] != '/') return;
    fs::remove(file, ec);
}

}  // namespace p2

// ==================================================================================================================
#elif PORT_MAC_P2_SECTION == 2

    // ==================== PORT PART 2 (2.7.0): MEMBER FUNCTIONS ====================
    // A tab has no id of its own on macOS: the address of its web view stands for it (stable while the tab lives).
    uint64_t p2_tab_id(size_t i) const {
        return i < tabs.size() ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>((__bridge const void*)tabs[i])) : 0;
    }
    // The shown tab is isolated, Tor, a Driftline app, or the whole browser runs over Tor.
    bool p2_tab_private(size_t i) const {
        return config.tor_whole_browser || (i < tab_isolated.size() && tab_isolated[i]) || (i < tab_tor.size() && tab_tor[i]);
    }
    bool p2_tab_saveable(size_t i) const {
        if (i >= tabs.size() || p2_tab_private(i) || (i < tab_goudp.size() && tab_goudp[i])) return false;
        NSString* u = tabs[i].URL.absoluteString;
        return u && port::reopenable_url(std::string(u.UTF8String ?: ""));
    }

    // [sugg] A97 / B83 / B86: what is typed in the address bar. Search keywords and bookmark keywords expand first; the rest
    // is the usual address / search handling (navigate_typed_core). After ONE plain word went to the search engine the
    // user is asked whether a machine of that name on the local network was meant (nothing opens until the button is pressed).
    void navigate_typed(const std::string& raw_in) {
        bool expanded = false;
        const std::string raw = p2::expand_typed(raw_in, config, bookmarks, expanded);
        navigate_typed_core(raw);
        if (!expanded) p2_offer_intranet(raw_in, normalize_input_url(raw_in, config));
    }
    void p2_offer_intranet(const std::string& raw_input, const std::string& url) {
        if (tabs.empty() || p2_tab_private(active_index())) return;
        const auto cand = sugg_intranet_offer(raw_input, url, config.search_url_for(url_encode(sugg_trim(raw_input))));
        if (!cand || cand->size() <= 7) return;
        auto guard = alive;
        const std::string target = cand->substr(7);  // "router/" is the typed form of http://router/ (a bare http://router/ would be searched)
        show_toast_action("Did you mean " + *cand + " ?", "Open", [this, guard, target]() {
            if (guard && guard->load()) navigate_typed(target);
        }, 15000);
    }

    // [data] B94: toast with an action button. The message is shown the usual way; the button is placed after it (same queue).
    void show_toast_action(const std::string& msg, const std::string& action_label, std::function<void()> action, int duration_ms = 7500) {
        if (!toast_label || !action) { show_toast(msg); return; }
        show_toast(msg);
        NSTextField* label = toast_label;
        auto guard = alive;
        std::function<void()> fn = std::move(action);
        const std::string lbl = action_label;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!guard || !guard->load()) return;
            p2::toast_action_show(label, lbl, fn, duration_ms);
        });
    }
    // [data] B94: the "Undo" action of the bookmark-removed toast.
    void undo_bookmark_removal() {
        if (!bookmarks.restore_last_removed()) { show_toast("NOTHING TO RESTORE"); return; }
        bookmarks_changed();
        for (WKWebView* wv : tabs)
            if ([wv.URL.scheme isEqualToString:@"horeyeus"] && [wv.URL.host isEqualToString:@"bookmarks"]) [wv reload];
        show_toast("BOOKMARK RESTORED");
    }

    // [data] bookmarks bar modes: always / new_tab_only (start page or empty new tab) / never.
    bool p2_bookmarks_bar_wanted() const {
        const std::string mode = config.bookmarks_bar_mode_effective();
        if (mode == "always") return true;
        if (mode != "new_tab_only" || tabs.empty()) return false;
        WKWebView* wv = tabs[active_index()];
        const std::string u = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        return u.empty() || u == "about:blank" || u.rfind("horeyeus://home", 0) == 0 || u == config.new_tab_url();
    }
    // new_tab_only follows the shown page: show or hide the row without rebuilding it unless it appears.
    void p2_sync_bookmarks_bar() {
        if (!bm_h || !bm_bar || config.bookmarks_bar_mode_effective() != "new_tab_only") return;
        const bool show = p2_bookmarks_bar_wanted() && !in_media_fs;
        if (show == !bm_bar.hidden) return;
        apply_bookmarks_bar();
    }

    // [tabs] A55: tab groups are written next to the saved session (same file rules: only when "reopen my tabs" is on, never in
    // whole-browser Tor mode, never a private, Tor or Driftline tab), by position in the order the session is read back.
    // Uses tab_groups_ / tab_groups_refresh() of part 1.
    void tab_groups_save() {
        const fs::path path = fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt";
        std::error_code ec;
        std::vector<uitabs::SessionTabInfo> strip;
        for (size_t i = 0; i < tabs.size(); ++i)
            strip.push_back({p2_tab_id(i), i < tab_pinned.size() && tab_pinned[i], p2_tab_saveable(i)});
        const std::string text = tab_groups_.serialize_by_position(uitabs::session_order(strip));
        if (!config.restore_tabs || config.tor_whole_browser || text.find("\nt ") == std::string::npos) {
            fs::remove(path, ec);
            return;
        }
        {
            std::ofstream create(path, std::ios::binary | std::ios::trunc);  // created, then closed to restrict it
        }
        fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    }
    void tab_groups_load(const std::vector<uint64_t>& new_tab_ids_in_session_order) {
        if (!config.restore_tabs || config.tor_whole_browser) return;
        std::ifstream in(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", std::ios::binary);
        if (!in) return;
        std::string text(65536, '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(in.gcount()));
        tab_groups_ = TabGroups::parse_by_position(text, new_tab_ids_in_session_order);
        tab_groups_refresh();
    }

    // Per-site zoom memory: a page of a remembered site shows at its own zoom (never for isolated or Tor tabs, never for
    // built-in pages). `zoom` is the page zoom before the interface scale, as Linux keeps it in the tab.
    void p2_apply_site_zoom(WKWebView* wv, size_t i) {
        if (!wv || p2_tab_private(i)) return;
        const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        const std::string host = SitePrefs::host_of(url);
        if (host.empty()) return;
        if (const auto z = g_site_prefs.zoom(host)) wv.pageZoom = std::clamp(*z, 0.5, 2.5) * config.ui_scale;
    }
    void p2_apply_site_zooms() {
        for (size_t i = 0; i < tabs.size(); ++i) p2_apply_site_zoom(tabs[i], i);
    }

    // [life] A76 / B92: the session file written at exit; the selected tab is one extra line (fix3 item 4).
    void p2_save_session_extras() {
        std::vector<uitabs::SessionTabInfo> strip;
        for (size_t i = 0; i < tabs.size(); ++i)
            strip.push_back({p2_tab_id(i), i < tab_pinned.size() && tab_pinned[i], p2_tab_saveable(i)});
        if (!tabs.empty())
            if (const auto at = fix3::selected_position(uitabs::session_order(strip), p2_tab_id(active_index())))
                fix3::append_selected(port::open_tabs_path(UserConfig::data_root_dir()), *at);
        tab_groups_save();
    }
    // Closing the window with tabs in it: they can come back together (Reopen closed window).
    void p2_push_closed_window() {
        std::vector<ClosedTab> win;
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < tabs.size(); ++i) {
            NSString* u = tabs[i].URL.absoluteString;
            const std::string url = u ? std::string(u.UTF8String ?: "") : std::string();
            if (!closed_tab_storable(url, i < tab_isolated.size() && tab_isolated[i], (i < tab_tor.size() && tab_tor[i]) || config.tor_whole_browser) ||
                (i < tab_goudp.size() && tab_goudp[i]))
                continue;
            std::string title = tabs[i].title ? std::string(tabs[i].title.UTF8String ?: "") : std::string();
            win.push_back({url, title == "New Tab" ? std::string() : title, i < tab_pinned.size() && tab_pinned[i], static_cast<int>(i), now});
        }
        if (!win.empty()) g_closed_tabs.push_window(std::move(win));
        closed_tabs_save();  // writes the list only while restore_tabs is on; otherwise removes the file at a clean exit
    }

// ==================================================================================================================
#elif PORT_MAC_P2_SECTION == 3

// Methods of the main implementation that the Part2 category calls (declared here only; no @implementation of this category).
@interface HoreyeusBaseMacController (P2Used)
- (void)togglePalette;
- (void)closePalette;
- (void)paletteRefill;
- (void)selectTabAtIndex:(NSInteger)idx;
- (void)rebuildTabStrip;
- (void)openPageTab:(NSString*)url reusing:(NSArray<NSString*>*)prefixes;
- (void)moveTabFrom:(size_t)from to:(size_t)to animate:(BOOL)animate;
- (void)printPage;
- (void)onReload:(id)sender;
- (void)showSuggestions:(BOOL)show;
- (WKWebView*)createTabWithUrl:(NSString*)urlStr isolated:(BOOL)iso tor:(BOOL)useTor;
- (NSInteger)indexOfTabView:(WKWebView*)wv;
@end

// Part 2 of the 2.7.0 port: tab hover card, tab search, address bar keys, downloads, saving pages, extra actions.
@interface HoreyeusBaseMacController (Part2)
- (BOOL)p2RunAction:(const std::string&)action;
- (NSInteger)p2OpenTab:(NSString*)url select:(BOOL)select;
- (void)p2ToggleTabSearch;
- (BOOL)p2TabSearchRefill;
- (void)p2HoverArm:(NSButton*)tabButton;
- (void)p2HoverHide;
- (void)p2HoverShow;
- (BOOL)p2HandleUrlKey:(NSEvent*)event;
- (void)p2ApplyZoomDelta:(double)delta;
- (void)p2AfterCommit:(WKWebView*)wv;
- (void)p2DecideDestination:(WKDownload*)download name:(NSString*)name completion:(void (^)(NSURL*))completion;
- (void)p2DownloadFinished:(const std::string&)dest name:(const std::string&)name downloadId:(uint64_t)did;
- (void)p2SavePage:(BOOL)pdf;
- (void)p2SaveOffline;
- (void)p2ViewSource;
- (void)p2AddSearchKeyword;
@end

// ==================================================================================================================
#elif PORT_MAC_P2_SECTION == 4

// ==================== PORT PART 2: CONTROLLER CATEGORY ====================
// Tab hover card: kept in file statics (a category cannot add instance variables).
static NSPopover* gP2HoverPop = nil;
static NSTimer* gP2HoverTimer = nil;
static __weak NSButton* gP2HoverButton = nil;
static NSMapTable<WKWebView*, NSImage*>* gP2Thumbs = nil;       // page pictures, weak keys, memory only
static NSMapTable<WKWebView*, NSDate*>* gP2ThumbDates = nil;

@implementation HoreyeusBaseMacController (Part2)

// ---------------------------------------------------------------- actions
// Returns YES when the action is one of the 2.7.0 actions handled here (called first from runAction:).
- (BOOL)p2RunAction:(const std::string&)action {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    const size_t cur = impl->tabs.empty() ? 0 : impl->active_index();
    const std::string curUrl = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    const bool priv = impl->p2_tab_private(cur);
    const bool goudp = cur < impl->tab_goudp.size() && impl->tab_goudp[cur] != nil;
    auto alive = impl->alive;

    if (action == "tab_search") { [self p2ToggleTabSearch]; return YES; }
    if (action == "new_window") {
        // Another window with one home tab, started the way a torn-off tab is (a new process).
        const std::string url = impl->config.homepage.empty() ? std::string("horeyeus://home/") : impl->config.homepage;
        const std::string exe = (horeyeus::platform::executable_dir() / "horeyeus-base").string();
        NSString* exePath = [NSString stringWithUTF8String:exe.c_str()];
        NSString* arg = [NSString stringWithUTF8String:url.c_str()];
        BOOL started = NO;
        if (exePath && arg && [[NSFileManager defaultManager] isExecutableFileAtPath:exePath]) {
            NSTask* task = [[NSTask alloc] init];
            task.executableURL = [NSURL fileURLWithPath:exePath];
            task.arguments = @[arg];
            NSError* err = nil;
            started = [task launchAndReturnError:&err];
        }
        if (!started) impl->show_toast("Could not open a new window.");
        return YES;
    }
    if (action == "reopen_window") {
        std::optional<std::vector<horeyeus::ClosedTab>> w = horeyeus::g_closed_tabs.pop_window();
        if (!w) { impl->show_toast("No closed window to reopen."); return YES; }
        horeyeus::closed_tabs_save();
        std::vector<horeyeus::ClosedTab> sorted = *w;
        std::stable_sort(sorted.begin(), sorted.end(), [](const horeyeus::ClosedTab& a, const horeyeus::ClosedTab& b) { return a.index < b.index; });
        bool first = true;
        for (const auto& ct : sorted) {
            NSString* u = [NSString stringWithUTF8String:ct.url.c_str()];
            if (!u) continue;
            const NSInteger at = [self p2OpenTab:u select:first];
            if (ct.pinned && at >= 0) [self setPinned:YES atIndex:at announce:NO];
            first = false;
        }
        impl->show_toast("REOPENED WINDOW: " + std::to_string(sorted.size()) + " tab(s)");
        return YES;
    }
    if (action == "close_window" || action == "quit_app") {  // the same as the close button
        if (impl->window) [impl->window performClose:nil];
        return YES;
    }
    if (action == "move_tab_right" || action == "move_tab_left") {
        // One slot along the strip; the pinned group keeps its border.
        const size_t n = impl->tabs.size();
        const bool right = action == "move_tab_right";
        if (cur < n && (right ? cur + 1 < n : cur > 0)) {
            const size_t target = horeyeus::chrome::clamp_drop_slot(impl->tab_pinned, cur, right ? cur + 1 : cur - 1);
            if (target != cur) [self moveTabFrom:cur to:target animate:NO];
        }
        return YES;
    }
    if (action == "hard_reload") {  // [keys] B82
        if (wv && !goudp) [wv reloadFromOrigin];
        else if (wv) [self onReload:nil];
        return YES;
    }
    if (action == "clear_data") {
        [self openPageTab:@"horeyeus://clear-data/" reusing:@[@"horeyeus://clear-data"]];
        return YES;
    }
    if (action == "view_source") { [self p2ViewSource]; return YES; }
    if (action == "save_page") { [self p2SavePage:NO]; return YES; }
    if (action == "save_pdf") { [self p2SavePage:YES]; return YES; }
    if (action == "save_offline") { [self p2SaveOffline]; return YES; }
    if (action == "add_search_keyword") { [self p2AddSearchKeyword]; return YES; }
    if (action == "hide_element") {
        if (!wv || !horeyeus::p2::is_web_uri(curUrl) || priv) {
            impl->show_toast("Hiding elements works on normal web pages (not private or Tor tabs).");
            return YES;
        }
        horeyeus::p2::picker_start((__bridge const void*)wv);
        horeyeus::p2::eval_js_bool(wv, horeyeus::element_picker_js(), alive, [impl](bool running) {
            impl->show_toast(running ? "Click the element to hide. Esc cancels." : "The element picker could not start on this page.");
        });
        return YES;
    }
    if (action == "copy_text_link") {
        if (!wv || !horeyeus::p2::is_web_uri(curUrl)) return YES;
        horeyeus::p2::eval_js_text(wv, horeyeus::text_fragment_url_js(), alive, [impl](bool has, std::string url) {
            if (has && horeyeus::p2::is_web_uri(url) && url.size() < 8192) { impl->copy_to_clipboard(url); impl->show_toast("Link to the selected text copied"); }
            else impl->show_toast("Select some text on the page first.");
        });
        return YES;
    }
    if (action == "print_selection") {
        if (!wv || !horeyeus::p2::is_web_uri(curUrl)) { [self printPage]; return YES; }
        __weak HoreyeusBaseMacController* weakSelf = self;
        horeyeus::p2::eval_js_bool(wv, horeyeus::print_selection_js(), alive, [weakSelf](bool started) {
            HoreyeusBaseMacController* me = weakSelf;
            if (!started && me) [me printPage];
        });
        return YES;
    }
    if (action == "copy_markdown") {
        if (!wv || !horeyeus::p2::is_web_uri(curUrl)) return YES;
        horeyeus::p2::eval_js_text(wv, horeyeus::page_to_markdown_js(), alive, [impl](bool has, std::string md) {
            if (has && !md.empty() && md.size() < 8 * 1024 * 1024) { impl->copy_to_clipboard(md); impl->show_toast("Page copied as Markdown"); }
            else impl->show_toast("No article found on this page to copy.");
        });
        return YES;
    }
    if (action == "fill_address") {
        // Only on request, only on a web page, only with address autofill on and a saved address.
        if (!wv || !impl->config.autofill_enabled || impl->config.autofill_profile.empty() || !horeyeus::p2::is_web_uri(curUrl)) return YES;
        horeyeus::p2::eval_js_text(wv, horeyeus::autofill_fill_js(impl->config.autofill_profile), alive, [impl](bool has, std::string n) {
            impl->show_toast(has && n != "0" ? "Filled " + n + (n == "1" ? " field" : " fields") + " from your address"
                                              : std::string("No address fields found on this page."));
        });
        return YES;
    }
    if (action == "page_info" || action == "caret_browsing" || action == "zoom_text_only") {
        // No WKWebView equivalent (caret browsing, text-only zoom) or no mac page yet (page info): said plainly, never silent.
        impl->show_toast(action == "page_info" ? "Page info is not available on macOS yet."
                         : action == "caret_browsing" ? "Caret browsing is not available on macOS."
                                                      : "Zoom text only is not available on macOS.");
        return YES;
    }
    return NO;
}

// A tab opened behind the shown one (select:NO) or in front of it. Returns the tab's index.
- (NSInteger)p2OpenTab:(NSString*)url select:(BOOL)select {
    auto* impl = self.impl;
    const NSInteger prev = impl->tabs.empty() ? 0 : static_cast<NSInteger>(impl->active_index());
    [self createTabWithUrl:url isolated:NO tor:NO];
    const NSInteger created = static_cast<NSInteger>(impl->tabs.size()) - 1;
    if (!select && prev >= 0 && prev < created) [self selectTabAtIndex:prev];
    return created;
}

// ---------------------------------------------------------------- tab search (Cmd+Shift+E)
// The quick find palette, limited to the open tabs of this window and ranked by uitabs::rank_tabs. Private and Tor tabs
// are listed too: nothing here is stored or sent anywhere. Enter switches to the tab.
- (void)p2ToggleTabSearch {
    if (self.palettePanel) {
        const BOOL wasTabSearch = gP2TabSearch;
        [self closePalette];
        if (wasTabSearch) return;  // the shortcut that opens the tab search closes it again
    }
    gP2TabSearch = YES;
    [self togglePalette];
    if (!self.palettePanel) { gP2TabSearch = NO; return; }
    self.paletteField.placeholderString = @"Search open tabs";
    [self paletteRefill];
}

// Called first by paletteRefill: in tab-search mode the rows are the open tabs, ranked; YES = the list is filled.
- (BOOL)p2TabSearchRefill {
    if (!self.palettePanel) { gP2TabSearch = NO; return NO; }
    if (!gP2TabSearch) return NO;
    auto* impl = self.impl;
    using Row = horeyeus::BrowserApp::Impl::PaletteRow;
    const std::string raw = self.paletteField.stringValue.UTF8String ?: "";
    std::vector<horeyeus::uitabs::TabEntry> entries;
    for (WKWebView* wv : impl->tabs) {
        const std::string url = wv.URL.absoluteString.UTF8String ?: "";
        const std::string title = wv.title.length ? std::string(wv.title.UTF8String ?: "") : url;
        entries.push_back({title, url});
    }
    std::vector<Row> rows;
    for (size_t idx : horeyeus::uitabs::rank_tabs(raw, entries)) {
        if (idx >= impl->tabs.size()) continue;
        Row r;
        r.kind = 0;
        r.view = impl->tabs[idx];
        r.label = horeyeus::uitabs::plain_line(entries[idx].title, 120);
        r.detail = entries[idx].url;
        rows.push_back(std::move(r));
    }
    impl->palette_rows = std::move(rows);
    self.paletteHint.stringValue = impl->palette_rows.empty() ? @"No matching tabs" : @"";
    [self.paletteTable reloadData];
    if (!impl->palette_rows.empty()) {
        [self.paletteTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [self.paletteTable scrollRowToVisible:0];
    }
    return YES;
}

// ---------------------------------------------------------------- tab hover card (A75, B51)
// A small non-modal popover under the tab: full title, address line and, for web pages of normal tabs, a picture of the page
// (taken when the card opens, reused for 30 s, kept in memory only). Not for private or Tor tabs, nor built-in pages
// (uitabs::hover_snapshot_allowed): those show title and address only. With reduced motion the plain tooltip stays.
- (void)p2HoverArm:(NSButton*)tabButton {
    [self p2HoverHide];
    if (!tabButton || self.dragView || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) return;
    gP2HoverButton = tabButton;
    __weak HoreyeusBaseMacController* weakSelf = self;
    gP2HoverTimer = [NSTimer scheduledTimerWithTimeInterval:horeyeus::uitabs::kHoverCardDelayMs / 1000.0 repeats:NO block:^(NSTimer* t) {
        gP2HoverTimer = nil;
        HoreyeusBaseMacController* me = weakSelf;
        if (me) [me p2HoverShow];
    }];
}

- (void)p2HoverHide {
    if (gP2HoverTimer) { [gP2HoverTimer invalidate]; gP2HoverTimer = nil; }
    if (gP2HoverPop) { [gP2HoverPop close]; gP2HoverPop = nil; }
    gP2HoverButton = nil;
}

- (void)p2HoverShow {
    auto* impl = self.impl;
    NSButton* btn = gP2HoverButton;
    if (!btn || !btn.window || self.dragView) return;
    const NSInteger idx = btn.tag;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    const size_t i = static_cast<size_t>(idx);
    WKWebView* wv = impl->tabs[i];
    const std::string uri = wv.URL.absoluteString.UTF8String ?: "";
    const bool isolated = i < impl->tab_isolated.size() && impl->tab_isolated[i];
    const bool tor = (i < impl->tab_tor.size() && impl->tab_tor[i]) || impl->config.tor_whole_browser;
    if (gP2HoverPop) { [gP2HoverPop close]; gP2HoverPop = nil; }

    const std::string title = wv.title.length ? std::string(wv.title.UTF8String ?: "") : uri;
    // [gaps] B51: the second line is the address (middle-ellipsised; a built-in page only by its name), else the host as before
    std::string host = uri.rfind("file://", 0) == 0 ? std::string("Local file") : horeyeus::uitabs::hover_host(uri);
    if (uri.rfind("file://", 0) != 0) {
        const std::string addr = horeyeus::ui_gaps::tab_address_line(uri);
        if (!addr.empty()) host = addr;
    }
    const horeyeus::ThemePalette p = impl->config.palette();
    NSTextField* tl = [NSTextField labelWithString:[NSString stringWithUTF8String:horeyeus::uitabs::plain_line(title, 120).c_str()] ?: @""];
    tl.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    tl.textColor = horeyeus::hy_color(p.fg);
    tl.lineBreakMode = NSLineBreakByTruncatingTail;
    tl.preferredMaxLayoutWidth = 260;
    NSMutableArray<NSView*>* views = [NSMutableArray arrayWithObject:tl];
    if (!host.empty()) {
        NSTextField* hl = [NSTextField labelWithString:[NSString stringWithUTF8String:host.c_str()] ?: @""];
        hl.font = [NSFont systemFontOfSize:11];
        hl.textColor = horeyeus::hy_color(p.muted);
        hl.lineBreakMode = NSLineBreakByTruncatingMiddle;
        hl.preferredMaxLayoutWidth = 260;
        [views addObject:hl];
    }
    NSImageView* img = nil;
    if (horeyeus::uitabs::hover_snapshot_allowed(uri, isolated, tor)) {
        if (!gP2Thumbs) gP2Thumbs = [NSMapTable weakToStrongObjectsMapTable];
        if (!gP2ThumbDates) gP2ThumbDates = [NSMapTable weakToStrongObjectsMapTable];
        NSImage* cached = [gP2Thumbs objectForKey:wv];
        NSDate* when = [gP2ThumbDates objectForKey:wv];
        const long long age = when ? static_cast<long long>(-[when timeIntervalSinceNow]) : -1;
        img = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 0, 260, 160)];
        img.imageScaling = NSImageScaleProportionallyUpOrDown;
        img.translatesAutoresizingMaskIntoConstraints = NO;
        [img.widthAnchor constraintEqualToConstant:260].active = YES;
        [img.heightAnchor constraintEqualToConstant:160].active = YES;
        if (cached && horeyeus::uitabs::hover_snapshot_fresh(age)) {
            img.image = cached;
        } else {
            // The picture joins the open card when it is ready (only if the card still belongs to this tab).
            __weak WKWebView* weakView = wv;
            __weak NSImageView* weakImg = img;
            WKSnapshotConfiguration* sc = [[WKSnapshotConfiguration alloc] init];
            sc.snapshotWidth = @260;
            [wv takeSnapshotWithConfiguration:sc completionHandler:^(NSImage* image, NSError* error) {
                WKWebView* v = weakView;
                if (!v || error || !image) return;
                [gP2Thumbs setObject:image forKey:v];
                [gP2ThumbDates setObject:[NSDate date] forKey:v];
                NSImageView* target = weakImg;
                if (target && gP2HoverPop && gP2HoverButton && gP2HoverButton.tag == idx) target.image = image;
            }];
        }
        [views addObject:img];
    }
    NSStackView* stack = [NSStackView stackViewWithViews:views];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 6;
    stack.edgeInsets = NSEdgeInsetsMake(10, 12, 10, 12);
    NSViewController* vc = [[NSViewController alloc] init];
    vc.view = stack;
    gP2HoverPop = [[NSPopover alloc] init];
    gP2HoverPop.contentViewController = vc;
    gP2HoverPop.behavior = NSPopoverBehaviorApplicationDefined;  // non-modal: a click elsewhere never has to dismiss it
    gP2HoverPop.animates = NO;
    NSRectEdge edge = NSRectEdgeMinY;  // under a tab of a top strip
    const auto place = impl->tab_place();
    if (place == horeyeus::chrome::Place::Left) edge = NSRectEdgeMaxX;
    else if (place == horeyeus::chrome::Place::Bottom) edge = NSRectEdgeMaxY;
    [gP2HoverPop showRelativeToRect:btn.bounds ofView:btn preferredEdge:edge];
}

// ---------------------------------------------------------------- address bar: Cmd+Enter and Option+Enter
// [keys] B40 / B41: Cmd+Enter (Ctrl on Linux) completes "word" to https://www.word.com; Option+Enter (Alt) opens the typed
// address or search in a new foreground tab. Plain Enter is the field's own action. Called from handleKey: for every key
// down in the window; YES = handled here (the field's action does not run).
- (BOOL)p2HandleUrlKey:(NSEvent*)event {
    auto* impl = self.impl;
    if (event.type != NSEventTypeKeyDown || (event.keyCode != 36 && event.keyCode != 76)) return NO;  // Return / keypad Enter
    NSTextField* field = impl->url_field;
    if (!field || !field.currentEditor || impl->window.firstResponder != field.currentEditor) return NO;
    const NSEventModifierFlags f = event.modifierFlags;
    const bool ctrlOnly = (f & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) && !(f & NSEventModifierFlagOption);
    const bool altOnly = (f & NSEventModifierFlagOption) && !(f & (NSEventModifierFlagCommand | NSEventModifierFlagControl));
    if (!ctrlOnly && !altOnly) return NO;
    std::string text = field.stringValue.UTF8String ?: "";
    [self showSuggestions:NO];
    if (ctrlOnly) {
        const std::string done = horeyeus::complete_dotcom(text);
        if (!done.empty()) text = done;
        impl->navigate_typed(text);
    } else if (!text.empty()) {
        [self createTabWithUrl:[NSString stringWithUTF8String:impl->config.new_tab_url().c_str()] isolated:NO tor:NO];
        impl->navigate_typed(text);  // the new tab is the shown one
    }
    return YES;
}

// ---------------------------------------------------------------- zoom with per-site memory
// Page zoom of the shown tab (50%..250%). Not for isolated or Tor tabs: they neither read nor write the site memory.
// Ctrl+0 forgets the site and returns to the default zoom.
- (void)p2ApplyZoomDelta:(double)delta {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    if (!wv) return;
    const size_t i = impl->active_index();
    const double scale = impl->config.ui_scale > 0 ? impl->config.ui_scale : 1.0;
    const double current = std::clamp(wv.pageZoom / scale, 0.5, 2.5);
    const bool reset = delta == 0;
    const double zoom = reset ? std::clamp(impl->config.default_zoom, 0.5, 2.5) : std::clamp(current + delta, 0.5, 2.5);
    const bool remember = !impl->p2_tab_private(i);
    const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    const std::string zhost = remember ? horeyeus::SitePrefs::host_of(url) : std::string();
    if (!zhost.empty() && url.rfind("horeyeus://", 0) != 0) {
        if (reset) horeyeus::g_site_prefs.clear_zoom(zhost);
        else horeyeus::g_site_prefs.set_zoom(zhost, zoom);
        horeyeus::site_prefs_save();
    }
    wv.pageZoom = std::clamp(zoom * scale, 0.5, 3.0);
    impl->show_toast("ZOOM: " + std::to_string(static_cast<int>(std::round(zoom * 100.0))) + "%");
}

// Called when a page of a tab starts to show (didCommitNavigation): the site's remembered zoom comes back.
- (void)p2AfterCommit:(WKWebView*)wv {
    auto* impl = self.impl;
    const NSInteger idx = [self indexOfTabView:wv];
    if (idx < 0) return;
    impl->p2_apply_site_zoom(wv, static_cast<size_t>(idx));
}

// ---------------------------------------------------------------- downloads
// [sugg] B54: the suggested name keeps letters of every alphabet; "../", device names and control characters are made safe.
// [fix] item 4: the "Downloading to <folder>..." toast follows the choice of the destination. With "ask where to save" the
// destination comes from a save panel; cancelling it cancels the download.
- (void)p2DecideDestination:(WKDownload*)download name:(NSString*)name completion:(void (^)(NSURL*))completion {
    auto* impl = self.impl;
    const std::string suggested = name.UTF8String ?: "";
    fs::path dest = horeyeus::sugg_safe_download_path(impl->config.download_folder(horeyeus::platform::downloads_dir()), suggested);
    auto settle = [impl, download](const fs::path& chosen, bool canceled) {
        if (auto* d = impl->find_download(download)) {
            d->filename = chosen.filename().string();
            if (canceled) d->status = "canceled";
            else d->dest_path = chosen.string();
        }
        if (!canceled) impl->show_toast("Downloading to " + chosen.parent_path().string() + "...");
        impl->downloads_changed();  // the row was built with the placeholder name: the page rebuilds it
    };
    if (!impl->config.ask_download_location) {
        settle(dest, false);
        NSString* path = [NSString stringWithUTF8String:dest.string().c_str()];
        completion(path ? [NSURL fileURLWithPath:path] : nil);
        return;
    }
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.title = @"Save download";
    panel.canCreateDirectories = YES;
    NSString* dir = [NSString stringWithUTF8String:dest.parent_path().string().c_str()];
    NSString* fname = [NSString stringWithUTF8String:dest.filename().string().c_str()];
    if (dir) panel.directoryURL = [NSURL fileURLWithPath:dir];
    if (fname) panel.nameFieldStringValue = fname;
    auto guard = impl->alive;
    void (^done)(NSModalResponse) = ^(NSModalResponse r) {
        if (!guard->load()) { completion(nil); return; }
        if (r != NSModalResponseOK || !panel.URL.path.length) {
            // the row and the toast carry the suggested file name, not the placeholder
            settle(fs::path(dest.filename()), true);
            completion(nil);
            return;
        }
        const fs::path picked(std::string(panel.URL.path.UTF8String ?: ""));
        settle(picked, false);
        completion(panel.URL);
    };
    if (impl->window) [panel beginSheetModalForWindow:impl->window completionHandler:done];
    else [panel beginWithCompletionHandler:done];
}

// A download finished: the toast gets an "Open" button (the same safe open as the Downloads page); while the window is not in
// front a notification (file name only) is shown. A download of an isolated or Tor tab only flags the window.
- (void)p2DownloadFinished:(const std::string&)dest name:(const std::string&)name downloadId:(uint64_t)did {
    auto* impl = self.impl;
    horeyeus::p2::download_live_forget(did);
    const bool priv = horeyeus::p2::g_download_private.count(did) > 0;
    horeyeus::p2::g_download_private.erase(did);
    if (!dest.empty()) {
        auto guard = impl->alive;
        const std::string tdest = dest;
        impl->show_toast_action("DOWNLOADED: " + tdest, "Open", [guard, tdest]() {
            if (guard && guard->load()) horeyeus::p2::open_download(tdest, false);
        }, 7000);
    } else {
        impl->show_toast("DOWNLOADED: " + name);
    }
    if (!NSApp.isActive || !impl->window.isKeyWindow) {
        if (priv) [NSApp requestUserAttention:NSInformationalRequest];
        else horeyeus::p2::notify_download(dest.empty() ? name : dest);
    }
}

// ---------------------------------------------------------------- saving and viewing pages
// "Save page as" keeps the page as a web archive and "Save as PDF" prints it to a PDF (WebKitGTK writes MHTML; WKWebView's
// own formats are the nearest). Both ask for the file with a save panel in the download folder.
- (void)p2SavePage:(BOOL)pdf {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    if (!wv) return;
    const size_t i = impl->active_index();
    const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    if ((i < impl->tab_goudp.size() && impl->tab_goudp[i]) || url.rfind("goudp://", 0) == 0 || url.rfind("go://", 0) == 0) {
        impl->show_toast("This page cannot be saved.");
        return;
    }
    const std::string title = wv.title ? std::string(wv.title.UTF8String ?: "") : std::string();
    const std::string suggested = horeyeus::page_save_name(title, url, pdf ? ".pdf" : ".webarchive");
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.title = pdf ? @"Save as PDF" : @"Save page as";
    panel.canCreateDirectories = YES;
    NSString* dir = [NSString stringWithUTF8String:impl->config.download_folder(horeyeus::platform::downloads_dir()).string().c_str()];
    NSString* fname = [NSString stringWithUTF8String:suggested.c_str()];
    if (dir) panel.directoryURL = [NSURL fileURLWithPath:dir];
    if (fname) panel.nameFieldStringValue = fname;
    auto guard = impl->alive;
    __weak WKWebView* weakView = wv;
    [panel beginSheetModalForWindow:impl->window completionHandler:^(NSModalResponse r) {
        if (!guard->load() || r != NSModalResponseOK || !panel.URL) return;
        WKWebView* v = weakView;
        if (!v) return;
        NSURL* target = panel.URL;
        const std::string file = target.path.UTF8String ?: "";
        impl->show_toast(pdf ? "Saving the PDF..." : "Saving the page...");
        void (^finish)(NSData*, NSError*) = ^(NSData* data, NSError* error) {
            if (!guard->load()) return;
            BOOL ok = NO;
            if (!error && data.length > 0) ok = [data writeToURL:target options:NSDataWritingAtomic error:nil];
            if (ok) impl->show_toast((pdf ? "SAVED PDF: " : "SAVED PAGE: ") + file);
            else impl->show_toast(pdf ? "The PDF could not be saved." : "The page could not be saved.");
        };
        if (pdf) {
            if (@available(macOS 11.0, *)) [v createPDFWithConfiguration:nil completionHandler:finish];
            else impl->show_toast("The PDF could not be saved.");
        } else {
            if (@available(macOS 11.0, *)) [v createWebArchiveDataWithCompletionHandler:finish];
            else impl->show_toast("The page could not be saved.");
        }
    }];
}

// "Save for offline reading": the page goes on the reading list and its web archive is kept next to it.
- (void)p2SaveOffline {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    const size_t i = impl->tabs.empty() ? 0 : impl->active_index();
    const std::string url = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    if (!wv || impl->p2_tab_private(i) || (i < impl->tab_goudp.size() && impl->tab_goudp[i]) || !horeyeus::p2::is_web_uri(url)) {
        impl->show_toast("Offline copies work for normal web pages (not private or Tor tabs).");
        return;
    }
    if (wv.loading) { impl->show_toast("Wait until the page has finished loading."); return; }
    if (url.size() > horeyeus::ReadingList::kMaxUrl) return;
    const std::string title = wv.title ? std::string(wv.title.UTF8String ?: "") : std::string();
    const fs::path dir = fs::path(impl->bookmarks.storage_dir()) / "reading_offline";
    bool listed = false;
    for (const auto& it : impl->reading.items()) if (it.url == url) { listed = true; break; }
    if (!listed) {
        const auto r = impl->reading.add(url, title);
        for (const std::string& gone : impl->reading.take_evicted_offline_paths()) horeyeus::p2::delete_offline_copy(dir.string(), gone);
        if (r != horeyeus::ReadingList::AddResult::Added) {
            impl->show_toast(r == horeyeus::ReadingList::AddResult::Full ? "Reading list is full (500)." : "This page cannot go on the reading list.");
            return;
        }
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) { impl->show_toast("The offline folder could not be created."); return; }
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
    const std::string file = horeyeus::offline_file_for(dir, url).string();
    auto guard = impl->alive;
    __weak WKWebView* weakView = wv;
    if (@available(macOS 11.0, *)) {
        [wv createWebArchiveDataWithCompletionHandler:^(NSData* data, NSError* error) {
            if (!guard->load() || !weakView) return;
            NSString* path = [NSString stringWithUTF8String:file.c_str()];
            BOOL ok = !error && data.length > 0 && path && [data writeToFile:path options:NSDataWritingAtomic error:nil];
            if (ok && impl->reading.set_offline_path(url, file)) impl->show_toast("Saved for offline reading");
            else {
                std::error_code e2;
                fs::remove(file, e2);
                impl->show_toast("The offline copy could not be saved.");
            }
        }];
    } else {
        impl->show_toast("The offline copy could not be saved.");
    }
}

// View source: the page's own text, fetched again by the page (5 MB at most) and shown on horeyeus://source/.
- (void)p2ViewSource {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    if (!wv) return;
    const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    if (!horeyeus::p2::source_viewable(url)) {
        impl->show_toast("The source of this page cannot be shown: only web and file pages have a viewable source.");
        return;
    }
    if (wv.loading) { impl->show_toast("This page has not loaded yet."); return; }
    auto guard = impl->alive;
    __weak HoreyeusBaseMacController* weakSelf = self;
    NSString* js = @"const r = await fetch(location.href, {credentials: 'same-origin'}); return await r.text();";
    if (@available(macOS 11.0, *)) {
        [wv callAsyncJavaScript:js arguments:@{} inFrame:nil inContentWorld:[WKContentWorld pageWorld]
              completionHandler:^(id result, NSError* error) {
            HoreyeusBaseMacController* me = weakSelf;
            if (!guard->load() || !me) return;
            if (error || ![result isKindOfClass:[NSString class]]) { impl->show_toast("The source of this page is not available."); return; }
            std::string text = std::string(((NSString*)result).UTF8String ?: "");
            const bool cut = text.size() > horeyeus::p2::kSourceCap;
            if (cut) {
                text.resize(horeyeus::p2::kSourceCap);
                while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
                if (!text.empty() && (static_cast<unsigned char>(text.back()) & 0x80)) text.pop_back();
                text += "\n... (shown up to 5 MB, the page is larger)\n";
            }
            horeyeus::p2::g_source_url = url;
            horeyeus::p2::g_source_text = std::move(text);
            [me openPageTab:@"horeyeus://source/" reusing:@[@"horeyeus://source"]];
        }];
    } else {
        impl->show_toast("The source of this page is not available.");
    }
}

// Adds the search box the user clicked into as an address bar keyword ("w rust" searches that site). Asks first.
- (void)p2AddSearchKeyword {
    auto* impl = self.impl;
    WKWebView* wv = impl->tabs.empty() ? nil : impl->active_view();
    const std::string page = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    if (!wv || !horeyeus::p2::is_web_uri(page)) return;
    __weak WKWebView* weakView = wv;
    horeyeus::p2::eval_js_text(wv, horeyeus::search_form_info_js(), impl->alive, [impl, page, weakView](bool has, std::string json) {
        auto no = [impl]() { impl->show_toast("Click into a website's search box first, then try again."); };
        WKWebView* view = weakView;
        const std::string nowUri = (view && view.URL.absoluteString) ? std::string(view.URL.absoluteString.UTF8String ?: "") : std::string();
        if (!has || json.size() > 8192 || nowUri.empty() || page != nowUri) { no(); return; }
        horeyeus::passkeys::Json j;
        if (!horeyeus::passkeys::json_parse(json, j, 6) || !j.is_object()) { no(); return; }
        std::string action, method, field;
        std::vector<std::pair<std::string, std::string>> others;
        for (const auto& m : j.members) {
            if (m.first == "action" && m.second.is_string()) action = m.second.string;
            else if (m.first == "method" && m.second.is_string()) method = m.second.string;
            else if (m.first == "field" && m.second.is_string()) field = m.second.string;
            else if (m.first == "others" && m.second.type == horeyeus::passkeys::Json::Type::Array)
                for (const auto& pair : m.second.items)
                    if (pair.type == horeyeus::passkeys::Json::Type::Array && pair.items.size() == 2 && pair.items[0].is_string() &&
                        pair.items[1].is_string() && others.size() < 40)
                        others.emplace_back(pair.items[0].string, pair.items[1].string);
        }
        const auto kw = horeyeus::keyword_from_form(action, method, field, others);
        if (!kw) { impl->show_toast("This search box cannot be added (it needs a plain GET search)."); return; }
        std::vector<horeyeus::SearchKeyword> list = horeyeus::parse_keywords(impl->config.search_keywords);
        horeyeus::SearchKeyword add = *kw;
        add.key = horeyeus::keyword_key_for_host(add.name, list);
        if (add.key.empty() || add.url_template.size() > 1800) { impl->show_toast("Could not make a keyword for this site."); return; }
        auto guard = impl->alive;
        impl->show_toast_action("Add search keyword \"" + add.key + "\" for " + add.name + "? Then type \"" + add.key + " words\" in the address bar.", "Add",
                                [impl, guard, add]() {
            if (!guard || !guard->load()) return;
            std::vector<horeyeus::SearchKeyword> cur = horeyeus::parse_keywords(impl->config.search_keywords);
            for (const auto& e : cur)
                if (e.key == add.key || e.url_template == add.url_template) { impl->show_toast("That keyword already exists."); return; }
            cur.push_back(add);
            const std::string text = horeyeus::serialize_keywords(cur);
            if (text.size() > horeyeus::UserConfig::kMaxSearchKeywordsText) { impl->show_toast("The keyword list is full."); return; }
            impl->config.search_keywords = text;
            impl->config.save();
            impl->show_toast("Search keyword \"" + add.key + "\" added (rename it in Settings > Search)");
        }, 20000);
    });
}

@end

#else
#error "unknown PORT_MAC_P2_SECTION"
#endif
