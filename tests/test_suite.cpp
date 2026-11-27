#include "../src/bookmarks.hpp"
#include "../src/builtin_extra_pages.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/js_payloads.hpp"
#include "../src/navigation.hpp"
#include "../src/privacy_manager.hpp"
#include "../src/updater.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int g_passed = 0;

#define CHECK(cond, msg)                                                                       \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            std::cerr << "[FAIL] " << msg << " (" << __FILE__ << ":" << __LINE__ << ")\n";     \
            return 1;                                                                          \
        }                                                                                      \
        ++g_passed;                                                                            \
    } while (0)

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--emit-html") {
        fs::path output = argv[2];
        fs::create_directories(output);
        horeyeus::BookmarkManager bm;
        bm.init((output / "bookmarks.txt").string());
        bm.add_or_update_page("javascript:alert(1)", "Untrusted bookmark");
        horeyeus::ExtensionsManager em;
        em.init((output / "extensions").string());
        for (const auto& theme : horeyeus::UserConfig::all_themes()) {
            horeyeus::UserConfig cfg;
            cfg.bridge_token = horeyeus::UserConfig::new_bridge_token();
            cfg.set_theme_by_name(theme.first);
            std::ofstream(output / (theme.first + "-home.html")) << horeyeus::build_home_page_html(bm, cfg);
            std::ofstream(output / (theme.first + "-bookmarks.html")) << horeyeus::build_bookmarks_page_html(bm, cfg);
            for (const char* tab : {"general", "themes", "extensions"}) {
                std::ofstream(output / (theme.first + "-settings-" + tab + ".html"))
                    << horeyeus::build_settings_page_html(cfg, em, tab);
            }
            std::ofstream(output / (theme.first + "-notes.html"))
                << horeyeus::build_notes_page_html(cfg, "{\"activeBoardId\":\"b1\",\"boards\":[]}");
        }
        std::ofstream(output / "boot.js") << horeyeus::kBootUserScript;
        horeyeus::HoreyeusExtension ext;
        ext.id = "test";
        ext.enabled = true;
        ext.global = false;
        ext.site_pattern = "https://trusted.example/private";
        ext.js_code = "window.hit=true;";
        std::ofstream(output / "extension.js") << horeyeus::ExtensionsManager::build_live_apply_script(ext);
        return 0;
    }
    std::error_code ec;

    // 1. Config persistence, URL encoding & search engine routing
    CHECK(horeyeus::url_encode("hello world&a=1") == "hello%20world%26a%3D1",
          "url_encode should percent-encode spaces and reserved characters");

    const fs::path tmp_root = horeyeus::platform::temp_root_dir();

    std::string tmp_cfg = (tmp_root / "horeyeus-base-test-cfg.ini").string();
    fs::remove(tmp_cfg, ec);
    {
        horeyeus::UserConfig cfg;
        cfg.set_theme_by_name("light");
        cfg.search_engine = "scholar";
        cfg.default_zoom = 1.2;
        cfg.save(tmp_cfg);

        horeyeus::UserConfig cfg2;
        cfg2.load(tmp_cfg);
        CHECK(cfg2.theme == horeyeus::ThemeMode::HighContrastLight, "Config should persist theme");
        CHECK(cfg2.search_engine == "scholar", "Config should persist search engine");
        CHECK(cfg2.search_url_for("test").find("scholar.google.com") != std::string::npos,
              "Config search_url_for should route to Google Scholar");
        cfg2.search_engine = "brave";
        CHECK(cfg2.search_url_for("privacy").find("search.brave.com") != std::string::npos,
              "Config search_url_for should route to Brave");
        cfg2.search_engine = "startpage";
        CHECK(cfg2.search_url_for("privacy").find("startpage.com") != std::string::npos,
              "Config search_url_for should route to Startpage");
    }
    fs::remove(tmp_cfg, ec);

    // Shared native address-bar behavior: direct navigation, search shortcuts and unsafe schemes.
    {
        horeyeus::UserConfig cfg;
        for (const auto& [input, expected] : std::vector<std::pair<std::string, std::string>>{
                 {"  ", "horeyeus://home/"}, {"ABOUT:NOTES", "horeyeus://notes/"},
                 {"about:settings", "horeyeus://settings/"}, {"horeyeus://extensions", "horeyeus://extensions/"},
                 {"HTTPS://example.org/path", "HTTPS://example.org/path"}, {"about:blank", "about:blank"},
                 {"example.org/path?q=1", "https://example.org/path?q=1"},
                 {"localhost:8080/test", "http://localhost:8080/test"},
                 {"127.0.0.1:9000", "http://127.0.0.1:9000"},
                 {"[::1]:8080/test", "http://[::1]:8080/test"},
                 {"[2001:db8::1]:443", "https://[2001:db8::1]:443"},
                 {"?W   privacy & notes", "https://en.wikipedia.org/w/index.php?search=privacy%20%26%20notes"},
                 {"?sp quiet browsing", "https://www.startpage.com/sp/search?query=quiet%20browsing"}}) {
            CHECK(horeyeus::normalize_browser_input(input, cfg) == expected, "Native navigation should resolve " + input);
        }
        for (const std::string input : {"javascript:alert(document.cookie)", "data:text/html,example.org", "vbscript:example.org",
                 "example.org:0", "example.org:65536", "example..org", "-example.org", "[:::]", "[1234]", "?unknown"}) {
            CHECK(horeyeus::normalize_browser_input(input, cfg) == cfg.search_url_for(horeyeus::url_encode(input)),
                  "Invalid or executable address must become a search: " + input);
        }
        CHECK(horeyeus::is_browser_ipv6_host("[::ffff:127.0.0.1]") &&
              !horeyeus::is_browser_ipv6_host("[::ffff:127.0.0.999]"), "IPv4-mapped IPv6 addresses should validate octets");
        cfg.search_engine = "brave";
        CHECK(horeyeus::normalize_browser_input("a useful question", cfg) == cfg.search_url_for("a%20useful%20question"),
              "Plain queries should use the configured search engine");
    }

    // 2. All 7 High-Contrast Themes round-trip & cycle
    {
        horeyeus::UserConfig ucfg;
        CHECK(horeyeus::UserConfig::all_themes().size() == 7, "Should support 7 distinct high-contrast themes");
        for (const auto& [tk, tlabel] : horeyeus::UserConfig::all_themes()) {
            (void)tlabel;
            ucfg.set_theme_by_name(tk);
            CHECK(ucfg.theme_name() == tk, "Theme setter and getter should round-trip for " + tk);
            auto pal = ucfg.palette();
            CHECK(!pal.bg.empty() && !pal.fg.empty() && !pal.accent.empty(),
                  "Theme palette should be populated for " + tk);
        }
        ucfg.set_theme_by_name("obsidian");
        for (int i = 0; i < 7; ++i) ucfg.cycle_theme();
        CHECK(ucfg.theme_name() == "obsidian", "Cycling 7 times should wrap back to obsidian");
    }

    // 3. Isolated PrivacyManager (uses /tmp/horeyeus-base-session-* & auto-deletes cache on close)
    std::string tmp_saved = (tmp_root / "horeyeus-base-test-saved").string();
    fs::remove_all(tmp_saved, ec);
    {
        horeyeus::PrivacyManager pm;
        pm.init_directories(tmp_saved);
        CHECK(pm.session_dir().find("horeyeus-base-session-") != std::string::npos,
              "PrivacyManager should use isolated horeyeus-base session dir");
        std::string cdir = pm.cache_dir();
        { std::ofstream f(fs::path(cdir) / "c.bin"); f << "x"; }

        CHECK(horeyeus::PrivacyManager::is_tracker_domain("doubleclick.net"), "Should flag doubleclick.net as tracker");
        CHECK(horeyeus::PrivacyManager::is_tracker_domain("analytics.example.org"), "Should flag analytics.* subdomain");
        CHECK(!horeyeus::PrivacyManager::is_tracker_domain("en.wikipedia.org"), "Should not flag wikipedia.org as tracker");
        CHECK(horeyeus::PrivacyManager::is_tracker_cookie("example.com", "_ga"), "Should flag _ga cookie as tracker");
        CHECK(!horeyeus::PrivacyManager::is_tracker_cookie("example.com", "session_id"), "Should keep normal session_id cookie");

        pm.observe_third_party_hosts({"doubleclick.net", "en.wikipedia.org", "hotjar.com"});
        CHECK(pm.observed_trackers().size() == 2, "Should record only tracker hosts");

        bool saved_called = false;
        pm.save_all_browsing_data({"https://example.org", "https://en.wikipedia.org"},
                                  [&](const std::string& st) { saved_called = !st.empty(); });
        CHECK(saved_called && fs::exists(fs::path(tmp_saved) / "tabs.txt"), "Save should persist open tabs");

        pm.shutdown_and_delete_cache();
        CHECK(!fs::exists(cdir), "Shutdown must auto-delete cache");
    }
    // Verify saved tabs restore on next launch, while cache stays empty
    {
        horeyeus::PrivacyManager pm2;
        pm2.init_directories(tmp_saved);
        CHECK(pm2.restored_tabs().size() == 2, "Saved tabs should restore on next launch");
        pm2.shutdown_and_delete_cache();
    }
    fs::remove_all(tmp_saved, ec);

    // 4. Clean Bookmarks (zero AI claim fields)
    std::string tmp_bm = (tmp_root / "horeyeus-base-test-bm").string();
    fs::remove_all(tmp_bm, ec);
    {
        horeyeus::BookmarkManager bm;
        bm.init(tmp_bm);
        CHECK(bm.add_or_update_page("https://duckduckgo.com", "DuckDuckGo"), "Should add bookmark");
        CHECK(bm.is_bookmarked("https://duckduckgo.com"), "Should report page bookmarked");
        CHECK(bm.export_all_text().find("HOREYEUS BASE") != std::string::npos, "Export should include HOREYEUS BASE header");

        horeyeus::BookmarkManager bm2;
        bm2.init(tmp_bm);
        CHECK(bm2.page_bookmarks().size() == 1 && bm2.is_bookmarked("https://duckduckgo.com"),
              "Bookmarks should persist across restarts");
        CHECK(bm2.remove_page("https://duckduckgo.com") && !bm2.is_bookmarked("https://duckduckgo.com"),
              "Should remove bookmark cleanly");
    }
    fs::remove_all(tmp_bm, ec);

    // 5. Built-in Home & Bookmarks HTML verify zero AI / Clearview Atlas / Deception Test Lab UI
    {
        horeyeus::BookmarkManager bm;
        std::string tmp_bm_html = (tmp_root / "horeyeus-base-test-bm-html").string();
        bm.init(tmp_bm_html);
        horeyeus::UserConfig cfg;
        std::string home = horeyeus::build_home_page_html(bm, cfg);
        std::string bms = horeyeus::build_bookmarks_page_html(bm, cfg);
        CHECK(home.find("HOR EYE US") != std::string::npos, "Home page should display HOR EYE US");
        CHECK(home.find("by roman a. s. arco") != std::string::npos, "Home page should preserve author arch mark");
        CHECK(home.find("Clearview Atlas") == std::string::npos &&
              home.find("horeyeus://test/") == std::string::npos &&
              home.find("horeyeus://atlas/") == std::string::npos &&
              home.find("ASK AI") == std::string::npos,
              "Home page must contain zero AI, Clearview Atlas, or Test Lab links");
        CHECK(bms.find("SAVED BOOKMARKS") != std::string::npos &&
              bms.find("DECEPTION") == std::string::npos,
              "Bookmarks page must contain zero deception claim UI");
        bm.add_or_update_page("https://example.org/?q=one&x=two", "<img src=x onerror=alert(1)>");
        bm.add_or_update_page("javascript:alert(1)", "Unsafe imported URL");
        home = horeyeus::build_home_page_html(bm, cfg);
        bms = horeyeus::build_bookmarks_page_html(bm, cfg);
        CHECK(home.find("<img src=x onerror=") == std::string::npos &&
              home.find("&lt;img src=x onerror=alert(1)&gt;") != std::string::npos,
              "Workspace bookmark titles must render as escaped text");
        CHECK(home.find("href=\"javascript:") == std::string::npos && bms.find("href=\"javascript:") == std::string::npos,
              "Workspace and library must never render executable bookmark links");
        CHECK(home.find("horeyeus://notes/") != std::string::npos && home.find("id=\"bookmark-filter\"") != std::string::npos &&
              bms.find("id=\"library-sort\"") != std::string::npos,
              "Workspace must expose notes and library filtering/sorting controls");
        fs::remove_all(tmp_bm_html, ec);
    }

    // 6. Config Export/Import + Allow Popups + Extensions Manager (Auto-Import, Site Matching & Live Script Bridge)
    {
        horeyeus::UserConfig c1;
        c1.set_theme_by_name("cyberpunk");
        c1.allow_popups = false;
        c1.homepage = "https://example.org";
        std::string exported = c1.export_config_text();
        CHECK(exported.find("allow_popups=0") != std::string::npos, "Config export should serialize allow_popups");
        CHECK(exported.find("theme=cyberpunk") != std::string::npos, "Config export should serialize theme");
        horeyeus::UserConfig c2;
        c2.import_config_text(exported);
        CHECK(c2.theme_name() == "cyberpunk" && !c2.allow_popups && c2.homepage == "https://example.org",
              "Config import should restore exported toggles and options");

        std::string tmp_ext_dir = (tmp_root / "horeyeus-base-test-exts").string();
        fs::remove_all(tmp_ext_dir, ec);
        {
            horeyeus::ExtensionsManager em;
            em.init(tmp_ext_dir);
            horeyeus::HoreyeusExtension e1;
            e1.name = "Wiki Booster";
            e1.description = "Enhances Wikipedia articles live";
            e1.global = false;
            e1.site_pattern = "wikipedia.org";
            e1.js_code = "console.log('wiki live');";
            e1.css_code = "p { line-height: 1.7; }";
            auto saved = em.install_or_update(e1);
            CHECK(saved.id == "wiki-booster", "Extension ID should sanitize cleanly");
            CHECK(horeyeus::ExtensionsManager::matches_url(saved, "https://en.wikipedia.org/wiki/Test"),
                  "Site-scoped extension should match subdomain");
            CHECK(!horeyeus::ExtensionsManager::matches_url(saved, "https://example.com/"),
                  "Site-scoped extension should not match unrelated host");
            CHECK(!horeyeus::ExtensionsManager::matches_url(saved, "horeyeus://settings/"),
                  "Extension must never inject into internal horeyeus:// pages");

            horeyeus::HoreyeusExtension e2;
            e2.name = "Global Dimmer";
            e2.global = true;
            e2.js_code = "window.__dim=1;";
            auto s2 = em.install_or_update(e2);
            CHECK(horeyeus::ExtensionsManager::matches_url(s2, "https://any-site.org/page"),
                  "Global extension should match any external website");

            // Verify auto-import on next session
            horeyeus::ExtensionsManager em2;
            em2.init(tmp_ext_dir);
            CHECK(em2.all().size() == 2, "Extensions must auto-import on next browser session");
            CHECK(em2.build_all_active_script().find("wiki live") != std::string::npos,
                  "Active extension script bundle should include live JS code");

            // Verify JSON bridge parser + Settings HTML
            auto parsed = horeyeus::ExtensionsManager::parse_json_payload(
                R"({"id":"test-id","name":"Bridge Ext","description":"From Store","site_pattern":"example.org","global":false,"js_code":"alert(\"hi\")\n"})");
            CHECK(parsed.id == "test-id" && !parsed.global && parsed.site_pattern == "example.org",
                  "JSON bridge parser should parse store extension payloads");

            std::string settings_html = horeyeus::build_settings_page_html(c2, em2, "extensions");
            CHECK(settings_html.find("EXPORT CONFIG (.INI)") != std::string::npos &&
                  settings_html.find("Wiki Booster") != std::string::npos &&
                  settings_html.find("THEMES (7)") != std::string::npos &&
                  settings_html.find("VIM ':' MODE: OFF (DEFAULT)") != std::string::npos &&
                  settings_html.find("SAVE STORE URL") != std::string::npos &&
                  settings_html.find("SAVE FORUM URL") != std::string::npos,
                  "Settings page should include config export, relocated themes, opt-in Vim mode (OFF default), store/forum URLs, and installed extensions");
            CHECK(!horeyeus::UserConfig().vim_mode_enabled, "Vim ':' mode must be disabled by default");

            std::string notes_html = horeyeus::build_notes_page_html(c2);
            CHECK(notes_html.find("horeyeus-sparse-notes-v1") != std::string::npos &&
                  notes_html.find("Detective Corkboard") != std::string::npos &&
                  notes_html.find("Soft Grid (Default") != std::string::npos &&
                  notes_html.find("Download Note Page (.html)") != std::string::npos &&
                  notes_html.find("Elements Organizer") != std::string::npos &&
                  notes_html.find("Connect Red String") != std::string::npos,
                  "Notes page should include infinite sparse board, detective red strings, low-contrast grid default, left organizer menu, and HTML export");

            auto tmp_dl = tmp_root / "horeyeus-base-notes-dl";
            fs::remove_all(tmp_dl, ec);
            std::string saved_note = horeyeus::handle_notes_save_file_message("utf8:case-board.html\n<!doctype html><html>ok</html>", tmp_dl);
            CHECK(!saved_note.empty() && fs::exists(saved_note, ec), "Native notes_save bridge should write downloadable HTML note page");
            std::string saved_png = horeyeus::handle_notes_save_file_message("base64:board.png\nSGVsbG8=", tmp_dl);
            CHECK(!saved_png.empty() && fs::exists(saved_png, ec), "Native notes_save bridge should decode and write base64 snapshots");
            auto tmp_store_file = tmp_dl / "notes_boards.json";
            CHECK(horeyeus::save_notes_store_json("{\"activeBoardId\":\"b1\",\"boards\":[]}", tmp_store_file) &&
                  horeyeus::load_notes_store_json(tmp_store_file).find("\"b1\"") != std::string::npos,
                  "Native notes_sync bridge should persist sparse boards across sessions");
            fs::remove_all(tmp_dl, ec);

            // Fullscreen video (OFF by default), smooth media playback & auto-update config + UI + boot script
            horeyeus::UserConfig def_media_cfg;
            CHECK(!def_media_cfg.auto_fullscreen_videos && def_media_cfg.smooth_media_playback &&
                      def_media_cfg.auto_update_enabled,
                  "Auto full-screen videos must be OFF by default while smooth media & auto-update default ON");
            std::string gen_default_settings = horeyeus::build_settings_page_html(def_media_cfg, em2, "general");
            CHECK(gen_default_settings.find("AUTO FULL-SCREEN VIDEOS: OFF (DEFAULT)") != std::string::npos &&
                      gen_default_settings.find("cfg_autofs:1") != std::string::npos &&
                      gen_default_settings.find("SMOOTH MEDIA PLAYBACK: ON") != std::string::npos &&
                      gen_default_settings.find("AUTO-UPDATE: ON") != std::string::npos &&
                      gen_default_settings.find("check_updates") != std::string::npos &&
                      gen_default_settings.find("Advanced Keyboard Command Prompt") != std::string::npos &&
                      gen_default_settings.find("<details>") != std::string::npos,
                  "Settings page must render default-off auto-fs, smooth media, auto-update, and collapsed Vim option");
            def_media_cfg.auto_fullscreen_videos = true;
            def_media_cfg.smooth_media_playback = false;
            def_media_cfg.auto_update_enabled = false;
            std::string media_ini = def_media_cfg.export_config_text();
            CHECK(media_ini.find("auto_fullscreen_videos=1") != std::string::npos &&
                      media_ini.find("smooth_media_playback=0") != std::string::npos &&
                      media_ini.find("auto_update_enabled=0") != std::string::npos,
                  "Config export must serialize auto_fullscreen_videos, smooth_media_playback, and auto_update_enabled");
            horeyeus::UserConfig reimported_media_cfg;
            reimported_media_cfg.import_config_text(media_ini);
            CHECK(reimported_media_cfg.auto_fullscreen_videos &&
                      !reimported_media_cfg.smooth_media_playback &&
                      !reimported_media_cfg.auto_update_enabled,
                  "Config import must round-trip toggled media and auto-update flags");
            std::string gen_settings = horeyeus::build_settings_page_html(reimported_media_cfg, em2, "general");
            CHECK(gen_settings.find("AUTO FULL-SCREEN VIDEOS: ON") != std::string::npos &&
                  gen_settings.find("cfg_autofs:0") != std::string::npos &&
                  gen_settings.find("SMOOTH MEDIA PLAYBACK: OFF") != std::string::npos &&
                  gen_settings.find("cfg_smooth_media:1") != std::string::npos &&
                  gen_settings.find("AUTO-UPDATE: OFF") != std::string::npos &&
                  gen_settings.find("cfg_auto_update:1") != std::string::npos,
                  "Settings page must render interactive toggles for auto full-screen videos, smooth media, and auto-update");
            std::string boot_js(horeyeus::kBootUserScript);
            CHECK(boot_js.find("horeyeus-media-style") != std::string::npos &&
                  boot_js.find("horeyeus-smooth-video") != std::string::npos &&
                  boot_js.find("media_fs:enter") != std::string::npos &&
                  boot_js.find("media_fs:exit") != std::string::npos &&
                  boot_js.find("__horeyeusExitMediaFs") != std::string::npos &&
                  boot_js.find("installTheme") != std::string::npos,
                  "Boot user script must include smooth video acceleration, fullscreen, and theme-install bridge handlers");

            // Shareable themes: PTHEME1 share codes, .ptheme export/import, hex sanitization, and config persistence
            horeyeus::UserConfig tcfg;
            tcfg.set_theme_by_name("cyberpunk");
            std::string preset_code = tcfg.export_theme_share_code();
            CHECK(preset_code.rfind("PTHEME1:Cyberpunk|", 0) == 0, "Preset theme should export compact PTHEME1 share code");
            horeyeus::UserConfig imported_theme;
            CHECK(imported_theme.import_shared_theme("PTHEME1:Solar%20Gold|10141C|181E2A|FFFFFF|FFD400|00E5A8|FF4D4D|334155"),
                  "7-color PTHEME1 share code should import cleanly");
            CHECK(imported_theme.theme_name() == "custom" && imported_theme.custom_theme_label == "Solar Gold" &&
                  imported_theme.palette().bg == "#10141C" && imported_theme.palette().accent == "#FFD400",
                  "Imported shared theme should activate custom palette");
            CHECK(horeyeus::UserConfig::sanitize_hex_color("red;}</style><script>", "#090B10") == "#090B10",
                  "Hostile theme color strings must be rejected to prevent CSS/HTML injection");
            std::string ptheme_txt = imported_theme.export_ptheme_text();
            horeyeus::UserConfig from_ptheme;
            CHECK(from_ptheme.import_shared_theme(ptheme_txt) && from_ptheme.custom_theme_label == "Solar Gold",
                  ".ptheme file text should round-trip cleanly");
            horeyeus::UserConfig roundtrip_cfg;
            roundtrip_cfg.import_config_text(imported_theme.export_config_text());
            CHECK(roundtrip_cfg.has_custom_theme && roundtrip_cfg.theme_name() == "custom" &&
                  roundtrip_cfg.palette().bg == "#10141C",
                  "Config INI export/import should preserve active custom shared theme");
            std::string themes_html = horeyeus::build_settings_page_html(roundtrip_cfg, em2, "themes");
            CHECK(themes_html.find("COPY SHARE CODE") != std::string::npos &&
                  themes_html.find("EXPORT .PTHEME FILE") != std::string::npos &&
                  themes_html.find("Custom Theme Studio") != std::string::npos,
                  "Settings Themes tab should render share code copy, .ptheme export/import, and Custom Theme Studio");
        }
        fs::remove_all(tmp_ext_dir, ec);
    }

    // HOR EYE US: Per-site data saving, History, Unified Account, Extra UI pages, and Auto-Updater
    {
        std::error_code ec;
        const fs::path tmp_hyu = horeyeus::platform::temp_root_dir() / "horeyeus_test_horeyeus";
        fs::remove_all(tmp_hyu, ec);
        fs::create_directories(tmp_hyu, ec);

        // 1. Per-site saved data & history
        CHECK(horeyeus::PrivacyManager::extract_site_host("https://Sub.Example.org:8443/path?x=1") == "sub.example.org",
              "extract_site_host should normalize lower-case hostname");
        horeyeus::PrivacyManager pm2;
        pm2.init_directories((tmp_hyu / "privacy").string());
        CHECK(pm2.save_site_data("https://docs.example.org/page", "{\"theme\":\"gold\",\"n\":\"1\"}"),
              "save_site_data should persist chosen host and localStorage snapshot");
        CHECK(pm2.is_site_saved("docs.example.org") && pm2.saved_sites().size() == 1 &&
                  pm2.saved_sites()[0] == "docs.example.org",
              "Saved site should appear in saved_sites()");
        CHECK(pm2.load_site_storage_snapshot("docs.example.org").find("gold") != std::string::npos,
              "Loaded site snapshot should preserve saved JSON");
        CHECK(pm2.build_site_storage_restore_script("https://docs.example.org/other")
                      .find("localStorage.setItem") != std::string::npos,
              "Saved site restore script should re-hydrate localStorage");
        CHECK(pm2.remove_saved_site("docs.example.org") && !pm2.is_site_saved("docs.example.org"),
              "remove_saved_site should forget site");
        pm2.save_site_data("one.example");
        pm2.save_site_data("two.example");
        CHECK(pm2.clear_all_saved_sites() == 2 && pm2.saved_sites().empty(),
              "clear_all_saved_sites should remove all whitelisted hosts");
        pm2.record_history("https://horeyeus.com/");
        CHECK(pm2.history().size() == 1, "record_history should log standard session URLs");
        pm2.clear_history();
        CHECK(pm2.history().empty(), "clear_history should clear recorded session URLs");

        // 2. Unified Project Account persistence & export isolation
        const std::string acc_dir = (tmp_hyu / "account").string();
        horeyeus::AccountSession acc;
        acc.username = "horus_dev";
        acc.token = "tok_secret_99";
        acc.karma = 42;
        acc.api_origin = "https://horeyeus.com";
        CHECK(horeyeus::save_account_session(acc, acc_dir),
              "save_account_session should persist account.ini");
        horeyeus::AccountSession loaded_acc = horeyeus::load_account_session(acc_dir);
        CHECK(loaded_acc.is_signed_in() && loaded_acc.username == "horus_dev" &&
                  loaded_acc.token == "tok_secret_99" && loaded_acc.karma == 42,
              "load_account_session should round-trip username, token, and karma");
        horeyeus::UserConfig clean_cfg;
        CHECK(clean_cfg.export_config_text().find("tok_secret_99") == std::string::npos,
              "config.ini export must never contain account auth tokens");
        horeyeus::clear_account_session(acc_dir);
        CHECK(!horeyeus::load_account_session(acc_dir).is_signed_in(),
              "clear_account_session should remove persisted session");

        // 3. Built-in Extra Pages & 3x3 Sacred Emblem
        const std::string mark_svg = horeyeus::build_horeyeus_mark_svg(64);
        CHECK(mark_svg.find("HOR EYE US 3x3 Sacred Emblem") != std::string::npos &&
                  mark_svg.find("<svg") != std::string::npos,
              "build_horeyeus_mark_svg should emit sacred 3x3 SVG emblem");
        std::vector<horeyeus::DownloadItemInfo> dls = {
            {1, "horeyeus-base.tar.gz", "https://example.org/dl", (tmp_hyu / "dl.tar.gz").string(), "completed", 1.0, 2048},
        };
        CHECK(horeyeus::build_downloads_page_html(dls, clean_cfg).find("horeyeus-base.tar.gz") != std::string::npos,
              "Downloads page should render tracked download items");
        CHECK(horeyeus::build_history_page_html({"https://example.com"}, clean_cfg).find("https://example.com") !=
                  std::string::npos,
              "History page should render visited URLs");
        CHECK(horeyeus::build_account_page_html(acc, clean_cfg).find("@horus_dev") != std::string::npos &&
                  horeyeus::build_account_page_html(acc, clean_cfg).find("Karma: 42") != std::string::npos,
              "Account page should render active session username and karma");

        // 4. Auto-Updating Launcher (horeyeus::updater)
        CHECK(horeyeus::updater::sha256_string("") ==
                  "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
              "SHA-256 empty NIST vector must match");
        CHECK(horeyeus::updater::sha256_string("abc") ==
                  "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
              "SHA-256 'abc' NIST vector must match");
        const fs::path hash_sample = tmp_hyu / "sample.bin";
        {
            std::ofstream hf(hash_sample, std::ios::binary | std::ios::trunc);
            hf << "abc";
        }
        CHECK(horeyeus::updater::sha256_file(hash_sample) ==
                  "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
              "sha256_file must match SHA-256 of file contents");
        CHECK(horeyeus::updater::compare_semver("2.0.1", "2.0.0") > 0 &&
                  horeyeus::updater::compare_semver("2.0.0", "2.0.0") == 0 &&
                  horeyeus::updater::compare_semver("1.9.9", "2.0.0") < 0,
              "compare_semver must order semantic versions accurately");
        CHECK(horeyeus::updater::is_safe_update_url("https://horeyeus.com/api/releases") &&
                  horeyeus::updater::is_safe_update_url("http://127.0.0.1:8080/r") &&
                  !horeyeus::updater::is_safe_update_url("file:///etc/passwd") &&
                  !horeyeus::updater::is_safe_update_url("https://bad url;rm"),
              "is_safe_update_url must enforce https/loopback and block unsafe URLs");

        const std::string mock_manifest =
            R"({"editions":{"base":{"version":"2.4.0","downloads":{"linux":{"file":"horeyeus-base-1.0.0-linux-x86_64.tar.gz","url":"https://horeyeus.com/api/download?edition=base&os=linux","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"}}}}})";
        horeyeus::updater::ReleaseManifest parsed =
            horeyeus::updater::parse_release_manifest(mock_manifest, "linux");
        CHECK(parsed.valid() && parsed.version == "2.4.0" && parsed.sha256.size() == 64 &&
                  parsed.file == "horeyeus-base-1.0.0-linux-x86_64.tar.gz",
              "parse_release_manifest must parse unified /api/releases JSON shape");

        const fs::path tampered_pkg = tmp_hyu / "tampered.tar.gz";
        {
            std::ofstream tf(tampered_pkg, std::ios::binary | std::ios::trunc);
            tf << "corrupted payload";
        }
        std::string upd_err;
        CHECK(!horeyeus::updater::apply_update_package(tampered_pkg, parsed, tmp_hyu / "bin",
                                                       (tmp_hyu / "upd_data").string(), upd_err) &&
                  !fs::exists(tampered_pkg),
              "apply_update_package must reject checksum mismatches and remove tampered packages");

        const fs::path bin_dir = tmp_hyu / "launcher_bin";
        const fs::path upd_data = tmp_hyu / "launcher_data";
#ifdef _WIN32
        const std::string expected_bin_name = "horeyeus-base.exe";
#else
        const std::string expected_bin_name = "horeyeus-base";
#endif
        CHECK(horeyeus::updater::resolve_browser_binary(bin_dir, upd_data.string()) == (bin_dir / expected_bin_name),
              "resolve_browser_binary should fall back to sibling binary before an update is staged");
        fs::create_directories(upd_data / "app", ec);
        {
            std::ofstream bf(upd_data / "app" / expected_bin_name, std::ios::binary | std::ios::trunc);
            bf << "stub";
        }
        CHECK(horeyeus::updater::write_installed_version(upd_data.string(), "2.4.0", parsed.sha256),
              "write_installed_version should record staged version metadata");
        CHECK(horeyeus::updater::resolve_browser_binary(bin_dir, upd_data.string()) ==
                  (upd_data / "app" / expected_bin_name),
              "resolve_browser_binary should launch staged app binary when newer version is recorded");

        fs::remove_all(tmp_hyu, ec);
    }

    // Legacy (pre-rename) compatibility: saved URLs, prowseir:// links, data dir, extension + bridge aliases
    {
        const std::string cur(horeyeus::kDefaultOrigin);
        const std::string old(horeyeus::kLegacyOrigin);
        CHECK(horeyeus::migrate_legacy_url(old + "/forum") == cur + "/forum", "Legacy origin URL should map to current origin");
        CHECK(horeyeus::migrate_legacy_url(old) == cur, "Bare legacy origin should map to current origin");
        CHECK(horeyeus::migrate_legacy_url(old + ".evil.com/x") == old + ".evil.com/x",
              "Look-alike host must not be rewritten");
        CHECK(horeyeus::migrate_legacy_url("PROWSEIR://notes/") == "horeyeus://notes/", "Legacy scheme should map case-insensitively");
        CHECK(horeyeus::migrate_legacy_url("https://example.org/prowseir://x") == "https://example.org/prowseir://x",
              "Unrelated URLs must stay untouched");

        horeyeus::UserConfig nav_cfg;
        CHECK(horeyeus::normalize_browser_input("prowseir://settings/", nav_cfg) == "horeyeus://settings/",
              "Old prowseir:// bookmarks should open the matching built-in page");

        horeyeus::UserConfig lc;
        lc.import_config_text("homepage=prowseir://home/\nextensions_store_url=" + old + "/extensions\nforum_url=" + old +
                              "/forum\nupdate_manifest_url=" + old + "/api/releases\n");
        CHECK(lc.homepage == "horeyeus://home/" && lc.extensions_store_url == cur + "/extensions" &&
                  lc.forum_url == cur + "/forum" && lc.update_manifest_url == cur + "/api/releases",
              "Legacy config values should be rewritten on import/load");
        lc.import_config_text("forum_url=https://forum.example.org/\n");
        CHECK(lc.forum_url == "https://forum.example.org/", "Custom user URLs must be preserved");

        std::error_code ec;
        const fs::path root = horeyeus::platform::temp_root_dir() / "horeyeus_test_legacy_migration";
        fs::remove_all(root, ec);
        const fs::path old_dir = root / "prowseir-base";
        const fs::path new_dir = root / "horeyeus-base";
        fs::create_directories(old_dir / "extensions", ec);
        fs::create_directories(old_dir / "app", ec);
        std::ofstream(old_dir / "config.ini") << "theme=emerald\nforum_url=" << old << "/forum\n";
        std::ofstream(old_dir / "account.ini") << "username=tester\ntoken=t0k\nkarma=3\napi_origin=" << old << "\n";
        std::ofstream(old_dir / "bookmarks.tsv") << "https://example.org\tExample\t1\n";
        std::ofstream(old_dir / "extensions" / "zen.pext") << "id=zen\n---CODE---\nprowseirExt.onCleanup(function(){});\n";
        std::ofstream(old_dir / "installed_version.ini") << "version=2.0.0\n";
        std::ofstream(old_dir / "app" / "prowseir-base") << "old-binary";

        CHECK(horeyeus::migrate_legacy_data_dir(new_dir.string(), old_dir.string()),
              "Legacy data dir should migrate when the new dir is missing");
        CHECK(fs::exists(new_dir / "config.ini") && fs::exists(new_dir / "bookmarks.tsv") &&
                  fs::exists(new_dir / "extensions" / "zen.pext"),
              "Migration should copy settings, bookmarks and extensions");
        CHECK(!fs::exists(new_dir / "app") && !fs::exists(new_dir / "installed_version.ini"),
              "Migration must skip the old auto-updater payload");
        CHECK(fs::exists(old_dir / "config.ini"), "Migration must leave the legacy dir intact");
        horeyeus::UserConfig mc;
        mc.load((new_dir / "config.ini").string());
        CHECK(mc.theme_name() == "emerald" && mc.forum_url == cur + "/forum", "Migrated config should load with rewritten URLs");
        const auto acc = horeyeus::load_account_session(new_dir.string());
        CHECK(acc.username == "tester" && acc.token == "t0k" && acc.api_origin == cur,
              "Migrated account should keep login and use the current origin");
        CHECK(!horeyeus::migrate_legacy_data_dir(new_dir.string(), old_dir.string()),
              "Migration must be a no-op once the new dir exists");
        bool leftover_staging = false;
        for (const auto& e : fs::directory_iterator(root, ec))
            if (e.path().filename().string().find(".migrating-") != std::string::npos) leftover_staging = true;
        CHECK(!leftover_staging, "Migration should not leave staging dirs behind");
        CHECK(!horeyeus::migrate_legacy_data_dir((root / "fresh").string(), (root / "missing").string()),
              "Migration should do nothing when there is no legacy dir");
        fs::remove_all(root, ec);

        horeyeus::HoreyeusExtension le;
        le.id = "legacy-ext";
        le.name = "Legacy Ext";
        le.js_code = "prowseirExt.onCleanup(function(){});";
        const std::string apply_js = horeyeus::ExtensionsManager::build_live_apply_script(le);
        CHECK(apply_js.find("new Function('horeyeusExt', 'prowseirExt', code)") != std::string::npos,
              "Extensions written for the old prowseirExt name should still run");
        CHECK(std::string(horeyeus::kBootUserScript).find("window.prowseirBridge = window.prowseirBridge || window.horeyeusBridge") !=
                  std::string::npos,
              "Boot script should expose the legacy prowseirBridge alias");
    }

    std::cout << "[PASS] All " << g_passed << " Horeyeus Base (No-AI) tests passed!\n";
    return 0;
}
