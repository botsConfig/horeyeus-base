#include "browser_ui.hpp"

#include "builtin_pages.hpp"
#include "js_payloads.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

namespace prowseir {

namespace {

std::string build_theme_css(const UserConfig& cfg) {
    const ThemePalette pal = cfg.palette();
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
    const std::string& danger = pal.danger;

    std::ostringstream css;
    css << "* { font-family: 'JetBrains Mono', 'DejaVu Sans Mono', monospace; font-size: 13px; border-radius: 0px; box-shadow: none; text-shadow: none; }\n"
        << "window, #prowseir-window { background-color: " << bg << "; color: " << fg << "; }\n"
        << "#tab-bar { background-color: " << bg << "; border-bottom: 1px solid " << border << "; padding: 2px 4px 0px 4px; }\n"
        << ".tab-item { background-color: " << bar << "; border: 1px solid " << border << "; border-bottom: none; margin-right: 3px; }\n"
        << ".tab-item.tab-active { background-color: " << bg << "; border: 1px solid " << strong << "; border-top: 3px solid " << accent << "; border-bottom: none; }\n"
        << ".tab-item.tab-split { background-color: " << card << "; border: 1px solid " << ok << "; border-top: 3px solid " << ok << "; border-bottom: none; }\n"
        << "#split-bar { background-color: " << bar << "; border-bottom: 1px solid " << ok << "; border-left: 2px solid " << accent << "; padding: 3px 6px; }\n"
        << "#split-title { color: " << ok << "; font-weight: bold; font-size: 12px; }\n"
        << "#split-container { border-left: 2px solid " << accent << "; background-color: " << bg << "; }\n"
        << "#ext-dialog { background-color: " << panel << "; color: " << fg << "; padding: 14px; border: 2px solid " << accent << "; }\n"
        << ".tab-btn { background-color: transparent; background-image: none; color: " << muted << "; border: none; padding: 5px 8px; min-height: 24px; }\n"
        << ".tab-item.tab-active .tab-btn { color: " << fg << "; font-weight: bold; }\n"
        << ".tab-btn:hover { color: " << fg << "; }\n"
        << ".tab-close { background-color: transparent; background-image: none; color: " << muted << "; border: none; padding: 2px 6px; min-width: 20px; min-height: 20px; }\n"
        << ".tab-close:hover { background-color: " << danger << "; color: #FFFFFF; }\n"
        << "#home-bar { background-color: " << bar << "; border-bottom: 2px solid " << strong << "; padding: 5px 6px; }\n"
        << ".plain-btn { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: 4px 9px; min-height: 26px; font-weight: bold; }\n"
        << ".plain-btn:hover { background-color: " << strong << "; color: " << bg << "; border-color: " << strong << "; }\n"
        << ".plain-btn:disabled { color: " << border << "; border-color: " << border << "; }\n"
        << ".bm-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "#sec-badge { font-size: 11px; font-weight: bold; padding: 3px 7px; border: 1px solid " << border << "; background-color: " << bg << "; color: " << muted << "; }\n"
        << ".sec-https { color: " << ok << "; border-color: " << ok << "; }\n"
        << ".sec-local { color: " << accent << "; border-color: " << accent << "; }\n"
        << ".sec-http { color: " << danger << "; border-color: " << danger << "; }\n"
        << "#url-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: 2px solid " << border << "; padding: 4px 10px; min-height: 26px; }\n"
        << "#url-entry:focus { border-color: " << accent << "; }\n"
        << "#privacy-btn { color: " << ok << "; border: 1px solid " << ok << "; background-color: " << bg << "; background-image: none; padding: 3px 8px; font-size: 11px; font-weight: bold; }\n"
        << "#privacy-btn:hover, #privacy-btn.panel-active { background-color: " << ok << "; color: #000000; }\n"
        << "#load-bar trough { background-color: " << bg << "; min-height: 3px; border: none; }\n"
        << "#load-bar progress { background-color: " << accent << "; min-height: 3px; }\n"
        << "#privacy-panel { background-color: " << panel << "; border-left: 2px solid " << strong << "; padding: 10px; }\n"
        << "#privacy-header { border-bottom: 2px solid " << accent << "; padding-bottom: 6px; margin-bottom: 6px; }\n"
        << ".panel-title { color: " << accent << "; font-weight: bold; font-size: 13px; }\n"
        << ".panel-summary { color: " << fg << "; background-color: " << card << "; border: 1px solid " << border << "; padding: 8px; font-size: 12px; }\n"
        << ".panel-meta { color: " << muted << "; font-size: 12px; }\n"
        << ".theme-pill { background-color: " << card << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: 4px 8px; font-size: 11px; font-weight: bold; }\n"
        << ".theme-pill:hover, .theme-pill.theme-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "#find-bar { background-color: " << bar << "; border-top: 1px solid " << strong << "; padding: 4px 8px; }\n"
        << "#find-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: 3px 8px; }\n"
        << "#cmd-bar { background-color: " << bg << "; border-top: 2px solid " << accent << "; padding: 4px 8px; }\n"
        << "#cmd-prefix { color: " << accent << "; font-weight: bold; font-size: 15px; padding-right: 4px; }\n"
        << "#cmd-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: none; padding: 2px 4px; font-weight: bold; }\n"
        << "#cmd-hint { color: " << muted << "; font-size: 11px; }\n"
        << "#toast-bar { background-color: " << accent << "; border-top: 1px solid " << strong << "; padding: 4px 10px; }\n"
        << "#toast-lbl { color: " << accent_fg << "; font-weight: bold; font-size: 12px; }\n"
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

std::string normalize_user_input(const std::string& raw, const UserConfig& cfg) {
    std::string s = trim_ws(raw);
    if (s.empty() || s == "about:home") return "prowseir://home/";
    if (s == "about:bookmarks") return "prowseir://bookmarks/";
    if (s == "about:settings" || s == "prowseir://settings") return "prowseir://settings/";
    if (s == "about:extensions" || s == "prowseir://extensions") return "prowseir://extensions/";
    if (s == "about:notes" || s == "prowseir://notes") return "prowseir://notes/";

    // Smart omnibox bangs (?w, ?s, ?b, ?ddg)
    if (s.rfind("?w ", 0) == 0) return "https://en.wikipedia.org/w/index.php?search=" + url_encode(s.substr(3));
    if (s.rfind("?s ", 0) == 0) return "https://scholar.google.com/scholar?q=" + url_encode(s.substr(3));
    if (s.rfind("?b ", 0) == 0) return "https://search.brave.com/search?q=" + url_encode(s.substr(3));
    if (s.rfind("?ddg ", 0) == 0) return "https://duckduckgo.com/?q=" + url_encode(s.substr(5));

    if (s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0 ||
        s.rfind("file://", 0) == 0 || s.rfind("prowseir://", 0) == 0 ||
        s.rfind("about:", 0) == 0) {
        return s;
    }
    if (s[0] == '/' && fs::exists(s)) return "file://" + s;
    if (s.find('.') != std::string::npos && s.find(' ') == std::string::npos) {
        return "https://" + s;
    }
    return cfg.search_url_for(url_encode(s));
}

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
    gtk_label_set_line_wrap_mode(reinterpret_cast<GtkLabel*>(l), 2 /* PANGO_WRAP_WORD_CHAR */);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(l), max_chars);
    return l;
}

} // namespace

BrowserApp::BrowserApp(PrivacyManager& privacy,
                       BookmarkManager& bookmarks,
                       UserConfig& config)
    : privacy_(privacy), bookmarks_(bookmarks), config_(config) {}

BrowserApp::~BrowserApp() {
    if (css_provider_) { g_object_unref(css_provider_); css_provider_ = nullptr; }
    if (ucm_) { g_object_unref(ucm_); ucm_ = nullptr; }
    if (web_ctx_) { g_object_unref(web_ctx_); web_ctx_ = nullptr; }
    if (wdm_) { g_object_unref(wdm_); wdm_ = nullptr; }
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
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) Prowseir/1.0.0 (Base; Theme/" +
           config_.theme_name() + ")";
}

void BrowserApp::sync_theme_to_webviews() {
    std::string ua = build_user_agent();
    std::string tname = config_.theme_name();
    std::string js =
        "(function(){try{"
        "window.__PROWSEIR_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__PROWSEIR_THEME__=" + ExtensionsManager::js_string_literal(tname) + ";"
        "window.__PROWSEIR_BROWSER__=Object.assign(window.__PROWSEIR_BROWSER__||{},{product:'Prowseir',tier:'Base',version:'1.0.0',theme:window.__PROWSEIR_THEME__});"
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

void BrowserApp::rebuild_user_scripts() {
    if (!ucm_) return;
    webkit_user_content_manager_remove_all_scripts(ucm_);

    WebKitUserScript* boot = webkit_user_script_new(
        kBootUserScript,
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        nullptr, nullptr);
    webkit_user_content_manager_add_script(ucm_, boot);
    webkit_user_script_unref(boot);

    std::string theme_boot =
        "(function(){window.__PROWSEIR_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__PROWSEIR_THEME__=" + ExtensionsManager::js_string_literal(config_.theme_name()) + ";"
        "window.__PROWSEIR_BROWSER__={product:'Prowseir',tier:'Base',version:'1.0.0',theme:window.__PROWSEIR_THEME__,bridge:true};})();";
    WebKitUserScript* tscript = webkit_user_script_new(
        theme_boot.c_str(),
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        nullptr, nullptr);
    webkit_user_content_manager_add_script(ucm_, tscript);
    webkit_user_script_unref(tscript);

    std::string ext_bundle = extensions_.build_all_active_script();
    if (!ext_bundle.empty()) {
        WebKitUserScript* escript = webkit_user_script_new(
            ext_bundle.c_str(),
            WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END,
            nullptr, nullptr);
        webkit_user_content_manager_add_script(ucm_, escript);
        webkit_user_script_unref(escript);
    }
}

void BrowserApp::apply_extension_live_to_all_tabs(const ProwseirExtension& ext) {
    std::string script = ExtensionsManager::build_live_apply_script(ext);
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        if (t->uri.rfind("prowseir://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::apply_extensions_live_to_all_tabs() {
    for (const auto& ext : extensions_.all()) {
        apply_extension_live_to_all_tabs(ext);
    }
}

void BrowserApp::remove_extension_live_from_all_tabs(const std::string& ext_id) {
    std::string script = ExtensionsManager::build_live_remove_script(ext_id);
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        if (t->uri.rfind("prowseir://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::open_settings(const std::string& tab) {
    std::string target = (tab == "extensions") ? "prowseir://extensions/" :
                         (tab == "themes") ? "prowseir://settings/?tab=themes" : "prowseir://settings/";
    for (const auto& t : tabs_) {
        if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), target);
            return;
        }
    }
    open_tab(target, true);
}

void BrowserApp::prompt_install_extension(const ProwseirExtension& incoming) {
    GtkWidget* dlg = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(dlg, "ext-dialog");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "INSTALL PROWSEIR EXTENSION");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(dlg), 520, 260);
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window_));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_position(reinterpret_cast<GtkWindow*>(dlg), 4 /* GTK_WIN_POS_CENTER_ON_PARENT */);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_add(reinterpret_cast<GtkContainer*>(dlg), box);

    std::string hdr = "INSTALL EXTENSION: " + (incoming.name.empty() ? incoming.id : incoming.name) +
                      " (v" + (incoming.version.empty() ? "1.0.0" : incoming.version) + ")";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(hdr, "panel-title", 58), 0, 1, 0);

    std::string desc = incoming.description.empty()
        ? "Do you want to use this extension GLOBALLY across all websites, or only on a specific website?\nIt will be saved and auto-imported automatically on your next Prowseir session."
        : incoming.description + "\n\nUse this extension GLOBALLY on all websites, or only on specific website(s)?\n(Auto-imported into Prowseir next session.)";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(desc, "panel-summary", 60), 0, 1, 0);

    GtkWidget* site_lbl = make_wrapped_lbl("Specific website / domain(s) if NOT global (comma-separated):", "panel-meta", 60);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), site_lbl, 0, 1, 0);

    GtkWidget* site_entry = gtk_entry_new();
    gtk_widget_set_name(site_entry, "url-entry");
    std::string default_site = incoming.site_pattern;
    if (default_site.empty() || default_site == "*") {
        if (current_tab_ && current_tab_->uri.rfind("http", 0) == 0) {
            default_site = ExtensionsManager::extract_host(current_tab_->uri);
        } else {
            default_site = "example.com";
        }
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

    struct PromptState {
        BrowserApp* app;
        ProwseirExtension ext;
        GtkWidget* dlg;
        GtkWidget* site_entry;
    };
    auto* st = new PromptState{this, incoming, dlg, site_entry};

    auto finish_install = [](PromptState* ps, bool as_global) {
        ProwseirExtension e = ps->ext;
        e.global = as_global;
        e.enabled = true;
        if (as_global) {
            e.site_pattern = "*";
        } else {
            const gchar* txt = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(ps->site_entry));
            e.site_pattern = (txt && *txt) ? trim_ws(txt) : "example.com";
        }
        ProwseirExtension saved = ps->app->extensions_.install_or_update(e);
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0) {
                ps->app->load_uri_in_tab(t.get(), "prowseir://extensions/");
            }
        }
        ps->app->show_status_toast(
            "INSTALLED LIVE: " + saved.name + (saved.global ? " [GLOBAL — auto-imports next session]"
                                                            : (" [SITE: " + saved.site_pattern + " — auto-imports next session]")),
            8000);
        gtk_widget_destroy(ps->dlg);
    };

    prowseir_signal_connect(global_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        ProwseirExtension e = ps->ext;
        e.global = true;
        e.enabled = true;
        e.site_pattern = "*";
        ProwseirExtension saved = ps->app->extensions_.install_or_update(e);
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0) {
                ps->app->load_uri_in_tab(t.get(), "prowseir://extensions/");
            }
        }
        ps->app->show_status_toast("INSTALLED LIVE: " + saved.name + " [GLOBAL — auto-imports next session]", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);

    prowseir_signal_connect(site_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        ProwseirExtension e = ps->ext;
        e.global = false;
        e.enabled = true;
        const gchar* txt = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(ps->site_entry));
        e.site_pattern = (txt && *txt) ? trim_ws(txt) : "example.com";
        ProwseirExtension saved = ps->app->extensions_.install_or_update(e);
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("prowseir://settings", 0) == 0 || t->uri.rfind("prowseir://extensions", 0) == 0) {
                ps->app->load_uri_in_tab(t.get(), "prowseir://extensions/");
            }
        }
        ps->app->show_status_toast("INSTALLED LIVE: " + saved.name + " [SITE: " + saved.site_pattern + " — auto-imports next session]", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);
    (void)finish_install;

    prowseir_signal_connect(cancel_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        gtk_widget_destroy(static_cast<PromptState*>(d)->dlg);
    }), st);

    g_signal_connect_data(dlg, "destroy",
                          reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
                          st, +[](gpointer d, void*) { delete static_cast<PromptState*>(d); }, 0);

    gtk_widget_show_all(dlg);
}

void BrowserApp::toggle_split_screen(const std::string& second_url) {
    if (split_tab_) {
        close_split_screen();
        return;
    }
    BrowserTab* candidate = nullptr;
    if (!second_url.empty()) {
        candidate = open_tab(second_url, false);
    } else {
        for (const auto& t : tabs_) {
            if (t.get() != current_tab_) { candidate = t.get(); break; }
        }
        if (!candidate) {
            candidate = open_tab("prowseir://home/", false);
        }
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
        GtkWidget* parent = gtk_widget_get_parent(wv);
        if (parent == split_web_holder_) {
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
            t->uri.rfind("prowseir://settings", 0) == 0 ||
            t->uri.rfind("prowseir://extensions", 0) == 0) {
            load_uri_in_tab(t.get(), t->uri);
        }
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) {
        render_privacy_panel();
    }
    show_status_toast("THEME SWITCHED -> " + config_.theme_name());
}

void BrowserApp::cycle_theme() {
    config_.cycle_theme();
    set_theme(config_.theme_name());
}

void BrowserApp::init_ui(const std::string& initial_url) {
    wdm_ = webkit_website_data_manager_new(
        "base-data-directory", privacy_.data_dir().c_str(),
        "base-cache-directory", privacy_.cache_dir().c_str(),
        nullptr);
    webkit_website_data_manager_set_network_proxy_settings(wdm_, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    web_ctx_ = webkit_web_context_new_with_website_data_manager(wdm_);
    webkit_web_context_set_cache_model(web_ctx_, WEBKIT_CACHE_MODEL_WEB_BROWSER);
    webkit_web_context_register_uri_scheme(web_ctx_, "prowseir", on_prowseir_scheme, this, nullptr);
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
    if (config_.strict_tracker_block_on_start) {
        privacy_.remove_trackers(all_web_views(), [](const std::string&) {});
    }
    update_privacy_badge();
}

void BrowserApp::build_window() {
    window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(window_, "prowseir-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_), "PROWSEIR BASE");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(window_), 1320, 840);
    gtk_window_set_icon_name(reinterpret_cast<GtkWindow*>(window_), "prowseir-base");

    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/prowseir.png",
             exe.parent_path() / "share/icons/hicolor/256x256/apps/prowseir-base.png",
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

    // ==================== 1. SCALABLE SCROLLABLE TAB BAR ====================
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
    gtk_widget_set_tooltip_text(new_tab_btn_, "New Tab (Ctrl+T) | Reopen closed (Ctrl+Shift+T)");
    prowseir_signal_connect(new_tab_btn_, "clicked", reinterpret_cast<GCallback>(on_new_tab_clicked), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), new_tab_btn_, 0, 0, 2);

    gtk_container_add(reinterpret_cast<GtkContainer*>(tab_scroll), tab_row);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_bar_), tab_scroll, 1, 1, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), tab_bar_, 0, 1, 0);

    // ==================== 2. STREAMLINED HOMEBAR ====================
    home_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_name(home_bar_, "home-bar");

    auto make_plain = [](const char* lbl, const char* tip, GCallback cb, gpointer self) {
        GtkWidget* b = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        gtk_widget_set_tooltip_text(b, tip);
        prowseir_signal_connect(b, "clicked", cb, self);
        return b;
    };

    back_btn_ = make_plain("<", "Back (Alt+Left)", reinterpret_cast<GCallback>(on_back_clicked), this);
    forward_btn_ = make_plain(">", "Forward (Alt+Right)", reinterpret_cast<GCallback>(on_forward_clicked), this);
    reload_btn_ = make_plain("R", "Reload / Stop (Ctrl+R)", reinterpret_cast<GCallback>(on_reload_clicked), this);
    home_btn_ = make_plain("HOME", "Home (prowseir://home/)", reinterpret_cast<GCallback>(on_home_clicked), this);

    sec_badge_ = gtk_label_new("LOCAL");
    gtk_widget_set_name(sec_badge_, "sec-badge");

    url_entry_ = gtk_entry_new();
    gtk_widget_set_name(url_entry_, "url-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(url_entry_),
                                   "URL, search, or ?w (Wiki) / ?s (Scholar) / ?b (Brave) / ?ddg...");
    prowseir_signal_connect(url_entry_, "activate", reinterpret_cast<GCallback>(on_url_activate), this);

    bookmark_btn_ = make_plain("*", "Bookmark current page (Ctrl+D / :b)",
                               reinterpret_cast<GCallback>(on_bookmark_clicked), this);
    bookmarks_open_btn_ = make_plain("BM", "Open Bookmarks (:bms)",
                                     reinterpret_cast<GCallback>(on_bookmarks_open_clicked), this);
    split_btn_ = make_plain("SPLIT", "Split-Screen Two Tabs Side-by-Side (Ctrl+\\ / :split)",
                            reinterpret_cast<GCallback>(on_split_btn_clicked), this);
    settings_btn_ = make_plain("\xE2\x9A\x99", "Open Settings, Export Config, Themes & Extensions (Ctrl+, / :settings)",
                               reinterpret_cast<GCallback>(on_settings_btn_clicked), this);

    privacy_btn_ = gtk_button_new_with_label("SHIELD T:0 C:0");
    gtk_widget_set_name(privacy_btn_, "privacy-btn");
    gtk_widget_set_tooltip_text(privacy_btn_, "Toggle Privacy Shield Panel (cache auto-deletes on close)");
    prowseir_signal_connect(privacy_btn_, "clicked", reinterpret_cast<GCallback>(on_privacy_btn_clicked), this);

    cmd_toggle_btn_ = make_plain(":", "Open Command Prompt (press : key)",
                                 reinterpret_cast<GCallback>(on_cmd_btn_clicked), this);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), back_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), forward_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), reload_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), home_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), sec_badge_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), url_entry_, 1, 1, 2);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), bookmark_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), bookmarks_open_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), split_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), privacy_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), cmd_toggle_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), settings_btn_, 0, 0, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), home_bar_, 0, 1, 0);

    load_bar_ = gtk_progress_bar_new();
    gtk_widget_set_name(load_bar_, "load-bar");
    gtk_widget_set_size_request(load_bar_, -1, 3);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), load_bar_, 0, 1, 0);

    // ==================== 3. SPLIT WORKSPACE (SPLIT-SCREEN TABS + PRIVACY SIDEBAR) ====================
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

    // Secondary Split-Screen Pane (hidden until SPLIT toggled)
    split_container_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(split_container_, "split-container");
    GtkWidget* split_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(split_bar, "split-bar");
    split_title_lbl_ = gtk_label_new("SPLIT VIEW");
    gtk_widget_set_name(split_title_lbl_, "split-title");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(split_title_lbl_), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(split_title_lbl_), 0.0f);
    GtkWidget* swap_btn = make_plain("SWAP", "Swap left & right split tabs",
                                     reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                         static_cast<BrowserApp*>(d)->swap_split_tabs();
                                     }), this);
    GtkWidget* unsplit_btn = make_plain("UNSPLIT", "Exit split-screen mode",
                                        reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                            static_cast<BrowserApp*>(d)->close_split_screen();
                                        }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_bar), split_title_lbl_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar), unsplit_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar), swap_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_bar, 0, 1, 0);

    split_web_holder_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(split_web_holder_, 1);
    gtk_widget_set_vexpand(split_web_holder_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_web_holder_, 1, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(workspace_paned_), split_container_, 1, 1);
    gtk_paned_pack1(reinterpret_cast<GtkPaned*>(paned_), workspace_paned_, 1, 1);

    // Right Privacy Control Sidebar (Themes relocated to Settings)
    privacy_panel_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_name(privacy_panel_, "privacy-panel");
    gtk_widget_set_size_request(privacy_panel_, 360, -1);

    GtkWidget* hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_name(hdr, "privacy-header");
    GtkWidget* title = gtk_label_new("PROWSEIR BASE // PRIVACY SHIELD");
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

    GtkWidget* creator_lbl = gtk_label_new("PROWSEIR BASE (NO AI) // by roman a. s. arco");
    gtk_style_context_add_class(gtk_widget_get_style_context(creator_lbl), "panel-meta");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(creator_lbl), 1.0f);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(privacy_panel_), creator_lbl, 0, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(paned_), privacy_panel_, 0, 1);

    // ==================== 4. FIND BAR + STATUS TOAST + ':' COMMAND BAR ====================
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
                                   "s | rt | rc | c | theme [name] | engine <name> | b | bms | find <text> | zoom <pct> | q");
    prowseir_signal_connect(cmd_entry_, "activate", reinterpret_cast<GCallback>(on_cmd_activate), this);
    prowseir_signal_connect(cmd_entry_, "key-press-event", reinterpret_cast<GCallback>(on_cmd_key_press), this);
    GtkWidget* hint = gtk_label_new("[s:save  rt:rm-trk  rc:rm-ck  c:cache  theme  engine  b  q]");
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

void BrowserApp::run() {
    gtk_main();
}

BrowserTab* BrowserApp::open_tab(const std::string& url, bool switch_to) {
    auto tab = std::make_unique<BrowserTab>();
    tab->zoom_level = config_.default_zoom;
    tab->web_view = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(),
                     "web-context", web_ctx_,
                     "user-content-manager", ucm_,
                     nullptr));

    WebKitSettings* settings = webkit_web_view_get_settings(tab->web_view);
    if (settings) {
        g_object_set(settings, "enable-javascript", 1, "enable-smooth-scrolling", 0, "enable-dns-prefetching", 0, nullptr);
        webkit_settings_set_hardware_acceleration_policy(settings, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
        webkit_settings_set_user_agent(settings, build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(settings, config_.allow_popups ? 1 : 0);
    }
    webkit_web_view_set_zoom_level(tab->web_view, tab->zoom_level);
    gtk_widget_set_hexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);
    gtk_widget_set_vexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);

    tab->tab_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-item");
    tab->tab_btn = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_btn), "tab-btn");
    tab->tab_label = gtk_label_new("New Tab");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(tab->tab_label), 3);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(tab->tab_label), 22);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(tab->tab_label), 0.0f);
    gtk_container_add(reinterpret_cast<GtkContainer*>(tab->tab_btn), tab->tab_label);

    tab->close_btn = gtk_button_new_with_label("x");
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->close_btn), "tab-close");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_box), tab->tab_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_box), tab->close_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_strip_), tab->tab_box, 0, 0, 0);
    gtk_widget_show_all(tab->tab_box);

    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(notebook_),
                             reinterpret_cast<GtkWidget*>(tab->web_view), nullptr);
    gtk_widget_show(reinterpret_cast<GtkWidget*>(tab->web_view));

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

    prowseir_signal_connect(raw->web_view, "load-changed", reinterpret_cast<GCallback>(on_load_changed), this);
    prowseir_signal_connect(raw->web_view, "load-failed", reinterpret_cast<GCallback>(on_load_failed), this);
    prowseir_signal_connect(raw->web_view, "notify::title", reinterpret_cast<GCallback>(on_title_notify), this);
    prowseir_signal_connect(raw->web_view, "notify::estimated-load-progress",
                            reinterpret_cast<GCallback>(on_progress_notify), this);
    prowseir_signal_connect(raw->web_view, "decide-policy", reinterpret_cast<GCallback>(on_decide_policy), this);
    prowseir_signal_connect(raw->web_view, "create", reinterpret_cast<GCallback>(on_create_popup), this);

    if (switch_to || !current_tab_) select_tab(raw);
    load_uri_in_tab(raw, url.empty() ? "prowseir://home/" : url);
    return raw;
}

void BrowserApp::close_tab(BrowserTab* tab) {
    if (!tab) return;
    if (tab == split_tab_) close_split_screen();
    auto it = std::find_if(tabs_.begin(), tabs_.end(),
                           [tab](const std::unique_ptr<BrowserTab>& p) { return p.get() == tab; });
    if (it == tabs_.end()) return;
    if (!tab->uri.empty()) {
        closed_tabs_stack_.push_back(tab->uri);
        if (closed_tabs_stack_.size() > 30) closed_tabs_stack_.erase(closed_tabs_stack_.begin());
    }
    size_t idx = static_cast<size_t>(std::distance(tabs_.begin(), it));
    gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                      reinterpret_cast<GtkWidget*>(tab->web_view));
    if (page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    gtk_widget_destroy(tab->tab_box);
    tabs_.erase(it);

    if (tabs_.empty()) {
        gtk_widget_destroy(window_);
        return;
    }
    if (current_tab_ == tab) {
        BrowserTab* next = tabs_[std::min(idx, tabs_.size() - 1)].get();
        if (next == split_tab_) close_split_screen();
        select_tab(next);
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

void BrowserApp::select_tab(BrowserTab* tab) {
    if (!tab) return;
    if (tab == split_tab_) {
        swap_split_tabs();
        return;
    }
    current_tab_ = tab;
    gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                      reinterpret_cast<GtkWidget*>(tab->web_view));
    if (page >= 0) gtk_notebook_set_current_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), tab->uri.c_str());
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_),
                         (tab->title.empty() ? "PROWSEIR BASE" : tab->title + " — PROWSEIR BASE").c_str());
    update_tab_styles();
    update_nav_buttons();
    update_security_badge();
    update_bookmark_button();
    gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(tab->web_view));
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
    webkit_web_view_set_zoom_level(current_tab_->web_view, current_tab_->zoom_level);
    show_status_toast("ZOOM: " + std::to_string(static_cast<int>(std::round(current_tab_->zoom_level * 100.0))) + "%", 2500);
}

void BrowserApp::update_tab_styles() {
    for (const auto& t : tabs_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(t->tab_box);
        if (t.get() == current_tab_) gtk_style_context_add_class(sc, "tab-active");
        else gtk_style_context_remove_class(sc, "tab-active");
        if (t.get() == split_tab_) gtk_style_context_add_class(sc, "tab-split");
        else gtk_style_context_remove_class(sc, "tab-split");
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
    gtk_button_set_label(reinterpret_cast<GtkButton*>(reload_btn_), page_is_loading_ ? "X" : "R");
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
    std::string uri = normalize_user_input(raw_url, config_);
    tab->uri = uri;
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
    gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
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
    if (prev) {
        webkit_find_controller_search_previous(fc);
    } else if (next) {
        webkit_find_controller_search(
            fc, text.c_str(),
            WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND, 200);
    }
}

// ==================== BOTTOM ':' COMMAND PROMPT ====================

void BrowserApp::open_command_prompt() {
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
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(toast_lbl_), msg.c_str());
    gtk_widget_show_all(toast_bar_);
    static uint64_t s_gen = 0;
    uint64_t my_gen = ++s_gen;
    struct ToastHide { BrowserApp* app; uint64_t gen; uint64_t* cur; };
    auto* th = new ToastHide{this, my_gen, &s_gen};
    g_timeout_add(static_cast<guint>(duration_ms),
                  +[](gpointer d) -> gboolean {
                      auto* t = static_cast<ToastHide*>(d);
                      if (t->gen == *(t->cur) && t->app->toast_bar_) gtk_widget_hide(t->app->toast_bar_);
                      delete t;
                      return 0;
                  }, th);
}

void BrowserApp::execute_command(const std::string& raw_cmd) {
    std::string cmd = trim_ws(raw_cmd);
    if (!cmd.empty() && cmd[0] == ':') cmd = trim_ws(cmd.substr(1));
    close_command_prompt();
    if (cmd.empty()) return;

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
                webkit_web_view_set_zoom_level(current_tab_->web_view, current_tab_->zoom_level);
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
        std::string p = config_.export_config_to_file();
        show_status_toast("EXPORTED CONFIG -> " + p);
    } else if (verb == "q" || verb == "quit" || verb == "exit") {
        gtk_widget_destroy(window_);
    } else if (verb == "help" || verb == "?") {
        show_status_toast(":settings | :ext | :store | :forum | :split | :unsplit | :popups | :exportcfg | :s | :rt | :rc | :c | :theme | :engine | :b | :bms | :find | :zoom | :q", 12000);
    } else {
        show_status_toast("UNKNOWN COMMAND ':" + cmd + "' — try :help");
    }
}

void BrowserApp::update_privacy_badge() {
    privacy_.refresh_cookie_count([this](size_t ck_count) {
        const auto& st = privacy_.stats();
        std::ostringstream ss;
        ss << "SHIELD T:" << st.observed_trackers << " C:" << ck_count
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
        gtk_style_context_add_class(sc, "bm-active");
    } else {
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

// ==================== PRIVACY & THEME SIDEBAR ====================

void BrowserApp::toggle_privacy_panel() {
    if (gtk_widget_is_visible(privacy_panel_)) close_privacy_panel();
    else open_privacy_panel();
}

void BrowserApp::open_privacy_panel() {
    gtk_style_context_add_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
    gtk_widget_show_all(privacy_panel_);
    gint pw = gtk_widget_get_allocated_width(paned_);
    if (pw > 540) gtk_paned_set_position(reinterpret_cast<GtkPaned*>(paned_), pw - 370);
    render_privacy_panel();
}

void BrowserApp::close_privacy_panel() {
    gtk_widget_hide(privacy_panel_);
    gtk_style_context_remove_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
}

void BrowserApp::render_privacy_panel() {
    clear_container(privacy_body_box_);
    const auto& st = privacy_.stats();
    std::ostringstream info;
    info << "PRIVACY & EPHEMERAL CACHE SHIELD\n"
         << "Edition      : FREE BASE BROWSER (NO AI)\n"
         << "Cache Policy : AUTO-DELETE ON EXIT\n"
         << "Trackers Seen: " << st.observed_trackers << "\n"
         << "Live Cookies : " << st.cookie_count << "\n"
         << "3P Blocking  : " << (st.tracker_blocking_active ? "ACTIVE (ITP + NO-3P)" : "Monitoring (:rt to block)") << "\n"
         << "Session Data : " << (st.session_saved ? "SAVED (:s)" : "EPHEMERAL");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), make_wrapped_lbl(info.str(), "panel-summary"), 0, 1, 2);

    auto add_priv_btn = [&](const char* lbl, const char* cmd) {
        GtkWidget* b = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        struct CD { BrowserApp* app; std::string cmd; };
        auto* cd = new CD{this, cmd};
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            auto* x = static_cast<CD*>(d); x->app->execute_command(x->cmd);
        }), cd, +[](gpointer d, void*) { delete static_cast<CD*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), b, 0, 1, 2);
    };

    add_priv_btn("SAVE ALL BROWSING DATA (:s)", "s");
    add_priv_btn("REMOVE TRACKERS ONLY (:rt)", "rt");
    add_priv_btn("REMOVE ALL COOKIES (:rc)", "rc");
    add_priv_btn("PURGE CACHE NOW (:c)", "c");
    add_priv_btn("SETTINGS, THEMES & EXTENSIONS", "settings");
    add_priv_btn("SPLIT-SCREEN TABS (:split)", "split");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("Themes & Extensions have been relocated to Settings (click SETTINGS on the toolbar).", "panel-meta"), 0, 1, 4);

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
    for (const auto& t : tabs_) if (!t->uri.empty()) urls.push_back(t->uri);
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

    if (ctrl && keyval == GDK_KEY_semicolon) { app->open_command_prompt(); return 1; }
    if (keyval == GDK_KEY_colon && !ctrl && !alt) {
        GtkWidget* focused = gtk_window_get_focus(reinterpret_cast<GtkWindow*>(app->window_));
        bool in_entry = (focused == app->url_entry_ || focused == app->cmd_entry_ || focused == app->find_entry_);
        bool in_wv = (app->current_tab_ && focused == reinterpret_cast<GtkWidget*>(app->current_tab_->web_view));
        if (!in_entry && !in_wv) { app->open_command_prompt(); return 1; }
    }
    if (keyval == GDK_KEY_Escape) {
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
    static_cast<BrowserApp*>(data)->privacy_.shutdown_and_delete_cache();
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

void BrowserApp::on_split_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_split_screen();
}

void BrowserApp::on_settings_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_settings("general");
}

GtkWidget* BrowserApp::on_create_popup(WebKitWebView* view, WebKitNavigationAction* action, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app->config_.allow_popups) {
        app->show_status_toast("POP-UP BLOCKED (enable Allow Pop-up Windows in Settings)");
        return nullptr;
    }

    WebKitWebView* popup_wv = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(),
                     "related-view", view,
                     nullptr));
    WebKitSettings* st = webkit_web_view_get_settings(popup_wv);
    if (st) {
        g_object_set(st, "enable-javascript", 1, "enable-smooth-scrolling", 0, "enable-dns-prefetching", 0, nullptr);
        webkit_settings_set_hardware_acceleration_policy(st, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
        webkit_settings_set_user_agent(st, app->build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(st, 1);
    }

    GtkWidget* pwin = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(pwin, "prowseir-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(pwin), "PROWSEIR POP-UP");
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

    struct PopupData { BrowserApp* app; GtkWidget* win; WebKitWebView* wv; GtkWidget* url_lbl; };
    auto* pd = new PopupData{app, pwin, popup_wv, purl};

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

    g_signal_connect_data(pwin, "destroy",
                          reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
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

void BrowserApp::on_script_message(WebKitUserContentManager*, WebKitJavascriptResult* res, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!res) return;
    JSCValue* val = webkit_javascript_result_get_js_value(res);
    if (!val || !jsc_value_is_string(val)) return;
    gchar* s = jsc_value_to_string(val);
    std::string msg = s ? s : "";
    if (s) g_free(s);

    if (msg == "open_cmd") {
        app->open_command_prompt();
    } else if (msg == "cfg_theme:cycle") {
        app->cycle_theme();
    } else if (msg.rfind("cfg_theme:", 0) == 0) {
        app->set_theme(msg.substr(10));
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        app->config_.search_engine = msg.substr(11);
        app->config_.save();
        app->show_status_toast("DEFAULT SEARCH ENGINE -> " + app->config_.search_engine);
    } else if (msg.rfind("cfg_popups:", 0) == 0) {
        app->config_.allow_popups = (msg.substr(11) == "1");
        app->config_.save();
        app->sync_popup_setting_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        }
        app->show_status_toast(std::string("POP-UP WINDOWS -> ") + (app->config_.allow_popups ? "ALLOWED" : "BLOCKED"));
    } else if (msg.rfind("cfg_strict_trk:", 0) == 0) {
        app->config_.strict_tracker_block_on_start = (msg.substr(15) == "1");
        app->config_.save();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        }
        app->show_status_toast(std::string("STRICT TRACKER BLOCK ON START -> ") + (app->config_.strict_tracker_block_on_start ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_zoom:", 0) == 0) {
        try {
            double pct = std::stod(msg.substr(9));
            app->config_.default_zoom = std::clamp(pct / 100.0, 0.5, 2.5);
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            }
            app->show_status_toast("DEFAULT ZOOM -> " + std::to_string(static_cast<int>(pct)) + "%");
        } catch (...) {}
    } else if (msg.rfind("cfg_homepage:", 0) == 0) {
        std::string hp = trim_ws(msg.substr(13));
        if (!hp.empty()) {
            app->config_.homepage = hp;
            app->config_.save();
            app->show_status_toast("HOMEPAGE SAVED -> " + hp);
        }
    } else if (msg.rfind("cfg_store_url:", 0) == 0) {
        std::string u = trim_ws(msg.substr(14));
        if (!u.empty()) {
            app->config_.extensions_store_url = u;
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            }
            app->show_status_toast("EXTENSIONS STORE URL SAVED -> " + u);
        }
    } else if (msg.rfind("cfg_forum_url:", 0) == 0) {
        std::string u = trim_ws(msg.substr(14));
        if (!u.empty()) {
            app->config_.forum_url = u;
            app->config_.save();
            if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
            }
            app->show_status_toast("FORUM URL SAVED -> " + u);
        }
    } else if (msg.rfind("cfg_vim_mode:", 0) == 0) {
        app->config_.vim_mode_enabled = (msg.substr(13) == "1");
        app->config_.save();
        if (app->cmd_toggle_btn_) {
            if (app->config_.vim_mode_enabled) gtk_widget_show(app->cmd_toggle_btn_);
            else { gtk_widget_hide(app->cmd_toggle_btn_); app->close_command_prompt(); }
        }
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        }
        app->show_status_toast(std::string("VIM ':' MODE -> ") + (app->config_.vim_mode_enabled ? "ON (press : to open command bar)" : "OFF (DEFAULT)"));
    } else if (msg == "cfg_export") {
        std::string path = app->config_.export_config_to_file();
        app->show_status_toast("CONFIG EXPORTED -> " + path, 8000);
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        save_notes_store_json(msg.substr(11));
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
        if (app->current_tab_ && app->current_tab_->uri.rfind("prowseir://settings", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "prowseir://settings/");
        }
        app->show_status_toast("CONFIG IMPORTED & APPLIED LIVE!");
    } else if (msg == "split_toggle") {
        app->toggle_split_screen();
    } else if (msg.rfind("ext_install:", 0) == 0) {
        ProwseirExtension incoming = ExtensionsManager::parse_json_payload(msg.substr(12));
        if (!incoming.name.empty() || !incoming.id.empty()) {
            app->prompt_install_extension(incoming);
        }
    } else if (msg.rfind("ext_save:", 0) == 0) {
        ProwseirExtension updated = ExtensionsManager::parse_json_payload(msg.substr(9));
        if (!updated.id.empty() || !updated.name.empty()) {
            ProwseirExtension saved = app->extensions_.install_or_update(updated);
            app->rebuild_user_scripts();
            app->apply_extension_live_to_all_tabs(saved);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0)) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
            }
            app->show_status_toast("EXTENSION UPDATED LIVE: " + saved.name);
        }
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        const ProwseirExtension* existing = app->extensions_.find(id);
        if (existing) {
            bool next_state = !existing->enabled;
            app->extensions_.set_enabled(id, next_state);
            app->rebuild_user_scripts();
            if (const ProwseirExtension* updated = app->extensions_.find(id)) {
                app->apply_extension_live_to_all_tabs(*updated);
            }
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0)) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
            }
            app->show_status_toast(std::string("EXTENSION ") + (next_state ? "ENABLED LIVE: " : "DISABLED LIVE: ") + id);
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        if (app->extensions_.remove(id)) {
            app->rebuild_user_scripts();
            app->remove_extension_live_from_all_tabs(id);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("prowseir://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("prowseir://extensions", 0) == 0)) {
                app->load_uri_in_tab(app->current_tab_, "prowseir://extensions/");
            }
            app->show_status_toast("REMOVED EXTENSION LIVE: " + id);
        }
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
        while (std::getline(ss, item, ',')) if (!item.empty()) hosts.push_back(item);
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
    if (cur_uri && *cur_uri && std::string(cur_uri) != "about:blank") {
        tab->uri = cur_uri;
        if (ev == WEBKIT_LOAD_COMMITTED) app->privacy_.record_history(tab->uri);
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
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(t->tab_label), title);
            if (t.get() == app->current_tab_) {
                gtk_window_set_title(reinterpret_cast<GtkWindow*>(app->window_),
                                     (t->title + " — PROWSEIR BASE").c_str());
            }
            if (t.get() == app->split_tab_ && app->split_title_lbl_) {
                gtk_label_set_text(reinterpret_cast<GtkLabel*>(app->split_title_lbl_),
                                   ("SPLIT: " + t->title).c_str());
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
        app->open_tab(uri, true);
        return 1;
    }
    return 0;
}

gboolean BrowserApp::on_load_failed(WebKitWebView* view, WebKitLoadEvent,
                                    const gchar* failing_uri, GError* error, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    std::string uri = failing_uri ? failing_uri : "";
    std::string msg = (error && error->message) ? error->message : "Load failed";
    if (msg.find("Load request cancelled") != std::string::npos) return 0;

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

    if (host == "home" || host.empty()) {
        std::string html = build_home_page_html(app->bookmarks_, app->config_);
        finish_scheme_with_string(request, html, "text/html; charset=utf-8");
        return;
    }
    if (host == "logo") {
        fs::path exe = platform::executable_dir();
        for (const fs::path& p : {
                 exe / "assets/prowseir.svg",
                 exe.parent_path() / "share/icons/hicolor/scalable/apps/prowseir-base.svg",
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
    if (host == "notes") {
        finish_scheme_with_string(request, build_notes_page_html(app->config_), "text/html; charset=utf-8");
        return;
    }
    if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        if (uri.find("tab=themes") != std::string::npos) tab = "themes";
        else if (uri.find("tab=extensions") != std::string::npos) tab = "extensions";
        finish_scheme_with_string(request, build_settings_page_html(app->config_, app->extensions_, tab), "text/html; charset=utf-8");
        return;
    }
    finish_scheme_with_string(request, "<h1>Unknown prowseir:// page</h1>", "text/html; charset=utf-8");
}

} // namespace prowseir
