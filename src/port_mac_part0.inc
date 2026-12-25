// macOS port of Linux 2.7.0 "part 0" (closed tabs store, site prefs, find count, memory saver, force dark, permission
// prompts, notices, save page, filter list, menu entries, ...). Included from browser_ui_macos.mm at several places; the
// section is chosen with HY_P0_SECTION before each #include:
//   1 TOP   global scope (Objective-C classes)
//   2 NS    inside namespace horeyeus, before struct BrowserApp::Impl (globals and pure helpers, anonymous namespace)
//   3 IMPL  inside struct BrowserApp::Impl (members and methods)
//   4 CTRL  inside @implementation HoreyeusBaseMacController (methods)
//   5 MENU_NEW   inside -onMenu: after "Reopen closed tab"
//   6 MENU_PAGE  inside -onMenu: after "Print or save as PDF"
//   7 SCRIPTS    inside -makeWebViewIsolated:tor: (user scripts and rule list), `ucc` and `self` are in scope
// Names of the Linux code are kept (memory_saver_put_to_sleep, g_closed_tabs, g_site_prefs, ...).
// Not compiled on Linux (the including file is guarded by __APPLE__).

#if HY_P0_SECTION == 1
// ==================== SECTION 1: TOP (global scope) ====================

// Memory-only state that belongs to one WKWebView (Linux: struct TabExtra). Fetched with tab_extra(view).
@interface HoreyeusTabExtra : NSObject
@property (nonatomic, strong) NSMutableDictionary<NSString*, NSNumber*>* scroll;  // address -> scroll offset seen
@property (nonatomic, assign) BOOL back_forward;       // the navigation under way is a back/forward step
@property (nonatomic, assign) int64_t last_active;     // steady-clock seconds, 0 = not yet seen
@property (nonatomic, assign) int64_t last_pw_ms;      // password-generate: rate limit
@property (nonatomic, assign) int64_t last_gesture_ms; // gesture:* rate limit
@property (nonatomic, assign) int64_t picker_until_ms; // hide-element picker accepted until then
@property (nonatomic, assign) BOOL sleeping;           // unloaded by the memory saver
@property (nonatomic, assign) BOOL lazy;               // restored from a session, never loaded yet
@property (nonatomic, strong) id state;                // WKWebView.interactionState while sleeping (macOS 12)
@property (nonatomic, copy) NSString* pending_uri;     // address and title shown while the page is not loaded
@property (nonatomic, copy) NSString* pending_title;
@end
@implementation HoreyeusTabExtra
- (instancetype)init {
    if ((self = [super init])) _scroll = [NSMutableDictionary dictionary];
    return self;
}
@end

// Desktop notices (NSUserNotification: UserNotifications.framework is not linked by the Makefile). A click, or one of the
// notice's buttons, runs the stored handler once with the key of what was clicked ("" = the notice itself).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
@interface HoreyeusNoticeDelegate : NSObject <NSUserNotificationCenterDelegate>
@property (nonatomic, strong) NSMutableDictionary* handlers;  // identifier -> void (^)(NSString* key)
@end
@implementation HoreyeusNoticeDelegate
- (instancetype)init {
    if ((self = [super init])) _handlers = [NSMutableDictionary dictionary];
    return self;
}
- (BOOL)userNotificationCenter:(NSUserNotificationCenter*)center shouldPresentNotification:(NSUserNotification*)notification {
    return YES;  // also while the browser is the front app
}
- (void)userNotificationCenter:(NSUserNotificationCenter*)center didActivateNotification:(NSUserNotification*)notification {
    NSString* ident = notification.identifier;
    if (!ident) return;
    void (^h)(NSString*) = self.handlers[ident];
    [self.handlers removeObjectForKey:ident];
    if (!h) return;
    NSString* key = @"";
    if (notification.activationType == NSUserNotificationActivationTypeActionButtonClicked) key = @"open";
    else if (notification.activationType == NSUserNotificationActivationTypeAdditionalActionClicked)
        key = notification.additionalActivatedAction.identifier ?: @"";
    h(key);
}
@end
#pragma clang diagnostic pop
static HoreyeusNoticeDelegate* hy_notice_delegate() {
    static HoreyeusNoticeDelegate* d = nil;
    if (!d) d = [[HoreyeusNoticeDelegate alloc] init];
    return d;
}

#elif HY_P0_SECTION == 2
// ==================== SECTION 2: NS (globals and helpers, namespace horeyeus) ====================
namespace {

bool is_web_uri(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
}

// ---- recently closed tabs (kept across restarts) -- same code as Linux (pure C++) ----
ClosedTabsStore g_closed_tabs;
std::string g_closed_tabs_path;

bool closed_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ui_life::closed_tab_address_ok(uri);  // http, https and file only
}

const UserConfig* g_closed_tabs_cfg = nullptr;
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
    {
        std::ofstream create(g_closed_tabs_path, std::ios::binary | std::ios::trunc);
    }
    fs::permissions(g_closed_tabs_path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    std::ofstream out(g_closed_tabs_path, std::ios::binary | std::ios::trunc);
    out << g_closed_tabs.serialize();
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

// ---- find bar state ("3 of 12", match case) ----
// WKWebView reports no match count: the count comes from a script (find_count_js), the current index follows next/previous.
struct FindUi {
    FindOptions opts;
    std::string last_text;
    const void* last_view = nullptr;
    unsigned current = 0, total = 0;
    bool counted = false;  // false until the number of matches of the last search is known
};
FindUi g_find;

// Number of matches of `q` in the visible text of the page (capped at 9999); evaluates to a number.
std::string find_count_js(const std::string& q, bool match_case) {
    return "(function(q,mc){try{var t=document.body?document.body.innerText:'';if(!mc){t=t.toLowerCase();q=q.toLowerCase();}"
           "var n=0,i=0;while(q.length&&(i=t.indexOf(q,i))>=0&&n<9999){n++;i+=q.length;}return n;}catch(_){return 0;}})(" +
           content_scripts_detail::js_literal(q) + "," + (match_case ? "true" : "false") + ")";
}

// ---- per-site preferences (zoom memory, permissions, user agent, hidden elements) ----
SitePrefs g_site_prefs;
std::string g_site_prefs_path;

void site_prefs_save() {
    if (g_site_prefs_path.empty()) return;
    std::error_code ec;
    fs::create_directories(fs::path(g_site_prefs_path).parent_path(), ec);
    { std::ofstream create(g_site_prefs_path, std::ios::binary | std::ios::trunc); }
    fs::permissions(g_site_prefs_path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    std::ofstream out(g_site_prefs_path, std::ios::binary | std::ios::trunc);
    out << g_site_prefs.serialize();
}

void site_prefs_load(const std::string& root) {
    g_site_prefs_path = (fs::path(root) / "site_prefs.ini").string();
    std::ifstream in(g_site_prefs_path, std::ios::binary);
    if (!in) return;
    g_site_prefs = SitePrefs::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
}

// ---- downloads: live total and speed ----
// Set by init_ui: sends the current download list to every open downloads tab. force=false is throttled; every state
// change passes force=true. (defined in part 3 / filled by the download delegate)
std::function<void(bool)> g_downloads_push;
DownloadLiveMap g_download_live;                                        // id -> total size and speed of running downloads
std::map<uint64_t, std::pair<int64_t, uint64_t>> g_download_sample;     // id -> time (monotonic us) and bytes of the last sample
std::set<uint64_t> g_download_private;                                  // downloads of isolated or Tor tabs
void download_live_forget(uint64_t id) { g_download_live.erase(id); g_download_sample.erase(id); }

// ---- per-view extras ----
int64_t memory_saver_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
const void* const kTabExtraKey = &kTabExtraKey;
HoreyeusTabExtra* tab_extra(WKWebView* view) {
    HoreyeusTabExtra* e = objc_getAssociatedObject(view, kTabExtraKey);
    if (!e) {
        e = [[HoreyeusTabExtra alloc] init];
        objc_setAssociatedObject(view, kTabExtraKey, e, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return e;
}

// true while a session is restored with a selected tab other than the first: no tab counts as the shown one yet.
bool g_restore_defer_shown = false;

// A page with typed-in text (fields changed from their defaults, editable areas) stays loaded.
const char* memory_saver_unsaved_js() {
    return "(function(){try{var e=document.querySelectorAll('input,textarea,[contenteditable]');for(var i=0;i<e.length;i++){var x=e[i];"
           "if(x.tagName==='INPUT'){var t=(x.type||'text').toLowerCase();if(t==='checkbox'||t==='radio'){if(x.checked!==x.defaultChecked)return true;}"
           "else if(t!=='hidden'&&t!=='submit'&&t!=='button'&&t!=='reset'&&t!=='image'&&x.value!==x.defaultValue)return true;}"
           "else if(x.tagName==='TEXTAREA'){if(x.value!==x.defaultValue)return true;}"
           "else if(x.isContentEditable&&(x.textContent||'').trim().length>0)return true;}return false;}catch(_){return true;}})()";
}

// ---- forced dark mode ----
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

// Collects the string members of a JSON object text ("" for anything else: not an object, other value types, too deep).
bool json_string_members(const std::string& payload, std::map<std::string, std::string>& out) {
    passkeys::Json j;
    if (payload.size() > 4096 || !passkeys::json_parse(payload, j, 4) || !j.is_object()) return false;
    for (const auto& m : j.members) {
        if (!m.second.is_string()) return false;
        out[m.first] = m.second.string;
    }
    return true;
}

// Adds one style sheet to the page (the page's own policy cannot stop an adopted sheet). Used for hidden elements.
std::string site_css_js(const std::string& css) {
    return "(function(){try{var D=document,css=" + content_scripts_detail::js_literal(css) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);}catch(_){}})()";
}

// Per-site "block autoplay": media may not start before the first click, key or touch. (WKWebViewConfiguration cannot change
// after the view exists, so this is a script run for pages of sites set to Block.)
const char* autoplay_block_js() {
    return "(function(){try{if(window.__hyNoAuto)return;window.__hyNoAuto=1;var ok=false;var g=function(){ok=true;};"
           "['pointerdown','keydown','touchstart'].forEach(function(t){addEventListener(t,g,true);});"
           "var p=HTMLMediaElement.prototype.play;HTMLMediaElement.prototype.play=function(){if(!ok){try{this.pause();}catch(_){}"
           "return Promise.reject(new DOMException('Autoplay blocked','NotAllowedError'));}return p.apply(this,arguments);};"
           "document.querySelectorAll('video,audio').forEach(function(m){if(!ok){try{m.pause();}catch(_){}}});}catch(_){}})()";
}

// Page info target, picked at the click and checked again when the page is served.
std::string g_page_info_target, g_page_info_tls;
int g_page_info_cookies = 0;
bool g_page_info_failed = false;

// Subject and issuer of the certificate of a loaded https page ("" when unknown).
std::string tls_summary_for(WKWebView* view) {
    if (!view) return std::string();
    SecTrustRef trust = view.serverTrust;
    if (!trust) return std::string();
    auto name_of = [](SecCertificateRef c) -> std::string {
        CFStringRef s = c ? SecCertificateCopySubjectSummary(c) : nullptr;
        if (!s) return std::string();
        NSString* ns = (__bridge NSString*)s;
        std::string r = ns.UTF8String ?: "";
        CFRelease(s);
        return r;
    };
    std::string out;
    CFArrayRef chain = SecTrustCopyCertificateChain(trust);
    if (chain) {
        const CFIndex n = CFArrayGetCount(chain);
        if (n > 0) {
            const std::string subj = name_of(static_cast<SecCertificateRef>(const_cast<void*>(CFArrayGetValueAtIndex(chain, 0))));
            if (!subj.empty()) out = "Issued to " + subj;
        }
        if (n > 1) {
            const std::string iss = name_of(static_cast<SecCertificateRef>(const_cast<void*>(CFArrayGetValueAtIndex(chain, 1))));
            if (!iss.empty()) out += std::string(out.empty() ? "" : ", ") + "issued by " + iss;
        }
        CFRelease(chain);
    }
    CFErrorRef err = nullptr;
    if (!SecTrustEvaluateWithError(trust, &err)) out += std::string(out.empty() ? "" : ". ") + "The certificate has problems.";
    if (err) CFRelease(err);
    if (out.size() > 400) out.resize(400);
    return out;
}

// View source: the text of the last page asked for. Memory only, replaced by the next request, 5 MB at most.
std::string g_source_url, g_source_text;
// Session-only toggles and the address shown on horeyeus://qr/ (memory only, never written to disk).
// g_caret_browsing is kept for the shared menu code; WKWebView has no public caret browsing switch (see report).
bool g_caret_browsing = false, g_zoom_text_only = false;
std::string g_qr_url;
constexpr size_t kSourceCap = 5u * 1024u * 1024u;

// Only ordinary web and file pages show their source.
bool source_viewable(const std::string& url) {
    return url.size() < 2048 && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("file://", 0) == 0);
}

// Named sessions live in <data_root>/sessions. Only ordinary web tabs are saved.
std::string sessions_dir() { return (std::filesystem::path(UserConfig::data_root_dir()) / "sessions").string(); }
bool session_url_ok(const std::string& u) {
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
bool cookie_domain_under(const std::string& key, const std::string& site) {
    return key == site || (key.size() > site.size() && key.compare(key.size() - site.size(), site.size(), site) == 0 &&
                           key[key.size() - site.size() - 1] == '.');
}

// Spell checking follows Settings -> Writing. WebKit reads the user default; the first listed language is set on the
// shared spell checker.
void apply_spell_to_context(const UserConfig& cfg) {
    [[NSUserDefaults standardUserDefaults] setBool:(cfg.spell_check ? YES : NO) forKey:@"WebContinuousSpellCheckingEnabled"];
    if (!cfg.spell_check) return;
    const std::vector<std::string> langs = cfg.spell_check_language_list();
    if (!langs.empty()) {
        NSString* l = [NSString stringWithUTF8String:langs.front().c_str()];
        if (l.length) [[NSSpellChecker sharedSpellChecker] setLanguage:l];
    }
}

// Filter list (Settings -> Privacy): the user's own EasyList-format file, turned into WebKit content rules, compiled by
// WKContentRuleListStore in <data_root>/filters. Nothing is downloaded. g_filter is added to every tab's content controller.
WKContentRuleList* g_filter = nil;
std::function<void(bool changed, const std::string& message)> g_filter_loaded;  // set by p0_init_stores
uint64_t g_filter_generation = 0;

void filter_list_reload(const UserConfig& cfg, std::shared_ptr<std::atomic<bool>> alive) {
    const uint64_t gen = ++g_filter_generation;
    if (!cfg.adblock_enabled || !cfg.filter_list_file_exists()) {
        const bool had = g_filter != nil;
        g_filter = nil;
        if (g_filter_loaded && had) g_filter_loaded(true, cfg.adblock_enabled ? "Filter list: file not found, blocking is off." : "");
        else if (g_filter_loaded && cfg.adblock_enabled) g_filter_loaded(false, "Filter list: choose a file that exists in Settings -> Privacy.");
        return;
    }
    const std::string path = cfg.filter_list_path;
    const std::string store_dir = (std::filesystem::path(UserConfig::data_root_dir()) / "filters").string();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        std::string json, error;
        size_t rules = 0, skipped = 0;
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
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
            if (!alive || !alive->load() || gen != g_filter_generation) return;
            if (!error.empty()) { if (g_filter_loaded) g_filter_loaded(false, error); return; }
            std::error_code mk;
            std::filesystem::create_directories(store_dir, mk);
            WKContentRuleListStore* store = [WKContentRuleListStore storeWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:store_dir.c_str()]]];
            NSString* nsjson = [NSString stringWithUTF8String:json.c_str()];
            if (!store || !nsjson) { if (g_filter_loaded) g_filter_loaded(false, "The filter list was refused: unknown error"); return; }
            [store compileContentRuleListForIdentifier:@"prowseir-list" encodedContentRuleList:nsjson
                                     completionHandler:^(WKContentRuleList* list, NSError* err) {
                if (!alive || !alive->load() || gen != g_filter_generation) return;
                if (!list) {
                    const std::string msg = err.localizedDescription.UTF8String ?: "";
                    if (g_filter_loaded) g_filter_loaded(false, "The filter list was refused: " + (msg.empty() ? std::string("unknown error") : msg));
                    return;
                }
                g_filter = list;
                if (g_filter_loaded)
                    g_filter_loaded(true, "Filter list loaded: " + std::to_string(rules) + " rules" +
                                              (skipped ? ", " + std::to_string(skipped) + " not supported" : std::string()));
            }];
        });
    });
}

bool g_reader_auto = false;  // the reader was started by the site's "open in reader" setting (no CSS fallback then)

// Permission prompt queue (camera and microphone; WKWebView has no delegate for location or notifications).
struct PermPending {
    WKWebView* view = nil;
    std::string host;
    std::vector<std::string> kinds;       // site_prefs kinds to remember
    std::string what;                     // "use your camera" (verb phrase after "wants to")
    bool can_remember = false;
    bool done = false;
    NSAlert* alert = nil;
    std::function<void(bool)> answer;     // calls the WebKit decision handler
};
std::deque<std::shared_ptr<PermPending>> g_perm_queue;
// Allow clicks that were not remembered (or came from an isolated tab): (view, host) pairs allowed for the current document.
std::set<std::pair<const void*, std::string>> g_notif_session_allow;

std::string keyword_key_for_host(const std::string& host, const std::vector<SearchKeyword>& existing) {
    std::vector<std::string> labels;
    std::string cur;
    for (char c : host) { if (c == '.') { labels.push_back(cur); cur.clear(); } else cur.push_back(c); }
    labels.push_back(cur);
    std::string base = labels.size() >= 2 ? labels[labels.size() - 2] : labels[0];
    if (labels.size() >= 3 && labels.back().size() == 2 && base.size() <= 3) base = labels[labels.size() - 3];
    std::string key;
    for (char c : base) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) key.push_back(static_cast<char>(std::tolower(u)));
    }
    if (key.size() > 12) key.resize(12);
    if (key.empty()) return key;
    auto taken = [&](const std::string& k) {
        for (const auto& e : existing) if (e.key == k) return true;
        return false;
    };
    std::string out = key;
    for (int n = 2; taken(out) && n < 100; ++n) out = key + std::to_string(n);
    return taken(out) ? std::string() : out;
}

// Removes an offline reading copy, only when it is a regular .mhtml file directly inside the offline folder.
void delete_offline_copy(const std::string& dir, const std::string& path) {
    if (path.empty() || dir.empty()) return;
    std::error_code ec;
    const fs::path p = fs::path(path).lexically_normal();
    if (p.parent_path() != fs::path(dir).lexically_normal() || p.extension() != ".mhtml") return;
    if (fs::is_regular_file(fs::symlink_status(p, ec)) && !ec) fs::remove(p, ec);
}

// Address-bar suggestion state (shared with the suggestion wiring of the other parts).
struct SuggState {
    std::string prev_text;
    bool setting = false;
    std::string completed_full;
    size_t completed_typed_chars = 0;
    unsigned long long idle_gen = 0;
    std::vector<bool> switch_rows;
    std::string last_raw, last_url;
    long long last_at = 0;
    bool intranet_bar_shown = false;
};
SuggState g_sugg;

// Notices: a desktop notification (NSUserNotification) with up to one extra button. Handlers run on the main thread.
// Callers capture the `alive` flag themselves.
struct NoticeAction { std::string key, label; std::function<void()> run; };
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
void desktop_notify(const NoticeText& text, std::function<void()> on_click, std::vector<NoticeAction> actions = {}) {
    NSUserNotificationCenter* center = [NSUserNotificationCenter defaultUserNotificationCenter];
    if (!center) return;
    center.delegate = hy_notice_delegate();
    NSUserNotification* n = [[NSUserNotification alloc] init];
    static unsigned long long seq = 0;
    NSString* ident = [NSString stringWithFormat:@"horeyeus-%llu", ++seq];
    n.identifier = ident;
    n.title = [NSString stringWithUTF8String:text.summary.c_str()] ?: @"";
    n.informativeText = [NSString stringWithUTF8String:text.body.c_str()] ?: @"";
    std::vector<NoticeAction> acts = actions;
    if (!acts.empty()) {
        n.hasActionButton = YES;
        n.actionButtonTitle = [NSString stringWithUTF8String:acts[0].label.c_str()] ?: @"Open";
        NSMutableArray* more = [NSMutableArray array];
        for (size_t i = 1; i < acts.size(); ++i) {
            NSString* k = [NSString stringWithUTF8String:acts[i].key.c_str()];
            NSString* l = [NSString stringWithUTF8String:acts[i].label.c_str()];
            if (k && l) [more addObject:[NSUserNotificationAction actionWithIdentifier:k title:l]];
        }
        if (more.count) n.additionalActions = more;
    }
    void (^handler)(NSString*) = ^(NSString* key) {
        const std::string k = key.UTF8String ?: "";
        if (k.empty()) { if (on_click) on_click(); return; }
        for (size_t i = 0; i < acts.size(); ++i)
            if ((i == 0 && k == "open") || acts[i].key == k) { if (acts[i].run) acts[i].run(); return; }
        if (on_click) on_click();
    };
    hy_notice_delegate().handlers[ident] = handler;
    [center deliverNotification:n];
}
#pragma clang diagnostic pop

// A notice for a window that is not the focused one: the dock icon bounces once (informational request); nothing when
// the window is the key window.
void notice_window_if_unfocused(NSWindow* window) {
    if (!window || window.isKeyWindow) return;
    [NSApp requestUserAttention:NSInformationalRequest];
}

}  // namespace

#elif HY_P0_SECTION == 3
// ==================== SECTION 3: IMPL (inside struct BrowserApp::Impl) ====================

    // ---- part 0 state ----
    NSTextField* p0_find_count = nil;      // "3 of 12" in the find row
    NSButton* p0_find_case = nil;          // "Aa" match-case toggle in the find row
    NSTextField* p0_zoom_chip = nil;       // "125%" chip at the right end of the address pill
    NSTextField* p0_link_bar = nil;        // link address on hover (bottom left of the window)
    NSAlert* p0_ask_alert = nil;           // the question shown by ask_bar_show
    dispatch_source_t p0_timer = nil;      // memory saver, once a minute

    // Loads the stores and the filter list. Called once from the constructor.
    void p0_init_stores() {
        closed_tabs_load(UserConfig::data_root_dir(), config);
        site_prefs_load(UserConfig::data_root_dir());
        g_force_dark_on = config.force_dark_web;
        apply_spell_to_context(config);
        g_filter_loaded = [this](bool changed, const std::string& message) {
            if (!message.empty()) show_toast(message);
            if (changed) p0_apply_filter_to_tabs();
        };
        filter_list_reload(config, alive);
    }

    // Hands the compiled filter list (or none) to every tab; goudp:// app views have their own content controller.
    void p0_apply_filter_to_tabs() {
        for (size_t i = 0; i < tabs.size(); ++i) {
            if (i < tab_goudp.size() && tab_goudp[i]) continue;
            WKUserContentController* ucc = tabs[i].configuration.userContentController;
            [ucc removeAllContentRuleLists];
            if (g_filter) [ucc addContentRuleList:g_filter];
        }
    }

    bool p0_tab_private(size_t i) const {
        if (i >= tabs.size()) return true;
        return (i < tab_isolated.size() && tab_isolated[i]) || (i < tab_tor.size() && tab_tor[i]) || config.tor_whole_browser ||
               (i < tab_goudp.size() && tab_goudp[i]);
    }

    // ---- site view settings (minimum font, user agent, popups, autoplay) ----
    void apply_site_view_settings(WKWebView* wv) {
        if (!wv) return;
        const size_t idx = index_of(wv);
        if (idx >= tabs.size() || (idx < tab_goudp.size() && tab_goudp[idx])) return;
        const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        const bool web = is_web_uri(url);
        const bool isolated = idx < tab_isolated.size() && tab_isolated[idx];
        const bool tor = (idx < tab_tor.size() && tab_tor[idx]) || config.tor_whole_browser;
        wv.configuration.preferences.minimumFontSize = ui_fix::min_font_for_page(web, config.min_font_size);
        const bool use_prefs = web && !isolated && !tor;
        const std::string host = use_prefs ? SitePrefs::host_of(url) : std::string();
        const std::string ua = use_prefs ? g_site_prefs.user_agent(host) : std::string();
        wv.customUserAgent = [NSString stringWithUTF8String:(ua.empty() ? build_user_agent() : ua).c_str()];
        const Perm popups = host.empty() ? Perm::Ask : g_site_prefs.permission(host, "popups");
        wv.configuration.preferences.javaScriptCanOpenWindowsAutomatically =
            (popups == Perm::Allow ? YES : popups == Perm::Block ? NO : (config.allow_popups ? YES : NO));
        if (!host.empty() && g_site_prefs.permission(host, "autoplay") == Perm::Block) run_js(wv, autoplay_block_js());
        p0_apply_zoom(wv);
    }

    // Zoom of one view: page zoom, or text only (private text zoom) when "Zoom text only" is on.
    void p0_apply_zoom(WKWebView* wv) {
        const double z = config.ui_scale * config.default_zoom;
        if (!g_zoom_text_only) {
            wv.pageZoom = z;
            @try { [wv setValue:@1.0 forKey:@"_textZoom"]; } @catch (NSException*) {}
            return;
        }
        wv.pageZoom = config.ui_scale;
        @try { [wv setValue:@(config.default_zoom) forKey:@"_textZoom"]; } @catch (NSException*) {}
    }

    // "125%" chip while the zoom differs from the default (nothing at 100%).
    void p0_zoom_chip_set(double zoom, double default_zoom) {
        if (!p0_zoom_chip) return;
        const std::string txt = zoom_chip_text(zoom, default_zoom);
        if (txt.empty()) { p0_zoom_chip.hidden = YES; return; }
        p0_zoom_chip.stringValue = [NSString stringWithUTF8String:txt.c_str()];
        p0_zoom_chip.hidden = NO;
    }
    void keys_zoom_chip_set(double zoom, double default_zoom) { p0_zoom_chip_set(zoom, default_zoom); }

    // Builds the chip inside the address pill `box` (right end, over the field's trailing padding).
    void p0_install_zoom_chip(NSView* box) {
        if (!box || p0_zoom_chip) return;
        NSTextField* chip = [NSTextField labelWithString:@""];
        chip.translatesAutoresizingMaskIntoConstraints = NO;
        chip.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
        chip.textColor = [NSColor secondaryLabelColor];
        chip.hidden = YES;
        [box addSubview:chip];
        [NSLayoutConstraint activateConstraints:@[
            [chip.trailingAnchor constraintEqualToAnchor:box.trailingAnchor constant:-12],
            [chip.centerYAnchor constraintEqualToAnchor:box.centerYAnchor],
        ]];
        p0_zoom_chip = chip;
    }

    // ---- find bar: match-case toggle and the "3 of 12" count ----
    void p0_find_install(NSView* root, NSSearchField* find, id target, SEL case_action) {
        if (!root || !find || p0_find_count) return;
        NSButton* aa = [NSButton buttonWithTitle:@"Aa" target:target action:case_action];
        aa.translatesAutoresizingMaskIntoConstraints = NO;
        aa.bezelStyle = NSBezelStyleRecessed;
        [aa setButtonType:NSButtonTypePushOnPushOff];
        aa.toolTip = @"Match case";
        aa.hidden = YES;
        NSTextField* cnt = [NSTextField labelWithString:@""];
        cnt.translatesAutoresizingMaskIntoConstraints = NO;
        cnt.font = [NSFont systemFontOfSize:12];
        cnt.textColor = [NSColor secondaryLabelColor];
        cnt.alignment = NSTextAlignmentRight;
        cnt.hidden = YES;
        [root addSubview:aa];
        [root addSubview:cnt];
        [NSLayoutConstraint activateConstraints:@[
            [aa.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-8],
            [aa.centerYAnchor constraintEqualToAnchor:find.centerYAnchor],
            [aa.widthAnchor constraintEqualToConstant:36],
            [cnt.trailingAnchor constraintEqualToAnchor:aa.leadingAnchor constant:-6],
            [cnt.centerYAnchor constraintEqualToAnchor:find.centerYAnchor],
            [cnt.widthAnchor constraintEqualToConstant:84],
        ]];
        p0_find_case = aa;
        p0_find_count = cnt;
    }
    void p0_find_show(bool show) {
        if (p0_find_case) p0_find_case.hidden = !show;
        if (p0_find_count) p0_find_count.hidden = !show;
        if (!show) { g_find.last_text.clear(); g_find.counted = false; g_find.total = g_find.current = 0; p0_find_refresh(); }
    }
    void p0_find_refresh() {
        if (!p0_find_count) return;
        const std::string s = g_find.last_text.empty() ? std::string() : find_label_text(g_find.counted, g_find.current, g_find.total);
        p0_find_count.stringValue = [NSString stringWithUTF8String:s.c_str()] ?: @"";
    }
    void p0_find_toggle_case() {
        g_find.opts.match_case = !g_find.opts.match_case;
        if (p0_find_case) p0_find_case.state = g_find.opts.match_case ? NSControlStateValueOn : NSControlStateValueOff;
        g_find.counted = false;
    }
    // One search step (Return = next, Shift+Return = previous) with the count.
    void p0_find_run(NSSearchField* field, bool backwards) {
        WKWebView* wv = active_view();
        if (!wv || !field) return;
        if (field.stringValue.length == 0) {
            g_find.last_text.clear(); g_find.total = g_find.current = 0; g_find.counted = false; p0_find_refresh();
            return;
        }
        const std::string text = field.stringValue.UTF8String ?: "";
        const bool fresh = text != g_find.last_text || g_find.last_view != (__bridge const void*)wv || !g_find.counted;
        if (fresh) { g_find.current = 0; g_find.total = 0; g_find.counted = false; }
        g_find.last_text = text;
        g_find.last_view = (__bridge const void*)wv;
        WKFindConfiguration* how = [[WKFindConfiguration alloc] init];
        how.backwards = backwards;
        how.caseSensitive = g_find.opts.match_case ? YES : NO;
        how.wraps = YES;
        auto guard = alive;
        Impl* me = this;
        [wv findString:field.stringValue withConfiguration:how completionHandler:^(WKFindResult* result) {
            if (!guard->load()) return;
            if (!result.matchFound) {
                g_find.total = 0; g_find.current = 0; g_find.counted = true;
                me->p0_find_refresh();
                me->show_toast("No match on this page");
                return;
            }
            if (!fresh && g_find.counted) {
                g_find.current = find_step_index(g_find.current, g_find.total, !backwards);
                me->p0_find_refresh();
                return;
            }
            NSString* js = [NSString stringWithUTF8String:find_count_js(text, g_find.opts.match_case).c_str()];
            [wv evaluateJavaScript:js completionHandler:^(id value, NSError* err) {
                if (!guard->load() || g_find.last_text != text) return;
                unsigned total = 0;
                if ([value isKindOfClass:[NSNumber class]]) {
                    const double raw = [(NSNumber*)value doubleValue];
                    if (raw >= 1) total = static_cast<unsigned>(std::min(raw, 9999.0));
                }
                if (total == 0) total = 1;  // WebKit found one, the page text did not (shadow DOM, hidden text): show "1 of 1"
                g_find.total = total;
                g_find.current = 1;
                g_find.counted = true;
                me->p0_find_refresh();
            }];
        }];
    }

    // ---- link address on hover ----
    void p0_install_link_bar(NSView* root) {
        if (!root || p0_link_bar) return;
        NSTextField* lb = [NSTextField labelWithString:@""];
        lb.translatesAutoresizingMaskIntoConstraints = NO;
        lb.font = [NSFont systemFontOfSize:12];
        lb.drawsBackground = YES;
        lb.backgroundColor = [NSColor windowBackgroundColor];
        lb.textColor = [NSColor labelColor];
        lb.lineBreakMode = NSLineBreakByTruncatingMiddle;
        lb.hidden = YES;
        [root addSubview:lb positioned:NSWindowAbove relativeTo:nil];
        [NSLayoutConstraint activateConstraints:@[
            [lb.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:6],
            [lb.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-30],
            [lb.widthAnchor constraintLessThanOrEqualToConstant:520],
        ]];
        p0_link_bar = lb;
    }
    void p0_link_hover(const std::string& url) {
        if (!p0_link_bar) return;
        const std::string shown = link_hover_text(url);
        if (shown.empty()) { p0_link_bar.hidden = YES; return; }
        p0_link_bar.stringValue = [NSString stringWithUTF8String:shown.c_str()] ?: @"";
        p0_link_bar.hidden = NO;
    }

    // Script that reports the link under the pointer (separate handler "horeyeuslink": no page-message names involved).
    static const char* link_hover_script() {
        return "(function(){try{if(window.__hyLink)return;window.__hyLink=1;var last='';var send=function(u){if(u===last)return;last=u;"
               "try{window.webkit.messageHandlers.horeyeuslink.postMessage(String(u));}catch(_){}};"
               "document.addEventListener('mouseover',function(e){var a=e.target&&e.target.closest?e.target.closest('a[href]'):null;send(a?a.href:'');},true);"
               "document.addEventListener('mouseout',function(e){if(!e.relatedTarget)send('');},true);}catch(_){}})();";
    }

    // ---- memory saver (unload idle tabs) ----
    // Puts the unloaded view's history aside (interactionState) and shows about:blank; tab title and address stay.
    void memory_saver_put_to_sleep(WKWebView* wv) {
        if (!wv) return;
        HoreyeusTabExtra* ex = tab_extra(wv);
        if (ex.sleeping) return;
        ex.pending_uri = wv.URL.absoluteString;
        ex.pending_title = wv.title;
        ex.state = wv.interactionState;
        ex.sleeping = YES;
        [wv loadHTMLString:@"" baseURL:[NSURL URLWithString:@"about:blank"]];
        if (refresh_tabs) refresh_tabs();
    }
    // Wake-up: the history comes back and the page loads again (a plain load of the remembered address when no state).
    void memory_saver_wake(WKWebView* wv) {
        if (!wv) return;
        HoreyeusTabExtra* ex = tab_extra(wv);
        if (!ex.sleeping) return;
        ex.sleeping = NO;
        ex.last_active = memory_saver_now();
        ex.back_forward = YES;  // the scroll position of the page comes back as after Back
        id st = ex.state;
        NSString* uri = ex.pending_uri;
        ex.state = nil;
        if (st) wv.interactionState = st;
        else if (uri.length) [wv loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:uri]]];
        if (refresh_tabs) refresh_tabs();
    }
    // Once a minute: background web tabs idle for the chosen time (Settings -> unload_idle_tabs_minutes) are unloaded.
    void p0_start_timers() {
        if (p0_timer) return;
        p0_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer(p0_timer, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), 60 * NSEC_PER_SEC, 5 * NSEC_PER_SEC);
        auto guard = alive;
        Impl* me = this;
        dispatch_source_set_event_handler(p0_timer, ^{
            if (!guard->load()) return;
            me->p0_memory_saver_tick();
        });
        dispatch_resume(p0_timer);
    }
    void p0_memory_saver_tick() {
        const int64_t now = memory_saver_now();
        const int minutes = config.unload_idle_tabs_minutes;
        std::vector<port::TabActivity> acts;
        std::vector<WKWebView*> by_id;  // TabActivity::id - 1
        const size_t cur = active_index();
        for (size_t i = 0; i < tabs.size(); ++i) {
            WKWebView* wv = tabs[i];
            HoreyeusTabExtra* ex = tab_extra(wv);
            if (i == cur) { ex.last_active = now; if (ex.sleeping) memory_saver_wake(wv); }
            if (ex.last_active == 0) ex.last_active = now;
            if (!UserConfig::valid_unload_idle_minutes(minutes) || minutes <= 0) continue;
            // Never: goudp:// tabs, isolated and Tor tabs, built-in pages, a page that is loading, the split-screen pane.
            const std::string u = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
            if (p0_tab_private(i) || (!is_web_uri(u) && !ex.sleeping) || wv == split_view || wv.loading) continue;
            port::TabActivity a;
            a.id = by_id.size() + 1;
            a.last_active = ex.last_active;
            a.pinned = i < tab_pinned.size() && tab_pinned[i];
            a.playing_audio = [playing_views containsObject:wv] ? true : false;
            a.loaded = !ex.sleeping;
            a.is_current = (i == cur);
            acts.push_back(a);
            by_id.push_back(wv);
        }
        auto guard = alive;
        Impl* me = this;
        for (uint64_t id : port::tabs_to_unload(acts, now, minutes)) {
            if (id == 0 || id > by_id.size()) continue;
            WKWebView* wv = by_id[id - 1];
            // A page with typed-in text stays loaded (see memory_saver_unsaved_js).
            [wv evaluateJavaScript:[NSString stringWithUTF8String:memory_saver_unsaved_js()] completionHandler:^(id value, NSError* err) {
                if (!guard->load()) return;
                const bool unsaved = (!err && [value isKindOfClass:[NSNumber class]]) ? [(NSNumber*)value boolValue] : true;
                if (unsaved) return;
                const size_t i = me->index_of(wv);
                if (i >= me->tabs.size() || i == me->active_index() || me->p0_tab_private(i) || wv.loading ||
                    (i < me->tab_pinned.size() && me->tab_pinned[i]) || [me->playing_views containsObject:wv] || wv == me->split_view) return;
                me->memory_saver_put_to_sleep(wv);
            }];
        }
    }
    // The address a session file holds for a tab: a tab that was never loaded or is unloaded keeps its pending address.
    std::string life_session_address(WKWebView* wv) {
        if (!wv) return std::string();
        HoreyeusTabExtra* ex = tab_extra(wv);
        const bool unloaded = ex.sleeping || ex.lazy;
        const std::string pending = ex.pending_uri.length ? std::string(ex.pending_uri.UTF8String ?: "") : std::string();
        const std::string view_uri = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        return ui_life::session_address(view_uri, pending, unloaded, view_uri);
    }

    // ---- forced dark mode, hidden elements, reader default, scroll restore: after a page finished ----
    void p0_page_finished(WKWebView* wv) {
        if (!wv) return;
        const size_t idx = index_of(wv);
        if (idx >= tabs.size() || (idx < tab_goudp.size() && tab_goudp[idx])) return;
        const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        apply_site_view_settings(wv);
        if (!is_web_uri(url)) return;
        const std::string site = SitePrefs::host_of(url);
        if (!site.empty() && !p0_tab_private(idx)) {
            const std::string css = element_hide_css(g_site_prefs.hidden_selectors(site));
            if (!css.empty()) run_js(wv, site_css_js(css));
        }
        g_force_dark_on = config.force_dark_web;
        if (g_force_dark_on) {
            auto guard = alive;
            [wv evaluateJavaScript:[NSString stringWithUTF8String:force_dark_guard_js().c_str()] completionHandler:^(id value, NSError* err) {
                if (!guard->load() || err || ![value isKindOfClass:[NSNumber class]] || ![(NSNumber*)value boolValue] || !g_force_dark_on) return;
                run_js(wv, force_dark_apply_js());
            }];
        }
        HoreyeusTabExtra* ex = tab_extra(wv);
        if (ex.back_forward) {
            ex.back_forward = NO;
            NSNumber* y = ex.scroll[[NSString stringWithUTF8String:url.c_str()]];
            if (y && y.intValue > 0) run_js(wv, scroll_restore_js(y.intValue));
        }
        if (!site.empty() && wv == active_view() && !p0_tab_private(idx) && g_site_prefs.reader_default(site) &&
            ![reader_views containsObject:wv]) {
            g_reader_auto = true;
            toggle_reader_mode();
            g_reader_auto = false;
        }
    }
    // Settings -> force dark websites changed: every web tab follows at once.
    void p0_force_dark_changed() {
        g_force_dark_on = config.force_dark_web;
        for (WKWebView* wv : web_tabs()) {
            const std::string u = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
            if (!is_web_uri(u)) continue;
            if (g_force_dark_on) p0_page_finished(wv);
            else run_js(wv, force_dark_remove_js());
        }
    }

    // ---- ask question (Linux "ask bar"): a sheet with the yes button and Cancel ----
    void ask_bar_hide() {
        NSAlert* a = p0_ask_alert;
        p0_ask_alert = nil;
        if (a && window && window.attachedSheet == a.window) [window endSheet:a.window returnCode:NSModalResponseCancel];
    }
    void ask_bar_show(const std::string& text, const char* yes_label, std::function<void()> yes) {
        if (!window) return;
        ask_bar_hide();
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = [NSString stringWithUTF8String:text.c_str()] ?: @"";
        [a addButtonWithTitle:[NSString stringWithUTF8String:yes_label] ?: @"OK"];
        [a addButtonWithTitle:@"Cancel"];
        p0_ask_alert = a;
        auto guard = alive;
        Impl* me = this;
        [a beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) {
            if (!guard->load()) return;
            if (me->p0_ask_alert == a) me->p0_ask_alert = nil;
            if (r == NSAlertFirstButtonReturn && yes) yes();
        }];
    }

    // ---- permission prompts (camera, microphone) ----
    void perm_show_front() {
        if (g_perm_queue.empty() || !window) return;
        std::shared_ptr<PermPending> p = g_perm_queue.front();
        if (p->alert) return;  // already showing
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = [NSString stringWithUTF8String:(p->host + " wants to " + p->what).c_str()] ?: @"";
        NSButton* allow_btn = [a addButtonWithTitle:@"Allow"];
        NSButton* block_btn = [a addButtonWithTitle:@"Block"];
        allow_btn.keyEquivalent = @"\r";
        block_btn.keyEquivalent = @"\033";  // Esc dismisses = blocks this time
        NSButton* remember = nil;
        if (p->can_remember) {
            remember = [NSButton checkboxWithTitle:@"Remember for this site" target:nil action:nil];
            [remember sizeToFit];
            a.accessoryView = remember;
        }
        p->alert = a;
        auto guard = alive;
        Impl* me = this;
        [a beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) {
            if (!guard->load()) return;
            me->perm_finish(p, r == NSAlertFirstButtonReturn, remember && remember.state == NSControlStateValueOn);
        }];
    }
    // Answers the request. remember stores the choice for the site (only when the box is ticked and allowed).
    void perm_finish(std::shared_ptr<PermPending> p, bool allow, bool remember) {
        if (p->done) return;
        p->done = true;
        for (auto it = g_perm_queue.begin(); it != g_perm_queue.end(); ++it)
            if (*it == p) { g_perm_queue.erase(it); break; }
        if (allow && std::find(p->kinds.begin(), p->kinds.end(), "notifications") != p->kinds.end())
            g_notif_session_allow.insert({(__bridge const void*)p->view, p->host});
        if (remember && p->can_remember) {
            for (const auto& k : p->kinds) g_site_prefs.set_permission(p->host, k, allow ? Perm::Allow : Perm::Block);
            site_prefs_save();
        }
        if (p->answer) p->answer(allow);
        p->alert = nil;
        perm_show_front();
    }
    // Denies everything still waiting for this view (page navigated away, tab closed or rebuilt).
    void perm_drop_view(WKWebView* view) {
        for (auto it = g_notif_session_allow.begin(); it != g_notif_session_allow.end();)
            it = it->first == (__bridge const void*)view ? g_notif_session_allow.erase(it) : std::next(it);
        std::vector<std::shared_ptr<PermPending>> mine;
        for (const auto& p : g_perm_queue) if (p->view == view) mine.push_back(p);
        for (const auto& p : mine) {
            NSAlert* a = p->alert;
            if (a && window && window.attachedSheet == a.window) {
                [window endSheet:a.window returnCode:NSModalResponseCancel];  // the sheet's handler answers "deny"
            } else {
                perm_finish(p, false, false);
            }
        }
    }
    // WKUIDelegate hook: the answer (0 deny, 1 allow, 2 WebKit's default prompt) may come later from the sheet.
    void p0_media_permission(WKWebView* view, const std::string& page_url, int kind /*0 cam, 1 mic, 2 both*/,
                             std::function<void(int)> decide) {
        const size_t idx = index_of(view);
        if (idx >= tabs.size() || !is_web_uri(page_url)) { decide(2); return; }  // built-in pages and goudp:// keep the default
        const std::string host = SitePrefs::host_of(page_url);
        const bool tor = (idx < tab_tor.size() && tab_tor[idx]) || config.tor_whole_browser;
        if (tor || host.empty() || (idx < tab_goudp.size() && tab_goudp[idx])) { decide(0); return; }
        std::vector<std::string> kinds;
        if (kind == 0 || kind == 2) kinds.push_back("camera");
        if (kind == 1 || kind == 2) kinds.push_back("microphone");
        const std::string what = kind == 2 ? "use your camera and microphone" : kind == 0 ? "use your camera" : "use your microphone";
        const bool store = !(idx < tab_isolated.size() && tab_isolated[idx]);  // an isolated tab asks every time and remembers nothing
        bool any_block = false, all_allow = store;
        if (store) {
            for (const auto& k : kinds) {
                const Perm p = g_site_prefs.permission(host, k);
                if (p == Perm::Block) any_block = true;
                if (p != Perm::Allow) all_allow = false;
            }
        }
        if (any_block) { decide(0); return; }
        if (all_allow) { decide(1); return; }
        if (g_perm_queue.size() >= 6) { decide(0); return; }
        auto p = std::make_shared<PermPending>();
        p->view = view;
        p->host = host;
        p->kinds = kinds;
        p->what = what;
        p->can_remember = store;
        p->answer = [decide](bool allow) { decide(allow ? 1 : 0); };
        g_perm_queue.push_back(p);
        perm_show_front();
    }

    // ---- notices, downloads ----
    // "Open" / "Show in folder" of a finished download, from its own saved path (never from page input).
    void gaps_open_download(const std::string& dest_path, bool show_folder) {
        if (dest_path.empty()) return;
        std::error_code ec;
        const fs::path dest(dest_path);
        if (!fs::exists(dest, ec)) { show_toast("The file is gone: " + dest.filename().string()); return; }
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:dest.string().c_str()]];
        if (!url) return;
        if (show_folder) { [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[url]]; return; }
        if (!ui_gaps::download_openable(dest.filename().string())) {
            show_toast("Programs are not opened from here; use Show in folder.");
            return;
        }
        [[NSWorkspace sharedWorkspace] openURL:url];
    }
    // A finished download: notice with Open / Show in folder while the window is not focused (file name only). A download of
    // an isolated or Tor tab only flags the window.
    void p0_download_finished_notice(const std::string& name, const std::string& dest, bool is_private) {
        if (!window || window.isKeyWindow) return;
        if (is_private) { notice_window_if_unfocused(window); return; }
        auto guard = alive;
        Impl* me = this;
        desktop_notify(download_notice_text(name),
                       [guard, me]() { if (guard->load()) { [NSApp activateIgnoringOtherApps:YES]; [me->window makeKeyAndOrderFront:nil]; } },
                       dest.empty() ? std::vector<NoticeAction>() : std::vector<NoticeAction>{
                           {"open", "Open", [guard, me, dest]() { if (guard->load()) me->gaps_open_download(dest, false); }},
                           {"folder", "Show in folder", [guard, me, dest]() { if (guard->load()) me->gaps_open_download(dest, true); }}});
        notice_window_if_unfocused(window);
    }

    // ---- save page as / save as PDF ----
    // NSSavePanel as a sheet; `done(path)` gets "" when cancelled.
    void p0_save_dialog(const char* title, const std::string& name, std::function<void(const std::string&)> done) {
        NSSavePanel* panel = [NSSavePanel savePanel];
        panel.message = [NSString stringWithUTF8String:title];
        panel.nameFieldStringValue = [NSString stringWithUTF8String:name.c_str()] ?: @"page";
        panel.canCreateDirectories = YES;
        const fs::path dir = config.download_folder(platform::downloads_dir());
        panel.directoryURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:dir.string().c_str()]];
        auto guard = alive;
        [panel beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) {
            if (!guard->load()) return;
            done(r == NSModalResponseOK && panel.URL.path ? std::string(panel.URL.path.UTF8String ?: "") : std::string());
        }];
    }
    void save_page_as() {
        WKWebView* wv = active_view();
        const size_t idx = active_index();
        if (!wv || idx >= tabs.size() || (idx < tab_goudp.size() && tab_goudp[idx])) return;
        const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        if (url.rfind("goudp://", 0) == 0 || url.rfind("go://", 0) == 0) { show_toast("This page cannot be saved."); return; }
        const std::string title = wv.title ? std::string(wv.title.UTF8String ?: "") : std::string();
        const std::string suggested = page_save_name(title, url, ".webarchive");
        auto guard = alive;
        Impl* me = this;
        p0_save_dialog("Save page as", suggested, [guard, me, wv](const std::string& picked) {
            if (picked.empty() || !guard->load()) return;
            me->show_toast("Saving the page...");
            [wv createWebArchiveDataWithCompletionHandler:^(NSData* data, NSError* err) {
                if (!guard->load()) return;
                bool ok = data && !err;
                if (ok) ok = [data writeToFile:[NSString stringWithUTF8String:picked.c_str()] atomically:YES];
                me->show_toast(ok ? "SAVED PAGE: " + picked : std::string("The page could not be saved."));
            }];
        });
    }
    void save_page_pdf() {
        WKWebView* wv = active_view();
        const size_t idx = active_index();
        if (!wv || idx >= tabs.size() || (idx < tab_goudp.size() && tab_goudp[idx])) return;
        const std::string url = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        if (url.rfind("goudp://", 0) == 0 || url.rfind("go://", 0) == 0) { show_toast("This page cannot be saved."); return; }
        const std::string title = wv.title ? std::string(wv.title.UTF8String ?: "") : std::string();
        const std::string suggested = page_save_name(title, url, ".pdf");
        auto guard = alive;
        Impl* me = this;
        p0_save_dialog("Save as PDF", suggested, [guard, me, wv](const std::string& picked) {
            if (picked.empty() || !guard->load()) return;
            me->show_toast("Saving the PDF...");
            [wv createPDFWithConfiguration:[[WKPDFConfiguration alloc] init] completionHandler:^(NSData* data, NSError* err) {
                if (!guard->load()) return;
                bool ok = data && !err;
                if (ok) ok = [data writeToFile:[NSString stringWithUTF8String:picked.c_str()] atomically:YES];
                me->show_toast(ok ? "SAVED PDF: " + picked : std::string("The PDF could not be saved."));
            }];
        });
    }

    // ---- reading list: reading time and offline copies ----
    // Words of the page (reading time) after it was added; evicted entries lose their offline copy (the .mhtml files exist
    // only on Linux, so nothing else is written here).
    void p0_reading_after_add(WKWebView* wv, const std::string& url) {
        auto guard = alive;
        Impl* me = this;
        [wv evaluateJavaScript:[NSString stringWithUTF8String:ui_data::word_count_js().c_str()] completionHandler:^(id value, NSError* err) {
            if (!guard->load() || err || ![value isKindOfClass:[NSNumber class]]) return;
            const int words = ui_data::reading_words_clamped([(NSNumber*)value doubleValue]);
            if (words > 0) me->reading.set_words(url, words);
        }];
        const std::string offline = (fs::path(bookmarks.storage_dir()) / "reading_offline").string();
        for (const std::string& gone : reading.take_evicted_offline_paths()) delete_offline_copy(offline, gone);
    }

    // ---- share menu: Copy link / Copy as Markdown link / QR code ----
    void p0_share_menu(NSObject* target, SEL copy_sel, SEL md_sel, SEL qr_sel) {
        NSMenu* m = [[NSMenu alloc] initWithTitle:@"Share"];
        m.autoenablesItems = NO;
        NSMenuItem* a = [[NSMenuItem alloc] initWithTitle:@"Copy link" action:copy_sel keyEquivalent:@""];
        NSMenuItem* b = [[NSMenuItem alloc] initWithTitle:@"Copy as Markdown link" action:md_sel keyEquivalent:@""];
        NSMenuItem* c = [[NSMenuItem alloc] initWithTitle:@"QR code" action:qr_sel keyEquivalent:@""];
        for (NSMenuItem* it in @[a, b, c]) { it.target = target; [m addItem:it]; }
        NSView* anchor = url_box ?: root_view;
        dispatch_async(dispatch_get_main_queue(), ^{
            [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, anchor.bounds.size.height + 2) inView:anchor];
        });
    }
    void p0_share_copy_link() {
        const std::string u = active_url();
        if (u.empty()) return;
        copy_to_clipboard(u);
        show_toast("SHARE LINK COPIED -> " + u);
    }
    void p0_share_copy_markdown() {
        WKWebView* wv = active_view();
        const std::string u = active_url();
        if (u.empty()) return;
        copy_to_clipboard(markdown_link(wv.title ? std::string(wv.title.UTF8String ?: "") : std::string(), u));
        show_toast("Markdown link copied");
    }

    // ---- fullscreen hint ----
    void p0_fullscreen_hint() { show_toast("Press F11 or Esc to exit full screen"); }

    // ---- per-site autoplay entry of the menu ----
    void p0_toggle_autoplay_here() {
        WKWebView* wv = active_view();
        const std::string url = active_url();
        const size_t idx = active_index();
        if (!wv || idx >= tabs.size() || p0_tab_private(idx) || !is_web_uri(url)) return;
        const std::string host = SitePrefs::host_of(url);
        if (host.empty()) return;
        const bool blocked = g_site_prefs.permission(host, "autoplay") == Perm::Block;
        g_site_prefs.set_permission(host, "autoplay", blocked ? Perm::Allow : Perm::Block);
        site_prefs_save();
        for (size_t i = 0; i < tabs.size(); ++i) {
            if (p0_tab_private(i)) continue;
            const std::string u = tabs[i].URL.absoluteString ? std::string(tabs[i].URL.absoluteString.UTF8String ?: "") : std::string();
            if (SitePrefs::host_of(u) == host) apply_site_view_settings(tabs[i]);
        }
        show_toast(blocked ? "Autoplay allowed on " + host
                           : "Autoplay blocked on " + host + " (media starts after a click; reload the page)");
    }

    // Recently closed tabs and windows (closed_tabs_store.hpp, kept across restarts when the setting allows).
    void p0_closed_tab_push(WKWebView* v, size_t i) {
        if (!v || i >= tabs.size()) return;
        const bool iso = i < tab_isolated.size() && tab_isolated[i];
        const bool tor = (i < tab_tor.size() && tab_tor[i]) || config.tor_whole_browser;
        const std::string uri = std::string(v.URL.absoluteString.UTF8String ?: "");
        if (!closed_tab_storable(uri, iso, tor)) return;
        std::string title = std::string(v.title.UTF8String ?: "");
        if (title == "New Tab") title.clear();
        g_closed_tabs.push({uri, title, i < tab_pinned.size() && tab_pinned[i], static_cast<int>(i), static_cast<int64_t>(std::time(nullptr))});
        closed_tabs_save();
    }
    // Closing the whole window: the tabs can come back together (Reopen closed window).
    void p0_closed_window_push() {
        std::vector<ClosedTab> win;
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < tabs.size(); ++i) {
            const bool iso = i < tab_isolated.size() && tab_isolated[i];
            const bool tor = (i < tab_tor.size() && tab_tor[i]) || config.tor_whole_browser;
            const std::string uri = std::string(tabs[i].URL.absoluteString.UTF8String ?: "");
            if (!closed_tab_storable(uri, iso, tor)) continue;
            std::string title = std::string(tabs[i].title.UTF8String ?: "");
            if (title == "New Tab") title.clear();
            win.push_back({uri, title, i < tab_pinned.size() && tab_pinned[i], static_cast<int>(i), now});
        }
        if (!win.empty()) g_closed_tabs.push_window(std::move(win));
        closed_tabs_save();  // writes the list only while restore_tabs is on; otherwise removes the file at a clean exit
    }

#elif HY_P0_SECTION == 4
// ==================== SECTION 4: CTRL (inside @implementation HoreyeusBaseMacController) ====================

// Camera and microphone: the stored site choice, or a sheet that asks (queued, one at a time).
- (void)webView:(WKWebView*)webView requestMediaCapturePermissionForOrigin:(WKSecurityOrigin*)origin
        initiatedByFrame:(WKFrameInfo*)frame type:(WKMediaCaptureType)type
        decisionHandler:(void (^)(WKPermissionDecision decision))decisionHandler {
    auto* impl = self.impl;
    const std::string url = webView.URL.absoluteString ? std::string(webView.URL.absoluteString.UTF8String ?: "") : std::string();
    const int kind = type == WKMediaCaptureTypeCamera ? 0 : type == WKMediaCaptureTypeMicrophone ? 1 : 2;
    auto guard = impl->alive;
    void (^handler)(WKPermissionDecision) = [decisionHandler copy];
    impl->p0_media_permission(webView, url, kind, [handler, guard](int d) {
        if (!guard->load()) { handler(WKPermissionDecisionDeny); return; }
        handler(d == 1 ? WKPermissionDecisionGrant : d == 0 ? WKPermissionDecisionDeny : WKPermissionDecisionPrompt);
    });
}

// "Aa" in the find row.
- (void)onFindCase:(id)sender {
    auto* impl = self.impl;
    impl->p0_find_toggle_case();
    if (impl->find_field.stringValue.length) impl->p0_find_run(impl->find_field, false);
}

// Share menu items.
- (void)onShareCopyLink:(id)sender { self.impl->p0_share_copy_link(); }
- (void)onShareCopyMarkdown:(id)sender { self.impl->p0_share_copy_markdown(); }
- (void)onShareQr:(id)sender {
    auto* impl = self.impl;
    const std::string u = impl->active_url();
    if (u.empty()) return;
    horeyeus::g_qr_url = u;
    // horeyeus://qr/ is served by the page part's scheme handler; an open qr tab is reused.
    [self openPageTab:@"horeyeus://qr/" reusing:@[@"horeyeus://qr"]];
}

// Reopen closed tab: newest entry of the persisted list.
- (void)p0ReopenTab {
    auto* impl = self.impl;
    std::optional<horeyeus::ClosedTab> ct = horeyeus::g_closed_tabs.pop();
    if (!ct) { impl->show_toast("No recently closed tabs"); return; }
    horeyeus::closed_tabs_save();
    [self createTabWithUrl:[NSString stringWithUTF8String:ct->url.c_str()] isolated:NO tor:NO];
    if (ct->pinned && !impl->tabs.empty()) [self setPinned:YES atIndex:static_cast<NSInteger>(impl->active_index()) announce:NO];
    impl->show_toast("REOPENED TAB: " + ct->url);
}

// Reopen closed window: the tabs of the last closed window, in their old order.
- (void)p0ReopenWindow {
    auto* impl = self.impl;
    std::optional<std::vector<horeyeus::ClosedTab>> w = horeyeus::g_closed_tabs.pop_window();
    if (!w) { impl->show_toast("No closed window to reopen."); return; }
    horeyeus::closed_tabs_save();
    std::vector<horeyeus::ClosedTab> sorted = *w;
    std::stable_sort(sorted.begin(), sorted.end(), [](const horeyeus::ClosedTab& a, const horeyeus::ClosedTab& b) { return a.index < b.index; });
    for (const auto& ct : sorted) {
        [self createTabWithUrl:[NSString stringWithUTF8String:ct.url.c_str()] isolated:NO tor:NO];
        if (ct.pinned && !impl->tabs.empty()) [self setPinned:YES atIndex:static_cast<NSInteger>(impl->active_index()) announce:NO];
    }
    impl->show_toast("REOPENED WINDOW: " + std::to_string(sorted.size()) + " tab(s)");
}

// New Window: a second process with one home tab, started the way a torn-off tab is.
- (void)p0NewWindow {
    auto* impl = self.impl;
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
}

// View page source: the page is fetched again (same cookies) and shown on horeyeus://source/ (served by the pages part).
- (void)p0ViewSource {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    if (!wv) return;
    const std::string url = std::string(wv.URL.absoluteString.UTF8String ?: "");
    if (!horeyeus::source_viewable(url)) {
        impl->show_toast("The source of this page cannot be shown: only web and file pages have a viewable source.");
        return;
    }
    auto guard = impl->alive;
    __weak HoreyeusBaseMacController* weakSelf = self;
    [wv callAsyncJavaScript:@"const r = await fetch(location.href, {credentials: 'include'}); return await r.text();"
                  arguments:@{} inFrame:nil inContentWorld:WKContentWorld.pageWorld
          completionHandler:^(id result, NSError* error) {
        HoreyeusBaseMacController* me = weakSelf;
        if (!me || !guard->load()) return;
        if (error || ![result isKindOfClass:[NSString class]]) { me.impl->show_toast("The source of this page is not available."); return; }
        std::string text([(NSString*)result UTF8String] ?: "");
        const bool cut = text.size() > horeyeus::kSourceCap;
        if (cut) { text.resize(horeyeus::kSourceCap); text += "\n... (shown up to 5 MB, the page is larger)\n"; }
        horeyeus::g_source_text = text;
        horeyeus::g_source_url = url;
        [me openPageTab:@"horeyeus://source/" reusing:@[@"horeyeus://source"]];
    }];
}

// Add search keyword: the focused search box of a website becomes a keyword for the address bar.
- (void)p0AddSearchKeyword {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    if (!wv || impl->p0_tab_private(impl->active_index())) return;
    const std::string page = std::string(wv.URL.absoluteString.UTF8String ?: "");
    if (!horeyeus::is_web_uri(page)) return;
    auto guard = impl->alive;
    __weak HoreyeusBaseMacController* weakSelf = self;
    NSString* js = [NSString stringWithUTF8String:horeyeus::search_form_info_js().c_str()];
    [wv evaluateJavaScript:js completionHandler:^(id result, NSError* error) {
        HoreyeusBaseMacController* me = weakSelf;
        if (!me || !guard->load()) return;
        auto* im = me.impl;
        auto no = [im]() { im->show_toast("Click into a website's search box first, then try again."); };
        NSString* nowUrl = im->active_view().URL.absoluteString;
        if (error || ![result isKindOfClass:[NSString class]] || ((NSString*)result).length > 8192 ||
            !nowUrl || page != std::string(nowUrl.UTF8String ?: "")) { no(); return; }
        NSData* data = [(NSString*)result dataUsingEncoding:NSUTF8StringEncoding];
        id obj = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if (![obj isKindOfClass:[NSDictionary class]]) { no(); return; }
        NSDictionary* d = obj;
        auto str = [&](NSString* k) { id v = d[k]; return std::string([v isKindOfClass:[NSString class]] ? [(NSString*)v UTF8String] : ""); };
        const std::string action = str(@"action"), method = str(@"method"), field = str(@"field");
        std::vector<std::pair<std::string, std::string>> others;
        id o = d[@"others"];
        if ([o isKindOfClass:[NSArray class]])
            for (id pair in (NSArray*)o) {
                if (![pair isKindOfClass:[NSArray class]] || [(NSArray*)pair count] != 2 || others.size() >= 40) continue;
                id a = [(NSArray*)pair objectAtIndex:0];
                id b = [(NSArray*)pair objectAtIndex:1];
                if ([a isKindOfClass:[NSString class]] && [b isKindOfClass:[NSString class]])
                    others.emplace_back(std::string([(NSString*)a UTF8String]), std::string([(NSString*)b UTF8String]));
            }
        const auto kw = horeyeus::keyword_from_form(action, method, field, others);
        if (!kw) { im->show_toast("This search box cannot be added (it needs a plain GET search)."); return; }
        std::vector<horeyeus::SearchKeyword> list = horeyeus::parse_keywords(im->config.search_keywords);
        horeyeus::SearchKeyword add = *kw;
        add.key = horeyeus::keyword_key_for_host(add.name, list);
        if (add.key.empty() || add.url_template.size() > 1800) { im->show_toast("Could not make a keyword for this site."); return; }
        im->ask_bar_show("Add search keyword \"" + add.key + "\" for " + add.name + "? Then type \"" + add.key + " words\" in the address bar.", "Add",
                         [im, add, guard]() {
            if (!guard->load()) return;
            std::vector<horeyeus::SearchKeyword> cur = horeyeus::parse_keywords(im->config.search_keywords);
            for (const auto& e : cur) if (e.key == add.key || e.url_template == add.url_template) { im->show_toast("That keyword already exists."); return; }
            cur.push_back(add);
            const std::string text = horeyeus::serialize_keywords(cur);
            if (text.size() > horeyeus::UserConfig::kMaxSearchKeywordsText) { im->show_toast("The keyword list is full."); return; }
            im->config.search_keywords = text;
            im->config.save();
            im->show_toast("Search keyword \"" + add.key + "\" added (rename it in Settings > Search)");
        });
    }];
}

// Actions that belong to this part (called from -runAction: for ids it does not know). Returns YES when handled.
- (BOOL)p0RunAction:(const std::string&)action {
    auto* impl = self.impl;
    if (action == "save_page_as" || action == "save_page") { impl->save_page_as(); return YES; }
    if (action == "reopen_tab") { [self p0ReopenTab]; return YES; }
    if (action == "reopen_window") { [self p0ReopenWindow]; return YES; }
    if (action == "new_window") { [self p0NewWindow]; return YES; }
    if (action == "add_search_keyword") { [self p0AddSearchKeyword]; return YES; }
    if (action == "view_source") { [self p0ViewSource]; return YES; }
    if (action == "save_pdf") { impl->save_page_pdf(); return YES; }
    if (action == "autoplay_site") { impl->p0_toggle_autoplay_here(); return YES; }
    if (action == "zoom_text_only") {
        horeyeus::g_zoom_text_only = !horeyeus::g_zoom_text_only;
        for (WKWebView* wv : impl->web_tabs()) impl->p0_apply_zoom(wv);
        impl->show_toast(std::string("ZOOM TEXT ONLY -> ") + (horeyeus::g_zoom_text_only ? "ON" : "OFF"));
        return YES;
    }
    return NO;
}

// Link under the pointer (handler "horeyeuslink").
- (void)p0LinkHover:(WKScriptMessage*)message {
    if (![message.body isKindOfClass:[NSString class]] || message.webView != self.impl->active_view()) return;
    const std::string u = [(NSString*)message.body UTF8String] ?: "";
    self.impl->p0_link_hover(u.size() > 4096 ? std::string() : u);
}

// The tab shows the remembered title while its page is unloaded.
- (NSString*)p0TitleForTab:(WKWebView*)wv {
    HoreyeusTabExtra* ex = horeyeus::tab_extra(wv);
    if ((ex.sleeping || ex.lazy) && ex.pending_title.length) return ex.pending_title;
    if ((ex.sleeping || ex.lazy) && ex.pending_uri.length) {
        const std::string t = horeyeus::ui_life::lazy_tab_title(ex.pending_uri.UTF8String ?: "");
        return [NSString stringWithUTF8String:t.c_str()];
    }
    return wv.title.length ? wv.title : nil;
}

#elif HY_P0_SECTION == 5
// ==================== SECTION 5: MENU_NEW (inside -onMenu:, after "Reopen closed tab") ====================
    addAction(@"New Window", @"macwindow", @"new_window", -1);
    addAction(@"Reopen closed window", nil, @"reopen_window", -1);
    addPage(@"Recently closed", @"clock.arrow.circlepath", @"horeyeus://recently-closed/");

#elif HY_P0_SECTION == 6
// ==================== SECTION 6: MENU_PAGE (inside -onMenu:, after "Print or save as PDF") ====================
    addAction(@"Save page as\xE2\x80\xA6", @"square.and.arrow.down", @"save_page_as", -1);
    addAction(@"Save as PDF\xE2\x80\xA6", @"doc.richtext", @"save_pdf", -1);
    addAction(@"View page source", @"chevron.left.forwardslash.chevron.right", @"view_source", -1);
    addAction(@"Add search keyword from the focused search box", nil, @"add_search_keyword", -1);
    addAction(@"Page info", @"info.circle", @"page_info", -1);
    addAction(@"Zoom text only", @"textformat.size", @"zoom_text_only", horeyeus::g_zoom_text_only ? 1 : 0);
    {
        const size_t p0_idx = impl->active_index();
        const std::string p0_host = horeyeus::SitePrefs::host_of(cur_url);
        if (!p0_host.empty() && !impl->p0_tab_private(p0_idx)) {
            const bool p0_blocked = horeyeus::g_site_prefs.permission(p0_host, "autoplay") == horeyeus::Perm::Block;
            addAction(p0_blocked ? @"Allow autoplay on this site" : @"Block autoplay on this site", @"play.slash", @"autoplay_site", -1);
        }
    }

#elif HY_P0_SECTION == 7
// ==================== SECTION 7: SCRIPTS (inside -makeWebViewIsolated:tor:) ====================
    {
        // Web pages only: scroll position memory, and the video speed keys in every frame.
        const std::string p0_scroll = horeyeus::web_pages_only_js(horeyeus::scroll_save_js());
        [ucc addUserScript:[[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:p0_scroll.c_str()]
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:YES]];
        const std::string p0_speed = horeyeus::web_pages_only_js(horeyeus::video_speed_js());
        [ucc addUserScript:[[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:p0_speed.c_str()]
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:NO]];
        // Link address on hover (handler name "horeyeuslink").
        [ucc addScriptMessageHandler:self name:@"horeyeuslink"];
        const std::string p0_link = horeyeus::web_pages_only_js(horeyeus::BrowserApp::Impl::link_hover_script());
        [ucc addUserScript:[[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:p0_link.c_str()]
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:YES]];
        // Filter list (Settings -> Privacy).
        if (horeyeus::g_filter) [ucc addContentRuleList:horeyeus::g_filter];
    }

#endif
