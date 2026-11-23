#pragma once

#include "bookmarks.hpp"
#include "config.hpp"
#include "extensions_manager.hpp"
#include "privacy_manager.hpp"

#include <memory>
#include <string>
#include <vector>

#if defined(__linux__)
#include "gtk_webkit_abi.hpp"

namespace prowseir {

struct BrowserTab {
    WebKitWebView* web_view = nullptr;
    GtkWidget* tab_box = nullptr;
    GtkWidget* tab_btn = nullptr;
    GtkWidget* tab_label = nullptr;
    GtkWidget* close_btn = nullptr;

    std::string uri;
    std::string title = "New Tab";
    double zoom_level = 1.0;
};

class BrowserApp {
public:
    BrowserApp(PrivacyManager& privacy,
               BookmarkManager& bookmarks,
               UserConfig& config);
    ~BrowserApp();

    void init_ui(const std::string& initial_url = "");
    void run();

    // Navigation & scalable multi-tab management
    BrowserTab* open_tab(const std::string& url, bool switch_to = true);
    void close_tab(BrowserTab* tab);
    void reopen_closed_tab();
    void select_tab(BrowserTab* tab);
    void cycle_tab(int delta);
    void select_tab_index(size_t index);
    BrowserTab* active_tab() const;
    void navigate_active(const std::string& raw_input);
    void load_uri_in_tab(BrowserTab* tab, const std::string& url);
    void adjust_zoom(double delta, bool reset = false);

    // Settings, Extensions & Split-Screen Tabs
    void open_settings(const std::string& tab = "general");
    void toggle_split_screen(const std::string& second_url = "");
    void split_with_tab(BrowserTab* tab);
    void swap_split_tabs();
    void close_split_screen();
    void rebuild_user_scripts();
    void apply_extensions_live_to_all_tabs();
    void apply_extension_live_to_all_tabs(const ProwseirExtension& ext);
    void remove_extension_live_from_all_tabs(const std::string& ext_id);
    void prompt_install_extension(const ProwseirExtension& incoming);
    void sync_theme_to_webviews();
    void sync_popup_setting_to_webviews();
    std::string build_user_agent() const;

    // Theme & appearance (7 high-contrast themes)
    void apply_theme_css();
    void set_theme(const std::string& name);
    void cycle_theme();

    // Find-in-page bar (Ctrl+F)
    void open_find_bar();
    void close_find_bar();
    void find_in_page(const std::string& text, bool next = true, bool prev = false);

    // Bottom ':' command prompt
    void open_command_prompt();
    void close_command_prompt();
    void execute_command(const std::string& raw_cmd);
    void show_status_toast(const std::string& msg, int duration_ms = 7500);

    // Bookmarks
    void toggle_bookmark_current_page();
    void update_bookmark_button();
    void export_bookmarks();

    // Privacy & Theme Sidebar
    void toggle_privacy_panel();
    void open_privacy_panel();
    void close_privacy_panel();
    void update_privacy_badge();

private:
    void build_window();
    void update_tab_styles();
    void update_nav_buttons();
    void update_security_badge();
    void render_privacy_panel();
    std::vector<WebKitWebView*> all_web_views() const;
    std::vector<std::string> all_open_urls() const;

    // GTK / WebKit static signal trampolines
    static gboolean on_window_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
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
    static void on_privacy_btn_clicked(GtkButton* btn, gpointer data);
    static void on_cmd_btn_clicked(GtkButton* btn, gpointer data);
    static GtkWidget* on_create_popup(WebKitWebView* view, WebKitNavigationAction* action, gpointer data);
    static void on_url_activate(GtkEntry* entry, gpointer data);
    static void on_cmd_activate(GtkEntry* entry, gpointer data);
    static gboolean on_cmd_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static void on_find_changed(GtkEntry* entry, gpointer data);
    static gboolean on_find_key_press(GtkWidget* widget, GdkEvent* event, gpointer data);
    static void on_script_message(WebKitUserContentManager* ucm, WebKitJavascriptResult* res, gpointer data);
    static void on_load_changed(WebKitWebView* view, WebKitLoadEvent ev, gpointer data);
    static gboolean on_load_failed(WebKitWebView* view, WebKitLoadEvent ev,
                                   const gchar* failing_uri, GError* error, gpointer data);
    static void on_title_notify(GObject* obj, void* pspec, gpointer data);
    static void on_progress_notify(GObject* obj, void* pspec, gpointer data);
    static gboolean on_decide_policy(WebKitWebView* view, WebKitPolicyDecision* decision,
                                     WebKitPolicyDecisionType type, gpointer data);
    static void on_prowseir_scheme(WebKitURISchemeRequest* request, gpointer data);

    PrivacyManager& privacy_;
    BookmarkManager& bookmarks_;
    UserConfig& config_;
    ExtensionsManager extensions_;

    GtkCssProvider* css_provider_ = nullptr;
    WebKitWebsiteDataManager* wdm_ = nullptr;
    WebKitWebContext* web_ctx_ = nullptr;
    WebKitUserContentManager* ucm_ = nullptr;

    GtkWidget* window_ = nullptr;
    GtkWidget* root_box_ = nullptr;
    GtkWidget* tab_bar_ = nullptr;
    GtkWidget* tab_strip_ = nullptr;
    GtkWidget* new_tab_btn_ = nullptr;

    GtkWidget* home_bar_ = nullptr;
    GtkWidget* back_btn_ = nullptr;
    GtkWidget* forward_btn_ = nullptr;
    GtkWidget* reload_btn_ = nullptr;
    GtkWidget* home_btn_ = nullptr;
    GtkWidget* sec_badge_ = nullptr;
    GtkWidget* url_entry_ = nullptr;
    GtkWidget* bookmark_btn_ = nullptr;
    GtkWidget* bookmarks_open_btn_ = nullptr;
    GtkWidget* split_btn_ = nullptr;
    GtkWidget* settings_btn_ = nullptr;
    GtkWidget* privacy_btn_ = nullptr;
    GtkWidget* cmd_toggle_btn_ = nullptr;
    GtkWidget* load_bar_ = nullptr;

    GtkWidget* paned_ = nullptr;
    GtkWidget* workspace_paned_ = nullptr;
    GtkWidget* notebook_ = nullptr;
    GtkWidget* split_container_ = nullptr;
    GtkWidget* split_title_lbl_ = nullptr;
    GtkWidget* split_web_holder_ = nullptr;

    // Right Privacy Control Sidebar (Themes relocated to Settings)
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

    std::vector<std::unique_ptr<BrowserTab>> tabs_;
    std::vector<std::string> closed_tabs_stack_;
    BrowserTab* current_tab_ = nullptr;
    BrowserTab* split_tab_ = nullptr;
    bool page_is_loading_ = false;
};

#else

namespace prowseir {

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

} // namespace prowseir
