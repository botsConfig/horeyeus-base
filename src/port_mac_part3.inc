// port_mac_part3.inc: macOS port of the Linux 2.7.0 features of "part 3" (page messages, built-in pages, load hooks).
// Included ONCE, at global scope, from browser_ui_macos.mm right after the last ObjC @implementation (the controller is
// complete there, so its methods can be called). It opens its own namespace horeyeus::p3; the prototypes that the
// controller, the scheme handler and the Impl call are declared near the top of browser_ui_macos.mm.
//
// Depends on (defined in another part of the 2.7.0 port, same names as src/browser_ui.cpp):
//   part 0: TabExtra + tab_extra(WKWebView*) (fields scroll, back_forward, last_pw_ms, picker_until_ms),
//           g_closed_tabs + closed_tabs_save(), g_site_prefs + site_prefs_save(),
//           g_page_info_target / g_page_info_tls / g_page_info_cookies / g_page_info_failed,
//           g_source_url / g_source_text, g_qr_url
//   shared header fix: password_gen.hpp (includes <openssl/rand.h>; needs a portable random source on macOS)
// Everything else (cookies, downloads, sessions, files, filter list, spell check, history titles) is native in here.

#import <objc/runtime.h>

#include "bookmarks.hpp"
#include "builtin_extra_pages.hpp"
#include "closed_tabs_store.hpp"
#include "content_scripts.hpp"
#include "data_import.hpp"
#include "filter_list.hpp"
#include "keybinds.hpp"
#include "password_gen.hpp"
#include "search_keywords.hpp"
#include "sessions_store.hpp"
#include "site_prefs.hpp"
#include "tools_pages.hpp"
#include "ui_data.hpp"
#include "ui_fix.hpp"
#include "ui_fix3.hpp"
#include "ui_fix4.hpp"
#include "ui_gaps.hpp"
#include "ui_life.hpp"
#include "ui_save.hpp"
#include "ui_sugg.hpp"

// A button of the toast row ("Undo"): the target must stay alive, so the button owns it (associated object).
@interface HoreyeusP3Action : NSObject
@property (nonatomic, copy) void (^block)(void);
- (void)fire:(id)sender;
@end

@implementation HoreyeusP3Action
- (void)fire:(id)sender {
    void (^b)(void) = self.block;
    self.block = nil;
    if (b) b();
}
@end

namespace horeyeus {
namespace p3 {

using Impl = BrowserApp::Impl;
namespace pfs = std::filesystem;

// ==================== SMALL HELPERS ====================
static int64_t mono_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static NSString* nss(const std::string& s) {
    NSString* r = [NSString stringWithUTF8String:s.c_str()];
    return r ? r : @"";
}
static std::string stdstr(NSString* s) { return s ? std::string(s.UTF8String ? s.UTF8String : "") : std::string(); }
static bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
static bool is_web(const std::string& u) { return starts(u, "http://") || starts(u, "https://"); }
static std::string trim_ws(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
static std::string js_lit(const std::string& s) { return content_scripts_detail::js_literal(s); }
static void eval_js(WKWebView* wv, const std::string& js) {
    if (wv && !js.empty()) [wv evaluateJavaScript:nss(js) completionHandler:nil];
}
static std::string url_of(WKWebView* wv) { return wv ? stdstr(wv.URL.absoluteString) : std::string(); }
static NSMapTable<WKWebView*, NSString*>* lazy_urls();  // tabs opened from a session that never loaded yet (below)
// The address of a tab; a lazy tab that has not loaded yet reports the address it will load.
static std::string tab_url(WKWebView* wv) {
    NSString* lazy = wv ? [lazy_urls() objectForKey:wv] : nil;
    return lazy ? stdstr(lazy) : url_of(wv);
}

// The string members of a JSON object text (false for anything else: not an object, other value types, too deep).
static bool json_members(const std::string& payload, std::map<std::string, std::string>& out) {
    passkeys::Json j;
    if (payload.size() > 4096 || !passkeys::json_parse(payload, j, 4) || !j.is_object()) return false;
    for (const auto& m : j.members) {
        if (!m.second.is_string()) return false;
        out[m.first] = m.second.string;
    }
    return true;
}

// Is the view a tab of ours, and what kind: index in impl->tabs (tabs.size() when not a tab).
static bool tab_private(Impl* impl, size_t i) {
    return i < impl->tabs.size() && (impl->tab_isolated[i] || impl->tab_tor[i] || impl->config.tor_whole_browser);
}
static bool tab_is_goudp(Impl* impl, size_t i) { return i < impl->tab_goudp.size() && impl->tab_goudp[i] != nil; }

// Reloads every tab whose address starts with `prefix` (a built-in page that must show new data).
static void reload_pages(Impl* impl, const std::string& prefix) {
    for (WKWebView* wv : impl->tabs)
        if (starts(url_of(wv), prefix.c_str())) [wv reload];
}

// ==================== STATE OWNED BY THIS PART ====================
static ui_fix4::HistoryTitles& history_titles() {  // memory only
    static ui_fix4::HistoryTitles t;
    return t;
}
static NSMapTable<WKWebView*, NSString*>* lazy_urls() {  // tabs opened from a session that never loaded yet
    static NSMapTable<WKWebView*, NSString*>* t = [NSMapTable weakToStrongObjectsMapTable];
    return t;
}
static bool g_lazy_hold = false;  // set while a lazy tab is added: the selection that addTabWithView makes must not load it
static NSMapTable<WKWebView*, NSNumber*>* error_marks() {  // 1 = error page loading, 2 = error page committed
    static NSMapTable<WKWebView*, NSNumber*>* t = [NSMapTable weakToStrongObjectsMapTable];
    return t;
}
static NSMapTable<WKWebView*, NSString*>* https_chosen() {  // https address the browser chose itself, for the HTTP fallback
    static NSMapTable<WKWebView*, NSString*>* t = [NSMapTable weakToStrongObjectsMapTable];
    return t;
}
struct TypedState {
    std::string raw, url;
    long long at = 0;
};
static TypedState g_typed;  // what the user typed last and what it became (error page search link)

bool view_shows_error_page(WKWebView* wv) {  // for the address-bar badge: "Not secure" after a failed load
    NSNumber* n = wv ? [error_marks() objectForKey:wv] : nil;
    return n && n.intValue == 2;
}

bool owns(const std::string& msg) {
    for (const char* name : kPart3Messages)
        if (msg.rfind(name, 0) == 0) return true;
    return false;
}

// ==================== NATIVE DIALOGS, FILES, TOAST WITH A BUTTON ====================
static std::string choose_path(const std::string& title, bool save, const std::string& name) {
    if (save) {
        NSSavePanel* p = [NSSavePanel savePanel];
        p.title = nss(title);
        p.nameFieldStringValue = nss(name);
        p.canCreateDirectories = YES;
        if ([p runModal] == NSModalResponseOK && p.URL.path) return stdstr(p.URL.path);
        return std::string();
    }
    NSOpenPanel* p = [NSOpenPanel openPanel];
    p.title = nss(title);
    p.canChooseFiles = YES;
    p.canChooseDirectories = NO;
    p.allowsMultipleSelection = NO;
    if ([p runModal] == NSModalResponseOK && p.URL.path) return stdstr(p.URL.path);
    return std::string();
}

// Text with a button in the toast row; the button goes away after 6 seconds or when it is used.
static void toast_action(Impl* impl, const std::string& text, const std::string& label, std::function<void()> fn) {
    impl->show_toast(text);
    NSTextField* tl = impl->toast_label;
    if (!tl || !tl.superview) return;
    static NSButton* current = nil;
    if (current) { [current removeFromSuperview]; current = nil; }
    HoreyeusP3Action* act = [[HoreyeusP3Action alloc] init];
    NSButton* b = [NSButton buttonWithTitle:nss(label) target:act action:@selector(fire:)];
    b.bezelStyle = NSBezelStyleInline;
    b.translatesAutoresizingMaskIntoConstraints = NO;
    objc_setAssociatedObject(b, "hy_p3_action", act, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    __weak NSButton* weakB = b;
    act.block = ^{
        fn();
        NSButton* bb = weakB;
        if (bb) [bb removeFromSuperview];
        if (current == bb) current = nil;
    };
    [tl.superview addSubview:b];
    [NSLayoutConstraint activateConstraints:@[
        [b.trailingAnchor constraintEqualToAnchor:tl.superview.trailingAnchor constant:-12],
        [b.centerYAnchor constraintEqualToAnchor:tl.centerYAnchor]]];
    current = b;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        NSButton* bb = weakB;
        if (!bb) return;
        [bb removeFromSuperview];
        if (current == bb) current = nil;
    });
}

// ==================== TABS ====================
// Opens an address as a new tab. foreground=false keeps the tab that was shown selected.
static WKWebView* open_tab(HoreyeusBaseMacController* c, const std::string& url, bool foreground, bool iso, bool tor, bool pinned = false) {
    Impl* impl = c.impl;
    WKWebView* prev = impl->active_view();
    WKWebView* wv = [c createTabWithUrl:nss(url) isolated:(iso ? YES : NO) tor:(tor ? YES : NO)];
    if (!wv) return nil;
    if (pinned) {
        const size_t idx = impl->index_of(wv);
        if (idx < impl->tabs.size()) [c setPinned:YES atIndex:static_cast<NSInteger>(idx) announce:NO];
    }
    if (!foreground && prev) {
        const size_t pi = impl->index_of(prev);
        if (pi < impl->tabs.size()) [c selectTabAtIndex:static_cast<NSInteger>(pi)];
    }
    return wv;
}

// [life] A76: a tab restored from a session loads when it is first shown.
static WKWebView* open_lazy_tab(HoreyeusBaseMacController* c, const std::string& url, bool pinned) {
    Impl* impl = c.impl;
    WKWebView* wv = [c makeWebViewIsolated:NO tor:NO];
    g_lazy_hold = true;
    [c addTabWithView:wv isolated:NO tor:NO];
    g_lazy_hold = false;
    [lazy_urls() setObject:nss(url) forKey:wv];
    if (pinned) {
        const size_t idx = impl->index_of(wv);
        if (idx < impl->tabs.size()) [c setPinned:YES atIndex:static_cast<NSInteger>(idx) announce:NO];
    }
    return wv;
}

void tab_selected(HoreyeusBaseMacController* c, NSTabView* tabView, NSTabViewItem* item) {
    (void)c;
    (void)tabView;
    if (g_lazy_hold || !item) return;
    WKWebView* wv = (WKWebView*)item.view;
    if (![wv isKindOfClass:[WKWebView class]]) return;
    NSString* u = [lazy_urls() objectForKey:wv];
    if (!u) return;
    [lazy_urls() removeObjectForKey:wv];
    NSURL* url = [NSURL URLWithString:u];
    if (url) [wv loadRequest:[NSURLRequest requestWithURL:url]];
}

// ==================== PER-VIEW SETTINGS ====================
// Smallest text size, user agent and pop-ups of the site a view shows (never for private tabs).
static void apply_view_settings(Impl* impl, WKWebView* wv, const std::string& url, bool priv) {
    if (!wv) return;
    const bool web = is_web(url);
    wv.configuration.preferences.minimumFontSize = static_cast<CGFloat>(ui_fix::min_font_for_page(web, impl->config.min_font_size));
    const bool use_prefs = web && !priv;
    const std::string host = use_prefs ? SitePrefs::host_of(url) : std::string();
    const std::string ua = use_prefs ? g_site_prefs.user_agent(host) : std::string();
    wv.customUserAgent = nss(ua.empty() ? impl->build_user_agent() : ua);
    const Perm popups = host.empty() ? Perm::Ask : g_site_prefs.permission(host, "popups");
    const bool allow = popups == Perm::Allow ? true : popups == Perm::Block ? false : impl->config.allow_popups;
    wv.configuration.preferences.javaScriptCanOpenWindowsAutomatically = allow ? YES : NO;
}

static void apply_all_view_settings(Impl* impl) {
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        if (tab_is_goudp(impl, i)) continue;
        apply_view_settings(impl, impl->tabs[i], url_of(impl->tabs[i]), tab_private(impl, i));
    }
}

// ==================== FORCED DARK MODE, HIDDEN ELEMENTS ====================
static std::string dark_apply_js() {
    return "(function(){try{var D=document;if(window.__horeyeusFD)return;var css=" + js_lit(force_dark_css()) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);window.__horeyeusFD=sh;return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);window.__horeyeusFD=s;}catch(_){}})()";
}
static std::string dark_remove_js() {
    return "(function(){try{var h=window.__horeyeusFD;if(!h)return;"
           "if(typeof CSSStyleSheet!=='undefined'&&h instanceof CSSStyleSheet){document.adoptedStyleSheets=document.adoptedStyleSheets.filter(function(x){return x!==h;});}"
           "else if(h.parentNode){h.parentNode.removeChild(h);}window.__horeyeusFD=null;}catch(_){}})()";
}
static std::string site_css_js(const std::string& css) {
    return "(function(){try{var D=document,css=" + js_lit(css) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);}catch(_){}})()";
}
static std::string web_only(const std::string& script) { return "if(/^https?:$/.test(location.protocol)){" + script + "\n}"; }

static void force_dark_apply(Impl* impl, WKWebView* wv) {
    if (!wv || !is_web(url_of(wv))) return;
    __weak WKWebView* weak = wv;
    auto alive = impl->alive;
    [wv evaluateJavaScript:nss(force_dark_guard_js()) completionHandler:^(id result, NSError* err) {
        WKWebView* v = weak;
        if (!v || err || !alive || !alive->load() || !impl->config.force_dark_web) return;
        if (![result isKindOfClass:[NSNumber class]] || ![(NSNumber*)result boolValue]) return;
        if (!is_web(url_of(v))) return;
        eval_js(v, dark_apply_js());
    }];
}

// ==================== ADBLOCK: THE USER'S FILTER LIST AS A WKContentRuleList ====================
static WKContentRuleList* g_rules = nil;
static NSHashTable<WKUserContentController*>* g_uccs = nil;  // weak: every content controller that was given the rule list
static uint64_t g_rules_gen = 0;

static void rules_apply_to_all() {
    for (WKUserContentController* ucc in g_uccs.allObjects) {
        [ucc removeAllContentRuleLists];
        if (g_rules) [ucc addContentRuleList:g_rules];
    }
}

static void filter_reload(Impl* impl) {
    const uint64_t gen = ++g_rules_gen;
    const UserConfig& cfg = impl->config;
    if (!cfg.adblock_enabled || !cfg.filter_list_file_exists()) {
        const bool had = g_rules != nil;
        g_rules = nil;
        rules_apply_to_all();
        if (had) impl->show_toast("Filter list: blocking is off.");
        else if (cfg.adblock_enabled) impl->show_toast("Filter list: choose a file that exists in Settings -> Privacy.");
        return;
    }
    const std::string path = cfg.filter_list_path;
    auto alive = impl->alive;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string json, error;
        size_t skipped = 0, rules = 0;
        std::error_code ec;
        const auto size = pfs::file_size(path, ec);
        if (ec || size > 20u * 1024u * 1024u) {
            error = ec ? "The filter list could not be read." : "The filter list is larger than 20 MB.";
        } else {
            std::ifstream in(path, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            json = abp_to_content_rules_json(text, 50000, &skipped);
            rules = count_rules(json);
            if (rules == 0) error = "The filter list holds no rules this browser can use.";
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!alive || !alive->load() || gen != g_rules_gen) return;
            if (!error.empty()) { impl->show_toast(error); return; }
            [[WKContentRuleListStore defaultStore] compileContentRuleListForIdentifier:@"prowseir-list"
                                                                encodedContentRuleList:nss(json)
                                                                     completionHandler:^(WKContentRuleList* list, NSError* err) {
                if (!alive || !alive->load() || gen != g_rules_gen) return;
                if (!list) {
                    impl->show_toast("The filter list was refused: " + (err ? stdstr(err.localizedDescription) : std::string("unknown error")));
                    return;
                }
                g_rules = list;
                rules_apply_to_all();
                for (WKWebView* wv : impl->tabs) if ([wv.URL.scheme hasPrefix:@"http"]) [wv reload];
                impl->show_toast("Filter list loaded: " + std::to_string(rules) + " rules" +
                                 (skipped ? ", " + std::to_string(skipped) + " not supported" : std::string()));
            }];
        });
    });
}

// Spell check: the system's continuous spell checking, for web views started after the change.
static void spell_apply(Impl* impl) {
    NSUserDefaults* d = [NSUserDefaults standardUserDefaults];
    [d setBool:(impl->config.spell_check ? YES : NO) forKey:@"WebContinuousSpellCheckingEnabled"];
    const std::string langs = UserConfig::sanitize_spell_languages(impl->config.spell_check_languages);
    if (!langs.empty()) {
        const std::string first = langs.substr(0, langs.find(','));
        [[NSSpellChecker sharedSpellChecker] setLanguage:nss(first)];
    }
}

// ==================== COOKIES ====================
static std::string cookie_key(NSString* domain) {
    std::string d = stdstr(domain);
    while (!d.empty() && d.front() == '.') d.erase(d.begin());
    for (auto& ch : d) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (d.rfind("www.", 0) == 0) d.erase(0, 4);
    return d;
}
static bool under_site(const std::string& key, const std::string& site) {
    return key == site || (key.size() > site.size() && key.compare(key.size() - site.size(), site.size(), site) == 0 &&
                           key[key.size() - site.size() - 1] == '.');
}

// The cookies of the shared profile; values are never read. with_names adds name, path, flags and expiry.
static void read_cookies(Impl* impl, bool with_names, std::function<void(std::vector<CookieRow>)> done) {
    WKHTTPCookieStore* store = impl->shared_store.httpCookieStore;
    [store getAllCookies:^(NSArray<NSHTTPCookie*>* cookies) {
        std::vector<CookieRow> rows;
        for (NSHTTPCookie* ck in cookies) {
            if (rows.size() >= 20000) break;
            CookieRow r;
            r.domain = stdstr(ck.domain);
            if (with_names) {
                r.name = stdstr(ck.name);
                r.path = ck.path.length ? stdstr(ck.path) : std::string("/");
                r.secure = ck.isSecure;
                r.http_only = ck.isHTTPOnly;
                r.expires = ck.expiresDate ? static_cast<int64_t>(ck.expiresDate.timeIntervalSince1970) : 0;
            }
            rows.push_back(std::move(r));
        }
        done(std::move(rows));
    }];
}

static void delete_cookies(Impl* impl, const std::string& site_arg, const std::string& name_arg) {
    const std::string site = site_arg, name = name_arg;  // the block keeps its own copies
    WKHTTPCookieStore* store = impl->shared_store.httpCookieStore;
    auto alive = impl->alive;
    [store getAllCookies:^(NSArray<NSHTTPCookie*>* cookies) {
        if (!alive || !alive->load()) return;
        // One cookie: prefer the one on exactly that domain, else any on the site. A whole site: every cookie under it.
        bool exact = false;
        if (!name.empty())
            for (NSHTTPCookie* ck in cookies)
                if (cookie_key(ck.domain) == site && stdstr(ck.name) == name) exact = true;
        int removed = 0;
        for (NSHTTPCookie* ck in cookies) {
            const std::string key = cookie_key(ck.domain);
            const bool hit = name.empty() ? under_site(key, site)
                                          : (exact ? key == site : under_site(key, site)) && stdstr(ck.name) == name;
            if (!hit) continue;
            [store deleteCookie:ck completionHandler:^{}];
            ++removed;
        }
        impl->update_toolbar_state();
        reload_pages(impl, "horeyeus://cookies");
        impl->show_toast(removed ? "Deleted " + std::to_string(removed) + (removed == 1 ? " cookie" : " cookies") + " of " + site
                                 : std::string("No matching cookie found."));
    }];
}

// Everything one site stored in the profile of this view (cookies, storage, caches).
static void clear_site_data(Impl* impl, WKWebView* wv, const std::string& host_arg) {
    const std::string host = host_arg;  // the block keeps its own copy
    WKWebsiteDataStore* store = wv.configuration.websiteDataStore;
    auto alive = impl->alive;
    __weak WKWebView* weak = wv;
    NSSet<NSString*>* all = [WKWebsiteDataStore allWebsiteDataTypes];
    [store fetchDataRecordsOfTypes:all completionHandler:^(NSArray<WKWebsiteDataRecord*>* records) {
        NSMutableArray<WKWebsiteDataRecord*>* hit = [NSMutableArray array];
        for (WKWebsiteDataRecord* rec in records) {
            const std::string dn = stdstr(rec.displayName);
            if (!dn.empty() && (host == dn || under_site(host, dn))) [hit addObject:rec];
        }
        [store removeDataOfTypes:all forDataRecords:hit completionHandler:^{
            if (!alive || !alive->load()) return;
            WKWebView* v = weak;
            if (v) [v reload];
            impl->update_toolbar_state();
            impl->show_toast("Deleted the data of " + host);
        }];
    }];
}

// ==================== PAGE SERVING (horeyeus:// hosts added or changed in 2.7.0) ====================
static void send_task(id<WKURLSchemeTask> task, const std::string& body, const std::string& mime) {
    NSData* data = [NSData dataWithBytes:body.data() length:body.size()];
    NSURLResponse* resp = [[NSURLResponse alloc] initWithURL:task.request.URL
                                                    MIMEType:nss(mime)
                                       expectedContentLength:static_cast<NSInteger>(data.length)
                                            textEncodingName:@"utf-8"];
    [task didReceiveResponse:resp];
    [task didReceiveData:data];
    [task didFinish];
}
static void send_html(Impl* impl, id<WKURLSchemeTask> task, const std::string& html) {
    send_task(task, finish_builtin_page(html, impl->config, false), "text/html");
}

static std::string sessions_dir() { return (pfs::path(UserConfig::data_root_dir()) / "sessions").string(); }
static bool session_url_ok(const std::string& u) { return u.size() < 4096 && is_web(u); }

static std::string shortcut_rows(Impl* impl) {
    auto q = [](const std::string& v) {
        std::string o = "\"";
        for (const char ch : v) {
            if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
            else if (static_cast<unsigned char>(ch) < 0x20) o += ' ';
            else o += ch;
        }
        return o + "\"";
    };
    std::string rows = "[";
    bool first = true;
    for (const auto& a : keybinds::actions()) {
        if (!first) rows += ",";
        first = false;
        rows += "{\"action\":" + q(a.label) + ",\"keys\":[";
        bool fk = true;
        for (const auto& cmb : impl->keymap.combos(a.id)) {
            if (!fk) rows += ",";
            fk = false;
            rows += q(keybinds::display(cmb));
        }
        rows += "]}";
    }
    return rows + "]";
}

std::vector<SettingsKeywordRow> keyword_rows(const UserConfig& cfg) {
    std::vector<SettingsKeywordRow> rows;  // empty = the page lists the built-in keywords
    if (!cfg.search_keywords.empty())
        for (const auto& k : parse_keywords(cfg.search_keywords)) rows.push_back({k.key, k.name, k.url_template});
    return rows;
}

// Returns true when this part answers the host (the scheme handler then does nothing more).
bool serve_page(HoreyeusBaseSchemeHandler* h, id<WKURLSchemeTask> task, const std::string& host) {
    Impl* impl = h.impl;
    if (!impl) return false;
    UserConfig& cfg = impl->config;
    if (host == "cookies" || host == "privacy-report") {
        // Cookie lists come from the cookie store of the shared profile: the answer is sent when it arrives.
        if (!h.waiting) h.waiting = [NSHashTable hashTableWithOptions:NSPointerFunctionsStrongMemory | NSPointerFunctionsObjectPointerPersonality];
        [h.waiting addObject:task];
        __weak HoreyeusBaseSchemeHandler* weakH = h;
        auto alive = impl->alive;
        const bool report = host == "privacy-report";
        std::vector<std::pair<std::string, int>> top;
        size_t blocked_total = 0;
        if (report) {  // [data] A48/A61: tracker counts (memory only, this session) and the cookie totals
            const auto all_blocked = impl->privacy.top_blocked(100000);
            for (const auto& b : all_blocked) blocked_total += static_cast<size_t>(b.second);
            top.assign(all_blocked.begin(), all_blocked.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(all_blocked.size(), 10)));
        }
        read_cookies(impl, !report, [=](std::vector<CookieRow> rows) {
            HoreyeusBaseSchemeHandler* sh = weakH;
            if (!sh || !alive || !alive->load() || ![sh.waiting containsObject:task]) return;
            [sh.waiting removeObject:task];
            if (report) {
                const int sites = static_cast<int>(group_cookies_by_site(rows).size());
                send_html(impl, task, privacy_report_html(ui_data::privacy_report_json(top, sites, static_cast<int>(rows.size()), blocked_total), &impl->config));
            } else {
                send_html(impl, task, cookies_html(cookies_to_json(rows), &impl->config));
            }
        });
        return true;
    }
    if (host == "sessions") { send_html(impl, task, sessions_html(list_sessions(sessions_dir()), &cfg)); return true; }
    if (host == "shortcuts") { send_html(impl, task, shortcuts_help_html(shortcut_rows(impl), &cfg)); return true; }
    if (host == "source") { send_html(impl, task, source_view_html(g_source_url, g_source_text, &cfg)); return true; }
    if (host == "qr") {  // [keys] A95: the address is the last "QR code" share choice, kept in memory only
        namespace d = tools_pages_detail;
        const std::string svg = qr_svg(g_qr_url);
        const std::string body = svg.empty()
            ? "<section class=\"card\"><p>" + std::string(g_qr_url.empty() ? "There is no address to show." : "This address is too long for a QR code (up to 213 bytes).") + "</p></section>"
            : "<section class=\"card\">" + svg + "<p class=\"muted\">" + d::esc(g_qr_url) + "</p></section>";
        send_html(impl, task, d::page("QR code", "Scan it with a phone", "", body, "", "QR code", &cfg));
        return true;
    }
    if (host == "page-info") {
        PageInfoData d;
        d.url = g_page_info_target;
        d.host = SitePrefs::host_of(d.url);
        d.secure = !g_page_info_failed && addrbar::security_state(d.url, false) == addrbar::Security::Secure;
        d.tls_summary = g_page_info_tls;
        d.cookie_count = g_page_info_cookies;
        d.tracker_count = static_cast<int>(impl->privacy.stats().observed_trackers);
        if (!d.host.empty()) {
            static const char* const kKinds[] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
            d.perms_json = "{";
            for (size_t i = 0; i < 6; ++i) {
                const Perm p = g_site_prefs.permission(d.host, kKinds[i]);
                d.perms_json += std::string(i ? "," : "") + "\"" + kKinds[i] + "\":\"" + (p == Perm::Allow ? "allow" : p == Perm::Block ? "block" : i == 5 ? "allow" : "ask") + "\"";  // [gaps] A86
            }
            d.perms_json += "}";
        }
        send_html(impl, task, page_info_html(d, &cfg));
        return true;
    }
    if (host == "site-settings") {
        std::vector<std::array<std::string, 3>> presets;
        for (const auto& u : ua_presets()) presets.push_back({u.id, u.label, u.ua});
        send_html(impl, task, ui_gaps::autoplay_without_ask(site_settings_html(g_site_prefs.to_json(), presets, &cfg)));  // [gaps] A86
        return true;
    }
    if (host == "clear-data") { send_html(impl, task, clear_data_html(&cfg)); return true; }
    if (host == "recently-closed") { send_html(impl, task, recently_closed_html(g_closed_tabs.to_json(), 0, &cfg)); return true; }
    if (host == "history") {
        const auto& urls = impl->privacy.history();
        std::vector<HistoryEntry> entries;
        entries.reserve(urls.size());
        for (size_t i = 0; i < urls.size(); ++i) entries.push_back({urls[i], impl->privacy.history_time(i), history_titles().get(urls[i])});  // [fix4] 3
        const long long now = static_cast<long long>(std::time(nullptr));
        send_html(impl, task, build_history_page_dated_html(entries, cfg, now, history_local_utc_offset_sec(now)));
        return true;
    }
    if (host == "downloads") {
        impl->refresh_download_progress();
        send_html(impl, task, build_downloads_page_html(impl->downloads, cfg, cfg.download_folder(platform::downloads_dir()).string(), nullptr));
        return true;
    }
    if (host == "onboarding" || host == "reskins") {
        // [data] B59: the first-run pages offer the "Bring your bookmarks" step when another browser's profile was found.
        const bool first_run = host == "onboarding" || !cfg.beta.prompted;
        const std::vector<std::string> import_browsers = first_run ? ui_data::import_browser_names(data_import::detect_profiles()) : std::vector<std::string>();
        const std::vector<std::string>* ib = import_browsers.empty() ? nullptr : &import_browsers;
        send_html(impl, task, host == "onboarding" ? build_onboarding_page_html(cfg, ib) : build_reskins_page_html(cfg, first_run, ib));
        return true;
    }
    return false;
}

// ==================== LOAD HOOKS ====================
// Records what the user typed and what it became (B53/B76 HTTP fallback, B86 search offer). Called by navigate_in.
void note_navigation(WKWebView* wv, const std::string& raw, const std::string& resolved) {
    if (!wv || raw == resolved || !is_web(resolved)) return;
    g_typed.raw = raw;
    g_typed.url = resolved;
    g_typed.at = static_cast<long long>(std::time(nullptr));
    const size_t sch = raw.find("://");
    const bool typed_scheme = sch != std::string::npos && raw.find_first_of("/?# ") > sch;
    const bool chosen = starts(resolved, "https://") && !typed_scheme && !starts(raw, "go://");
    if (chosen) [https_chosen() setObject:nss(resolved) forKey:wv]; else [https_chosen() removeObjectForKey:wv];
}

// Policy hook. 0 = go on as before, 1 = cancel (this part took over), 2 = allow (an offline reading copy).
int policy_hook(HoreyeusBaseMacController* c, WKWebView* wv, WKNavigationAction* action) {
    Impl* impl = c.impl;
    NSURL* nurl = action.request.URL;
    const std::string uri = nurl ? stdstr(nurl.absoluteString) : std::string();
    const size_t ti = impl->index_of(wv);
    if (ti >= impl->tabs.size() || uri.empty()) return 0;
    const bool main_frame = !action.targetFrame || action.targetFrame.mainFrame;
    // A saved offline copy of a reading-list page: the only file: address a tab may open.
    if (starts(uri, "file://")) {
        if (!main_frame) return 0;
        const pfs::path off = pfs::path(impl->bookmarks.storage_dir()) / "reading_offline";
        std::error_code oec;
        const bool ok = fix3::is_offline_copy_uri(uri, off.string()) || fix3::is_offline_copy_uri(uri, pfs::weakly_canonical(off, oec).string());
        return ok ? 2 : 0;
    }
    if (!is_web(uri)) return 0;
    if (main_frame) {
        // The navigation under way is a back/forward step: the page opens at the scroll position it was left at.
        tab_extra(wv).back_forward = action.navigationType == WKNavigationTypeBackForward;
        // Per-site settings for the site this navigation goes to (not for loads a script started on its own).
        if (action.navigationType != WKNavigationTypeOther && !tab_is_goudp(impl, ti))
            apply_view_settings(impl, wv, uri, tab_private(impl, ti));
    }
    // [life] A43: Cmd+click and middle-click on a link open a background tab (Shift: in front), with the privacy mode of the tab
    // the click was in. Command counts as Ctrl on this port. Only a link click counts.
    if (action.navigationType == WKNavigationTypeLinkActivated && main_frame && !tab_is_goudp(impl, ti)) {
        unsigned mods = 0;
        const NSEventModifierFlags f = action.modifierFlags;
        if (f & NSEventModifierFlagShift) mods |= ui_life::kModShift;
        if (f & NSEventModifierFlagCommand) mods |= ui_life::kModCtrl;
        if (f & NSEventModifierFlagOption) mods |= ui_life::kModAlt;
        const unsigned button = action.buttonNumber == 4 ? 2u : (action.buttonNumber == 2 ? 3u : 1u);  // WebKit: 1 left, 2 right, 4 middle
        const ui_life::LinkOpen lo = ui_life::link_open_mode(true, true, button, mods);
        if (lo != ui_life::LinkOpen::Normal) {
            const ui_life::TabMode m = ui_life::inherited_tab_mode(impl->tab_isolated[ti], impl->tab_tor[ti], impl->config.tor_whole_browser);
            dispatch_async(dispatch_get_main_queue(), ^{ open_tab(c, uri, lo == ui_life::LinkOpen::Foreground, m.isolated, m.tor); });
            return 1;
        }
    }
    return 0;
}

// A page committed: remembered site zoom, site settings, the error-page mark.
void on_commit(HoreyeusBaseMacController* c, WKWebView* wv) {
    Impl* impl = c.impl;
    const size_t i = impl->index_of(wv);
    if (i >= impl->tabs.size()) return;
    const std::string u = url_of(wv);
    NSNumber* mark = [error_marks() objectForKey:wv];
    if (mark && mark.intValue == 1) [error_marks() setObject:@2 forKey:wv]; else [error_marks() removeObjectForKey:wv];
    if (!mark || mark.intValue != 1) [https_chosen() removeObjectForKey:wv];  // a page that really loaded ends the HTTP offer
    if (tab_is_goudp(impl, i)) return;
    const bool priv = tab_private(impl, i);
    if (is_web(u) && !priv) {
        const std::optional<double> z = g_site_prefs.zoom(SitePrefs::host_of(u));
        const double want = z ? std::clamp(*z, 0.5, 2.5) : std::clamp(impl->config.default_zoom, 0.5, 2.5);
        const double now = wv.pageZoom / (impl->config.ui_scale > 0 ? impl->config.ui_scale : 1.0);
        if (std::fabs(want - now) > 1e-6) {
            wv.pageZoom = impl->config.ui_scale * want;
            if (wv == impl->active_view() && z) impl->show_toast("Zoom " + std::to_string(static_cast<int>(std::round(want * 100))) + "% (remembered for this site)");  // [keys] B60
        }
    }
    apply_view_settings(impl, wv, u, priv);
    if (is_web(u) && !priv) {
        const std::string site = SitePrefs::host_of(u);
        const std::string css = site.empty() ? std::string() : element_hide_css(g_site_prefs.hidden_selectors(site));
        if (!css.empty()) eval_js(wv, site_css_js(css));
    }
    if (wv == impl->active_view()) {
        impl->update_toolbar_state();
        if (impl->config.bookmarks_bar_mode_effective() == "new_tab_only") impl->apply_bookmarks_bar();
    }
}

// A page finished loading: history title, hidden elements again, reader mode by site, dark mode, scroll position.
void on_finish(HoreyeusBaseMacController* c, WKWebView* wv) {
    Impl* impl = c.impl;
    const size_t i = impl->index_of(wv);
    if (i >= impl->tabs.size() || tab_is_goudp(impl, i)) return;
    const std::string u = url_of(wv);
    const bool priv = tab_private(impl, i);
    if (!priv && is_web(u) && should_record_history(u, false)) history_titles().set(u, stdstr(wv.title));  // [fix4] 3: memory only
    if (is_web(u)) {
        if (!priv) {
            const std::string site = SitePrefs::host_of(u);
            if (!site.empty()) {
                const std::string css = element_hide_css(g_site_prefs.hidden_selectors(site));
                if (!css.empty()) eval_js(wv, site_css_js(css));
                if (wv == impl->active_view() && ![impl->reader_views containsObject:wv] && g_site_prefs.reader_default(site))
                    impl->toggle_reader_mode();
            }
        }
        if (impl->config.force_dark_web) force_dark_apply(impl, wv);
        TabExtra& ex = tab_extra(wv);
        if (ex.back_forward) {
            ex.back_forward = false;
            const auto hit = ex.scroll.find(u);
            if (hit != ex.scroll.end() && hit->second > 0) eval_js(wv, scroll_restore_js(hit->second));
        }
    }
    if (wv == impl->active_view() && impl->config.bookmarks_bar_mode_effective() == "new_tab_only") impl->apply_bookmarks_bar();
}

// A load failed. True when this part handled it (nothing more to do), false to let the old code run.
bool load_failed_hook(HoreyeusBaseMacController* c, WKWebView* wv, NSError* error) {
    Impl* impl = c.impl;
    if (!impl || impl->index_of(wv) >= impl->tabs.size()) return false;
    const std::string dom = stdstr(error.domain);
    const int code = static_cast<int>(error.code);
    // [save] a navigation that turned into a download is reported as a failed load: no error page, no error mark.
    if (code == NSURLErrorCancelled || is_download_handoff_failure(dom == "WebKitErrorDomain" ? "WebKitPolicyError" : dom, code)) {
        debuglog::log("load", "load handed over or cancelled, code " + std::to_string(code));
        return true;
    }
    NSString* failing = error.userInfo[NSURLErrorFailingURLStringErrorKey];
    if (![failing isKindOfClass:[NSString class]] || !([failing hasPrefix:@"http://"] || [failing hasPrefix:@"https://"])) return false;
    debuglog::log("load", "load failed, code " + std::to_string(code));
    const std::string uri = stdstr(failing);
    const std::string msg = error.localizedDescription.length ? stdstr(error.localizedDescription) : std::string("Load failed");
    NSURL* base = [NSURL URLWithString:failing];
    [error_marks() setObject:@1 forKey:wv];  // 2 once the error page commits
    // B53/B76: the browser chose https for a typed address and the connection was refused or timed out.
    NSString* chosen = [https_chosen() objectForKey:wv];
    if (chosen && stdstr(chosen) == uri) {
        [https_chosen() removeObjectForKey:wv];  // at most once per navigation
        int gio = 0;
        if (code == NSURLErrorCannotConnectToHost) gio = 39;
        else if (code == NSURLErrorTimedOut) gio = 24;
        const bool tls = code <= -1200 && code >= -1206;
        const auto fb = gio ? http_fallback_for(uri, "g-io-error-quark", gio, tls, msg) : std::optional<std::string>();
        if (fb && fb->rfind("http://", 0) == 0) {
            [wv loadHTMLString:nss(build_http_fallback_page_html(impl->config, uri, *fb)) baseURL:base];
            impl->show_toast("The secure connection to this site failed.");
            return true;
        }
    }
    // [sugg] B86: when the failed address is what the user just typed, the page offers to search for that text instead.
    const std::string typed = sugg_typed_for_error(uri, g_typed.url, g_typed.raw, static_cast<long long>(std::time(nullptr)), g_typed.at);
    const std::string html = typed.empty()
        ? build_load_error_page_html(impl->config, uri, msg)
        : build_load_error_page_html(impl->config, uri, msg, typed, settings_engine_name(impl->config),
                                     impl->config.search_url_for(url_encode(typed)));
    [wv loadHTMLString:nss(html) baseURL:base];
    impl->show_toast("Page did not load: " + msg);
    return true;
}

// ==================== USER SCRIPTS OF A NEW WEB VIEW ====================
void add_user_scripts(WKUserContentController* ucc, Impl* impl) {
    if (!ucc || !impl) return;
    // Web pages only: scroll position memory, and the "Use a strong password" button of sign-up forms.
    WKUserScript* scroll = [[WKUserScript alloc] initWithSource:nss(web_only(scroll_save_js()))
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd
                                               forMainFrameOnly:YES];
    [ucc addUserScript:scroll];
    if (impl->config.password_manager_enabled) {
        WKUserScript* pw = [[WKUserScript alloc] initWithSource:nss(web_only(new_password_offer_js()))
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd
                                               forMainFrameOnly:YES];
        [ucc addUserScript:pw];
    }
    if (!g_uccs) g_uccs = [NSHashTable weakObjectsHashTable];
    [g_uccs addObject:ucc];
    if (g_rules) [ucc addContentRuleList:g_rules];
}

// ==================== DOWNLOADS ====================
static NSMutableSet<NSNumber*>* private_downloads() {  // ids of downloads that ran in an isolated or Tor tab
    static NSMutableSet<NSNumber*>* s = [NSMutableSet set];
    return s;
}
void note_download(Impl* impl, WKDownload* download, uint64_t id) {
    WKWebView* src = nil;
    if (@available(macOS 11.3, *)) src = download.webView;
    const size_t i = src ? impl->index_of(src) : impl->tabs.size();
    if (i < impl->tabs.size() && (impl->tab_isolated[i] || impl->tab_tor[i])) [private_downloads() addObject:@(id)];
}

// ==================== OTHER HOOKS ====================
void bookmark_removed(HoreyeusBaseMacController* c, const std::string& url) {  // [data] B94: Undo in the toast row
    Impl* impl = c.impl;
    auto alive = impl->alive;
    toast_action(impl, "DELETED BOOKMARK: " + url, "Undo", [impl, alive]() {
        if (!alive || !alive->load()) return;
        if (impl->bookmarks.restore_last_removed()) {
            impl->bookmarks_changed();
            reload_pages(impl, "horeyeus://bookmarks");
            impl->show_toast("Bookmark restored.");
        }
    });
}

void history_cleared(Impl* impl) { history_titles().keep_only(impl->privacy.history()); }

void notes_synced(HoreyeusBaseMacController* c, WKWebView* from) {  // Notes tabs learn the stored revision
    const std::string js = ai::notes_adopt_script();
    if (js.empty()) return;
    eval_js(from, js);
    for (WKWebView* wv : c.impl->tabs)
        if (wv != from && starts(url_of(wv), "horeyeus://notes")) eval_js(wv, js);
}

void blocked_resources(Impl* impl, WKWebView* from, const std::vector<std::string>& hosts) {  // [data] A48
    const size_t i = impl->index_of(from);
    if (i >= impl->tabs.size() || tab_private(impl, i)) return;
    if (!g_rules && !impl->config.strict_tracker_block_on_start) return;
    for (const auto& host : hosts)
        if (PrivacyManager::is_tracker_domain(host)) impl->privacy.note_blocked(host);
}

void delete_offline_copy(Impl* impl, const std::string& path) {
    if (path.empty()) return;
    std::error_code ec;
    const pfs::path dir = pfs::path(impl->bookmarks.storage_dir()) / "reading_offline";
    const pfs::path p = pfs::path(path).lexically_normal();
    const std::string ext = p.extension().string();
    if (p.parent_path() != dir.lexically_normal() || (ext != ".webarchive" && ext != ".mhtml")) return;
    if (pfs::is_regular_file(pfs::symlink_status(p, ec)) && !ec) pfs::remove(p, ec);
}

// ==================== PAGE MESSAGES ====================
// Returns true when the message was this part's (handled or refused). `msg` has the bridge prefix removed already.
bool handle_page_message(HoreyeusBaseMacController* c, WKScriptMessage* message, const std::string& msg, bool trusted, const std::string& source) {
    if (!c || !c.impl || !owns(msg)) return false;
    Impl* impl = c.impl;
    UserConfig& cfg = impl->config;
    WKWebView* from = message.webView;
    const bool main_frame = message.frameInfo.mainFrame;
    const size_t fi = impl->index_of(from);
    const bool known_tab = fi < impl->tabs.size();
    auto is = [&](const char* p) { return starts(msg, p); };
    auto from_page = [&](const char* p) { return trusted && starts(source, p); };
    auto toast = [&](const std::string& t) { impl->show_toast(t); };
    auto flag = [&](size_t skip, bool& v) { const std::string s = msg.substr(skip); if (s != "1" && s != "0") return false; v = s == "1"; return true; };

    // ---- messages a plain web page may send (the dispatcher lets these three through untrusted) ----
    if (is("scroll-pos:")) {
        // The page's own script: never trusted, only ever a number that is remembered in memory.
        if (msg.size() > 64 || !is_web(source) || !main_frame || !known_tab || tab_is_goudp(impl, fi)) return true;
        const std::string body = msg.substr(11);
        const size_t k = body.find("\"y\"");
        if (k == std::string::npos) return true;
        size_t q = body.find(':', k + 3);
        if (q == std::string::npos) return true;
        ++q;
        while (q < body.size() && (body[q] == ' ' || body[q] == '\t')) ++q;
        long long y = 0;
        size_t digits = 0;
        for (; q < body.size() && body[q] >= '0' && body[q] <= '9' && digits < 12; ++q, ++digits) y = y * 10 + (body[q] - '0');
        if (digits == 0) return true;
        y = std::clamp<long long>(y, 0, 10000000);
        TabExtra& ex = tab_extra(from);
        if (ex.scroll.size() >= 200 && !ex.scroll.count(source)) ex.scroll.erase(ex.scroll.begin());
        ex.scroll[source] = static_cast<int>(y);
        return true;
    }
    if (is("hide-element:")) {
        // Posted by the element picker the user started from the menu (a few minutes at most), for the page of the sending tab.
        if (msg.size() > 400 || !main_frame || !known_tab || tab_is_goudp(impl, fi) || tab_private(impl, fi) || !is_web(source)) return true;
        TabExtra& ex = tab_extra(from);
        const int64_t now_ms = mono_ms();
        if (ex.picker_until_ms == 0 || now_ms > ex.picker_until_ms) return true;
        std::map<std::string, std::string> f;
        if (!json_members(msg.substr(13), f) || !f.count("host") || !f.count("selector")) return true;
        const std::string site = SitePrefs::host_of(source);
        const std::string& sel = f["selector"];
        if (site.empty() || f["host"] != site || sel.empty() || sel.size() > 300 || !hide_selector_is_safe(sel)) return true;
        for (unsigned char ch : sel) if (ch < 0x20 || ch == 0x7F || ch == '{' || ch == '}' || ch == '<') return true;
        if (sel.find("*/") != std::string::npos) return true;
        ex.picker_until_ms = 0;  // one click per start
        if (g_site_prefs.add_hidden_selector(site, sel)) {
            site_prefs_save();
            toast("Hidden on " + site + ". Undo in Site settings.");
        } else {
            toast("Could not remember this element (limit reached or already hidden).");
        }
        return true;
    }
    if (is("password-generate:")) {
        // Two askers: the "Use a strong password" button of a sign-up form on a web page (untrusted: only the tab shown, only with the
        // password manager on, 20 characters with symbols, the payload is ignored), and the passwords page (length 8-64, symbols on/off).
        const std::string payload = msg.substr(18);
        if (payload.size() > 200 || !known_tab || !main_frame) return true;
        TabExtra& ex = tab_extra(from);
        const int64_t now_ms = mono_ms();
        if (from_page("horeyeus://passwords")) {
            const int len = std::clamp(extract_json_num(payload, "length", 20), 8, 64);
            const bool symbols = payload.find("\"symbols\":false") == std::string::npos;
            if (now_ms - ex.last_pw_ms < 150) return true;
            ex.last_pw_ms = now_ms;
            std::string pw = generate_password(static_cast<size_t>(len), symbols);
            if (pw.size() != static_cast<size_t>(len)) { toast("Could not make a password: no secure random source."); return true; }
            std::string js = "window.__pwGenerated&&window.__pwGenerated(" + js_lit(pw) + ")";
            eval_js(from, js);
            std::fill(pw.begin(), pw.end(), '\0');
            std::fill(js.begin(), js.end(), '\0');
            return true;
        }
        if (from != impl->active_view() || tab_is_goudp(impl, fi) || !cfg.password_manager_enabled || !is_web(source)) return true;
        if (now_ms - ex.last_pw_ms < 300) return true;
        ex.last_pw_ms = now_ms;
        std::string pw = generate_password(20, true);
        if (pw.size() != 20) return true;  // the random source failed: never offer a weak password
        std::string js = "window.__horeyeusPasswordReceiver&&window.__horeyeusPasswordReceiver(" + js_lit(pw) + ")";
        eval_js(from, js);
        std::fill(pw.begin(), pw.end(), '\0');
        std::fill(js.begin(), js.end(), '\0');
        return true;
    }
    if (!trusted) return true;  // everything below is for the browser's own pages only

    // ---- recently closed, downloads ----
    if (is("reopen-closed:")) {
        const int idx = extract_json_num(msg.substr(14), "index", -1);
        if (idx >= 0 && static_cast<size_t>(idx) < g_closed_tabs.items().size()) {
            const ClosedTab ct = g_closed_tabs.items()[static_cast<size_t>(idx)];
            g_closed_tabs.remove_at(static_cast<size_t>(idx));
            closed_tabs_save();
            open_tab(c, ct.url, true, false, false, ct.pinned);
        }
        return true;
    }
    if (is("download-open:") || is("download-show:") || is("download-copy-link:")) {
        // Row actions: the id must be one of our own list entries; the page never supplies a path.
        const bool open_it = is("download-open:"), show_it = is("download-show:");
        const std::string id = msg.substr(msg.find(':') + 1);
        const DownloadItemInfo* hit = nullptr;
        for (const auto& d : impl->downloads) if (std::to_string(d.id) == id) { hit = &d; break; }
        if (!hit) return true;
        if (!open_it && !show_it) {
            if (!hit->url.empty()) { impl->copy_to_clipboard(hit->url); toast("LINK COPIED"); }
        } else if (hit->status != "completed" || hit->dest_path.empty()) {
            toast("That download is not finished.");
        } else {
            std::error_code fec;
            const pfs::path dest(hit->dest_path);
            if (!pfs::exists(dest, fec)) {
                toast("The file is gone: " + dest.filename().string());
            } else {
                NSURL* file = [NSURL fileURLWithPath:nss(dest.string())];
                std::string ext = dest.extension().string();
                for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                static const char* kRisky[] = {".app", ".command", ".sh", ".pkg", ".dmg", ".jar", ".exe", ".bat", ".cmd", ".com", ".scr", ".ps1",
                                               ".terminal", ".workflow", ".action", ".scpt", ".run", ".bin"};
                bool risky = false;
                for (const char* r : kRisky) if (ext == r) risky = true;
                if (show_it) [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[file]];
                else if (risky) toast("Programs are not opened from here; use Show in folder.");
                else [[NSWorkspace sharedWorkspace] openURL:file];
            }
        }
        return true;
    }
    if (is("download-retry:")) {
        // Starts a failed download again from its stored address. The id must be one of our own failed entries.
        const std::string id = msg.substr(15);
        size_t at = impl->downloads.size();
        for (size_t i = 0; i < impl->downloads.size(); ++i) if (std::to_string(impl->downloads[i].id) == id) { at = i; break; }
        if (at >= impl->downloads.size()) return true;
        const DownloadItemInfo old = impl->downloads[at];
        if (old.status.rfind("failed", 0) != 0 || !is_web(old.url) || old.url.size() > 8192) return true;
        if ([private_downloads() containsObject:@(old.id)]) { toast("This download came from a private tab: open the link there again."); return true; }
        NSURL* u = [NSURL URLWithString:nss(old.url)];
        if (!u) return true;
        impl->downloads.erase(impl->downloads.begin() + static_cast<std::ptrdiff_t>(at));  // the new attempt takes its place
        impl->downloads_changed();
        static WKWebView* dl_view = nil;  // a view of the shared profile that only starts downloads
        if (!dl_view) dl_view = [c makeWebViewIsolated:NO tor:NO];
        if (@available(macOS 11.3, *)) {
            __weak HoreyeusBaseMacController* weakC = c;
            [dl_view startDownloadUsingRequest:[NSURLRequest requestWithURL:u] completionHandler:^(WKDownload* d) {
                HoreyeusBaseMacController* cc = weakC;
                if (cc) [cc trackDownload:d];
            }];
        }
        return true;
    }

    // ---- site settings, sessions, cookies, clear data ----
    if ((is("site-pref-set:") || is("site-pref-clear:")) && from_page("horeyeus://site-settings")) {
        const bool clearing = is("site-pref-clear:");
        std::map<std::string, std::string> f;
        if (!json_members(msg.substr(clearing ? 16 : 14), f)) return true;
        const std::string host = f.count("host") ? f["host"] : std::string();
        const auto known = g_site_prefs.hosts();
        if (host.empty() || host.size() > 253 || std::find(known.begin(), known.end(), host) == known.end()) return true;
        std::string what_changed;
        if (clearing) {
            g_site_prefs.clear(host);
            what_changed = "cleared";
        } else {
            const std::string kind = f.count("kind") ? f["kind"] : std::string();
            const std::string value = f.count("value") ? f["value"] : std::string();
            if (kind == "zoom") {
                if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos) return true;
                const int pct = std::stoi(value);
                if (pct < 50 || pct > 250) return true;
                g_site_prefs.set_zoom(host, pct / 100.0);
            } else if (kind == "camera" || kind == "microphone" || kind == "location" || kind == "notifications" ||
                       kind == "popups" || kind == "autoplay") {
                if (value != "ask" && value != "allow" && value != "block") return true;
                g_site_prefs.set_permission(host, kind, value == "allow" ? Perm::Allow : value == "block" ? Perm::Block : Perm::Ask);
            } else if (kind == "user_agent") {
                if (value == "default") g_site_prefs.set_user_agent(host, "");
                else if (const UaPreset* up = find_ua_preset(value)) g_site_prefs.set_user_agent(host, up->ua);
                else return true;
            } else if (kind == "reader") {
                if (value != "1" && value != "0") return true;
                g_site_prefs.set_reader_default(host, value == "1");
            } else if (kind == "hidden") {
                if (value != "clear") return true;
                g_site_prefs.clear_hidden_selectors(host);
            } else {
                return true;
            }
            what_changed = kind;
        }
        site_prefs_save();
        // Open tabs on that site follow now (zoom, user agent, pop-ups); the rest applies on the next load.
        for (size_t i = 0; i < impl->tabs.size(); ++i) {
            if (tab_is_goudp(impl, i) || tab_private(impl, i)) continue;
            const std::string tu = url_of(impl->tabs[i]);
            if (SitePrefs::host_of(tu) != host) continue;
            const std::optional<double> z = g_site_prefs.zoom(host);
            impl->tabs[i].pageZoom = cfg.ui_scale * std::clamp(z ? *z : cfg.default_zoom, 0.5, 2.5);
            apply_view_settings(impl, impl->tabs[i], tu, false);
        }
        toast("Site settings for " + host + ": " + what_changed + (what_changed == "user_agent" ? " (reload the site to use it)" : ""));
        return true;
    }
    if ((is("session-save:") || is("session-open:") || is("session-delete:")) && from_page("horeyeus://sessions")) {
        const size_t colon = msg.find(':');
        const std::string verb = msg.substr(0, colon);
        std::map<std::string, std::string> f;
        if (msg.size() > 1024 || !json_members(msg.substr(colon + 1), f) || !f.count("name")) return true;
        const std::string name = sanitize_session_name(f["name"]);
        if (name.empty()) { toast("Give the session a name first."); return true; }
        const std::string dir = sessions_dir();
        if (verb == "session-save") {
            std::vector<SessionTab> tabs;
            for (size_t i = 0; i < impl->tabs.size(); ++i) {
                if (tab_is_goudp(impl, i) || impl->tab_isolated[i] || impl->tab_tor[i]) continue;
                const std::string tu = tab_url(impl->tabs[i]);
                if (!session_url_ok(tu)) continue;
                std::string title = stdstr(impl->tabs[i].title);
                if (title.size() > 300) title.resize(300);
                tabs.push_back({tu, title, i < impl->tab_pinned.size() && impl->tab_pinned[i]});
            }
            if (tabs.empty()) { toast("There are no web tabs to save yet."); return true; }
            toast(save_named_session(dir, name, tabs) ? "Saved session \"" + name + "\" (" + std::to_string(tabs.size()) + " tabs)"
                                                      : std::string("The session could not be saved."));
        } else {
            const auto known = list_sessions(dir);
            if (std::find(known.begin(), known.end(), name) == known.end()) return true;
            if (verb == "session-delete") {
                if (delete_session(dir, name)) toast("Deleted session \"" + name + "\"");
            } else {
                size_t opened = 0;
                WKWebView* first = nil;
                for (const auto& st : load_named_session(dir, name)) {  // [life] A76: the first tab loads, the others when first selected
                    if (opened >= 100) break;
                    if (!session_url_ok(st.url)) continue;
                    WKWebView* nt = opened == 0 ? open_tab(c, st.url, true, false, false, st.pinned) : open_lazy_tab(c, st.url, st.pinned);
                    if (opened == 0) first = nt;
                    ++opened;
                }
                if (first) {
                    const size_t fidx = impl->index_of(first);
                    if (fidx < impl->tabs.size()) [c selectTabAtIndex:static_cast<NSInteger>(fidx)];
                }
                toast(opened ? "Opened session \"" + name + "\" (" + std::to_string(opened) + " tabs)" : std::string("That session has no tabs to open."));
            }
        }
        return true;
    }
    if (is("cookie-delete:") && from_page("horeyeus://cookies")) {
        // Cookie manager: the site and name only select among the cookies the manager itself lists.
        std::map<std::string, std::string> f;
        if (msg.size() > 1024 || !json_members(msg.substr(14), f) || !f.count("domain")) return true;
        const std::string site = cookie_key(nss(f["domain"]));
        const std::string name = f.count("name") ? f["name"] : std::string();
        if (site.empty() || site.size() > 253) return true;
        delete_cookies(impl, site, name);
        return true;
    }
    if (is("clear-site-data:") && from_page("horeyeus://page-info")) {
        // Page info button: only the site this page was opened for, and only a tab that still shows it.
        std::map<std::string, std::string> f;
        if (!json_members(msg.substr(16), f) || !f.count("host")) return true;
        const std::string host = SitePrefs::host_of(g_page_info_target);
        if (host.empty() || f["host"] != host) return true;
        WKWebView* hit = nil;
        for (size_t i = 0; i < impl->tabs.size(); ++i)
            if (!tab_is_goudp(impl, i) && SitePrefs::host_of(url_of(impl->tabs[i])) == host) { hit = impl->tabs[i]; break; }
        if (!hit) { toast("Open " + host + " in a tab first, then delete its data."); return true; }
        clear_site_data(impl, hit, host);
        return true;
    }
    if (is("clear-data:") && from_page("horeyeus://clear-data")) {
        // Delete browsing data page: the payload is checked against the page's own item and range names first.
        const std::string payload = msg.substr(11);
        if (payload.size() > 512 || !valid_clear_data_payload(payload)) return true;
        passkeys::Json j;
        if (!passkeys::json_parse(payload, j, 8)) return true;
        const passkeys::Json* items = j.find("items");
        const passkeys::Json* range = j.find("range");
        if (!items || !range) return true;
        std::set<std::string> what;
        for (const auto& it : items->items) what.insert(it.string);
        int64_t span_s = 0;  // 0 = everything
        if (range->string == "hour") span_s = 3600;
        else if (range->string == "day") span_s = 86400;
        else if (range->string == "week") span_s = 7 * 86400;
        const int64_t now_s = static_cast<int64_t>(std::time(nullptr));
        const int64_t since = span_s > 0 ? now_s - span_s : 0;
        if (what.count("history")) {
            impl->privacy.clear_history_since(since);
            history_cleared(impl);  // [fix4] 3
            if (span_s == 0) {  // [fix] item 9: the saved tab groups go with the history of everything
                std::error_code gec;
                pfs::remove(pfs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
            }
            clear_autosaves(sessions_dir());  // [gaps] A59: the autosaves hold open-tab addresses: they go with history
        }
        if (what.count("closed_tabs")) {
            if (span_s > 0) g_closed_tabs.clear_since(since); else g_closed_tabs.clear();
            closed_tabs_save();
        }
        if (what.count("downloads")) {
            // The list keeps no times: finished, failed and cancelled rows go whatever the range; running ones stay.
            port::drop_finished_downloads(impl->downloads);
            impl->downloads_changed();
        }
        if (what.count("cookies") || what.count("cache")) {
            NSDate* date = span_s > 0 ? [NSDate dateWithTimeIntervalSince1970:static_cast<NSTimeInterval>(since)] : [NSDate distantPast];
            NSSet<NSString*>* caches = [NSSet setWithObjects:WKWebsiteDataTypeDiskCache, WKWebsiteDataTypeMemoryCache, nil];
            NSMutableSet<NSString*>* types = [NSMutableSet set];
            if (what.count("cache")) [types unionSet:caches];
            if (what.count("cookies")) {
                NSMutableSet<NSString*>* rest = [[WKWebsiteDataStore allWebsiteDataTypes] mutableCopy];
                [rest minusSet:caches];
                [types unionSet:rest];
            }
            for (WKWebsiteDataStore* store in impl->data_stores())
                [store removeDataOfTypes:types modifiedSince:date completionHandler:^{}];
        }
        impl->update_toolbar_state();
        toast("Cleared");
        return true;
    }
    if (is("history-remove:")) {
        std::map<std::string, std::string> f;
        if (!json_members(msg.substr(15), f) || !f.count("url")) return true;
        if (!f["url"].empty()) { impl->privacy.remove_history_entry(f["url"]); history_cleared(impl); }  // [fix4] 3
        return true;
    }
    if (is("history-export:") && from_page("horeyeus://history")) {
        const std::string kind = msg.substr(15);
        if (kind != "csv" && kind != "html") return true;
        const std::string data = kind == "csv" ? impl->privacy.export_history_csv() : impl->privacy.export_history_html();
        const std::string picked = choose_path("Export history", true, "prowseir-history." + kind);
        if (picked.empty()) return true;
        toast(platform::write_private_file(pfs::path(picked), data) ? "History exported." : "The history could not be exported.");
        return true;
    }
    if (is("import-bookmarks-html") && from_page("horeyeus://import")) {
        // A bookmarks file of another browser (Netscape HTML): read as text, links kept only when http(s), put in the folder "Imported".
        const std::string picked = choose_path("Import bookmarks", false, "");
        if (picked.empty()) return true;
        auto answer = [&](const std::string& text) { eval_js(from, "window.__importDone&&window.__importDone(" + js_lit(text) + ")"); };
        std::error_code ec;
        const auto size = pfs::is_regular_file(picked, ec) ? pfs::file_size(picked, ec) : static_cast<uintmax_t>(-1);
        if (ec || size > 8u * 1024 * 1024) { answer("That file is not a bookmarks file or is larger than 8 MB."); return true; }
        std::ifstream in(picked, std::ios::binary);
        std::string html((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        size_t added = 0, known = 0;
        for (const PageBookmark& b : parse_netscape_bookmarks(html)) {
            if (added >= 2000) break;
            if (!is_web(b.url) || b.url.size() > 2048 || b.url.find_first_of("\t\r\n") != std::string::npos) continue;
            if (impl->bookmarks.find_equivalent(b.url)) { ++known; continue; }
            if (!impl->bookmarks.add_or_update_page(b.url, b.title)) continue;
            impl->bookmarks.move_to_folder(b.url, "Imported");
            ++added;
        }
        impl->bookmarks_changed();
        answer(added ? "Imported " + std::to_string(added) + (added == 1 ? " bookmark" : " bookmarks") + " into folder Imported" +
                           (known ? " (" + std::to_string(known) + " were already saved)" : std::string())
                     : std::string(known ? "Nothing new: all links were already saved." : "No bookmarks found in that file."));
        return true;
    }

    // ---- bookmarks and reading list ----
    if (is("bookmark-keyword:") && from_page("horeyeus://bookmarks")) {
        std::map<std::string, std::string> f;
        if (msg.size() > 6000 || !json_members(msg.substr(17), f) || !f.count("url")) return true;
        const std::string url = f["url"];
        const std::string kw = f.count("keyword") ? f["keyword"] : std::string();
        if (kw.size() > 32 || kw.find_first_of(" \t\r\n\f\v") != std::string::npos) {
            toast("A keyword is up to " + std::to_string(BookmarkManager::kMaxKeywordChars) + " letters, digits or hyphens, without spaces.");
            return true;
        }
        bool known = false;
        for (const auto& b : impl->bookmarks.page_bookmarks()) if (b.url == url) { known = true; break; }
        if (!known) return true;
        if (impl->bookmarks.set_keyword(url, kw)) {
            toast(kw.empty() ? "Bookmark keyword removed." : "Bookmark keyword set. Type \"" + kw + "\" in the address bar.");
            impl->bookmarks_changed();
            reload_pages(impl, "horeyeus://bookmarks");
        } else {
            toast("That keyword cannot be used: it needs 1-" + std::to_string(BookmarkManager::kMaxKeywordChars) +
                  " letters, digits or hyphens, and another bookmark may already have it.");
        }
        return true;
    }
    if ((is("bookmark-edit:") || is("bookmark-move:")) && from_page("horeyeus://bookmarks")) {
        std::map<std::string, std::string> f;
        if (msg.size() > 6000 || !json_members(msg.substr(14), f)) return true;
        const bool moving = is("bookmark-move:");
        bool ok = false;
        if (moving) {
            std::string folder;
            if (!f.count("url") || !BookmarkManager::normalize_folder_name(f.count("folder") ? f["folder"] : std::string(), folder)) return true;
            ok = impl->bookmarks.move_to_folder(f["url"], folder);
        } else {
            if (!f.count("old_url")) return true;
            const std::string old_url = f["old_url"];
            const std::string new_url = f.count("url") ? f["url"] : old_url;
            const std::string title = f.count("title") ? f["title"] : std::string();
            if (title.size() > 300) return true;
            // A saved page stays a web or file address; only an unchanged address may keep any other scheme.
            const auto web = [](const std::string& u) { return u.size() < 4096 && (is_web(u) || starts(u, "file://")); };
            if (new_url != old_url && !web(new_url)) { toast("A bookmark address must start with http://, https:// or file://"); return true; }
            ok = impl->bookmarks.update(old_url, title, new_url);
            if (ok && new_url != old_url) [c forgetBookmarkIconForUrl:old_url];
            if (!ok) toast("The bookmark could not be changed (address missing or already saved).");
        }
        if (ok) {
            impl->bookmarks_changed();
            reload_pages(impl, "horeyeus://bookmarks");
        }
        return true;
    }
    if (is("reading-open-offline:") && from_page("horeyeus://reading")) {
        // The path comes only from the list (offline_path_of(url)), never from the message, and must be a regular file directly
        // inside reading_offline. A web archive (.webarchive) is what this port saves; an old .mhtml cannot be shown here.
        std::map<std::string, std::string> f;
        if (msg.size() > 4200 || !json_members(msg.substr(21), f) || !f.count("url")) return true;
        const std::string& url = f["url"];
        if (url.empty() || url.size() > ReadingList::kMaxUrl) return true;
        const std::string stored = impl->reading.offline_path_of(url);
        if (stored.empty()) { toast("No offline copy of this page."); return true; }
        std::error_code ec;
        const pfs::path dir = pfs::weakly_canonical(pfs::path(impl->bookmarks.storage_dir()) / "reading_offline", ec);
        const pfs::path file = ec ? pfs::path() : pfs::canonical(pfs::path(stored), ec);
        const bool type_ok = file.extension() == ".webarchive";
        if (ec || file.empty() || dir.empty() || file.parent_path() != dir || !type_ok || !pfs::is_regular_file(file, ec) || ec) {
            toast("The offline copy is missing or was saved in a format this port cannot show.");
            return true;
        }
        WKWebView* wv = [c makeWebViewIsolated:NO tor:NO];
        [c addTabWithView:wv isolated:NO tor:NO];
        NSURL* furl = [NSURL fileURLWithPath:nss(file.string())];
        NSURL* durl = [NSURL fileURLWithPath:nss(dir.string()) isDirectory:YES];
        [wv loadFileURL:furl allowingReadAccessToURL:durl];
        return true;
    }
    if (is("top-site-hide:")) {
        const std::string payload = msg.substr(14);
        std::string host;
        if (payload.size() <= 4096) {
            passkeys::Json j;
            if (passkeys::json_parse(payload, j, 4) && j.is_object()) {
                if (const passkeys::Json* jh = j.find("host")) if (jh->is_string()) host = jh->string;
            }
        }
        if (!host.empty() && host.size() <= 255) {
            const bool undo = payload.find("\"undo\"") != std::string::npos && payload.find("true", payload.find("\"undo\"")) != std::string::npos;
            if (undo ? cfg.unhide_top_site(host) : cfg.hide_top_site(host)) cfg.save();
        }
        return true;
    }

    // ---- autofill ----
    if (is("cfg_autofill:")) {
        bool v = false;
        if (!flag(13, v)) return true;
        cfg.autofill_enabled = v;
        cfg.save();
        toast(std::string("ADDRESS AUTOFILL -> ") + (v ? "ON (fill from the menu: Fill address form)" : "OFF"));
        return true;
    }
    if (is("autofill-save:") && from_page("horeyeus://passwords")) {
        // One address profile in config.ini. Only the known keys, strings, control characters dropped, 200 characters each.
        if (!cfg.autofill_enabled) { toast("Turn on address autofill in Settings first."); return true; }
        std::map<std::string, std::string> f;
        if (msg.size() > 4200 || !json_members(msg.substr(14), f)) return true;
        std::string json = "{";
        size_t kept = 0;
        for (const char* key : {"name", "email", "phone", "street", "city", "postcode", "country"}) {
            auto it = f.find(key);
            if (it == f.end()) continue;
            std::string clean;
            for (unsigned char ch : it->second) if (ch >= 0x20 && ch != 0x7F) clean.push_back(static_cast<char>(ch));
            clean = trim_ws(clean);
            if (clean.size() > 200) { clean.resize(200); while (!clean.empty() && (static_cast<unsigned char>(clean.back()) & 0xC0) == 0x80) clean.pop_back(); }
            if (clean.empty()) continue;
            json += std::string(kept ? "," : "") + "\"" + key + "\":" + js_lit(clean);
            ++kept;
        }
        json += "}";
        if (!kept) json.clear();
        if (!UserConfig::valid_autofill_profile(json)) return true;
        cfg.autofill_profile = json;
        cfg.save();
        toast(kept ? "ADDRESS SAVED" : "ADDRESS CLEARED");
        return true;
    }
    if ((msg == "autofill-delete" || msg == "autofill-delete:") && from_page("horeyeus://passwords")) {
        cfg.autofill_profile.clear();
        cfg.save();
        toast("ADDRESS DELETED");
        return true;
    }

    // ---- Settings switches ----
    if (is("cfg_gestures:")) {
        // The right-drag recogniser is not ported (WKWebView opens the context menu on the press, so holding it back would
        // lose or delay the menu); the choice is stored so the setting survives and matches the other ports.
        bool v = false;
        if (!flag(13, v)) return true;
        cfg.mouse_gestures = v;
        cfg.save();
        toast(std::string("MOUSE GESTURES -> ") + (v ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_smooth_scroll:")) {
        bool v = false;
        if (!flag(18, v)) return true;
        cfg.smooth_scrolling = v;
        cfg.save();
        toast(std::string("SMOOTH SCROLLING -> ") + (v ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_min_font:")) {
        const std::string v = msg.substr(13);
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return true;
        cfg.min_font_size = UserConfig::clamp_min_font_size(std::stoll(v));
        cfg.save();
        apply_all_view_settings(impl);
        toast(cfg.min_font_size ? "SMALLEST TEXT SIZE -> " + std::to_string(cfg.min_font_size) + " px" : std::string("SMALLEST TEXT SIZE -> OFF"));
        return true;
    }
    if (is("cfg_bmbar_mode:")) {
        if (!cfg.set_bookmarks_bar_mode(msg.substr(15))) return true;
        cfg.save();
        impl->apply_bookmarks_bar();
        toast("BOOKMARKS BAR -> " + cfg.bookmarks_bar_mode_effective());
        return true;
    }
    if (is("cfg_unload_minutes:")) {
        const std::string v = msg.substr(19);
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return true;
        const long long n = std::stoll(v);
        if (!UserConfig::valid_unload_idle_minutes(n)) return true;
        cfg.unload_idle_tabs_minutes = static_cast<int>(n);
        cfg.save();
        toast(n ? "MEMORY SAVER -> UNLOAD TABS AFTER " + std::to_string(n) + " MIN" : std::string("MEMORY SAVER -> OFF"));
        return true;
    }
    if (is("cfg_clear_cookies_exit:")) {
        bool v = false;
        if (!flag(23, v)) return true;
        cfg.clear_cookies_on_exit = v;
        cfg.save();
        toast(std::string("CLEAR COOKIES WHEN CLOSING -> ") + (v ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_cookie_keep:")) {
        if (msg.size() > 16 + 8192) return true;
        cfg.cookie_keep_sites = UserConfig::sanitize_cookie_keep_sites(msg.substr(16));
        cfg.save();
        if (starts(url_of(from), "horeyeus://settings")) [from loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"horeyeus://settings/?tab=privacy"]]];  // the field shows the cleaned list
        toast(cfg.cookie_keep_sites.empty() ? "KEPT COOKIE SITES -> NONE" : "KEPT COOKIE SITES SAVED");
        return true;
    }
    if (msg == "reload_tabs") {
        // Settings -> Privacy "Reload open tabs": every web page, not built-in pages or goudp:// tabs.
        int n = 0;
        for (size_t i = 0; i < impl->tabs.size(); ++i) {
            if (tab_is_goudp(impl, i) || !is_web(url_of(impl->tabs[i]))) continue;  // a lazy tab has no address yet: it loads when shown
            [impl->tabs[i] reload];
            ++n;
        }
        toast(n ? "Reloading " + std::to_string(n) + (n == 1 ? " tab" : " tabs") : std::string("No web pages to reload"));
        return true;
    }
    if (is("cfg_confirm_close:")) {
        cfg.confirm_close_tabs = (msg.substr(18) == "1");
        cfg.save();
        toast(std::string("CONFIRM CLOSING MANY TABS -> ") + (cfg.confirm_close_tabs ? "ON" : "OFF"));
        return true;
    }
    if (msg == "cfg_reset_defaults" && from_page("horeyeus://settings")) {
        // Settings -> Advanced -> Reset settings. Bookmarks, history and extensions are other files.
        const bool tor_was_on = cfg.tor_whole_browser;
        cfg.reset_to_defaults();
        cfg.save();
        impl->sync_theme_to_tabs();
        impl->apply_scale();
        impl->apply_layout();
        impl->apply_bookmarks_bar();
        impl->apply_popup_setting();
        apply_all_view_settings(impl);
        spell_apply(impl);
        filter_reload(impl);
        for (WKWebView* wv : impl->tabs) if ([wv.URL.scheme isEqualToString:@"horeyeus"]) [wv reload];
        toast(tor_was_on ? "Settings reset. Tor for the whole browser stays active until you restart." : "Settings reset to the defaults.");
        return true;
    }
    if (is("cfg_ask_download:")) {
        bool v = false;
        if (!flag(17, v)) return true;
        cfg.ask_download_location = v;
        cfg.save();
        toast(std::string("ASK WHERE TO SAVE DOWNLOADS -> ") + (v ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_startup_url:")) {
        const std::string v = msg.substr(16);
        if (!v.empty() && !UserConfig::valid_startup_url(v)) { toast("That start-up address is not accepted: use http://, https:// or horeyeus://"); return true; }
        cfg.startup_url = v;
        cfg.save();
        toast(v.empty() ? "START-UP PAGE: the usual start" : "START-UP PAGE SAVED");
        return true;
    }
    if (is("cfg_spell:") || is("cfg_spell_langs:")) {
        if (is("cfg_spell:")) {
            bool v = false;
            if (!flag(10, v)) return true;
            cfg.spell_check = v;
        } else {
            if (msg.size() > 200) return true;
            cfg.spell_check_languages = UserConfig::sanitize_spell_languages(msg.substr(16));
        }
        cfg.save();
        spell_apply(impl);
        toast(std::string("SPELL CHECK -> ") + (cfg.spell_check ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_adblock:")) {
        bool v = false;
        if (!flag(12, v)) return true;
        cfg.adblock_enabled = v;
        cfg.save();
        if (v && cfg.filter_list_path.empty()) toast("Blocking is on: now choose your filter list file below.");
        filter_reload(impl);
        return true;
    }
    if (is("cfg_filter_list:")) {
        const std::string v = msg.substr(16);
        if (!v.empty() && !UserConfig::valid_filter_list_path(v)) { toast("The filter list needs a full file path (starting with /)."); return true; }
        cfg.filter_list_path = v;
        cfg.save();
        if (!v.empty() && !cfg.filter_list_file_exists()) toast("That file does not exist or is not a regular file.");
        filter_reload(impl);
        return true;
    }
    if (is("cfg_force_dark:")) {
        cfg.force_dark_web = (msg.substr(15) == "1");
        cfg.save();
        // Open web tabs follow at once: darken the ones the guard says are light, take the style off the rest.
        for (size_t i = 0; i < impl->tabs.size(); ++i) {
            if (tab_is_goudp(impl, i) || !is_web(url_of(impl->tabs[i]))) continue;
            if (cfg.force_dark_web) force_dark_apply(impl, impl->tabs[i]);
            else eval_js(impl->tabs[i], dark_remove_js());
        }
        toast(std::string("DARK WEBSITES -> ") + (cfg.force_dark_web ? "ON" : "OFF"));
        return true;
    }
    if (is("cfg_search_keywords:")) {
        // Rows are validated by parse_search_keywords_payload; an empty payload goes back to the built-in keywords ("").
        std::vector<SearchKeyword> list;
        for (const auto& r : parse_search_keywords_payload(msg.substr(20))) list.push_back({r.key, r.name, r.url});
        cfg.search_keywords = list.empty() ? std::string() : serialize_keywords(list);
        cfg.save();
        toast(list.empty() ? "SEARCH KEYWORDS -> BUILT-IN" : "SEARCH KEYWORDS SAVED");
        return true;
    }
    return false;
}

}  // namespace p3
}  // namespace horeyeus
