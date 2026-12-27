#pragma once
// "Settings you changed" (by roman a. s. arco): the card in Settings > Advanced. It compares this window's settings with
// a default-constructed UserConfig (both read through their config.ini text, so no default is written down here) and
// offers one step back for each. Going back posts the message of the setting's own control, so every side effect happens
// and the value is saved through UserConfig::save(). Pure: it only reads the settings.
//
// A new setting needs one line in all_known() or one name in not_listed(); the tests fail until it has one. Until then a
// changed key without a line is shown as a plain row without its value (it could be a secret) and without buttons.

#include "config.hpp"
#include "corner_style.hpp"
#include "search_keywords.hpp"
#include "startup_pages.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus::changed_settings {

// ==================== WHAT IS KNOWN ====================
// How a value is put into words. Sites, Pages and Keywords are lists: only their number is shown.
enum class Kind { Switch, Inverted, Choice, Percent, Address, Text, Folder, Refused, Languages, Sites, Pages, Keywords, Saved };

struct Known {
    std::string key;      // config.ini key
    std::string title;    // the name as in Settings, without a value in brackets
    std::string section;  // the section of Settings
    std::string message;  // message of the setting's own control without its value; "" = only "Show"
    std::string control;  // selector of that control in Settings
    Kind kind = Kind::Switch;
    std::string words;    // Choice: "value=Words|value=Words"; Text, Choice: what an empty value is called
    bool linux_only = false;
};

// In the order of the sections of Settings and, inside a section, of its rows. Keys that this build does not have yet are
// passed over.
inline const std::vector<Known>& all_known() {
    static const std::vector<Known> list = [] {
        std::vector<Known> v;
        const bool kLinuxOnly = true;
        auto post = [](const char* message) { return std::string("[data-post=\"") + message + "\"]"; };
        auto msg = [](const char* message) { return std::string("[data-msg=\"") + message + "\"]"; };
        auto add = [&v](const char* key, const char* title, const char* section, const std::string& message,
                        const std::string& control, Kind kind = Kind::Switch, const std::string& words = "", bool linux_only = false) {
            v.push_back({key, title, section, message, control, kind, words, linux_only});
        };
        // A switch or drop-down whose control carries data-post="<message>" and posts "<message>:<value>".
        auto row = [&](const char* key, const char* title, const char* section, const char* message, Kind kind = Kind::Switch,
                       const std::string& words = "", bool linux_only = false) {
            add(key, title, section, std::string(message) + ":", post(message), kind, words, linux_only);
        };

        const char* kGeneral = "General";
        add("search_engine", "Search engine", kGeneral, "cfg_engine:", "[aria-label=\"Search engine\"]", Kind::Choice,
            "ddg=DuckDuckGo|brave=Brave|startpage=Startpage|wikipedia=Wikipedia|wiki=Wikipedia|scholar=Scholar|custom=Custom");
        add("homepage", "Home page", kGeneral, "cfg_homepage:", "#cfg-home", Kind::Address);
        add("custom_search_url", "Custom search", kGeneral, "", "#cfg-search", Kind::Address);
        row("new_tab_page", "New tabs open", kGeneral, "cfg_newtab", Kind::Choice, "home=Start page|homepage=Home page|blank=Blank page");
        add("ui_language", "Language", kGeneral, "", "[data-lang-picker]", Kind::Choice,
            "en=English (US)|fr=Fran\xC3\xA7" "ais|de=Deutsch|ru=\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9|"
            "es=Espa\xC3\xB1ol|zh=\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87");
        add("restore_tabs", "Reopen tabs from last time", kGeneral, "cfg_restore_tabs:", post("cfg_restore_tabs"));
        add("startup_pages", "Open these pages", kGeneral, "", "#startup", Kind::Pages);
        add("search_keywords", "Search keywords", kGeneral, "", "#search-keywords", Kind::Keywords);
        add("download_dir", "Download folder", kGeneral, "cfg_download_dir:", "#cfg-dl-dir", Kind::Folder);
        row("ask_download_location", "Ask where to save each file", kGeneral, "cfg_ask_download");
        add("remember_downloads", "Remember downloads after closing", kGeneral, "", post("cfg_remember_downloads"), Kind::Switch, "", kLinuxOnly);
        add("history_keep", "Keep history", kGeneral, "", "#hk-keep", Kind::Choice,
            "session=Until I close PEROW|7=7 days|30=30 days|90=90 days|365=1 year|max=As long as there is room (5000 pages)", kLinuxOnly);
        row("auto_update_enabled", "Update automatically", kGeneral, "cfg_auto_update");

        const char* kLooks = "Appearance";
        std::string themes;
        for (const auto& [id, name] : UserConfig::all_themes()) themes += id + "=" + name + "|";
        add("theme", "Theme", kLooks, "cfg_theme:", "#themes", Kind::Choice, themes);
        add("beta_preset", "Reskin", kLooks, "", "#reskins", Kind::Choice, "classic=Original");
        std::string logos;
        for (const auto& [id, name] : UserConfig::brand_logos()) logos += id + "=" + name + "|";
        add("brand_logo", "Logo", kLooks, "cfg_brand_logo:", "#logo", Kind::Choice, logos);
        std::string corner_words;
        for (const auto& [id, name] : corners::styles()) corner_words += id + "=" + name + "|";
        add("corner_style", "Corners", kLooks, "", "#corners", Kind::Choice, corner_words);
        for (const auto& option : beta::options()) {
            if (std::string(option.key) == beta::kHome) continue;  // not in Settings: it belongs to the reskins
            std::string words;
            for (const auto& choice : option.choices) words += std::string(choice.value) + "=" + choice.label + "|";
            v.push_back({std::string("beta_") + option.key, option.label, kLooks, std::string("cfg_beta:") + option.key + "=",
                         std::string("select[data-post=\"cfg_beta\"][aria-label=\"") + option.label + "\"]", Kind::Choice, words, false});
        }
        add("home_show_greeting", "Greeting", kLooks, "cfg_home_show:greeting:", post("cfg_home_show:greeting"));
        add("show_tips", "Tips", kLooks, "cfg_home_show:tips:", post("cfg_home_show:tips"));
        add("home_show_sites", "Top sites", kLooks, "cfg_home_show:sites:", post("cfg_home_show:sites"));
        add("home_sites", "Sites to show", kLooks, "", post("cfg_home_sites"), Kind::Choice,
            "bookmarks=My bookmarks, then sites I visit most|visited=Sites I visit most|own=Only sites I added", kLinuxOnly);
        add("home_sites_count", "Number of sites", kLooks, "", post("cfg_home_sites_count"), Kind::Choice, "", kLinuxOnly);
        add("home_show_tools", "Workspace tools", kLooks, "cfg_home_show:tools:", post("cfg_home_show:tools"));
        add("home_show_driftline", "Driftline", kLooks, "cfg_home_show:driftline:", post("cfg_home_show:driftline"));
        add("home_background", "Background colour", kLooks, "cfg_home_bg:", "#cfg-home-bg", Kind::Text, "Theme colour");
        add("home_background_image", "Background picture", kLooks, "", "[onchange=\"homeBgImage(this)\"]");
        add("home_art", "Artwork", kLooks, "cfg_home_art:", "[aria-label=\"Use the Orbit artwork\"]", Kind::Choice,
            "=None|orbit=Orbit|daydream=Daydream|tidal=Tidal|eclipse=Eclipse|sunrise=Sunrise");
        row("page_font", "Page font", kLooks, "cfg_page_font", Kind::Choice,
            "default=PEROW (Inter)|system=System|serif=Serif|mono=Monospace|rounded=Rounded");
        row("page_text_size", "Text size", kLooks, "cfg_text_size", Kind::Percent);
        std::string font_sizes = "0=Off|";
        for (int px = 9; px <= 24; ++px) font_sizes += std::to_string(px) + "=" + std::to_string(px) + " px|";
        row("min_font_size", "Smallest text on websites", kLooks, "cfg_min_font", Kind::Choice, font_sizes);
        row("page_animations", "Animations", kLooks, "cfg_motion");
        add("ui_scale", "Window scale", kLooks, "priv_scale:", "[aria-label=\"Window scale\"]", Kind::Percent);
        row("suggestion_animation_enabled", "Animate suggestions", kLooks, "cfg_suganim");
        row("web_suggestions_enabled", "Live search suggestions", kLooks, "cfg_websug");
        row("linux_window_buttons", "Window buttons above the tabs", kLooks, "cfg_winbtn", Kind::Switch, "", kLinuxOnly);
        add("custom_theme_code", "Own theme colours", kLooks, "", "#ct-name", Kind::Saved);

        const char* kPrivacy = "Privacy and security";
        row("strict_tracker_block_on_start", "Strict third-party tracker blocking", kPrivacy, "cfg_strict_trk");
        row("strip_tracking_params", "Strip tracking parameters from links", kPrivacy, "cfg_cleantrack");
        row("adblock_enabled", "Block ads and trackers with a filter list", kPrivacy, "cfg_adblock");
        add("filter_list_path", "Filter list file", kPrivacy, "cfg_filter_list:", "#cfg-filter-list", Kind::Text);
        row("engagement_badges_enabled", "Progress and badges on the home page", kPrivacy, "cfg_engage");
        if (kAiCompanionAvailable) row("debug_logs_enabled", "Send debug logs and install debug triggers", kPrivacy, "cfg_debuglogs");
        add("isolate_tabs", "Isolate tabs", kPrivacy, "", msg("priv_isolate_toggle"));
        add("tor_whole_browser", "Route the whole browser through Tor", kPrivacy, "", msg("priv_tor_browser_toggle"));
        add("js_blocker_enabled", "Block JavaScript", kPrivacy, "", msg("priv_js_toggle"));
        add("tor_socks_port", "Tor SOCKS5 port", kPrivacy, "cfg_tor_port:", "#cfg-tor-port", Kind::Text);
        add("permission_defaults", "What sites may ask for", kPrivacy, "cfg_perm_default:", "#site-asks select", Kind::Refused, "", kLinuxOnly);
        // The title of this one is taken from the page being built (see changed_from).
        row("clear_cookies_on_exit", "Delete the cookies of a saved session when I close PEROW", kPrivacy, "cfg_clear_cookies_exit");
        add("cookie_keep_sites", "Stay signed in", kPrivacy, "", "#cfg-cookie-keep", Kind::Sites, "", kLinuxOnly);

        const char* kTabs = "Tabs and browsing";
        add("allow_popups", "Block pop-up windows", kTabs, "cfg_popups:", "#cfg-block-popups", Kind::Inverted);
        row("unload_idle_tabs_minutes", "Free memory from tabs you haven't used", kTabs, "cfg_unload_minutes", Kind::Choice,
            "0=Off|15=After 15 minutes|30=After 30 minutes|60=After 1 hour");
        row("confirm_close_tabs", "Ask before closing a window with several tabs", kTabs, "cfg_confirm_close");
        row("tab_links_open", "Links open", kTabs, "cfg_tab_links", Kind::Choice, "beside=Beside the page|end=At the end", kLinuxOnly);
        row("tab_after_close", "After closing a tab, show", kTabs, "cfg_tab_after_close", Kind::Choice,
            "opener=The page it came from|recent=The tab I used before|next=The next tab", kLinuxOnly);
        row("force_dark_web", "Make websites dark (experimental)", kTabs, "cfg_force_dark");
        row("default_zoom", "Default page zoom", kTabs, "cfg_zoom", Kind::Percent);
        row("tab_min_size", "Smallest tab size", kTabs, "cfg_tab_min", Kind::Choice, "tiny=Tiny|small=A few letters|readable=Readable title");
        row("tab_close_button", "Close button on tabs", kTabs, "cfg_tab_close", Kind::Choice,
            "hover=When pointing at a tab|always=On every tab|active=Only on the active tab");
        row("tab_drag_mode", "Rearrange tabs by dragging", kTabs, "cfg_tab_drag", Kind::Choice, "animated=Animated|instant=No animation|off=Off");
        row("bookmarks_bar_mode", "Bookmarks bar", kTabs, "cfg_bmbar_mode", Kind::Choice,
            "always=Always|new_tab_only=Only on the new tab page|never=Never");
        add("email_links", "Open email links in", kTabs, "cfg_email_links:", "#el-choice", Kind::Choice,
            "program=My email program|gmail=Gmail|custom=Another web mail", kLinuxOnly);
        row("spell_check", "Check spelling while I type", kTabs, "cfg_spell");
        row("autofill_enabled", "Offer to fill address forms", kTabs, "cfg_autofill");
        add("spell_check_languages", "Spelling languages", kTabs, "cfg_spell_langs:", "#cfg-spell-langs", Kind::Languages);
        row("smooth_media_playback", "Smooth media playback", kTabs, "cfg_smooth_media");
        row("mouse_gestures", "Mouse gestures", kTabs, "cfg_gestures");
        row("smooth_scrolling", "Smooth scrolling", kTabs, "cfg_smooth_scroll");
        row("auto_fullscreen_videos", "Full-screen videos automatically", kTabs, "cfg_autofs");
        // Reader mode: one message "cfg_reader:<name>=<value>", told apart by the name of the drop-down.
        auto reader = [&](const char* name, const char* title, const char* label, const char* words) {
            v.push_back({std::string("reader_") + name, title, kTabs, std::string("cfg_reader:") + name + "=",
                         std::string("select[data-post=\"cfg_reader\"][aria-label=\"") + label + "\"]", Kind::Choice, words, true});
        };
        reader("size", "Reader text size", "Text size", "0=Very small|1=Small|2=Normal|3=Large|4=Very large");
        reader("width", "Reader line width", "Line width", "0=Very narrow|1=Narrow|2=Normal|3=Wide|4=Very wide");
        reader("font", "Reader font", "Font", "serif=Serif|sans=Sans serif|mono=Monospace");
        reader("colors", "Reader colours", "Colours", "auto=Like the system|light=Light|sepia=Sepia|dark=Dark");
        row("vim_mode_enabled", "Vim-style command prompt", kTabs, "cfg_vim_mode");

        add("password_manager_enabled", "Password manager", "Extensions", "pwm_toggle", "#builtin-passwords");

        const char* kAdvanced = "Advanced";
        row("hardware_acceleration", "GPU hardware acceleration", kAdvanced, "cfg_hardware");
        add("extensions_store_url", "Extensions store URL", kAdvanced, "cfg_store_url:", "#cfg-store-url", Kind::Address);
        add("forum_url", "Community forum URL", kAdvanced, "cfg_forum_url:", "#cfg-forum-url", Kind::Address);
        return v;
    }();
    return list;
}

// Keys that never get a row: what was seen or hidden, votes, data, keys that another row covers, and what is set
// somewhere else than on the Settings page.
inline const std::set<std::string>& not_listed() {
    static const std::set<std::string> keys = {
        "beta_reskins_installed", "beta_reskins_prompted", "beta_vote_consent", "beta_vote_id", "beta_voted",
        "beta_home",              // the start page arrangement of a reskin ("Reskin")
        "theme_follows_reskin",   // follows from the theme
        "bookmarks_bar_enabled",  // "Bookmarks bar"
        "startup_url",            // "Open these pages"
        "email_links_url",        // "Open email links in"
        "ai_mode", "ai_onboarded_version", "ai_autoopen_shown", "ai_local_model", "ai_idle_unload_min",  // the AI page
        "release_seen", "hidden_home_cards", "hidden_top_sites",
        "home_pins", "autofill_profile",  // data, not settings
        "update_manifest_url"};           // has no row in Settings
    return keys;
}

// ==================== COMPARING ====================
struct Changed {
    std::string key, title, section, control;
    std::string now, was_default;           // in words, not escaped
    std::string reset_message, undo_message;  // "" = only "Show"; several messages are separated by '\n'
    bool is_list = false;                   // `now` is a number of entries
    bool unknown = false;                   // a key without a line in all_known()
};

using Values = std::map<std::string, std::string>;

inline Values config_values(const UserConfig& cfg) {
    Values out;
    std::istringstream in(cfg.export_config_text());
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (!line.empty() && line[0] != '#' && eq != std::string::npos) out[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return out;
}

namespace detail {

inline constexpr size_t kMaxShown = 60;

// At most kMaxShown characters (not bytes); a longer text ends with an ellipsis.
inline std::string cut(const std::string& s) {
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (++chars > kMaxShown) return s.substr(0, i) + "\xE2\x80\xA6";
    }
    return s;
}

// "https://anna:secret@example.org/x" -> "https://example.org/x"
inline std::string without_login(const std::string& address) {
    const size_t scheme = address.find("://");
    const size_t begin = scheme == std::string::npos ? 0 : scheme + 3;
    size_t end = address.find_first_of("/?#", begin);
    if (end == std::string::npos) end = address.size();
    const size_t at = address.substr(0, end).rfind('@');
    if (at == std::string::npos || at < begin) return address;
    return address.substr(0, begin) + address.substr(at + 1);
}

inline std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else if (c == '\n') out += "&#10;";
        else if (c == '\r') out += "&#13;";
        else out.push_back(c);
    }
    return out;
}

// The words for `value` in "value=Words|value=Words"; nullopt when the value has none.
inline std::optional<std::string> word_for(const std::string& words, const std::string& value) {
    std::istringstream in(words);
    for (std::string item; std::getline(in, item, '|');) {
        const size_t eq = item.find('=');
        if (eq != std::string::npos && item.compare(0, eq, value) == 0 && value.size() == eq) return item.substr(eq + 1);
    }
    return std::nullopt;
}

// The value as the setting's message carries it, which is also what is compared. nullopt: this build has no such key.
inline std::optional<std::string> value_of(const Known& k, const UserConfig& cfg, const Values& values) {
    if (k.key == "custom_theme_code") return std::string(cfg.has_custom_theme ? "1" : "");
    const auto it = values.find(k.key);
    if (it == values.end()) return std::nullopt;
    if (k.key == "default_zoom") return std::to_string(std::lround(cfg.default_zoom * 100.0));
    if (k.key == "ui_scale") return std::to_string(std::lround(cfg.ui_scale * 100.0));
    if (k.message.rfind("cfg_beta:", 0) == 0) return cfg.beta.get(k.key.substr(5));  // what the drop-down shows
    if (k.key == "beta_preset") return cfg.beta.active() && cfg.beta.preset != "custom" ? cfg.beta.preset : std::string("classic");
    if (k.key == "startup_pages") return startup_pages::serialize(startup_pages::effective(cfg.startup_pages, cfg.startup_url));
    return it->second;
}

inline std::string counted(size_t n, const char* noun) { return std::to_string(n) + " " + noun + (n == 1 ? "" : "s"); }

inline std::string in_words(const Known& k, const UserConfig& cfg, const std::string& value) {
    switch (k.kind) {
        case Kind::Switch: return value == "1" ? "On" : "Off";
        case Kind::Inverted: return value == "1" ? "Off" : "On";
        case Kind::Percent: return value + "%";
        case Kind::Address:
            if (value.empty()) return "Not set";
            return value == UserConfig().homepage ? std::string("Start page") : cut(without_login(value));
        case Kind::Text: return value.empty() ? (k.words.empty() ? std::string("Not set") : k.words) : cut(value);
        case Kind::Folder: return value.empty() ? std::string("Your Downloads folder") : cut(value);
        case Kind::Languages: {
            if (value.empty()) return "Language of PEROW";
            std::string out;
            for (char c : value) out += c == ',' ? std::string(", ") : std::string(1, c);
            return cut(out);
        }
        case Kind::Refused: {
            std::string out;
            for (const char* kind : permission_defaults::kKinds) {
                if (!permission_defaults::blocked(value, kind)) continue;
                std::string name = kind;
                name[0] = static_cast<char>(name[0] - 'a' + 'A');
                out += (out.empty() ? "" : ", ") + name;
            }
            return out.empty() ? std::string("Ask each time") : out + " refused";
        }
        case Kind::Sites: {
            const std::string list = UserConfig::sanitize_cookie_keep_sites(value);
            return counted(list.empty() ? 0 : static_cast<size_t>(std::count(list.begin(), list.end(), ',')) + 1, "website");
        }
        case Kind::Pages: return counted(startup_pages::parse(value).size(), "page");
        case Kind::Keywords: return counted(parse_keywords(cfg.search_keywords).size(), "keyword");
        case Kind::Saved: return value.empty() ? "Not set" : "Set";
        case Kind::Choice:
            if (k.key == "theme" && value == "custom") return cut(cfg.custom_theme_label);
            if (k.key == "beta_preset" && value != "classic") {
                const beta::Preset* preset = beta::find_preset(value);
                return preset ? std::string(preset->name) : value;
            }
            if (const auto word = word_for(k.words, value)) return *word;
            return cut(value);
    }
    return cut(value);
}

inline std::string message_for(const Known& k, const std::string& value) {
    if (k.message.empty()) return "";
    if (k.message == "pwm_toggle") return k.message;  // a toggle: the same message goes there and back
    return k.message + value;
}

// The row title of the control that `marker` stands in, read from the page built so far; "" when it is not there.
inline std::string title_on_page(const std::string& page, const std::string& marker) {
    static const std::string kTitle = "<span class=\"row-title\">";
    const size_t at = page.find(marker);
    if (at == std::string::npos) return "";
    const size_t open = page.rfind(kTitle, at);
    if (open == std::string::npos) return "";
    const size_t end = std::min(page.find("<span class=\"row-desc\"", open), page.find("</div>", open));
    std::string out;
    bool tag = false;
    for (char c : page.substr(open, end - open)) {
        if (c == '<') tag = true;
        else if (c == '>') tag = false;
        else if (!tag) out.push_back(c);
    }
    for (size_t amp = out.find("&amp;"); amp != std::string::npos; amp = out.find("&amp;", amp + 1)) out.replace(amp, 5, "&");
    return out;
}

}  // namespace detail

// The settings of `cfg` (with its config.ini values `now`) that differ from `fresh` (with `def`). `page` is the Settings
// page built so far: two titles are taken from it, and whether it has a password manager.
inline std::vector<Changed> changed_from(const UserConfig& cfg, const Values& now, const UserConfig& fresh, const Values& def,
                                         const std::string& page = std::string()) {
    std::vector<Changed> out;
    std::set<std::string> claimed;
    for (const Known& k : all_known()) {
        claimed.insert(k.key);
#if !defined(__linux__) || defined(__APPLE__)
        if (k.linux_only) continue;
#endif
        const auto mine = detail::value_of(k, cfg, now), theirs = detail::value_of(k, fresh, def);
        if (!mine || !theirs || *mine == *theirs) continue;
        // Without a password vault the page has no password manager, and so neither has this list.
        if (k.key == "password_manager_enabled" && !page.empty() && page.find("id=\"builtin-passwords\"") == std::string::npos) continue;
        Changed c;
        c.key = k.key;
        c.title = k.title;
        c.section = k.section;
        c.control = k.control;
        // With the password manager off the address switch is greyed out and has nothing to jump to.
        if (k.key == "autofill_enabled" && !cfg.password_manager_enabled) c.control.clear();
        c.is_list = k.kind == Kind::Sites || k.kind == Kind::Pages || k.kind == Kind::Keywords;
        c.now = detail::in_words(k, cfg, *mine);
        if (!c.is_list) c.was_default = detail::in_words(k, fresh, *theirs);
        if (k.kind == Kind::Refused) {  // one message for each kind that is refused
            for (const char* kind : permission_defaults::kKinds) {
                if (!permission_defaults::blocked(*mine, kind)) continue;
                const std::string gap = c.reset_message.empty() ? "" : "\n";
                c.reset_message += gap + k.message + kind + "=ask";
                c.undo_message += gap + k.message + kind + "=block";
            }
        } else {
            c.reset_message = detail::message_for(k, *theirs);
            c.undo_message = detail::message_for(k, *mine);
        }
        if (k.key == "clear_cookies_on_exit") {
            const std::string title = detail::title_on_page(page, "data-post=\"cfg_clear_cookies_exit\"");
            if (!title.empty()) c.title = title;
        } else if (k.key == "cookie_keep_sites") {
            if (page.find(">Sites that keep their cookies<") != std::string::npos) c.title = "Sites that keep their cookies";
        }
        out.push_back(std::move(c));
    }
    for (const auto& [key, value] : now) {
        if (claimed.count(key) || not_listed().count(key)) continue;
        const auto it = def.find(key);
        if (it != def.end() && it->second == value) continue;
        Changed c;
        c.key = key;
        c.title = key;
        std::replace(c.title.begin(), c.title.end(), '_', ' ');
        if (!c.title.empty() && c.title[0] >= 'a' && c.title[0] <= 'z') c.title[0] = static_cast<char>(c.title[0] - 'a' + 'A');
        c.section = "Other settings";
        c.unknown = true;
        out.push_back(std::move(c));
    }
    return out;
}

inline std::vector<Changed> changed(const UserConfig& cfg, const std::string& page = std::string()) {
    const UserConfig fresh;
    return changed_from(cfg, config_values(cfg), fresh, config_values(fresh), page);
}

// ==================== THE CARD ====================
inline std::string summary(size_t n) {
    if (n == 0) return "Everything is as it was when you installed PEROW.";
    return std::to_string(n) + (n == 1 ? " setting is" : " settings are") + " different from the default.";
}

namespace detail {

inline std::string row_html(const Changed& c) {
    const std::string title = escape(c.title);
    std::string text = c.section + ". ";
    if (c.unknown) text += "Changed from the default.";
    else if (c.is_list) text += c.now + ". Change it there.";
    else text += "Now: " + c.now + ". Default: " + c.was_default + "." + (c.reset_message.empty() ? " Change it there." : "");
    std::string out = "<div class=\"row\" data-chg=\"" + escape(c.key) + "\" data-keywords=\"" + title + " changed default modified undo\"";
    if (!c.control.empty()) out += " data-go=\"" + escape(c.control) + "\"";
    if (!c.reset_message.empty()) {
        out += " data-reset=\"" + escape(c.reset_message) + "\" data-undo=\"" + escape(c.undo_message) + "\" data-back=\"" +
               escape(c.section + ". Back to default: " + c.was_default + ".") + "\"";
    }
    out += "><div><span class=\"row-title\">" + title + "</span><span class=\"row-desc\">" + escape(text) + "</span></div><div class=\"row-ctl\">";
    if (!c.reset_message.empty())
        out += "<button type=\"button\" class=\"btn btn-sm\" data-act=\"back\" aria-label=\"Back to default: " + title + "\">Back to default</button>";
    if (!c.control.empty())
        out += "<button type=\"button\" class=\"btn btn-ghost btn-sm\" data-act=\"show\" aria-label=\"Show " + title + " in Settings\">Show</button>";
    return out + "</div></div>";
}

// Uses post(), setSection() and gotoHash() of the Settings page and chkGoto() of the privacy check-up. The handler of a
// message may load Settings again by itself at another section, so what was pressed is kept in sessionStorage and the
// page comes back to this card with its "Undo" rows.
inline const char* script() {
    return R"JS(<script>
function chgShow(sel){const el=document.querySelector(sel);if(!el)return;if(el.closest('.row')){chkGoto(sel);return;}
 if(!el.id)return;if(location.hash==='#'+el.id)gotoHash();else location.hash=el.id;}
(function(){
const KEY='hy_changed',NO='Could not be changed here. Use Show.',rows=document.getElementById('chg-rows');
let state={items:[],t:0,y:0,focus:''},back=false;
function save(){try{if(state.items.length||state.focus)sessionStorage.setItem(KEY,JSON.stringify(state));else sessionStorage.removeItem(KEY);}catch(_){}}
function find(key){return Array.from(rows.children).find(r=>r.dataset.chg===key)||null;}
function el(tag,cls,text){const e=document.createElement(tag);if(cls)e.className=cls;if(text)e.textContent=text;return e;}
function button(cls,act,text,name){const b=el('button',cls,text);b.type='button';b.dataset.act=act;b.setAttribute('aria-label',name);return b;}
function undoRow(e,refused){const r=el('div','row');r.dataset.chg=e.key;r.dataset.go=e.go;r.dataset.undone='1';
 r.setAttribute('data-keywords',e.title+' changed default modified undo');
 const a=el('div'),c=el('div','row-ctl');a.appendChild(el('span','row-title',e.title));a.appendChild(el('span','row-desc',refused?NO:e.back));
 c.appendChild(button('btn btn-sm','undo','Undo','Undo: '+e.title));
 if(e.go)c.appendChild(button('btn btn-ghost btn-sm','show','Show','Show '+e.title+' in Settings'));
 r.appendChild(a);r.appendChild(c);return r;}
try{const s=JSON.parse(sessionStorage.getItem(KEY)||'null'),sec=JSON.parse(sessionStorage.getItem('hy_sec')||'null'),now=Date.now();
 if(s&&Array.isArray(s.items)&&(now-s.t<10000||(sec&&now-sec.t<5000))){state=s;back=true;}else sessionStorage.removeItem(KEY);}catch(_){}
const focus=state.focus,keep=[];
state.items.sort((a,b)=>a.i-b.i).forEach(e=>{const row=find(e.key);
 if(row){if(e.pend==='back'&&row.dataset.undo===e.undo)row.querySelector('.row-desc').textContent=NO;return;}
 rows.insertBefore(undoRow(e,e.pend==='undo'),rows.children[e.i]||null);e.pend='';keep.push(e);});
state.items=keep;state.focus='';if(back)save();
rows.addEventListener('click',ev=>{const b=ev.target.closest('button[data-act]');if(!b||b.disabled)return;
 const r=b.closest('[data-chg]'),key=r.dataset.chg,act=b.dataset.act;
 if(act==='show'){chgShow(r.dataset.go);return;}
 let msg;
 if(act==='back'){const i=Array.from(rows.children).indexOf(r);state.items=state.items.filter(x=>x.key!==key);
  state.items.push({key:key,title:r.querySelector('.row-title').textContent,back:r.dataset.back,undo:r.dataset.undo,go:r.dataset.go||'',i:i,pend:'back'});
  msg=r.dataset.reset;}
 else{const e=state.items.find(x=>x.key===key);if(!e)return;e.pend='undo';msg=e.undo;}
 b.disabled=true;state.focus=key;state.t=Date.now();state.y=window.scrollY;save();
 msg.split('\n').forEach(m=>post(m));
 setTimeout(()=>location.reload(),400);});
document.addEventListener('DOMContentLoaded',()=>{if(!back)return;setSection('advanced');window.scrollTo(0,state.y||0);
 const r=find(focus),b=r&&r.querySelector('[data-act='+(r.dataset.undone?'undo':'back')+']');if(b)b.focus({preventScroll:true});});
})();
</script>)JS";
}

}  // namespace detail

// The whole card. `page` is the Settings page built so far.
inline std::string card_html(const UserConfig& cfg, const std::string& heading, const std::string& page = std::string()) {
    const std::vector<Changed> list = changed(cfg, page);
    std::string out = "<div class=\"card\" id=\"changed\" data-keywords=\"changed default modified undo settings back\">" + heading +
                      "<p class=\"muted\" id=\"chg-n\" role=\"status\">" + summary(list.size()) + "</p>"
                      "<style>#changed .row-desc{overflow-wrap:anywhere}"
                      "@media(max-width:640px){#changed .row>div:first-child{flex-basis:100%}#changed .row-ctl{margin-left:auto}}</style>"
                      "<div id=\"chg-rows\">";
    for (const Changed& c : list) out += detail::row_html(c);
    return out + "</div>" + detail::script() + "</div>";
}

// The card for the settings page builder, which writes the end of the card before it and the start of the next card in
// one string: this closes the card before and leaves its own open, for that string's "</div>" to close.
inline std::string card_in_place(const UserConfig& cfg, const std::string& heading, const std::string& page) {
    std::string card = card_html(cfg, heading, page);
    card.resize(card.size() - std::string("</div>").size());
    return "</div>" + card;
}

}  // namespace horeyeus::changed_settings
