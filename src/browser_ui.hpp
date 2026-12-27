#pragma once
// Declares BrowserTab and BrowserApp, the browser window shared by all desktop ports.
// Linux (GTK/WebKitGTK) has the full class here; macOS and Windows get a small class with a hidden Impl.

#include "bookmarks.hpp"
#include "reading_list.hpp"
#include "config.hpp"
#include "extensions_manager.hpp"
#include "history_suggest.hpp"
#include "tab_groups.hpp"
#include "tab_order.hpp"
#include "privacy_manager.hpp"
#include "tor_proxy.hpp"

#include <chrono>
#include <memory>
#include <mutex>
#include "keybinds.hpp"
#include "site_modes.hpp"
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <vector>

#if defined(__linux__)
#include "gtk_webkit_abi.hpp"

namespace horeyeus {

// ==================== LINUX BROWSER TAB ====================
namespace passkeys { class GtkPasskeyBridge; class OpenSslCryptoBackend; class OsSecretStore; }
namespace ai { class AiService; class SecretStore; class AiBridge; }
class Vault;

struct GoUdpSession;
struct LocalChatd;

struct BrowserTab {
    std::shared_ptr<GoUdpSession> udp;  // goudp:// page of this tab and its helper (Linux)
    WebKitWebView* web_view = nullptr;
    std::chrono::steady_clock::time_point last_crash{};
    // Dedicated isolated / Tor per-tab WebKit context & data manager (nullptr when using shared context)
    WebKitWebsiteDataManager* own_wdm = nullptr;
    WebKitWebContext* own_ctx = nullptr;

    GtkWidget* tab_box = nullptr;
    GtkWidget* tab_btn = nullptr;
    GtkWidget* tab_label = nullptr;
    GtkWidget* mute_btn = nullptr;   // speaker icon; shown while the tab plays audio or is muted
    GtkWidget* mute_icon = nullptr;
    GtkWidget* tab_title_box = nullptr;      // icon and title inside tab_btn
    GtkWidget* tab_icon = nullptr;           // website icon; hidden while the globe shows
    GtkWidget* tab_icon_fallback = nullptr;  // globe for pages without an icon
    std::string icon_host;                   // site the shown icon belongs to ("" = globe)
    GtkWidget* tab_row = nullptr;   // dot, title and close button; its width request is the tab width
    GtkWidget* close_btn = nullptr;
    GtkWidget* pin_icon = nullptr;  // small pin marker; shown on a pinned tab in the side strip, where the title stays

    WebKitUserContentManager* content_manager = nullptr;
    std::string pending_tor_url;
    std::string uri;
    std::string title = "New Tab";
    double zoom_level = 1.0;

    bool isolated = false;
    bool tor_enabled = false;
    bool muted = false;
    bool pinned = false;            // sits in the pinned group at the start of the strip; compact, not closed by accident
    bool reader_mode = false;
    std::string custom_title;       // set from the tab's right-click menu ("" = page title)
    uint64_t tab_id = 0;            // [tabs] A55: unique in this window, never reused; tab groups are kept by it
    uint64_t opener_id = 0;         // [tabs] tab_order.hpp: the page this tab was opened from; memory only, never saved
    int64_t shown_order = 0;        // [tabs] tab_order.hpp: grows each time a tab is shown; 0 = never shown
    GtkWidget* group_chip = nullptr;  // [tabs] A55: the group name button, packed at the start of tab_row (first tab of a group)
    GdkPixbuf* thumb = nullptr;     // last preview for the tab switcher
    std::chrono::steady_clock::time_point last_thumb{};  // when a preview was last requested (throttle)
    ~BrowserTab() { if (thumb) g_object_unref(thumb); }
};

// ==================== LINUX BROWSERAPP CLASS ====================
class BrowserApp {
public:

    // ==================== CONSTRUCTION AND TABS ====================
    BrowserApp(PrivacyManager& privacy,
               BookmarkManager& bookmarks,
               UserConfig& config);
    ~BrowserApp();

    void init_ui(const std::string& initial_url = "");
    void run();

    // Navigation & multi-tab management
    BrowserTab* open_tab(const std::string& url,
                         bool switch_to = true,
                         bool force_isolated = false,
                         bool force_tor = false);
    // [tabs] A tab opened from the page of `from` (tab_order.hpp): placed by the setting "Links open", remembers that page.
    BrowserTab* open_link_tab(BrowserTab* from, const std::string& url, bool switch_to, bool isolated, bool tor);
    void close_tab(BrowserTab* tab);
    bool may_stop_downloads();  // asks while downloads run; false = keep the window
    void reopen_closed_tab();
    // [life] A77 "Unload tab" (tab menu), A76 lazy session restore, B92 crash recovery offer.
    void unload_tab(BrowserTab* tab);
    void life_extend_context_menu(WebKitWebView* view, WebKitContextMenu* menu, WebKitHitTestResult* hit);  // A44: entries after WebKit's own
    void life_recovery_start();            // find locks of crashed windows, offer to reopen their tabs, write this window's lock
    void life_recovery_write(bool force);  // keep this window's lock in step with the open tabs (never Tor/isolated tabs)
    void life_recovery_end();              // clean exit: the lock and its addresses are removed
    void select_tab(BrowserTab* tab);
    void cycle_tab(int delta);
    void select_tab_index(size_t index);
    BrowserTab* active_tab() const;
    void navigate_active(const std::string& raw_input);
    void load_uri_in_tab(BrowserTab* tab, const std::string& url);
    void adjust_zoom(double delta, bool reset = false);

    // ==================== PRIVACY CONTROLS ====================
    // Privacy Tier Features (all OFF / 100% by default, easily toggled ON/OFF)
    void toggle_tab_isolation_mode();
    void toggle_active_tab_isolation();
    void toggle_tor_whole_browser();
    void toggle_active_tab_tor();
    void toggle_js_blocker();
    void set_window_scale(double scale, bool persist = true);
    void adjust_window_scale(double delta, bool reset = false);
    void update_privacy_control_buttons();

    // ==================== SETTINGS, MENUS AND PAGES ====================
    // Settings, Extensions, Downloads, History, Account, Share, Three-Dots Menu
    void open_settings(const std::string& tab = "general");
    void open_downloads_page();
    void open_history_page();
    void open_account_page();
    void share_current_url(BrowserTab* tab = nullptr);  // nullptr = the current tab
    void toggle_save_current_site();
    void toggle_mute_current_tab();
    void toggle_mute_tab(BrowserTab* tab);
    // Pinned tabs: a group at the start of the strip (see chrome::pin_slot and friends in chrome_layout.hpp).
    void toggle_pin_tab(BrowserTab* tab);
    void set_tab_pinned(BrowserTab* tab, bool pinned, bool announce);
    size_t pin_clamped_slot(BrowserTab* tab, size_t target) const;  // keeps a slot inside the tab's own group
    void close_current_tab_guarded();                         // Ctrl+W: a pinned tab hands over to the next unpinned one
    void close_other_tabs(BrowserTab* keep);                  // never pinned tabs
    void close_tabs_to_the_right(BrowserTab* from);           // never pinned tabs
    std::vector<bool> pinned_flags() const;                   // by slot
    void duplicate_current_tab();
    void toggle_reader_mode();
    void print_current_page();
    void save_page_as();   // [save] A56: Ctrl+S, the page as one MHTML file
    void save_page_pdf();  // [save] A65: the page as a PDF file
    // Page screenshot as a PNG in the downloads folder (and on the clipboard); `full` = whole page, not the visible part.
    void take_screenshot(bool full);
    void fill_password(const std::string& entry_id);
    void open_password_menu();
    void toggle_password_manager();
    static void on_passwords_btn_clicked(GtkButton* btn, gpointer data);
    void open_file_dialog();
    void handle_vault_message(const std::string& msg);
    void handle_import_message(const std::string& msg);
    // AI companion (ai_service.hpp): the perow://ai page talks to these through the token-checked bridge.
    static void on_ai_btn_clicked(GtkButton* btn, gpointer data);
    void open_ai_page();   // the AI in a normal tab (onboarding, "Open in a tab")
    // The AI as a drop-down under the toolbar's AI button (ai_panel.hpp). One long-lived web view sits in a popover; it is
    // not a tab, so the tab strip, session restore, tab switcher and "close tabs" never see it.
    void toggle_ai_panel();
    void open_ai_panel();
    void close_ai_panel();
    void ensure_ai_panel_view();
    void refresh_ai_panel_if_stale();
    void handle_ai_message(BrowserTab* sender, std::string msg);
    void push_ai_status(BrowserTab* tab, bool detailed);
    void apply_ai_settings();
    void open_three_dots_menu();
    void open_extensions_popover();  // puzzle-piece button: installed extensions with on/off switches
    void rebuild_three_dots_menu();
    void update_downloads_button();
    void copy_text_to_clipboard(const std::string& text);
    void sync_account_to_project_origins(WebKitWebView* view = nullptr);
    void check_for_updates_now();
    void toggle_split_screen(const std::string& second_url = "");
    void split_with_tab(BrowserTab* tab);
    void swap_split_tabs();
    void close_split_screen();
    void rebuild_user_scripts();
    void apply_extension_live_to_all_tabs(const HoreyeusExtension& ext);
    void remove_extension_live_from_all_tabs(const std::string& ext_id);
    void prompt_install_extension(const HoreyeusExtension& incoming);
    void sync_theme_to_webviews();
    void sync_popup_setting_to_webviews();
    void sync_media_settings_to_webviews();
    void enter_media_fullscreen(WebKitWebView* view, bool from_auto_media = false);
    void leave_media_fullscreen(bool notify_js = false);
    void toggle_browser_fullscreen();
    std::string build_user_agent() const;

    // ==================== THEME AND APPEARANCE ====================
    // Theme & appearance (9 high-contrast themes)
    void apply_theme_css();
    void set_theme(const std::string& name);
    void cycle_theme();

    // ==================== FIND BAR AND COMMAND PROMPT ====================
    // Find-in-page bar (Ctrl+F)
    void open_find_bar();
    void close_find_bar();
    void find_in_page(const std::string& text, bool next = true, bool prev = false);

    // Bottom ':' command prompt
    void open_command_prompt();
    void close_command_prompt();
    void execute_command(const std::string& raw_cmd);
    void show_status_toast(const std::string& msg, int duration_ms = 7500);
    // [data] B94: a toast with one action button (e.g. "Undo"); the plain toast hides the button again.
    void show_status_toast_action(const std::string& msg, const std::string& action_label, std::function<void()> action, int duration_ms = 7500);
    void undo_bookmark_removal();  // [data] B94: BookmarkManager::restore_last_removed behind the "Undo" toast action
    void forget_site_for_tab(BrowserTab* tab);  // [data] A49: history, site data, site settings and closed tabs of one site, after a confirmation

    // ==================== BOOKMARKS AND PRIVACY PANEL ====================
    // Bookmarks
    void toggle_bookmark_current_page();
    void update_bookmark_button();
    void export_bookmarks();
    // Reading list (read later): saves the current page; never from Tor or isolated tabs.
    void save_current_to_reading_list();
    void open_reading_list();

    // Privacy & Theme Sidebar
    void toggle_privacy_panel();
    void open_privacy_panel();
    void close_privacy_panel();
    void update_privacy_badge();

    // ==================== BETA LAYOUTS AND RESKINS ====================
    // Developer beta layouts (HOREYEUS_DEV=1; see beta_layouts.hpp). Applies tab placement,
    // new-tab button, toolbar arrangement and tab label sizing live; CSS comes from apply_theme_css().
    void apply_beta_layout();
    // Homebar fits the window: narrower windows hide less-used buttons (they move into the ⋮ menu).
    void fit_homebar_to_window();
    std::vector<GtkWidget*> homebar_fit_hidden() const;
    static int homebar_fit_width(GtkWidget* w);
    int homebar_fit_rank(GtkWidget* w) const;
    void apply_homebar_fit();
    std::vector<GtkWidget*> homebar_fit_took_;  // buttons the fit hid itself (only these come back)
    // Tabs share the strip width: they shrink with the window and with the number of tabs.
    void fit_tabs_to_window();
    void update_tab_icon(BrowserTab* tab, bool reset = false);

    // ==================== BOOKMARK ICONS AND BOOKMARKS BAR ====================
    // Icons are cached on disk only for bookmarked sites (favicon_cache.hpp) and shown on the start page, the
    // bookmarks page, in address-bar suggestions and on the bookmarks bar (off by default, Ctrl+Shift+B).
    std::string bookmark_icon_root() const { return bookmarks_.storage_dir(); }
    std::set<std::string> bookmark_icon_hosts() const;  // bookmarked hosts that have a cached icon
    void save_bookmark_icon(BrowserTab* tab);           // writes the tab's icon when its site is bookmarked
    void forget_bookmark_icon(const std::string& url);  // after a removal: drops the icon of a host no bookmark uses
    // Background icon downloads (favicon_fetch.hpp) for bookmarked hosts that have no icon yet: once after start and
    // after every added bookmark; at most 3 at a time, each host once per run.
    void fetch_missing_bookmark_icons();
    void pump_icon_fetches();
    void finish_icon_fetch(const std::string& host, int outcome, const std::string& bytes);
    std::deque<std::string> icon_fetch_queue_;
    std::set<std::string> icon_fetch_tried_;
    int icon_fetch_running_ = 0;
    void bookmarks_changed();                           // refresh button and bar after an add or remove
    void toggle_bookmarks_bar();
    void apply_bookmarks_bar();                         // show or hide the bar (setting, fullscreen) and keep it under the toolbar
    void rebuild_bookmarks_bar();
    void fit_bookmarks_bar();
    void open_bookmark(const std::string& url, bool new_tab);
    void open_bookmark_background(const std::string& url);  // [tabs] B72: a tab behind the current one
    void show_bookmark_menu(GtkWidget* anchor, const std::string& url);
    void show_bookmark_overflow();
    GtkWidget* bm_bar_scroll_ = nullptr;  // scroller (no scrollbars) so the window may get narrower than the bar
    GtkWidget* bm_bar_ = nullptr;         // #bookmarks-bar
    GtkWidget* bm_more_btn_ = nullptr;    // "»" for the bookmarks that do not fit
    GtkWidget* bm_pop_ = nullptr;         // open context menu or overflow list
    std::string bm_last_folder_;          // folder chosen last in the bookmark window; this window only, never saved
    std::vector<GtkWidget*> bm_buttons_;  // one per bookmark shown (capped), in bookmark order
    size_t bm_fitted_ = 0;                // buttons that fit; the bookmarks after them are in the overflow list
    int bm_fit_width_ = -1;               // scroller width the buttons were last fitted for
    bool bm_fit_pending_ = false;
    int inline_strip_w_ = -1;  // width the in-toolbar tab strip asks for (-1 = not in the toolbar)
    int homebar_fit_tier_ = 0;
    GtkWidget* home_bar_scroll_ = nullptr;  // lets the window get narrower than the bar's minimum width
    bool homebar_fit_pending_ = false;
    void run_extension_action(const std::string& payload);  // "<extension id>:<action id>"

    // Reskins (beta_layouts.hpp / reskin_runtime.hpp): user-installed whole looks.
    void switch_reskin(const std::string& id);   // activate an installed reskin live ("classic" = Original)
    void send_reskin_vote(const std::string& payload);  // "<fav>:<csv>:1" (explicit consent click)

// ==================== PRIVATE INTERNALS ====================
private:
    void arrange_toolbar(const std::string& toolbar, const std::string& tab_position, const std::string& newtab_button);
    void reload_beta_pages(bool theme_changed);
    void reload_reskin_pages(const BrowserTab* skip = nullptr);  // skip: the page that asked (it redraws itself)
    int tab_label_chars() const;
    void size_tab_label(BrowserTab* tab);
    void build_window();
    void update_tab_styles();
    void update_tab_label(BrowserTab* tab);
    void update_tab_audio(BrowserTab* tab);
    void update_nav_buttons();
    void update_security_badge();
    void render_privacy_panel();
    void apply_media_settings(WebKitSettings* settings);
    void apply_js_policy_for_tab(BrowserTab* tab);
    void apply_tor_proxy_to_wdm(WebKitWebsiteDataManager* wdm, bool enable, const std::string& proxy_uri);
    void rebuild_tab_webview(BrowserTab* tab, bool want_isolated, bool want_tor);
    void release_tab_context(BrowserTab* tab);
    std::vector<WebKitWebView*> all_web_views() const;
    std::vector<std::string> all_open_urls() const;

    // ==================== SIGNAL TRAMPOLINES AND SHORTCUTS ====================
    // GTK / WebKit static signal trampolines
    static gboolean on_window_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static gboolean on_window_bar_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static gboolean on_window_key_release(GtkWidget* widget, GdkEvent* event, gpointer data);
    // Rebindable shortcuts (keybinds.hpp) and the tab switcher with previews.
    void run_action(const std::string& id);
    void start_shortcut_recording(const std::string& action);
    void finish_shortcut_recording(const std::string& combo);
    void reload_shortcuts_pages();
    std::string kb_recording_;
    std::string tap_pending_;
    guint tap_time_ = 0;
    void capture_tab_thumb(BrowserTab* tab, bool force = false);
    static void on_web_process_terminated(WebKitWebView* view, gint reason, gpointer data);
    void open_tab_switcher();
    void close_tab_switcher(bool activate);
    void switcher_move(int delta);
    void switcher_refresh_card(BrowserTab* tab);
    GtkWidget* switcher_win_ = nullptr;
    // Quick find palette (Ctrl+K, command_palette.hpp): a centred popover over the page area with one entry and
    // one result list for tabs, actions, bookmarks, history pages and a web search.
    enum class PaletteKind { Tab, Action, Bookmark, History, Web };
    struct PaletteRow {
        PaletteKind kind = PaletteKind::Action;
        std::string label;    // title shown
        std::string detail;   // address shown muted (tabs, bookmarks, history), also what gets opened
        std::string shortcut; // current shortcut of an action, "" = none
        std::string icon;     // gtk_icons name
        std::string action;   // keybinds action id ("" = use fn)
        BrowserTab* tab = nullptr;
        std::function<void()> fn;
    };
    void toggle_palette();
    bool palette_open() const;
    void close_palette(bool instant = false);
    void palette_refill();
    void palette_select(int index);
    void palette_run(size_t index, bool new_tab);
    bool palette_key(guint keyval, guint state);
    GtkWidget* palette_pop_ = nullptr;
    GtkWidget* palette_entry_ = nullptr;
    GtkWidget* palette_hint_ = nullptr;
    GtkWidget* palette_scroll_ = nullptr;
    GtkWidget* palette_list_ = nullptr;
    std::vector<PaletteRow> palette_rows_;
    int palette_sel_ = 0;
    std::vector<std::pair<BrowserTab*, GtkWidget*>> switcher_cards_;  // tab -> card button
    std::vector<GtkWidget*> switcher_images_;
    size_t switcher_index_ = 0;
    static void on_window_destroy(GtkWidget* widget, gpointer data);
    static void on_back_clicked(GtkButton* btn, gpointer data);
    static void on_forward_clicked(GtkButton* btn, gpointer data);
    static void on_reload_clicked(GtkButton* btn, gpointer data);
    static void on_home_clicked(GtkButton* btn, gpointer data);
    static void on_new_tab_clicked(GtkButton* btn, gpointer data);
    static void on_bookmark_clicked(GtkButton* btn, gpointer data);
    static void on_bookmarks_open_clicked(GtkButton* btn, gpointer data);
    static void on_split_btn_clicked(GtkButton* btn, gpointer data);
    static void on_settings_btn_clicked(GtkButton* btn, gpointer data);
    static void on_iso_btn_clicked(GtkButton* btn, gpointer data);
    static void on_tor_btn_clicked(GtkButton* btn, gpointer data);
    static void on_js_btn_clicked(GtkButton* btn, gpointer data);
    static void on_scale_btn_clicked(GtkButton* btn, gpointer data);
    static void on_privacy_btn_clicked(GtkButton* btn, gpointer data);
    static void on_downloads_btn_clicked(GtkButton* btn, gpointer data);
    static void on_share_btn_clicked(GtkButton* btn, gpointer data);
    static void on_menu_btn_clicked(GtkButton* btn, gpointer data);
    static void on_extensions_btn_clicked(GtkButton* btn, gpointer data);
    static void on_download_started(WebKitWebContext* ctx, WebKitDownload* download, gpointer data);
    static void on_cmd_btn_clicked(GtkButton* btn, gpointer data);
    static GtkWidget* on_create_popup(WebKitWebView* view, WebKitNavigationAction* action, gpointer data);
    static void on_url_activate(GtkEntry* entry, gpointer data);
    static void on_url_changed(GtkEntry* entry, gpointer data);
    static gboolean on_url_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static gboolean on_url_focus_out(GtkWidget* widget, GdkEvent* event, gpointer data);
    void url_suggest_show(const std::vector<Suggestion>& rows, bool animate_rows = true);
    void url_suggest_hide();
    bool suggest_animated() const;  // suggestion_animation_enabled and motion not reduced
    void url_suggest_select(int index);
    void url_suggest_pick(size_t index);
    static void on_cmd_activate(GtkEntry* entry, gpointer data);
    static gboolean on_cmd_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static void on_find_changed(GtkEntry* entry, gpointer data);
    static gboolean on_find_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static void on_script_message(WebKitUserContentManager* ucm, WebKitJavascriptResult* res, gpointer data);
    static void handle_page_message(BrowserApp* app, BrowserTab* sender, std::string source_uri, std::string msg);
    static void on_load_changed(WebKitWebView* view, WebKitLoadEvent ev, gpointer data);
    static gboolean on_load_failed(WebKitWebView* view, WebKitLoadEvent ev,
                                   const gchar* failing_uri, GError* error, gpointer data);
    static void on_title_notify(GObject* obj, void* pspec, gpointer data);
    static void on_progress_notify(GObject* obj, void* pspec, gpointer data);
    static gboolean on_decide_policy(WebKitWebView* view, WebKitPolicyDecision* decision,
                                     WebKitPolicyDecisionType type, gpointer data);
    static gboolean on_enter_fullscreen(WebKitWebView* view, gpointer data);
    static gboolean on_leave_fullscreen(WebKitWebView* view, gpointer data);
    static void on_horeyeus_scheme(WebKitURISchemeRequest* request, gpointer data);

    // ==================== SITE MODES, MANAGERS AND TOOLBAR WIDGETS ====================
    std::deque<std::string> recent_act_nonces_;  // perow://act/ replay guard
    // Per-site tab modes (site_modes.hpp) and the bar that asks for unknown sites.
    site_modes::Rules site_rules_;
    keybinds::Keymap keymap_;
    GtkWidget* site_bar_ = nullptr;
    GtkWidget* site_bar_lbl_ = nullptr;
    GtkWidget* site_bar_noask_ = nullptr;
    std::string site_bar_url_, site_bar_host_;
    void navigate_typed(const std::string& raw_input);
    // [sugg] B63/A35/B83: switch-to-tab target, paste and go, intranet hint (bodies next to navigate_typed).
    BrowserTab* sugg_switch_target(const std::string& url);
    void sugg_paste_and_go();
    void sugg_offer_intranet(const std::string& raw_input, const std::string& url);
    void show_site_mode_bar(const std::string& url, const std::string& host);
    void answer_site_mode_bar(const std::string& mode);
    bool apply_site_mode_to_tab(BrowserTab* tab, const std::string& mode, const std::string& url);
    bool host_in_history(const std::string& host);

    PrivacyManager& privacy_;
    BookmarkManager& bookmarks_;
    ReadingList reading_;  // stored next to the bookmarks file
    UserConfig& config_;
    ExtensionsManager extensions_;
    TorManager tor_;
    std::string active_tor_proxy_uri_ = "socks5://127.0.0.1:9050";

    GtkCssProvider* css_provider_ = nullptr;
    WebKitWebsiteDataManager* wdm_ = nullptr;
    WebKitWebContext* web_ctx_ = nullptr;
    WebKitUserContentManager* ucm_ = nullptr;

    GtkWidget* window_ = nullptr;
    GtkWidget* root_box_ = nullptr;
    GtkWidget* tab_bar_ = nullptr;
    GtkWidget* win_row_ = nullptr;
    GtkWidget* win_btns_ = nullptr;
    GtkWidget* tab_strip_ = nullptr;
    GtkWidget* new_tab_btn_ = nullptr;

    GtkWidget* home_bar_ = nullptr;
    GtkWidget* back_btn_ = nullptr;
    GtkWidget* forward_btn_ = nullptr;
    GtkWidget* reload_btn_ = nullptr;
    GtkWidget* home_btn_ = nullptr;
    GtkWidget* sec_badge_ = nullptr;
    GtkWidget* url_entry_ = nullptr;
    // Address-bar suggestions: a non-modal themed popover under the entry (focus stays in the entry).
    GtkWidget* url_suggest_pop_ = nullptr;
    GtkWidget* url_suggest_box_ = nullptr;
    std::vector<std::string> url_suggest_values_;  // value to open per row
    int url_suggest_sel_ = -1;                     // highlighted row, -1 = none
    std::vector<Suggestion> url_suggest_local_;    // local rows of the text now typed (web rows are merged into these)
    unsigned long long url_suggest_gen_ = 0;       // bumped on every change/hide; a web answer of an older one is dropped
    bool url_suggest_quiet_ = false;               // true while we set the entry text ourselves
    std::shared_ptr<LocalChatd> local_chatd_;  // "Run a server on this PC" (Driftline)
    GtkWidget* bookmark_btn_ = nullptr;
    GtkWidget* bookmarks_open_btn_ = nullptr;
    GtkWidget* iso_btn_ = nullptr;
    GtkWidget* tor_btn_ = nullptr;
    GtkWidget* js_btn_ = nullptr;
    GtkWidget* scale_btn_ = nullptr;
    GtkWidget* split_btn_ = nullptr;
    GtkWidget* downloads_btn_ = nullptr;
    GtkWidget* share_btn_ = nullptr;
    GtkWidget* passwords_btn_ = nullptr;
    GtkWidget* ai_btn_ = nullptr;
    std::unique_ptr<BrowserTab> ai_panel_tab_;  // holder of the panel's web view; deliberately not in tabs_
    GtkWidget* ai_panel_pop_ = nullptr;
    gint64 ai_panel_closed_us_ = 0;             // when the popover last closed (a click on the AI button right after it means "close")
    size_t ai_panel_page_key_ = 0;              // what the loaded panel page was built from (theme, scale, language)
    std::string ai_last_page_;  // last web page the user was on before opening the AI tab ("Research this page")
    GtkWidget* settings_btn_ = nullptr;
    GtkWidget* extensions_btn_ = nullptr;
    GtkWidget* extensions_popover_ = nullptr;
    GtkWidget* menu_btn_ = nullptr;
    GtkWidget* menu_popover_ = nullptr;
    GtkWidget* menu_box_ = nullptr;
    // Categorized menu: category column + items of the selected category.
    struct MenuEntry { std::string label; bool active = false; std::function<void()> fn; };
    std::vector<std::pair<std::string, std::vector<MenuEntry>>> menu_cats_;
    size_t menu_cat_index_ = 0;
    GtkWidget* menu_items_box_ = nullptr;
    std::vector<GtkWidget*> menu_cat_btns_;
    void render_menu_items();
    void select_menu_category(size_t index);

    // ==================== TAB MENU AND TAB DRAG ====================
    // Tab right-click menu.
    void show_tab_menu(BrowserTab* tab, GdkEvent* event);
    void rename_tab(BrowserTab* tab);
    // shared_too: for a tab with its own store (isolated, Tor) the normal store is cleaned as well.
    void delete_site_data_for_tab(BrowserTab* tab, bool shared_too = false);
    bool tab_alive(BrowserTab* tab) const;
    void attach_mouse_gestures(BrowserTab* tab);                    // [fix] item 1: host-side right-button drag gestures
    void run_mouse_gesture(BrowserTab* tab, const std::string& name);  // [fix] item 1: back|forward|reload|close
    // Tab drag: press + move past 8px. The tab follows the pointer along the strip, neighbours slide into their new
    // slots live, and on release it eases into its slot. Letting go well outside the strip or window opens the
    // tab in a new window. See browser_ui.cpp and tab_drag.hpp.
    void tab_drag_press(BrowserTab* tab, GdkEvent* event);
    gboolean tab_drag_motion(BrowserTab* tab, GdkEvent* event);
    void tab_drag_release(BrowserTab* tab, GdkEvent* event);
    void tab_drag_end(bool commit_pull_out);
    struct TabPointer {
        double along = 0, across = 0;    // pointer in strip coordinates: along / across the strip's axis
        double view = 0;                 // pointer along the axis, from the visible start of the (scrolled) strip
        bool outside_window = false;     // pointer left the window (tabdrag::left_window: some overshoot sideways is fine)
        bool have_root = false;          // root_x / root_y valid
        double root_x = 0, root_y = 0;   // screen position (X11)
        int box_x = 0, box_y = 0;        // pointer position inside the tab's box
        bool vertical = false;           // the strip is a vertical (left) tab bar
    };
    bool tab_drag_pointer(BrowserTab* tab, GdkEvent* event, TabPointer& out) const;
    void tab_drag_move_to(size_t target);
    void tab_drag_begin_visual(BrowserTab* tab, const TabPointer& p);
    void tab_drag_follow(double along);
    void tab_drag_reorder();                    // moves the dragged tab to the slot it is drawn over
    void tab_drag_autoscroll(gint64 now_us);    // tab held at an end of an overflowing strip: scroll it
    bool tab_slides_on() const;                 // Settings "Animated" and motion not reduced
    void open_tab_in_new_window(BrowserTab* tab);
    // Hand-over between windows: once the pointer leaves the strip, the press turns into a real GTK drag-and-drop
    // (MIME tabdrag::kTabMime, payload url + title) that the compositor can route to any window of this browser,
    // in this process or another. Every window's tab bar is a drop target.
    struct TabDnd {
        BrowserTab* tab = nullptr;     // the tab being carried (still in this window, dimmed)
        GtkWidget* icon = nullptr;     // drag icon window
        bool dropped_here = false;     // dropped on this window's own strip: the tab was just reordered
        bool failed = false;           // drag-failed fired
        bool pull_out = false;         // failed in a way that means "open it in a new window"
        size_t origin = 0;             // slot at the hand-over: Escape puts the tab back there
    } tab_dnd_;
    bool tab_drag_handover(BrowserTab* tab, GdkEvent* event);
    void tab_dnd_reset();                                      // drops the icon, the dimming and the state
    void tab_dnd_source_data(BrowserTab* tab, GtkSelectionData* data);
    gboolean tab_dnd_source_failed(BrowserTab* tab, gint result);
    void tab_dnd_source_end(BrowserTab* tab);
    void setup_tab_drop_target();
    static void refuse_tab_drops(GtkWidget* web_view);
    void tab_dnd_dest_motion(GtkWidget* via, gint x, gint y);  // own tab carried back over the strip: rearrange live
    gboolean tab_dnd_dest_drop(GtkWidget* via, GdkDragContext* ctx, guint time);
    void tab_dnd_dest_received(GtkWidget* via, GdkDragContext* ctx, gint x, gint y, GtkSelectionData* data, guint time);
    // [tabs] A55 tab groups: the model is tab_groups.hpp; the strip shows a chip on the first tab of a group.
    TabGroups tab_groups_;
    uint64_t next_tab_id_ = 1;
    // [tabs] tab_order.hpp
    uint64_t link_from_id_ = 0;  // from open_link_tab to open_tab: the page the next tab comes from
    uint64_t shown_id_ = 0;      // the tab shown last, by id
    int64_t shown_count_ = 0;
    std::vector<tab_order::Ref> tab_order_refs() const;
    size_t link_tab_place(const BrowserTab& tab);  // strip position of a tab opened from a page; it joins the page's group
    void tab_order_shown(BrowserTab* tab);
    void tab_groups_refresh();                       // chips, group marker and collapsed tabs follow the model
    void tab_group_new(BrowserTab* tab);             // asks for a name, then puts the tab in a new group
    void tab_group_assign(BrowserTab* tab, int group);
    void tab_groups_save();                          // beside the saved session (open-tab-groups.txt), same rules
    void tab_groups_load(const std::vector<uint64_t>& new_tab_ids_in_session_order);
    // [tabs] A75 hover card: 600 ms over a tab shows title, host and (web pages only) a picture of the page.
    guint hover_timer_ = 0;
    BrowserTab* hover_tab_ = nullptr;
    GtkWidget* hover_pop_ = nullptr;
    GtkWidget* hover_box_ = nullptr;
    GtkWidget* hover_img_ = nullptr;
    void hover_card_arm(BrowserTab* tab);
    void hover_card_show(BrowserTab* tab);
    void hover_card_hide();
    void hover_card_thumb_ready(BrowserTab* tab);    // capture_tab_thumb finished: add the picture to an open card
    // [tabs] A45 B33 B52 A96 A54: empty strip space, recently closed menu, link/text drops, tab search (Ctrl+Shift+E).
    bool tab_strip_press(GdkEvent* ev);                         // press on the empty part of the strip (window-level)
    void show_recent_closed_menu(GdkEvent* ev);                 // "Recently closed" submenu on the strip and the + button
    void restore_closed_entry(const std::string& url, int64_t closed_at, int index);  // reopens one entry, if still stored
    void tab_drop_external(GtkWidget* via, gint x, gint y, const std::string& data);  // a link or text dropped on the strip
    void toggle_tab_search();
    bool tab_search_open() const;
    void close_tab_search(bool instant = false);
    void tab_search_refill();
    void tab_search_select(int index);
    void tab_search_run(size_t index);
    bool tab_search_key(guint keyval, guint state);
    GtkWidget* tab_search_pop_ = nullptr;
    GtkWidget* tab_search_entry_ = nullptr;
    GtkWidget* tab_search_scroll_ = nullptr;
    GtkWidget* tab_search_list_ = nullptr;
    std::vector<BrowserTab*> tab_search_rows_;
    int tab_search_sel_ = 0;
    bool tab_layout(std::vector<int>& starts, std::vector<int>& sizes) const;  // slots in strip coordinates, by tabs_ order
    void tab_move_to_index(BrowserTab* tab, size_t target, bool animate);
    struct TabDrag {
        BrowserTab* tab = nullptr;
        bool pressed = false;       // button 1 is down on `tab`
        bool active = false;        // moved past the threshold: this is a drag, not a click
        bool out = false;           // pointer is outside the strip / window
        bool suppress_click = false;  // swallow the "clicked" that follows the release of a drag
        double press_x = 0, press_y = 0;  // strip coordinates of the press
        int off_x = 0, off_y = 0;         // pointer position inside the tab box at the press
        // Live layout model along the strip axis, in tabs_ order (slots without any visual offset).
        std::vector<int> starts, sizes;
        double visual_start = 0;          // where the dragged tab is drawn (strip coordinates, clamped to the strip)
        int grab = 0;                     // pointer position inside the dragged tab along the axis at the press
        double along = 0, view = 0;       // last pointer position: in the strip / from its visible start
        gint64 scroll_t = 0;              // frame time of the last auto-scroll step
    } tab_drag_;
    // Visual offsets of tabs along the strip axis (CSS margin pair per tab); one frame-clock tick drives them all.
    struct TabSlide {
        BrowserTab* tab = nullptr;
        GtkWidget* box = nullptr;           // referenced while the slide exists
        GtkCssProvider* provider = nullptr; // per-widget provider carrying the margins; null while the offset is 0
        double offset = 0;                  // current offset in px
        double from = 0;                    // offset when the easing started
        gint64 t0 = 0;                      // easing start, monotonic microseconds
        int applied = 0;                    // rounded offset currently in the provider
        int base_start = 0, base_end = 0;   // the tab's normal margins along the axis
        bool vertical = false;
        bool driven = false;                // the dragged tab: offset follows the pointer
        bool easing = false;                // offset eases to 0
    };
    std::vector<TabSlide> tab_slides_;
    BrowserTab* tab_on_top_ = nullptr;  // dragged (or just dropped) tab, drawn over its neighbours; compared, never used
    guint tab_slide_tick_ = 0;
    TabSlide* tab_slide_get(BrowserTab* tab, bool vertical);
    void tab_slide_apply(TabSlide& s, double offset);
    void tab_slide_ease(TabSlide& s);           // start easing from the current offset to 0
    void tab_slide_drop(size_t index);          // remove one slide (provider, reference)
    void tab_slide_clear(BrowserTab* tab);      // drop the slide of `tab` (nullptr: all slides and the tick)
    void tab_slide_ensure_tick();
    bool tab_slide_step(gint64 now_us);         // false once nothing is left to animate

    // ==================== PANELS, DOWNLOADS AND FIND BAR WIDGETS ====================
    GtkWidget* privacy_btn_ = nullptr;
    GtkWidget* cmd_toggle_btn_ = nullptr;
    GtkWidget* load_bar_ = nullptr;
    // Beta layout plumbing: content_row_ wraps paned_ so a vertical tab sidebar can sit beside it.
    GtkWidget* content_row_ = nullptr;
    GtkWidget* tab_scroll_ = nullptr;
    GtkWidget* tab_row_ = nullptr;
    GtkWidget* tb_spacer_l_ = nullptr;
    GtkWidget* tb_spacer_r_ = nullptr;

    struct ActiveDownload { uint64_t id = 0; WebKitDownload* handle = nullptr; };
    AccountSession account_;
    std::vector<DownloadItemInfo> downloads_;
    std::vector<ActiveDownload> active_downloads_;
    uint64_t next_download_id_ = 1;

    GtkWidget* paned_ = nullptr;
    GtkWidget* workspace_paned_ = nullptr;
    GtkWidget* notebook_ = nullptr;
    GtkWidget* split_container_ = nullptr;
    GtkWidget* split_bar_ = nullptr;
    GtkWidget* split_title_lbl_ = nullptr;
    GtkWidget* split_web_holder_ = nullptr;

    // Right Privacy & Controls Sidebar
    GtkWidget* privacy_panel_ = nullptr;
    GtkWidget* privacy_body_box_ = nullptr;

    // In-page Find Bar (Ctrl+F)
    GtkWidget* find_bar_ = nullptr;
    GtkWidget* find_entry_ = nullptr;

    // Bottom ':' single-line command prompt + status toast
    GtkWidget* cmd_bar_ = nullptr;
    GtkWidget* cmd_entry_ = nullptr;
    GtkWidget* toast_bar_ = nullptr;
    GtkWidget* toast_lbl_ = nullptr;
    guint toast_source_id_ = 0;
    guint shutdown_timer_id_ = 0;

    // ==================== TAB LIST AND VIEW STATE ====================
    std::vector<std::unique_ptr<BrowserTab>> tabs_;
    std::vector<std::string> closed_tabs_stack_;
    BrowserTab* current_tab_ = nullptr;
    BrowserTab* split_tab_ = nullptr;
    BrowserTab* last_web_tab_ = nullptr;  // most recently focused http(s) tab (extension actions)
    bool ui_ready_ = false;               // false while init_ui restores the session
    bool life_lazy_open_ = false;         // [life] A76: tabs opened now come from a session and start unloaded unless shown
    std::string life_lock_path_, life_lock_last_;  // [life] B92: this window's lock file and what it holds now
    bool vote_in_flight_ = false;         // one anonymous reskin vote request at a time
    bool beta_layout_touched_ = false;    // apply_beta_layout() rearranged the widget tree at least once
    WebKitWebView* fullscreen_view_ = nullptr;
    WebKitWebView* go_step_view_ = nullptr;  // back/forward/reload asked by the browser itself (go:// pages)
    WebKitWebView* go_step_load_ = nullptr;  // view whose go:// history step is about to fail and get its shell
    bool page_is_loading_ = false;
    bool is_html_fullscreen_ = false;
    bool is_auto_media_fullscreen_ = false;
    bool is_window_fullscreen_ = false;
    bool fs_restore_panel_ = false;
    bool fs_restore_split_ = false;
    bool fs_restore_notebook_ = false;

    // ==================== PASSKEYS AND PASSWORD VAULT ====================
    // PEROW Passkeys ("horeyeusPasskey" handler + top-frame shim); see passkeys_gtk.hpp.
    std::unique_ptr<passkeys::GtkPasskeyBridge> passkeys_;
    // Password vault (vault.hpp); vault_ refers to vault_crypto_, so keep this order.
    std::unique_ptr<passkeys::OpenSslCryptoBackend> vault_crypto_;
    std::unique_ptr<Vault> vault_;
    // AI companion; the secret store uses vault_crypto_, so these stay below it.
    std::unique_ptr<passkeys::OsSecretStore> ai_os_secret_;
    std::unique_ptr<ai::SecretStore> ai_secrets_;
    std::unique_ptr<ai::AiService> ai_;
    std::unique_ptr<ai::AiBridge> ai_bridge_;  // shared page-message logic (ai_bridge.hpp)
};

#else

namespace horeyeus {

// ==================== BROWSERAPP STUB FOR MAC AND WINDOWS ====================
class BrowserApp {
public:
    BrowserApp(PrivacyManager& privacy,
               BookmarkManager& bookmarks,
               UserConfig& config);
    ~BrowserApp();

    void init_ui(const std::string& initial_url = "");
    void run();

    struct Impl;
private:
    std::unique_ptr<Impl> impl_;
};

#endif

} // namespace horeyeus
