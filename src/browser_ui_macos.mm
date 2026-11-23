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
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace prowseir {

namespace {

std::string normalize_input_url(const std::string& raw, const UserConfig& cfg) {
    std::string s = raw;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (s.empty() || s == "about:home") return "prowseir://home/";
    if (s == "about:bookmarks") return "prowseir://bookmarks/";
    if (s.rfind("?w ", 0) == 0) return "https://en.wikipedia.org/w/index.php?search=" + url_encode(s.substr(3));
    if (s.rfind("?s ", 0) == 0) return "https://scholar.google.com/scholar?q=" + url_encode(s.substr(3));
    if (s.rfind("?b ", 0) == 0) return "https://search.brave.com/search?q=" + url_encode(s.substr(3));
    if (s.rfind("?ddg ", 0) == 0) return "https://duckduckgo.com/?q=" + url_encode(s.substr(5));
    if (s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0 ||
        s.rfind("file://", 0) == 0 || s.rfind("prowseir://", 0) == 0) {
        return s;
    }
    if (s.find('.') != std::string::npos && s.find(' ') == std::string::npos) {
        return "https://" + s;
    }
    return cfg.search_url_for(url_encode(s));
}

std::string load_logo_svg() {
    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/prowseir.svg",
             exe.parent_path() / "Resources/assets/prowseir.svg",
             exe.parent_path() / "assets/prowseir.svg",
             fs::path("assets/prowseir.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
    }
    return {};
}

} // namespace

struct BrowserApp::Impl {
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;
    ExtensionsManager extensions;

    NSWindow* window = nil;
    NSTextField* url_field = nil;
    NSTextField* cmd_field = nil;
    NSTextField* toast_label = nil;
    NSTabView* tab_view = nil;
    std::vector<WKWebView*> tabs;

    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {
        extensions.init(config.extensions_dir());
    }

    std::string build_user_agent() const {
        return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Prowseir/1.0.0 (Base; Theme/" +
               config.theme_name() + ")";
    }

    void sync_theme_to_tabs() {
        NSString* ua = [NSString stringWithUTF8String:build_user_agent().c_str()];
        std::string js =
            "(function(){try{window.__PROWSEIR_THEME__=" + ExtensionsManager::js_string_literal(config.theme_name()) + ";"
            "window.__PROWSEIR_BROWSER__={product:'Prowseir',tier:'Base',version:'1.0.0',theme:window.__PROWSEIR_THEME__,bridge:true};"
            "window.dispatchEvent(new CustomEvent('prowseir-theme-change',{detail:{theme:window.__PROWSEIR_THEME__}}));}catch(_){}})();";
        NSString* njs = [NSString stringWithUTF8String:js.c_str()];
        for (WKWebView* wv : tabs) {
            wv.customUserAgent = ua;
            [wv evaluateJavaScript:njs completionHandler:nil];
        }
    }

    void apply_ext_live(const ProwseirExtension& ext) {
        NSString* njs = [NSString stringWithUTF8String:ExtensionsManager::build_live_apply_script(ext).c_str()];
        for (WKWebView* wv : tabs) {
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

    WKWebView* active_view() const {
        if (tabs.empty()) return nil;
        return tabs[active_index()];
    }

    void show_toast(const std::string& msg) {
        if (!toast_label) return;
        NSString* ns = [NSString stringWithUTF8String:msg.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
            [toast_label setStringValue:ns ?: @""];
        });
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

    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") {
            privacy.shutdown_and_delete_cache();
            [NSApp terminate:nil];
        } else if (cmd == "s" || cmd == "save") {
            std::vector<std::string> urls;
            for (WKWebView* wv : tabs) {
                if (wv.URL.absoluteString) urls.emplace_back([wv.URL.absoluteString UTF8String]);
            }
            privacy.save_all_browsing_data(urls, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rt" || cmd == "rmtrackers") {
            for (WKWebView* wv : tabs) {
                [wv evaluateJavaScript:[NSString stringWithUTF8String:kStripDomTrackersScript] completionHandler:nil];
            }
            privacy.remove_trackers({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rc" || cmd == "rmcookies") {
            for (WKWebView* wv : tabs) {
                [wv evaluateJavaScript:[NSString stringWithUTF8String:kClearDocCookiesScript] completionHandler:nil];
            }
            privacy.remove_all_cookies({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "c" || cmd == "clearcache") {
            privacy.purge_cache_now();
            show_toast("CACHE PURGED NOW (auto-deletes on close).");
        } else if (cmd.rfind("theme ", 0) == 0) {
            config.set_theme_by_name(cmd.substr(6));
            config.save();
            show_toast("Theme switched to: " + config.theme_name());
            navigate("prowseir://home/");
        } else if (cmd == "theme") {
            config.cycle_theme();
            config.save();
            show_toast("Theme switched to: " + config.theme_name());
            navigate("prowseir://home/");
        } else if (cmd.rfind("engine ", 0) == 0) {
            config.search_engine = cmd.substr(7);
            config.save();
            show_toast("Search engine set to: " + config.search_engine);
        } else if (cmd == "b" || cmd == "bm") {
            WKWebView* wv = active_view();
            if (wv && wv.URL.absoluteString) {
                std::string u([wv.URL.absoluteString UTF8String]);
                std::string t = wv.title ? std::string([wv.title UTF8String]) : u;
                bookmarks.add_or_update_page(u, t);
                show_toast("BOOKMARKED: " + t);
            }
        } else if (cmd == "bms" || cmd == "bookmarks") {
            navigate("prowseir://bookmarks/");
        } else if (cmd == "home") {
            navigate("prowseir://home/");
        } else if (!cmd.empty()) {
            navigate(cmd);
        }
    }
};

} // namespace prowseir

@interface ProwseirBaseSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, assign) prowseir::BrowserApp::Impl* impl;
@end

@implementation ProwseirBaseSchemeHandler
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    std::string host = urlSchemeTask.request.URL.host ? std::string([urlSchemeTask.request.URL.host UTF8String]) : "home";
    std::string body;
    std::string mime = "text/html";

    if (host == "logo") {
        body = prowseir::load_logo_svg();
        mime = "image/svg+xml";
    } else if (host == "creator") {
        body = prowseir::build_creator_arch_svg(self.impl->config.palette().fg);
        mime = "image/svg+xml";
    } else if (host == "bookmarks") {
        body = prowseir::build_bookmarks_page_html(self.impl->bookmarks, self.impl->config);
    } else if (host == "notes") {
        body = prowseir::build_notes_page_html(self.impl->config);
    } else if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        std::string full = urlSchemeTask.request.URL.absoluteString ? std::string([urlSchemeTask.request.URL.absoluteString UTF8String]) : "";
        if (full.find("tab=themes") != std::string::npos) tab = "themes";
        else if (full.find("tab=extensions") != std::string::npos) tab = "extensions";
        body = prowseir::build_settings_page_html(self.impl->config, self.impl->extensions, tab);
    } else {
        body = prowseir::build_home_page_html(self.impl->bookmarks, self.impl->config);
    }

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

@interface ProwseirBaseMacController : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, assign) prowseir::BrowserApp::Impl* impl;
@property (nonatomic, strong) ProwseirBaseSchemeHandler* schemeHandler;
@end

@implementation ProwseirBaseMacController

- (WKWebView*)createTabWithUrl:(NSString*)urlStr {
    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    cfg.preferences.javaScriptCanOpenWindowsAutomatically = self.impl->config.allow_popups ? YES : NO;
    [cfg setURLSchemeHandler:self.schemeHandler forURLScheme:@"prowseir"];
    WKUserContentController* ucc = [[WKUserContentController alloc] init];
    [ucc addScriptMessageHandler:self name:@"prowseir"];
    WKUserScript* boot = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:prowseir::kBootUserScript]
                                                injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                             forMainFrameOnly:NO];
    [ucc addUserScript:boot];
    std::string extBundle = self.impl->extensions.build_all_active_script();
    if (!extBundle.empty()) {
        WKUserScript* es = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:extBundle.c_str()]
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd
                                               forMainFrameOnly:YES];
        [ucc addUserScript:es];
    }
    cfg.userContentController = ucc;

    WKWebView* wv = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:cfg];
    wv.customUserAgent = [NSString stringWithUTF8String:self.impl->build_user_agent().c_str()];
    wv.navigationDelegate = self;
    wv.UIDelegate = self;
    NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:@(self.impl->tabs.size())];
    item.label = @"Tab";
    item.view = wv;
    [self.impl->tab_view addTabViewItem:item];
    [self.impl->tab_view selectTabViewItem:item];
    self.impl->tabs.push_back(wv);

    NSURL* u = [NSURL URLWithString:urlStr ?: @"prowseir://home/"];
    if (u) [wv loadRequest:[NSURLRequest requestWithURL:u]];
    return wv;
}

- (WKWebView*)webView:(WKWebView*)webView createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
  forNavigationAction:(WKNavigationAction*)navigationAction windowFeatures:(WKWindowFeatures*)windowFeatures {
    if (!self.impl->config.allow_popups) return nil;
    NSRect frame = NSMakeRect(140, 140, 860, 620);
    NSWindow* pwin = [[NSWindow alloc] initWithContentRect:frame
                                                 styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable)
                                                   backing:NSBackingStoreBuffered defer:NO];
    pwin.title = @"PROWSEIR POP-UP";
    WKWebView* pwv = [[WKWebView alloc] initWithFrame:pwin.contentView.bounds configuration:configuration];
    pwv.customUserAgent = [NSString stringWithUTF8String:self.impl->build_user_agent().c_str()];
    pwv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [pwin.contentView addSubview:pwv];
    [pwin makeKeyAndOrderFront:nil];
    return pwv;
}

- (void)onBack:(id)sender { [self.impl->active_view() goBack]; }
- (void)onFwd:(id)sender { [self.impl->active_view() goForward]; }
- (void)onReload:(id)sender { [self.impl->active_view() reload]; }
- (void)onHome:(id)sender { self.impl->navigate("prowseir://home/"); }
- (void)onNewTab:(id)sender { [self createTabWithUrl:@"prowseir://home/"]; }
- (void)onBookmark:(id)sender { self.impl->execute_command("b"); }
- (void)onBookmarks:(id)sender { self.impl->navigate("prowseir://bookmarks/"); }
- (void)onSettings:(id)sender { self.impl->navigate("prowseir://settings/"); }
- (void)onUrlEnter:(NSTextField*)sender {
    self.impl->navigate(std::string([[sender stringValue] UTF8String]));
}
- (void)onCmdEnter:(NSTextField*)sender {
    std::string raw([[sender stringValue] UTF8String]);
    [sender setStringValue:@""];
    self.impl->execute_command(raw);
}

- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if (![message.body isKindOfClass:[NSString class]]) return;
    std::string msg([(NSString*)message.body UTF8String]);
    if (msg == "open_cmd") {
        [self.impl->window makeFirstResponder:self.impl->cmd_field];
    } else if (msg == "cfg_theme:cycle") {
        self.impl->execute_command("theme");
        self.impl->sync_theme_to_tabs();
    } else if (msg.rfind("cfg_theme:", 0) == 0) {
        self.impl->config.set_theme_by_name(msg.substr(10));
        self.impl->config.save();
        self.impl->sync_theme_to_tabs();
        self.impl->navigate("prowseir://settings/?tab=themes");
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        self.impl->config.search_engine = msg.substr(11);
        self.impl->config.save();
        self.impl->show_toast("Search engine set to: " + self.impl->config.search_engine);
    } else if (msg.rfind("cfg_popups:", 0) == 0) {
        self.impl->config.allow_popups = (msg.substr(11) == "1");
        self.impl->config.save();
        self.impl->navigate("prowseir://settings/");
    } else if (msg == "cfg_export") {
        self.impl->show_toast("Exported config -> " + self.impl->config.export_config_to_file());
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        prowseir::save_notes_store_json(msg.substr(11));
    } else if (msg.rfind("notes_save:", 0) == 0) {
        std::string saved = prowseir::handle_notes_save_file_message(msg.substr(11));
        if (!saved.empty()) self.impl->show_toast("Saved note file -> " + saved);
    } else if (msg.rfind("cfg_import:", 0) == 0) {
        self.impl->config.import_config_text(msg.substr(11));
        self.impl->config.save();
        self.impl->sync_theme_to_tabs();
        self.impl->navigate("prowseir://settings/");
    } else if (msg.rfind("ext_install:", 0) == 0) {
        prowseir::ProwseirExtension ext = prowseir::ExtensionsManager::parse_json_payload(msg.substr(12));
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = [NSString stringWithUTF8String:("Install Extension: " + ext.name).c_str()];
        alert.informativeText = @"Use this extension GLOBALLY across all websites, or only on its specific target website? It will auto-import next session.";
        [alert addButtonWithTitle:@"Yes — Global (All Sites)"];
        [alert addButtonWithTitle:@"No — Specific Site Only"];
        [alert addButtonWithTitle:@"Cancel"];
        NSModalResponse resp = [alert runModal];
        if (resp != NSAlertThirdButtonReturn) {
            ext.global = (resp == NSAlertFirstButtonReturn);
            ext.enabled = true;
            if (ext.global) ext.site_pattern = "*";
            auto saved = self.impl->extensions.install_or_update(ext);
            self.impl->apply_ext_live(saved);
            self.impl->show_toast("Installed live extension: " + saved.name);
        }
    } else if (msg.rfind("ext_save:", 0) == 0) {
        auto saved = self.impl->extensions.install_or_update(prowseir::ExtensionsManager::parse_json_payload(msg.substr(9)));
        self.impl->apply_ext_live(saved);
        self.impl->navigate("prowseir://extensions/");
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        if (const auto* ex = self.impl->extensions.find(id)) {
            self.impl->extensions.set_enabled(id, !ex->enabled);
            if (const auto* up = self.impl->extensions.find(id)) self.impl->apply_ext_live(*up);
            self.impl->navigate("prowseir://extensions/");
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        self.impl->extensions.remove(id);
        NSString* rm = [NSString stringWithUTF8String:prowseir::ExtensionsManager::build_live_remove_script(id).c_str()];
        for (WKWebView* wv : self.impl->tabs) [wv evaluateJavaScript:rm completionHandler:nil];
        self.impl->navigate("prowseir://extensions/");
    } else if (msg.rfind("resources:", 0) == 0) {
        std::vector<std::string> hosts;
        std::istringstream ss(msg.substr(10));
        std::string h;
        while (std::getline(ss, h, ',')) if (!h.empty()) hosts.push_back(h);
        self.impl->privacy.observe_third_party_hosts(hosts);
    } else if (msg.rfind("bm_del_page:", 0) == 0) {
        self.impl->bookmarks.remove_page(msg.substr(12));
        self.impl->navigate("prowseir://bookmarks/");
    }
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    if (webView == self.impl->active_view() && webView.URL.absoluteString) {
        [self.impl->url_field setStringValue:webView.URL.absoluteString];
        self.impl->privacy.record_history([webView.URL.absoluteString UTF8String]);
    }
    for (NSTabViewItem* item in [self.impl->tab_view tabViewItems]) {
        if (item.view == webView && webView.title.length > 0) {
            item.label = [webView.title substringToIndex:MIN(webView.title.length, (NSUInteger)20)];
        }
    }
}

- (void)applicationWillTerminate:(NSNotification*)notification {
    self.impl->privacy.shutdown_and_delete_cache();
}
@end

namespace prowseir {

BrowserApp::BrowserApp(PrivacyManager& privacy,
                       BookmarkManager& bookmarks,
                       UserConfig& config)
    : impl_(std::make_unique<Impl>(privacy, bookmarks, config)) {}

BrowserApp::~BrowserApp() {
    impl_->privacy.shutdown_and_delete_cache();
}

void BrowserApp::init_ui(const std::string& initial_url) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        static ProwseirBaseMacController* ctrl = [[ProwseirBaseMacController alloc] init];
        ctrl.impl = impl_.get();
        ctrl.schemeHandler = [[ProwseirBaseSchemeHandler alloc] init];
        ctrl.schemeHandler.impl = impl_.get();
        [NSApp setDelegate:ctrl];

        NSRect frame = NSMakeRect(90, 90, 1320, 840);
        NSWindow* win = [[NSWindow alloc]
            initWithContentRect:frame
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"PROWSEIR BASE (FREE NO-AI BROWSER) // by roman a. s. arco";
        win.backgroundColor = [NSColor colorWithRed:0.035 green:0.043 blue:0.063 alpha:1.0];
        impl_->window = win;

        NSView* root = win.contentView;
        root.wantsLayer = YES;
        root.layer.backgroundColor = [[NSColor colorWithRed:0.035 green:0.043 blue:0.063 alpha:1.0] CGColor];

        NSStackView* bar = [[NSStackView alloc] initWithFrame:NSZeroRect];
        bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        bar.spacing = 4;
        bar.edgeInsets = NSEdgeInsetsMake(4, 6, 4, 6);
        bar.translatesAutoresizingMaskIntoConstraints = NO;

        auto addBtn = [&](NSString* title, SEL sel) {
            NSButton* b = [NSButton buttonWithTitle:title target:ctrl action:sel];
            b.bezelStyle = NSBezelStyleSmallSquare;
            [bar addArrangedSubview:b];
            return b;
        };

        addBtn(@"<", @selector(onBack:));
        addBtn(@">", @selector(onFwd:));
        addBtn(@"R", @selector(onReload:));
        addBtn(@"HOME", @selector(onHome:));

        NSTextField* urlField = [[NSTextField alloc] initWithFrame:NSZeroRect];
        urlField.placeholderString = @"Search (?w / ?s / ?b / ?ddg) or enter URL...";
        urlField.target = ctrl;
        urlField.action = @selector(onUrlEnter:);
        urlField.font = [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
        [urlField setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        impl_->url_field = urlField;
        [bar addArrangedSubview:urlField];

        addBtn(@"*", @selector(onBookmark:));
        addBtn(@"BM", @selector(onBookmarks:));
        addBtn(@"+", @selector(onNewTab:));
        addBtn(@"\xE2\x9A\x99", @selector(onSettings:));

        NSTabView* tv = [[NSTabView alloc] initWithFrame:NSZeroRect];
        tv.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->tab_view = tv;

        NSTextField* toast = [NSTextField labelWithString:@"PROWSEIR BASE (NO AI) // Auto-delete cache ON // by roman a. s. arco"];
        toast.textColor = [NSColor colorWithRed:1.0 green:0.83 blue:0.0 alpha:1.0];
        toast.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightBold];
        toast.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->toast_label = toast;

        NSTextField* cmd = [[NSTextField alloc] initWithFrame:NSZeroRect];
        cmd.placeholderString = @":s | :rt | :rc | :c | :theme | :engine <name> | :b | :bms | :q";
        cmd.target = ctrl;
        cmd.action = @selector(onCmdEnter:);
        cmd.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
        cmd.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->cmd_field = cmd;

        [root addSubview:bar];
        [root addSubview:tv];
        [root addSubview:toast];
        [root addSubview:cmd];

        [NSLayoutConstraint activateConstraints:@[
            [bar.topAnchor constraintEqualToAnchor:root.topAnchor],
            [bar.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [bar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            [bar.heightAnchor constraintEqualToConstant:38],

            [tv.topAnchor constraintEqualToAnchor:bar.bottomAnchor],
            [tv.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [tv.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            [tv.bottomAnchor constraintEqualToAnchor:toast.topAnchor],

            [toast.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:6],
            [toast.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-6],
            [toast.bottomAnchor constraintEqualToAnchor:cmd.topAnchor constant:-2],
            [toast.heightAnchor constraintEqualToConstant:18],

            [cmd.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:4],
            [cmd.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-4],
            [cmd.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-4],
            [cmd.heightAnchor constraintEqualToConstant:26],
        ]];

        std::string start_url = initial_url.empty() ? "prowseir://home/" : normalize_input_url(initial_url, impl_->config);
        [ctrl createTabWithUrl:[NSString stringWithUTF8String:start_url.c_str()]];
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
}

void BrowserApp::run() {
    @autoreleasepool {
        [NSApp run];
    }
}

} // namespace prowseir

#endif // defined(__APPLE__)
