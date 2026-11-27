#include <csignal>
#include "navigation.hpp"
#include "browser_ui.hpp"

#include "builtin_pages.hpp"
#include "js_payloads.hpp"
#include "platform.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <thread>
#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace prowseir {

namespace {

std::string build_theme_css(const UserConfig& cfg) {
    const ThemePalette pal = cfg.palette();
    const double sc = std::clamp(cfg.ui_scale, 0.75, 2.0);
    auto px = [sc](int base) { return std::max(1, static_cast<int>(std::round(base * sc))); };

    const std::string& bg = pal.bg;
    const std::string& bar = pal.bar;
    const std::string& panel = pal.panel;
    const std::string& card = pal.card;
    const std::string& fg = pal.fg;
    const std::string& muted = pal.muted;
    const std::string& border = pal.border;
    const std::string& strong = pal.strong;
    const std::string& accent = pal.accent;
    const std::string& accent_fg = pal.accent_fg;
    const std::string& ok = pal.ok;
    const std::string& info = pal.info;
    const std::string& danger = pal.danger;

    std::ostringstream css;
    css << "* { font-family: 'JetBrains Mono', 'DejaVu Sans Mono', monospace; font-size: " << px(13)
        << "px; border-radius: 0px; box-shadow: none; text-shadow: none; }\n"
        << "window, #prowseir-window { background-color: " << bg << "; color: " << fg << "; }\n"
        << "#prowseir-window.prowseir-fullscreen { background-color: #000000; }\n"
        << "#tab-bar { background-color: " << bg << "; border-bottom: 1px solid " << border << "; padding: " << px(2) << "px " << px(4) << "px 0px " << px(4) << "px; }\n"
        << ".tab-item { background-color: " << bar << "; border: 1px solid " << border << "; border-bottom: none; margin-right: 3px; }\n"
        << ".tab-item.tab-active { background-color: " << bg << "; border: 1px solid " << strong << "; border-top: 3px solid " << accent << "; border-bottom: none; }\n"
        << ".tab-item.tab-split { background-color: " << card << "; border: 1px solid " << ok << "; border-top: 3px solid " << ok << "; border-bottom: none; }\n"
        << "#split-bar { background-color: " << bar << "; border-bottom: 1px solid " << ok << "; border-left: 2px solid " << accent << "; padding: 3px 6px; }\n"
        << "#split-title { color: " << ok << "; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "#split-container { border-left: 2px solid " << accent << "; background-color: " << bg << "; }\n"
        << "#ext-dialog { background-color: " << panel << "; color: " << fg << "; padding: 14px; border: 2px solid " << accent << "; }\n"
        << ".tab-item.tab-iso { border-top: 3px solid " << info << "; }\n"
        << ".tab-item.tab-tor { border-top: 3px solid #A855F7; }\n"
        << ".tab-btn { background-color: transparent; background-image: none; color: " << muted << "; border: none; padding: " << px(5) << "px " << px(8) << "px; min-height: " << px(24) << "px; }\n"
        << ".tab-item.tab-active .tab-btn { color: " << fg << "; font-weight: bold; }\n"
        << ".tab-btn:hover { color: " << fg << "; }\n"
        << ".tab-close { background-color: transparent; background-image: none; color: " << muted << "; border: none; padding: " << px(2) << "px " << px(6) << "px; min-width: " << px(20) << "px; min-height: " << px(20) << "px; }\n"
        << ".tab-close:hover { background-color: " << danger << "; color: #FFFFFF; }\n"
        << "#home-bar { background-color: " << bar << "; border-bottom: 2px solid " << strong << "; padding: " << px(5) << "px " << px(6) << "px; }\n"
        << ".plain-btn { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: " << px(4) << "px " << px(8) << "px; min-height: " << px(26) << "px; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << ".plain-btn:hover { background-color: " << strong << "; color: " << bg << "; border-color: " << strong << "; }\n"
        << ".plain-btn:disabled { color: " << border << "; border-color: " << border << "; }\n"
        << "#downloads-btn { background-color: " << card << "; background-image: none; color: " << accent << "; border: 1px solid " << accent << "; padding: " << px(4) << "px " << px(10) << "px; min-height: " << px(26) << "px; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "#downloads-btn:hover, #downloads-btn.dl-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "#share-btn { background-color: " << bg << "; background-image: none; color: " << info << "; border: 1px solid " << info << "; padding: " << px(4) << "px " << px(9) << "px; min-height: " << px(26) << "px; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "#share-btn:hover { background-color: " << info << "; color: #000000; border-color: " << info << "; }\n"
        << "#menu-btn { background-color: " << card << "; background-image: none; color: " << accent << "; border: 1px solid " << strong << "; padding: " << px(4) << "px " << px(10) << "px; min-height: " << px(26) << "px; font-weight: bold; font-size: " << px(14) << "px; }\n"
        << "#menu-btn:hover { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "popover.menu-popover { background-color: " << panel << "; color: " << fg << "; border: 2px solid " << accent << "; padding: " << px(6) << "px; }\n"
        << ".menu-section-lbl { color: " << accent << "; font-size: " << px(10) << "px; font-weight: bold; padding: " << px(4) << "px " << px(6) << "px " << px(2) << "px " << px(6) << "px; }\n"
        << ".menu-item-btn { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid transparent; padding: " << px(5) << "px " << px(10) << "px; font-size: " << px(12) << "px; }\n"
        << ".menu-item-btn:hover { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << ".menu-item-btn.menu-on { border-color: " << ok << "; color: " << ok << "; }\n"
        << ".menu-item-btn.menu-on:hover { background-color: " << ok << "; color: #000000; }\n"
        << ".bm-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << ".toggle-on { background-color: " << ok << "; color: #000000; border-color: " << ok << "; }\n"
        << ".toggle-tor { background-color: #A855F7; color: #FFFFFF; border-color: #D8B4FE; }\n"
        << ".toggle-warn { background-color: " << danger << "; color: #FFFFFF; border-color: " << danger << "; }\n"
        << "#sec-badge { font-size: " << px(11) << "px; font-weight: bold; padding: " << px(3) << "px " << px(7) << "px; border: 1px solid " << border << "; background-color: " << bg << "; color: " << muted << "; }\n"
        << ".sec-https { color: " << ok << "; border-color: " << ok << "; }\n"
        << ".sec-local { color: " << accent << "; border-color: " << accent << "; }\n"
        << ".sec-http { color: " << danger << "; border-color: " << danger << "; }\n"
        << "#url-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: 2px solid " << border << "; padding: " << px(4) << "px " << px(10) << "px; min-height: " << px(26) << "px; }\n"
        << "#url-entry:focus { border-color: " << accent << "; }\n"
        << "#privacy-btn { color: " << ok << "; border: 1px solid " << ok << "; background-color: " << bg << "; background-image: none; padding: " << px(3) << "px " << px(8) << "px; font-size: " << px(11) << "px; font-weight: bold; }\n"
        << "#privacy-btn:hover, #privacy-btn.panel-active { background-color: " << ok << "; color: #000000; }\n"
        << "#load-bar trough { background-color: " << bg << "; min-height: 3px; border: none; }\n"
        << "#load-bar progress { background-color: " << accent << "; min-height: 3px; }\n"
        << "#privacy-panel { background-color: " << panel << "; border-left: 2px solid " << strong << "; padding: " << px(10) << "px; }\n"
        << "#privacy-header { border-bottom: 2px solid " << accent << "; padding-bottom: 6px; margin-bottom: 6px; }\n"
        << ".panel-title { color: " << accent << "; font-weight: bold; font-size: " << px(13) << "px; }\n"
        << ".panel-summary { color: " << fg << "; background-color: " << card << "; border: 1px solid " << border << "; padding: " << px(8) << "px; font-size: " << px(12) << "px; }\n"
        << ".panel-meta { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << ".theme-pill { background-color: " << card << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: " << px(4) << "px " << px(8) << "px; font-size: " << px(11) << "px; font-weight: bold; }\n"
        << ".theme-pill:hover, .theme-pill.theme-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "#find-bar { background-color: " << bar << "; border-top: 1px solid " << strong << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        << "#find-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: " << px(3) << "px " << px(8) << "px; }\n"
        << "#cmd-bar { background-color: " << bg << "; border-top: 2px solid " << accent << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        << "#cmd-prefix { color: " << accent << "; font-weight: bold; font-size: " << px(15) << "px; padding-right: 4px; }\n"
        << "#cmd-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: none; padding: 2px 4px; font-weight: bold; }\n"
        << "#cmd-hint { color: " << muted << "; font-size: " << px(11) << "px; }\n"
        << "#toast-bar { background-color: " << accent << "; border-top: 1px solid " << strong << "; padding: " << px(4) << "px " << px(10) << "px; }\n"
        << "#toast-lbl { color: " << accent_fg << "; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "scrollbar slider { background-color: " << border << "; min-width: 8px; min-height: 8px; }\n";
    return css.str();
}

std::string trim_ws(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    size_t j = s.size();
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    return s.substr(i, j - i);
}

void clear_container(GtkWidget* container) {
    if (!container) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(container));
    for (GList* it = kids; it != nullptr; it = it->next) {
        gtk_widget_destroy(static_cast<GtkWidget*>(it->data));
    }
    g_list_free(kids);
}

std::string normalize_user_input(const std::string& raw, const UserConfig& cfg) { return normalize_browser_input(raw, cfg); }

void finish_scheme_with_string(WebKitURISchemeRequest* req, const std::string& body, const char* mime) {
    char* copy = static_cast<char*>(g_malloc(body.size() + 1));
    if (!body.empty()) std::memcpy(copy, body.data(), body.size());
    copy[body.size()] = '\0';
    GInputStream* stream = g_memory_input_stream_new_from_data(copy, static_cast<gssize>(body.size()), g_free);
    webkit_uri_scheme_request_finish(req, stream, static_cast<gint64>(body.size()), mime);
    g_object_unref(stream);
}

GtkWidget* make_wrapped_lbl(const std::string& text, const char* css_cls, int max_chars = 44) {
    GtkWidget* l = gtk_label_new(text.c_str());
    if (css_cls && *css_cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), css_cls);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(l), 1);
    gtk_label_set_line_wrap_mode(reinterpret_cast<GtkLabel*>(l), 2);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(l), max_chars);
    return l;
}

std::string origin_of_url(const std::string& raw) {
    size_t pos = raw.find("://");
    if (pos == std::string::npos) return {};
    size_t start = pos + 3;
    size_t end = raw.find_first_of("/?#", start);
    std::string host = (end == std::string::npos) ? raw.substr(start) : raw.substr(start, end - start);
    std::string scheme = raw.substr(0, pos);
    for (char& c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (host.empty()) return {};
    return scheme + "://" + host;
}

std::string path_to_file_uri(const fs::path& p) {
    std::string s = fs::absolute(p).generic_string();
    std::string out = "file://";
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

std::string strip_ctrl_chars(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    }), s.end());
    return s;
}

std::string extract_json_string_field(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string val;
    while (i < json.size()) {
        char ch = json[i++];
        if (ch == '\\' && i < json.size()) {
            char esc = json[i++];
            if (esc == 'n') val.push_back('\n');
            else if (esc == 'r') val.push_back('\r');
            else if (esc == 't') val.push_back('\t');
            else val.push_back(esc);
        } else if (ch == '"') {
            return val;
        } else {
            val.push_back(ch);
        }
    }
    return {};
}

int extract_json_int_field(const std::string& json, const std::string& key, int fallback = 0) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return fallback;
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return fallback;
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    size_t j = i;
    if (j < json.size() && (json[j] == '-' || json[j] == '+')) ++j;
    while (j < json.size() && std::isdigit(static_cast<unsigned char>(json[j]))) ++j;
    if (j == i) return fallback;
    try { return std::stoi(json.substr(i, j - i)); } catch (...) { return fallback; }
}

std::shared_ptr<std::atomic<bool>>& app_alive_flag() {
    static auto* flag = new std::shared_ptr<std::atomic<bool>>(std::make_shared<std::atomic<bool>>(true));
    return *flag;
}

} // namespace

BrowserApp::BrowserApp(PrivacyManager& privacy,
                       BookmarkManager& bookmarks,
                       UserConfig& config)
    : privacy_(privacy), bookmarks_(bookmarks), config_(config) {
    config_.bridge_token = UserConfig::new_bridge_token();
    active_tor_proxy_uri_ = "socks5://127.0.0.1:" + std::to_string(config_.tor_socks_port);
    account_ = load_account_session(UserConfig::data_root_dir());
    app_alive_flag() = std::make_shared<std::atomic<bool>>(true);
}

BrowserApp::~BrowserApp() {
    if (app_alive_flag()) app_alive_flag()->store(false);
    privacy_.shutdown_and_delete_cache();
    if (toast_source_id_) g_source_remove(toast_source_id_);
    if (shutdown_timer_id_) g_source_remove(shutdown_timer_id_);
    for (auto& t : tabs_) release_tab_context(t.get());
    tor_.stop_managed_tor();
    if (css_provider_) { g_object_unref(css_provider_); css_provider_ = nullptr; }
    if (ucm_) { g_object_unref(ucm_); ucm_ = nullptr; }
    if (web_ctx_) { g_object_unref(web_ctx_); web_ctx_ = nullptr; }
    if (wdm_) { g_object_unref(wdm_); wdm_ = nullptr; }
}

void BrowserApp::release_tab_context(BrowserTab* tab) {
    if (!tab) return;
    if (tab->content_manager) { g_object_unref(tab->content_manager); tab->content_manager = nullptr; }
    if (tab->own_ctx) { g_object_unref(tab->own_ctx); tab->own_ctx = nullptr; }
    if (tab->own_wdm) { g_object_unref(tab->own_wdm); tab->own_wdm = nullptr; }
}

void BrowserApp::apply_tor_proxy_to_wdm(WebKitWebsiteDataManager* wdm, bool enable, const std::string& proxy_uri) {
    if (!wdm) return;
    if (enable) {
        const gchar* ignore_hosts[] = {nullptr};
        WebKitNetworkProxySettings* ps = webkit_network_proxy_settings_new(proxy_uri.c_str(), ignore_hosts);
        webkit_website_data_manager_set_network_proxy_settings(wdm, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, ps);
        webkit_network_proxy_settings_free(ps);
    } else {
        webkit_website_data_manager_set_network_proxy_settings(wdm, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    }
}

void BrowserApp::apply_js_policy_for_tab(BrowserTab* tab) {
    if (!tab || !tab->web_view) return;
    WebKitSettings* settings = webkit_web_view_get_settings(tab->web_view);
    if (!settings) return;
    bool is_internal = (tab->uri.rfind("prowseir://", 0) == 0);
    bool allow_js = is_internal || !config_.js_blocker_enabled;
    webkit_settings_set_enable_javascript(settings, 1);
    webkit_settings_set_enable_javascript_markup(settings, allow_js ? 1 : 0);
}

void BrowserApp::apply_theme_css() {
    GdkScreen* screen = gdk_screen_get_default();
    if (css_provider_ && screen) {
        gtk_style_context_remove_provider_for_screen(screen, reinterpret_cast<GtkStyleProvider*>(css_provider_));
        g_object_unref(css_provider_);
        css_provider_ = nullptr;
    }
    css_provider_ = gtk_css_provider_new();
    std::string css = build_theme_css(config_);
    GError* err = nullptr;
    gtk_css_provider_load_from_data(css_provider_, css.c_str(), -1, &err);
    if (err) {
        std::cerr << "[CSS warning] " << (err->message ? err->message : "") << "\n";
        g_error_free(err);
    }
    if (screen) {
        gtk_style_context_add_provider_for_screen(
            screen, reinterpret_cast<GtkStyleProvider*>(css_provider_), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
}

std::string BrowserApp::build_user_agent() const {
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) Horeyeus/2.0.0 (Theme/" +
           config_.theme_name() + ")";
}

void BrowserApp::sync_theme_to_webviews() {
    std::string ua = build_user_agent();
    std::string tname = config_.theme_name();
    std::string acct_js = account_.is_signed_in()
        ? ("{signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) +
           ",karma:" + std::to_string(account_.karma) + "}")
        : "{signedIn:false,username:'',karma:0}";
    std::string js =
        "(function(){try{"
        "window.__PROWSEIR_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__PROWSEIR_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__PROWSEIR_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "window.__PROWSEIR_THEME__=" + ExtensionsManager::js_string_literal(tname) + ";"
        "window.__PROWSEIR_ACCOUNT__=" + acct_js + ";"
        "window.__PROWSEIR_BROWSER__=Object.assign(window.__PROWSEIR_BROWSER__||{},{product:'HOR EYE US',tier:'Unified',version:'2.0.0',theme:window.__PROWSEIR_THEME__});"
        "window.dispatchEvent(new CustomEvent('prowseir-theme-change',{detail:{theme:window.__PROWSEIR_THEME__}}));"
        "}catch(_){}})();";
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        WebKitSettings* st = webkit_web_view_get_settings(t->web_view);
        if (st) webkit_settings_set_user_agent(st, ua.c_str());
        webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::sync_popup_setting_to_webviews() {
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        WebKitSettings* st = webkit_web_view_get_settings(t->web_view);
        if (st) webkit_settings_set_javascript_can_open_windows_automatically(st, config_.allow_popups ? 1 : 0);
    }
}

void BrowserApp::apply_media_settings(WebKitSettings* settings) {
    if (!settings) return;
    webkit_settings_set_enable_dns_prefetching(settings, 0);
    webkit_settings_set_enable_hyperlink_auditing(settings, 0);
    webkit_settings_set_enable_developer_extras(settings, 1);
    webkit_settings_set_enable_fullscreen(settings, 1);
    webkit_settings_set_enable_media(settings, 1);
    webkit_settings_set_enable_mediasource(settings, 1);
    webkit_settings_set_enable_media_capabilities(settings, 1);
    webkit_settings_set_enable_webaudio(settings, 1);
    webkit_settings_set_enable_webgl(settings, 1);
    webkit_settings_set_enable_encrypted_media(settings, 1);
    webkit_settings_set_enable_site_specific_quirks(settings, 1);
    webkit_settings_set_enable_page_cache(settings, 1);
    webkit_settings_set_media_playback_allows_inline(settings, 1);
    webkit_settings_set_media_playback_requires_user_gesture(settings, 0);
    webkit_settings_set_enable_smooth_scrolling(settings, config_.smooth_media_playback ? 1 : 0);
    webkit_settings_set_enable_accelerated_2d_canvas(
        settings, (config_.smooth_media_playback || config_.hardware_acceleration) ? 1 : 0);
    webkit_settings_set_hardware_acceleration_policy(
        settings,
        config_.hardware_acceleration ? WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS
                                      : (config_.smooth_media_playback ? WEBKIT_HARDWARE_ACCELERATION_POLICY_ON_DEMAND
                                                                       : WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER));
}

void BrowserApp::sync_media_settings_to_webviews() {
    std::string js =
        "(function(){try{"
        "window.__PROWSEIR_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__PROWSEIR_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "}catch(_){}})();";
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        apply_media_settings(webkit_web_view_get_settings(t->web_view));
        webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::enter_media_fullscreen(WebKitWebView* view, bool from_auto_media) {
    if (!window_) return;
    if (!is_html_fullscreen_) {
        fs_restore_panel_ = (privacy_panel_ && gtk_widget_is_visible(privacy_panel_));
        fs_restore_split_ = (split_container_ && gtk_widget_is_visible(split_container_));
        fs_restore_notebook_ = (notebook_ && gtk_widget_is_visible(notebook_));
    }
    is_html_fullscreen_ = true;
    is_auto_media_fullscreen_ = from_auto_media;
    fullscreen_view_ = view;

    if (tab_bar_) gtk_widget_hide(tab_bar_);
    if (home_bar_) gtk_widget_hide(home_bar_);
    if (load_bar_) gtk_widget_hide(load_bar_);
    if (find_bar_) gtk_widget_hide(find_bar_);
    if (cmd_bar_) gtk_widget_hide(cmd_bar_);
    if (toast_bar_) gtk_widget_hide(toast_bar_);
    if (privacy_panel_) gtk_widget_hide(privacy_panel_);

    if (fs_restore_split_) {
        if (split_tab_ && split_tab_->web_view == view) {
            if (notebook_) gtk_widget_hide(notebook_);
            if (split_bar_) gtk_widget_hide(split_bar_);
        } else {
            if (split_container_) gtk_widget_hide(split_container_);
        }
    }

    gtk_style_context_add_class(gtk_widget_get_style_context(window_), "prowseir-fullscreen");
    gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(window_));
    if (view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(view));
}

void BrowserApp::leave_media_fullscreen(bool notify_js) {
    if (!is_html_fullscreen_) return;
    WebKitWebView* prev_view = fullscreen_view_;
    is_html_fullscreen_ = false;
    is_auto_media_fullscreen_ = false;
    fullscreen_view_ = nullptr;

    if (window_) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(window_), "prowseir-fullscreen");
    }
    if (!is_window_fullscreen_) {
        if (tab_bar_) gtk_widget_show(tab_bar_);
        if (home_bar_) gtk_widget_show(home_bar_);
        if (window_) gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(window_));
    }
    if (notebook_ && fs_restore_notebook_) gtk_widget_show(notebook_);
    if (fs_restore_split_ && split_tab_) {
        if (split_bar_) gtk_widget_show(split_bar_);
        if (split_container_) gtk_widget_show(split_container_);
    }
    if (fs_restore_panel_ && privacy_panel_) gtk_widget_show(privacy_panel_);
    fs_restore_panel_ = false;
    fs_restore_split_ = false;
    fs_restore_notebook_ = false;

    if (notify_js && prev_view) {
        for (const auto& t : tabs_) {
            if (t->web_view == prev_view) {
                webkit_web_view_evaluate_javascript(
                    prev_view,
                    "try{if(window.__prowseirExitMediaFs)window.__prowseirExitMediaFs();}catch(_){}",
                    -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                break;
            }
        }
    }
    if (current_tab_ && current_tab_->web_view) {
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::toggle_browser_fullscreen() {
    if (!window_) return;
    if (is_html_fullscreen_) {
        leave_media_fullscreen(true);
        return;
    }
    is_window_fullscreen_ = !is_window_fullscreen_;
    if (is_window_fullscreen_) {
        if (tab_bar_) gtk_widget_hide(tab_bar_);
        if (home_bar_) gtk_widget_hide(home_bar_);
        gtk_style_context_add_class(gtk_widget_get_style_context(window_), "prowseir-fullscreen");
        gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(window_));
        show_status_toast("FULLSCREEN ON (Press F11 or Esc to exit)", 2800);
    } else {
        gtk_style_context_remove_class(gtk_widget_get_style_context(window_), "prowseir-fullscreen");
        gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(window_));
        if (tab_bar_) gtk_widget_show(tab_bar_);
        if (home_bar_) gtk_widget_show(home_bar_);
    }
}

void BrowserApp::rebuild_user_scripts() {
    if (!ucm_) return;
    std::vector<WebKitUserContentManager*> managers{ucm_};
    for (auto& tab : tabs_) if(tab->content_manager) managers.push_back(tab->content_manager);
    for (auto* manager : managers) {
    webkit_user_content_manager_remove_all_scripts(manager);

    WebKitUserScript* boot = webkit_user_script_new(
        kBootUserScript, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(manager, boot);
    webkit_user_script_unref(boot);

    std::string acct_js = account_.is_signed_in()
        ? ("{signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) +
           ",karma:" + std::to_string(account_.karma) + "}")
        : "{signedIn:false,username:'',karma:0}";
    std::string theme_boot =
        "(function(){window.__PROWSEIR_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__PROWSEIR_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__PROWSEIR_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "window.__PROWSEIR_THEME__=" + ExtensionsManager::js_string_literal(config_.theme_name()) + ";"
        "window.__PROWSEIR_ACCOUNT__=" + acct_js + ";"
        "window.__PROWSEIR_BROWSER__={product:'HOR EYE US',tier:'Unified',version:'2.0.0',theme:window.__PROWSEIR_THEME__,bridge:true};})();";
    WebKitUserScript* tscript = webkit_user_script_new(
        theme_boot.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(manager, tscript);
    webkit_user_script_unref(tscript);

    std::string ext_bundle = extensions_.build_all_active_script();
    if (!ext_bundle.empty()) {
        WebKitUserScript* escript = webkit_user_script_new(
            ext_bundle.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, escript);
        webkit_user_script_unref(escript);
    }
    }
}

void BrowserApp::apply_extension_live_to_all_tabs(const ProwseirExtension& ext) {
    std::string script = ExtensionsManager::build_live_apply_script(ext);
    for (const auto& t : tabs_) {
        if (!t->web_view || t->uri.rfind("prowseir://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::remove_extension_live_from_all_tabs(const std::string& ext_id) {
    std::string script = ExtensionsManager::build_live_remove_script(ext_id);
    for (const auto& t : tabs_) {
        if (!t->web_view || t->uri.rfind("prowseir://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::open_settings(const std::string& tab) {
    std::string target = "prowseir://settings/";
    if (tab == "extensions") target = "prowseir://extensions/";
    else if (tab == "themes" || tab == "privacy" || tab == "account" || tab == "advanced") {
        target = "prowseir://settings/?tab=" + tab;
    }
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), target);
            return;
        }
    }
    open_tab(target, true);
}

void BrowserApp::open_downloads_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://downloads", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "prowseir://downloads/");
            return;
        }
    }
    open_tab("prowseir://downloads/", true);
}

void BrowserApp::open_history_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://history", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "prowseir://history/");
            return;
        }
    }
    open_tab("prowseir://history/", true);
}

void BrowserApp::open_account_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://account", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "prowseir://account/");
            return;
        }
    }
    open_tab("prowseir://account/", true);
}

void BrowserApp::copy_text_to_clipboard(const std::string& text) {
    if (text.empty()) return;
    GtkClipboard* cb = gtk_clipboard_get(gdk_atom_intern("CLIPBOARD", 0));
    if (cb) gtk_clipboard_set_text(cb, text.c_str(), static_cast<gint>(text.size()));
    GtkClipboard* prim = gtk_clipboard_get(gdk_atom_intern("PRIMARY", 0));
    if (prim) gtk_clipboard_set_text(prim, text.c_str(), static_cast<gint>(text.size()));
}

void BrowserApp::share_current_url() {
    if (!current_tab_ || current_tab_->uri.empty()) {
        show_status_toast("No active link to copy.");
        return;
    }
    copy_text_to_clipboard(current_tab_->uri);
    show_status_toast("SHARE LINK COPIED -> " + current_tab_->uri, 4500);
}

void BrowserApp::toggle_save_current_site() {
    if (!current_tab_ || current_tab_->uri.empty()) return;
    const std::string host = PrivacyManager::extract_site_host(current_tab_->uri);
    if (host.empty()) {
        show_status_toast("Open a website (https://...) to save per-site login/storage data.");
        return;
    }
    if (privacy_.is_site_saved(host)) {
        privacy_.remove_saved_site(host);
        if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
        show_status_toast("REMOVED SAVED SITE DATA FOR: " + host);
        return;
    }
    if (!current_tab_->web_view) {
        privacy_.save_site_data(host, "{}");
        show_status_toast("SAVED SITE DATA FOR: " + host);
        return;
    }
    struct SaveSiteCtx { BrowserApp* app; std::string host; std::shared_ptr<std::atomic<bool>> alive; };
    auto* ctx = new SaveSiteCtx{this, host, app_alive_flag()};
    webkit_web_view_evaluate_javascript(
        current_tab_->web_view,
        "(function(){try{return JSON.stringify(localStorage||{});}catch(_){return '{}';}})()",
        -1, nullptr, nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer data) {
            std::unique_ptr<SaveSiteCtx> c(static_cast<SaveSiteCtx*>(data));
            std::string json = "{}";
            GError* err = nullptr;
            JSCValue* val = webkit_web_view_evaluate_javascript_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            if (val && jsc_value_is_string(val)) {
                gchar* s = jsc_value_to_string(val);
                if (s) { json = s; g_free(s); }
            }
            if (!c->alive || !c->alive->load()) return;
            c->app->privacy_.save_site_data(c->host, json);
            if (c->app->privacy_panel_ && gtk_widget_is_visible(c->app->privacy_panel_)) c->app->render_privacy_panel();
            c->app->show_status_toast("SAVED SITE DATA FOR " + c->host + " (auto-restores next visit; cache still auto-deletes on close)", 7000);
        },
        ctx);
}

void BrowserApp::toggle_mute_current_tab() {
    if (!current_tab_ || !current_tab_->web_view) return;
    current_tab_->muted = !current_tab_->muted;
    webkit_web_view_set_is_muted(current_tab_->web_view, current_tab_->muted ? 1 : 0);
    update_tab_label(current_tab_);
    show_status_toast(current_tab_->muted ? "TAB MUTED (Ctrl+M to unmute)" : "TAB UNMUTED", 3000);
}

void BrowserApp::duplicate_current_tab() {
    if (!current_tab_) return;
    open_tab(current_tab_->uri, true, current_tab_->isolated, current_tab_->tor_enabled);
}

void BrowserApp::toggle_reader_mode() {
    if (!current_tab_ || !current_tab_->web_view) return;
    if (current_tab_->uri.rfind("prowseir://", 0) == 0) {
        show_status_toast("Reader Mode applies to web articles (http/https).", 3500);
        return;
    }
    current_tab_->reader_mode = !current_tab_->reader_mode;
    const ThemePalette pal = config_.palette();
    std::string css =
        "html,body{background:" + pal.bg + " !important;color:" + pal.fg + " !important;}"
        "body{max-width:74ch !important;margin:32px auto !important;padding:0 24px !important;font-family:Georgia,'Times New Roman',serif !important;font-size:19px !important;line-height:1.72 !important;}"
        "nav,aside,footer,header,[role='banner'],[role='navigation'],.sidebar,.ads,[id*='cookie']{display:none !important;}"
        "a{color:" + pal.accent + " !important;} img,video{max-width:100% !important;height:auto !important;}";
    std::string js;
    if (current_tab_->reader_mode) {
        js = "(function(){try{var id='__horeyeus_reader_css';var st=document.getElementById(id)||document.createElement('style');st.id=id;st.textContent=" +
             ExtensionsManager::js_string_literal(css) + ";(document.head||document.documentElement).appendChild(st);}catch(_){}})();";
    } else {
        js = "(function(){try{var st=document.getElementById('__horeyeus_reader_css');if(st)st.remove();}catch(_){}})();";
    }
    webkit_web_view_evaluate_javascript(current_tab_->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    show_status_toast(current_tab_->reader_mode ? "READER MODE ON (click again to restore full layout)" : "READER MODE OFF", 3500);
}

void BrowserApp::print_current_page() {
    if (!current_tab_ || !current_tab_->web_view) return;
    webkit_web_view_evaluate_javascript(current_tab_->web_view, "try{window.print();}catch(_){}", -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

void BrowserApp::update_downloads_button() {
    if (!downloads_btn_) return;
    size_t active_cnt = 0;
    for (const auto& d : downloads_) {
        if (d.status == "downloading") ++active_cnt;
    }
    GtkStyleContext* sc = gtk_widget_get_style_context(downloads_btn_);
    if (active_cnt > 0) {
        gtk_button_set_label(reinterpret_cast<GtkButton*>(downloads_btn_), ("\xE2\x86\x93 " + std::to_string(active_cnt)).c_str());
        gtk_style_context_add_class(sc, "dl-active");
    } else if (!downloads_.empty()) {
        gtk_button_set_label(reinterpret_cast<GtkButton*>(downloads_btn_), ("\xE2\x86\x93 " + std::to_string(downloads_.size())).c_str());
        gtk_style_context_remove_class(sc, "dl-active");
    } else {
        gtk_button_set_label(reinterpret_cast<GtkButton*>(downloads_btn_), "\xE2\x86\x93");
        gtk_style_context_remove_class(sc, "dl-active");
    }
}

void BrowserApp::sync_account_to_project_origins(WebKitWebView* view) {
    if (!account_.is_signed_in()) return;
    const std::string allowed_origin = origin_of_url(account_.api_origin.empty() ? "https://prowseir.prowseir.workers.dev" : account_.api_origin);
    std::string script =
        "(function(){try{"
        "localStorage.setItem('prowseir_comm_token'," + ExtensionsManager::js_string_literal(account_.token) + ");"
        "window.__PROWSEIR_ACCOUNT__={signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) + ",karma:" + std::to_string(account_.karma) + "};"
        "window.dispatchEvent(new CustomEvent('prowseir-account-change',{detail:window.__PROWSEIR_ACCOUNT__}));"
        "}catch(_){}})();";
    auto apply_one = [&](WebKitWebView* wv) {
        if (!wv) return;
        const char* u = webkit_web_view_get_uri(wv);
        if (!u) return;
        std::string org = origin_of_url(u);
        if (org == allowed_origin || std::string(u).rfind("prowseir://", 0) == 0) {
            webkit_web_view_evaluate_javascript(wv, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
    };
    if (view) apply_one(view);
    else for (const auto& t : tabs_) apply_one(t->web_view);
}

void BrowserApp::check_for_updates_now() {
    fs::path launcher = platform::executable_dir() /
#if defined(_WIN32)
        "prowseir-launcher.exe";
#else
        "prowseir-launcher";
#endif
    std::error_code ec;
    if (!fs::exists(launcher, ec)) {
        show_status_toast("Check for updates on https://prowseir.prowseir.workers.dev (launcher binary not colocated).", 6000);
        return;
    }
    show_status_toast("Checking for HOR EYE US updates...", 3000);
#if !defined(_WIN32)
    auto alive = app_alive_flag();
    std::string lpath = launcher.string();
    std::string murl = config_.update_manifest_url;
    std::thread([this, alive, lpath, murl]() {
        std::string out_msg = "HOR EYE US is up to date.";
        int pipefd[2]{-1, -1};
        if (::pipe(pipefd) == 0) {
            pid_t pid = ::fork();
            if (pid == 0) {
                ::close(pipefd[0]);
                ::dup2(pipefd[1], STDOUT_FILENO);
                ::dup2(pipefd[1], STDERR_FILENO);
                ::close(pipefd[1]);
                char* argv[] = {
                    const_cast<char*>(lpath.c_str()),
                    const_cast<char*>("--check-only"),
                    const_cast<char*>("--manifest-url"),
                    const_cast<char*>(murl.c_str()),
                    nullptr
                };
                ::execv(lpath.c_str(), argv);
                ::_exit(127);
            } else if (pid > 0) {
                ::close(pipefd[1]);
                std::string captured;
                char buf[512];
                ssize_t n = 0;
                while ((n = ::read(pipefd[0], buf, sizeof(buf))) > 0) {
                    captured.append(buf, static_cast<size_t>(n));
                    if (captured.size() > 1024) break;
                }
                ::close(pipefd[0]);
                int st = 0;
                ::waitpid(pid, &st, 0);
                captured = trim_ws(strip_ctrl_chars(captured));
                if (!captured.empty()) out_msg = captured;
            } else {
                ::close(pipefd[0]);
                ::close(pipefd[1]);
            }
        }
        struct UiMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; std::string msg; };
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<UiMsg> m(static_cast<UiMsg*>(d));
            if (m->alive && m->alive->load()) m->app->show_status_toast(m->msg, 7500);
            return 0;
        }, new UiMsg{this, alive, out_msg});
    }).detach();
#endif
}

void BrowserApp::open_three_dots_menu() {
    if (!menu_popover_ || !menu_box_) return;
    rebuild_three_dots_menu();
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(menu_popover_));
}

void BrowserApp::rebuild_three_dots_menu() {
    if (!menu_box_) return;
    clear_container(menu_box_);

    auto add_sec = [&](const char* title) {
        GtkWidget* l = gtk_label_new(title);
        gtk_style_context_add_class(gtk_widget_get_style_context(l), "menu-section-lbl");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(menu_box_), l, 0, 1, 0);
    };
    auto add_sep = [&]() {
        GtkWidget* s = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
        gtk_widget_set_margin_top(s, 3);
        gtk_widget_set_margin_bottom(s, 3);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(menu_box_), s, 0, 1, 0);
    };
    auto add_item = [&](const std::string& lbl, bool active, std::function<void()> fn) {
        GtkWidget* b = gtk_button_new_with_label(lbl.c_str());
        GtkStyleContext* sc = gtk_widget_get_style_context(b);
        gtk_style_context_add_class(sc, "menu-item-btn");
        if (active) gtk_style_context_add_class(sc, "menu-on");
        struct MenuAct { BrowserApp* app; std::function<void()> fn; };
        auto* act = new MenuAct{this, std::move(fn)};
        g_signal_connect_data(
            b, "clicked",
            reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                auto* a = static_cast<MenuAct*>(d);
                if (a->app && a->app->menu_popover_) {
                    gtk_popover_popdown(reinterpret_cast<GtkPopover*>(a->app->menu_popover_));
                }
                if (a->fn) a->fn();
            }),
            act, +[](gpointer d, void*) { delete static_cast<MenuAct*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(menu_box_), b, 0, 1, 1);
    };

    add_sec("TABS & WORKSPACE");
    add_item("New Tab (Ctrl+T)", false, [this]() { open_tab("prowseir://home/", true); });
    add_item("New Isolated Tab [ISO]", false, [this]() { open_tab("prowseir://home/", true, true, false); });
    add_item("New Tor Tab [TOR]", false, [this]() { open_tab("prowseir://home/", true, true, true); });
    add_item("Duplicate Current Tab", false, [this]() { duplicate_current_tab(); });
    add_item(split_tab_ ? "Close Split-Screen (Ctrl+\\)" : "Split-Screen Two Tabs (Ctrl+\\)",
             split_tab_ != nullptr, [this]() { toggle_split_screen(); });

    add_sep();
    add_sec("LIBRARY, DOWNLOADS & ACCOUNT");
    add_item("Downloads Manager (Ctrl+J)", false, [this]() { open_downloads_page(); });
    add_item("History (Ctrl+H)", false, [this]() { open_history_page(); });
    add_item("Bookmarks & Library", false, [this]() { open_tab("prowseir://bookmarks/", true); });
    add_item("Detective Notes & Mindmap", false, [this]() { open_tab("prowseir://notes/", true); });
    add_item(account_.is_signed_in() ? ("Account (@" + account_.username + ")") : "Project Account (Sign In)",
             account_.is_signed_in(), [this]() { open_account_page(); });

    add_sep();
    add_sec("PAGE & SITE CONTROLS");
    const std::string cur_host = current_tab_ ? PrivacyManager::extract_site_host(current_tab_->uri) : "";
    bool site_saved = !cur_host.empty() && privacy_.is_site_saved(cur_host);
    add_item(cur_host.empty() ? "Save Site Data (open a site)"
                              : (site_saved ? ("Forget Saved Data (" + cur_host + ")") : ("Save Data for " + cur_host)),
             site_saved, [this]() { toggle_save_current_site(); });
    bool is_muted = (current_tab_ && current_tab_->muted);
    add_item(is_muted ? "Unmute Tab (Ctrl+M)" : "Mute Tab (Ctrl+M)", is_muted, [this]() { toggle_mute_current_tab(); });
    bool is_reader = (current_tab_ && current_tab_->reader_mode);
    add_item(is_reader ? "Exit Reader Mode" : "Reader Mode", is_reader, [this]() { toggle_reader_mode(); });
    add_item("Print / Save PDF (Ctrl+P)", false, [this]() { print_current_page(); });
    add_item("Find in Page (Ctrl+F)", false, [this]() { open_find_bar(); });

    add_sep();
    add_sec("OPT-IN PRIVACY & SCALING");
    add_item(std::string("Tab Isolation New Tabs: ") + (config_.isolate_tabs ? "ON" : "OFF"),
             config_.isolate_tabs, [this]() { toggle_tab_isolation_mode(); });
    add_item(std::string("Whole-Browser Tor: ") + (config_.tor_whole_browser ? "ON" : "OFF"),
             config_.tor_whole_browser, [this]() { toggle_tor_whole_browser(); });
    add_item(std::string("JS Blocker: ") + (config_.js_blocker_enabled ? "BLOCKING" : "OFF"),
             config_.js_blocker_enabled, [this]() { toggle_js_blocker(); });
    int scale_pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    add_item("Cycle UI Scale (" + std::to_string(scale_pct) + "%)", scale_pct != 100, [this]() {
        on_scale_btn_clicked(nullptr, this);
    });
    add_item("Zoom In (Ctrl++)", false, [this]() { adjust_zoom(0.1, false); });
    add_item("Zoom Out / Reset (Ctrl+- / Ctrl+0)", false, [this]() { adjust_zoom(-0.1, false); });

    add_sep();
    add_sec("CUSTOMIZATION & UPDATES");
    add_item("Themes & Custom Studio", false, [this]() { open_settings("themes"); });
    add_item("Extensions Manager (.pext)", false, [this]() { open_settings("extensions"); });
    add_item("Check for Updates", false, [this]() { check_for_updates_now(); });
    add_item("All Settings (Ctrl+,)", false, [this]() { open_settings("general"); });
    add_item("DevTools Inspector (F12)", false, [this]() { execute_command("devtools"); });

    gtk_widget_show_all(menu_box_);
}

void BrowserApp::prompt_install_extension(const ProwseirExtension& incoming) {
    GtkWidget* dlg = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(dlg, "ext-dialog");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "INSTALL PROWSEIR EXTENSION");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(dlg), 520, 260);
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window_));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_position(reinterpret_cast<GtkWindow*>(dlg), 4);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_add(reinterpret_cast<GtkContainer*>(dlg), box);

    std::string hdr = "INSTALL EXTENSION: " + (incoming.name.empty() ? incoming.id : incoming.name) +
                      " (v" + (incoming.version.empty() ? "1.0.0" : incoming.version) + ")";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(hdr, "panel-title", 58), 0, 1, 0);

    std::string desc = incoming.description.empty()
        ? "Use this extension GLOBALLY across all websites, or only on specific website(s)?\n(Auto-imported into Prowseir next session.)"
        : incoming.description + "\n\nUse GLOBALLY across all websites, or only on specific website(s)? (Auto-imported next session.)";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(desc, "panel-summary", 60), 0, 1, 0);

    GtkWidget* site_entry = gtk_entry_new();
    gtk_widget_set_name(site_entry, "url-entry");
    std::string default_site = incoming.site_pattern;
    if (default_site.empty() || default_site == "*") {
        default_site = (current_tab_ && current_tab_->uri.rfind("http", 0) == 0)
            ? ExtensionsManager::extract_host(current_tab_->uri) : "example.com";
    }
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(site_entry), default_site.c_str());
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), site_entry, 0, 1, 0);

    GtkWidget* btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* global_btn = gtk_button_new_with_label("YES — USE GLOBALLY (ALL SITES)");
    gtk_style_context_add_class(gtk_widget_get_style_context(global_btn), "plain-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(global_btn), "bm-active");
    GtkWidget* site_btn = gtk_button_new_with_label("NO — SPECIFIC SITE ONLY");
    gtk_style_context_add_class(gtk_widget_get_style_context(site_btn), "plain-btn");
    GtkWidget* cancel_btn = gtk_button_new_with_label("CANCEL");
    gtk_style_context_add_class(gtk_widget_get_style_context(cancel_btn), "plain-btn");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), global_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), site_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), cancel_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(box), btn_row, 0, 1, 4);

    struct PromptState { BrowserApp* app; ProwseirExtension ext; GtkWidget* dlg; GtkWidget* site_entry; };
    auto* st = new PromptState{this, incoming, dlg, site_entry};

    prowseir_signal_connect(global_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        ProwseirExtension e = ps->ext;
        e.global = true; e.enabled = true; e.site_pattern = "*";
        ProwseirExtension saved = ps->app->extensions_.install_or_update(e);
        if(saved.id.empty()){ps->app->show_status_toast("Extension save failed");return;}
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0)
                ps->app->load_uri_in_tab(t.get(), "prowseir://extensions/");
        }
        ps->app->show_status_toast("INSTALLED LIVE: " + saved.name + " [GLOBAL — auto-imports next session]", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);

    prowseir_signal_connect(site_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        ProwseirExtension e = ps->ext;
        e.global = false; e.enabled = true;
        const gchar* txt = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(ps->site_entry));
        e.site_pattern = (txt && *txt) ? trim_ws(txt) : "example.com";
        ProwseirExtension saved = ps->app->extensions_.install_or_update(e);
        if(saved.id.empty()){ps->app->show_status_toast("Extension save failed");return;}
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0)
                ps->app->load_uri_in_tab(t.get(), "prowseir://extensions/");
        }
        ps->app->show_status_toast("INSTALLED LIVE: " + saved.name + " [SITE: " + saved.site_pattern + "]", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);

    prowseir_signal_connect(cancel_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        gtk_widget_destroy(static_cast<PromptState*>(d)->dlg);
    }), st);

    g_signal_connect_data(dlg, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
                          st, +[](gpointer d, void*) { delete static_cast<PromptState*>(d); }, 0);
    gtk_widget_show_all(dlg);
}

void BrowserApp::toggle_split_screen(const std::string& second_url) {
    if (split_tab_) { close_split_screen(); return; }
    BrowserTab* candidate = nullptr;
    if (!second_url.empty()) candidate = open_tab(second_url, false);
    else {
        for (const auto& t : tabs_) if (t.get() != current_tab_) { candidate = t.get(); break; }
        if (!candidate) candidate = open_tab("prowseir://home/", false);
    }
    split_with_tab(candidate);
}

void BrowserApp::split_with_tab(BrowserTab* tab) {
    if (!tab || !tab->web_view || tab == current_tab_) return;
    if (split_tab_ == tab) return;
    if (split_tab_) close_split_screen();
    GtkWidget* wv = reinterpret_cast<GtkWidget*>(tab->web_view);
    g_object_ref(wv);
    gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_), wv);
    if (page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_web_holder_), wv, 1, 1, 0);
    g_object_unref(wv);
    gtk_widget_show(wv);

    split_tab_ = tab;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(split_title_lbl_),
                       ("SPLIT: " + (tab->title.empty() ? tab->uri : tab->title)).c_str());
    gtk_widget_show_all(split_container_);
    gint w = gtk_widget_get_allocated_width(workspace_paned_);
    if (w > 400) gtk_paned_set_position(reinterpret_cast<GtkPaned*>(workspace_paned_), w / 2);
    if (split_btn_) gtk_style_context_add_class(gtk_widget_get_style_context(split_btn_), "bm-active");
    update_tab_styles();
    show_status_toast("SPLIT-SCREEN ON (click SPLIT or [UNSPLIT] to restore single pane)");
}

void BrowserApp::swap_split_tabs() {
    if (!split_tab_ || !current_tab_ || split_tab_ == current_tab_) return;
    BrowserTab* old_left = current_tab_;
    BrowserTab* old_right = split_tab_;
    close_split_screen();
    select_tab(old_right);
    split_with_tab(old_left);
}

void BrowserApp::close_split_screen() {
    if (!split_tab_) return;
    BrowserTab* tab = split_tab_;
    split_tab_ = nullptr;
    if (tab->web_view) {
        GtkWidget* wv = reinterpret_cast<GtkWidget*>(tab->web_view);
        if (gtk_widget_get_parent(wv) == split_web_holder_) {
            g_object_ref(wv);
            gtk_container_remove(reinterpret_cast<GtkContainer*>(split_web_holder_), wv);
            gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(notebook_), wv, nullptr);
            g_object_unref(wv);
            gtk_widget_show(wv);
        }
    }
    gtk_widget_hide(split_container_);
    if (split_btn_) gtk_style_context_remove_class(gtk_widget_get_style_context(split_btn_), "bm-active");
    update_tab_styles();
}

void BrowserApp::set_theme(const std::string& name) {
    config_.set_theme_by_name(name);
    config_.save();
    apply_theme_css();
    rebuild_user_scripts();
    sync_theme_to_webviews();
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://home", 0) == 0 ||
            t->uri.rfind("prowseir://bookmarks", 0) == 0 ||
            t->uri.rfind("prowseir://downloads", 0) == 0 ||
            t->uri.rfind("prowseir://history", 0) == 0 ||
            t->uri.rfind("prowseir://account", 0) == 0 ||
            t->uri.rfind("prowseir://settings", 0) == 0 ||
            t->uri.rfind("prowseir://extensions", 0) == 0) {
            load_uri_in_tab(t.get(), t->uri);
        }
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast("THEME SWITCHED -> " + config_.theme_name());
}

void BrowserApp::cycle_theme() {
    config_.cycle_theme();
    set_theme(config_.theme_name());
}

void BrowserApp::set_window_scale(double scale, bool persist) {
    if(!std::isfinite(scale))return;
    config_.set_ui_scale(scale);
    if (persist) config_.save();
    apply_theme_css();
    for (auto& t : tabs_) {
        if (t->web_view) {
            webkit_web_view_set_zoom_level(t->web_view, std::clamp(t->zoom_level * config_.ui_scale, 0.5, 3.0));
        }
    }
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("prowseir://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "prowseir://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    int pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    show_status_toast("WINDOW SCALE -> " + std::to_string(pct) + "%", 3500);
}

void BrowserApp::adjust_window_scale(double delta, bool reset) {
    set_window_scale(reset ? 1.0 : (config_.ui_scale + delta), true);
}

void BrowserApp::toggle_tab_isolation_mode() {
    config_.isolate_tabs = !config_.isolate_tabs;
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("prowseir://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "prowseir://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(config_.isolate_tabs
        ? "TAB ISOLATION ON: every new tab uses its own ephemeral isolated container (cookies/storage never shared). Click ISO again to turn OFF."
        : "TAB ISOLATION OFF: new tabs use the standard shared session (existing [ISO] tabs stay isolated until toggled/closed).");
}

void BrowserApp::toggle_active_tab_isolation() {
    if (!current_tab_) return;
    bool next_iso = !current_tab_->isolated;
    rebuild_tab_webview(current_tab_, next_iso, current_tab_->tor_enabled);
    update_tab_styles();
    update_tab_label(current_tab_);
    update_privacy_control_buttons();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(next_iso
        ? "ACTIVE TAB ISOLATED [ISO]: dedicated ephemeral container created (zero cookie/storage sharing)."
        : "ACTIVE TAB UN-ISOLATED: returned to standard browser session.");
}

void BrowserApp::toggle_tor_whole_browser() {
    config_.tor_whole_browser = !config_.tor_whole_browser;
    if (config_.tor_whole_browser) {
        active_tor_proxy_uri_="socks5://127.0.0.1:"+std::to_string(config_.tor_socks_port);
        apply_tor_proxy_to_wdm(wdm_,true,active_tor_proxy_uri_);
        for(auto& t:tabs_) {
            webkit_web_view_stop_loading(t->web_view);
            if(t->own_wdm)apply_tor_proxy_to_wdm(t->own_wdm,true,active_tor_proxy_uri_);
        }
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (!st.running) {
            active_tor_proxy_uri_ = "socks5://127.0.0.1:" + std::to_string(config_.tor_socks_port);
            apply_tor_proxy_to_wdm(wdm_, true, active_tor_proxy_uri_);
            for(auto& t:tabs_) {
                if(t->own_wdm) apply_tor_proxy_to_wdm(t->own_wdm,true,active_tor_proxy_uri_);
                webkit_web_view_stop_loading(t->web_view);
                t->pending_tor_url=t->uri;
                load_uri_in_tab(t.get(),"prowseir://tor-blocked/");
            }
            update_tab_styles();
            update_privacy_control_buttons();
            show_status_toast(st.message, 9000);
            return;
        }
        active_tor_proxy_uri_ = st.proxy_uri;
        apply_tor_proxy_to_wdm(wdm_, true, active_tor_proxy_uri_);
        for (auto& t : tabs_) {
            rebuild_tab_webview(t.get(),true,t->tor_enabled);
            update_tab_label(t.get());
        }
        show_status_toast("WHOLE-BROWSER TOR MODE ON — " + st.message + " (click TOR again to turn OFF)", 9000);
    } else {
        apply_tor_proxy_to_wdm(wdm_, false, active_tor_proxy_uri_);
        for (auto& t : tabs_) {
            if(!t->pending_tor_url.empty()){t->uri=t->pending_tor_url;t->pending_tor_url.clear();}
            rebuild_tab_webview(t.get(),t->isolated,t->tor_enabled);
            update_tab_label(t.get());
        }
        show_status_toast("WHOLE-BROWSER TOR MODE OFF — direct connections restored.");
    }
    update_tab_styles();
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("prowseir://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "prowseir://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
}

void BrowserApp::toggle_active_tab_tor() {
    if (!current_tab_) return;
    bool next_tor = !current_tab_->tor_enabled;
    std::string note;
    if (next_tor) {
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (!st.running) {
            current_tab_->pending_tor_url=current_tab_->uri;
            current_tab_->uri="prowseir://tor-blocked/";
            rebuild_tab_webview(current_tab_,true,true);
            show_status_toast(st.message, 9000); return;
        }
        active_tor_proxy_uri_ = st.proxy_uri;
        note = st.message;
    }
    // A Tor tab always uses its own isolated ephemeral container so Tor cookies never mix with clearnet!
    rebuild_tab_webview(current_tab_, next_tor ? true : current_tab_->isolated, next_tor);
    update_tab_styles();
    update_tab_label(current_tab_);
    update_privacy_control_buttons();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(next_tor
        ? ("ACTIVE TAB IN TOR MODE [TOR]: " + note)
        : "ACTIVE TAB TOR OFF: tab returned to direct connection.");
}

void BrowserApp::toggle_js_blocker() {
    config_.js_blocker_enabled = !config_.js_blocker_enabled;
    for (auto& t : tabs_) {
        apply_js_policy_for_tab(t.get());
        if (t.get() == current_tab_ && t->web_view && t->uri.rfind("prowseir://", 0) != 0) {
            webkit_web_view_reload(t->web_view);
        }
    }
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("prowseir://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "prowseir://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(config_.js_blocker_enabled
        ? "JS BLOCKER ON: external site JavaScript disabled (click JS:BLK again to turn OFF)."
        : "JS BLOCKER OFF: JavaScript enabled normally.");
}

void BrowserApp::update_privacy_control_buttons() {
    if (iso_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(iso_btn_);
        bool on = config_.isolate_tabs || (current_tab_ && current_tab_->isolated);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(iso_btn_),
                             config_.isolate_tabs ? "ISO:ON" : (on ? "ISO:TAB" : "ISO:OFF"));
        if (on) gtk_style_context_add_class(sc, "toggle-on");
        else gtk_style_context_remove_class(sc, "toggle-on");
    }
    if (tor_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(tor_btn_);
        bool tab_tor = (current_tab_ && current_tab_->tor_enabled);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(tor_btn_),
                             config_.tor_whole_browser ? "TOR:ALL" : (tab_tor ? "TOR:TAB" : "TOR:OFF"));
        if (config_.tor_whole_browser || tab_tor) gtk_style_context_add_class(sc, "toggle-tor");
        else gtk_style_context_remove_class(sc, "toggle-tor");
    }
    if (js_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(js_btn_);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(js_btn_),
                             config_.js_blocker_enabled ? "JS:BLK" : "JS:ON");
        if (config_.js_blocker_enabled) gtk_style_context_add_class(sc, "toggle-warn");
        else gtk_style_context_remove_class(sc, "toggle-warn");
    }
    if (scale_btn_) {
        int pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
        gtk_button_set_label(reinterpret_cast<GtkButton*>(scale_btn_), (std::to_string(pct) + "%").c_str());
    }
}

void BrowserApp::init_ui(const std::string& initial_url) {
    wdm_ = webkit_website_data_manager_new(
        "base-data-directory", privacy_.data_dir().c_str(),
        "base-cache-directory", privacy_.cache_dir().c_str(),
        nullptr);
    apply_tor_proxy_to_wdm(wdm_, false, active_tor_proxy_uri_);
    web_ctx_ = webkit_web_context_new_with_website_data_manager(wdm_);
    webkit_web_context_set_cache_model(web_ctx_, WEBKIT_CACHE_MODEL_WEB_BROWSER);
    webkit_web_context_register_uri_scheme(web_ctx_, "prowseir", on_prowseir_scheme, this, nullptr);
    prowseir_signal_connect(web_ctx_, "download-started", reinterpret_cast<GCallback>(on_download_started), this);
    privacy_.attach_webkit(web_ctx_, wdm_);

    extensions_.init(config_.extensions_dir());

    ucm_ = webkit_user_content_manager_new();
    rebuild_user_scripts();
    webkit_user_content_manager_register_script_message_handler(ucm_, "prowseir");
    prowseir_signal_connect(ucm_, "script-message-received::prowseir",
                            reinterpret_cast<GCallback>(on_script_message), this);

    apply_theme_css();
    build_window();

    if (!initial_url.empty()) {
        open_tab(initial_url, true);
    } else if (!privacy_.restored_tabs().empty()) {
        bool first = true;
        for (const auto& u : privacy_.restored_tabs()) {
            open_tab(u, first);
            first = false;
        }
        show_status_toast("RESTORED SESSION (" + std::to_string(privacy_.restored_tabs().size()) +
                          " tabs) — " + std::to_string(extensions_.all().size()) + " extension(s) auto-imported.");
    } else {
        open_tab(config_.homepage.empty() ? "prowseir://home/" : config_.homepage, true);
    }
    update_privacy_badge();
    update_privacy_control_buttons();
}

void BrowserApp::build_window() {
    window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(window_, "prowseir-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_), "HOR EYE US");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(window_), 1360, 860);
    gtk_window_set_icon_name(reinterpret_cast<GtkWindow*>(window_), "prowseir-base");

    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/horeyeus-mark.svg",
             fs::path("assets/horeyeus-mark.svg"),
             exe / "assets/prowseir.png",
             fs::path("assets/prowseir.png"),
             fs::path("assets/prowseir.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            GError* e = nullptr;
            if (gtk_window_set_icon_from_file(reinterpret_cast<GtkWindow*>(window_), p.c_str(), &e)) break;
            if (e) g_error_free(e);
        }
    }
    prowseir_signal_connect(window_, "destroy", reinterpret_cast<GCallback>(on_window_destroy), this);
    prowseir_signal_connect(window_, "key-press-event", reinterpret_cast<GCallback>(on_window_key_press), this);

    root_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(window_), root_box_);

    // ==================== 1. SCALABLE TAB BAR ====================
    tab_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_name(tab_bar_, "tab-bar");

    GtkWidget* tab_scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(tab_scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    GtkWidget* tab_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    tab_strip_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab_strip_, 0, 0, 0);

    new_tab_btn_ = gtk_button_new_with_label("+");
    gtk_style_context_add_class(gtk_widget_get_style_context(new_tab_btn_), "plain-btn");
    gtk_widget_set_tooltip_text(new_tab_btn_, "New Tab (Ctrl+T)");
    prowseir_signal_connect(new_tab_btn_, "clicked", reinterpret_cast<GCallback>(on_new_tab_clicked), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), new_tab_btn_, 0, 0, 2);

    gtk_container_add(reinterpret_cast<GtkContainer*>(tab_scroll), tab_row);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_bar_), tab_scroll, 1, 1, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), tab_bar_, 0, 1, 0);

    // ==================== 2. CLEAN SACRED-GEOMETRY TOP BAR + THREE-DOTS MENU ====================
    home_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_name(home_bar_, "home-bar");

    auto make_plain = [](const char* lbl, const char* tip, GCallback cb, gpointer self) {
        GtkWidget* b = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        gtk_widget_set_tooltip_text(b, tip);
        prowseir_signal_connect(b, "clicked", cb, self);
        return b;
    };

    back_btn_ = make_plain("\xE2\x86\x90", "Back (Alt+Left)", reinterpret_cast<GCallback>(on_back_clicked), this);
    forward_btn_ = make_plain("\xE2\x86\x92", "Forward (Alt+Right)", reinterpret_cast<GCallback>(on_forward_clicked), this);
    reload_btn_ = make_plain("\xE2\x86\xBB", "Reload / Stop (Ctrl+R)", reinterpret_cast<GCallback>(on_reload_clicked), this);
    home_btn_ = make_plain("\xE2\x8C\x82", "Home (HOR EYE US Sanctuary)", reinterpret_cast<GCallback>(on_home_clicked), this);

    sec_badge_ = gtk_label_new("LOCAL");
    gtk_widget_set_name(sec_badge_, "sec-badge");

    url_entry_ = gtk_entry_new();
    gtk_widget_set_name(url_entry_, "url-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(url_entry_),
                                   "Search the web or enter an address (?w / ?s / ?b)...");
    prowseir_signal_connect(url_entry_, "activate", reinterpret_cast<GCallback>(on_url_activate), this);

    bookmark_btn_ = make_plain("\xE2\x98\x86", "Bookmark this page (Ctrl+D)",
                               reinterpret_cast<GCallback>(on_bookmark_clicked), this);

    downloads_btn_ = gtk_button_new_with_label("\xE2\x86\x93");
    gtk_widget_set_name(downloads_btn_, "downloads-btn");
    gtk_widget_set_tooltip_text(downloads_btn_, "Downloads Manager (Ctrl+J)");
    prowseir_signal_connect(downloads_btn_, "clicked", reinterpret_cast<GCallback>(on_downloads_btn_clicked), this);

    share_btn_ = gtk_button_new_with_label("\xE2\x86\x97");
    gtk_widget_set_name(share_btn_, "share-btn");
    gtk_widget_set_tooltip_text(share_btn_, "Share / Copy Link");
    prowseir_signal_connect(share_btn_, "clicked", reinterpret_cast<GCallback>(on_share_btn_clicked), this);

    privacy_btn_ = gtk_button_new_with_label("\xE2\x98\xA5 T:0 C:0");
    gtk_widget_set_name(privacy_btn_, "privacy-btn");
    gtk_widget_set_tooltip_text(privacy_btn_, "Privacy Shield, Per-Site Saved Data & Opt-In Controls");
    prowseir_signal_connect(privacy_btn_, "clicked", reinterpret_cast<GCallback>(on_privacy_btn_clicked), this);

    cmd_toggle_btn_ = make_plain(":", "Open Command Prompt (Optional Setting)",
                                 reinterpret_cast<GCallback>(on_cmd_btn_clicked), this);

    settings_btn_ = make_plain("\xE2\x9A\x99", "Settings, Site Data, Themes, Account & Extensions (Ctrl+,)",
                               reinterpret_cast<GCallback>(on_settings_btn_clicked), this);

    menu_btn_ = gtk_button_new_with_label("\xE2\x8B\xAE");
    gtk_widget_set_name(menu_btn_, "menu-btn");
    gtk_widget_set_tooltip_text(menu_btn_, "More Options (Tabs, Downloads, History, Account, Mute, Reader, Print, Privacy)");
    prowseir_signal_connect(menu_btn_, "clicked", reinterpret_cast<GCallback>(on_menu_btn_clicked), this);

    menu_popover_ = gtk_popover_new(menu_btn_);
    gtk_style_context_add_class(gtk_widget_get_style_context(menu_popover_), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(menu_popover_), GTK_POS_BOTTOM);
    menu_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(menu_box_, 6);
    gtk_widget_set_margin_end(menu_box_, 6);
    gtk_widget_set_margin_top(menu_box_, 6);
    gtk_widget_set_margin_bottom(menu_box_, 6);
    gtk_container_add(reinterpret_cast<GtkContainer*>(menu_popover_), menu_box_);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), back_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), forward_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), reload_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), home_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), sec_badge_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), url_entry_, 1, 1, 2);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), bookmark_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), downloads_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), share_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), privacy_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), cmd_toggle_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), settings_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), menu_btn_, 0, 0, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), home_bar_, 0, 1, 0);

    load_bar_ = gtk_progress_bar_new();
    gtk_widget_set_name(load_bar_, "load-bar");
    gtk_widget_set_size_request(load_bar_, -1, 3);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), load_bar_, 0, 1, 0);

    // ==================== 3. SPLIT WORKSPACE ====================
    paned_ = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(paned_, 1);
    gtk_widget_set_vexpand(paned_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), paned_, 1, 1, 0);

    workspace_paned_ = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(workspace_paned_, 1);
    gtk_widget_set_vexpand(workspace_paned_, 1);

    notebook_ = gtk_notebook_new();
    gtk_widget_set_hexpand(notebook_, 1);
    gtk_widget_set_vexpand(notebook_, 1);
    gtk_notebook_set_show_tabs(reinterpret_cast<GtkNotebook*>(notebook_), 0);
    gtk_notebook_set_show_border(reinterpret_cast<GtkNotebook*>(notebook_), 0);
    gtk_paned_pack1(reinterpret_cast<GtkPaned*>(workspace_paned_), notebook_, 1, 1);

    split_container_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(split_container_, "split-container");
    split_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(split_bar_, "split-bar");
    split_title_lbl_ = gtk_label_new("SPLIT VIEW");
    gtk_widget_set_name(split_title_lbl_, "split-title");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(split_title_lbl_), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(split_title_lbl_), 0.0f);
    GtkWidget* swap_btn = make_plain("SWAP", "Swap split tabs",
                                     reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                         static_cast<BrowserApp*>(d)->swap_split_tabs();
                                     }), this);
    GtkWidget* unsplit_btn = make_plain("UNSPLIT", "Exit split-screen mode",
                                        reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                            static_cast<BrowserApp*>(d)->close_split_screen();
                                        }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_bar_), split_title_lbl_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar_), unsplit_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar_), swap_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_bar_, 0, 1, 0);

    split_web_holder_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(split_web_holder_, 1);
    gtk_widget_set_vexpand(split_web_holder_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_web_holder_, 1, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(workspace_paned_), split_container_, 1, 1);
    gtk_paned_pack1(reinterpret_cast<GtkPaned*>(paned_), workspace_paned_, 1, 1);

    privacy_panel_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_name(privacy_panel_, "privacy-panel");
    gtk_widget_set_size_request(privacy_panel_, 380, -1);

    GtkWidget* hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_name(hdr, "privacy-header");
    GtkWidget* title = gtk_label_new("HOR EYE US // SHIELD");
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "panel-title");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(title), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(hdr), title, 1, 1, 0);

    GtkWidget* close_btn = gtk_button_new_with_label("X");
    gtk_style_context_add_class(gtk_widget_get_style_context(close_btn), "plain-btn");
    prowseir_signal_connect(close_btn, "clicked",
                            reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                static_cast<BrowserApp*>(d)->close_privacy_panel();
                            }), this);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(hdr), close_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_panel_), hdr, 0, 1, 0);

    GtkWidget* sc = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(sc),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    privacy_body_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(reinterpret_cast<GtkContainer*>(sc), privacy_body_box_);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_panel_), sc, 1, 1, 0);

    GtkWidget* creator_lbl = gtk_label_new("HOR EYE US // by roman a. s. arco");
    gtk_style_context_add_class(gtk_widget_get_style_context(creator_lbl), "panel-meta");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(creator_lbl), 1.0f);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(privacy_panel_), creator_lbl, 0, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(paned_), privacy_panel_, 0, 1);

    // ==================== 4. FIND BAR + TOAST + ':' COMMAND BAR ====================
    find_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_name(find_bar_, "find-bar");
    GtkWidget* flbl = gtk_label_new("FIND:");
    find_entry_ = gtk_entry_new();
    gtk_widget_set_name(find_entry_, "find-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(find_entry_),
                                   "Search text on page (Enter=next, Esc=close)...");
    prowseir_signal_connect(find_entry_, "changed", reinterpret_cast<GCallback>(on_find_changed), this);
    prowseir_signal_connect(find_entry_, "key-press-event", reinterpret_cast<GCallback>(on_find_key_press), this);
    GtkWidget* fprev = make_plain("PREV", "Previous match", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        app->find_in_page(t ? t : "", false, true);
    }), this);
    GtkWidget* fnext = make_plain("NEXT", "Next match", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        app->find_in_page(t ? t : "", true, false);
    }), this);
    GtkWidget* fcls = make_plain("X", "Close find bar", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        static_cast<BrowserApp*>(d)->close_find_bar();
    }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), flbl, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), find_entry_, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fprev, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fnext, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fcls, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), find_bar_, 0, 1, 0);

    toast_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(toast_bar_, "toast-bar");
    toast_lbl_ = gtk_label_new("");
    gtk_widget_set_name(toast_lbl_, "toast-lbl");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(toast_lbl_), 0.0f);
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(toast_lbl_), 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(toast_bar_), toast_lbl_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), toast_bar_, 0, 1, 0);

    cmd_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(cmd_bar_, "cmd-bar");
    GtkWidget* prefix = gtk_label_new(":");
    gtk_widget_set_name(prefix, "cmd-prefix");
    cmd_entry_ = gtk_entry_new();
    gtk_widget_set_name(cmd_entry_, "cmd-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(cmd_entry_),
                                   "s | rt | rc | c | isolate | tiso | tor | tortab | js | scale <pct> | theme | q");
    prowseir_signal_connect(cmd_entry_, "activate", reinterpret_cast<GCallback>(on_cmd_activate), this);
    prowseir_signal_connect(cmd_entry_, "key-press-event", reinterpret_cast<GCallback>(on_cmd_key_press), this);
    GtkWidget* hint = gtk_label_new("[isolate  tor/tortab  js  scale  s/rt/rc/c  theme  q]");
    gtk_widget_set_name(hint, "cmd-hint");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(cmd_bar_), prefix, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(cmd_bar_), cmd_entry_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(cmd_bar_), hint, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), cmd_bar_, 0, 1, 0);

    gtk_widget_show_all(window_);
    if (!config_.vim_mode_enabled && cmd_toggle_btn_) gtk_widget_hide(cmd_toggle_btn_);
    gtk_widget_hide(load_bar_);
    gtk_widget_hide(split_container_);
    gtk_widget_hide(privacy_panel_);
    gtk_widget_hide(find_bar_);
    gtk_widget_hide(cmd_bar_);
    gtk_widget_hide(toast_bar_);
}

extern volatile std::sig_atomic_t g_shutdown_requested;
void BrowserApp::run() {
    shutdown_timer_id_ = g_timeout_add(100, +[](gpointer d)->gboolean {
        auto* app=static_cast<BrowserApp*>(d);
        if(g_shutdown_requested) {app->shutdown_timer_id_=0;gtk_widget_destroy(app->window_);return 0;}
        return 1;
    },this);
    gtk_main();
}

void BrowserApp::rebuild_tab_webview(BrowserTab* tab, bool want_isolated, bool want_tor) {
    if (!tab) return;
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    bool was_split = (tab == split_tab_);
    if (was_split) close_split_screen();
    std::string target_url = tab->uri.empty() ? "prowseir://home/" : tab->uri;

    // Remove old WebView page if present
    if (tab->web_view) {
        gint old_page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                              reinterpret_cast<GtkWidget*>(tab->web_view));
        if (old_page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), old_page);
        tab->web_view = nullptr;
    }
    release_tab_context(tab);

    tab->isolated = want_isolated || want_tor;
    tab->tor_enabled = want_tor;

    WebKitWebContext* ctx_to_use = web_ctx_;
    if (tab->isolated) {
        tab->own_wdm = webkit_website_data_manager_new_ephemeral();
        webkit_website_data_manager_set_itp_enabled(tab->own_wdm, 1);
        if (tab->tor_enabled || config_.tor_whole_browser) {
            apply_tor_proxy_to_wdm(tab->own_wdm, true, active_tor_proxy_uri_);
        } else {
            apply_tor_proxy_to_wdm(tab->own_wdm, false, active_tor_proxy_uri_);
        }
        tab->own_ctx = webkit_web_context_new_with_website_data_manager(tab->own_wdm);
        webkit_web_context_set_cache_model(tab->own_ctx, WEBKIT_CACHE_MODEL_WEB_BROWSER);
        webkit_web_context_register_uri_scheme(tab->own_ctx, "prowseir", on_prowseir_scheme, this, nullptr);
        prowseir_signal_connect(tab->own_ctx, "download-started", reinterpret_cast<GCallback>(on_download_started), this);
        ctx_to_use = tab->own_ctx;
    }

    tab->content_manager = webkit_user_content_manager_new();
    webkit_user_content_manager_register_script_message_handler(tab->content_manager, "prowseir");
    prowseir_signal_connect(tab->content_manager, "script-message-received::prowseir", reinterpret_cast<GCallback>(on_script_message), this);
    rebuild_user_scripts();
    tab->web_view = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(),
                     "web-context", ctx_to_use,
                     "user-content-manager", tab->content_manager,
                     nullptr));

    WebKitSettings* settings = webkit_web_view_get_settings(tab->web_view);
    if (settings) {
        apply_media_settings(settings);
        webkit_settings_set_user_agent(settings, build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(settings, config_.allow_popups ? 1 : 0);
    }
    webkit_web_view_set_zoom_level(tab->web_view, std::clamp(tab->zoom_level * config_.ui_scale, 0.5, 3.0));
    gtk_widget_set_hexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);
    gtk_widget_set_vexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);

    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(notebook_),
                             reinterpret_cast<GtkWidget*>(tab->web_view), nullptr);
    gtk_widget_show(reinterpret_cast<GtkWidget*>(tab->web_view));

    prowseir_signal_connect(tab->web_view, "load-changed", reinterpret_cast<GCallback>(on_load_changed), this);
    prowseir_signal_connect(tab->web_view, "load-failed", reinterpret_cast<GCallback>(on_load_failed), this);
    prowseir_signal_connect(tab->web_view, "notify::title", reinterpret_cast<GCallback>(on_title_notify), this);
    prowseir_signal_connect(tab->web_view, "notify::estimated-load-progress",
                            reinterpret_cast<GCallback>(on_progress_notify), this);
    prowseir_signal_connect(tab->web_view, "decide-policy", reinterpret_cast<GCallback>(on_decide_policy), this);
    prowseir_signal_connect(tab->web_view, "create", reinterpret_cast<GCallback>(on_create_popup), this);
    prowseir_signal_connect(tab->web_view, "enter-fullscreen", reinterpret_cast<GCallback>(on_enter_fullscreen), this);
    prowseir_signal_connect(tab->web_view, "leave-fullscreen", reinterpret_cast<GCallback>(on_leave_fullscreen), this);

    if (tab == current_tab_) {
        gint pg = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                        reinterpret_cast<GtkWidget*>(tab->web_view));
        if (pg >= 0) gtk_notebook_set_current_page(reinterpret_cast<GtkNotebook*>(notebook_), pg);
    }

    load_uri_in_tab(tab, target_url);
    if(was_split && tab!=current_tab_)split_with_tab(tab);
}

BrowserTab* BrowserApp::open_tab(const std::string& url,
                                 bool switch_to,
                                 bool force_isolated,
                                 bool force_tor) {
    auto tab = std::make_unique<BrowserTab>();
    tab->zoom_level = config_.default_zoom;
    tab->uri = url.empty() ? "prowseir://home/" : url;

    bool want_tor = force_tor;
    if (want_tor) {
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (st.running) {
            active_tor_proxy_uri_ = st.proxy_uri;
        } else {
            tab->pending_tor_url = normalize_browser_input(tab->uri, config_);
            tab->uri = "prowseir://tor-blocked/";
            show_status_toast(st.message, 9000);
        }
    }
    bool want_iso = force_isolated || config_.isolate_tabs || config_.tor_whole_browser || want_tor;

    tab->tab_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-item");
    tab->tab_btn = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_btn), "tab-btn");
    tab->tab_label = gtk_label_new("New Tab");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(tab->tab_label), 3);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(tab->tab_label), 24);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(tab->tab_label), 0.0f);
    gtk_container_add(reinterpret_cast<GtkContainer*>(tab->tab_btn), tab->tab_label);

    tab->close_btn = gtk_button_new_with_label("x");
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->close_btn), "tab-close");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_box), tab->tab_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_box), tab->close_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_strip_), tab->tab_box, 0, 0, 0);
    gtk_widget_show_all(tab->tab_box);

    BrowserTab* raw = tab.get();
    tabs_.push_back(std::move(tab));

    struct TabCbData { BrowserApp* app; BrowserTab* tab; };
    auto* sel = new TabCbData{this, raw};
    g_signal_connect_data(raw->tab_btn, "clicked",
                          reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                              auto* td = static_cast<TabCbData*>(d);
                              td->app->select_tab(td->tab);
                          }),
                          sel, +[](gpointer d, void*) { delete static_cast<TabCbData*>(d); }, 0);
    auto* cls = new TabCbData{this, raw};
    g_signal_connect_data(raw->close_btn, "clicked",
                          reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                              auto* td = static_cast<TabCbData*>(d);
                              td->app->close_tab(td->tab);
                          }),
                          cls, +[](gpointer d, void*) { delete static_cast<TabCbData*>(d); }, 0);

    if (switch_to || !current_tab_) current_tab_ = raw;
    rebuild_tab_webview(raw, want_iso, want_tor);
    update_tab_label(raw);
    if (switch_to || current_tab_ == raw) select_tab(raw);
    else update_tab_styles();
    return raw;
}

void BrowserApp::close_tab(BrowserTab* tab) {
    if (!tab) return;
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    if (split_tab_ && (tab == split_tab_ || tab == current_tab_)) close_split_screen();
    auto it = std::find_if(tabs_.begin(), tabs_.end(),
                           [tab](const std::unique_ptr<BrowserTab>& p) { return p.get() == tab; });
    if (it == tabs_.end()) return;
    if (!tab->uri.empty() && !tab->isolated && !tab->tor_enabled) {
        closed_tabs_stack_.push_back(tab->uri);
        if (closed_tabs_stack_.size() > 30) closed_tabs_stack_.erase(closed_tabs_stack_.begin());
    }
    size_t idx = static_cast<size_t>(std::distance(tabs_.begin(), it));
    if (tab->web_view) {
        gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                          reinterpret_cast<GtkWidget*>(tab->web_view));
        if (page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    }
    release_tab_context(tab);
    gtk_widget_destroy(tab->tab_box);
    tabs_.erase(it);

    if (tabs_.empty()) {
        gtk_widget_destroy(window_);
        return;
    }
    if (current_tab_ == tab) {
        select_tab(tabs_[std::min(idx, tabs_.size() - 1)].get());
    } else {
        update_tab_styles();
    }
}

void BrowserApp::reopen_closed_tab() {
    if (closed_tabs_stack_.empty()) {
        show_status_toast("No closed tabs to reopen.");
        return;
    }
    std::string u = closed_tabs_stack_.back();
    closed_tabs_stack_.pop_back();
    open_tab(u, true);
    show_status_toast("REOPENED TAB: " + u);
}

void BrowserApp::update_tab_label(BrowserTab* tab) {
    if (!tab || !tab->tab_label) return;
    std::string prefix;
    if (tab->muted) prefix += "[MUTE] ";
    if (tab->tor_enabled || config_.tor_whole_browser) prefix += "[TOR] ";
    else if (tab->isolated) prefix += "[ISO] ";
    std::string base = tab->title.empty() ? "New Tab" : tab->title;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(tab->tab_label), (prefix + base).c_str());
}

void BrowserApp::select_tab(BrowserTab* tab) {
    if (!tab) return;
    if (is_html_fullscreen_ && tab->web_view != fullscreen_view_) leave_media_fullscreen(true);
    if (tab == split_tab_) { swap_split_tabs(); return; }
    current_tab_ = tab;
    if (tab->web_view) {
        gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                          reinterpret_cast<GtkWidget*>(tab->web_view));
        if (page >= 0) gtk_notebook_set_current_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    }
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), tab->uri.c_str());
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_),
                         (tab->title.empty() ? "HOR EYE US" : tab->title + " \xE2\x80\x94 HOR EYE US").c_str());
    update_tab_styles();
    update_nav_buttons();
    update_security_badge();
    update_bookmark_button();
    update_privacy_control_buttons();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    if (tab->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(tab->web_view));
}

void BrowserApp::cycle_tab(int delta) {
    if (tabs_.size() <= 1 || !current_tab_) return;
    size_t cur = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == current_tab_) { cur = i; break; }
    size_t next = (cur + tabs_.size() + static_cast<size_t>(delta)) % tabs_.size();
    select_tab(tabs_[next].get());
}

void BrowserApp::select_tab_index(size_t index) {
    if (index < tabs_.size()) select_tab(tabs_[index].get());
}

BrowserTab* BrowserApp::active_tab() const { return current_tab_; }

void BrowserApp::adjust_zoom(double delta, bool reset) {
    if (!current_tab_ || !current_tab_->web_view) return;
    current_tab_->zoom_level = reset ? 1.0 : std::clamp(current_tab_->zoom_level + delta, 0.5, 2.5);
    webkit_web_view_set_zoom_level(current_tab_->web_view, std::clamp(current_tab_->zoom_level * config_.ui_scale, 0.5, 3.0));
    show_status_toast("ZOOM: " + std::to_string(static_cast<int>(std::round(current_tab_->zoom_level * 100.0))) + "%", 2500);
}

void BrowserApp::update_tab_styles() {
    for (const auto& t : tabs_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(t->tab_box);
        if (t.get() == current_tab_) gtk_style_context_add_class(sc, "tab-active");
        else gtk_style_context_remove_class(sc, "tab-active");
        if (t.get() == split_tab_) gtk_style_context_add_class(sc, "tab-split");
        else gtk_style_context_remove_class(sc, "tab-split");
        if (t->tor_enabled || config_.tor_whole_browser) {
            gtk_style_context_add_class(sc, "tab-tor");
            gtk_style_context_remove_class(sc, "tab-iso");
        } else if (t->isolated) {
            gtk_style_context_add_class(sc, "tab-iso");
            gtk_style_context_remove_class(sc, "tab-tor");
        } else {
            gtk_style_context_remove_class(sc, "tab-iso");
            gtk_style_context_remove_class(sc, "tab-tor");
        }
    }
}

void BrowserApp::update_nav_buttons() {
    if (!current_tab_ || !current_tab_->web_view) {
        gtk_widget_set_sensitive(back_btn_, 0);
        gtk_widget_set_sensitive(forward_btn_, 0);
        return;
    }
    gtk_widget_set_sensitive(back_btn_, webkit_web_view_can_go_back(current_tab_->web_view));
    gtk_widget_set_sensitive(forward_btn_, webkit_web_view_can_go_forward(current_tab_->web_view));
    gtk_button_set_label(reinterpret_cast<GtkButton*>(reload_btn_), page_is_loading_ ? "\xE2\x9C\x95" : "\xE2\x86\xBB");
}

void BrowserApp::update_security_badge() {
    if (!sec_badge_ || !current_tab_) return;
    GtkStyleContext* sc = gtk_widget_get_style_context(sec_badge_);
    gtk_style_context_remove_class(sc, "sec-https");
    gtk_style_context_remove_class(sc, "sec-local");
    gtk_style_context_remove_class(sc, "sec-http");
    const std::string& u = current_tab_->uri;
    if (u.rfind("https://", 0) == 0) {
        gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "HTTPS");
        gtk_style_context_add_class(sc, "sec-https");
    } else if (u.rfind("prowseir://", 0) == 0 || u.rfind("file://", 0) == 0 || u.rfind("about:", 0) == 0) {
        gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "LOCAL");
        gtk_style_context_add_class(sc, "sec-local");
    } else {
        gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "HTTP!");
        gtk_style_context_add_class(sc, "sec-http");
    }
}

void BrowserApp::load_uri_in_tab(BrowserTab* tab, const std::string& raw_url) {
    if (!tab || !tab->web_view) return;
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    std::string uri = raw_url == "prowseir://tor-blocked/" ? raw_url : normalize_user_input(raw_url, config_);
    if ((tab->tor_enabled || config_.tor_whole_browser) && uri.rfind("prowseir://", 0) != 0 && !tab->pending_tor_url.empty()) {
        tab->pending_tor_url = uri; uri = "prowseir://tor-blocked/";
    }
    tab->uri = uri;
    apply_js_policy_for_tab(tab);
    webkit_web_view_load_uri(tab->web_view, uri.c_str());
    if (tab == current_tab_) {
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), tab->uri.c_str());
        update_security_badge();
        update_bookmark_button();
    }
}

void BrowserApp::navigate_active(const std::string& raw_input) {
    if (!current_tab_) { open_tab(raw_input, true); return; }
    load_uri_in_tab(current_tab_, raw_input);
    if (current_tab_->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
}

// ==================== FIND IN PAGE BAR (Ctrl+F) ====================

void BrowserApp::open_find_bar() {
    gtk_widget_show_all(find_bar_);
    gtk_widget_grab_focus(find_entry_);
    gtk_editable_select_region(reinterpret_cast<GtkEditable*>(find_entry_), 0, -1);
}

void BrowserApp::close_find_bar() {
    gtk_widget_hide(find_bar_);
    if (current_tab_ && current_tab_->web_view) {
        WebKitFindController* fc = webkit_web_view_get_find_controller(current_tab_->web_view);
        if (fc) webkit_find_controller_search_finish(fc);
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::find_in_page(const std::string& text, bool next, bool prev) {
    if (!current_tab_ || !current_tab_->web_view) return;
    WebKitFindController* fc = webkit_web_view_get_find_controller(current_tab_->web_view);
    if (!fc) return;
    if (text.empty()) {
        webkit_find_controller_search_finish(fc);
        return;
    }
    if (prev) webkit_find_controller_search_previous(fc);
    else if (next) {
        webkit_find_controller_search(
            fc, text.c_str(),
            WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND, 200);
    }
}

// ==================== BOTTOM ':' COMMAND PROMPT ====================

void BrowserApp::open_command_prompt() {
    if(!config_.vim_mode_enabled)return;
    if (!config_.vim_mode_enabled) return;
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(cmd_entry_), "");
    gtk_widget_show_all(cmd_bar_);
    gtk_widget_grab_focus(cmd_entry_);
}

void BrowserApp::close_command_prompt() {
    gtk_widget_hide(cmd_bar_);
    if (current_tab_ && current_tab_->web_view) {
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::show_status_toast(const std::string& msg, int duration_ms) {
    if(!toast_bar_)return;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(toast_lbl_), msg.c_str());
    gtk_widget_show_all(toast_bar_);
    if (toast_source_id_) g_source_remove(toast_source_id_);
    toast_source_id_ = g_timeout_add(static_cast<guint>(std::max(1, duration_ms)), +[](gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d); app->toast_source_id_ = 0;
        if (app->toast_bar_) gtk_widget_hide(app->toast_bar_);
        return 0;
    }, this);
}

void BrowserApp::execute_command(const std::string& raw_cmd) {
    std::string cmd = trim_ws(raw_cmd);
    if (!cmd.empty() && cmd[0] == ':') cmd = trim_ws(cmd.substr(1));
    close_command_prompt();
    if (cmd.empty()) return;
    if (cmd == "devtools") { if(current_tab_) webkit_web_inspector_show(webkit_web_view_get_inspector(current_tab_->web_view)); return; }
    if (cmd == "cleantrack") {config_.strip_tracking_params=!config_.strip_tracking_params;config_.save();show_status_toast(config_.strip_tracking_params?"TRACKING URL CLEANER ON":"TRACKING URL CLEANER OFF");return;}

    std::string verb, arg;
    size_t sp = cmd.find(' ');
    if (sp == std::string::npos) verb = cmd;
    else { verb = cmd.substr(0, sp); arg = trim_ws(cmd.substr(sp + 1)); }
    for (char& c : verb) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (verb == "s" || verb == "save") {
        privacy_.save_all_browsing_data(all_open_urls(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "rt" || verb == "rmtrackers") {
        privacy_.remove_trackers(all_web_views(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "rc" || verb == "rmcookies") {
        privacy_.remove_all_cookies(all_web_views(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "isolate" || verb == "iso") {
        if (arg == "tab") toggle_active_tab_isolation();
        else toggle_tab_isolation_mode();
    } else if (verb == "tiso" || verb == "isotab") {
        open_tab(arg.empty() ? "prowseir://home/" : arg, true, true, false);
        show_status_toast("OPENED NEW ISOLATED TAB [ISO]");
    } else if (verb == "tor") {
        if (arg == "tab") toggle_active_tab_tor();
        else toggle_tor_whole_browser();
    } else if (verb == "tortab" || verb == "ttor") {
        if (!arg.empty()) {
            open_tab(arg, true, true, true);
            show_status_toast("OPENED NEW TOR TAB [TOR]: " + arg);
        } else {
            toggle_active_tab_tor();
        }
    } else if (verb == "torport" && !arg.empty()) {
        try {
            int p = std::stoi(arg);
            if (p > 0 && p <= 65535) {
                config_.tor_socks_port = p;
                config_.save();
                show_status_toast("TOR PORT SAVED; disable/re-enable Tor to apply -> " + std::to_string(p));
            }
        } catch (...) {}
    } else if (verb == "js" || verb == "jsblock" || verb == "noscript") {
        toggle_js_blocker();
    } else if (verb == "scale") {
        if (arg.empty() || arg == "reset") {
            set_window_scale(1.0, true);
        } else {
            try {
                double val = std::stod(arg);
                if (val > 3.0) val /= 100.0; // allow :scale 125 or :scale 1.25
                set_window_scale(val, true);
            } catch (...) {}
        }
    } else if (verb == "b" || verb == "bm") {
        toggle_bookmark_current_page();
    } else if (verb == "bms" || verb == "bookmarks") {
        open_tab("prowseir://bookmarks/", true);
    } else if (verb == "theme") {
        if (!arg.empty()) set_theme(arg);
        else cycle_theme();
    } else if (verb == "engine" && !arg.empty()) {
        config_.search_engine = arg;
        config_.save();
        show_status_toast("SEARCH ENGINE -> " + arg);
    } else if (verb == "find" && !arg.empty()) {
        open_find_bar();
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(find_entry_), arg.c_str());
        find_in_page(arg, true, false);
    } else if (verb == "zoom" && !arg.empty()) {
        try {
            double pct = std::stod(arg);
            if (current_tab_ && current_tab_->web_view) {
                current_tab_->zoom_level = std::clamp(pct / 100.0, 0.5, 2.5);
                webkit_web_view_set_zoom_level(current_tab_->web_view, std::clamp(current_tab_->zoom_level * config_.ui_scale, 0.5, 3.0));
                show_status_toast("ZOOM -> " + std::to_string(static_cast<int>(pct)) + "%");
            }
        } catch (...) {}
    } else if (verb == "c" || verb == "clearcache") {
        privacy_.purge_cache_now();
        show_status_toast("CACHE PURGED NOW (all cache also auto-deletes on close).");
    } else if (verb == "home") {
        navigate_active("prowseir://home/");
    } else if ((verb == "o" || verb == "open") && !arg.empty()) {
        navigate_active(arg);
    } else if (verb == "t" || verb == "tabnew") {
        open_tab(arg.empty() ? "prowseir://home/" : arg, true);
    } else if (verb == "u" || verb == "undo") {
        reopen_closed_tab();
    } else if (verb == "shield" || verb == "privacy") {
        toggle_privacy_panel();
    } else if (verb == "settings" || verb == "config" || verb == "prefs") {
        open_settings(arg.empty() ? "general" : arg);
    } else if (verb == "ext" || verb == "extensions") {
        open_settings("extensions");
    } else if (verb == "notes" || verb == "mindmap") {
        open_tab("prowseir://notes/", true);
    } else if (verb == "store" || verb == "extstore") {
        open_tab(config_.extensions_store_url, true);
    } else if (verb == "forum") {
        open_tab(config_.forum_url, true);
    } else if (verb == "split") {
        toggle_split_screen(arg);
    } else if (verb == "unsplit") {
        close_split_screen();
    } else if (verb == "popups") {
        config_.allow_popups = (arg == "on" || arg == "1" || (arg.empty() && !config_.allow_popups));
        config_.save();
        sync_popup_setting_to_webviews();
        show_status_toast(std::string("POP-UP WINDOWS -> ") + (config_.allow_popups ? "ALLOWED" : "BLOCKED"));
    } else if (verb == "exportcfg") {
        show_status_toast("EXPORTED CONFIG -> " + config_.export_config_to_file());
    } else if (verb == "fs" || verb == "fullscreen") {
        toggle_browser_fullscreen();
    } else if (verb == "autofs") {
        config_.auto_fullscreen_videos = (arg == "on" || arg == "1" || (arg.empty() && !config_.auto_fullscreen_videos));
        config_.save();
        rebuild_user_scripts();
        sync_media_settings_to_webviews();
        show_status_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (config_.auto_fullscreen_videos ? "ON" : "OFF"));
    } else if (verb == "smoothmedia" || verb == "smooth") {
        config_.smooth_media_playback = (arg == "on" || arg == "1" || (arg.empty() && !config_.smooth_media_playback));
        config_.save();
        rebuild_user_scripts();
        sync_media_settings_to_webviews();
        show_status_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (config_.smooth_media_playback ? "ON (GPU video & MSE enabled)" : "OFF"));
    } else if (verb == "downloads" || verb == "dl") {
        open_downloads_page();
    } else if (verb == "history") {
        open_history_page();
    } else if (verb == "account") {
        open_account_page();
    } else if (verb == "share") {
        share_current_url();
    } else if (verb == "savesite") {
        toggle_save_current_site();
    } else if (verb == "mute") {
        toggle_mute_current_tab();
    } else if (verb == "dup" || verb == "duplicate") {
        duplicate_current_tab();
    } else if (verb == "reader") {
        toggle_reader_mode();
    } else if (verb == "print") {
        print_current_page();
    } else if (verb == "updates" || verb == "update") {
        check_for_updates_now();
    } else if (verb == "q" || verb == "quit" || verb == "exit") {
        gtk_widget_destroy(window_);
    } else if (verb == "help" || verb == "?") {
        show_status_toast(":fs | :autofs | :smoothmedia | :settings | :ext | :split | :popups | :isolate | :tiso | :tor | :tortab | :js | :scale | :s | :rt | :rc | :c | :theme | :q", 12000);
    } else {
        show_status_toast("UNKNOWN COMMAND ':" + cmd + "' — try :help");
    }
}

void BrowserApp::update_privacy_badge() {
    privacy_.refresh_cookie_count([this](size_t ck_count) {
        const auto& st = privacy_.stats();
        std::ostringstream ss;
        ss << "\xE2\x98\xA5 T:" << st.observed_trackers << " C:" << ck_count
           << (st.tracker_blocking_active ? " [BLK]" : "");
        gtk_button_set_label(reinterpret_cast<GtkButton*>(privacy_btn_), ss.str().c_str());
    });
}

// ==================== BOOKMARKS ====================

void BrowserApp::toggle_bookmark_current_page() {
    if (!current_tab_ || current_tab_->uri.empty()) return;
    const std::string& uri = current_tab_->uri;
    if (uri.rfind("prowseir://bookmarks", 0) == 0) return;
    if (bookmarks_.is_bookmarked(uri)) {
        bookmarks_.remove_page(uri);
        update_bookmark_button();
        show_status_toast("REMOVED BOOKMARK: " + uri);
    } else {
        bookmarks_.add_or_update_page(uri, current_tab_->title);
        update_bookmark_button();
        show_status_toast("BOOKMARKED: " + uri);
    }
}

void BrowserApp::update_bookmark_button() {
    if (!bookmark_btn_) return;
    GtkStyleContext* sc = gtk_widget_get_style_context(bookmark_btn_);
    if (current_tab_ && bookmarks_.is_bookmarked(current_tab_->uri)) {
        gtk_button_set_label(reinterpret_cast<GtkButton*>(bookmark_btn_), "\xE2\x98\x85");
        gtk_style_context_add_class(sc, "bm-active");
    } else {
        gtk_button_set_label(reinterpret_cast<GtkButton*>(bookmark_btn_), "\xE2\x98\x86");
        gtk_style_context_remove_class(sc, "bm-active");
    }
}

void BrowserApp::export_bookmarks() {
    std::error_code ec;
    fs::path dir = fs::path(bookmarks_.storage_dir()) / "exports";
    fs::create_directories(dir, ec);
    fs::path out_path = dir / ("bookmarks-" + std::to_string(std::time(nullptr)) + ".txt");
    std::ofstream out(out_path);
    out << bookmarks_.export_all_text();
    show_status_toast("EXPORTED BOOKMARKS -> " + out_path.string());
}

// ==================== PRIVACY TIER SIDEBAR ====================

void BrowserApp::toggle_privacy_panel() {
    if (gtk_widget_is_visible(privacy_panel_)) close_privacy_panel();
    else open_privacy_panel();
}

void BrowserApp::open_privacy_panel() {
    gtk_style_context_add_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
    gtk_widget_show_all(privacy_panel_);
    gint pw = gtk_widget_get_allocated_width(paned_);
    if (pw > 560) gtk_paned_set_position(reinterpret_cast<GtkPaned*>(paned_), pw - 390);
    render_privacy_panel();
}

void BrowserApp::close_privacy_panel() {
    gtk_widget_hide(privacy_panel_);
    gtk_style_context_remove_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
}

void BrowserApp::render_privacy_panel() {
    clear_container(privacy_body_box_);
    const auto& st = privacy_.stats();
    int scale_pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    bool cur_iso = current_tab_ && current_tab_->isolated;
    bool cur_tor = current_tab_ && current_tab_->tor_enabled;

    std::string cur_host = current_tab_ ? PrivacyManager::extract_site_host(current_tab_->uri) : "";
    bool cur_saved = !cur_host.empty() && privacy_.is_site_saved(cur_host);

    std::ostringstream info;
    info << "HOR EYE US // PRIVACY SHIELD\n"
         << "Tab Isolation : " << (config_.isolate_tabs ? "ON (All New Tabs)" : (cur_iso ? "ACTIVE TAB [ISO]" : "OFF (default)")) << "\n"
         << "Tor Routing   : " << (config_.tor_whole_browser ? ("WHOLE BROWSER (" + active_tor_proxy_uri_ + ")")
                                                             : (cur_tor ? ("ACTIVE TAB (" + active_tor_proxy_uri_ + ")") : "OFF (default)")) << "\n"
         << "JS Blocker    : " << (config_.js_blocker_enabled ? "BLOCKING EXTERNAL JS" : "OFF (default)") << "\n"
         << "Saved Sites   : " << privacy_.saved_sites().size() << (cur_saved ? (" (current: " + cur_host + ")") : "") << "\n"
         << "Window Scale  : " << scale_pct << "%\n"
         << "Cache Policy  : AUTO-DELETE ON EXIT\n"
         << "Trackers / Ck : " << st.observed_trackers << " trackers | " << st.cookie_count << " cookies";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), make_wrapped_lbl(info.str(), "panel-summary"), 0, 1, 2);

    auto add_btn = [&](const std::string& lbl, const char* cls, std::function<void()> fn) {
        GtkWidget* b = gtk_button_new_with_label(lbl.c_str());
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        if (cls && *cls) gtk_style_context_add_class(gtk_widget_get_style_context(b), cls);
        auto* cb = new std::function<void()>(std::move(fn));
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            (*static_cast<std::function<void()>*>(d))();
        }), cb, +[](gpointer d, void*) { delete static_cast<std::function<void()>*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), b, 0, 1, 2);
    };

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("PER-SITE DATA & OPT-IN PRIVACY:", "panel-title"), 0, 1, 4);

    if (!cur_host.empty()) {
        add_btn(cur_saved ? ("FORGET SAVED DATA: " + cur_host) : ("SAVE DATA FOR SITE: " + cur_host),
                cur_saved ? "toggle-on" : "",
                [this]() { toggle_save_current_site(); });
    }
    add_btn("MANAGE SAVED SITES & PRIVACY SETTINGS", "", [this]() { open_settings("privacy"); });

    add_btn(config_.isolate_tabs ? "TAB ISOLATION: ON (Click to Turn OFF)" : "TAB ISOLATION: OFF (Isolate New Tabs)",
            config_.isolate_tabs ? "toggle-on" : "",
            [this]() { toggle_tab_isolation_mode(); });

    add_btn(cur_iso ? "ACTIVE TAB: ISOLATED [ISO] (Turn OFF)" : "ISOLATE ACTIVE TAB",
            cur_iso ? "toggle-on" : "",
            [this]() { toggle_active_tab_isolation(); });

    add_btn("+ OPEN NEW ISOLATED TAB", "",
            [this]() { open_tab("prowseir://home/", true, true, false); });

    add_btn(config_.tor_whole_browser ? "WHOLE-BROWSER TOR: ON (Click to Turn OFF)" : "WHOLE-BROWSER TOR: OFF (Route All Tabs)",
            config_.tor_whole_browser ? "toggle-tor" : "",
            [this]() { toggle_tor_whole_browser(); });

    add_btn(cur_tor ? "ACTIVE TAB TOR: ON [TOR] (Turn OFF)" : "RUN ACTIVE TAB IN TOR",
            cur_tor ? "toggle-tor" : "",
            [this]() { toggle_active_tab_tor(); });

    add_btn("+ OPEN NEW TOR TAB", "",
            [this]() { open_tab("prowseir://home/", true, true, true); });

    add_btn(config_.js_blocker_enabled ? "JS BLOCKER: ON (Click to Turn OFF)" : "JS BLOCKER: OFF (Block Site JS)",
            config_.js_blocker_enabled ? "toggle-warn" : "",
            [this]() { toggle_js_blocker(); });

    // Window Scale Changer row
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("WINDOW SCALE CHANGER (" + std::to_string(scale_pct) + "%):", "panel-title"), 0, 1, 4);
    GtkWidget* srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    auto add_scale_btn = [&](const char* lbl, double val, bool is_delta) {
        GtkWidget* b = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        auto* cb = new std::function<void()>([this, val, is_delta]() {
            if (is_delta) adjust_window_scale(val, false);
            else set_window_scale(val, true);
        });
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            (*static_cast<std::function<void()>*>(d))();
        }), cb, +[](gpointer d, void*) { delete static_cast<std::function<void()>*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(srow), b, 1, 1, 0);
    };
    add_scale_btn("-10%", -0.10, true);
    add_scale_btn("100%", 1.00, false);
    add_scale_btn("+10%", 0.10, true);
    add_scale_btn("150%", 1.50, false);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), srow, 0, 1, 2);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("SESSION & TRACKER SHIELD:", "panel-title"), 0, 1, 4);
    add_btn("SAVE ALL BROWSING DATA", "", [this]() { execute_command("s"); });
    add_btn("REMOVE TRACKERS ONLY", "", [this]() { execute_command("rt"); });
    add_btn("REMOVE ALL COOKIES", "", [this]() { execute_command("rc"); });
    add_btn("PURGE CACHE NOW", "", [this]() { execute_command("c"); });
    add_btn("SETTINGS, THEMES & EXTENSIONS", "", [this]() { open_settings("general"); });
    add_btn("SPLIT-SCREEN TABS", "", [this]() { toggle_split_screen(); });

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("All settings & site data controls are built into Settings (Ctrl+,).", "panel-meta"), 0, 1, 4);

    if (!privacy_.observed_trackers().empty()) {
        std::ostringstream tl;
        tl << "Observed Tracker Hosts (" << privacy_.observed_trackers().size() << "):\n";
        for (const auto& h : privacy_.observed_trackers()) tl << "  - " << h << "\n";
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                           make_wrapped_lbl(tl.str(), "panel-meta"), 0, 1, 4);
    }

    gtk_widget_show_all(privacy_body_box_);
}

std::vector<WebKitWebView*> BrowserApp::all_web_views() const {
    std::vector<WebKitWebView*> v;
    for (const auto& t : tabs_) if (t->web_view) v.push_back(t->web_view);
    return v;
}

std::vector<std::string> BrowserApp::all_open_urls() const {
    std::vector<std::string> urls;
    for (const auto& t : tabs_) if (!config_.tor_whole_browser && !t->uri.empty() && !t->isolated && !t->tor_enabled) urls.push_back(t->uri);
    return urls;
}

// ==================== STATIC SIGNAL CALLBACKS ====================

gboolean BrowserApp::on_window_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint keyval = 0, state = 0;
    gdk_event_get_keyval(event, &keyval);
    gdk_event_get_state(event, &state);
    bool ctrl = (state & GDK_CONTROL_MASK) != 0;
    bool shift = (state & GDK_SHIFT_MASK) != 0;
    bool alt = (state & GDK_MOD1_MASK) != 0;

    if (keyval == GDK_KEY_F11) { app->toggle_browser_fullscreen(); return 1; }
    if (keyval == GDK_KEY_F12 || (ctrl && shift && (keyval == GDK_KEY_i || keyval == 'I'))) { app->execute_command("devtools"); return 1; }
    if (ctrl && app->config_.vim_mode_enabled && keyval == GDK_KEY_semicolon) { app->open_command_prompt(); return 1; }
    if (app->config_.vim_mode_enabled && keyval == GDK_KEY_colon && !ctrl && !alt) {
        GtkWidget* focused = gtk_window_get_focus(reinterpret_cast<GtkWindow*>(app->window_));
        bool in_entry = (focused == app->url_entry_ || focused == app->cmd_entry_ || focused == app->find_entry_);
        bool in_wv = (app->current_tab_ && focused == reinterpret_cast<GtkWidget*>(app->current_tab_->web_view));
        if (!in_entry && !in_wv) { app->open_command_prompt(); return 1; }
    }
    if (keyval == GDK_KEY_Escape) {
        if (app->menu_popover_ && gtk_widget_is_visible(app->menu_popover_)) {
            gtk_popover_popdown(reinterpret_cast<GtkPopover*>(app->menu_popover_));
            return 1;
        }
        if (app->is_auto_media_fullscreen_) { app->leave_media_fullscreen(true); return 1; }
        if (app->is_html_fullscreen_) { return 0; }
        if (app->is_window_fullscreen_) { app->toggle_browser_fullscreen(); return 1; }
        if (gtk_widget_is_visible(app->cmd_bar_)) { app->close_command_prompt(); return 1; }
        if (gtk_widget_is_visible(app->find_bar_)) { app->close_find_bar(); return 1; }
        if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_stop_loading(app->current_tab_->web_view);
        return 0;
    }
    if (ctrl && shift && (keyval == GDK_KEY_t || keyval == 'T')) { app->reopen_closed_tab(); return 1; }
    if (ctrl && (keyval == GDK_KEY_t || keyval == 'T')) { app->open_tab("prowseir://home/", true); return 1; }
    if (ctrl && (keyval == GDK_KEY_w || keyval == 'W')) { app->close_tab(app->current_tab_); return 1; }
    if (ctrl && (keyval == GDK_KEY_l || keyval == 'L')) {
        gtk_widget_grab_focus(app->url_entry_);
        gtk_editable_select_region(reinterpret_cast<GtkEditable*>(app->url_entry_), 0, -1);
        return 1;
    }
    if (ctrl && (keyval == GDK_KEY_f || keyval == 'F')) { app->open_find_bar(); return 1; }
    if (ctrl && (keyval == GDK_KEY_d || keyval == 'D')) { app->toggle_bookmark_current_page(); return 1; }
    if (ctrl && (keyval == GDK_KEY_j || keyval == 'J')) { app->open_downloads_page(); return 1; }
    if (ctrl && (keyval == GDK_KEY_h || keyval == 'H')) { app->open_history_page(); return 1; }
    if (ctrl && (keyval == GDK_KEY_m || keyval == 'M')) { app->toggle_mute_current_tab(); return 1; }
    if (ctrl && (keyval == GDK_KEY_p || keyval == 'P')) { app->print_current_page(); return 1; }
    if (ctrl && keyval == GDK_KEY_comma) { app->open_settings("general"); return 1; }
    if (ctrl && keyval == GDK_KEY_backslash) { app->toggle_split_screen(); return 1; }
    if (ctrl && (keyval == GDK_KEY_plus || keyval == GDK_KEY_equal)) { app->adjust_zoom(0.1, false); return 1; }
    if (ctrl && keyval == GDK_KEY_minus) { app->adjust_zoom(-0.1, false); return 1; }
    if (ctrl && keyval == GDK_KEY_0) { app->adjust_zoom(0.0, true); return 1; }
    if (ctrl && keyval == GDK_KEY_Tab) { app->cycle_tab(1); return 1; }
    if (ctrl && keyval == GDK_KEY_ISO_Left_Tab) { app->cycle_tab(-1); return 1; }
    if (ctrl && keyval >= GDK_KEY_1 && keyval <= GDK_KEY_9) {
        app->select_tab_index(static_cast<size_t>(keyval - GDK_KEY_1));
        return 1;
    }
    if ((ctrl && (keyval == GDK_KEY_r || keyval == 'R')) || keyval == GDK_KEY_F5) {
        if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_reload(app->current_tab_->web_view);
        return 1;
    }
    if (alt && keyval == GDK_KEY_Left) {
        if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_go_back(app->current_tab_->web_view);
        return 1;
    }
    if (alt && keyval == GDK_KEY_Right) {
        if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_go_forward(app->current_tab_->web_view);
        return 1;
    }
    return 0;
}

void BrowserApp::on_window_destroy(GtkWidget*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (app_alive_flag()) app_alive_flag()->store(false);
    if(app->toast_source_id_) {g_source_remove(app->toast_source_id_);app->toast_source_id_=0;}
    app->toast_bar_=nullptr;
    if(app->shutdown_timer_id_) {g_source_remove(app->shutdown_timer_id_);app->shutdown_timer_id_=0;}
    app->tor_.stop_managed_tor();
    app->privacy_.shutdown_and_delete_cache();
    gtk_main_quit();
}

void BrowserApp::on_back_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_go_back(app->current_tab_->web_view);
}

void BrowserApp::on_forward_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_go_forward(app->current_tab_->web_view);
}

void BrowserApp::on_reload_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app->current_tab_ || !app->current_tab_->web_view) return;
    if (app->page_is_loading_) webkit_web_view_stop_loading(app->current_tab_->web_view);
    else webkit_web_view_reload(app->current_tab_->web_view);
}

void BrowserApp::on_home_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->navigate_active("prowseir://home/");
}

void BrowserApp::on_new_tab_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_tab("prowseir://home/", true);
}

void BrowserApp::on_bookmark_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_bookmark_current_page();
}

void BrowserApp::on_bookmarks_open_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_tab("prowseir://bookmarks/", true);
}

void BrowserApp::on_iso_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_tab_isolation_mode();
}

void BrowserApp::on_tor_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_tor_whole_browser();
}

void BrowserApp::on_js_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_js_blocker();
}

void BrowserApp::on_scale_btn_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    int pct = static_cast<int>(std::round(app->config_.ui_scale * 100.0));
    double next = (pct < 100) ? 1.00 : (pct < 120) ? 1.25 : (pct < 145) ? 1.50 : 0.85;
    app->set_window_scale(next, true);
}

void BrowserApp::on_split_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_split_screen();
}

void BrowserApp::on_settings_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_settings("general");
}

void BrowserApp::on_downloads_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_downloads_page();
}

void BrowserApp::on_share_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->share_current_url();
}

void BrowserApp::on_menu_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_three_dots_menu();
}

void BrowserApp::on_download_started(WebKitWebContext*, WebKitDownload* download, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app || !download) return;
    DownloadItemInfo item;
    item.id = app->next_download_id_++;
    if (WebKitURIRequest* req = webkit_download_get_request(download)) {
        const gchar* u = webkit_uri_request_get_uri(req);
        if (u) item.url = u;
    }
    item.filename = "horeyeus-download";
    item.status = "downloading";
    item.progress = 0.0;
    app->downloads_.push_back(item);
    app->active_downloads_.push_back({item.id, download});
    app->update_downloads_button();
    app->show_status_toast("Downloading to Downloads folder...", 3500);

    struct DlCtx {
        BrowserApp* app;
        uint64_t id;
        std::shared_ptr<std::atomic<bool>> alive;
    };
    const auto alive = app_alive_flag();

    g_signal_connect_data(
        download, "decide-destination",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, const gchar* suggested, gpointer d) -> gboolean {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return 0;
            fs::path dir = platform::downloads_dir();
            std::error_code ec;
            fs::create_directories(dir, ec);
            std::string base = platform::sanitize_filename(
                (suggested && *suggested) ? suggested : "horeyeus-download.bin",
                "horeyeus-download.bin");
            fs::path dest = dir / base;
            const std::string stem = dest.stem().string();
            const std::string ext = dest.extension().string();
            for (int n = 1; n < 1000 && fs::exists(dest, ec); ++n) {
                dest = dir / (stem + "-" + std::to_string(n) + ext);
            }
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    entry.filename = dest.filename().string();
                    entry.dest_path = dest.string();
                    break;
                }
            }
            webkit_download_set_allow_overwrite(dl, 1);
            webkit_download_set_destination(dl, path_to_file_uri(dest).c_str());
            return 1;
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "notify::estimated-progress",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, void*, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            double p = webkit_download_get_estimated_progress(dl);
            guint64 bytes = webkit_download_get_received_data_length(dl);
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    entry.progress = p;
                    entry.bytes = bytes;
                    break;
                }
            }
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "failed",
        reinterpret_cast<GCallback>(+[](WebKitDownload*, GError* err, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            std::string name = "download";
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    entry.status = std::string("failed: ") + (err && err->message ? err->message : "error");
                    name = entry.filename;
                    break;
                }
            }
            c->app->active_downloads_.erase(
                std::remove_if(c->app->active_downloads_.begin(), c->app->active_downloads_.end(),
                               [&](const ActiveDownload& a) { return a.id == c->id; }),
                c->app->active_downloads_.end());
            c->app->update_downloads_button();
            c->app->show_status_toast("DOWNLOAD FAILED: " + name, 6000);
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "finished",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            std::string name = "download";
            std::string dest;
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    if (entry.status == "downloading") {
                        entry.status = "completed";
                        entry.progress = 1.0;
                    }
                    entry.bytes = webkit_download_get_received_data_length(dl);
                    name = entry.filename;
                    dest = entry.dest_path;
                    break;
                }
            }
            c->app->active_downloads_.erase(
                std::remove_if(c->app->active_downloads_.begin(), c->app->active_downloads_.end(),
                               [&](const ActiveDownload& a) { return a.id == c->id; }),
                c->app->active_downloads_.end());
            c->app->update_downloads_button();
            if (c->app->current_tab_ && c->app->current_tab_->uri.rfind("prowseir://downloads", 0) == 0) {
                c->app->load_uri_in_tab(c->app->current_tab_, "prowseir://downloads/");
            }
            c->app->show_status_toast("DOWNLOADED: " + (dest.empty() ? name : dest), 7000);
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);
}

GtkWidget* BrowserApp::on_create_popup(WebKitWebView* view, WebKitNavigationAction* action, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app->config_.allow_popups) {
        app->show_status_toast("POP-UP BLOCKED (enable Allow Pop-up Windows in Settings)");
        return nullptr;
    }
    WebKitWebView* popup_wv = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(), "related-view", view, nullptr));
    WebKitSettings* st = webkit_web_view_get_settings(popup_wv);
    if (st) {
        app->apply_media_settings(st);
        webkit_settings_set_user_agent(st, app->build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(st, 1);
        webkit_settings_set_enable_javascript(st, app->config_.js_blocker_enabled ? 0 : 1);
    }
    GtkWidget* pwin = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(pwin, "prowseir-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(pwin), "HOR EYE US POP-UP");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(pwin), 860, 620);

    GtkWidget* pbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(pwin), pbox);
    GtkWidget* pbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(pbar, "home-bar");
    std::string req_uri;
    if (action) {
        WebKitURIRequest* r = webkit_navigation_action_get_request(action);
        if (r && webkit_uri_request_get_uri(r)) req_uri = webkit_uri_request_get_uri(r);
    }
    GtkWidget* purl = gtk_label_new(req_uri.empty() ? "POP-UP WINDOW" : req_uri.c_str());
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(purl), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(purl), 0.0f);
    GtkWidget* dock_btn = gtk_button_new_with_label("OPEN IN TAB");
    gtk_style_context_add_class(gtk_widget_get_style_context(dock_btn), "plain-btn");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbar), purl, 1, 1, 4);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(pbar), dock_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbox), pbar, 0, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbox), reinterpret_cast<GtkWidget*>(popup_wv), 1, 1, 0);

    struct PopupData { BrowserApp* app; GtkWidget* win; GtkWidget* bar; WebKitWebView* wv; GtkWidget* url_lbl; };
    auto* pd = new PopupData{app, pwin, pbar, popup_wv, purl};
    prowseir_signal_connect(popup_wv, "enter-fullscreen", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) -> gboolean {
        auto* p = static_cast<PopupData*>(d);
        if (p->bar) gtk_widget_hide(p->bar);
        gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(p->win));
        return 0;
    }), pd);
    prowseir_signal_connect(popup_wv, "leave-fullscreen", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) -> gboolean {
        auto* p = static_cast<PopupData*>(d);
        gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(p->win));
        if (p->bar) gtk_widget_show(p->bar);
        return 0;
    }), pd);
    prowseir_signal_connect(dock_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* p = static_cast<PopupData*>(d);
        const gchar* u = webkit_web_view_get_uri(p->wv);
        if (u && *u) p->app->open_tab(u, true);
        gtk_widget_destroy(p->win);
    }), pd);
    prowseir_signal_connect(popup_wv, "ready-to-show", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) {
        gtk_widget_show_all(static_cast<PopupData*>(d)->win);
    }), pd);
    prowseir_signal_connect(popup_wv, "close", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) {
        gtk_widget_destroy(static_cast<PopupData*>(d)->win);
    }), pd);
    prowseir_signal_connect(popup_wv, "notify::title", reinterpret_cast<GCallback>(+[](GObject* obj, void*, gpointer d) {
        auto* p = static_cast<PopupData*>(d);
        const gchar* t = webkit_web_view_get_title(reinterpret_cast<WebKitWebView*>(obj));
        if (t && *t) gtk_window_set_title(reinterpret_cast<GtkWindow*>(p->win), (std::string(t) + " — PROWSEIR POP-UP").c_str());
        const gchar* u = webkit_web_view_get_uri(reinterpret_cast<WebKitWebView*>(obj));
        if (u && *u) gtk_label_set_text(reinterpret_cast<GtkLabel*>(p->url_lbl), u);
    }), pd);
    g_signal_connect_data(pwin, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
                          pd, +[](gpointer d, void*) { delete static_cast<PopupData*>(d); }, 0);
    gtk_widget_show_all(pwin);
    return reinterpret_cast<GtkWidget*>(popup_wv);
}

void BrowserApp::on_privacy_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_privacy_panel();
}

void BrowserApp::on_cmd_btn_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (gtk_widget_is_visible(app->cmd_bar_)) app->close_command_prompt();
    else app->open_command_prompt();
}

void BrowserApp::on_url_activate(GtkEntry* entry, gpointer data) {
    const gchar* txt = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->navigate_active(txt ? txt : "");
}

void BrowserApp::on_cmd_activate(GtkEntry* entry, gpointer data) {
    const gchar* txt = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->execute_command(txt ? txt : "");
}

gboolean BrowserApp::on_cmd_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    guint keyval = 0;
    gdk_event_get_keyval(event, &keyval);
    if (keyval == GDK_KEY_Escape) { static_cast<BrowserApp*>(data)->close_command_prompt(); return 1; }
    return 0;
}

void BrowserApp::on_find_changed(GtkEntry* entry, gpointer data) {
    const gchar* t = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->find_in_page(t ? t : "", true, false);
}

gboolean BrowserApp::on_find_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint keyval = 0;
    gdk_event_get_keyval(event, &keyval);
    if (keyval == GDK_KEY_Escape) { app->close_find_bar(); return 1; }
    if (keyval == GDK_KEY_Return) {
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        if (app->current_tab_ && app->current_tab_->web_view && t && *t) {
            WebKitFindController* fc = webkit_web_view_get_find_controller(app->current_tab_->web_view);
            if (fc) webkit_find_controller_search_next(fc);
        }
        return 1;
    }
    return 0;
}

void BrowserApp::on_script_message(WebKitUserContentManager* manager, WebKitJavascriptResult* res, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!res) return;
    JSCValue* val = webkit_javascript_result_get_js_value(res);
    if (!val || !jsc_value_is_string(val)) return;
    gchar* s = jsc_value_to_string(val);
    std::string msg = s ? s : "";
    if (s) g_free(s);

    if (msg.size() > 24 * 1024 * 1024) return;
    BrowserTab* sender = nullptr;
    for (auto& tab : app->tabs_) if(tab->content_manager == manager) {sender=tab.get();break;}
    if (!sender || !sender->web_view) return;
    const char* source = webkit_web_view_get_uri(sender->web_view);
    std::string source_uri = source ? source : "";
    const std::string prefix = "@internal:" + app->config_.bridge_token + ":";
    const std::string src_origin = origin_of_url(source_uri);
    const std::string allowed_proj_origin = origin_of_url(
        app->account_.api_origin.empty() ? "https://prowseir.prowseir.workers.dev" : app->account_.api_origin);
    bool trusted = msg.rfind(prefix,0)==0 && source_uri.rfind("prowseir://",0)==0;
    if (trusted) msg.erase(0,prefix.size());
    else if (msg == "open_cmd") { if(app->config_.vim_mode_enabled) app->open_command_prompt(); return; }
    else if (msg == "media_fs:enter") {
        if (app->config_.auto_fullscreen_videos && sender == app->current_tab_ && !app->split_tab_ && source_uri.rfind("prowseir://", 0) != 0) {
            app->enter_media_fullscreen(sender->web_view, true);
        }
        return;
    } else if (msg == "media_fs:exit") {
        if (sender == app->current_tab_ && app->is_auto_media_fullscreen_) app->leave_media_fullscreen(false);
        return;
    }
    else if (msg.rfind("resources:",0)==0) { if(msg.size()>4106)return; }
    else if (msg.rfind("ext_install:",0)==0) {
        if(msg.size()>1024*1024 || !parse_web_address(source_uri).valid || source_uri.rfind("https://",0)!=0)return;
    } else if (msg.rfind("theme_install:",0)==0) {
        if(msg.size()>65536 || !parse_web_address(source_uri).valid || source_uri.rfind("https://",0)!=0)return;
    } else if (msg.rfind("account_sync:", 0) == 0 || msg == "account_signout:") {
        if (src_origin.empty() || src_origin != allowed_proj_origin || msg.size() > 8192) return;
    } else return;
    if (trusted && (msg == "tor_retry" || msg == "tor_direct")) {
        std::string target=sender->pending_tor_url;
        if(target.empty())return;
        if(msg=="tor_retry") {
            auto st=app->tor_.ensure_tor_ready(app->config_.tor_socks_port);
            if(!st.running){app->show_status_toast(st.message);return;}
            app->active_tor_proxy_uri_=st.proxy_uri;
        } else if(app->config_.tor_whole_browser) app->toggle_tor_whole_browser();
        sender->pending_tor_url.clear(); sender->uri=target;
        app->rebuild_tab_webview(sender,true,msg=="tor_retry");
        return;
    }

    if (msg == "open_cmd") {
        if (app->config_.vim_mode_enabled) app->open_command_prompt();
    } else if (msg == "devtools" || msg == "cfg_devtools") {
        app->execute_command("devtools");
    } else if (msg == "share_url") {
        app->share_current_url();
    } else if (msg == "check_updates") {
        app->check_for_updates_now();
    } else if (msg == "new_tab:") {
        app->open_tab("prowseir://home/", true);
    } else if (msg == "dup_tab:") {
        app->duplicate_current_tab();
    } else if (msg == "mute_tab:") {
        app->toggle_mute_current_tab();
    } else if (msg == "reader_toggle:") {
        app->toggle_reader_mode();
    } else if (msg == "print_page:") {
        app->print_current_page();
    } else if (msg == "find_open:") {
        app->open_find_bar();
    } else if (msg == "dl_clear_done:") {
        app->downloads_.erase(
            std::remove_if(app->downloads_.begin(), app->downloads_.end(),
                           [](const DownloadItemInfo& d) { return d.status != "downloading"; }),
            app->downloads_.end());
        app->update_downloads_button();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://downloads", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://downloads/");
    } else if (msg == "dl_open_dir:") {
        app->show_status_toast("Downloads folder: " + platform::downloads_dir().string(), 7500);
    } else if (msg.rfind("site_save:", 0) == 0) {
        std::string host = trim_ws(msg.substr(10));
        if (!host.empty()) {
            app->privacy_.save_site_data(host, "{}");
            if (app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=privacy");
            app->show_status_toast("SAVED SITE DATA ALLOWLIST -> " + host);
        }
    } else if (msg.rfind("site_remove:", 0) == 0) {
        std::string host = trim_ws(msg.substr(12));
        app->privacy_.remove_saved_site(host);
        if (app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=privacy");
        app->show_status_toast("REMOVED SAVED SITE -> " + host);
    } else if (msg == "site_clear_all:") {
        size_t n = app->privacy_.clear_all_saved_sites();
        if (app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=privacy");
        app->show_status_toast("CLEARED " + std::to_string(n) + " SAVED SITES");
    } else if (msg == "history_clear:") {
        app->privacy_.clear_history();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://history", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://history/");
        app->show_status_toast("HISTORY CLEARED");
    } else if (msg.rfind("account_sync:", 0) == 0) {
        std::string payload = msg.substr(13);
        std::string u = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "username")));
        std::string tok = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "token")));
        std::string orig = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "api_origin")));
        int karma = extract_json_int_field(payload, "karma", app->account_.karma);
        if (!u.empty() && !tok.empty()) {
            app->account_.username = u;
            app->account_.token = tok;
            app->account_.karma = karma;
            if (!orig.empty() && orig.rfind("https://", 0) == 0) app->account_.api_origin = orig;
            save_account_session(app->account_, UserConfig::data_root_dir());
            app->sync_theme_to_webviews();
            app->sync_account_to_project_origins();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://account", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://account/");
            else if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=account");
            app->show_status_toast("SIGNED IN UNIFIED ACCOUNT -> @" + app->account_.username, 6000);
        }
    } else if (msg == "account_signout:") {
        app->account_ = AccountSession{};
        clear_account_session(UserConfig::data_root_dir());
        for (const auto& t : app->tabs_) {
            if (!t->web_view) continue;
            const char* wu = webkit_web_view_get_uri(t->web_view);
            std::string wo = wu ? origin_of_url(wu) : "";
            if (wo == allowed_proj_origin || (wu && std::string(wu).rfind("prowseir://", 0) == 0)) {
                webkit_web_view_evaluate_javascript(
                    t->web_view,
                    "try{localStorage.removeItem('prowseir_comm_token');window.__PROWSEIR_ACCOUNT__={signedIn:false,username:'',karma:0};}catch(_){}",
                    -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            }
        }
        app->sync_theme_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://account", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://account/");
        else if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=account");
        app->show_status_toast("SIGNED OUT OF UNIFIED ACCOUNT");
    } else if (msg.rfind("cfg_auto_update:", 0) == 0) {
        app->config_.auto_update_enabled = (msg.substr(16) == "1");
        app->config_.save();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("AUTO-UPDATE LAUNCHER -> ") + (app->config_.auto_update_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_strict_trk:", 0) == 0) {
        app->config_.strict_tracker_block_on_start = (msg.substr(15) == "1");
        app->config_.save();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=privacy");
        app->show_status_toast(std::string("STRICT 3P TRACKER BLOCK -> ") + (app->config_.strict_tracker_block_on_start ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_hardware:",0)==0) {
        app->config_.hardware_acceleration=msg.substr(13)=="1";app->config_.save();
        app->sync_media_settings_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("HARDWARE ACCELERATION -> ") + (app->config_.hardware_acceleration ? "ON" : "OFF (default)"));
    } else if (msg.rfind("cfg_cleantrack:",0)==0) {
        app->config_.strip_tracking_params=msg.substr(15)=="1";app->config_.save();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/?tab=privacy");
        app->show_status_toast(std::string("STRIP TRACKING PARAMS -> ") + (app->config_.strip_tracking_params ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_autofs:", 0) == 0) {
        app->config_.auto_fullscreen_videos = (msg.substr(11) == "1");
        app->config_.save();
        app->rebuild_user_scripts();
        app->sync_media_settings_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (app->config_.auto_fullscreen_videos ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_smooth_media:", 0) == 0) {
        app->config_.smooth_media_playback = (msg.substr(17) == "1");
        app->config_.save();
        app->rebuild_user_scripts();
        app->sync_media_settings_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (app->config_.smooth_media_playback ? "ON (GPU video & MSE enabled)" : "OFF"));
    } else if (msg == "cfg_theme:cycle") {
        app->cycle_theme();
    } else if (msg.rfind("cfg_theme:", 0) == 0) {
        app->set_theme(msg.substr(10));
    } else if (msg.rfind("theme_import:", 0) == 0 || msg.rfind("theme_install:", 0) == 0) {
        const size_t off = (msg.rfind("theme_install:", 0) == 0) ? 14 : 13;
        if (app->config_.import_shared_theme(msg.substr(off), true)) {
            app->set_theme("custom");
            app->show_status_toast("SHARED THEME APPLIED LIVE -> " + app->config_.custom_theme_label, 6000);
        } else {
            app->show_status_toast("Invalid shared theme code or .ptheme format.");
        }
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        app->config_.search_engine = msg.substr(11);
        app->config_.save();
        app->show_status_toast("DEFAULT SEARCH ENGINE -> " + app->config_.search_engine);
    } else if (msg.rfind("cfg_popups:", 0) == 0) {
        app->config_.allow_popups = (msg.substr(11) == "1");
        app->config_.save();
        app->sync_popup_setting_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("POP-UP WINDOWS -> ") + (app->config_.allow_popups ? "ALLOWED" : "BLOCKED"));
    } else if (msg.rfind("cfg_zoom:", 0) == 0) {
        try {
            double pct = std::stod(msg.substr(9));
            app->config_.default_zoom = std::clamp(pct / 100.0, 0.5, 2.5);
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            app->show_status_toast("DEFAULT ZOOM -> " + std::to_string(static_cast<int>(pct)) + "%");
        } catch (...) {}
    } else if (msg.rfind("cfg_homepage:", 0) == 0) {
        std::string hp = trim_ws(msg.substr(13));
        if (!hp.empty()) { app->config_.homepage = hp; app->config_.save(); app->show_status_toast("HOMEPAGE SAVED -> " + hp); }
    } else if (msg.rfind("cfg_store_url:", 0) == 0) {
        std::string u = trim_ws(msg.substr(14));
        if (!u.empty()) {
            app->config_.extensions_store_url = u;
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            app->show_status_toast("EXTENSIONS STORE URL SAVED -> " + u);
        }
    } else if (msg.rfind("cfg_forum_url:", 0) == 0) {
        std::string u = trim_ws(msg.substr(14));
        if (!u.empty()) {
            app->config_.forum_url = u;
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            app->show_status_toast("FORUM URL SAVED -> " + u);
        }
    } else if (msg.rfind("cfg_tor_port:", 0) == 0) {
        try {
            int p = std::stoi(trim_ws(msg.substr(13)));
            if (p > 0 && p <= 65535) {
                app->config_.tor_socks_port = p;
                app->config_.save();

                if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
                    app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
                app->show_status_toast("TOR SOCKS5 PORT SAVED -> " + std::to_string(p));
            }
        } catch (...) {}
    } else if (msg.rfind("cfg_vim_mode:", 0) == 0) {
        app->config_.vim_mode_enabled = (msg.substr(13) == "1");
        app->config_.save();
        if (app->cmd_toggle_btn_) {
            if (app->config_.vim_mode_enabled) gtk_widget_show(app->cmd_toggle_btn_);
            else { gtk_widget_hide(app->cmd_toggle_btn_); app->close_command_prompt(); }
        }
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast(std::string("VIM ':' MODE -> ") + (app->config_.vim_mode_enabled ? "ON (press : to open command bar)" : "OFF (DEFAULT)"));
    } else if (msg == "cfg_export") {
        app->show_status_toast("CONFIG EXPORTED -> " + app->config_.export_config_to_file(), 8000);
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        if(!save_notes_store_json(msg.substr(11)))app->show_status_toast("Notes save failed");
    } else if (msg.rfind("notes_save:", 0) == 0) {
        std::string saved = handle_notes_save_file_message(msg.substr(11));
        if (!saved.empty()) app->show_status_toast("SAVED NOTE FILE -> " + saved, 8000);
    } else if (msg.rfind("cfg_import:", 0) == 0) {
        app->config_.import_config_text(msg.substr(11));
        app->config_.save();
        if (app->cmd_toggle_btn_) {
            if (app->config_.vim_mode_enabled) gtk_widget_show(app->cmd_toggle_btn_);
            else { gtk_widget_hide(app->cmd_toggle_btn_); app->close_command_prompt(); }
        }
        app->apply_theme_css();
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        app->sync_popup_setting_to_webviews();
        app->sync_media_settings_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        app->show_status_toast("CONFIG IMPORTED & APPLIED LIVE!");
    } else if (msg == "split_toggle") {
        app->toggle_split_screen();
    } else if (msg.rfind("ext_install:", 0) == 0) {
        ProwseirExtension incoming = ExtensionsManager::parse_json_payload(msg.substr(12));
        if (!incoming.name.empty() || !incoming.id.empty()) app->prompt_install_extension(incoming);
    } else if (msg.rfind("ext_save:", 0) == 0) {
        ProwseirExtension updated = ExtensionsManager::parse_json_payload(msg.substr(9));
        if (!updated.id.empty() || !updated.name.empty()) {
            ProwseirExtension saved = app->extensions_.install_or_update(updated);
        if(saved.id.empty()){app->show_status_toast("Extension save failed");return;}
            app->rebuild_user_scripts();
            app->apply_extension_live_to_all_tabs(saved);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
            app->show_status_toast("EXTENSION UPDATED LIVE: " + saved.name);
        }
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        if (const ProwseirExtension* ex = app->extensions_.find(id)) {
            if(!app->extensions_.set_enabled(id, !ex->enabled)){app->show_status_toast("Extension save failed");return;}
            app->rebuild_user_scripts();
            if (const ProwseirExtension* up = app->extensions_.find(id)) app->apply_extension_live_to_all_tabs(*up);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        if (app->extensions_.remove(id)) {
            app->rebuild_user_scripts();
            app->remove_extension_live_from_all_tabs(id);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
            app->show_status_toast("REMOVED EXTENSION LIVE: " + id);
        }
    } else if (msg == "priv_isolate_toggle") {
        app->toggle_tab_isolation_mode();
    } else if (msg == "priv_new_iso_tab") {
        app->open_tab("prowseir://home/", true, true, false);
        app->show_status_toast("OPENED NEW ISOLATED TAB [ISO]");
    } else if (msg == "priv_tor_browser_toggle") {
        app->toggle_tor_whole_browser();
    } else if (msg == "priv_new_tor_tab") {
        app->open_tab("prowseir://home/", true, true, true);
        app->show_status_toast("OPENED NEW TOR TAB [TOR]");
    } else if (msg == "priv_js_toggle") {
        app->toggle_js_blocker();
    } else if (msg.rfind("priv_scale:", 0) == 0) {
        try {
            double pct = std::stod(msg.substr(11));
            app->set_window_scale(pct / 100.0, true);
        } catch (...) {}
    } else if (msg == "bm_export") {
        app->export_bookmarks();
    } else if (msg.rfind("bm_del_page:", 0) == 0) {
        std::string url = msg.substr(12);
        app->bookmarks_.remove_page(url);
        app->update_bookmark_button();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://bookmarks", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "prowseir://bookmarks/");
        }
        app->show_status_toast("DELETED BOOKMARK: " + url);
    } else if (msg.rfind("resources:", 0) == 0) {
        std::vector<std::string> hosts;
        std::stringstream ss(msg.substr(10));
        std::string item;
        while (std::getline(ss, item, ',')) {
            if(hosts.size()==64)break;
            if(!item.empty() && item.size()<=253 && item.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")==std::string::npos) hosts.push_back(item);
        }
        if (!hosts.empty()) {
            app->privacy_.observe_third_party_hosts(hosts);
            app->update_privacy_badge();
        }
    }
}

void BrowserApp::on_load_changed(WebKitWebView* view, WebKitLoadEvent ev, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    BrowserTab* tab = nullptr;
    for (const auto& t : app->tabs_) if (t->web_view == view) { tab = t.get(); break; }
    if (!tab) return;

    const gchar* cur_uri = webkit_web_view_get_uri(view);
    if (ev == WEBKIT_LOAD_COMMITTED && app->is_auto_media_fullscreen_ && view == app->fullscreen_view_) {
        app->leave_media_fullscreen(false);
    }
    if (cur_uri && *cur_uri && std::string(cur_uri) != "about:blank") {
        tab->uri = cur_uri;
        app->apply_js_policy_for_tab(tab);
        if (ev == WEBKIT_LOAD_COMMITTED) {
            if (!app->config_.tor_whole_browser && !tab->isolated && !tab->tor_enabled) {
                app->privacy_.record_history(tab->uri);
            }
            if (app->privacy_.is_site_saved(tab->uri)) {
                std::string restore_js = app->privacy_.build_site_storage_restore_script(tab->uri);
                if (!restore_js.empty()) {
                    webkit_web_view_evaluate_javascript(view, restore_js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                }
            }
            app->sync_account_to_project_origins(view);
        }
    }
    if (tab == app->current_tab_) {
        if (ev == WEBKIT_LOAD_STARTED) {
            app->page_is_loading_ = true;
            gtk_widget_show(app->load_bar_);
            gtk_progress_bar_set_fraction(reinterpret_cast<GtkProgressBar*>(app->load_bar_), 0.15);
        } else if (ev == WEBKIT_LOAD_FINISHED) {
            app->page_is_loading_ = false;
            gtk_widget_hide(app->load_bar_);
            app->update_privacy_badge();
            app->sync_account_to_project_origins(view);
        }
        if (!gtk_widget_has_focus(app->url_entry_)) {
            gtk_entry_set_text(reinterpret_cast<GtkEntry*>(app->url_entry_), tab->uri.c_str());
        }
        app->update_nav_buttons();
        app->update_security_badge();
        app->update_bookmark_button();
    }
}

void BrowserApp::on_title_notify(GObject* obj, void*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    auto* view = reinterpret_cast<WebKitWebView*>(obj);
    const gchar* title = webkit_web_view_get_title(view);
    if (!title || !*title) return;
    for (const auto& t : app->tabs_) {
        if (t->web_view == view) {
            t->title = title;
            app->update_tab_label(t.get());
            if (t.get() == app->current_tab_) {
                gtk_window_set_title(reinterpret_cast<GtkWindow*>(app->window_),
                                     (t->title + " \xE2\x80\x94 HOR EYE US").c_str());
            }
            if (t.get() == app->split_tab_ && app->split_title_lbl_) {
                gtk_label_set_text(reinterpret_cast<GtkLabel*>(app->split_title_lbl_), ("SPLIT: " + t->title).c_str());
            }
            break;
        }
    }
}

void BrowserApp::on_progress_notify(GObject* obj, void*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    auto* view = reinterpret_cast<WebKitWebView*>(obj);
    if (!app->current_tab_ || app->current_tab_->web_view != view) return;
    double p = webkit_web_view_get_estimated_load_progress(view);
    if (p > 0.0 && p < 1.0) {
        gtk_widget_show(app->load_bar_);
        gtk_progress_bar_set_fraction(reinterpret_cast<GtkProgressBar*>(app->load_bar_), p);
    } else {
        gtk_widget_hide(app->load_bar_);
    }
}

gboolean BrowserApp::on_decide_policy(WebKitWebView* view,
                                      WebKitPolicyDecision* decision,
                                      WebKitPolicyDecisionType type,
                                      gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        auto* resp = reinterpret_cast<WebKitResponsePolicyDecision*>(decision);
        if (!webkit_response_policy_decision_is_mime_type_supported(resp)) {
            webkit_policy_decision_download(decision);
            return 1;
        }
        return 0;
    }
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
        type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return 0;
    auto* nav = reinterpret_cast<WebKitNavigationPolicyDecision*>(decision);
    WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(nav);
    if (!action) return 0;
    WebKitURIRequest* req = webkit_navigation_action_get_request(action);
    if (!req) return 0;
    const gchar* uri_c = webkit_uri_request_get_uri(req);
    if (!uri_c) return 0;
    std::string uri = uri_c;

    if (uri == "about:home" || uri == "about:bookmarks") {
        webkit_policy_decision_ignore(decision);
        for (const auto& t : app->tabs_) if (t->web_view == view) { app->load_uri_in_tab(t.get(), uri); return 1; }
        return 1;
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        if (app->config_.allow_popups) {
            webkit_policy_decision_use(decision);
            return 1;
        }
        webkit_policy_decision_ignore(decision);
        bool inherit_tor = false, inherit_iso = false;
        for (const auto& t : app->tabs_) {
            if (t->web_view == view) { inherit_tor = t->tor_enabled; inherit_iso = t->isolated; break; }
        }
        app->open_tab(uri, true, inherit_iso, inherit_tor);
        return 1;
    }
    return 0;
}

gboolean BrowserApp::on_enter_fullscreen(WebKitWebView* view, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    app->enter_media_fullscreen(view, false);
    return 0;
}

gboolean BrowserApp::on_leave_fullscreen(WebKitWebView*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    app->leave_media_fullscreen(false);
    return 0;
}

gboolean BrowserApp::on_load_failed(WebKitWebView* view, WebKitLoadEvent,
                                    const gchar* failing_uri, GError* error, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    std::string uri = failing_uri ? failing_uri : "";
    std::string msg = (error && error->message) ? error->message : "Load failed";
    if (msg.find("Load request cancelled") != std::string::npos) return 0;

    for(auto& tab:app->tabs_) if(tab->web_view==view && (tab->tor_enabled || app->config_.tor_whole_browser) && uri.rfind("prowseir://",0)!=0) {
        tab->pending_tor_url=uri;app->load_uri_in_tab(tab.get(),"prowseir://tor-blocked/");return 1;
    }
    ThemePalette pal = app->config_.palette();
    std::ostringstream html;
    html << "<!doctype html><html><head><meta charset='utf-8'><title>Load Error</title>"
         << "<style>body{background:" << pal.bg << ";color:" << pal.fg << ";font-family:monospace;padding:36px;max-width:760px;margin:0 auto;}"
         << ".top{display:flex;justify-content:space-between;align-items:flex-end;flex-wrap:wrap;gap:12px;border-bottom:2px solid " << pal.strong << ";padding-bottom:8px;margin-bottom:14px;}"
         << ".creator-arch{display:block;image-rendering:pixelated;}"
         << "h1{color:" << pal.danger << ";margin:0;}"
         << "code{color:" << pal.accent << ";} a{color:" << pal.ok << ";}</style></head><body>"
         << "<div class='top'><h1>PAGE FAILED TO LOAD</h1>" << build_creator_arch_svg(pal.fg) << "</div>"
         << "<p>URL: <code>" << html_escape(uri) << "</code></p>"
         << "<p>Reason: " << html_escape(msg) << "</p>"
         << "<p><a href='prowseir://home/'>Return to Home</a></p>"
         << "</body></html>";
    webkit_web_view_load_html(view, html.str().c_str(), uri.c_str());
    app->show_status_toast("LOAD ERROR: " + msg);
    return 1;
}

void BrowserApp::on_prowseir_scheme(WebKitURISchemeRequest* request, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    const gchar* raw_uri = webkit_uri_scheme_request_get_uri(request);
    std::string uri = raw_uri ? raw_uri : "prowseir://home/";
    size_t q = uri.find_first_of("?#");
    std::string clean = (q == std::string::npos) ? uri : uri.substr(0, q);
    std::string rest = (clean.rfind("prowseir://", 0) == 0) ? clean.substr(11) : clean;
    size_t slash = rest.find('/');
    std::string host = (slash == std::string::npos) ? rest : rest.substr(0, slash);

    if (host == "tor-blocked") {
        finish_scheme_with_string(request, build_tor_blocked_page_html(app->config_), "text/html; charset=utf-8"); return;
    }
    if (host == "home" || host.empty()) {
        std::string html = build_home_page_html(app->bookmarks_, app->config_, &app->privacy_, app->account_);
        finish_scheme_with_string(request, html, "text/html; charset=utf-8");
        return;
    }
    if (host == "logo") {
        fs::path exe = platform::executable_dir();
        for (const fs::path& p : {
                 exe / "assets/horeyeus-mark.svg",
                 fs::path("assets/horeyeus-mark.svg"),
                 exe / "assets/prowseir.svg",
                 fs::path("assets/prowseir.svg")}) {
            std::error_code ec;
            if (fs::exists(p, ec)) {
                std::ifstream in(p, std::ios::binary);
                std::ostringstream ss; ss << in.rdbuf();
                finish_scheme_with_string(request, ss.str(), "image/svg+xml");
                return;
            }
        }
        finish_scheme_with_string(request, "", "image/svg+xml");
        return;
    }
    if (host == "creator") {
        finish_scheme_with_string(request, build_creator_arch_svg(app->config_.palette().fg), "image/svg+xml");
        return;
    }
    if (host == "bookmarks") {
        finish_scheme_with_string(request, build_bookmarks_page_html(app->bookmarks_, app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "downloads") {
        finish_scheme_with_string(request, build_downloads_page_html(app->downloads_, app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "history") {
        finish_scheme_with_string(request, build_history_page_html(app->privacy_.history(), app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "account") {
        finish_scheme_with_string(request, build_account_page_html(app->account_, app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "notes") {
        finish_scheme_with_string(request, build_notes_page_html(app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        if (uri.find("tab=privacy") != std::string::npos) tab = "privacy";
        else if (uri.find("tab=account") != std::string::npos) tab = "account";
        else if (uri.find("tab=themes") != std::string::npos) tab = "themes";
        else if (uri.find("tab=extensions") != std::string::npos) tab = "extensions";
        else if (uri.find("tab=advanced") != std::string::npos) tab = "advanced";
        finish_scheme_with_string(
            request,
            build_settings_page_html(app->config_, app->extensions_, tab, &app->privacy_, app->account_),
            "text/html; charset=utf-8");
        return;
    }
    finish_scheme_with_string(request, "<h1>Unknown prowseir:// page</h1>", "text/html; charset=utf-8");
}

} // namespace prowseir
