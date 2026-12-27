// Tests for "Settings you changed" (changed_settings.hpp, Settings > Advanced).
// Included by tests/test_suite.cpp after the CHECK macro. Files only below the temporary folder.
#include "../src/changed_settings.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"

#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

// Is the element of `selector` in the page? Knows the few forms changed_settings.hpp uses.
static bool b3_08_has_control(const std::string& page, const std::string& selector) {
    if (selector == "#site-asks select") {
        const size_t card = page.find("id=\"site-asks\"");
        return card != std::string::npos && page.find("<select", card) != std::string::npos;
    }
    if (!selector.empty() && selector[0] == '#') return page.find("id=\"" + selector.substr(1) + "\"") != std::string::npos;
    std::vector<std::string> parts;
    for (size_t at = selector.find('['); at != std::string::npos; at = selector.find('[', at + 1))
        parts.push_back(selector.substr(at + 1, selector.find(']', at) - at - 1));
    if (parts.empty()) return false;
    for (size_t at = page.find(parts[0]); at != std::string::npos; at = page.find(parts[0], at + 1)) {
        const size_t open = page.rfind('<', at), close = page.find('>', at);
        if (open == std::string::npos || close == std::string::npos) continue;
        const std::string tag = page.substr(open, close - open);
        bool all = true;
        for (const auto& p : parts) all = all && tag.find(p) != std::string::npos;
        if (all) return true;
    }
    return false;
}

static std::vector<std::string> b3_08_lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) out.push_back(line);
    return out;
}

static int run_b3_08_tests() {
    namespace cs = horeyeus::changed_settings;
    using horeyeus::UserConfig;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
#if defined(__linux__) && !defined(__APPLE__)
    const bool on_linux = true;
#else
    const bool on_linux = false;
#endif

    const fs::path dir = test_tmp_path("b3-08-settings");
    const fs::path downloads = test_tmp_path("b3-08-downloads");
    fs::create_directories(dir);
    fs::create_directories(downloads);
    horeyeus::ExtensionsManager exts;
    auto settings_page = [&](const UserConfig& c) {
        return horeyeus::build_settings_page_html(c, exts, "advanced", nullptr, horeyeus::AccountSession(), true);
    };

    // Nothing changed: a new profile, also after it was written and read again.
    const UserConfig fresh;
    const cs::Values def = cs::config_values(fresh);
    CHECK(cs::changed(fresh).empty(), "b3-08: a fresh configuration has no changed setting");
    {
        const std::string path = (dir / "default.ini").string();
        fresh.save(path);
        UserConfig loaded;
        loaded.load(path);
        for (const auto& c : cs::changed(loaded)) std::cerr << "b3-08: changed after a load: " << c.key << "\n";
        CHECK(cs::changed(loaded).empty(), "b3-08: a saved default profile has no changed setting");
        CHECK(has(cs::card_html(loaded, ""), "Everything is as it was when you installed PEROW."), "b3-08: the card says so");
    }

    // Every setting is known to the list or left out on purpose.
    std::set<std::string> known;
    for (const auto& k : cs::all_known()) {
        CHECK(known.insert(k.key).second, "b3-08: a key is listed once: " + k.key);
        CHECK(!cs::not_listed().count(k.key), "b3-08: a key is not both listed and left out: " + k.key);
        CHECK(!k.title.empty() && !k.section.empty() && !k.control.empty(), "b3-08: title, section and control: " + k.key);
    }
    // A row that Windows and macOS show posts a message that they handle. So a message of Linux alone keeps its row there.
    for (const auto& k : cs::all_known()) {
        if (k.message.empty()) continue;
        const size_t colon = k.message.find(':');
        const auto* message = horeyeus::page_messages::find(colon == std::string::npos ? k.message : k.message.substr(0, colon + 1));
        CHECK(message != nullptr, "b3-08: the message of a row is in page_messages.hpp: " + k.key);
        if (!message) continue;
        CHECK(k.linux_only || message->ports == horeyeus::page_messages::kAll,
              "b3-08: listed on every system, so every port handles its message: " + k.key);
    }
    {
        UserConfig all;
        all.has_custom_theme = true;
        for (const auto& [key, value] : cs::config_values(all))
            CHECK(known.count(key) || cs::not_listed().count(key),
                  "b3-08: add this setting to all_known() or not_listed() in changed_settings.hpp: " + key);
    }

    // One changed value for every known key that this build has.
    std::map<std::string, std::string> other = {
        {"search_engine", "brave"}, {"homepage", "https://example.org/"}, {"custom_search_url", "https://example.com/?q=%s"},
        {"new_tab_page", "blank"}, {"ui_language", "de"}, {"restore_tabs", "1"}, {"startup_pages", "https://example.org/"},
        {"search_keywords", "w|Wiki|https://example.org/?q=%s"}, {"ask_download_location", "1"}, {"remember_downloads", "1"},
        {"history_keep", "30"}, {"auto_update_enabled", "0"}, {"theme", "light"}, {"brand_logo", "pirate"},
        {"corner_style", "square"}, {"home_show_greeting", "0"}, {"show_tips", "0"}, {"home_show_sites", "0"},
        {"home_sites", "visited"}, {"home_sites_count", "12"}, {"home_show_tools", "0"}, {"home_show_driftline", "0"},
        {"home_background", "#102030"}, {"home_background_image", "1"}, {"home_art", "orbit"}, {"page_font", "serif"},
        {"page_text_size", "125"}, {"min_font_size", "12"}, {"page_animations", "0"}, {"ui_scale", "1.25"},
        {"suggestion_animation_enabled", "0"}, {"web_suggestions_enabled", "0"}, {"linux_window_buttons", "0"},
        {"strict_tracker_block_on_start", "1"}, {"strip_tracking_params", "1"}, {"adblock_enabled", "1"},
        {"engagement_badges_enabled", "0"}, {"debug_logs_enabled", "1"}, {"isolate_tabs", "1"}, {"tor_whole_browser", "1"},
        {"js_blocker_enabled", "1"}, {"tor_socks_port", "9150"}, {"permission_defaults", "camera,location"},
        {"clear_cookies_on_exit", "1"}, {"cookie_keep_sites", "example.org,example.com"}, {"allow_popups", "0"},
        {"unload_idle_tabs_minutes", "30"}, {"confirm_close_tabs", "0"}, {"force_dark_web", "1"}, {"default_zoom", "1.25"},
        {"tab_min_size", "small"}, {"tab_close_button", "always"}, {"tab_drag_mode", "off"}, {"bookmarks_bar_mode", "always"},
        {"email_links", "gmail"}, {"spell_check", "0"}, {"autofill_enabled", "1"}, {"spell_check_languages", "de_DE"},
        {"smooth_media_playback", "0"}, {"mouse_gestures", "1"}, {"smooth_scrolling", "0"}, {"auto_fullscreen_videos", "1"},
        {"vim_mode_enabled", "1"}, {"password_manager_enabled", "0"}, {"hardware_acceleration", "1"},
        {"extensions_store_url", "https://example.org/ext"}, {"forum_url", "https://example.org/forum"},
        // Settings that other parts of this release add
        {"tab_links_open", "end"}, {"tab_after_close", "next"}, {"reader_size", "4"}, {"reader_width", "0"},
        {"reader_font", "sans"}, {"reader_colors", "sepia"}};
    const std::set<std::string> show_only = {"custom_search_url", "ui_language", "startup_pages", "search_keywords",
        "remember_downloads", "history_keep", "corner_style", "custom_theme_code", "home_sites", "home_sites_count",
        "home_background_image", "isolate_tabs", "tor_whole_browser", "js_blocker_enabled", "cookie_keep_sites"};
    const fs::path profile_config = fresh.config_path();
    std::string profile_before;
    const bool had_config = fs::exists(profile_config);
    if (had_config) {
        std::ifstream in(profile_config, std::ios::binary);
        profile_before.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    int applied = 0;
    horeyeus::keybinds::Keymap keys;
    horeyeus::site_modes::Rules rules;
    for (const auto& k : cs::all_known()) {
        if (k.key != "custom_theme_code" && !def.count(k.key)) continue;  // not in this build
        if (k.key == "beta_preset") continue;                              // below
        UserConfig c;
        if (k.key == "custom_theme_code") c.has_custom_theme = true;
        else if (k.key == "download_dir") c.download_dir = UserConfig::path_to_utf8(downloads);
        else if (k.key == "filter_list_path") c.filter_list_path = UserConfig::path_to_utf8(downloads / "list.txt");
        else if (k.message.rfind("cfg_beta:", 0) == 0) {
            const std::string option = k.key.substr(5);
            for (const auto& o : horeyeus::beta::options())
                if (option == o.key)
                    for (const auto& choice : o.choices)
                        if (fresh.beta.get(option) != choice.value) { c.beta.set(option, choice.value); break; }
        } else {
            CHECK(other.count(k.key), "b3-08: give this key a changed value in the test: " + k.key);
            c.import_config_text(k.key + "=" + other[k.key] + "\n");
        }
        const auto list = cs::changed(c);
        if (k.linux_only && !on_linux) {
            CHECK(list.empty(), "b3-08: a Linux setting is not listed elsewhere: " + k.key);
            continue;
        }
        CHECK(list.size() == 1 && list[0].key == k.key, "b3-08: exactly one row for " + k.key);
        const cs::Changed& row = list[0];
        CHECK(!row.now.empty() && row.now != row.was_default && (row.is_list || !row.was_default.empty()),
              "b3-08: the values in words: " + k.key);
        CHECK(row.reset_message.empty() == (show_only.count(k.key) != 0), "b3-08: Back to default or only Show: " + k.key);
        CHECK(row.reset_message.empty() == row.undo_message.empty(), "b3-08: Undo goes with Back to default: " + k.key);
        CHECK(b3_08_has_control(settings_page(c), row.control), "b3-08: the control is in Settings: " + k.key + " " + row.control);
        if (row.reset_message.empty()) continue;
        for (const std::string& messages : {row.reset_message, row.undo_message})
            for (const std::string& m : b3_08_lines(messages)) {
                const size_t colon = m.find(':');
                const std::string name = colon == std::string::npos ? m : m.substr(0, colon + 1);
                CHECK(horeyeus::page_messages::find(name) != nullptr, "b3-08: a message the browser knows: " + m);
            }
        // Where port::apply_setting handles the message: there and back.
        UserConfig live = c;
        bool handled = false;
        for (const std::string& m : b3_08_lines(row.reset_message))
            handled = horeyeus::port::apply_setting(m, live, keys, rules, dir.string()).handled;
        if (!handled) continue;
        ++applied;
        CHECK(cs::changed(live).empty(), "b3-08: Back to default gives the default: " + k.key);
        for (const std::string& m : b3_08_lines(row.undo_message))
            horeyeus::port::apply_setting(m, live, keys, rules, dir.string());
        const auto again = cs::changed(live);
        CHECK(again.size() == 1 && again[0].key == k.key && again[0].now == row.now, "b3-08: Undo brings the value back: " + k.key);
    }
    if (had_config) {
        std::ofstream out(profile_config, std::ios::binary | std::ios::trunc);
        out << profile_before;
    } else {
        std::error_code ec;
        fs::remove(profile_config, ec);
    }
    CHECK(applied >= (on_linux ? 15 : 13), "b3-08: the handled messages were tried: " + std::to_string(applied));

    // A reskin: the row "Reskin" and one row for each option it changes.
    {
        UserConfig c;
        c.beta.set_installed({"lagoon"});
        c.beta.apply_preset("lagoon");
        bool reskin = false;
        for (const auto& row : cs::changed(c))
            if (row.key == "beta_preset") reskin = row.reset_message.empty() && row.control == "#reskins" && row.was_default == "Original";
        CHECK(reskin, "b3-08: an installed reskin is listed with Show only");
    }

    // Counting, order and the words.
    {
        UserConfig c;
        c.default_zoom = 1.25;
        std::string html = cs::card_html(c, "");
        CHECK(has(html, "1 setting is different from the default.") &&
                  has(html, "Tabs and browsing. Now: 125%. Default: 100%.") &&
                  has(html, "aria-label=\"Back to default: Default page zoom\"") &&
                  has(html, "aria-label=\"Show Default page zoom in Settings\""),
              "b3-08: one setting");
        c.vim_mode_enabled = true;
        html = cs::card_html(c, "");
        CHECK(has(html, "2 settings are different from the default.") && has(html, "Now: On. Default: Off."), "b3-08: two settings");
        CHECK(html.find("data-chg=\"default_zoom\"") < html.find("data-chg=\"vim_mode_enabled\""), "b3-08: in the order of Settings");
        c.isolate_tabs = true;
        CHECK(has(cs::card_html(c, ""), "Privacy and security. Now: On. Default: Off. Change it there."), "b3-08: only Show");
    }
    {
        UserConfig c;
        c.homepage = "https://anna:secret@example.org/";
        const auto list = cs::changed(c);
        CHECK(list.size() == 1 && list[0].now == "https://example.org/" && list[0].was_default == "Start page",
              "b3-08: an address without user name and password");
        const std::string html = cs::card_html(c, "");
        CHECK(has(html, "Now: https://example.org/. Default: Start page."), "b3-08: and so in the card");
        CHECK(cs::detail::without_login("anna:secret@example.org/a@b") == "example.org/a@b" &&
                  cs::detail::without_login("https://example.org/?mail=a@b.org") == "https://example.org/?mail=a@b.org",
              "b3-08: only the login in front of the host is removed");
    }
    {
        UserConfig c;
        c.extensions_store_url = "https://example.org/" + std::string(100, 'a');
        auto list = cs::changed(c);
        CHECK(list.size() == 1 && list[0].now == c.extensions_store_url.substr(0, 60) + "\xE2\x80\xA6", "b3-08: a long text is cut");
        std::string umlauts;
        for (int i = 0; i < 70; ++i) umlauts += "\xC3\xA4";
        CHECK(cs::detail::cut(umlauts) == umlauts.substr(0, 120) + "\xE2\x80\xA6", "b3-08: cut between characters");
        CHECK(cs::detail::cut(std::string(60, 'x')) == std::string(60, 'x'), "b3-08: 60 characters stay");
        c.extensions_store_url = "https://example.org/<b>\"x\"";
        const std::string html = cs::card_html(c, "");
        CHECK(has(html, "&lt;b&gt;&quot;x&quot;") && !has(html, "<b>"), "b3-08: everything is escaped");
    }
    {
        UserConfig c;
        c.permission_defaults = "camera,location";
        c.cookie_keep_sites = "example.org,example.com";
        const std::string html = cs::card_html(c, "");
        if (on_linux) {
            CHECK(has(html, "Now: Camera, Location refused. Default: Ask each time."), "b3-08: refused questions in words");
            CHECK(has(html, "data-reset=\"cfg_perm_default:camera=ask&#10;cfg_perm_default:location=ask\""), "b3-08: one message each");
            CHECK(has(html, "Privacy and security. 2 websites. Change it there."), "b3-08: a list shows its number");
        }
    }

    // Titles taken from the page being built.
    {
        UserConfig c;
        c.clear_cookies_on_exit = true;
        const std::string page = settings_page(c);
        const std::string title = cs::detail::title_on_page(page, "data-post=\"cfg_clear_cookies_exit\"");
        CHECK(!title.empty(), "b3-08: the cookie switch has a title on the page");
        const std::string later = "<div class=\"row\"><div><span class=\"row-title\">Delete the cookies of a saved session when I close PEROW</span>"
                                  "<span class=\"row-desc\">x</span></div><input data-post=\"cfg_clear_cookies_exit\"></div>";
        const auto list = cs::changed(c, later);
        CHECK(list.size() == 1 && list[0].title == "Delete the cookies of a saved session when I close PEROW",
              "b3-08: the title of the page is used");
        CHECK(has(page, "aria-label=\"Back to default: " + title + "\""), "b3-08: the same title in the card of the page");
    }

    // The card in Settings.
    {
        UserConfig c;
        c.default_zoom = 1.25;
        const std::string page = settings_page(c);
        const size_t advanced = page.find("id=\"sec-advanced\""), card = page.find("id=\"changed\""), reset = page.find("<span>Reset settings</span>");
        CHECK(advanced != std::string::npos && card != std::string::npos && reset != std::string::npos && advanced < card && card < reset,
              "b3-08: in Advanced, before Reset settings");
        CHECK(has(page, "</script></div><div class=\"card\" data-keywords=\"reset settings"), "b3-08: the card is closed before the next");
        CHECK(has(page, "data-keywords=\"changed default modified undo settings back\"") &&
                  has(page, "data-keywords=\"Default page zoom changed default modified undo\""),
              "b3-08: the settings search finds it");
        const std::string alone = cs::card_html(c, "H");
        CHECK(cs::card_in_place(c, "H", "") == "</div>" + alone.substr(0, alone.size() - 6), "b3-08: the form the builder writes");
    }

    // The password manager: listed only where the page has one.
    {
        UserConfig c;
        c.password_manager_enabled = false;
        const std::string without = horeyeus::build_settings_page_html(c, exts, "advanced");
        CHECK(!has(without, "data-chg=\"password_manager_enabled\"") && has(settings_page(c), "data-chg=\"password_manager_enabled\""),
              "b3-08: no password manager row without a vault");
        c.autofill_enabled = true;
        for (const auto& row : cs::changed(c))
            if (row.key == "autofill_enabled") CHECK(row.control.empty(), "b3-08: no Show for a greyed out switch");
    }

    // A setting without a line: a plain row without value and buttons. Book-keeping stays out.
    {
        cs::Values now = def, was = def;
        now["brand_new_key"] = "a-secret";
        was["brand_new_key"] = "";
        now["release_seen"] = "x";
        now["beta_vote_id"] = "abc";
        const auto list = cs::changed_from(fresh, now, fresh, was);
        CHECK(list.size() == 1 && list[0].unknown && list[0].title == "Brand new key" && list[0].now.empty() &&
                  list[0].reset_message.empty() && list[0].control.empty(),
              "b3-08: a generic row for an unknown key");
        const std::string html = cs::detail::row_html(list[0]);
        CHECK(has(html, "Other settings. Changed from the default.") && !has(html, "a-secret") && !has(html, "<button"),
              "b3-08: and it shows no value");
        UserConfig c;
        c.autofill_profile = "{\"name\":\"Anna\"}";
        c.release_seen = "1";
        c.hidden_home_cards = "progress";
        CHECK(cs::changed(c).empty(), "b3-08: data and book-keeping are not listed");
    }

    // Every setting message the Settings page posts belongs to a row or is an action.
    {
        UserConfig c;
        c.has_custom_theme = true;
        c.custom_search_url = "https://example.com/?q=%s";
        const std::map<std::string, std::string> shown_only = {
            {"cfg_search_custom:", "custom_search_url"}, {"cfg_search_keywords:", "search_keywords"},
            {"cfg_startup_url:", "startup_pages"}, {"cfg_startup_pages:", "startup_pages"}, {"cfg_history_keep:", "history_keep"},
            {"cfg_remember_downloads:", "remember_downloads"}, {"cfg_home_bg_image:", "home_background_image"},
            {"cfg_home_sites:", "home_sites"}, {"cfg_home_sites_count:", "home_sites_count"}, {"cfg_cookie_keep:", "cookie_keep_sites"},
            {"priv_isolate_toggle", "isolate_tabs"}, {"priv_tor_browser_toggle", "tor_whole_browser"},
            {"priv_js_toggle", "js_blocker_enabled"}};
        const std::set<std::string> actions = {"cfg_export", "cfg_import:", "cfg_reset_defaults", "cfg_beta_preset:"};
        for (const std::string& name : horeyeus::page_messages::posted_by(settings_page(c))) {
            if (name.rfind("cfg_", 0) != 0 && name.rfind("priv_", 0) != 0) continue;
            bool covered = actions.count(name) || (shown_only.count(name) && known.count(shown_only.at(name)));
            for (const auto& k : cs::all_known()) covered = covered || (!k.message.empty() && k.message.rfind(name, 0) == 0);
            CHECK(covered, "b3-08: a setting of the Settings page that changed_settings.hpp does not know: " + name);
        }
    }
    return 0;
}
