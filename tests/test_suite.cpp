#include "../src/bookmarks.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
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

    std::cout << "[PASS] All " << g_passed << " Prowseir Base (No-AI) tests passed!\n";
    return 0;
}
