// Tests for ideas package 2 (config fields, settings, onboarding and start page). Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/bookmarks.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/page_messages.hpp"
#include "../src/privacy_manager.hpp"
#include "../src/ui_i18n.hpp"

#include <cmath>
#include <string>

static bool pkg2_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static int run_pkg2_round2_tests();

static int run_pkg2_tests() {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (run_pkg2_round2_tests() != 0) return 1;

    // ==================== B5: SESSION-ONLY SWITCHES ARE SAVED NOW ====================
    {
        horeyeus::UserConfig fresh;
        CHECK(!fresh.isolate_tabs && !fresh.tor_whole_browser && !fresh.js_blocker_enabled, "B5: the privacy switches default to off");
        CHECK(fresh.ui_scale == 1.0, "B5: ui_scale defaults to 1.0");
        horeyeus::UserConfig a;
        a.isolate_tabs = true;
        a.tor_whole_browser = true;
        a.js_blocker_enabled = true;
        a.set_ui_scale(1.5);
        const std::string text = a.export_config_text();
        CHECK(pkg2_has(text, "isolate_tabs=1\n") && pkg2_has(text, "tor_whole_browser=1\n") && pkg2_has(text, "js_blocker_enabled=1\n"),
              "B5: the three switches are written to the config text");
        horeyeus::UserConfig b;
        b.import_config_text(text);
        CHECK(b.isolate_tabs && b.tor_whole_browser && b.js_blocker_enabled && b.ui_scale == 1.5, "B5: the switches and ui_scale survive a round trip");
        b.reset_session_privacy_controls();  // what main() calls after load
        CHECK(b.isolate_tabs && b.tor_whole_browser && b.js_blocker_enabled && b.ui_scale == 1.5,
              "B5: the start-up helper no longer clears the switches or ui_scale");
        b.ui_scale = 99.0;
        b.reset_session_privacy_controls();
        CHECK(b.ui_scale == 2.0, "B5: a too large ui_scale is clamped to 2.0");
        b.ui_scale = std::nan("");
        b.reset_session_privacy_controls();
        CHECK(b.ui_scale == 1.0, "B5: ui_scale that is not a number falls back to 1.0");
        horeyeus::UserConfig c;
        c.import_config_text("ui_scale=0.1\n");
        CHECK(c.ui_scale == 0.75, "B5: a tiny ui_scale in the file is clamped");
        // save() and load() on disk
        const fs::path dir = test_tmp_path("horeyeus_test_pkg2_cfg");
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        horeyeus::UserConfig d;
        d.isolate_tabs = true;
        d.js_blocker_enabled = true;
        d.save((dir / "config.ini").string());
        horeyeus::UserConfig e;
        e.load((dir / "config.ini").string());
        CHECK(e.isolate_tabs && !e.tor_whole_browser && e.js_blocker_enabled, "B5: save() and load() keep the switches");
        fs::remove_all(dir, ec);
#if !defined(_WIN32)
        // config.ini holds an address and keywords: owner read/write only, never wider, even over an old file
        {
            const fs::path pdir = horeyeus::platform::temp_root_dir() / ("horeyeus_test_pkg2_priv_" + std::to_string(::getpid()));
            fs::remove_all(pdir, ec);
            fs::create_directories(pdir, ec);
            const fs::path cfg = pdir / "config.ini";
            horeyeus::UserConfig pc;
            pc.search_keywords = "w=https://w.example/?q=%s";
            pc.cookie_keep_sites = "keep.example";
            pc.save(cfg.string());
            const auto owner_rw = fs::perms::owner_read | fs::perms::owner_write;
            CHECK((fs::status(cfg).permissions() & fs::perms::mask) == owner_rw,
                  "cfg private: a new config.ini is owner read/write only");
            CHECK(!fs::exists(pdir / "config.ini.tmp"), "cfg private: no temp file left behind");
            // an old world-readable file is replaced by a private one on save
            fs::permissions(cfg, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read,
                            fs::perm_options::replace, ec);
            CHECK((fs::status(cfg).permissions() & fs::perms::mask) == (owner_rw | fs::perms::group_read | fs::perms::others_read),
                  "cfg private: test setup made the file 0644");
            pc.save(cfg.string());
            CHECK((fs::status(cfg).permissions() & fs::perms::mask) == owner_rw,
                  "cfg private: an existing 0644 config.ini becomes 0600 on save");
            horeyeus::UserConfig back;
            back.load(cfg.string());
            CHECK(back.cookie_keep_sites == "keep.example", "cfg private: the private file still loads");
            fs::remove_all(pdir, ec);
        }
#endif
    }

    // ==================== B18 / A21: NEW SETTINGS FIELDS ====================
    {
        horeyeus::UserConfig fresh;
        CHECK(fresh.confirm_close_tabs, "B18: confirm_close_tabs defaults to true");
        CHECK(!fresh.force_dark_web, "A21: force_dark_web defaults to false");
        horeyeus::UserConfig a;
        a.confirm_close_tabs = false;
        a.force_dark_web = true;
        horeyeus::UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(!b.confirm_close_tabs && b.force_dark_web, "B18/A21: both fields round-trip");
        horeyeus::UserConfig c;
        c.import_config_text("confirm_close_tabs=1\nforce_dark_web=0\n");
        CHECK(c.confirm_close_tabs && !c.force_dark_web, "B18/A21: both fields read back from 1 and 0");
        // protected defaults stay as they were
        CHECK(!fresh.hardware_acceleration && !fresh.vim_mode_enabled && !fresh.strip_tracking_params && !fresh.auto_fullscreen_videos,
              "protected defaults are unchanged");
    }

    // ==================== B17: HIDDEN TOP SITES (CONFIG) ====================
    {
        horeyeus::UserConfig a;
        CHECK(a.hidden_top_sites.empty(), "B17: hidden_top_sites defaults to empty");
        CHECK(a.hide_top_site("WWW.Example.com") && a.hide_top_site("news.example.org:8080") && a.hide_top_site("example.com"),
              "B17: hosts are accepted and de-duplicated");
        CHECK(a.hidden_top_sites == "example.com\nnews.example.org", "B17: hosts are lower-case, without www. and port, one per line");
        CHECK(!a.hide_top_site("bad host/../x") && !a.hide_top_site("") && !a.hide_top_site("a b"), "B17: a bad host is refused");
        CHECK(a.is_top_site_hidden("https://www.example.com/page?q=1") && a.is_top_site_hidden("news.example.org") && !a.is_top_site_hidden("other.org"),
              "B17: is_top_site_hidden accepts addresses and hosts");
        const std::string text = a.export_config_text();
        CHECK(pkg2_has(text, "hidden_top_sites=example.com\\nnews.example.org\n"), "B17: the list is one escaped line in the config text");
        horeyeus::UserConfig b;
        b.import_config_text(text);
        CHECK(b.hidden_top_sites == a.hidden_top_sites, "B17: hidden_top_sites round-trips");
        horeyeus::UserConfig c;
        c.import_config_text("hidden_top_sites=Good.com\\n<script>\\nbad host\\ngood.com\\n..\\nwww.second.net\n");
        CHECK(c.hidden_top_sites == "good.com\nsecond.net", "B17: junk lines in the file are dropped and the rest is cleaned");
        CHECK(a.unhide_top_site("example.com") && !a.unhide_top_site("example.com") && a.hidden_top_sites == "news.example.org", "B17: unhide removes one host");
        horeyeus::UserConfig many;
        for (int i = 0; i < 230; ++i) many.hide_top_site("h" + std::to_string(i) + ".example");
        CHECK(horeyeus::UserConfig::split_top_site_hosts(many.hidden_top_sites).size() == horeyeus::UserConfig::kMaxHiddenTopSites, "B17: the list is capped");
    }

    // ==================== A9: SEARCH KEYWORDS (CONFIG AND PAGE) ====================
    {
        horeyeus::UserConfig fresh;
        CHECK(fresh.search_keywords.empty(), "A9: search_keywords defaults to empty (built-in keywords)");
        horeyeus::UserConfig a;
        a.search_keywords = "w\tWikipedia\thttps://en.wikipedia.org/?search=%s\nx\\y\r\nz";  // newlines and a backslash must survive
        const std::string text = a.export_config_text();
        size_t at = text.find("search_keywords=");
        CHECK(at != std::string::npos && text.find('\n', at) != std::string::npos &&
                  text.substr(at, text.find('\n', at) - at).find('\r') == std::string::npos,
              "A9: the value stays on one line");
        horeyeus::UserConfig b;
        b.import_config_text(text);
        CHECK(b.search_keywords == a.search_keywords, "A9: search_keywords round-trips byte for byte");
        horeyeus::UserConfig c;
        c.import_config_text("search_keywords=" + std::string(20000, 'a') + "\n");
        CHECK(c.search_keywords.empty(), "A9: an oversized value is ignored");

        // the payload the settings page posts
        const auto rows = horeyeus::parse_search_keywords_payload(
            "w,Wikipedia,https%3A%2F%2Fen.wikipedia.org%2Fw%2Findex.php%3Fsearch%3D%25s|"
            "BAD!,Name,https%3A%2F%2Fexample.com%2F%3Fq%3D%25s|"
            "x,NoPlaceholder,https%3A%2F%2Fexample.com%2F|"
            "w,Duplicate,https%3A%2F%2Fexample.com%2F%3Fq%3D%25s|"
            "yt,You%20Tube,https%3A%2F%2Fwww.youtube.com%2Fresults%3Fsearch_query%3D%25s|"
            "ev,Evil,http%3A%2F%2Fexample.com%2F%3Fq%3D%25s|nocommas");
        CHECK(rows.size() == 2 && rows[0].key == "w" && rows[0].url == "https://en.wikipedia.org/w/index.php?search=%s" &&
                  rows[1].key == "yt" && rows[1].name == "You Tube",
              "A9: the posted list is decoded and every bad row is dropped");
        CHECK(horeyeus::parse_search_keywords_payload("").empty(), "A9: an empty payload means no rows (reset)");
    }

    // ==================== PAGES ====================
    const fs::path dir = test_tmp_path("horeyeus_test_pkg2_pages");
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager em;
    em.init((dir / "extensions").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());

    // ---- B3 history wording, B18/A21 toggles, B16 links, B4 search, A9 rows ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "Pages you visit are forgotten when you close PEROW.") && !pkg2_has(html, "Browsing history is saved on this device"),
              "B3: the history text says what happens");
        CHECK(!pkg2_has(html, "this session&rsquo;s history") && !pkg2_has(html, "this session's history"), "B3: the old session-history text is gone");
        CHECK(pkg2_has(html, "Ask before closing a window with several tabs") && pkg2_has(html, "data-post=\"cfg_confirm_close\" checked"),
              "B18: the confirm-close toggle is shown and on by default");
        CHECK(pkg2_has(html, "Make websites dark (experimental)") && pkg2_has(html, "data-post=\"cfg_force_dark\" onchange"),
              "A21: the dark-websites toggle is shown and off by default");
        horeyeus::UserConfig on = cfg;
        on.confirm_close_tabs = false;
        on.force_dark_web = true;
        const std::string html2 = horeyeus::build_settings_page_html(on, em, "general", &pm);
        CHECK(pkg2_has(html2, "data-post=\"cfg_confirm_close\" onchange") && pkg2_has(html2, "data-post=\"cfg_force_dark\" checked"),
              "B18/A21: the toggles follow the saved values");
        CHECK(pkg2_has(html, "href=\"perow://site-settings\"") && pkg2_has(html, "href=\"perow://clear-data\"") &&
                  pkg2_has(html, "href=\"perow://recently-closed\""),
              "B16: the privacy section links to the new tools");
        CHECK(pkg2_has(html, "id=\"s-q\"") && pkg2_has(html, "No settings match") && pkg2_has(html, "function filterSettings") &&
                  pkg2_has(html, "e.key!=='/'") && pkg2_has(html, "e.key==='Escape'"),
              "B4: the search box, its filter, the / shortcut and Esc are in the page");
        // A9: built-in rows when none are passed
        for (const char* k : {"w|Wikipedia|https://en.wikipedia.org/", "ddg|DuckDuckGo|", "b|Brave|", "sp|Startpage|", "gh|GitHub|https://github.com/", "yt|YouTube|"}) {
            const std::string spec = k;
            const size_t p1 = spec.find('|'), p2 = spec.find('|', p1 + 1);
            CHECK(pkg2_has(html, "data-kw=\"key\" maxlength=\"12\" spellcheck=\"false\" value=\"" + spec.substr(0, p1) + "\"") &&
                      pkg2_has(html, "value=\"" + spec.substr(p1 + 1, p2 - p1 - 1) + "\""),
                  "A9: default keyword row " + spec.substr(0, p1) + " is listed");
        }
        CHECK(pkg2_has(html, "type <kbd>w cats</kbd>") && pkg2_has(html, "cfg_search_keywords:"), "A9: how to use it and the posting call are in the page");
        // custom rows replace the defaults
        const std::vector<horeyeus::SettingsKeywordRow> mine = {{"zz", "My <Site>", "https://example.com/?q=%s"}};
        const std::string html3 = horeyeus::build_settings_page_html(cfg, em, "general", &pm, horeyeus::AccountSession(), false, &mine);
        CHECK(pkg2_has(html3, "value=\"zz\"") && pkg2_has(html3, "My &lt;Site&gt;") && !pkg2_has(html3, "value=\"Brave\""),
              "A9: rows passed in are rendered, escaped, instead of the defaults");
    }

    // ---- B6 restore checkbox and B19 shortcuts in onboarding ----
    {
        const std::string html = horeyeus::build_onboarding_page_html(cfg);
        CHECK(pkg2_has(html, "Reopen my tabs when PEROW starts") && pkg2_has(html, "name=\"restore\"") && pkg2_has(html, "cfg_restore_tabs:"),
              "B6: onboarding has the restore checkbox bound to restore_tabs");
        CHECK(!pkg2_has(html, "name=\"restore\" value=\"1\" checked") && pkg2_has(html, "START_RESTORE=false"), "B6: the box is unticked by default");
        horeyeus::UserConfig on = cfg;
        on.restore_tabs = true;
        const std::string html2 = horeyeus::build_onboarding_page_html(on);
        CHECK(pkg2_has(html2, "name=\"restore\" value=\"1\" checked") && pkg2_has(html2, "START_RESTORE=true"), "B6: the box shows a saved choice");
        CHECK(!cfg.restore_tabs, "B6: restore_tabs stays off by default");
        const std::pair<const char*, const char*> keys[] = {{"Ctrl+T", "New tab"}, {"Ctrl+L", "Address bar"}, {"Ctrl+K", "Quick find"},
                                                            {"Ctrl+Shift+T", "Reopen closed tab"}, {"Ctrl+D", "Bookmark"}};
        for (const auto& k : keys)  // spelled as this platform writes shortcuts
            CHECK(pkg2_has(html, "<b>" + horeyeus::shortcut_kbd(k.first) + "</b><span>" + k.second), std::string("B19: onboarding lists the shortcut ") + k.first);
        CHECK(pkg2_has(html, "href=\"perow://settings/?tab=shortcuts\"") && pkg2_has(html, "See all shortcuts"), "B19: the link to all shortcuts is there");
    }

    // ---- B17 start page tiles ----
    {
        horeyeus::BookmarkManager bm;
        bm.init((dir / "bookmarks.txt").string());
        bm.add_or_update_page("https://keep.example.com/a", "Keep");
        bm.add_or_update_page("https://gone.example.com/b", "Gone");
        horeyeus::UserConfig c;
        const std::string before = horeyeus::build_home_page_html(bm, c, &pm);
        CHECK(pkg2_has(before, "gone.example.com") && pkg2_has(before, "data-host=\"gone.example.com\""), "B17: a top-site tile has its remove mark");
        CHECK(pkg2_has(before, "TOP_SITE_MSG='top-site-hide'") && pkg2_has(before, "{host:host,undo:true}"), "B17: the page posts top-site-hide, and again with undo:true");
        CHECK(pkg2_has(before, "id=\"tile-undo-btn\"") && pkg2_has(before, "5000"), "B17: an Undo link stays for 5 seconds");
        c.hide_top_site("GONE.example.com");
        const std::string after = horeyeus::build_home_page_html(bm, c, &pm);
        CHECK(!pkg2_has(after, "data-host=\"gone.example.com\"") && pkg2_has(after, "data-host=\"keep.example.com\""), "B17: a hidden host is filtered from the tiles");
    }

    // ---- i18n: every language carries the new text ----
    {
        for (const char* lang : {"fr", "de", "ru", "es", "zh"}) {
            const std::string js = horeyeus::ui_i18n_data::join(horeyeus::ui_i18n_data::dict_parts(lang));
            CHECK(pkg2_has(js, "\"Browsing history is saved on this device (up to 5000 pages). Clear it any time from History.\":\"") &&
                      pkg2_has(js, "\"Reopen my tabs when PEROW starts\":\"") && pkg2_has(js, "\"See all shortcuts\":\"") &&
                      pkg2_has(js, "\"Search keywords\":\"") && pkg2_has(js, "\"Undo\":\""),
                  std::string("i18n: the new texts are translated into ") + lang);
        }
    }

    fs::remove_all(dir, ec);
    return 0;
}

// ==================== ROUND 2 ====================
static int run_pkg2_round2_tests() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = test_tmp_path("horeyeus_test_pkg2_round2");
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager em;
    em.init((dir / "extensions").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());
    horeyeus::BookmarkManager bm;
    bm.init((dir / "bookmarks.txt").string());

    // ---- item 0: the home History row no longer says "this session" ----
    {
        const std::string home = horeyeus::build_home_page_html(bm, cfg, &pm);
        CHECK(pkg2_has(home, "0 pages</span>") && !pkg2_has(home, "pages saved on this device") && !pkg2_has(home, "pages this session"),
              "0: the home History row only counts the pages");
    }

    // ---- B29: reset settings ----
    {
        horeyeus::UserConfig c;
        c.set_theme_by_name("light");
        c.search_engine = "brave";
        c.restore_tabs = true;
        c.hardware_acceleration = true;
        c.isolate_tabs = true;
        c.confirm_close_tabs = false;
        c.hide_top_site("a.example");
        c.search_keywords = "x";
        c.ui_language = "fr";
        c.homepage = "https://example.org";
        c.set_ui_scale(1.5);
        c.beta.prompted = true;
        c.beta.vote_id = "abc";
        const std::string token = c.bridge_token;
        c.reset_to_defaults();
        horeyeus::UserConfig fresh;
        fresh.beta.prompted = true;
        fresh.beta.vote_id = "abc";
        CHECK(c.export_config_text() == fresh.export_config_text(), "B29: after a reset every saved field equals a default-constructed config");
        CHECK(c.bridge_token == token && c.beta.prompted && c.beta.vote_id == "abc", "B29: the bridge token and the first-run flag survive a reset");
        CHECK(!c.hardware_acceleration && !c.vim_mode_enabled && !c.strip_tracking_params && !c.auto_fullscreen_videos, "B29: the protected defaults are unchanged");
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "advanced", &pm);
        CHECK(pkg2_has(html, "Reset settings to defaults") && pkg2_has(html, "id=\"rs-confirm\" hidden") && pkg2_has(html, "post('cfg_reset_defaults')") &&
                  pkg2_has(html, "Yes, reset settings") && !pkg2_has(html, "confirm("),
              "B29: the button, the in-page confirm step and the message are in Advanced");
        CHECK(pkg2_has(html, "bookmarks, history, saved passwords, extensions and downloads are kept"), "B29: the page says what is kept");
    }

    // ---- B30: the search pill names the engine ----
    {
        for (const char* spec : {"ddg=DuckDuckGo", "brave=Brave", "startpage=Startpage", "wikipedia=Wikipedia", "scholar=Scholar", "wiki=Wikipedia"}) {
            const std::string s = spec;
            horeyeus::UserConfig c;
            c.search_engine = s.substr(0, s.find('='));
            const std::string home = horeyeus::build_home_page_html(bm, c, &pm);
            CHECK(pkg2_has(home, "placeholder=\"Search with " + s.substr(s.find('=') + 1) + " or type an address\""), "B30: placeholder names " + s);
        }
        horeyeus::UserConfig custom;
        custom.search_engine = "custom";
        custom.custom_search_url = "https://example.com/search?q=%s";
        CHECK(pkg2_has(horeyeus::build_home_page_html(bm, custom, &pm), "placeholder=\"Search or type an address\""), "B30: a custom engine gets the plain placeholder");
        CHECK(!pkg2_has(horeyeus::build_home_page_html(bm, custom, &pm), "Search or enter a web address\" "), "B30: the old placeholder is gone");
        CHECK(horeyeus::home_search_placeholder("Brave") == "Search with Brave or type an address" && horeyeus::home_search_placeholder("", true) == "Search or type an address", "B30: the helper builds both texts");
    }

    // ---- B32: Run setup again ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "href=\"perow://onboarding/\">Set up PEROW</a>"), "B32: General has a Set up PEROW link to perow://onboarding/");
        CHECK(pkg2_has(horeyeus::build_onboarding_page_html(cfg), "Welcome to PEROW"), "B32: the page behind it is the onboarding page");
    }

    // ---- B66: default zoom as a select of percentages ----
    {
        const std::vector<int> want = {50, 67, 80, 90, 100, 110, 125, 150, 175, 200, 250};
        CHECK(horeyeus::zoom_percent_options() == want, "B66: the zoom choices are 50..250 percent");
        CHECK(std::fabs(horeyeus::zoom_from_percent(67) - 0.67) < 1e-9 && horeyeus::zoom_from_percent(250) == 2.5 && horeyeus::zoom_from_percent(50) == 0.5 &&
                  horeyeus::zoom_from_percent(100) == 1.0,
              "B66: each percentage maps to the stored default_zoom value");
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "browsing", &pm);
        for (int z : want) CHECK(pkg2_has(html, "<option value=\"" + std::to_string(z) + "\"" + (z == 100 ? " selected" : "") + ">" + std::to_string(z) + "%</option>"),
                                 "B66: option " + std::to_string(z) + "% is in the select");
        CHECK(pkg2_has(html, "data-post=\"cfg_zoom\"") && pkg2_has(html, "aria-label=\"Default page zoom\""), "B66: the select posts cfg_zoom");
        horeyeus::UserConfig odd = cfg;
        odd.default_zoom = 1.2;
        const std::string html2 = horeyeus::build_settings_page_html(odd, em, "browsing", &pm);
        CHECK(pkg2_has(html2, "<option value=\"120\" selected>120%</option>"), "B66: a hand-set zoom stays selectable");
    }

    // ---- B38: ask where to save downloads ----
    {
        horeyeus::UserConfig fresh;
        CHECK(!fresh.ask_download_location, "B38: ask_download_location defaults to false");
        horeyeus::UserConfig a;
        a.ask_download_location = true;
        horeyeus::UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.ask_download_location, "B38: ask_download_location round-trips");
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "Ask where to save each file") && pkg2_has(html, "data-post=\"cfg_ask_download\" onchange"), "B38: the toggle is in General, off by default");
        const std::string html2 = horeyeus::build_settings_page_html(a, em, "general", &pm);
        CHECK(pkg2_has(html2, "data-post=\"cfg_ask_download\" checked"), "B38: the toggle follows the saved value");
    }

    // ---- B39: start-up page ----
    {
        using horeyeus::UserConfig;
        CHECK(UserConfig().startup_url.empty(), "B39: startup_url defaults to empty");
        CHECK(UserConfig::valid_startup_url("https://example.com/a?b=1") && UserConfig::valid_startup_url("http://localhost:8080/") &&
                  UserConfig::valid_startup_url("perow://bookmarks/"),
              "B39: http, https and perow:// addresses are accepted");
        for (const char* bad : {"", "javascript:alert(1)", "file:///etc/passwd", "data:text/html,hi", "ftp://example.com/", "about:blank", "https://", "https://a b.com/",
                                "https://example.com/\"x", "example.com", "HTTPS://example.com", "https://example.com/\r\nx=1"})
            CHECK(!UserConfig::valid_startup_url(bad), std::string("B39: rejected: ") + bad);
        UserConfig a;
        a.startup_url = "https://example.org/start";
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.startup_url == "https://example.org/start", "B39: startup_url round-trips");
        UserConfig c;
        c.import_config_text("startup_url=javascript:alert(1)\n");
        CHECK(c.startup_url.empty(), "B39: an invalid value in the file is dropped");
        const std::string html = horeyeus::build_settings_page_html(a, em, "general", &pm);
#if defined(__linux__) && !defined(__APPLE__)
        CHECK(pkg2_has(html, "Open these pages") && pkg2_has(html, "id=\"su-list\"") && pkg2_has(html, "value=\"https://example.org/start\"") &&
                  pkg2_has(html, "post('cfg_startup_pages:'"),
              "B39: the settings row has the address field");
#else
        CHECK(pkg2_has(html, "Open a specific page at start-up") && pkg2_has(html, "id=\"cfg-startup\"") && pkg2_has(html, "value=\"https://example.org/start\"") &&
                  pkg2_has(html, "post('cfg_startup_url:'"),
              "B39: the settings row has the address field");
#endif
    }

    // ---- A41: pop-up blocker maps onto allow_popups ----
    {
        horeyeus::UserConfig fresh;
        CHECK(fresh.allow_popups && !fresh.block_popups(), "A41: pop-ups are allowed by default, as before");
        horeyeus::UserConfig a;
        a.set_block_popups(true);
        CHECK(!a.allow_popups && a.block_popups(), "A41: blocking sets allow_popups to false");
        horeyeus::UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.block_popups() && pkg2_has(a.export_config_text(), "allow_popups=0\n"), "A41: the choice round-trips through the existing allow_popups key");
        const std::string html = horeyeus::build_settings_page_html(a, em, "browsing", &pm);
        CHECK(pkg2_has(html, "Block pop-up windows") && pkg2_has(html, "id=\"cfg-block-popups\" checked") && pkg2_has(html, "post('cfg_popups:'+(this.checked?'0':'1'))") &&
                  pkg2_has(html, "You can allow a site on its own in Site settings."),
              "A41: the toggle is checked when pop-ups are blocked and posts the inverted cfg_popups value");
        CHECK(!pkg2_has(horeyeus::build_settings_page_html(cfg, em, "browsing", &pm), "id=\"cfg-block-popups\" checked"), "A41: the toggle is off by default");
    }

    // ---- A42: spell checking ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(fresh.spell_check && fresh.spell_check_languages.empty(), "A42: spell_check defaults to on, languages to empty");
        CHECK(UserConfig::sanitize_spell_languages(" en_us, DE-de,,xx,en_US,fr,toolongcode,e1,pt_BRA, ru_RU ") == "en_US,de_DE,xx,fr,ru_RU",
              "A42: language codes are normalised, de-duplicated and the bad ones dropped");
        CHECK(UserConfig::sanitize_spell_languages("<script>,a;b").empty(), "A42: junk gives an empty list");
        UserConfig a;
        a.spell_check = false;
        a.spell_check_languages = "en_GB,de_DE";
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(!b.spell_check && b.spell_check_languages == "en_GB,de_DE", "A42: both fields round-trip");
        UserConfig c;
        c.import_config_text("spell_check_languages=de-de, nonsense!\nspell_check=1\n");
        CHECK(c.spell_check && c.spell_check_languages == "de_DE", "A42: the file value is validated");
        UserConfig d;
        d.ui_language = "de";
        CHECK(d.spell_check_language_list() == std::vector<std::string>{"de_DE"}, "A42: empty languages use the interface language");
        CHECK(b.spell_check_language_list() == (std::vector<std::string>{"en_GB", "de_DE"}), "A42: a saved list is used as it is");
        const std::string html = horeyeus::build_settings_page_html(a, em, "browsing", &pm);
        CHECK(pkg2_has(html, "Nothing is sent anywhere.") && pkg2_has(html, "data-post=\"cfg_spell\" onchange") && pkg2_has(html, "id=\"cfg-spell-langs\"") &&
                  pkg2_has(html, "value=\"en_GB,de_DE\"") && pkg2_has(html, "post('cfg_spell_langs:'"),
              "A42: the toggle, the language field and the note are in the page");
        CHECK(pkg2_has(horeyeus::build_settings_page_html(cfg, em, "browsing", &pm), "data-post=\"cfg_spell\" checked"), "A42: the toggle is on by default");
    }

    // ---- A40: filter-list blocking ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(!fresh.adblock_enabled && fresh.filter_list_path.empty(), "A40: blocking is off and no list is set by default");
#if defined(_WIN32)
        const std::string abs_list = "C:\\Users\\me\\easylist.txt";
#else
        const std::string abs_list = "/home/me/easylist.txt";
#endif
        CHECK(UserConfig::valid_filter_list_path(abs_list) && !UserConfig::valid_filter_list_path("") && !UserConfig::valid_filter_list_path("relative/list.txt") &&
                  !UserConfig::valid_filter_list_path("/a\nb") && !UserConfig::valid_filter_list_path(std::string(1100, '/')),
              "A40: only an absolute one-line path is accepted");
        const fs::path list = dir / "easylist.txt";
        { std::ofstream(list) << "||ads.example^\n"; }
        UserConfig a;
        a.adblock_enabled = true;
        a.filter_list_path = list.string();
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.adblock_enabled && b.filter_list_path == a.filter_list_path && b.filter_list_file_exists(), "A40: both fields round-trip and the file is found");
        UserConfig c;
        c.import_config_text("filter_list_path=not/absolute\nadblock_enabled=1\n");
        CHECK(c.adblock_enabled && c.filter_list_path.empty(), "A40: a bad path in the file is dropped");
        const std::string html = horeyeus::build_settings_page_html(a, em, "privacy", &pm);
        CHECK(pkg2_has(html, "Block ads and trackers with a filter list") && pkg2_has(html, "PEROW never downloads a list by itself.") &&
                  pkg2_has(html, "data-post=\"cfg_adblock\" checked") && pkg2_has(html, "id=\"cfg-filter-list\"") && pkg2_has(html, "post('cfg_filter_list:'"),
              "A40: the toggle, the path field and the note are in Privacy");
        UserConfig gone = a;
        gone.filter_list_path = (dir / "missing.txt").string();
        CHECK(pkg2_has(horeyeus::build_settings_page_html(gone, em, "privacy", &pm), "The file was not found. Check the path."), "A40: a missing file is pointed out");
        CHECK(pkg2_has(horeyeus::build_settings_page_html(cfg, em, "privacy", &pm), "data-post=\"cfg_adblock\" onchange"), "A40: the toggle is off by default");
    }

    // ---- A29 + B31: bookmark folders and inline edit ----
    {
        const std::vector<horeyeus::BookmarkPageRow> rows = {
            {"https://top.example/", "Top one", "", "2026-12-01"},
            {"https://a.example/1", "In Work", "Work", "2026-12-02"},
            {"https://b.example/2", "In <Home>", "Home & Garden", "2026-12-03"},
            {"https://a.example/3", "Also Work", "Work", "2026-12-04"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        const size_t top = html.find("data-group=\"\"");
        const size_t home = html.find("<summary>Home &amp; Garden (1)</summary>");
        const size_t work = html.find("<summary>Work (2)</summary>");
        CHECK(top != std::string::npos && home != std::string::npos && work != std::string::npos && top < home && home < work,
              "A29: unfiled bookmarks come first, then the folders in name order, each collapsible");
        CHECK(pkg2_has(html, "<details class=\"folder\" open>") && pkg2_has(html, "data-group=\"Work\""), "A29: folders are collapsible groups");
        CHECK(html.find("Top one") < home && html.find("In Work") > work && html.find("Also Work") > html.find("In Work"), "A29: each row sits in its group");
        CHECK(pkg2_has(html, "data-folder=\"Work\"") && pkg2_has(html, "data-folder=\"\""), "A29: rows carry their folder");
        CHECK(pkg2_has(html, "<option value=\"f:Work\">Work</option>") && pkg2_has(html, "<option value=\"f:Home &amp; Garden\">Home &amp; Garden</option>") &&
                  pkg2_has(html, "<option value=\"new\">New folder&hellip;</option>") && pkg2_has(html, "<label class=\"muted\" for=\"bm-folder\">Folder</label>"),
              "A29: the Folder field offers the existing folders and a new one");
        CHECK(pkg2_has(html, "const BM_MOVE_MSG='bookmark-move'") && pkg2_has(html, "JSON.stringify({url:at,folder:folder})"), "A29: the move message carries url and folder");
        CHECK(pkg2_has(html, "onclick=\"bmEdit(this)\">Edit</button>") == horeyeus::bookmarks_bulk::kDrawn && pkg2_has(html, "id=\"bm-name\"") && pkg2_has(html, "id=\"bm-url\"") &&
                  pkg2_has(html, "class=\"btn btn-primary\">Save</button>") && pkg2_has(html, "data-act=\"cancel\">Cancel</button>"),
              "B31: every row has Edit, and the form has name and address fields and Save / Cancel");
        CHECK(pkg2_has(html, "BM_EDIT_MSG='bookmark-edit'") && pkg2_has(html, "JSON.stringify({old_url:d.url,title:"), "B31: the edit message carries old_url, title and url");
        CHECK(pkg2_has(html, "In &lt;Home&gt;") && !pkg2_has(html, "In <Home>"), "A29: titles are escaped");
        CHECK(pkg2_has(html, "4 bookmarks"), "A29: the count is shown");
        // the old signature still works and puts everything at the top level
        horeyeus::BookmarkManager bm2;
        bm2.init((dir / "bm2.txt").string());
        bm2.add_or_update_page("https://old.example/", "Old");
        const std::string old_html = horeyeus::build_bookmarks_page_html(bm2, cfg);
        CHECK(pkg2_has(old_html, "Old") && pkg2_has(old_html, "data-group=\"\"") && !pkg2_has(old_html, "<details class=\"folder\""), "A29: the BookmarkManager overload still works");
        CHECK(pkg2_has(old_html, "post('bm_del_page:'"), "A29: Remove still posts bm_del_page");
    }

    // ---- A97: bookmark keywords on the bookmarks page ----
    {
        const std::vector<horeyeus::BookmarkPageRow> rows = {
            {"https://wiki.example/?q=%s", "Wiki", "", "2026-12-01", "wiki"},
            {"https://plain.example/", "Plain", "", "2026-12-02"},
            {"https://evil.example/", "Evil", "", "2026-12-03", "\"><script>alert(1)</script>"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        CHECK(pkg2_has(html, "data-keyword=\"wiki\"") && pkg2_has(html, "id=\"bm-kw\" class=\"input\" type=\"text\" maxlength=\"32\"") && pkg2_has(html, "el('bm-kw').value=row.dataset.keyword||''"),
              "A97: the edit form has a Keyword field prefilled with the current keyword");
        CHECK(pkg2_has(html, "<span class=\"meta\" data-kw><span>Keyword:</span> <span>wiki</span></span>"), "A97: a row with a keyword shows it as a small label");
        CHECK(pkg2_has(html, "data-keyword=\"\"") && pkg2_has(html, "<span class=\"meta\" data-kw hidden></span>"), "A97: a row without a keyword has an empty hidden label");
        CHECK(pkg2_has(html, "Type this word in the address bar to open the bookmark.</p>") && pkg2_has(html, "Put %s in the address where your words go"), "A97: the help line sits in the edit form");
        CHECK(pkg2_has(html, "BM_KEYWORD_MSG='bookmark-keyword'") && pkg2_has(html, "JSON.stringify({url:at,keyword:kw})") && pkg2_has(html, "if(newKw)post(BM_KEYWORD_MSG"),
              "A97: the keyword message goes out only when the keyword changed, with url and keyword");
        CHECK(pkg2_has(html, "if(!/^[a-z0-9-]{1,20}$/.test(kw))say('bm-kw',") && pkg2_has(html, "if(!check())return;"), "A97: the page validates the keyword before posting (no spaces, 20 characters at most)");
        CHECK(html.find("post(BM_EDIT_MSG") < html.find("post(BM_KEYWORD_MSG"), "A97: the edit message is posted first");
        CHECK(!pkg2_has(html, "<script>alert(1)</script>") && pkg2_has(html, "data-keyword=\"&quot;&gt;&lt;script&gt;alert(1)&lt;/script&gt;\""), "A97: a hostile keyword is escaped in the attributes and the label");
        CHECK(pkg2_has(html, "<span>Keyword:</span> <span>&quot;&gt;&lt;script&gt;"), "A97: the label text is escaped");
        horeyeus::BookmarkManager bmk;
        bmk.init((dir / "bmk.txt").string());
        bmk.add_or_update_page("https://k.example/", "K");
        CHECK(bmk.set_keyword("https://k.example/", "kk"), "A97: setup keyword");
        CHECK(pkg2_has(horeyeus::build_bookmarks_page_html(bmk, cfg), "data-keyword=\"kk\""), "A97: the BookmarkManager overload passes the keyword");
    }

    // ---- B47: empty top sites ----
    {
        horeyeus::BookmarkManager emptybm;
        emptybm.init((dir / "b47.txt").string());
        const std::string html = horeyeus::build_home_page_html(emptybm, cfg);
        CHECK(pkg2_has(html, "Sites you visit often will show up here."), "B47: an empty top-sites list explains itself");
        emptybm.add_or_update_page("https://example.org/", "Example");
        CHECK(!pkg2_has(horeyeus::build_home_page_html(emptybm, cfg), "Sites you visit often will show up here."), "B47: the note is gone once there is a site");
        horeyeus::UserConfig off = cfg;
        off.home_show_sites = false;
        CHECK(!pkg2_has(horeyeus::build_home_page_html(emptybm, off), "Sites you visit often"), "B47: no note when top sites are hidden");
    }

    // ---- B48: plain-language privacy descriptions ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "privacy", &pm);
        for (const char* s : {"Blocks cookies that other sites set while you browse", "Removes tracking tags such as utm_*, fbclid and gclid", "Gives each tab its own cookies and storage",
                              "Sends all pages through the Tor network to hide your address.", "Stops every script on web pages."})
            CHECK(pkg2_has(html, s), std::string("B48: description present: ") + s);
        CHECK(pkg2_has(html, "may stop working") && pkg2_has(html, "sign in again") && pkg2_has(html, "look broken"), "B48: each description says what may break");
    }

    // ---- B49: accessible names on icon-only controls ----
    {
        // Every <button> and <a> in the three pages has visible text, or (icon-only) both an aria-label and a title. Text means anything outside tags.
        auto unnamed = [](const std::string& html) {
            std::vector<std::string> bad;
            for (const char* tag : {"<button", "<a ", "<span class=\"tile-x\""}) {
                size_t pos = 0;
                const std::string close = std::string(tag) == "<button" ? "</button>" : std::string(tag) == "<a " ? "</a>" : "</span>";
                while ((pos = html.find(tag, pos)) != std::string::npos) {
                    const size_t gt = html.find('>', pos);
                    const size_t end = html.find(close, gt);
                    if (gt == std::string::npos || end == std::string::npos) break;
                    const std::string open = html.substr(pos, gt - pos);
                    std::string inner = html.substr(gt + 1, end - gt - 1), text;
                    bool in_tag = false;
                    bool in_entity = false;
                    for (char c : inner) {
                        if (c == '<') in_tag = true;
                        else if (c == '>') in_tag = false;
                        else if (in_tag) continue;
                        else if (c == '&') in_entity = true;
                        else if (in_entity) { if (c == ';') in_entity = false; }
                        else if (std::isalnum(static_cast<unsigned char>(c)) || (static_cast<unsigned char>(c) >= 0x80 && !std::isspace(static_cast<unsigned char>(c)))) text.push_back(c);
                    }
                    // glyph-only text such as an arrow or a multiplication sign (entity or one non-ASCII symbol) is not a name
                    if (text.size() <= 3 && !text.empty() && static_cast<unsigned char>(text[0]) >= 0x80) text.clear();
                    const bool has_label = open.find("aria-label=") != std::string::npos || open.find("aria-labelledby=") != std::string::npos;
                    // icon-only controls (no visible text) need an aria-label AND a title
                    const bool named = !text.empty() || (has_label && open.find(" title=") != std::string::npos);
                    // an <a> that only wraps an <img alt> or svg with <title> is judged on the text below
                    if (!named && open.find(" hidden") == std::string::npos && inner.find("alt=\"") == std::string::npos && inner.find("<title>") == std::string::npos) bad.push_back(open.substr(0, 90));
                    pos = end;
                }
            }
            return bad;
        };
        horeyeus::BookmarkManager b49;
        b49.init((dir / "b49.txt").string());
        b49.add_or_update_page("https://example.org/", "Example");
        for (const auto& [name, html] : std::vector<std::pair<std::string, std::string>>{
                 {"home", horeyeus::build_home_page_html(b49, cfg, &pm)},
                 {"bookmarks", horeyeus::build_bookmarks_page_html(b49, cfg)},
                 {"settings", horeyeus::build_settings_page_html(cfg, em, "general", &pm)}}) {
            const auto bad = unnamed(html);
            CHECK(bad.empty(), "B49: " + name + " has a control without a name: " + (bad.empty() ? std::string() : [&]{ std::string j; for (const auto& b : bad) j += " | " + b; return j; }()));
        }
    }

    // ---- B50: bookmarks sort and open all ----
    {
        const std::vector<horeyeus::BookmarkPageRow> rows = {{"https://z.example/", "Zed", "Work", "2026-12-01"}, {"https://a.example/", "Alpha", "Work", "2026-12-02"}, {"https://m.example/", "Mid", "", "2026-12-03"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        CHECK(pkg2_has(html, "<option value=\"saved\">Saved order</option>") && pkg2_has(html, "<option value=\"title\">Title A&ndash;Z</option>") && pkg2_has(html, "cmp=(a,b)=>mode==='title'"),
              "B50: sort by name or saved order");
        CHECK(pkg2_has(html, "data-open-all onclick=\"bmOpenAll(this,false)\">Open all in tabs</button>") && pkg2_has(html, "rows.length>10") && pkg2_has(html, "window.open(a.href,'_blank','noopener')"),
              "B50: a folder has Open all in tabs and asks first above 10");
        size_t n = 0, pos = 0;
        while ((pos = html.find("data-open-all onclick", pos)) != std::string::npos) { ++n; pos += 5; }
        CHECK(n == 1, "B50: one Open all control per folder (not for the top level)");
    }

    // ---- A53: autofill setting ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(!fresh.autofill_enabled && fresh.autofill_profile.empty(), "A53: autofill is off with no address by default");
        CHECK(UserConfig::valid_autofill_profile("") && UserConfig::valid_autofill_profile("{\"name\":\"A B\",\"city\":\"Oslo\"}") && !UserConfig::valid_autofill_profile("name=x") &&
                  !UserConfig::valid_autofill_profile("{\"a\":\"b\nc\"}") && !UserConfig::valid_autofill_profile("{" + std::string(9000, 'x') + "}"),
              "A53: only a one-line JSON object is accepted");
        UserConfig a;
        a.autofill_enabled = true;
        a.autofill_profile = "{\"name\":\"Ann\",\"street\":\"1 Main St\"}";
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.autofill_enabled && b.autofill_profile == a.autofill_profile, "A53: both fields round-trip");
        UserConfig c;
        c.import_config_text("autofill_profile=not json\nautofill_enabled=1\n");
        CHECK(c.autofill_enabled && c.autofill_profile.empty(), "A53: a bad profile in the file is dropped");
        const std::string html = horeyeus::build_settings_page_html(a, em, "browsing", &pm);
        { UserConfig r = a; r.reset_to_defaults(); CHECK(!r.autofill_enabled && r.autofill_profile == a.autofill_profile, "A53: Reset settings turns autofill off but keeps the saved address"); }
        CHECK(pkg2_has(html, "Offer to fill address forms") && pkg2_has(html, "data-post=\"cfg_autofill\" checked") && pkg2_has(html, "perow://passwords/"), "A53: the toggle is in the settings");
    }

    // ---- B57: language names are written in their own language (already so; this keeps it so) ----
    {
        const std::string page = horeyeus::ui_i18n::localize("<html><head></head><body><div data-lang-picker></div></body></html>", "en", true);
        for (const char* s : {"Français", "Deutsch", "Русский", "Español", "简体中文", "English"})
            CHECK(pkg2_has(page, s), std::string("B57: language label ") + s);
    }

    // ---- B58: custom search template check ----
    {
        using horeyeus::UserConfig;
        CHECK(UserConfig::custom_search_problem("").empty() && UserConfig::custom_search_problem("https://example.com/search?q=%s").empty(), "B58: empty and valid templates have no problem");
        CHECK(UserConfig::custom_search_problem("https://example.com/search?q=") == "Must contain %s", "B58: a template without %s says so");
        CHECK(UserConfig::custom_search_problem("http://example.com/?q=%s") == "Must start with https://", "B58: http is refused");
        CHECK(UserConfig::custom_search_problem("https://example.com/?q=%s&r=%s") == "Use %s only once", "B58: two %s are refused");
        CHECK(UserConfig::custom_search_problem("https://%s.example.com/") == "%s cannot be in the website name", "B58: %s in the host is refused");
        CHECK(!UserConfig::custom_search_problem("https://example.com/a b?q=%s").empty(), "B58: spaces are refused");
        CHECK(UserConfig::custom_search_preview("https://example.com/?q=%s") == "https://example.com/?q=test" && UserConfig::custom_search_preview("https://example.com/?q=").empty(),
              "B58: the preview uses the query test, and is empty for a bad template");
        UserConfig a;
        a.custom_search_url = "https://example.com/?q=%s";
        const std::string html = horeyeus::build_settings_page_html(a, em, "general", &pm);
        CHECK(pkg2_has(html, "id=\"cs-msg\"") && pkg2_has(html, "Example search for &quot;test&quot;: https://example.com/?q=test") && pkg2_has(html, "function csProblem") && pkg2_has(html, "return'Must contain %s'"),
              "B58: the page previews a valid template and carries the check");
        a.custom_search_url = "https://example.com/?q=";
        CHECK(pkg2_has(horeyeus::build_settings_page_html(a, em, "general", &pm), "role=\"status\" aria-live=\"polite\">Must contain %s</p>"), "B58: an invalid saved template shows Must contain %s");
    }

    // ---- B59 + B73: onboarding offers an import and can be left at any step ----
    {
        const std::string plain = horeyeus::build_onboarding_page_html(cfg);
        CHECK(pkg2_has(plain, "data-step=\"import\"") && pkg2_has(plain, "data-step=\"done\"") && !pkg2_has(plain, "data-import-from"), "B59/r2: nothing found, the import step is still there but names no browser");
        const std::vector<std::string> found = {"Google Chrome", "Firefox", "Firefox", "<b>Evil</b>"};
        const std::string html = horeyeus::build_onboarding_page_html(cfg, &found);
        CHECK(pkg2_has(html, "data-step=\"import\"") && pkg2_has(html, "Bring your bookmarks and history from Google Chrome") && pkg2_has(html, "Bring your bookmarks and history from Firefox") &&
                  pkg2_has(html, "href=\"perow://import/?from=setup\"") && pkg2_has(html, "PEROW found Google Chrome, Firefox and &lt;b&gt;Evil&lt;/b&gt; on this computer."),
              "B59: an import step names each browser found, once, escaped");
        size_t dots = 0, pos = html.find("<ol class=\"dots\"");
        const size_t dots_end = html.find("</ol>", pos);
        for (size_t i = pos; (i = html.find("<li></li>", i)) != std::string::npos && i < dots_end; i += 4) ++dots;
        CHECK(dots == 8, "B59/r2: eight progress dots, one per step");
        CHECK(pkg2_has(html, "const STEPS=$$('.step'),LAST=STEPS.length") && pkg2_has(html, "resetStep(stepName())"), "B59: the script counts the steps on the page");
        // B73: Skip setup (leaves every default as it is) and Back on every step
        for (const std::string* page : {&plain, &html}) {
            size_t steps = 0, skip = 0, back = 0, skip_step = 0, at = 0;
            bool welcome_ok = false, done_ok = false;
            while ((at = page->find("<section class=\"step", at)) != std::string::npos) {
                const size_t end = page->find("</section>", at);
                const std::string sec = page->substr(at, end - at);
                ++steps;
                if (sec.find("data-skip-setup") != std::string::npos) ++skip;
                if (sec.find("data-back") != std::string::npos) ++back;
                if (sec.find("<button type=\"button\" class=\"btn btn-ghost\" data-skip>Skip this step</button>") != std::string::npos) ++skip_step;
                if (sec.find("data-step=\"welcome\"") != std::string::npos)
                    welcome_ok = sec.find("data-skip-setup") != std::string::npos && sec.find("data-skip>") == std::string::npos && sec.find(">Get started<") != std::string::npos;
                if (sec.find("data-step=\"done\"") != std::string::npos)
                    done_ok = sec.find("data-skip") == std::string::npos && sec.find("data-back") != std::string::npos && sec.find("data-finish") != std::string::npos;
                at = end;
            }
            CHECK(steps == 8 && skip == steps - 1 && back == steps - 1 && skip_step == steps - 2,
                  "B73: every step but the last has Skip setup, the middle steps have Skip this step, every step after the first has Back");
            CHECK(welcome_ok && done_ok, "B73: the welcome step has only Skip setup and Get started, the last step only Back and Start browsing");
        }
        CHECK(pkg2_has(plain, "data-skip-setup")  && pkg2_has(plain, "else if(b.hasAttribute('data-skip-setup'))post('reskins_done')"), "B73: Skip setup only ends setup");
        CHECK(pkg2_has(horeyeus::build_reskins_page_html(cfg, true, &found), "data-step=\"import\""), "B59: the first-run reskins page passes the list on");
    }

    // ---- A63: smooth scrolling ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(fresh.smooth_scrolling, "A63: smooth scrolling is on by default");
        UserConfig a;
        a.smooth_scrolling = false;
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(!b.smooth_scrolling && pkg2_has(a.export_config_text(), "smooth_scrolling=0\n"), "A63: the choice round-trips");
        UserConfig c;
        c.import_config_text("smooth_scrolling=off\n");
        CHECK(!c.smooth_scrolling, "A63: off is read");
        CHECK(pkg2_has(horeyeus::build_settings_page_html(cfg, em, "browsing", &pm), "data-post=\"cfg_smooth_scroll\" checked") &&
                  !pkg2_has(horeyeus::build_settings_page_html(a, em, "browsing", &pm), "data-post=\"cfg_smooth_scroll\" checked"),
              "A63: the toggle follows the setting");
    }

    // ---- A64: minimum font size ----
    {
        using horeyeus::UserConfig;
        CHECK(UserConfig().min_font_size == 0, "A64: off by default");
        CHECK(UserConfig::clamp_min_font_size(-3) == 0 && UserConfig::clamp_min_font_size(0) == 0 && UserConfig::clamp_min_font_size(5) == 9 && UserConfig::clamp_min_font_size(9) == 9 &&
                  UserConfig::clamp_min_font_size(16) == 16 && UserConfig::clamp_min_font_size(24) == 24 && UserConfig::clamp_min_font_size(99) == 24,
              "A64: 0 or 9..24");
        UserConfig a;
        a.min_font_size = 14;
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.min_font_size == 14, "A64: round trip");
        UserConfig c;
        c.import_config_text("min_font_size=4\n");
        UserConfig d;
        d.import_config_text("min_font_size=abc\n");
        UserConfig e;
        e.import_config_text("min_font_size=500\n");
        CHECK(c.min_font_size == 9 && d.min_font_size == 0 && e.min_font_size == 24, "A64: a hand-edited value is clamped");
        const std::string html = horeyeus::build_settings_page_html(a, em, "appearance", &pm);
        CHECK(pkg2_has(html, "Smallest text on websites") && pkg2_has(html, "<option value=\"14\" selected>14 px</option>"), "A64: the select shows the saved size");
    }

    // ---- B68: zoom settings link ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "browsing", &pm);
        CHECK(pkg2_has(html, "Sites with their own zoom") && pkg2_has(html, "href=\"perow://site-settings\">Manage&hellip;</a>"), "B68: Default zoom has a link to the sites with their own zoom");
    }

    // ---- B69: deep links into settings ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        for (const char* id : {"sec-general", "sec-appearance", "sec-privacy", "sec-browsing", "sec-advanced", "id=\"search\"", "id=\"downloads\"", "id=\"accessibility\""})
            CHECK(pkg2_has(html, std::string(id).rfind("id=", 0) == 0 ? std::string(id) : "id=\"" + std::string(id) + "\""), std::string("B69: anchor present: ") + id);
        CHECK(pkg2_has(html, "function gotoHash()") && pkg2_has(html, "window.addEventListener('hashchange',gotoHash)") && pkg2_has(html, " gotoHash();"), "B69: the script opens the section named in the address and flashes the heading");
    }

    // ---- A74: bookmarks bar modes ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(fresh.bookmarks_bar_mode_effective() == "never" && !fresh.bookmarks_bar_enabled, "A74: hidden by default, as before");
        UserConfig old_on;
        old_on.import_config_text("bookmarks_bar_enabled=1\n");
        UserConfig old_off;
        old_off.import_config_text("bookmarks_bar_enabled=0\n");
        CHECK(old_on.bookmarks_bar_mode == "always" && old_on.bookmarks_bar_mode_effective() == "always" && old_off.bookmarks_bar_mode == "never" && old_off.bookmarks_bar_mode_effective() == "never",
              "A74: an old boolean maps to always or never");
        UserConfig nt;
        nt.import_config_text("bookmarks_bar_mode=new_tab_only\nbookmarks_bar_enabled=0\n");
        CHECK(nt.bookmarks_bar_mode_effective() == "new_tab_only" && !nt.bookmarks_bar_enabled, "A74: new_tab_only is read");
        UserConfig mode_wins;
        mode_wins.import_config_text("bookmarks_bar_enabled=1\nbookmarks_bar_mode=never\n");
        CHECK(mode_wins.bookmarks_bar_mode_effective() == "never" && !mode_wins.bookmarks_bar_enabled, "A74: a saved mode wins over the old boolean");
        UserConfig bad;
        bad.import_config_text("bookmarks_bar_mode=sometimes\nbookmarks_bar_enabled=1\n");
        CHECK(bad.bookmarks_bar_mode_effective() == "always", "A74: an unknown mode is ignored");
        UserConfig a;
        CHECK(a.set_bookmarks_bar_mode("new_tab_only") && !a.bookmarks_bar_enabled && !a.set_bookmarks_bar_mode("bogus") && a.bookmarks_bar_mode == "new_tab_only", "A74: the setter validates");
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.bookmarks_bar_mode_effective() == "new_tab_only", "A74: the mode round-trips");
        a.bookmarks_bar_enabled = true;  // Ctrl+Shift+B still flips the boolean
        CHECK(a.bookmarks_bar_mode_effective() == "always" && pkg2_has(a.export_config_text(), "bookmarks_bar_mode=always\n"), "A74: the old toggle still means always");
        const std::string html = horeyeus::build_settings_page_html(nt, em, "browsing", &pm);
        CHECK(pkg2_has(html, "<option value=\"new_tab_only\" selected>Only on the new tab page</option>") && pkg2_has(html, "data-post=\"cfg_bmbar_mode\""), "A74: the select shows the mode");
    }

    // ---- B78: memory saver ----
    {
        using horeyeus::UserConfig;
        CHECK(UserConfig().unload_idle_tabs_minutes == 0, "B78: off by default");
        for (int ok : {0, 15, 30, 60}) {
            UserConfig a;
            a.unload_idle_tabs_minutes = ok;
            UserConfig b;
            b.import_config_text(a.export_config_text());
            CHECK(b.unload_idle_tabs_minutes == ok, "B78: round trip " + std::to_string(ok));
        }
        UserConfig bad;
        bad.import_config_text("unload_idle_tabs_minutes=20\n");
        UserConfig bad2;
        bad2.import_config_text("unload_idle_tabs_minutes=abc\n");
        CHECK(bad.unload_idle_tabs_minutes == 0 && bad2.unload_idle_tabs_minutes == 0 && !UserConfig::valid_unload_idle_minutes(-5) && UserConfig::valid_unload_idle_minutes(30), "B78: only 0, 15, 30 or 60 are accepted");
        UserConfig a;
        a.unload_idle_tabs_minutes = 30;
        const std::string html = horeyeus::build_settings_page_html(a, em, "browsing", &pm);
        CHECK(pkg2_has(html, "Free memory from tabs you haven't used") && pkg2_has(html, "<option value=\"30\" selected>After 30 minutes</option>"), "B78: the select shows the saved time");
    }

    // ---- B79: reload hint after privacy changes ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "privacy", &pm);
        CHECK(pkg2_has(html, "id=\"reload-hint\"") && pkg2_has(html, "Applies to pages you load from now on.") && pkg2_has(html, "onclick=\"reloadTabs()\">Reload open tabs</button>") &&
                  pkg2_has(html, "aria-live=\"polite\" hidden>Applies to"),
              "B79: the note and the Reload open tabs button are in the Privacy section, hidden until a change");
        CHECK(pkg2_has(html, "function reloadTabs(){post('reload_tabs')") && pkg2_has(html, "ps.addEventListener('change'") && pkg2_has(html, "sessionStorage.getItem('hy_rh')"),
              "B79: a change in Privacy shows it, and it survives the page reload");
    }

    // ---- B80: bookmarks page empty state ----
    {
        horeyeus::BookmarkManager none;
        none.init((dir / "b80.txt").string());
        const std::string html = horeyeus::build_bookmarks_page_html(none, cfg);
        CHECK(pkg2_has(html, "No bookmarks yet</p><p class=\"muted\">Press " + horeyeus::shortcut_text("Ctrl+D") + " or click the star to save a page.</p>") && !pkg2_has(html, "id=\"library-empty\" hidden"),
              "B80: an empty list says how to save a page, and the box is shown");
        none.add_or_update_page("https://example.org/", "Example");
        CHECK(pkg2_has(horeyeus::build_bookmarks_page_html(none, cfg), "id=\"library-empty\" hidden"), "B80: with a bookmark the empty box is hidden");
    }

    // ---- A84: mouse gestures setting ----
    {
        using horeyeus::UserConfig;
        CHECK(!UserConfig().mouse_gestures, "A84: off by default");
        UserConfig a;
        a.mouse_gestures = true;
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.mouse_gestures && pkg2_has(a.export_config_text(), "mouse_gestures=1\n"), "A84: round trip");
        const std::string html = horeyeus::build_settings_page_html(a, em, "browsing", &pm);
        CHECK(pkg2_has(html, "data-post=\"cfg_gestures\" checked") && pkg2_has(html, "Left goes back, right goes forward, up then down reloads, down then right closes the tab."), "A84: the toggle lists the four gestures");
        CHECK(!pkg2_has(horeyeus::build_settings_page_html(cfg, em, "browsing", &pm), "data-post=\"cfg_gestures\" checked"), "A84: the toggle is off by default");
    }

    // ---- B87: live suggestions say where the text goes ----
    {
        for (const auto& [eng, name] : std::vector<std::pair<std::string, std::string>>{{"ddg", "DuckDuckGo"}, {"brave", "Brave Search"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Google Scholar"}}) {
            horeyeus::UserConfig c;
            c.search_engine = eng;
            CHECK(pkg2_has(horeyeus::build_settings_page_html(c, em, "general", &pm), "What you type in the address bar is sent to " + name + " to get suggestions."), "B87: names " + name);
        }
        horeyeus::UserConfig custom;
        custom.search_engine = "custom";
        custom.custom_search_url = "https://example.com/?q=%s";
        const std::string html = horeyeus::build_settings_page_html(custom, em, "general", &pm);
        CHECK(pkg2_has(html, "Not used with this search engine. What you type is sent only when you press Enter.") && pkg2_has(html, "data-post=\"cfg_websug\" checked"), "B87: a custom engine is named, and suggestions stay on by default");
    }

    // ---- B88 + B100: the start page works from the keyboard ----
    {
        horeyeus::BookmarkManager kb;
        kb.init((dir / "b88.txt").string());
        kb.add_or_update_page("https://example.org/", "Example");
        const std::string html = horeyeus::build_home_page_html(kb, cfg, &pm);
        CHECK(pkg2_has(html, "<a class=\"tile\" tabindex=\"0\" href=") && pkg2_has(html, "function navNext(") && pkg2_has(html, "Arrow(Left|Right|Up|Down)|Home|End") && pkg2_has(html, ".tiles .tile,.home-cards a.home-link"),
              "B88: top sites and tool rows are focusable and move with the arrow keys");
        CHECK(pkg2_has(html, "if(e.key==='/'){const q=document.getElementById('q');if(q){e.preventDefault();q.focus();}}") && pkg2_has(html, "el.closest('input,textarea,select,[contenteditable=\"true\"],button,a')"),
              "B100: / focuses the search pill, but not while typing elsewhere (already so)");
    }

    // ---- B89: shortcuts from settings ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "shortcuts", &pm);
        CHECK(pkg2_has(html, "href=\"perow://shortcuts/\">Show all on one page to read or print</a>") && pkg2_has(html, "id=\"kb-q\"") && pkg2_has(html, "id=\"kb-edit\""), "B89: the page with all shortcuts and the search are in the Shortcuts section");
    }

    // ---- B90: restore wording ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "Reopen tabs from last time") && pkg2_has(html, "Isolated and Tor tabs are never reopened.") && !pkg2_has(html, "Reopen last tabs"), "B90: the restore setting uses the new wording");
    }

    // ---- A94: delete cookies on exit ----
    {
        using horeyeus::UserConfig;
        UserConfig fresh;
        CHECK(!fresh.clear_cookies_on_exit && fresh.cookie_keep_sites.empty(), "A94: off with an empty keep list by default");
        CHECK(UserConfig::sanitize_cookie_keep_sites(" A.com, www.b.org;c.net\nd.io a.com bad_host !x nodot ") == "a.com,b.org,c.net,d.io", "A94: hosts are normalised, repeats and junk dropped");
        UserConfig a;
        a.clear_cookies_on_exit = true;
        a.cookie_keep_sites = UserConfig::sanitize_cookie_keep_sites("example.com, mail.example.org");
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.clear_cookies_on_exit && b.cookie_keep_sites == "example.com,mail.example.org", "A94: both fields round-trip");
        UserConfig c;
        c.import_config_text("cookie_keep_sites=<script>,x.com ,Y.ORG\n");
        CHECK(c.cookie_keep_sites == "x.com,y.org", "A94: a bad value in the file is cleaned");
        CHECK(b.keeps_cookies_for("example.com") && b.keeps_cookies_for("https://x") == false && b.keeps_cookies_for("shop.example.com") && !b.keeps_cookies_for("notexample.com") && !b.keeps_cookies_for("example.org"),
              "A94: keeps_cookies_for matches the host and its subdomains only");
        const std::string html = horeyeus::build_settings_page_html(a, em, "privacy", &pm);
#if defined(__linux__)
        CHECK(pkg2_has(html, "data-post=\"cfg_clear_cookies_exit\" checked") && pkg2_has(html, "data-keep-remove=\"example.com\"") && pkg2_has(html, "data-keep-remove=\"example.org\""), "A94: the toggle and the keep list are in Privacy");
#else
        CHECK(pkg2_has(html, "data-post=\"cfg_clear_cookies_exit\" checked") && pkg2_has(html, "value=\"example.com, mail.example.org\"") && pkg2_has(html, "post('cfg_cookie_keep:'"), "A94: the toggle and the keep list are in Privacy");
#endif
        CHECK(!pkg2_has(horeyeus::build_settings_page_html(cfg, em, "privacy", &pm), "data-post=\"cfg_clear_cookies_exit\" checked"), "A94: off by default in the page");
    }

    // ---- B98: default browser ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "Make PEROW the default browser") && pkg2_has(html, "onclick=\"setDefaultBrowser()\">Make default</button>") && pkg2_has(html, "const DEFAULT_BROWSER_MSG='set-default-browser'") &&
                  pkg2_has(html, "post(DEFAULT_BROWSER_MSG)"),
              "B98: the settings row posts set-default-browser");
        CHECK(!pkg2_has(html, "post('set-default-browser"), "B98: the dashed name is built in the script (the whitelist scan reads only [a-z_])");
    }

    // ---- B97: Saved feedback in settings (already present; now 1.5 s) ----
    {
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(html, "id=\"hy-saved\" class=\"toast\" role=\"status\" aria-live=\"polite\" hidden") && pkg2_has(html, "<span>Saved</span>") && pkg2_has(html, "},1500);}") &&
                  pkg2_has(html, "post(el.dataset.post+':'+(el.checked?'1':'0'));flashSaved();") && pkg2_has(html, "post(el.dataset.post+':'+el.value);if(el.dataset.reload==='1')setTimeout(()=>location.reload(),150);else flashSaved();"),
              "B97: a changed switch or select shows Saved for 1.5 s in an aria-live region");
    }

    // ---- B99: find duplicate bookmarks ----
    {
        const std::vector<horeyeus::BookmarkPageRow> rows = {{"https://a.example/x", "First", "", ""}, {"https://a.example/x/", "Second <b>", "", ""}, {"https://b.example/", "Solo", "", ""}};
        const std::vector<std::vector<std::string>> dups = {{"https://a.example/x", "https://a.example/x/"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg, nullptr, &dups);
        CHECK(pkg2_has(html, "id=\"dup-btn\"") && pkg2_has(html, ">Find duplicates</button>") && pkg2_has(html, "<section id=\"dup-panel\" aria-label=\"Duplicate bookmarks\" hidden>"), "B99: a Find duplicates button opens a hidden panel");
        CHECK(pkg2_has(html, "These 2 bookmarks open the same page") && pkg2_has(html, "data-dup-url=\"https://a.example/x\"") && pkg2_has(html, "data-dup-url=\"https://a.example/x/\"") &&
                  pkg2_has(html, "Second &lt;b&gt;") && !pkg2_has(html, "data-dup-url=\"https://b.example/\""),
              "B99: the group lists its addresses with their titles (escaped), and not the unique one");
        size_t removes = 0, pos = 0;
        const size_t panel = html.find("id=\"dup-panel\""), panel_end = html.find("</section>", panel);
        while ((pos = html.find("aria-label=\"Remove duplicate:", pos)) != std::string::npos && pos < panel_end) { ++removes; ++pos; }
        CHECK(removes == 2 && pkg2_has(html, "function toggleDups()"), "B99: each entry has its own Remove");
        CHECK(pkg2_has(horeyeus::build_bookmarks_page_html(rows, cfg), "No duplicate bookmarks found."), "B99: no groups, a plain note");
        horeyeus::BookmarkManager one;
        one.init((dir / "b99.txt").string());
        one.add_or_update_page("https://example.org/", "Only");
        CHECK(pkg2_has(horeyeus::build_bookmarks_page_html(one, cfg), "No duplicate bookmarks found."), "B99: the manager overload finds the duplicates itself");
    }

    // ---- A29: the BookmarkManager overload groups by the bookmark's own folder ----
    {
        horeyeus::BookmarkManager fm;
        fm.init((dir / "a29f.txt").string());
        fm.add_or_update_page("https://f.example/1", "Filed");
        fm.add_or_update_page("https://f.example/2", "Loose");
        fm.move_to_folder("https://f.example/1", "Reading");
        const std::string html = horeyeus::build_bookmarks_page_html(fm, cfg);
        CHECK(pkg2_has(html, "<summary>Reading (1)</summary>") && pkg2_has(html, "data-folder=\"Reading\"") && pkg2_has(html, "<option value=\"f:Reading\">Reading</option>"), "A29: folders from the bookmark records show up on the page");
    }

    // ---- Address autofill row follows the password manager ----
    {
        horeyeus::ExtensionsManager none;
        horeyeus::UserConfig on_cfg;
        horeyeus::UserConfig off_cfg;
        off_cfg.password_manager_enabled = false;
        const std::string on_page = horeyeus::build_settings_page_html(on_cfg, none, "general", nullptr, horeyeus::AccountSession(), true);
        const std::string off_page = horeyeus::build_settings_page_html(off_cfg, none, "general", nullptr, horeyeus::AccountSession(), true);
        CHECK(pkg2_has(on_page, "data-post=\"cfg_autofill\"") && pkg2_has(on_page, "Edit address&hellip;") && pkg2_has(on_page, "href=\"perow://passwords/\""),
              "address autofill: manager on shows the switch and the Edit address link");
        CHECK(pkg2_has(off_page, "Offer to fill address forms") && !pkg2_has(off_page, "data-post=\"cfg_autofill\"") && !pkg2_has(off_page, "Edit address") &&
                  !pkg2_has(off_page, "href=\"perow://passwords/\"") && pkg2_has(off_page, "role=\"switch\" disabled") &&
                  pkg2_has(off_page, "Password manager, which is turned off"),
              "address autofill: manager off shows a disabled switch, no link and says why");
    }

    // ---- B67: start page tips ----
    {
        horeyeus::UserConfig on;
        CHECK(on.show_tips, "B67: show_tips defaults to on");
        // round trip, both ways: off survives, on is written
        horeyeus::UserConfig off;
        off.show_tips = false;
        const std::string text = off.export_config_text();
        CHECK(pkg2_has(text, "show_tips=0\n"), "B67: show_tips=0 is written to the config text");
        horeyeus::UserConfig back;
        back.import_config_text(text);
        CHECK(!back.show_tips, "B67: show_tips=0 survives a round trip");
        horeyeus::UserConfig again;
        again.show_tips = false;
        again.import_config_text(on.export_config_text());
        CHECK(again.show_tips && pkg2_has(on.export_config_text(), "show_tips=1\n"), "B67: show_tips=1 survives a round trip");
        horeyeus::UserConfig reset = off;
        reset.reset_to_defaults();
        CHECK(reset.show_tips, "B67: the reset brings the tips back");
        // the tip html is present only when the setting is on
        const size_t n = horeyeus::home_tips().size();
        CHECK(n >= 5, "B67: there are at least the five listed tips");
        for (size_t i = 0; i < n; ++i) {
            const std::string html = horeyeus::home_tip_html(on, i);
            CHECK(pkg2_has(html, "class=\"hint home-tip\"") && pkg2_has(html, "onclick=\"return hideTips()\">Hide tips</a>") && pkg2_has(html, "<kbd>"),
                  "B67: tip " + std::to_string(i) + " is a hint line with a kbd and the Hide tips link");
            CHECK(horeyeus::home_tip_html(off, i).empty(), "B67: no tip html when show_tips is off");
        }
        const std::string all = [&] { std::string j; for (const auto& t : horeyeus::home_tips()) j += t + "\n"; return j; }();
        for (const char* k : {"Ctrl+K", "Ctrl+Shift+T", "Ctrl+L", "w cats", "Ctrl+Shift+Delete"})
            CHECK(pkg2_has(all, horeyeus::shortcut_text(k)), std::string("B67: a tip covers ") + k);
        // the whole page: the tip sits under the search pill, the script posts the existing cfg_home_show message
        const std::string page = horeyeus::build_home_page_html(bm, on, &pm);
        CHECK(pkg2_has(page, "id=\"home-tip\"") && page.find("id=\"home-tip\"") > page.find("<kbd>?sp</kbd>"), "B67: the home page shows one tip under the keyboard hint");
        CHECK(pkg2_has(page, "post('cfg_home_show:tips:0')") && pkg2_has(page, "function hideTips()"), "B67: Hide tips posts cfg_home_show:tips:0");
        const std::string page_off = horeyeus::build_home_page_html(bm, off, &pm);
        CHECK(!pkg2_has(page_off, "id=\"home-tip\"") && !pkg2_has(page_off, "Hide tips</a>"), "B67: with show_tips off the page has no tip html");
        CHECK(pkg2_has(page_off, "<kbd>?sp</kbd>"), "B67: the page keeps the keyboard hint when the tips are off");
        // the tip changes from load to load
        std::set<std::string> seen;
        for (int i = 0; i < 12; ++i) {
            const std::string h = horeyeus::build_home_page_html(bm, on, &pm);
            const size_t at = h.find("id=\"home-tip\">");
            seen.insert(h.substr(at, h.find("</p>", at) - at));
        }
        CHECK(seen.size() == n, "B67: twelve loads walk through every tip");
        // settings: the switch that brings the tips back
        const std::string st_on = horeyeus::build_settings_page_html(on, em, "general", &pm, horeyeus::AccountSession(), true);
        const std::string st_off = horeyeus::build_settings_page_html(off, em, "general", &pm, horeyeus::AccountSession(), true);
        CHECK(pkg2_has(st_on, "data-post=\"cfg_home_show:tips\"") && pkg2_has(st_on, "Show tips on the start page"), "B67: settings has the tips switch");
        const size_t sw_on = st_on.find("data-post=\"cfg_home_show:tips\""), sw_off = st_off.find("data-post=\"cfg_home_show:tips\"");
        CHECK(sw_on != std::string::npos && sw_off != std::string::npos &&
                  st_on.find("checked", sw_on) < st_on.find("<span class=\"track\">", sw_on) && st_off.find("checked", sw_off) > st_off.find("<span class=\"track\">", sw_off),
              "B67: the switch shows the saved choice");
        // i18n: every language carries the tip texts
        for (const char* lang : {"fr", "de", "ru", "es", "zh"}) {
            const std::string js = horeyeus::ui_i18n_data::join(horeyeus::ui_i18n_data::dict_parts(lang));
            bool all_tips = pkg2_has(js, "\"Tips\":\"") && pkg2_has(js, "\"One short tip under the search box\":\"");
            for (const char* k : {"Tip: <1/> opens Quick find for tabs, actions and bookmarks · <2>Hide tips</2>", "Tip: <1/> reopens the tab you closed last · <2>Hide tips</2>",
                                  "Tip: <1/> jumps to the address bar · <2>Hide tips</2>", "Tip: <1/> clears your browsing data · <2>Hide tips</2>",
                                  "Tip: type a search keyword and your words in the address bar, for example <1/>, to search one site · <2>Hide tips</2>"})
                all_tips = all_tips && pkg2_has(js, std::string("\"") + k + "\":\"");
            CHECK(all_tips, std::string("B67: the tip texts are translated into ") + lang);
        }
    }

    // ---- B70: hide start page cards ----
    {
        horeyeus::UserConfig fresh;
        CHECK(fresh.hidden_home_cards.empty(), "B70: no card is hidden by default");
        // clean list: known ids only, lower case, no duplicates, fixed order
        CHECK(horeyeus::UserConfig::sanitize_hidden_home_cards(" Progress,bogus,driftline , PROGRESS,,<b>") == "driftline,progress", "B70: the list keeps known ids once, in order");
        CHECK(horeyeus::UserConfig::sanitize_hidden_home_cards("") == "" && horeyeus::UserConfig::sanitize_hidden_home_cards("x,y") == "", "B70: nothing known gives an empty list");
        horeyeus::UserConfig c;
        CHECK(c.hide_home_card("driftline") && c.hide_home_card("progress") && c.hide_home_card("driftline") && c.hide_home_card("progress") && c.hidden_home_cards == "progress" && !c.home_show_driftline,
              "B70/Clean3: a card without a switch is one list entry; the Driftline card is its Settings switch");
        CHECK(!c.hide_home_card("../x") && !c.hide_home_card("") && c.hidden_home_cards == "progress" && !c.home_show_driftline && c.home_show_tools, "B70: an unknown id changes nothing");
        CHECK(c.is_home_card_hidden("driftline") && c.is_home_card_hidden("progress") && !c.is_home_card_hidden("tools") && !c.is_home_card_hidden("extensions"),
              "B70: is_home_card_hidden names exactly the hidden ones");
        // round trip through the config text
        const std::string text = c.export_config_text();
        CHECK(pkg2_has(text, "hidden_home_cards=progress\n") && pkg2_has(text, "home_show_driftline=0\n"), "B70/Clean3: the list and the Driftline switch are written to the config text");
        horeyeus::UserConfig back;
        back.import_config_text(text);
        CHECK(back.hidden_home_cards == "progress" && !back.home_show_driftline && back.is_home_card_hidden("driftline"), "B70/Clean3: the hidden cards survive a round trip");
        horeyeus::UserConfig junk;
        junk.import_config_text("hidden_home_cards=Tools,evil<script>,tools\n");
        CHECK(junk.hidden_home_cards.empty() && !junk.home_show_tools && junk.home_show_driftline, "B70/Clean3: a hand-edited list is cleaned on load; a listed tools card turns its switch off");
        // restore
        CHECK(back.show_home_card("driftline") && back.home_show_driftline && back.hidden_home_cards == "progress" && !back.show_home_card("driftline"), "B70: show_home_card brings one card back");
        CHECK(back.show_all_home_cards() && back.hidden_home_cards.empty() && !back.show_all_home_cards(), "B70: show_all_home_cards clears the list");
        horeyeus::UserConfig reset = c;
        reset.reset_to_defaults();
        CHECK(reset.hidden_home_cards.empty(), "B70: the settings reset shows every card again");

        // the start page: every card has its Hide link, and a hidden card is absent
        horeyeus::EngagementStats eng;
        std::vector<horeyeus::HoreyeusExtension> none_exts;
        auto home = [&](const horeyeus::UserConfig& cf) { return horeyeus::build_home_page_html(bm, cf, &pm, horeyeus::AccountSession(), &none_exts, &eng); };
        horeyeus::UserConfig reskin;
        CHECK(reskin.beta.set(horeyeus::beta::kHome, "stage"), "B70: the test reskin layout is accepted");
        const std::string all = home(fresh);
        for (const char* id : {"tools", "driftline", "progress"})
            CHECK(pkg2_has(all, std::string("data-hide-card=\"") + id + "\""), std::string("B70: the ") + id + " card has a Hide this card link");
        CHECK(pkg2_has(all, "<summary>Driftline</summary>") && pkg2_has(all, "<summary>Workspace tools</summary>") && pkg2_has(all, "id=\"prog-h\"") && pkg2_has(all, ">Hide this card</"),
              "B70: with nothing hidden every card is on the page");
        CHECK(pkg2_has(all, "post('cfg_home_show:'+(id==='tools'||id==='driftline'?id:'card-'+id)+':0')"),
              "Clean3: the link posts cfg_home_show with the switch name for tools and driftline and card-<id> for the others");
        const std::string sky = home(reskin);
        CHECK(pkg2_has(sky, "data-hide-card=\"extensions\"") && pkg2_has(sky, "<summary>Extensions</summary>"), "B70: the reskin start page has a Hide link on its Extensions card");
        for (const char* id : {"driftline", "tools", "progress"}) {
            horeyeus::UserConfig h;
            h.hide_home_card(id);
            const std::string page = home(h);
            const std::string needle = std::string(id) == "driftline" ? "<summary>Driftline</summary>" : std::string(id) == "tools" ? "<summary>Workspace tools</summary>" : "id=\"prog-h\"";
            CHECK(!pkg2_has(page, needle) && !pkg2_has(page, std::string("data-hide-card=\"") + id + "\""), std::string("B70: a hidden ") + id + " card is absent from the html");
            // the other cards are still there
            for (const char* other : {"driftline", "tools", "progress"})
                if (std::string(other) != id) CHECK(pkg2_has(page, std::string("data-hide-card=\"") + other + "\""), std::string("B70: hiding ") + id + " leaves the " + other + " card");
        }
        horeyeus::UserConfig hx = reskin;
        hx.hide_home_card("extensions");
        CHECK(!pkg2_has(home(hx), "<summary>Extensions</summary>") && pkg2_has(home(hx), "<summary>Driftline</summary>"), "B70: a hidden Extensions card is absent from the reskin page");

        // settings: the row that brings them back, enabled only when a card is hidden
        auto settings = [&](const horeyeus::UserConfig& cf) { return horeyeus::build_settings_page_html(cf, em, "general", &pm, horeyeus::AccountSession(), true); };
        const std::string st0 = settings(fresh), st1 = settings(c);
        CHECK(pkg2_has(st0, "Show hidden cards") && pkg2_has(st1, "Show hidden cards") && pkg2_has(st1, "post('cfg_home_show:cards:1')"), "B70: settings has the Show hidden cards button");
        const size_t b0 = st0.find("post('cfg_home_show:cards:1')"), b1 = st1.find("post('cfg_home_show:cards:1')");
        CHECK(b0 != std::string::npos && b1 != std::string::npos && st0.substr(b0, st0.find("</button>", b0) - b0).find(" disabled>") != std::string::npos &&
                  st1.substr(b1, st1.find("</button>", b1) - b1).find(" disabled>") == std::string::npos,
              "B70: the button is disabled when nothing is hidden and enabled when a card is");
        // the page only posts names that are on the whitelist already (no new message name)
        for (const std::string& page : {all, sky, st1})
            for (const auto& name : horeyeus::page_messages::posted_by(page))
                if (name.rfind("cfg_home_show", 0) == 0) CHECK(horeyeus::page_messages::find(name) != nullptr, "B70: '" + name + "' is whitelisted");
        // i18n
        for (const char* lang : {"fr", "de", "ru", "es", "zh"}) {
            const std::string js = horeyeus::ui_i18n_data::join(horeyeus::ui_i18n_data::dict_parts(lang));
            bool ok = true;
            for (const char* k : {"Hide this card", "You can show it again in Settings.", "Hidden cards", "Cards you hid with Hide this card on the start page", "Show hidden cards"})
                ok = ok && pkg2_has(js, std::string("\"") + k + "\":\"");
            CHECK(ok, std::string("B70: the card texts are translated into ") + lang);
        }
    }

    // ==================== Clean2: the cookie keep list says what it really does ====================
    {
        horeyeus::UserConfig c;
        const std::string en = "Sites listed below keep their cookies that have an expiry date after a normal close; cookies that end when the browser closes are always removed.";
        const std::string page = horeyeus::build_settings_page_html(c, em, "general", &pm, horeyeus::AccountSession(), true);
#if defined(__linux__)
        // Linux keeps the sign-ins of the listed sites, also cookies without an end date: the row says that instead.
        CHECK(pkg2_has(page, "PEROW always forgets cookies when it closes, except on the websites under Stay signed in. Only Save all session data keeps the others too. Switched on, those are deleted as well.") &&
                  !pkg2_has(page, en),
              "Clean2: the cookie row says what is forgotten at closing");
#else
        CHECK(pkg2_has(page, en), "Clean2: the cookie row says that only cookies with an expiry date are kept");
#endif
        CHECK(!pkg2_has(page, "Sites in the list below keep theirs"), "Clean2: the old vague wording is gone");
        for (const char* lang : {"fr", "de", "ru", "es", "zh"}) {
            const std::string js = horeyeus::ui_i18n_data::join(horeyeus::ui_i18n_data::dict_parts(lang));
            CHECK(pkg2_has(js, "\"" + en + "\":\""), std::string("Clean2: the cookie row text is translated into ") + lang);
            CHECK(!pkg2_has(js, "Sites in the list below keep theirs.\":"), std::string("Clean2: no stale cookie row key in ") + lang);
        }
    }

    // ==================== Clean3: "Hide this card" and the Settings switches are one thing ====================
    {
        namespace port = horeyeus::port;
        horeyeus::keybinds::Keymap km;
        horeyeus::site_modes::Rules sr;
        const std::string root = test_tmp_path("horeyeus_test_pkg2_clean3").string();
        fs::remove_all(root, ec);
        fs::create_directories(root, ec);
        horeyeus::UserConfig c;
        auto run = [&](const std::string& m) { return port::apply_setting(m, c, km, sr, root); };
        auto switch_checked = [&](const std::string& page, const std::string& key) {
            const size_t at = page.find("data-post=\"" + key + "\"");
            if (at == std::string::npos) return false;
            return page.substr(at, page.find("</label>", at) - at).find(" checked") != std::string::npos;
        };
        auto settings = [&](const horeyeus::UserConfig& cf) { return horeyeus::build_settings_page_html(cf, em, "general", &pm, horeyeus::AccountSession(), true); };
        horeyeus::EngagementStats eng;
        std::vector<horeyeus::HoreyeusExtension> none_exts;
        auto home = [&](const horeyeus::UserConfig& cf) { return horeyeus::build_home_page_html(bm, cf, &pm, horeyeus::AccountSession(), &none_exts, &eng); };

        // the two cards that have a switch: the card posts exactly the message the switch posts for off
        const std::string h0 = home(c);
        CHECK(pkg2_has(h0, "'cfg_home_show:'+(id==='tools'||id==='driftline'?id:'card-'+id)+':0'"), "Clean3: the card link picks the switch name for tools and driftline");
        for (const char* id : {"driftline", "tools"}) {
            const std::string key = std::string("cfg_home_show:") + id;
            horeyeus::UserConfig fresh;
            CHECK(switch_checked(settings(fresh), key), std::string("Clean3: the ") + id + " switch reads on at first");
            const std::string off_msg = key + ":0";  // what the card link and the switch both post
            CHECK(run(off_msg).pages_changed, std::string("Clean3: ") + off_msg + " is handled");
            CHECK(!(std::string(id) == "driftline" ? c.home_show_driftline : c.home_show_tools), std::string("Clean3: hiding the ") + id + " card turns its switch off");
            CHECK(c.hidden_home_cards.empty(), std::string("Clean3: hiding the ") + id + " card writes nothing to hidden_home_cards");
            CHECK(!switch_checked(settings(c), key), std::string("Clean3: the Settings switch now reads off for ") + id);
            CHECK(!pkg2_has(home(c), std::string("data-hide-card=\"") + id + "\""), std::string("Clean3: the ") + id + " card is gone from the start page");
            CHECK(run(key + ":1").handled && (std::string(id) == "driftline" ? c.home_show_driftline : c.home_show_tools), std::string("Clean3: turning the ") + id + " switch on");
            CHECK(switch_checked(settings(c), key) && pkg2_has(home(c), std::string("data-hide-card=\"") + id + "\""), std::string("Clean3: the ") + id + " switch is on and the card is back");
        }
        // the config API does the same for a caller that hides by card id
        horeyeus::UserConfig api;
        CHECK(api.hide_home_card("driftline") && !api.home_show_driftline && api.hidden_home_cards.empty() && !switch_checked(settings(api), "cfg_home_show:driftline"), "Clean3: hide_home_card(driftline) turns the switch off");
        CHECK(api.show_home_card("driftline") && api.home_show_driftline, "Clean3: show_home_card(driftline) turns the switch on");
        CHECK(!api.show_home_card("driftline"), "Clean3: nothing to show twice");

        // the cards without a switch keep the list, and Show hidden cards restores them
        horeyeus::UserConfig lst;
        CHECK(lst.hide_home_card("progress") && lst.hide_home_card("extensions") && lst.hidden_home_cards == "progress,extensions" && lst.home_show_driftline && lst.home_show_tools,
              "Clean3: progress and extensions stay in hidden_home_cards");
        const std::string st = settings(lst);
        const size_t b = st.find("post('cfg_home_show:cards:1')");
        CHECK(b != std::string::npos && st.substr(b, st.find("</button>", b) - b).find(" disabled>") == std::string::npos, "Clean3: Show hidden cards is enabled for them");
        CHECK(lst.show_all_home_cards() && lst.hidden_home_cards.empty() && !lst.show_all_home_cards(), "Clean3: Show hidden cards restores them");
        // a switch that is off alone does not light up Show hidden cards (it has its own switch)
        horeyeus::UserConfig only_sw;
        only_sw.home_show_tools = false;
        const std::string st2 = settings(only_sw);
        const size_t b2 = st2.find("post('cfg_home_show:cards:1')");
        CHECK(b2 != std::string::npos && st2.substr(b2, st2.find("</button>", b2) - b2).find(" disabled>") != std::string::npos, "Clean3: Show hidden cards stays disabled when only a switch is off");
        CHECK(!only_sw.show_all_home_cards() && !only_sw.home_show_tools, "Clean3: Show hidden cards leaves the switches alone");
        // an older config that listed the card turns the switch off on load and cleans the list
        horeyeus::UserConfig old;
        old.import_config_text("hidden_home_cards=driftline,progress\n");
        CHECK(!old.home_show_driftline && old.hidden_home_cards == "progress", "Clean3: an old list entry for driftline becomes the switch");
        fs::remove_all(root, ec);
    }

    // ==================== Settings head: Extensions has its own, and a wider "Close button on tabs" list ====================
    {
        const std::string ext = horeyeus::build_settings_page_html(cfg, em, "extensions", &pm);
        const std::string gen = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(pkg2_has(ext, "<title>Extensions // PEROW</title>") && pkg2_has(ext, "<p id=\"head-line\">Add-ons that change how PEROW works.</p>"),
              "head: the Extensions section has its own title and line");
        CHECK(pkg2_has(gen, "<title>Settings // PEROW</title>") && pkg2_has(gen, "<p id=\"head-line\">Make PEROW feel right for you.</p>"),
              "head: General keeps the old title and line");
        CHECK(pkg2_has(gen, "function setHead(id)") && pkg2_has(gen, " setHead(id);") && pkg2_has(gen, "setHead(CUR_SEC);return;}") && pkg2_has(gen, " setHead('');"),
              "head: the script follows section changes and the search");
        CHECK(pkg2_has(gen, "<select style=\"width:240px;max-width:100%\" class=\"ctl-mid\" data-post=\"cfg_tab_close\""),
              "head: the Close button on tabs list has the width of Links open");
        CHECK(pkg2_has(gen, "<select class=\"ctl-mid\" data-post=\"cfg_tab_min\""), "head: the list beside it is unchanged");
    }

    // ==================== Clean5: the bookmark Keyword texts are translated ====================
    {
        const std::vector<horeyeus::BookmarkPageRow> rows = {{"https://wiki.example/?q=%s", "Wiki", "", "2026-12-01", "wiki"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        CHECK(pkg2_has(html, "<span>Keyword:</span> <span>wiki</span>"),
              "Clean5: the row label matches its translation key exactly (own text node, no value glued to the label)");
        for (const char* lang : {"fr", "de", "ru", "es", "zh"}) {
            const std::string js = horeyeus::ui_i18n_data::join(horeyeus::ui_i18n_data::dict_parts(lang));
            CHECK(pkg2_has(js, "\"Keyword:\":\""), std::string("Clean5: 'Keyword:' is translated into ") + lang);
        }
    }

    fs::remove_all(dir, ec);
    return 0;
}
