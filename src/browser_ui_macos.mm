#include "navigation.hpp"
#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include "browser_ui.hpp"
#include "builtin_pages.hpp"
#include "extensions_manager.hpp"
#include "js_payloads.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace horeyeus {

namespace {

std::string normalize_input_url(const std::string& raw, const UserConfig& cfg) { return normalize_browser_input(raw, cfg); }

std::string load_logo_svg() {
    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/horeyeus-mark.svg",
             exe.parent_path() / "Resources/assets/horeyeus-mark.svg",
             fs::path("assets/horeyeus-mark.svg"),
             exe / "assets/horeyeus.svg",
             exe.parent_path() / "Resources/assets/horeyeus.svg",
             fs::path("assets/horeyeus.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream ss; ss << in.rdbuf();
            return ss.str();
        }
    }
    return {};
}

std::string origin_of(const std::string& raw) {
    size_t pos = raw.find("://");
    if (pos == std::string::npos) return {};
    size_t s = pos + 3, e = raw.find_first_of("/?#", s);
    std::string sch = raw.substr(0, pos), host = (e == std::string::npos) ? raw.substr(s) : raw.substr(s, e - s);
    for (char& c : sch) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return host.empty() ? std::string{} : (sch + "://" + host);
}

std::string extract_json_str(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string v;
    while (i < json.size()) {
        char ch = json[i++];
        if (ch == '\\' && i < json.size()) v.push_back(json[i++]);
        else if (ch == '"') return v;
        else if (static_cast<unsigned char>(ch) >= 0x20) v.push_back(ch);
    }
    return {};
}

int extract_json_num(const std::string& json, const std::string& key, int fb = 0) {
    std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return fb;
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return fb;
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    size_t j = i;
    if (j < json.size() && (json[j] == '-' || json[j] == '+')) ++j;
    while (j < json.size() && std::isdigit(static_cast<unsigned char>(json[j]))) ++j;
    if (j == i) return fb;
    try { return std::stoi(json.substr(i, j - i)); } catch (...) { return fb; }
}

} // namespace

struct BrowserApp::Impl {
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;
    ExtensionsManager extensions;
    TorManager tor;
    AccountSession account;
    std::vector<DownloadItemInfo> downloads;

    NSWindow* window = nil;
    NSView* top_bar = nil;
    NSLayoutConstraint* bar_h = nil;
    NSLayoutConstraint* toast_h = nil;
    NSLayoutConstraint* cmd_h = nil;
    NSTextField* url_field = nil;
    NSTextField* cmd_field = nil;
    NSTextField* toast_label = nil;
    NSTabView* tab_view = nil;
    WKWebsiteDataStore* shared_store = nil;
    std::vector<WKWebView*> tabs;
    std::vector<bool> tab_isolated;
    std::vector<bool> tab_tor;
    std::vector<std::string> pending_tor_urls;
    bool in_media_fs = false;

    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {
        config.bridge_token=UserConfig::new_bridge_token();
        account = load_account_session(UserConfig::data_root_dir());
        shared_store = [WKWebsiteDataStore nonPersistentDataStore];
        extensions.init(config.extensions_dir());
    }

    std::string build_user_agent() const {
        return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Horeyeus/2.0.0 (Theme/" +
               config.theme_name() + ")";
    }

    void set_media_fullscreen(bool enter) {
        if (!window || in_media_fs == enter) return;
        in_media_fs = enter;
        if (top_bar) [top_bar setHidden:(enter ? YES : NO)];
        if (toast_label) [toast_label setHidden:(enter ? YES : NO)];
        if (cmd_field) [cmd_field setHidden:((enter || !config.vim_mode_enabled) ? YES : NO)];
        if (bar_h) bar_h.constant = enter ? 0 : 38;
        if (toast_h) toast_h.constant = enter ? 0 : 18;
        if (cmd_h) cmd_h.constant = (enter || !config.vim_mode_enabled) ? 0 : 26;
        BOOL isWinFs = (([window styleMask] & NSWindowStyleMaskFullScreen) != 0);
        if (isWinFs != (enter ? YES : NO)) {
            [window toggleFullScreen:nil];
        }
    }

    std::string build_boot_flags_js() const {
        return "(function(){try{window.__HOREYEUS_VIM_MODE__=" + std::string(config.vim_mode_enabled ? "true" : "false") + ";"
               "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config.auto_fullscreen_videos ? "true" : "false") + ";"
               "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config.smooth_media_playback ? "true" : "false") + ";"
               "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(config.theme_name()) + ";"
               "window.__HOREYEUS_BROWSER__={product:'HOR EYE US',tier:'Unified',version:'2.0.0',theme:window.__HOREYEUS_THEME__,bridge:true};"
               "window.dispatchEvent(new CustomEvent('horeyeus-theme-change',{detail:{theme:window.__HOREYEUS_THEME__}}));}catch(_){}})();";
    }

    void copy_to_clipboard(const std::string& text) {
        if (text.empty()) return;
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        [pb setString:[NSString stringWithUTF8String:text.c_str()] forType:NSPasteboardTypeString];
    }

    void share_current_url() {
        WKWebView* wv = active_view();
        std::string u = (wv && wv.URL.absoluteString) ? std::string([wv.URL.absoluteString UTF8String]) : "";
        if (u.empty() && url_field) u = std::string([[url_field stringValue] UTF8String]);
        if (!u.empty()) {
            copy_to_clipboard(u);
            show_toast("SHARE LINK COPIED -> " + u);
        }
    }

    void sync_theme_to_tabs() {
        NSString* ua = [NSString stringWithUTF8String:build_user_agent().c_str()];
        NSString* njs = [NSString stringWithUTF8String:build_boot_flags_js().c_str()];
        for (WKWebView* wv : tabs) {
            wv.customUserAgent = ua;
            [wv evaluateJavaScript:njs completionHandler:nil];
        }
    }

    size_t active_index() const {
        if (!tab_view || tabs.empty()) return 0;
        NSTabViewItem* item = [tab_view selectedTabViewItem];
        if (!item) return 0;
        NSInteger idx = [tab_view indexOfTabViewItem:item];
        return (idx >= 0 && static_cast<size_t>(idx) < tabs.size()) ? static_cast<size_t>(idx) : 0;
    }

    WKWebView* active_view() const { return tabs.empty() ? nil : tabs[active_index()]; }

    void show_toast(const std::string& msg) {
        if (!toast_label) return;
        NSString* ns = [NSString stringWithUTF8String:msg.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{ [toast_label setStringValue:ns ?: @""]; });
    }

    void apply_scale() {
        for (WKWebView* wv : tabs) wv.pageZoom = config.ui_scale * config.default_zoom;
    }

    void navigate(const std::string& raw) {
        WKWebView* wv = active_view();
        if (!wv) return;
        std::string u = normalize_input_url(raw, config);
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:u.c_str()]];
        if (url) {
            [wv loadRequest:[NSURLRequest requestWithURL:url]];
            if (url_field) [url_field setStringValue:[NSString stringWithUTF8String:u.c_str()]];
        }
    }

    std::function<void(const std::string&,bool,bool)> create_tab;
    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") {
            privacy.shutdown_and_delete_cache();
            [NSApp terminate:nil];
        } else if (cmd == "s") {
            std::vector<std::string> urls;
            for (WKWebView* wv : tabs) if (wv.URL.absoluteString) urls.emplace_back([wv.URL.absoluteString UTF8String]);
            privacy.save_all_browsing_data(urls, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rt") {
            for (WKWebView* wv : tabs) [wv evaluateJavaScript:[NSString stringWithUTF8String:kStripDomTrackersScript] completionHandler:nil];
            privacy.remove_trackers({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rc") {
            for (WKWebView* wv : tabs) [wv evaluateJavaScript:[NSString stringWithUTF8String:kClearDocCookiesScript] completionHandler:nil];
            privacy.remove_all_cookies({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "isolate" || cmd == "iso") {
            config.isolate_tabs = !config.isolate_tabs;
            show_toast(config.isolate_tabs ? "TAB ISOLATION ON (new tabs get dedicated ephemeral data stores)" : "TAB ISOLATION OFF");
        } else if (cmd == "tor") {
            config.tor_whole_browser = !config.tor_whole_browser;
            if(config.tor_whole_browser)for(WKWebView* view:tabs) {
                [view stopLoading];NSURL* target=view.URL;
                if(target && ![target.scheme isEqualToString:@"horeyeus"]) [view loadRequest:[NSURLRequest requestWithURL:target]];
            }
            show_toast(config.tor_whole_browser ? "TOR BLOCKED (FAIL-CLOSED): this WKWebView build has no verified SOCKS routing" : "TOR MODE OFF");
        } else if (cmd == "js" || cmd == "jsblock") {
            config.js_blocker_enabled = !config.js_blocker_enabled;
            show_toast(config.js_blocker_enabled ? "JS BLOCKER ON (external JS disabled)" : "JS BLOCKER OFF");
            WKWebView* wv = active_view();
            if (wv) [wv reload];
        } else if (cmd.rfind("scale ", 0) == 0) {
            try {
                double v = std::stod(cmd.substr(6));
                if (v > 3.0) v /= 100.0;
                config.set_ui_scale(v);
                config.save();
                apply_scale();
                show_toast("WINDOW SCALE -> " + std::to_string(static_cast<int>(std::round(config.ui_scale * 100.0))) + "%");
            } catch (...) {}
        } else if (cmd == "theme") {
            config.cycle_theme();
            config.save();
            show_toast("Theme: " + config.theme_name());
            navigate("horeyeus://home/");
        } else if (cmd == "b") {
            WKWebView* wv = active_view();
            if (wv && wv.URL.absoluteString) {
                std::string u([wv.URL.absoluteString UTF8String]);
                std::string t = wv.title ? std::string([wv.title UTF8String]) : u;
                bookmarks.add_or_update_page(u, t);
                show_toast("BOOKMARKED: " + t);
            }
        } else if (cmd == "bms") navigate("horeyeus://bookmarks/");
        else if (cmd == "home") navigate(config.homepage);
        else if (cmd == "settings") navigate("horeyeus://settings/");
        else if (cmd == "c") privacy.purge_cache_now();
        else if (cmd == "tiso" || cmd.rfind("tiso ",0)==0) {if(create_tab)create_tab(cmd.size()>5?normalize_browser_input(cmd.substr(5),config):"horeyeus://home/",true,false);}
        else if (cmd == "tortab" || cmd.rfind("tortab ",0)==0) {if(create_tab)create_tab(cmd.size()>7?normalize_browser_input(cmd.substr(7),config):"horeyeus://home/",true,true);}
        else if (cmd == "cleantrack") {config.strip_tracking_params=!config.strip_tracking_params;config.save();}
        else if (cmd == "fs" || cmd == "fullscreen") { set_media_fullscreen(!in_media_fs); }
        else if (cmd == "autofs") { config.auto_fullscreen_videos = !config.auto_fullscreen_videos; config.save(); sync_theme_to_tabs(); show_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (config.auto_fullscreen_videos ? "ON" : "OFF")); }
        else if (cmd == "smoothmedia" || cmd == "smooth") { config.smooth_media_playback = !config.smooth_media_playback; config.save(); sync_theme_to_tabs(); show_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (config.smooth_media_playback ? "ON" : "OFF")); }
        else if (!cmd.empty()) navigate(cmd);
    }
};

} // namespace horeyeus

@interface HoreyeusBaseSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, assign) horeyeus::BrowserApp::Impl* impl;
@end

@implementation HoreyeusBaseSchemeHandler
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    std::string host = urlSchemeTask.request.URL.host ? std::string([urlSchemeTask.request.URL.host UTF8String]) : "home";
    std::string body, mime = "text/html";
    if (host == "logo") { body = horeyeus::load_logo_svg(); mime = "image/svg+xml"; }
    else if (host == "creator") { body = horeyeus::build_creator_arch_svg(self.impl->config.palette().fg); mime = "image/svg+xml"; }
    else if (host == "bookmarks") { body = horeyeus::build_bookmarks_page_html(self.impl->bookmarks, self.impl->config); }
    else if (host == "downloads") { body = horeyeus::build_downloads_page_html(self.impl->downloads, self.impl->config); }
    else if (host == "history") { body = horeyeus::build_history_page_html(self.impl->privacy.history(), self.impl->config); }
    else if (host == "account") { body = horeyeus::build_account_page_html(self.impl->account, self.impl->config); }
    else if(host=="tor-blocked") {body=horeyeus::build_tor_blocked_page_html(self.impl->config);}
    else if (host == "notes") { body = horeyeus::build_notes_page_html(self.impl->config); }
    else if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        std::string full = urlSchemeTask.request.URL.absoluteString ? std::string([urlSchemeTask.request.URL.absoluteString UTF8String]) : "";
        if (full.find("tab=privacy") != std::string::npos) tab = "privacy";
        else if (full.find("tab=account") != std::string::npos) tab = "account";
        else if (full.find("tab=themes") != std::string::npos) tab = "themes";
        else if (full.find("tab=extensions") != std::string::npos) tab = "extensions";
        else if (full.find("tab=advanced") != std::string::npos) tab = "advanced";
        body = horeyeus::build_settings_page_html(self.impl->config, self.impl->extensions, tab, &self.impl->privacy, self.impl->account);
    }
    else { body = horeyeus::build_home_page_html(self.impl->bookmarks, self.impl->config, &self.impl->privacy, self.impl->account); }
    NSData* data = [NSData dataWithBytes:body.data() length:body.size()];
    NSURLResponse* resp = [[NSURLResponse alloc] initWithURL:urlSchemeTask.request.URL
                                                    MIMEType:[NSString stringWithUTF8String:mime.c_str()]
                                       expectedContentLength:static_cast<NSInteger>(data.length)
                                            textEncodingName:@"utf-8"];
    [urlSchemeTask didReceiveResponse:resp];
    [urlSchemeTask didReceiveData:data];
    [urlSchemeTask didFinish];
}
- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {}
@end

@interface HoreyeusBaseMacController : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKNavigationDelegate>
@property (nonatomic, assign) horeyeus::BrowserApp::Impl* impl;
@property (nonatomic, strong) HoreyeusBaseSchemeHandler* schemeHandler;
@end

@implementation HoreyeusBaseMacController

- (WKWebView*)createTabWithUrl:(NSString*)urlStr isolated:(BOOL)iso tor:(BOOL)useTor {
    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = (iso || useTor || self.impl->config.isolate_tabs)
        ? [WKWebsiteDataStore nonPersistentDataStore]
        : self.impl->shared_store;
    if ([cfg.preferences respondsToSelector:@selector(setElementFullscreenEnabled:)]) {
        cfg.preferences.elementFullscreenEnabled = YES;
    }
    cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    cfg.allowsAirPlayForMediaPlayback = YES;
    [cfg setURLSchemeHandler:self.schemeHandler forURLScheme:@"horeyeus"];
    WKUserContentController* ucc = [[WKUserContentController alloc] init];
    [ucc addScriptMessageHandler:self name:@"horeyeus"];
    WKUserScript* boot = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:horeyeus::kBootUserScript]
                                                injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                             forMainFrameOnly:NO];
    [ucc addUserScript:boot];
    WKUserScript* flags = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:self.impl->build_boot_flags_js().c_str()]
                                                 injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                              forMainFrameOnly:NO];
    [ucc addUserScript:flags];
    cfg.userContentController = ucc;

    WKWebView* wv = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:cfg];
    wv.customUserAgent = [NSString stringWithUTF8String:self.impl->build_user_agent().c_str()];
    wv.navigationDelegate = self;
    wv.pageZoom = self.impl->config.ui_scale * self.impl->config.default_zoom;
    NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:@(self.impl->tabs.size())];
    item.label = useTor ? @"[TOR] Tab" : ((iso || self.impl->config.isolate_tabs) ? @"[ISO] Tab" : @"Tab");
    item.view = wv;
    [self.impl->tab_view addTabViewItem:item];
    [self.impl->tab_view selectTabViewItem:item];
    self.impl->tabs.push_back(wv);
    self.impl->tab_isolated.push_back(iso || useTor || self.impl->config.isolate_tabs);
    self.impl->tab_tor.push_back(useTor);
    self.impl->pending_tor_urls.push_back("");

    NSURL* u = [NSURL URLWithString:urlStr ?: @"horeyeus://home/"];
    if (u) [wv loadRequest:[NSURLRequest requestWithURL:u]];
    return wv;
}

- (void)webView:(WKWebView*)webView decidePolicyForNavigationAction:(WKNavigationAction*)navigationAction
    preferences:(WKWebpagePreferences*)preferences
    decisionHandler:(void (^)(WKNavigationActionPolicy, WKWebpagePreferences*))decisionHandler {
    NSString* scheme = navigationAction.request.URL.scheme;
    BOOL isInternal = [scheme isEqualToString:@"horeyeus"];
    auto found=std::find(self.impl->tabs.begin(),self.impl->tabs.end(),webView);
    bool tabTor=found!=self.impl->tabs.end() && self.impl->tab_tor[static_cast<size_t>(found-self.impl->tabs.begin())];
    if(!isInternal && (tabTor || self.impl->config.tor_whole_browser)) {
        self.impl->show_toast("Tor blocked (fail-closed): no verified WKWebView SOCKS routing; disable Tor explicitly for clearnet.");
        if(found!=self.impl->tabs.end())self.impl->pending_tor_urls[static_cast<size_t>(found-self.impl->tabs.begin())]=navigationAction.request.URL.absoluteString.UTF8String;
        decisionHandler(WKNavigationActionPolicyCancel,preferences);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"horeyeus://tor-blocked/"]]];return;
    }
    if(!isInternal && ![scheme isEqualToString:@"https"] && ![scheme isEqualToString:@"http"]) {decisionHandler(WKNavigationActionPolicyCancel,preferences);return;}
    preferences.allowsContentJavaScript = isInternal || !self.impl->config.js_blocker_enabled;
    decisionHandler(WKNavigationActionPolicyAllow, preferences);
}

- (void)onBack:(id)sender { [self.impl->active_view() goBack]; }
- (void)onFwd:(id)sender { [self.impl->active_view() goForward]; }
- (void)onReload:(id)sender { [self.impl->active_view() reload]; }
- (void)onHome:(id)sender { self.impl->navigate(self.impl->config.homepage); }
- (void)onDownloads:(id)sender { self.impl->navigate("horeyeus://downloads/"); }
- (void)onShare:(id)sender { self.impl->share_current_url(); }
- (void)onHistory:(id)sender { self.impl->navigate("horeyeus://history/"); }
- (void)onBookmarks:(id)sender { self.impl->navigate("horeyeus://bookmarks/"); }
- (void)onNotes:(id)sender { self.impl->navigate("horeyeus://notes/"); }
- (void)onAccount:(id)sender { self.impl->navigate("horeyeus://account/"); }
- (void)onSaveSite:(id)sender {
    WKWebView* wv = self.impl->active_view();
    std::string u = (wv && wv.URL.absoluteString) ? std::string([wv.URL.absoluteString UTF8String]) : "";
    std::string host = horeyeus::PrivacyManager::extract_site_host(u);
    if (host.empty()) { self.impl->show_toast("Open a website first to save its site data."); return; }
    if (self.impl->privacy.is_site_saved(host)) {
        self.impl->privacy.remove_saved_site(host);
        self.impl->show_toast("REMOVED SAVED SITE DATA: " + host);
    } else {
        self.impl->privacy.save_site_data(host, "{}");
        self.impl->show_toast("SAVED SITE DATA FOR: " + host);
    }
}
- (void)onPrint:(id)sender {
    WKWebView* wv = self.impl->active_view();
    if (wv) [wv evaluateJavaScript:@"try{window.print();}catch(_){}" completionHandler:nil];
}
- (void)onNewTab:(id)sender { [self createTabWithUrl:@"horeyeus://home/" isolated:NO tor:NO]; }
- (void)onNewIsoTab:(id)sender { [self createTabWithUrl:@"horeyeus://home/" isolated:YES tor:NO]; }
- (void)onIso:(id)sender { self.impl->execute_command("isolate"); }
- (void)onTor:(id)sender { self.impl->execute_command("tor"); }
- (void)onJs:(id)sender { self.impl->execute_command("js"); }
- (void)onSettings:(id)sender { self.impl->navigate("horeyeus://settings/"); }
- (void)onThemes:(id)sender { self.impl->navigate("horeyeus://settings/?tab=themes"); }
- (void)onExtensions:(id)sender { self.impl->navigate("horeyeus://extensions/"); }
- (void)onMenu:(NSButton*)sender {
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Options"];
    auto addItem = [&](NSString* title, SEL act) {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:act keyEquivalent:@""];
        it.target = self;
        [m addItem:it];
    };
    addItem(@"New Tab", @selector(onNewTab:));
    addItem(@"New Isolated Tab [ISO]", @selector(onNewIsoTab:));
    [m addItem:[NSMenuItem separatorItem]];
    addItem(@"Downloads Manager", @selector(onDownloads:));
    addItem(@"History", @selector(onHistory:));
    addItem(@"Bookmarks", @selector(onBookmarks:));
    addItem(@"Detective Notes", @selector(onNotes:));
    addItem(@"Project Account", @selector(onAccount:));
    [m addItem:[NSMenuItem separatorItem]];
    addItem(@"Save / Forget Current Site Data", @selector(onSaveSite:));
    addItem(@"Print / Save PDF", @selector(onPrint:));
    [m addItem:[NSMenuItem separatorItem]];
    addItem(@"Toggle Tab Isolation (New Tabs)", @selector(onIso:));
    addItem(@"Toggle Whole-Browser Tor", @selector(onTor:));
    addItem(@"Toggle JS Blocker", @selector(onJs:));
    [m addItem:[NSMenuItem separatorItem]];
    addItem(@"Themes & Custom Studio", @selector(onThemes:));
    addItem(@"Extensions Manager", @selector(onExtensions:));
    addItem(@"All Settings", @selector(onSettings:));
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, sender.bounds.size.height + 2) inView:sender];
}
- (void)onUrlEnter:(NSTextField*)sender { self.impl->navigate(std::string([[sender stringValue] UTF8String])); }
- (void)onCmdEnter:(NSTextField*)sender {
    std::string raw([[sender stringValue] UTF8String]);
    [sender setStringValue:@""];
    self.impl->execute_command(raw);
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    NSString* nsUrl = webView.URL.absoluteString;
    if (!nsUrl) return;
    std::string u([nsUrl UTF8String]);
    if (self.impl->privacy.is_site_saved(u)) {
        std::string restore = self.impl->privacy.build_site_storage_restore_script(u);
        if (!restore.empty()) {
            [webView evaluateJavaScript:[NSString stringWithUTF8String:restore.c_str()] completionHandler:nil];
        }
    }
    if (self.impl->account.is_signed_in()) {
        std::string allowed = horeyeus::origin_of(self.impl->account.api_origin);
        if (!allowed.empty() && horeyeus::origin_of(u) == allowed) {
            std::string sync = "try{localStorage.setItem('horeyeus_comm_token'," +
                               horeyeus::ExtensionsManager::js_string_literal(self.impl->account.token) + ");}catch(_){}";
            [webView evaluateJavaScript:[NSString stringWithUTF8String:sync.c_str()] completionHandler:nil];
        }
    }
}

- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if (![message.body isKindOfClass:[NSString class]]) return;
    std::string msg([(NSString*)message.body UTF8String]);
    if(msg.size()>24*1024*1024)return;
    const std::string prefix="@internal:"+self.impl->config.bridge_token+":";
    NSString* source=message.frameInfo.request.URL.absoluteString;
    std::string srcStr = source ? std::string([source UTF8String]) : "";
    std::string allowedProj = horeyeus::origin_of(self.impl->account.api_origin.empty() ? "https://horeyeus.com" : self.impl->account.api_origin);
    bool trusted=message.frameInfo.mainFrame && [source hasPrefix:@"horeyeus://"] && [message.webView.URL.scheme isEqualToString:@"horeyeus"] && msg.rfind(prefix,0)==0;
    if(trusted)msg.erase(0,prefix.size());
    else if(msg=="open_cmd") {if(self.impl->config.vim_mode_enabled)[self.impl->window makeFirstResponder:self.impl->cmd_field];return;}
    else if(msg=="media_fs:enter") {
        if(self.impl->config.auto_fullscreen_videos && message.webView == self.impl->active_view() && ![message.webView.URL.scheme isEqualToString:@"horeyeus"]) {
            self.impl->set_media_fullscreen(true);
        }
        return;
    } else if(msg=="media_fs:exit") {
        if(message.webView == self.impl->active_view()) self.impl->set_media_fullscreen(false);
        return;
    }
    else if(msg.rfind("ext_install:",0)==0 && msg.size()<=1024*1024 && [source hasPrefix:@"https://"]) {}
    else if(msg.rfind("theme_install:",0)==0 && msg.size()<=65536 && [source hasPrefix:@"https://"]) {}
    else if((msg.rfind("account_sync:",0)==0 || msg=="account_signout:") && msg.size()<=8192 && !allowedProj.empty() && horeyeus::origin_of(srcStr)==allowedProj) {}
    else return;
    if(msg=="tor_retry") {self.impl->show_toast("Tor still blocked: no verified WKWebView SOCKS routing in this build");return;}
    if(msg=="tor_direct") {
        auto it=std::find(self.impl->tabs.begin(),self.impl->tabs.end(),message.webView);
        if(it==self.impl->tabs.end())return;
        auto index=static_cast<size_t>(it-self.impl->tabs.begin());
        self.impl->config.tor_whole_browser=false;self.impl->tab_tor[index]=false;
        auto target=self.impl->pending_tor_urls[index];self.impl->pending_tor_urls[index].clear();
        if(!target.empty()) [message.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithUTF8String:target.c_str()]]]];
        return;
    }
    if (msg == "open_cmd") {if(self.impl->config.vim_mode_enabled)[self.impl->window makeFirstResponder:self.impl->cmd_field];}
    else if (msg == "priv_isolate_toggle") self.impl->execute_command("isolate");
    else if (msg == "priv_new_iso_tab") [self createTabWithUrl:@"horeyeus://home/" isolated:YES tor:NO];
    else if (msg == "priv_tor_browser_toggle") self.impl->execute_command("tor");
    else if (msg == "priv_new_tor_tab") [self createTabWithUrl:@"horeyeus://home/" isolated:YES tor:YES];
    else if (msg == "priv_js_toggle") self.impl->execute_command("js");
    else if (msg.rfind("priv_scale:", 0) == 0) self.impl->execute_command("scale " + msg.substr(11));
    else if (msg.rfind("cfg_theme:", 0) == 0) {
        self.impl->config.set_theme_by_name(msg.substr(10));
        self.impl->config.save();
        self.impl->sync_theme_to_tabs();
        self.impl->navigate("horeyeus://settings/?tab=themes");
    } else if (msg.rfind("theme_import:", 0) == 0 || msg.rfind("theme_install:", 0) == 0) {
        size_t off = (msg.rfind("theme_install:", 0) == 0) ? 14 : 13;
        if (self.impl->config.import_shared_theme(msg.substr(off), true)) {
            self.impl->config.save();
            self.impl->sync_theme_to_tabs();
            if (off == 13) self.impl->navigate("horeyeus://settings/?tab=themes");
            self.impl->show_toast("Shared theme applied -> " + self.impl->config.custom_theme_label);
        }
    } else if(msg.rfind("cfg_hardware:",0)==0) {
        self.impl->config.hardware_acceleration=msg.substr(13)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_autofs:",0)==0) {
        self.impl->config.auto_fullscreen_videos=msg.substr(11)=="1";self.impl->config.save();self.impl->sync_theme_to_tabs();self.impl->navigate("horeyeus://settings/");
    } else if(msg.rfind("cfg_smooth_media:",0)==0) {
        self.impl->config.smooth_media_playback=msg.substr(17)=="1";self.impl->config.save();self.impl->sync_theme_to_tabs();self.impl->navigate("horeyeus://settings/");
    } else if(msg.rfind("cfg_cleantrack:",0)==0) {
        self.impl->config.strip_tracking_params=msg.substr(15)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_tor_port:",0)==0) {
        try{int port=std::stoi(msg.substr(13));if(port>0&&port<=65535){self.impl->config.tor_socks_port=port;self.impl->config.save();}}catch(...) {}
    } else if(msg.rfind("cfg_vim_mode:",0)==0) {
        self.impl->config.vim_mode_enabled=msg.substr(13)=="1";
        [self.impl->cmd_field setHidden:!self.impl->config.vim_mode_enabled];self.impl->config.save();
    } else if(msg.rfind("cfg_homepage:",0)==0) {
        self.impl->config.homepage=horeyeus::normalize_browser_input(msg.substr(13),self.impl->config);self.impl->config.save();
    } else if(msg.rfind("cfg_zoom:",0)==0) {
        try{double z=std::stod(msg.substr(9))/100;if(std::isfinite(z))self.impl->config.default_zoom=std::clamp(z,0.5,2.5);self.impl->config.save();self.impl->apply_scale();}catch(...) {}
    } else if (msg == "cfg_export") {
        self.impl->show_toast("Exported config -> " + self.impl->config.export_config_to_file());
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        horeyeus::save_notes_store_json(msg.substr(11));
    } else if (msg.rfind("notes_save:", 0) == 0) {
        std::string saved = horeyeus::handle_notes_save_file_message(msg.substr(11));
        if (!saved.empty()) self.impl->show_toast("Saved note file -> " + saved);
    } else if (msg.rfind("cfg_import:", 0) == 0) {
        self.impl->config.import_config_text(msg.substr(11));
        self.impl->config.save();
        self.impl->sync_theme_to_tabs();
        self.impl->navigate("horeyeus://settings/");
    } else if (msg.rfind("ext_install:", 0) == 0) {
        horeyeus::HoreyeusExtension ext = horeyeus::ExtensionsManager::parse_json_payload(msg.substr(12));
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = [NSString stringWithUTF8String:("Install Extension: " + ext.name).c_str()];
        alert.informativeText = @"Use this extension GLOBALLY across all websites, or only on its target website? Auto-imported next session.";
        [alert addButtonWithTitle:@"Yes — Global"];
        [alert addButtonWithTitle:@"No — Specific Site"];
        [alert addButtonWithTitle:@"Cancel"];
        NSModalResponse resp = [alert runModal];
        if (resp != NSAlertThirdButtonReturn) {
            ext.global = (resp == NSAlertFirstButtonReturn);
            ext.enabled = true;
            if (ext.global) ext.site_pattern = "*";
            auto saved = self.impl->extensions.install_or_update(ext);
            NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(saved).c_str()];
            for (WKWebView* wv : self.impl->tabs) [wv evaluateJavaScript:njs completionHandler:nil];
            self.impl->show_toast("Installed live extension: " + saved.name);
        }
    } else if (msg.rfind("ext_save:", 0) == 0) {
        auto saved = self.impl->extensions.install_or_update(horeyeus::ExtensionsManager::parse_json_payload(msg.substr(9)));
        NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(saved).c_str()];
        for (WKWebView* wv : self.impl->tabs) [wv evaluateJavaScript:njs completionHandler:nil];
        self.impl->navigate("horeyeus://extensions/");
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        if (const auto* ex = self.impl->extensions.find(id)) {
            self.impl->extensions.set_enabled(id, !ex->enabled);
            if (const auto* up = self.impl->extensions.find(id)) {
                NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(*up).c_str()];
                for (WKWebView* wv : self.impl->tabs) [wv evaluateJavaScript:njs completionHandler:nil];
            }
            self.impl->navigate("horeyeus://extensions/");
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        self.impl->extensions.remove(id);
        NSString* rm = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_remove_script(id).c_str()];
        for (WKWebView* wv : self.impl->tabs) [wv evaluateJavaScript:rm completionHandler:nil];
        self.impl->navigate("horeyeus://extensions/");
    } else if (msg == "share_url") {
        self.impl->share_current_url();
    } else if (msg == "dl_clear_done:") {
        self.impl->downloads.clear();
        self.impl->navigate("horeyeus://downloads/");
    } else if (msg.rfind("site_save:", 0) == 0) {
        self.impl->privacy.save_site_data(msg.substr(10), "{}");
        self.impl->navigate("horeyeus://settings/?tab=privacy");
    } else if (msg.rfind("site_remove:", 0) == 0) {
        self.impl->privacy.remove_saved_site(msg.substr(12));
        self.impl->navigate("horeyeus://settings/?tab=privacy");
    } else if (msg == "site_clear_all:") {
        self.impl->privacy.clear_all_saved_sites();
        self.impl->navigate("horeyeus://settings/?tab=privacy");
    } else if (msg == "history_clear:") {
        self.impl->privacy.clear_history();
        self.impl->navigate("horeyeus://history/");
    } else if (msg.rfind("account_sync:", 0) == 0) {
        std::string payload = msg.substr(13);
        std::string u = horeyeus::extract_json_str(payload, "username");
        std::string tok = horeyeus::extract_json_str(payload, "token");
        int k = horeyeus::extract_json_num(payload, "karma", self.impl->account.karma);
        if (!u.empty() && !tok.empty()) {
            self.impl->account.username = u; self.impl->account.token = tok; self.impl->account.karma = k;
            horeyeus::save_account_session(self.impl->account, horeyeus::UserConfig::data_root_dir());
            if ([source hasPrefix:@"horeyeus://"]) self.impl->navigate("horeyeus://account/");
            self.impl->show_toast("Signed in unified account -> @" + u);
        }
    } else if (msg == "account_signout:") {
        self.impl->account = horeyeus::AccountSession{};
        horeyeus::clear_account_session(horeyeus::UserConfig::data_root_dir());
        if ([source hasPrefix:@"horeyeus://"]) self.impl->navigate("horeyeus://account/");
        self.impl->show_toast("Signed out of unified account");
    } else if (msg.rfind("cfg_auto_update:", 0) == 0) {
        self.impl->config.auto_update_enabled = (msg.substr(16) == "1");
        self.impl->config.save();
        self.impl->navigate("horeyeus://settings/");
    } else if (msg.rfind("cfg_strict_trk:", 0) == 0) {
        self.impl->config.strict_tracker_block_on_start = (msg.substr(15) == "1");
        self.impl->config.save();
        self.impl->navigate("horeyeus://settings/?tab=privacy");
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        self.impl->config.search_engine = msg.substr(11);
        self.impl->config.save();
    } else if (msg.rfind("bm_del_page:", 0) == 0) {
        self.impl->bookmarks.remove_page(msg.substr(12));
        self.impl->navigate("horeyeus://bookmarks/");
    }
}

- (void)applicationWillTerminate:(NSNotification*)notification { self.impl->privacy.shutdown_and_delete_cache(); }
@end

namespace horeyeus {

BrowserApp::BrowserApp(PrivacyManager& privacy, BookmarkManager& bookmarks, UserConfig& config)
    : impl_(std::make_unique<Impl>(privacy, bookmarks, config)) {}

BrowserApp::~BrowserApp() { impl_->privacy.shutdown_and_delete_cache(); }

void BrowserApp::init_ui(const std::string& initial_url) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        static HoreyeusBaseMacController* ctrl = [[HoreyeusBaseMacController alloc] init];
        ctrl.impl = impl_.get();
        ctrl.schemeHandler = [[HoreyeusBaseSchemeHandler alloc] init];
        ctrl.schemeHandler.impl = impl_.get();
        [NSApp setDelegate:ctrl];

        NSWindow* win = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(90, 90, 1340, 860)
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"HOR EYE US // by roman a. s. arco";
        win.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
        impl_->window = win;
        NSView* root = win.contentView;

        NSStackView* bar = [[NSStackView alloc] initWithFrame:NSZeroRect];
        bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        bar.spacing = 4;
        bar.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->top_bar = bar;
        auto addBtn = [&](NSString* title, SEL sel) {
            NSButton* b = [NSButton buttonWithTitle:title target:ctrl action:sel];
            b.bezelStyle = NSBezelStyleSmallSquare;
            [bar addArrangedSubview:b];
        };
        addBtn(@"\xE2\x86\x90", @selector(onBack:));
        addBtn(@"\xE2\x86\x92", @selector(onFwd:));
        addBtn(@"\xE2\x86\xBB", @selector(onReload:));
        addBtn(@"\xE2\x8C\x82", @selector(onHome:));
        NSTextField* urlField = [[NSTextField alloc] initWithFrame:NSZeroRect];
        urlField.target = ctrl; urlField.action = @selector(onUrlEnter:);
        impl_->url_field = urlField;
        [bar addArrangedSubview:urlField];
        addBtn(@"\xE2\x86\x93", @selector(onDownloads:));
        addBtn(@"\xE2\x86\x97", @selector(onShare:));
        addBtn(@"+", @selector(onNewTab:));
        addBtn(@"\xE2\x9A\x99", @selector(onSettings:));
        addBtn(@"\xE2\x8B\xAE", @selector(onMenu:));

        NSTabView* tv = [[NSTabView alloc] initWithFrame:NSZeroRect];
        tv.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->tab_view = tv;
        NSTextField* toast = [NSTextField labelWithString:@"HOR EYE US // 100% Free Native Browser (All Privacy Controls Opt-In)"];
        toast.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->toast_label = toast;
        NSTextField* cmd = [[NSTextField alloc] initWithFrame:NSZeroRect];
        cmd.placeholderString = @":isolate | :tor | :js | :scale 125 | :s | :rt | :rc | :theme | :q";
        cmd.target = ctrl; cmd.action = @selector(onCmdEnter:);
        cmd.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->cmd_field = cmd;
        [cmd setHidden:!impl_->config.vim_mode_enabled];

        impl_->bar_h = [bar.heightAnchor constraintEqualToConstant:38];
        impl_->toast_h = [toast.heightAnchor constraintEqualToConstant:18];
        impl_->cmd_h = [cmd.heightAnchor constraintEqualToConstant:(impl_->config.vim_mode_enabled ? 26 : 0)];
        [root addSubview:bar]; [root addSubview:tv]; [root addSubview:toast]; [root addSubview:cmd];
        [NSLayoutConstraint activateConstraints:@[
            [bar.topAnchor constraintEqualToAnchor:root.topAnchor],
            [bar.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [bar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            impl_->bar_h,
            [tv.topAnchor constraintEqualToAnchor:bar.bottomAnchor],
            [tv.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [tv.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            [tv.bottomAnchor constraintEqualToAnchor:toast.topAnchor],
            [toast.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:6],
            [toast.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-6],
            [toast.bottomAnchor constraintEqualToAnchor:cmd.topAnchor constant:-2],
            impl_->toast_h,
            [cmd.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:4],
            [cmd.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-4],
            [cmd.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-4],
            impl_->cmd_h,
        ]];

        std::string start_url = initial_url.empty() ? impl_->config.homepage : normalize_input_url(initial_url, impl_->config);
        HoreyeusBaseMacController* controller = ctrl;
        impl_->create_tab = [controller](const std::string& u, bool iso, bool tor) {
            [controller createTabWithUrl:[NSString stringWithUTF8String:u.c_str()] isolated:iso tor:tor];
        };
        [ctrl createTabWithUrl:[NSString stringWithUTF8String:start_url.c_str()] isolated:NO tor:NO];
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
}

void BrowserApp::run() { @autoreleasepool { [NSApp run]; } }

} // namespace horeyeus

#endif // defined(__APPLE__)
