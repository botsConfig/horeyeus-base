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
        {"reopen-closed:", kLinux}, {"reading-open-offline:", kLinux},
        // [fix3] 7: reading page buttons (verb:url). Linux handles the names as written here; macOS and Windows handle the same
        // verbs but compare them without the colon, so they stay kLinux until those two files test for the literal with it.
        {"reading_toggle:", kLinux}, {"reading_remove:", kLinux}, {"reading_open:", kLinux},
        {"theme_install:", kAll},  // [fix3] 7: bridge installTheme from an https page; all three ports test the literal
        {"site-pref-set:", kLinux}, {"site-pref-clear:", kLinux},
        {"clear-data:", kLinux}, {"clear-site-data:", kLinux},
        {"scroll-pos:", kLinux}, {"top-site-hide:", kLinux},
        {"bookmark-edit:", kLinux}, {"bookmark-keyword:", kLinux}, {"bookmark-move:", kLinux},
        {"session-save:", kLinux}, {"session-open:", kLinux}, {"session-delete:", kLinux},
        {"download-open:", kLinux}, {"download-show:", kLinux}, {"download-copy-link:", kLinux},
        {"cookie-delete:", kLinux},
        {"password-generate:", kLinux},
        {"history-remove:", kLinux},
        {"autofill-save:", kLinux}, {"autofill-delete", kLinux},
        // Settings pages (cfg_* follow the usual pattern) and later beta pages.
        {"cfg_confirm_close:", kLinux}, {"cfg_force_dark:", kLinux}, {"cfg_search_keywords:", kLinux}, {"cfg_reset_defaults", kLinux},
        {"totp-refresh:", kLinux}, {"totp-set:", kLinux}, {"history-export:", kLinux}, {"download-retry:", kLinux},
        {"hide-element:", kLinux}, {"gesture:", kPending},  // [fix] item 1: gestures are host-side now; the page script is no longer injected
        {"vault-export", kLinux}, {"import-bookmarks-html", kLinux},
        {"set-default-browser", kLinux},
        {"cfg_startup_url:", kLinux}, {"cfg_spell_langs:", kLinux}, {"cfg_filter_list:", kLinux},
        {"cfg_ask_download:", kLinux}, {"cfg_adblock:", kLinux}, {"cfg_spell:", kLinux},
        {"cfg_smooth_scroll:", kLinux}, {"cfg_min_font:", kLinux}, {"cfg_bmbar_mode:", kLinux}, {"reload_tabs", kLinux},
        {"cfg_unload_minutes:", kLinux}, {"cfg_gestures:", kLinux}, {"cfg_autofill:", kLinux},
        {"cfg_clear_cookies_exit:", kLinux}, {"cfg_cookie_keep:", kLinux},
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
