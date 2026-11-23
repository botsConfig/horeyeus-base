#include "../src/bookmarks.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/privacy_manager.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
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

int main() {
    std::error_code ec;

    // 1. Config persistence, URL encoding & search engine routing
    CHECK(prowseir::url_encode("hello world&a=1") == "hello%20world%26a%3D1",
          "url_encode should percent-encode spaces and reserved characters");

    const fs::path tmp_root = prowseir::platform::temp_root_dir();

    std::string tmp_cfg = (tmp_root / "prowseir-base-test-cfg.ini").string();
    fs::remove(tmp_cfg, ec);
    {
        prowseir::UserConfig cfg;
        cfg.set_theme_by_name("light");
        cfg.search_engine = "scholar";
        cfg.default_zoom = 1.2;
        cfg.save(tmp_cfg);

        prowseir::UserConfig cfg2;
        cfg2.load(tmp_cfg);
        CHECK(cfg2.theme == prowseir::ThemeMode::HighContrastLight, "Config should persist theme");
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

    // 2. All 7 High-Contrast Themes round-trip & cycle
    {
        prowseir::UserConfig ucfg;
        CHECK(prowseir::UserConfig::all_themes().size() == 7, "Should support 7 distinct high-contrast themes");
        for (const auto& [tk, tlabel] : prowseir::UserConfig::all_themes()) {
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

    // 3. Isolated PrivacyManager (uses /tmp/prowseir-base-session-* & auto-deletes cache on close)
    std::string tmp_saved = (tmp_root / "prowseir-base-test-saved").string();
    fs::remove_all(tmp_saved, ec);
    {
        prowseir::PrivacyManager pm;
        pm.init_directories(tmp_saved);
        CHECK(pm.session_dir().find("prowseir-base-session-") != std::string::npos,
              "PrivacyManager should use isolated prowseir-base session dir");
        std::string cdir = pm.cache_dir();
        { std::ofstream f(fs::path(cdir) / "c.bin"); f << "x"; }

        CHECK(prowseir::PrivacyManager::is_tracker_domain("doubleclick.net"), "Should flag doubleclick.net as tracker");
        CHECK(prowseir::PrivacyManager::is_tracker_domain("analytics.example.org"), "Should flag analytics.* subdomain");
        CHECK(!prowseir::PrivacyManager::is_tracker_domain("en.wikipedia.org"), "Should not flag wikipedia.org as tracker");
        CHECK(prowseir::PrivacyManager::is_tracker_cookie("example.com", "_ga"), "Should flag _ga cookie as tracker");
        CHECK(!prowseir::PrivacyManager::is_tracker_cookie("example.com", "session_id"), "Should keep normal session_id cookie");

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
        prowseir::PrivacyManager pm2;
        pm2.init_directories(tmp_saved);
        CHECK(pm2.restored_tabs().size() == 2, "Saved tabs should restore on next launch");
        pm2.shutdown_and_delete_cache();
    }
    fs::remove_all(tmp_saved, ec);

    // 4. Clean Bookmarks (zero AI claim fields)
    std::string tmp_bm = (tmp_root / "prowseir-base-test-bm").string();
    fs::remove_all(tmp_bm, ec);
    {
        prowseir::BookmarkManager bm;
        bm.init(tmp_bm);
        CHECK(bm.add_or_update_page("https://duckduckgo.com", "DuckDuckGo"), "Should add bookmark");
        CHECK(bm.is_bookmarked("https://duckduckgo.com"), "Should report page bookmarked");
        CHECK(bm.export_all_text().find("PROWSEIR BASE") != std::string::npos, "Export should include PROWSEIR BASE header");

        prowseir::BookmarkManager bm2;
        bm2.init(tmp_bm);
        CHECK(bm2.page_bookmarks().size() == 1 && bm2.is_bookmarked("https://duckduckgo.com"),
              "Bookmarks should persist across restarts");
        CHECK(bm2.remove_page("https://duckduckgo.com") && !bm2.is_bookmarked("https://duckduckgo.com"),
              "Should remove bookmark cleanly");
    }
    fs::remove_all(tmp_bm, ec);

    // 5. Built-in Home & Bookmarks HTML verify zero AI / Clearview Atlas / Deception Test Lab UI
    {
        prowseir::BookmarkManager bm;
        std::string tmp_bm_html = (tmp_root / "prowseir-base-test-bm-html").string();
        bm.init(tmp_bm_html);
        prowseir::UserConfig cfg;
        std::string home = prowseir::build_home_page_html(bm, cfg);
        std::string bms = prowseir::build_bookmarks_page_html(bm, cfg);
        CHECK(home.find("PROWSEIR BASE") != std::string::npos, "Home page should display PROWSEIR BASE");
        CHECK(home.find("by roman a. s. arco") != std::string::npos, "Home page should preserve author arch mark");
        CHECK(home.find("Clearview Atlas") == std::string::npos &&
              home.find("prowseir://test/") == std::string::npos &&
              home.find("prowseir://atlas/") == std::string::npos &&
              home.find("ASK AI") == std::string::npos,
              "Home page must contain zero AI, Clearview Atlas, or Test Lab links");
        CHECK(bms.find("SAVED BOOKMARKS") != std::string::npos &&
              bms.find("DECEPTION") == std::string::npos,
              "Bookmarks page must contain zero deception claim UI");
        fs::remove_all(tmp_bm_html, ec);
    }

    // 6. Config Export/Import + Allow Popups + Extensions Manager (Auto-Import, Site Matching & Live Script Bridge)
    {
        prowseir::UserConfig c1;
        c1.set_theme_by_name("cyberpunk");
        c1.allow_popups = false;
        c1.homepage = "https://example.org";
        std::string exported = c1.export_config_text();
        CHECK(exported.find("allow_popups=0") != std::string::npos, "Config export should serialize allow_popups");
        CHECK(exported.find("theme=cyberpunk") != std::string::npos, "Config export should serialize theme");
        prowseir::UserConfig c2;
        c2.import_config_text(exported);
        CHECK(c2.theme_name() == "cyberpunk" && !c2.allow_popups && c2.homepage == "https://example.org",
              "Config import should restore exported toggles and options");

        std::string tmp_ext_dir = (tmp_root / "prowseir-base-test-exts").string();
        fs::remove_all(tmp_ext_dir, ec);
        {
            prowseir::ExtensionsManager em;
            em.init(tmp_ext_dir);
            prowseir::ProwseirExtension e1;
            e1.name = "Wiki Booster";
            e1.description = "Enhances Wikipedia articles live";
            e1.global = false;
            e1.site_pattern = "wikipedia.org";
            e1.js_code = "console.log('wiki live');";
            e1.css_code = "p { line-height: 1.7; }";
            auto saved = em.install_or_update(e1);
            CHECK(saved.id == "wiki-booster", "Extension ID should sanitize cleanly");
            CHECK(prowseir::ExtensionsManager::matches_url(saved, "https://en.wikipedia.org/wiki/Test"),
                  "Site-scoped extension should match subdomain");
            CHECK(!prowseir::ExtensionsManager::matches_url(saved, "https://example.com/"),
                  "Site-scoped extension should not match unrelated host");
            CHECK(!prowseir::ExtensionsManager::matches_url(saved, "prowseir://settings/"),
                  "Extension must never inject into internal prowseir:// pages");

            prowseir::ProwseirExtension e2;
            e2.name = "Global Dimmer";
            e2.global = true;
            e2.js_code = "window.__dim=1;";
            auto s2 = em.install_or_update(e2);
            CHECK(prowseir::ExtensionsManager::matches_url(s2, "https://any-site.org/page"),
                  "Global extension should match any external website");

            // Verify auto-import on next session
            prowseir::ExtensionsManager em2;
            em2.init(tmp_ext_dir);
            CHECK(em2.all().size() == 2, "Extensions must auto-import on next browser session");
            CHECK(em2.build_all_active_script().find("wiki live") != std::string::npos,
                  "Active extension script bundle should include live JS code");

            // Verify JSON bridge parser + Settings HTML
            auto parsed = prowseir::ExtensionsManager::parse_json_payload(
                R"({"id":"test-id","name":"Bridge Ext","description":"From Store","site_pattern":"example.org","global":false,"js_code":"alert(\"hi\")\n"})");
            CHECK(parsed.id == "test-id" && !parsed.global && parsed.site_pattern == "example.org",
                  "JSON bridge parser should parse store extension payloads");

            std::string settings_html = prowseir::build_settings_page_html(c2, em2, "extensions");
            CHECK(settings_html.find("EXPORT CONFIG (.INI)") != std::string::npos &&
                  settings_html.find("Wiki Booster") != std::string::npos &&
                  settings_html.find("THEMES (7)") != std::string::npos &&
                  settings_html.find("VIM ':' MODE: OFF (DEFAULT)") != std::string::npos &&
                  settings_html.find("SAVE STORE URL") != std::string::npos &&
                  settings_html.find("SAVE FORUM URL") != std::string::npos,
                  "Settings page should include config export, relocated themes, opt-in Vim mode (OFF default), store/forum URLs, and installed extensions");
            CHECK(!prowseir::UserConfig().vim_mode_enabled, "Vim ':' mode must be disabled by default");

            std::string notes_html = prowseir::build_notes_page_html(c2);
            CHECK(notes_html.find("prowseir-sparse-notes-v1") != std::string::npos &&
                  notes_html.find("Detective Corkboard") != std::string::npos &&
                  notes_html.find("Soft Grid (Default") != std::string::npos &&
                  notes_html.find("Download Note Page (.html)") != std::string::npos &&
                  notes_html.find("Elements Organizer") != std::string::npos &&
                  notes_html.find("Connect Red String") != std::string::npos,
                  "Notes page should include infinite sparse board, detective red strings, low-contrast grid default, left organizer menu, and HTML export");

            auto tmp_dl = tmp_root / "prowseir-base-notes-dl";
            fs::remove_all(tmp_dl, ec);
            std::string saved_note = prowseir::handle_notes_save_file_message("utf8:case-board.html\n<!doctype html><html>ok</html>", tmp_dl);
            CHECK(!saved_note.empty() && fs::exists(saved_note, ec), "Native notes_save bridge should write downloadable HTML note page");
            std::string saved_png = prowseir::handle_notes_save_file_message("base64:board.png\nSGVsbG8=", tmp_dl);
            CHECK(!saved_png.empty() && fs::exists(saved_png, ec), "Native notes_save bridge should decode and write base64 snapshots");
            auto tmp_store_file = tmp_dl / "notes_boards.json";
            CHECK(prowseir::save_notes_store_json("{\"activeBoardId\":\"b1\",\"boards\":[]}", tmp_store_file) &&
                  prowseir::load_notes_store_json(tmp_store_file).find("\"b1\"") != std::string::npos,
                  "Native notes_sync bridge should persist sparse boards across sessions");
            fs::remove_all(tmp_dl, ec);
        }
        fs::remove_all(tmp_ext_dir, ec);
    }

    std::cout << "[PASS] All " << g_passed << " Prowseir Base (No-AI) tests passed!\n";
    return 0;
}
