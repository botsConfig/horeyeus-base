#pragma once
// Every message a built-in page may post to the browser (after the "@internal:<token>:" prefix).
// The tests compare this list with what the pages really post and with what each port handles, so a
// button can no longer be wired to a name that nobody listens to.

#include <string>
#include <vector>

namespace horeyeus::page_messages {

// ==================== MESSAGE LIST ====================
enum Ports : unsigned { kLinux = 1, kMac = 2, kWindows = 4, kAll = 7,
                        // Accepted from the page now, handler still to be wired in the port: no port is required to handle
                        // it yet. The wiring change flips an entry to kLinux in the same commit as its handler.
                        kPending = 0 };

// A name ending in ':' carries a payload. `ports` lists the ports that must handle it.
struct Message { const char* name; unsigned ports; };

inline const std::vector<Message>& all() {
    static const std::vector<Message> list = {
        // Search, startup, appearance
        {"cfg_engine:", kAll}, {"cfg_homepage:", kAll}, {"cfg_theme:", kAll}, {"cfg_zoom:", kAll}, {"priv_scale:", kAll},
        {"theme_import:", kAll}, {"cfg_auto_update:", kAll}, {"check_updates", kAll}, {"share_url", kAll},
        {"cfg_engage:", kAll}, {"cfg_beta:", kAll}, {"cfg_beta_preset:", kLinux},
        {"cfg_home_show:", kAll}, {"cfg_home_bg:", kAll}, {"cfg_home_bg_image:", kAll}, {"cfg_home_art:", kAll}, {"cfg_brand_logo:", kAll}, {"cfg_page_font:", kAll},
        {"cfg_text_size:", kAll}, {"cfg_motion:", kAll}, {"cfg_restore_tabs:", kAll}, {"cfg_newtab:", kAll},
        {"cfg_search_custom:", kAll}, {"cfg_download_dir:", kAll},
        {"cfg_suganim:", kAll}, {"cfg_websug:", kAll}, {"websug:", kAll}, {"cfg_winbtn:", kLinux}, {"cfg_bmbar:", kAll},
        {"cfg_tab_min:", kAll}, {"cfg_tab_close:", kAll}, {"cfg_tab_drag:", kAll},
        {"cfg_debuglogs:", kAll},  // the AI page's own ai_* messages go to ai::AiBridge (AiBridge::wants)
        {"reskins_install:", kAll}, {"reskin_switch:", kAll}, {"reskin_vote:", kAll}, {"reskins_done", kAll},
        // Privacy and saved data
        {"cfg_strict_trk:", kAll}, {"cfg_cleantrack:", kAll}, {"cfg_tor_port:", kAll},
        {"priv_isolate_toggle", kAll}, {"priv_tor_browser_toggle", kAll}, {"priv_js_toggle", kAll},
        {"tor_retry", kAll}, {"tor_direct", kAll},
        {"save_all_session", kAll}, {"remove_trackers", kAll}, {"clear_cookies", kAll}, {"purge_cache", kAll},
        {"site_save:", kAll}, {"site_remove:", kAll}, {"site_clear_all:", kAll}, {"history_clear:", kAll},
        {"site_ask:", kAll}, {"site_mode_set:", kAll}, {"site_mode_del:", kAll},
        // Tabs, media, tools
        {"cfg_popups:", kAll}, {"split_toggle", kAll}, {"cfg_smooth_media:", kAll}, {"cfg_autofs:", kAll},
        {"cfg_vim_mode:", kAll}, {"cfg_hardware:", kAll}, {"devtools", kAll},
        {"kb_record:", kAll}, {"kb_del:", kAll}, {"kb_reset:", kAll}, {"kb_reset_all", kAll},
        // Downloads, bookmarks, notes
        {"dl_clear_done:", kAll}, {"dl_cancel:", kAll}, {"bm_del_page:", kAll}, {"bm_export", kAll},
        {"notes_sync:", kAll}, {"notes_save:", kAll},
        // Account, extensions, config
        {"account_sync:", kAll}, {"account_signout:", kAll},
        {"ext_install:", kAll}, {"ext_save:", kAll}, {"ext_toggle:", kAll}, {"ext_delete:", kAll}, {"ext_action:", kAll},
        {"cfg_store_url:", kAll}, {"cfg_forum_url:", kAll}, {"cfg_export", kAll}, {"cfg_import:", kAll},
        {"api_call:", kWindows},  // market / forum data where the page itself cannot fetch it
        // Driftline server on this computer
        {"driftline_local_start", kAll}, {"driftline_local_stop", kAll},
        // Passkeys (no store on Windows yet) and the password vault (Linux only)
        {"passkey_delete:", kLinux | kMac}, {"pwm_toggle", kLinux},
        {"vault_create:", kLinux}, {"vault_unlock:", kLinux}, {"vault_lock:", kLinux},
        {"vault_add:", kLinux}, {"vault_update:", kLinux}, {"vault_delete:", kLinux},
        // Import data from other browsers (bookmarks/history on all ports; passwords CSV -> vault, Linux only)
        {"import_run:", kAll}, {"import_csv:", kLinux},
        // Beta pages (Linux): the page posts them, the handler is added by the wiring in browser_ui.cpp. Entries without a
        // payload are listed with and without ':' because a page may post either form.
        {"reopen-closed:", kLinux | kWindows}, {"reading-open-offline:", kLinux | kWindows},
        // [fix3] 7: reading page buttons (verb:url). Linux handles the names as written here; macOS and Windows handle the same
        // verbs but compare them without the colon, so they stay kLinux until those two files test for the literal with it.
        {"reading_toggle:", kLinux | kWindows}, {"reading_remove:", kLinux | kWindows}, {"reading_open:", kLinux | kWindows},
        {"theme_install:", kAll},  // [fix3] 7: bridge installTheme from an https page; all three ports test the literal
        {"site-pref-set:", kLinux | kWindows}, {"site-pref-clear:", kLinux | kWindows},
        {"clear-data:", kLinux | kWindows}, {"clear-site-data:", kLinux | kWindows},
        {"scroll-pos:", kLinux | kWindows}, {"top-site-hide:", kLinux | kWindows},
        {"bookmark-edit:", kLinux | kWindows}, {"bookmark-keyword:", kLinux | kWindows}, {"bookmark-move:", kLinux | kWindows},
        {"session-save:", kLinux | kWindows}, {"session-open:", kLinux | kWindows}, {"session-delete:", kLinux | kWindows},
        {"download-open:", kLinux | kWindows}, {"download-show:", kLinux | kWindows}, {"download-copy-link:", kLinux | kWindows},
        {"cookie-delete:", kLinux | kWindows},
        {"password-generate:", kLinux | kWindows},
        {"history-remove:", kLinux | kWindows},
        {"autofill-save:", kLinux | kWindows}, {"autofill-delete", kLinux | kWindows},
        // Settings pages (cfg_* follow the usual pattern) and later beta pages.
        {"cfg_confirm_close:", kLinux | kWindows}, {"cfg_force_dark:", kLinux | kWindows}, {"cfg_search_keywords:", kLinux | kWindows}, {"cfg_reset_defaults", kLinux | kWindows},
        {"totp-refresh:", kLinux}, {"totp-set:", kLinux}, {"history-export:", kLinux | kWindows}, {"download-retry:", kLinux | kWindows},
        {"hide-element:", kLinux | kWindows}, {"gesture:", kPending},  // [fix] item 1: gestures are host-side now; the page script is no longer injected
        {"vault-export", kLinux}, {"import-bookmarks-html", kLinux | kWindows},
        {"set-default-browser", kLinux},
        {"cfg_startup_url:", kLinux | kWindows}, {"cfg_spell_langs:", kLinux | kWindows}, {"cfg_filter_list:", kLinux | kWindows},
        {"cfg_ask_download:", kLinux | kWindows}, {"cfg_adblock:", kLinux | kWindows}, {"cfg_spell:", kLinux | kWindows},
        {"cfg_smooth_scroll:", kLinux | kWindows}, {"cfg_min_font:", kLinux | kWindows}, {"cfg_bmbar_mode:", kLinux | kWindows}, {"reload_tabs", kLinux | kWindows},
        {"cfg_unload_minutes:", kLinux | kWindows}, {"cfg_gestures:", kLinux | kWindows}, {"cfg_autofill:", kLinux | kWindows},
        {"cfg_clear_cookies_exit:", kLinux | kWindows}, {"cfg_cookie_keep:", kLinux | kWindows},
    };
    return list;
}

// ==================== LOOKUPS ====================
inline const Message* find(const std::string& name) {
    for (const auto& m : all()) if (name == m.name) return &m;
    return nullptr;
}

// Browser command behind the "Delete browsing data" buttons ("" for any other message).
inline std::string data_command(const std::string& msg) {
    if (msg == "save_all_session") return "s";
    if (msg == "remove_trackers") return "rt";
    if (msg == "clear_cookies") return "rc";
    if (msg == "purge_cache") return "c";
    return "";
}

// Names a page posts: post('x..'), toggle rows (data-post / data-msg) and the notes board's postNative('x..').
inline std::vector<std::string> posted_by(const std::string& html) {
    std::vector<std::string> out;
    auto scan = [&](const std::string& mark, bool add_colon) {
        for (size_t at = html.find(mark); at != std::string::npos; at = html.find(mark, at + 1)) {
            size_t p = at + mark.size();
            std::string name;
            while (p < html.size() && ((html[p] >= 'a' && html[p] <= 'z') || html[p] == '_' || html[p] == '-')) name.push_back(html[p++]);
            if (p < html.size() && html[p] == ':') name.push_back(':');
            else if (add_colon) name.push_back(':');
            if (name.size() > 1) out.push_back(name);
        }
    };
    scan("post('", false);
    scan("postNative('", false);
    scan("postNative(\"", false);
    scan("data-msg=\"", false);
    scan("data-post=\"", true);
    return out;
}

} // namespace horeyeus::page_messages
