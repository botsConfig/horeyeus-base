// Tests for ideas package 1. Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/command_palette.hpp"
#include "../src/keybinds.hpp"
#include "../src/content_scripts.hpp"
#include "../src/navigation.hpp"
#include "../src/page_messages.hpp"
#include "../src/web_suggest.hpp"
#include "../src/port_common.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/tools_pages.hpp"
#include "../src/sessions_store.hpp"
#include "../src/site_prefs.hpp"
#include "../src/password_gen.hpp"
#include "../src/reading_list.hpp"
#include "../src/bookmarks.hpp"
#include "../src/search_keywords.hpp"
#include <map>
#include <set>

static bool pkg1_default_has(const char* action, const char* combo) {
    const auto* a = horeyeus::keybinds::find_action(action);
    if (!a) return false;
    for (const auto& c : a->defaults) if (c == combo) return true;
    return false;
}

static int run_pkg1_tests() {
    namespace kb = horeyeus::keybinds;
    namespace ab = horeyeus::addrbar;

    // B8: New Window, Ctrl+N
    CHECK(kb::find_action("new_window") != nullptr, "new_window action exists");
    CHECK(pkg1_default_has("new_window", "ctrl+n"), "new_window defaults to Ctrl+N");
    {
        kb::Keymap km;
        CHECK(km.match(true, false, false, false, "n") == "new_window", "Ctrl+N resolves to new_window");
    }

    // A23: reopen closed window
    CHECK(pkg1_default_has("reopen_window", "ctrl+shift+n"), "reopen_window defaults to Ctrl+Shift+N");

    // B10: address bar focus aliases
    CHECK(pkg1_default_has("focus_url", "ctrl+l"), "focus_url keeps Ctrl+L");
    CHECK(pkg1_default_has("focus_url", "alt+d"), "focus_url has Alt+D");
    CHECK(pkg1_default_has("focus_url", "f6"), "focus_url has F6");
    CHECK(pkg1_default_has("focus_url", "ctrl+e"), "focus_url has Ctrl+E");
    {
        kb::Keymap km;
        CHECK(km.match(false, true, false, false, "d") == "focus_url", "Alt+D resolves to focus_url");
        CHECK(km.match(false, false, false, false, "F6") == "focus_url", "F6 resolves to focus_url");
        CHECK(km.match(true, false, false, false, "e") == "focus_url", "Ctrl+E resolves to focus_url");
    }

    // B11: tab keys
    CHECK(pkg1_default_has("next_tab", "ctrl+tab"), "next_tab keeps Ctrl+Tab");
    CHECK(pkg1_default_has("next_tab", "ctrl+page_down"), "next_tab has Ctrl+PageDown");
    CHECK(pkg1_default_has("prev_tab", "ctrl+shift+tab"), "prev_tab keeps Ctrl+Shift+Tab");
    CHECK(pkg1_default_has("prev_tab", "ctrl+page_up"), "prev_tab has Ctrl+PageUp");
    CHECK(pkg1_default_has("move_tab_right", "ctrl+shift+page_down"), "move_tab_right has Ctrl+Shift+PageDown");
    CHECK(pkg1_default_has("move_tab_left", "ctrl+shift+page_up"), "move_tab_left has Ctrl+Shift+PageUp");
    {
        kb::Keymap km;
        CHECK(km.match(true, false, false, false, "Page_Down") == "next_tab", "Ctrl+PageDown resolves to next_tab");
        CHECK(km.match(true, false, false, false, "Page_Up") == "prev_tab", "Ctrl+PageUp resolves to prev_tab");
        CHECK(km.match(true, false, true, false, "Page_Down") == "move_tab_right", "Ctrl+Shift+PageDown moves right");
        CHECK(km.match(true, false, true, false, "Page_Up") == "move_tab_left", "Ctrl+Shift+PageUp moves left");
    }

    // No two actions share a default binding; every default is canonical and safe.
    {
        std::vector<std::pair<std::string, std::string>> seen;  // combo, action
        for (const auto& a : kb::actions()) {
            for (const auto& c : a.defaults) {
                CHECK(kb::canonical(c) == c, std::string("default is canonical: ") + c);
                CHECK(kb::is_safe(c), std::string("default is safe: ") + c);
                for (const auto& [sc, sa] : seen)
                    CHECK(sc != c, std::string("default ") + c + " is bound to both " + sa + " and " + a.id);
                seen.emplace_back(c, a.id);
            }
        }
    }

    // Default-key clash coverage over ALL actions (keybinds::actions()): a combination may be used once in the whole table,
    // also not twice inside one action, and the default keymap must resolve every default back to its own action, both by
    // combo text (action_for) and by a real key press (match). Other files check single actions; this one checks the table.
    {
        kb::Keymap km;
        std::map<std::string, std::string> owner;  // canonical combo -> "action_id"
        size_t total = 0;
        for (const auto& a : kb::actions()) {
            std::set<std::string> in_action;
            for (const auto& raw : a.defaults) {
                const std::string c = kb::canonical(raw);
                ++total;
                CHECK(!c.empty(), std::string("clash scan: default '") + raw + "' of " + a.id + " is not a valid combo");
                CHECK(in_action.insert(c).second, std::string("clash scan: ") + a.id + " lists " + c + " twice");
                auto [it, fresh] = owner.emplace(c, a.id);
                CHECK(fresh, std::string("clash scan: ") + c + " is the default of both " + it->second + " and " + a.id);
                CHECK(km.action_for(c) == a.id, std::string("clash scan: default keymap resolves ") + c + " to '" + km.action_for(c) +
                                                    "', not to " + a.id);
                // Same combo through a key press (taps like shift_r are lone modifiers and have no press form).
                std::vector<std::string> parts;
                std::string cur;
                for (char ch : c) { if (ch == '+') { parts.push_back(cur); cur.clear(); } else cur.push_back(ch); }
                parts.push_back(cur);
                if (parts.size() == 1 && parts[0].find("shift") != std::string::npos) continue;
                bool ctrl = false, alt = false, shift = false, super = false;
                for (size_t i = 0; i + 1 < parts.size(); ++i) {
                    ctrl = ctrl || parts[i] == "ctrl"; alt = alt || parts[i] == "alt";
                    shift = shift || parts[i] == "shift"; super = super || parts[i] == "super";
                }
                CHECK(km.match(ctrl, alt, shift, super, parts.back()) == a.id,
                      std::string("clash scan: pressing ") + c + " does not trigger " + a.id + " (got '" +
                          km.match(ctrl, alt, shift, super, parts.back()) + "')");
            }
        }
        CHECK(total > 50 && owner.size() == total, "clash scan covers every default (" + std::to_string(total) + ")");
    }

    // FIX-3: a failed load is never "Secure"
    CHECK(ab::security_state("https://example.com/", false) == ab::Security::Secure, "https page is Secure");
    CHECK(ab::security_state("https://example.com/", true) == ab::Security::NotSecure, "failed https load is not Secure");
    CHECK(ab::security_state("horeyeus://home/", true) == ab::Security::NotSecure, "failed local load is not Local");
    CHECK(ab::security_state("horeyeus://home/", false) == ab::Security::Local, "built-in page is Local");
    CHECK(ab::security_state("http://example.com/", false) == ab::Security::NotSecure, "http is Not secure");
    CHECK(ab::security_state("goudp://x", false) == ab::Security::Driftline, "goudp is Driftline");
    CHECK(ab::security_state("goudp://x", true) == ab::Security::NotSecure, "failed goudp is not Driftline");
    CHECK(ab::security_state("", false) == ab::Security::NotSecure, "empty address is Not secure");

    // Wiring item 1: engine names, scripts the browser injects, scroll message whitelist
    CHECK(horeyeus::is_known_engine("DDG") && horeyeus::is_known_engine("brave"), "known engines accepted case-insensitively");
    CHECK(!horeyeus::is_known_engine("bing") && !horeyeus::known_engines_hint().empty(), "unknown engine has a hint");
    {
        const auto* sp = horeyeus::page_messages::find("scroll-pos:");
        CHECK(sp && (sp->ports & horeyeus::page_messages::kLinux), "scroll-pos: is handled on Linux");
        CHECK(horeyeus::scroll_restore_js(120).find("120") != std::string::npos, "scroll restore script carries the offset");
        CHECK(!horeyeus::force_dark_css().empty() && !horeyeus::force_dark_guard_js().empty(), "force dark css and guard exist");
        CHECK(!horeyeus::vim_scroll_js().empty() && !horeyeus::reader_extract_js().empty(), "vim scroll and reader scripts exist");
    }

    // Wiring item 2: recently-used hookups
    CHECK(horeyeus::should_query_web_suggest("weather in paris", false), "ordinary search may query live suggestions");
    CHECK(!horeyeus::should_query_web_suggest("weather in paris", true), "private tab never queries live suggestions");
    CHECK(!horeyeus::should_query_web_suggest("user@example.com", false), "email-like text never leaves the machine");
    CHECK(horeyeus::should_record_history("https://example.com/", false) && !horeyeus::should_record_history("https://example.com/", true),
          "history is not recorded for private tabs");
    CHECK(!horeyeus::should_record_history("horeyeus://home/", false), "internal pages are not recorded in history");
    CHECK(horeyeus::port::download_failure_reason("g-io-error-quark", 39, "x") == "Network problem", "download failure text for refused connection");
    CHECK(horeyeus::port::download_failure_reason("g-io-error-quark", 19, "x") == "Cancelled", "download failure text for cancel");
    {
        horeyeus::HoreyeusExtension e;
        CHECK(!horeyeus::validate_pext(e).empty(), "an extension without a name gets a warning");
    }

    // Wiring item 3: Delete browsing data
    CHECK(pkg1_default_has("clear_data", "ctrl+shift+delete"), "clear_data defaults to Ctrl+Shift+Delete");
    CHECK(pkg1_default_has("view_source", "ctrl+u"), "view_source defaults to Ctrl+U");
    {
        int uses = 0;
        for (const auto& a : kb::actions()) for (const auto& c : a.defaults) if (c == "ctrl+shift+delete") ++uses;
        CHECK(uses == 1, "Ctrl+Shift+Delete is bound to one action only");
        kb::Keymap km;
        CHECK(km.match(true, false, true, false, "delete") == "clear_data", "Ctrl+Shift+Delete resolves to clear_data");
    }
    CHECK(horeyeus::valid_clear_data_payload("{\"items\":[\"history\",\"cache\"],\"range\":\"day\"}"), "a good clear-data payload passes");
    CHECK(!horeyeus::valid_clear_data_payload("{\"items\":[\"passwords\"],\"range\":\"day\"}"), "an unknown clear-data item is refused");
    CHECK(!horeyeus::valid_clear_data_payload("{\"items\":[\"history\"],\"range\":\"year\"}"), "an unknown clear-data range is refused");
    { const auto* m = horeyeus::page_messages::find("clear-data:"); CHECK(m && (m->ports & horeyeus::page_messages::kLinux), "clear-data: is handled on Linux"); }

    // Wiring items 4 and 5: site settings
    {
        horeyeus::SitePrefs sp;
        sp.set_user_agent("example.com", horeyeus::find_ua_preset("firefox-linux")->ua);
        CHECK(sp.user_agent("example.com").find("Firefox") != std::string::npos, "a site user agent is stored");
        CHECK(sp.user_agent("other.org").empty(), "other sites keep the default user agent");
        sp.set_permission("example.com", "camera", horeyeus::Perm::Allow);
        CHECK(sp.permission("example.com", "camera") == horeyeus::Perm::Allow && sp.permission("example.com", "microphone") == horeyeus::Perm::Ask,
              "permissions are per kind");
        CHECK(horeyeus::SitePrefs::host_of("https://www.Example.com:8443/a?b") == "example.com", "site host key drops www, port and case");
        CHECK(horeyeus::find_ua_preset("nope") == nullptr, "an unknown user agent preset is refused");
    }

    // Wiring item 9: sessions
    {
        CHECK(horeyeus::sanitize_session_name("../x") == "x", "session names lose path parts");
        CHECK(horeyeus::sanitize_session_name("..").empty(), "a dots-only session name is empty");
        const auto* m = horeyeus::page_messages::find("session-open:");
        CHECK(m && (m->ports & horeyeus::page_messages::kLinux), "session-open: is handled on Linux");
        CHECK(horeyeus::page_messages::find("session-save") == nullptr, "no bare session-save entry");
    }

    // Wiring items 10 and 11
    {
        for (const char* name : {"cookie-delete:", "bookmark-edit:", "bookmark-move:", "clear-site-data:"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string(name) + " is handled on Linux");
        }
    }

    // Wiring item 12: settings messages
    {
        for (const char* name : {"cfg_startup_url:", "cfg_spell_langs:", "cfg_filter_list:", "cfg_ask_download:", "cfg_adblock:", "cfg_spell:"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string(name) + " is handled on Linux");
        }
        CHECK(horeyeus::UserConfig::valid_startup_url("https://example.org/start"), "a web start-up address is valid");
        CHECK(!horeyeus::UserConfig::valid_startup_url("javascript:alert(1)"), "a script start-up address is refused");
        CHECK(horeyeus::UserConfig::sanitize_spell_languages("en_us, DE-de") == "en_US,de_DE", "spell languages are cleaned");
    }

    // Wiring items 13 and 14
    {
        for (const char* name : {"totp-set:", "totp-refresh:", "vault-export", "cfg_reset_defaults"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string(name) + " is handled on Linux");
        }
        CHECK(horeyeus::page_messages::find("totp-refresh") == nullptr && horeyeus::page_messages::find("vault-export:") == nullptr,
              "the stray entries no page posts are gone");
        CHECK(horeyeus::http_fallback_for("https://example.org/a", "g-io-error-quark", 39, false, "Connection refused").value_or("") == "http://example.org/a",
              "a refused connection offers the http address");
        CHECK(!horeyeus::http_fallback_for("https://example.org/", "g-io-error-quark", 39, true, "").has_value(), "a TLS error never offers http");
        CHECK(!horeyeus::http_fallback_for("http://example.org/", "g-io-error-quark", 39, false, "").has_value(), "an http address gets no second fallback");
    }

    // Wiring (third coder) item 1: the new settings messages
    {
        for (const char* name : {"cfg_smooth_scroll:", "cfg_min_font:", "cfg_bmbar_mode:", "reload_tabs", "cfg_unload_minutes:", "cfg_clear_cookies_exit:", "cfg_cookie_keep:", "cfg_autofill:", "password-generate:", "autofill-save:", "autofill-delete", "hide-element:", "history-export:", "import-bookmarks-html", "set-default-browser"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string(name) + " is handled on Linux");
        }
        for (const char* name : {"cfg_gestures:"})
            CHECK(horeyeus::page_messages::find(name) != nullptr, std::string(name) + " is on the whitelist");
        CHECK(horeyeus::UserConfig::clamp_min_font_size(0) == 0 && horeyeus::UserConfig::clamp_min_font_size(5) == 9 &&
                  horeyeus::UserConfig::clamp_min_font_size(99) == 24, "the smallest text size is 0 or 9..24");
        horeyeus::UserConfig c;
        CHECK(c.bookmarks_bar_mode_effective() == "never", "the bookmarks bar is off by default");
        CHECK(c.set_bookmarks_bar_mode("new_tab_only") && c.bookmarks_bar_mode_effective() == "new_tab_only" && !c.bookmarks_bar_enabled,
              "new_tab_only keeps the boolean off");
        CHECK(!c.set_bookmarks_bar_mode("sometimes") && c.bookmarks_bar_mode_effective() == "new_tab_only", "an unknown mode changes nothing");
        CHECK(c.set_bookmarks_bar_mode("always") && c.bookmarks_bar_enabled, "always sets the boolean");
        // the router keeps a fragment: it only uses the part before ? and # to pick the page
        CHECK(horeyeus::normalize_browser_input("horeyeus://settings#privacy", c) == "horeyeus://settings#privacy",
              "the address bar keeps the #fragment of a settings address");
    }

    // Wiring item 2: memory saver choice of tabs
    {
        namespace pt = horeyeus::port;
        std::vector<pt::TabActivity> v(5);
        for (size_t i = 0; i < v.size(); ++i) { v[i].id = i + 1; v[i].last_active = 1000; }
        v[1].pinned = true; v[2].playing_audio = true; v[3].is_current = true;
        const auto due = pt::tabs_to_unload(v, 1000 + 16 * 60, 15);
        CHECK(due.size() == 2 && due[0] == 1 && due[1] == 5, "only the idle tabs that is not pinned, audible or current is unloaded");
        CHECK(pt::tabs_to_unload(v, 1000 + 16 * 60, 0).empty() && pt::tabs_to_unload(v, 1000 + 60, 15).empty(), "off or too early unloads nothing");
        CHECK(horeyeus::UserConfig::valid_unload_idle_minutes(30) && !horeyeus::UserConfig::valid_unload_idle_minutes(7), "unload minutes are 0, 15, 30 or 60");
    }

    // Wiring item 3: cookies kept when the browser closes
    {
        horeyeus::UserConfig c;
        c.cookie_keep_sites = horeyeus::UserConfig::sanitize_cookie_keep_sites("Example.com, www.keep.org;bad");
        CHECK(c.keeps_cookies_for("example.com") && c.keeps_cookies_for("login.example.com") && c.keeps_cookies_for("keep.org"), "kept sites and their subdomains keep cookies");
        CHECK(!c.keeps_cookies_for("notexample.com") && !c.keeps_cookies_for("other.net") && !c.keeps_cookies_for(""), "other sites lose cookies");
    }

    // Wiring item 5: passwords and autofill
    {
        const std::string pw = horeyeus::generate_password(20, true);
        CHECK(pw.size() == 20, "the page password button gets 20 characters");
        CHECK(horeyeus::generate_password(5, false).size() == 8 && horeyeus::generate_password(500, true).size() == 128, "generated length is clamped");
        CHECK(horeyeus::UserConfig::valid_autofill_profile("{\"name\":\"A\"}") && !horeyeus::UserConfig::valid_autofill_profile("[1]"), "an address profile is a one-line object");
        CHECK(horeyeus::new_password_offer_js().find("__horeyeusPasswordReceiver") != std::string::npos, "the offer script defines the one-shot receiver");
    }

    // Wiring items 6 and 7: element hiding and small actions
    {
        CHECK(horeyeus::page_messages::find("hide-element") == nullptr, "no bare hide-element entry");
        for (const char* id : {"copy_text_link", "print_selection", "copy_markdown", "hide_element", "add_search_keyword"})
            CHECK(kb::find_action(id) != nullptr, std::string(id) + " is a shortcut action");
        CHECK(pkg1_default_has("copy_text_link", "ctrl+alt+c") && pkg1_default_has("print_selection", "ctrl+alt+p") &&
                  pkg1_default_has("copy_markdown", "ctrl+alt+m") && pkg1_default_has("hide_element", "ctrl+alt+h"), "the small actions have default keys");
        // no default combo is used by two actions
        std::map<std::string, std::string> seen;
        for (const auto& a : kb::actions())
            for (const auto& c : a.defaults) {
                CHECK(!seen.count(c), "default shortcut " + c + " is used by " + seen[c] + " and " + a.id);
                seen[c] = a.id;
            }
        CHECK(horeyeus::hide_selector_is_safe("div.ad-banner") && !horeyeus::hide_selector_is_safe("@import x"), "selectors are checked before they are stored");
        CHECK(horeyeus::search_form_info_js().find("action") != std::string::npos, "the search box script reports the form action");
        const auto kw = horeyeus::keyword_from_form("https://search.example.com/find", "get", "q", {{"lang", "en"}});
        CHECK(kw && kw->name == "search.example.com" && kw->url_template.find("q=%s") != std::string::npos, "a GET search form becomes a keyword template");
        CHECK(!horeyeus::keyword_from_form("https://example.com/s", "post", "q", {}), "a POST form is refused");
    }

    // Wiring item 8: export, bookmark import, default browser
    {
        CHECK(horeyeus::page_messages::find("import-bookmarks-html:") == nullptr && horeyeus::page_messages::find("set-default-browser:") == nullptr,
              "only the forms the pages post stay on the whitelist");
        const auto rows = horeyeus::parse_netscape_bookmarks("<DL><DT><H3>Dev</H3><DL><DT><A HREF=\"https://a.example/\">A</A></DL></DL>");
        CHECK(rows.size() == 1 && rows[0].url == "https://a.example/" && rows[0].folder == "Dev", "a Netscape bookmarks file is read with its folder");
    }

    // Wiring item 9: offline reading copies
    {
        const auto f = horeyeus::offline_file_for("/base/reading_offline", "https://example.com/a/../b?x=1");
        CHECK(f.parent_path() == "/base/reading_offline" && f.extension() == ".mhtml", "an offline copy lies directly in the offline folder");
        CHECK(horeyeus::offline_file_for("/d", "https://a.example/") != horeyeus::offline_file_for("/d", "https://b.example/"), "two addresses never share a copy");
    }
    return 0;
}
