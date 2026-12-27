#pragma once
// Browser features that are the same on every port: settings messages, market/forum requests, extension
// actions, reader mode, update check, bookmark export, download names and native key names. No UI toolkit
// calls here; each port adds only its native part.

#include "bookmarks.hpp"
#include "community_api.hpp"
#include "config.hpp"
#include "download_log.hpp"
#include "external_links.hpp"
#include "extensions_manager.hpp"
#include "history_keep.hpp"
#include "keybinds.hpp"
#include "page_actions.hpp"
#include "platform.hpp"
#include "reader_look.hpp"
#include "search_presets.hpp"
#include "session_edit.hpp"
#include "site_modes.hpp"
#include "start_tiles.hpp"
#include "startup_pages.hpp"
#include "storage_page.hpp"
#include "top_sites.hpp"
#include "updater.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace horeyeus::port {

// ==================== SETTINGS MESSAGES ====================
struct SettingResult {
    bool handled = false;
    std::string toast;           // "" = nothing to say
    bool layout_changed = false; // tab placement, toolbar or tab look changed: lay the window out again
    bool pages_changed = false;  // built-in pages look different now: reload the open ones
};

// ==================== REOPEN LAST TABS ====================
// Addresses worth reopening: websites and built-in pages, nothing that runs code or holds secrets in the address.
inline bool reopenable_url(const std::string& u) {
    if (u.size() > 4096 || u.find_first_of("\r\n") != std::string::npos) return false;
    if (u.rfind("perow://act/", 0) == 0) return false;
    return u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0 || u.rfind("perow://", 0) == 0;
}
inline std::string open_tabs_path(const std::string& data_root) {
    return (std::filesystem::path(data_root) / "open-tabs.txt").string();
}
// One tab of the saved session. A pinned tab is written as "pin <address>"; a line with just an address (every file
// written before pinned tabs existed) is an ordinary tab, so old files still load and old builds skip pinned lines.
struct SavedTab {
    std::string url;
    bool pinned = false;
};
// Saves the tabs (callers leave out Tor and isolated tabs). Off, or nothing to keep: the file goes away.
inline void save_open_session(const UserConfig& cfg, const std::vector<SavedTab>& tabs, const std::string& data_root) {
    std::error_code ec;
    const std::string path = open_tabs_path(data_root);
    std::vector<SavedTab> keep;
    if (cfg.restore_tabs && !cfg.tor_whole_browser)
        for (const auto& t : tabs) if (reopenable_url(t.url) && keep.size() < 100) keep.push_back(t);
    if (keep.empty()) { std::filesystem::remove(path, ec); return; }
    // The file lists what the user browses: owner-only from creation, replaced atomically.
    std::string body;
    for (const auto& t : keep) body += std::string(t.pinned ? "pin " : "") + t.url + "\n";
    platform::write_private_file(path, body);
}
inline void save_open_tabs(const UserConfig& cfg, const std::vector<std::string>& urls, const std::string& data_root) {
    std::vector<SavedTab> tabs;
    for (const auto& u : urls) tabs.push_back({u, false});
    save_open_session(cfg, tabs, data_root);
}
// Tabs to open at startup (empty = start normally), pinned ones first so they form the group at the strip's start.
// Read once: the file is kept until the next save.
inline std::vector<SavedTab> load_open_session(const UserConfig& cfg, const std::string& data_root) {
    std::vector<SavedTab> pinned, plain;
    if (!cfg.restore_tabs || cfg.tor_whole_browser) return pinned;
    std::ifstream in(open_tabs_path(data_root), std::ios::binary);
    std::string line;
    while (std::getline(in, line) && pinned.size() + plain.size() < 100) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const bool pin = line.rfind("pin ", 0) == 0;
        if (pin) line.erase(0, 4);
        if (!reopenable_url(line)) continue;
        (pin ? pinned : plain).push_back({line, pin});
    }
    pinned.insert(pinned.end(), plain.begin(), plain.end());
    return pinned;
}
// Addresses to open at startup ("" list = start normally).
inline std::vector<std::string> load_open_tabs(const UserConfig& cfg, const std::string& data_root) {
    std::vector<std::string> out;
    for (const auto& t : load_open_session(cfg, data_root)) out.push_back(t.url);
    return out;
}

// True when one of the tabs opened at start-up is already the given built-in page (for example perow://ai), so
// start-up does not open it a second time.
inline bool opens_page(const std::vector<std::string>& urls, const std::string& page) {
    for (const auto& u : urls) if (u.rfind(page, 0) == 0) return true;
    return false;
}

inline std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// Shortcuts, site modes and service addresses. Saves what it changes; the caller redraws Settings.
inline SettingResult apply_setting(const std::string& msg, UserConfig& cfg, keybinds::Keymap& keys, site_modes::Rules& rules,
                                   const std::string& data_root) {
    SettingResult r;
    auto is = [&](const char* p) { return msg.rfind(p, 0) == 0; };
    r.handled = true;
    if (is("kb_del:")) {
        const std::string v = msg.substr(7);
        const size_t bar = v.find('|');
        if (bar != std::string::npos && keys.remove(v.substr(0, bar), v.substr(bar + 1))) keys.save(data_root);
    } else if (is("kb_reset:")) {
        keys.reset(msg.substr(9));
        keys.save(data_root);
    } else if (msg == "kb_reset_all") {
        keys.reset_all();
        keys.save(data_root);
    } else if (is("kb_preset:")) {
        // Shortcut preset picked on Settings or the setup page; an unknown name changes nothing.
        if (keybinds::apply_preset(keys, msg.substr(10))) {
            keys.save(data_root);
            r.toast = "Shortcuts set to the " + msg.substr(10) + " preset";
            r.pages_changed = true;
        }
    } else if (is("site_mode_set:")) {
        const std::string v = msg.substr(14);
        const size_t eq = v.find('=');
        if (eq != std::string::npos && rules.set(v.substr(0, eq), v.substr(eq + 1))) rules.save(data_root);
    } else if (is("site_mode_del:")) {
        if (rules.remove(msg.substr(14))) rules.save(data_root);
    } else if (is("site_ask:")) {
        rules.ask = msg.substr(9) != "0";
        rules.save(data_root);
    } else if (is("session-rename:") || is("session-drop-tab:")) {
        // Saved sessions page (session_edit.hpp): rename a session or take one tab out of it.
        r.toast = session_edit::apply(msg, (std::filesystem::path(data_root) / "sessions").string());
    } else if (is("storage-delete:")) {
        // "Stored on this computer" (storage_page.hpp): the message names one of three fixed kinds, never a path.
        r.toast = storage_page::delete_kind(data_root, msg.substr(15)).message;
    } else if (is("cfg_beta:")) {
        // Layout controls (Settings -> Appearance -> Layout): any mix, for everyone.
        const std::string kv = msg.substr(9);
        const size_t eq = kv.find('=');
        if (eq == std::string::npos || !cfg.beta.set(kv.substr(0, eq), kv.substr(eq + 1))) { r.toast = "Unknown layout option."; return r; }
        cfg.save();
        r.layout_changed = r.pages_changed = true;
        r.toast = "Layout changed";
    } else if (is("cfg_home_show:")) {
        const std::string kv = msg.substr(14);  // "greeting:1" (switch) or "greeting=1"
        const bool on = kv.size() > 2 && kv.back() == '1';
        const std::string what = kv.substr(0, kv.find_first_of("=:"));
        bool* f = what == "greeting" ? &cfg.home_show_greeting : what == "sites" ? &cfg.home_show_sites
                : what == "tools" ? &cfg.home_show_tools : what == "driftline" ? &cfg.home_show_driftline
                : what == "tips" ? &cfg.show_tips : nullptr;  // [fix] item 7: tips, hidden cards
        if (f) {
            *f = on;
        } else if (what.rfind("card-", 0) == 0) {
            if (!(on ? cfg.show_home_card(what.substr(5)) : cfg.hide_home_card(what.substr(5)))) return r;  // unknown id: ignored
        } else if (what == "cards") {
            if (on) cfg.show_all_home_cards();
        } else {
            return r;
        }
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_home_pin:")) {
        // The user's own start page tiles: add, edit, remove, move (start_tiles.hpp).
        const start_tiles::Applied a = start_tiles::apply(msg.substr(13), cfg.home_pins);
        if (a.text != cfg.home_pins) {
            cfg.home_pins = a.text;
            cfg.save();
        }
        r.toast = a.message;
        r.pages_changed = true;  // also after a refusal: the form waits for the page to come back
    } else if (is("cfg_home_sites:")) {
        const std::string v = msg.substr(15);
        if (!top_sites::valid_source(v)) return r;  // unknown value: nothing changes
        cfg.home_sites = v;
        cfg.chosen("home_sites");  // save() writes it
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_home_sites_count:")) {
        const std::string v = msg.substr(21);
        if (!top_sites::valid_count(v)) return r;
        cfg.home_sites_count = std::stoi(v);
        cfg.chosen("home_sites_count");
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_home_bg:")) {
        const std::string v = msg.substr(12);
        cfg.home_background = v.empty() ? "" : UserConfig::sanitize_hex_color(v, "");
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_home_bg_image:")) {
        const std::string v = msg.substr(18);
        std::error_code ec;
        if (v.empty()) {
            std::filesystem::remove(UserConfig::home_background_path(), ec);
            cfg.home_background_image = false;
            r.toast = "Start page picture removed";
        } else if (UserConfig::valid_background_image(v)) {
            std::ofstream out(UserConfig::home_background_path(), std::ios::binary | std::ios::trunc);
            out << v;
            cfg.home_background_image = static_cast<bool>(out);
            if (cfg.home_background_image) cfg.home_art.clear();  // a saved picture replaces the scene artwork
            r.toast = cfg.home_background_image ? "Start page picture saved" : "Could not save the picture";
        } else {
            r.toast = "Not saved: the picture is too large or not a PNG, JPEG, WebP or GIF";
            return r;
        }
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_home_art:")) {
        const std::string v = msg.substr(13);
        if (v.empty()) {
            cfg.home_art.clear();
            r.toast = "Start page artwork removed";
        } else if (UserConfig::valid_home_art(v)) {
            cfg.home_art = v;
            r.toast = "Start page artwork set";
        } else {
            return r;
        }
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_brand_logo:")) {
        // Logo on the built-in pages only (not the window icon, tab icons or toolbar); unknown ids are refused.
        const std::string v = msg.substr(15);
        if (!UserConfig::valid_brand_logo(v)) return r;
        cfg.brand_logo = v;
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_page_font:")) {
        const std::string v = msg.substr(14);
        cfg.page_font = (v == "system" || v == "serif" || v == "mono" || v == "rounded") ? v : "default";
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_text_size:")) {
        try { cfg.page_text_size = std::clamp(std::stoi(msg.substr(14)), 80, 150); } catch (...) { return r; }
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_reader:")) {
        // The look of Reader mode. The Settings page shows it in its sample, so no page is loaded again.
        const std::string choice = msg.substr(11);
        reader_look::Look look = reader_look::from_config(cfg);
        if (!reader_look::parse_choice(choice, look)) return r;
        cfg.reader_size = look.size;
        cfg.reader_width = look.width;
        cfg.reader_font = look.font;
        cfg.reader_colors = look.colors;
        cfg.chosen("reader_" + choice.substr(0, choice.find('=')));  // so save() writes it
        cfg.save();
    } else if (is("cfg_motion:")) {
        cfg.page_animations = msg.substr(11) == "1";
        cfg.save();
        r.pages_changed = true;
    } else if (is("cfg_release_seen:")) {
        // What is new was seen (About page, or "Hide this card" on the start page). Only the id of this build counts, and
        // neither page is loaded again.
        const std::string v = msg.substr(17);
        if (v.empty() || v != kBetaRelease) return r;
        cfg.release_seen = v;
        cfg.save();
    } else if (is("cfg_restore_tabs:")) {
        cfg.restore_tabs = msg.substr(17) == "1";
        cfg.save();
        if (!cfg.restore_tabs) save_open_tabs(cfg, {}, data_root);  // forget the saved list
        r.toast = cfg.restore_tabs ? "Tabs will reopen next time (never Tor or isolated tabs)" : "Tabs will not reopen";
    } else if (is("cfg_perm_default:")) {
        const std::string kv = msg.substr(17);
        const size_t eq = kv.find('=');
        if (eq == std::string::npos || !permission_defaults::set(cfg.permission_defaults, kv.substr(0, eq), kv.substr(eq + 1))) return r;
        cfg.save();
        r.toast = permission_defaults::blocked(cfg.permission_defaults, kv.substr(0, eq)) ? "Sites will be refused without asking" : "Sites can ask again";
    } else if (is("cfg_email_links:")) {
        if (!external_links::apply_choice(msg.substr(16), cfg.email_links, cfg.email_links_url)) return r;
        cfg.save();
    } else if (is("cfg_newtab:")) {
        const std::string v = msg.substr(11);
        cfg.new_tab_page = (v == "blank" || v == "homepage") ? v : "home";
        cfg.save();
    } else if (is("cfg_tab_links:")) {
        const std::string v = msg.substr(14);
        if (!tab_order::valid_links(v)) return r;
        cfg.tab_links_open = v;
        cfg.chosen("tab_links_open");  // so save() writes it
        cfg.save();
    } else if (is("cfg_tab_after_close:")) {
        const std::string v = msg.substr(20);
        if (!tab_order::valid_after_close(v)) return r;
        cfg.tab_after_close = v;
        cfg.chosen("tab_after_close");
        cfg.save();
    } else if (is("cfg_startup_pages:")) {
        std::string list;
        if (msg.size() > 65536 || !startup_pages::read_list(msg.substr(18), list)) {
            r.toast = "Not saved: an address cannot be used";
            return r;
        }
        startup_pages::store(cfg, list);
        cfg.save();
    } else if (is("cfg_search_custom:")) {
        const std::string u = trimmed(msg.substr(18));
        if (!UserConfig::valid_custom_search_url(u)) {
            r.toast = "Not saved: the address must start with https:// and hold %s once, where the words go";
            return r;
        }
        cfg.custom_search_url = u;
        cfg.search_engine = "custom";
        cfg.save();
        const search_presets::Preset* preset = search_presets::find_by_url(u);
        r.toast = preset ? "Search engine set to " + preset->name : "Custom search saved and selected";
        r.pages_changed = true;
    } else if (is("cfg_download_dir:")) {
        const std::string d = trimmed(msg.substr(17));
        if (!d.empty() && !UserConfig::valid_download_dir(d)) { r.toast = "Not saved: that folder does not exist"; return r; }
        cfg.download_dir = d;
        cfg.save();
        r.toast = d.empty() ? "Downloads go to the Downloads folder" : "Downloads go to " + d;
    } else if (is("cfg_remember_downloads:")) {
        cfg.remember_downloads = msg.substr(23) == "1";
        cfg.chosen("remember_downloads");  // so save() writes it
        cfg.save();
        if (download_log::on_switched()) download_log::on_switched()(cfg.remember_downloads);
        if (!cfg.remember_downloads) download_log::forget(data_root);
        r.toast = cfg.remember_downloads ? "Downloads will be remembered" : "Downloads will not be remembered";
    } else if (is("cfg_history_keep:")) {
        const std::string v = msg.substr(17);
        if (!history_keep::valid(v)) return r;
        cfg.history_keep = v;
        cfg.chosen("history_keep");  // so save() writes it
        cfg.save();
        history_keep::apply(std::filesystem::path(data_root) / "saved_data", v, static_cast<int64_t>(std::time(nullptr)));
    } else if (is("cfg_store_url:") || is("cfg_forum_url:")) {
        const std::string u = trimmed(msg.substr(14));
        if (u.empty() || u.find_first_of("\r\n") != std::string::npos) return r;
        (is("cfg_store_url:") ? cfg.extensions_store_url : cfg.forum_url) = u;
        cfg.save();
        r.toast = (is("cfg_store_url:") ? "Extensions store address saved: " : "Forum address saved: ") + u;
    } else {
        r.handled = false;
    }
    return r;
}

// Saves a recorded shortcut and returns the text to show.
inline std::string save_recorded_shortcut(const std::string& action, const std::string& combo, keybinds::Keymap& keys,
                                          const std::string& data_root) {
    const keybinds::Action* a = keybinds::find_action(action);
    if (!a) return "";
    const std::string canon = keybinds::canonical(combo);
    if (!keybinds::is_safe(canon))
        return "Not saved: " + keybinds::display(canon.empty() ? combo : canon) +
               " would get in the way of typing. Add Ctrl, Alt or Super, or use an F-key.";
    const std::string previous = keys.action_for(canon);
    if (!keys.add(action, canon)) return "Not saved: that key can't be used as a shortcut.";
    keys.save(data_root);
    std::string note = "Shortcut saved: " + keybinds::display(canon) + " -> " + a->label;
    const keybinds::Action* p = previous != action ? keybinds::find_action(previous) : nullptr;
    if (p) note += std::string(" (removed from \"") + p->label + "\")";
    return note;
}

// ==================== MARKET AND FORUM REQUESTS ====================
// The pages call /__api/<endpoint>?t=<bridge token>&...; the browser makes the request natively.
struct ApiCall {
    bool ok = false;
    std::string endpoint, query, body;
};

inline ApiCall parse_api_call(const std::string& uri, const std::string& bridge_token) {
    ApiCall c;
    const size_t at = uri.find("/__api/");
    if (at == std::string::npos || bridge_token.empty()) return c;
    const size_t start = at + 7, end = uri.find_first_of("?#", start);
    c.endpoint = uri.substr(start, end == std::string::npos ? std::string::npos : end - start);
    const auto q = page_actions::parse_query(uri);
    if (page_actions::first(q, "t") != bridge_token || !community::allowed_endpoint(c.endpoint)) return c;
    if (page_actions::first(q, "post") == "1") c.body = page_actions::first(q, "body");
    static const char* kHex = "0123456789ABCDEF";
    for (const auto& [k, v] : q) {
        if (k == "t" || k == "post" || k == "body" || k.empty()) continue;
        if (!std::all_of(k.begin(), k.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '_'; })) continue;
        std::string enc;
        for (unsigned char ch : v) {
            if (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') enc.push_back(static_cast<char>(ch));
            else { enc.push_back('%'); enc.push_back(kHex[ch >> 4]); enc.push_back(kHex[ch & 15]); }
        }
        c.query += (c.query.empty() ? "" : "&") + k + "=" + enc;
    }
    c.ok = true;
    return c;
}

// Blocking: run it on a worker thread. Always returns JSON for the page.
inline std::string run_api_call(const ApiCall& c, const std::string& origin, const std::string& token, const std::string& theme,
                                const std::string& proxy, const std::string& data_root) {
    if (!c.ok) return community::error_json("Not allowed.");
    const community::Response r = community::request(origin.empty() ? "https://horeyeus.com" : origin, c.endpoint, c.query, c.body, token,
                                                     theme, proxy, (std::filesystem::path(data_root) / "tmp").string());
    return r.body.empty() ? community::error_json(r.error.empty() ? "Empty reply." : r.error) : r.body;
}

// ==================== EXTENSION ACTIONS AND READER MODE ====================
struct ExtAction {
    const HoreyeusExtension* ext = nullptr;  // null = refuse and show `error` (may be empty)
    std::string label, script, error;
};

// "<extension id>:<action id>" from a start page card.
inline ExtAction find_ext_action(const std::string& payload, const std::vector<HoreyeusExtension>& exts) {
    ExtAction out;
    const size_t colon = payload.find(':');
    if (colon == std::string::npos) return out;
    const std::string ext_id = payload.substr(0, colon), action = payload.substr(colon + 1);
    auto valid = [](const std::string& v, size_t max_len) {
        return !v.empty() && v.size() <= max_len && std::all_of(v.begin(), v.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        });
    };
    if (!valid(ext_id, 64) || !valid(action, 24)) return out;
    for (const auto& e : exts) if (e.id == ext_id && e.enabled) out.ext = &e;
    if (!out.ext) { out.error = "Extension is not installed or is turned off: " + ext_id; return out; }
    out.label = action;
    for (const auto& a : out.ext->dock_actions) if (a.first == action) { out.label = a.second; break; }
    out.script = "(function(){try{window.dispatchEvent(new CustomEvent('horeyeus-ext-action',{detail:{id:" +
                 ExtensionsManager::js_string_literal(ext_id) + ",action:" + ExtensionsManager::js_string_literal(action) +
                 "}}));}catch(_){}})();";
    return out;
}

// The simple reader, for pages without an article. The default look gives the plain style below; other choices from
// Settings add rules that reach the page's own text elements.
inline std::string reader_mode_script(const ThemePalette& pal, bool on, const reader_look::Look& chosen = {}) {
    if (!on) return "(function(){try{var st=document.getElementById('__horeyeus_reader_css');if(st)st.remove();}catch(_){}})();";
    const reader_look::Look look = reader_look::normalized(chosen);
    const bool own_paper = look.colors != "auto";  // "Like the system" keeps the palette of the browser
    const reader_look::Paper& paper = reader_look::paper(look.colors);
    const std::string bg = own_paper ? std::string(paper.paper) : pal.bg;
    const std::string fg = own_paper ? std::string(paper.text) : pal.fg;
    const std::string link = own_paper ? std::string(paper.link) : pal.accent;
    const std::string family = look.font == "serif" ? "Georgia,'Times New Roman',serif" : reader_look::font_stack(look.font);
    const std::string width = std::to_string(reader_look::kPageWidths[look.width]) + "ch";
    const std::string size = std::to_string(reader_look::kSizes[look.size]) + "px";
    std::string css =
        "html,body{background:" + bg + " !important;color:" + fg + " !important;}"
        "body{max-width:" + width + " !important;margin:32px auto !important;padding:0 24px !important;font-family:" + family + " !important;font-size:" + size + " !important;line-height:1.72 !important;}"
        "nav,aside,footer,header,[role='banner'],[role='navigation'],.sidebar,.ads,[id*='cookie']{display:none !important;}"
        "a{color:" + link + " !important;} img,video{max-width:100% !important;height:auto !important;}";
    const std::string text_blocks = "body p,body li,body dd,body td,body blockquote{";
    if (look.font != "serif") css += text_blocks + "font-family:" + family + " !important;}";
    if (look.size != reader_look::Look().size) css += text_blocks + "font-size:" + size + " !important;}";
    if (own_paper) {
        // The page's own colours would not be readable on another paper.
        css += std::string(":root{color-scheme:") + (look.colors == "dark" ? "dark" : "light") + " !important;}"
               "body *{color:" + fg + " !important;background:transparent !important;}"
               "body a,body a *{color:" + link + " !important;}";
    }
    return "(function(){try{var id='__horeyeus_reader_css';var st=document.getElementById(id)||document.createElement('style');st.id=id;st.textContent=" +
           ExtensionsManager::js_string_literal(css) + ";(document.head||document.documentElement).appendChild(st);}catch(_){}})();";
}

// ==================== UPDATE CHECK, BOOKMARK EXPORT, DOWNLOAD NAMES ====================
// Runs the launcher next to the browser with --update-only. Blocking: run it on a worker thread.
inline std::string run_update_check(const std::string& manifest_url) {
    const std::filesystem::path launcher = find_program(platform::executable_dir(), kLauncherNames);
    if (launcher.empty()) return "Check for updates on https://horeyeus.com (the launcher is not next to the browser).";
    std::string out;
    int code = -1;
    updater::detail::run_argv({launcher.string(), "--update-only", "--manifest-url", manifest_url}, &out, &code);
    for (char& c : out) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    out = trimmed(out);
    if (out.size() > 1024) out.resize(1024);
    if (!out.empty()) return out;
    return code == 0 ? "PEROW is up to date." : "The update check failed.";
}

inline std::string export_bookmarks_file(const BookmarkManager& bm) {
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::path(bm.storage_dir()) / "exports";
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path out_path = dir / ("bookmarks-" + std::to_string(static_cast<long long>(std::time(nullptr))) + ".txt");
#if !defined(_WIN32)
    // [fix5] 1: owner only from the first byte. The folder is 0700 and the file is created 0600 (O_EXCL, no symlink follow),
    // then written through its descriptor, so no other user can ever read the export, not even briefly.
    ::chmod(dir.c_str(), 0700);
    std::filesystem::path private_path = out_path;
    int fd = ::open(private_path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    for (int n = 1; fd < 0 && errno == EEXIST && n < 100; ++n) {  // two exports in the same second
        private_path = dir / (out_path.stem().string() + "-" + std::to_string(n) + ".txt");
        fd = ::open(private_path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    }
    if (fd < 0) return std::string();
    const std::string text = bm.export_all_text();
    bool ok = ::fchmod(fd, 0600) == 0;
    for (size_t off = 0; ok && off < text.size();) {
        const ssize_t w = ::write(fd, text.data() + off, text.size() - off);
        if (w <= 0) ok = false; else off += static_cast<size_t>(w);
    }
    ok = (::close(fd) == 0) && ok;
    return ok ? private_path.string() : std::string();
#else
    std::ofstream out(out_path);
    out << bm.export_all_text();
    out.close();
    return out ? out_path.string() : std::string();
#endif
}

// Free file name in `dir` for a server-suggested name: name.zip, name-1.zip, name-2.zip ...
inline std::filesystem::path unique_download_path(const std::filesystem::path& dir, const std::string& suggested) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    // Names are UTF-8 text; built as such so non-ASCII names survive on Windows.
    const std::string name = platform::sanitize_filename(suggested.empty() ? "perow-download.bin" : suggested, "perow-download.bin");
    const size_t dot = name.find_last_of('.');
    const bool has_ext = dot != std::string::npos && dot > 0;
    const std::string stem = has_ext ? name.substr(0, dot) : name, ext = has_ext ? name.substr(dot) : "";
    std::filesystem::path dest = dir / UserConfig::path_from_utf8(name);
    for (int n = 1; n < 1000 && std::filesystem::exists(dest, ec); ++n) dest = dir / UserConfig::path_from_utf8(stem + "-" + std::to_string(n) + ext);
    return dest;
}

// File name of a page screenshot: PEROW-<host>-YYYYMMDD-HHMMSS.png. The host is cut down to [a-z0-9.-] so
// nothing odd (slashes, brackets, "..") can reach the file system; pages without a web host become "page".
inline std::string screenshot_file_name(const std::string& page_url, const std::tm& when) {
    std::string host;
    for (char c : site_modes::host_of_url(page_url)) {
        const unsigned char u = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c)));
        if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u == '.' || u == '-') host.push_back(static_cast<char>(u));
    }
    while (!host.empty() && (host.front() == '.' || host.front() == '-')) host.erase(host.begin());
    while (!host.empty() && (host.back() == '.' || host.back() == '-')) host.pop_back();
    while (host.find("..") != std::string::npos) host.erase(host.find(".."), 1);
    if (host.size() > 60) host.resize(60);
    if (host.empty()) host = "page";
    char stamp[32] = "00000000-000000";
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &when);
    return "PEROW-" + host + "-" + stamp + ".png";
}

// Pages that show secrets or private data must never be written to a picture file.
inline bool screenshot_blocked_for(const std::string& page_url) {
    return page_url.rfind("perow://passwords", 0) == 0 || page_url.rfind("perow://passkeys", 0) == 0 ||
           page_url.rfind("perow://act", 0) == 0;
}

// ==================== DOWNLOAD TEXT ====================
// A failed download in words a person understands. `domain` is the GError domain name and `code` its code:
// WebKitDownloadError ("webkit-download-error-quark": NETWORK 499, CANCELLED_BY_USER 400, DESTINATION 401) and
// GIOErrorEnum ("g-io-error-quark": NOT_FOUND 1, NOT_DIRECTORY 4, NO_SPACE 12, PERMISSION_DENIED 14, CANCELLED 19,
// READ_ONLY 21, TIMED_OUT 24, HOST_NOT_FOUND 28, HOST_UNREACHABLE 37, NETWORK_UNREACHABLE 38, CONNECTION_REFUSED 39).
// Anything else is read from the message, and the last resort is "Download failed".
inline std::string download_failure_reason(const std::string& domain, int code, const std::string& message) {
    auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const std::string d = lower(domain), m = lower(message);
    auto has = [&](const char* needle) { return m.find(needle) != std::string::npos; };
    const char* const network = "Network problem";
    const char* const cancelled = "Cancelled";
    const char* const disk = "Disk full or no permission to write";
    const char* const missing = "The download folder is missing";
    const bool missing_text = has("no such file") || has("not a directory") || has("no such directory");
    const bool disk_text = has("no space") || has("permission denied") || has("read-only") || has("read only") || has("disk full");
    if (d.find("download") != std::string::npos) {
        if (code == 499) return network;
        if (code == 400) return cancelled;
        if (code == 401) return missing_text ? missing : disk;
    } else if (d.find("g-io") != std::string::npos || d.find("gio") != std::string::npos) {
        switch (code) {
            case 19: return cancelled;
            case 12: case 14: case 21: return disk;
            case 1: case 4: return missing;
            case 24: case 28: case 37: case 38: case 39: return network;
            default: break;
        }
    }
    if (has("cancel")) return cancelled;
    if (missing_text) return missing;
    if (disk_text) return disk;
    if (has("network") || has("connection") || has("timed out") || has("could not resolve") || has("unreachable")) return network;
    return "Download failed";
}

// ==================== SAFE FILE NAMES ====================
// A name a person or a web server suggested, made safe to create on Linux, macOS and Windows: only the last part
// after any "/" or "\\" is kept; control characters are dropped; < > : " | ? * become "_"; leading dots and spaces and
// trailing dots and spaces go; Windows device names (CON, PRN, AUX, NUL, COM1-9, LPT1-9) get a "_" in front; more
// than 200 bytes are cut from the name part (never inside a UTF-8 character, the extension stays); nothing left
// gives "download". Unlike platform::sanitize_filename this keeps letters of other alphabets and spaces.
inline std::string sanitize_filename(const std::string& name) {
    size_t from = name.find_last_of("/\\");
    std::string base = from == std::string::npos ? name : name.substr(from + 1);
    std::string out;
    out.reserve(base.size());
    for (unsigned char c : base) {
        if (c < 0x20 || c == 0x7f) continue;
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '|' || c == '?' || c == '*') out.push_back('_');
        else out.push_back(static_cast<char>(c));
    }
    auto trim = [&out]() {
        const auto a = out.find_first_not_of(". ");
        if (a == std::string::npos) { out.clear(); return; }
        out.erase(0, a);
        while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    };
    trim();
    if (out.empty()) return "download";
    {
        std::string stem = out.substr(0, out.find('.'));
        while (!stem.empty() && stem.back() == ' ') stem.pop_back();
        for (char& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const bool reserved = stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
                              ((stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) && stem.size() == 4 && stem[3] >= '1' && stem[3] <= '9');
        if (reserved) out.insert(out.begin(), '_');
    }
    constexpr size_t kMaxName = 200;
    if (out.size() > kMaxName) {
        const size_t dot = out.rfind('.');
        const bool has_ext = dot != std::string::npos && dot > 0 && out.size() - dot <= 20;
        const std::string ext = has_ext ? out.substr(dot) : std::string();
        size_t keep = kMaxName - ext.size();
        while (keep > 0 && (static_cast<unsigned char>(out[keep]) & 0xC0) == 0x80) --keep;
        out = out.substr(0, keep);
        while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
        out += ext;
        if (out.empty()) return "download";
    }
    return out;
}

// ==================== MEMORY SAVER ====================
// One open tab as the memory saver sees it. `last_active` is a unix time in seconds.
struct TabActivity {
    uint64_t id = 0;
    int64_t last_active = 0;
    bool pinned = false;
    bool playing_audio = false;
    bool loaded = true;
    bool is_current = false;
};

// Ids of the tabs to unload now, longest idle first: loaded, not pinned, not playing sound, not the current tab,
// and idle for at least `idle_minutes`. `idle_minutes <= 0` means the memory saver is off: none.
inline std::vector<uint64_t> tabs_to_unload(const std::vector<TabActivity>& tabs, int64_t now, int idle_minutes) {
    std::vector<uint64_t> out;
    if (idle_minutes <= 0) return out;
    const int64_t limit = static_cast<int64_t>(idle_minutes) * 60;
    std::vector<const TabActivity*> due;
    for (const TabActivity& t : tabs) {
        if (t.pinned || t.playing_audio || t.is_current || !t.loaded) continue;
        if (now - t.last_active >= limit) due.push_back(&t);
    }
    std::stable_sort(due.begin(), due.end(), [](const TabActivity* a, const TabActivity* b) { return a->last_active < b->last_active; });
    for (const TabActivity* t : due) out.push_back(t->id);
    return out;
}

// "Clear finished": running downloads stay in the list.
inline void drop_finished_downloads(std::vector<DownloadItemInfo>& list) {
    list.erase(std::remove_if(list.begin(), list.end(), [](const DownloadItemInfo& d) { return d.status != "downloading"; }), list.end());
}

// ==================== BACK AND FORWARD LIST ====================
// For ports whose engine does not keep the built-in pages in its own history (Windows). Addresses of one tab in order.
class TabTrail {
public:
    void visit(const std::string& url) {
        if (url.empty() || (at_ < list_.size() && list_[at_] == url)) return;
        if (at_ < list_.size()) list_.resize(at_ + 1);
        list_.push_back(url);
        if (list_.size() > 100) list_.erase(list_.begin());
        at_ = list_.size() - 1;
    }
    // The page changed its address while a back / forward step of the engine was running.
    void correct(const std::string& url) {
        if (at_ < list_.size() && !url.empty()) list_[at_] = url;
    }
    std::string peek(int step) const {
        const long long i = static_cast<long long>(at_) + step;
        return i >= 0 && i < static_cast<long long>(list_.size()) ? list_[static_cast<size_t>(i)] : std::string();
    }
    std::string move(int step) {
        const std::string url = peek(step);
        if (!url.empty()) at_ = static_cast<size_t>(static_cast<long long>(at_) + step);
        return url;
    }

private:
    std::vector<std::string> list_;
    size_t at_ = 0;
};

// ==================== PAGE REPORTS AND HISTORY LOOKUPS ====================
// "resources:<host>,<host>": third-party hosts a web page loaded. Untrusted input, so it is checked and capped.
inline std::vector<std::string> parse_resource_hosts(const std::string& msg) {
    std::vector<std::string> hosts;
    if (msg.rfind("resources:", 0) != 0 || msg.size() > 4106) return hosts;
    size_t start = 10;
    while (start < msg.size() && hosts.size() < 64) {
        size_t end = msg.find(',', start);
        if (end == std::string::npos) end = msg.size();
        const std::string h = msg.substr(start, end - start);
        if (!h.empty() && h.size() <= 253 && std::all_of(h.begin(), h.end(), [](unsigned char c) { return (c < 0x80 && std::isalnum(c)) || c == '.' || c == '-'; }))
            hosts.push_back(h);
        start = end + 1;
    }
    return hosts;
}

inline bool host_in_history(const std::string& host, const std::vector<std::string>& history) {
    return std::any_of(history.begin(), history.end(), [&](const std::string& u) { return site_modes::host_of_url(u) == host; });
}

// ==================== ISOLATED TABS ====================
// Windows: start of the profile names of this process's isolated tabs. All windows share one WebView2 data folder, so
// a plain counter would put the first isolated tabs of two windows into the same profile, with shared cookies.
inline std::string new_private_profile_prefix() { return "iso-" + UserConfig::new_bridge_token() + "-"; }

// Tor flag of a tab after a site mode is applied to it: a Tor tab stays a Tor tab, also for an "isolated" site.
// Dropping the flag would load the site over the normal connection.
inline bool tor_after_site_mode(bool tab_has_tor, const std::string& mode) { return tab_has_tor || mode == "tor"; }

// Whether a new tab is isolated. A pop-up linked to its opener must use the opener's profile, so only that counts.
inline bool opens_isolated(bool asked, bool isolate_new_tabs, bool linked_popup, bool opener_isolated) {
    return linked_popup ? opener_isolated : asked || isolate_new_tabs;
}

// ==================== NATIVE KEY NAMES ====================
// Windows reports AltGr as Ctrl + right Alt. It types characters on many keyboards ("ó"), so it is never a shortcut.
inline bool is_altgr(bool ctrl, bool right_alt) { return ctrl && right_alt; }

// Both return the key names keybinds.hpp uses, "" for keys that cannot be part of a shortcut.
inline std::string key_name_from_windows_vk(unsigned vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk - 'A' + 'a'));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= 0x60 && vk <= 0x69) return std::string(1, static_cast<char>('0' + vk - 0x60));  // number pad
    if (vk >= 0x70 && vk <= 0x7B) return "f" + std::to_string(vk - 0x70 + 1);
    switch (vk) {
        case 0x08: return "backspace";
        case 0x09: return "tab";
        case 0x0D: return "return";
        case 0x1B: return "escape";
        case 0x20: return "space";
        case 0x21: return "page_up";
        case 0x22: return "page_down";
        case 0x23: return "end";
        case 0x24: return "home";
        case 0x25: return "left";
        case 0x26: return "up";
        case 0x27: return "right";
        case 0x28: return "down";
        case 0x2D: return "insert";
        case 0x2E: return "delete";
        case 0x6B: return "plus";
        case 0x6D: case 0xBD: return "minus";
        case 0xBA: return "semicolon";
        case 0xBB: return "equal";
        case 0xBC: return "comma";
        case 0xBE: return "period";
        case 0xBF: return "slash";
        case 0xC0: return "grave";
        case 0xDB: return "bracketleft";
        case 0xDC: return "backslash";
        case 0xDD: return "bracketright";
        case 0xDE: return "apostrophe";
        default: return "";
    }
}

// `chars` = the event's characters without modifiers.
inline std::string key_name_from_mac(unsigned short key_code, const std::string& chars) {
    switch (key_code) {
        case 36: case 76: return "return";
        case 48: return "tab";
        case 49: return "space";
        case 51: return "backspace";
        case 53: return "escape";
        case 115: return "home";
        case 116: return "page_up";
        case 117: return "delete";
        case 119: return "end";
        case 121: return "page_down";
        case 123: return "left";
        case 124: return "right";
        case 125: return "down";
        case 126: return "up";
        case 122: return "f1";
        case 120: return "f2";
        case 99: return "f3";
        case 118: return "f4";
        case 96: return "f5";
        case 97: return "f6";
        case 98: return "f7";
        case 100: return "f8";
        case 101: return "f9";
        case 109: return "f10";
        case 103: return "f11";
        case 111: return "f12";
        default: break;
    }
    if (chars.size() != 1 || static_cast<unsigned char>(chars[0]) <= 0x20 || static_cast<unsigned char>(chars[0]) >= 0x7F) return "";
    return keybinds::key_from_display(std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(chars[0])))));
}

// Shortcuts written for Ctrl run with Cmd on macOS. These combinations keep their system meaning there: hide, minimise,
// quit, app switching, word-wise cursor movement (Option) and the Emacs-style text keys (Control + letter).
inline bool mac_key_is_reserved(bool cmd, bool control, bool option, const std::string& key) {
    if (cmd && !control && (key == "h" || key == "m" || key == "q" || key == "tab" || key == "space")) return true;
    if (option && !cmd && !control)
        return key == "left" || key == "right" || key == "up" || key == "down" || key == "backspace" || key == "delete";
    return control && !cmd && !option && key.size() == 1 && std::isalpha(static_cast<unsigned char>(key[0]));
}

} // namespace horeyeus::port
