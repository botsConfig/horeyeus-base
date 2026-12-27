// Unit and integration tests for the shared browser code (run by make test), including passkeys and the vault.
#include "../src/ai_bridge.hpp"
#include "../src/ai_agent.hpp"
#include "../src/ai_core.hpp"
#include "../src/ai_secrets.hpp"
#include "../src/ai_service.hpp"
#include "../src/bookmarks.hpp"
#include "../src/builtin_extra_pages.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/community_pages.hpp"
#include "../src/config.hpp"
#include "../src/debug_log.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/js_payloads.hpp"
#include "../src/navigation.hpp"
#include "../src/go_udp_core.hpp"
#include "../src/history_suggest.hpp"
#include "../src/passkeys.hpp"
#if defined(__linux__)
#include "../src/passkeys_openssl.hpp"
#endif
#include "../src/privacy_manager.hpp"
#include "../src/reading_list.hpp"
#include "../src/reskin_runtime.hpp"
#include "../src/ui_i18n.hpp"
#include "../src/corner_style.hpp"
#include "../src/chrome_layout.hpp"
#include "../src/page_finish.hpp"
#include "../src/gtk_icons.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/favicon_cache.hpp"
#include "../src/port_common.hpp"
#include "../src/community_pages.hpp"
#include "../src/command_palette.hpp"
#include "../src/keybinds.hpp"
#include "../src/ai_panel.hpp"
#include "../src/site_modes.hpp"
#include "../src/tab_drag.hpp"
#include "../src/tab_colors.hpp"
#include "../src/updater.hpp"
#include "../src/vault.hpp"
#include "../src/data_import.hpp"
#include "../src/web_suggest.hpp"
#include "../src/tools_pages.hpp"
#include "../src/content_scripts.hpp"
#include "../src/notes_page.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <regex>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// ==================== TEST HELPERS ====================
namespace fs = std::filesystem;

static int g_passed = 0;
static int run_vault_tests();
static int run_data_import_tests();
static int run_ai_tests();
static int run_ai_net_tests();
static int run_debug_log_tests();
static int run_ai_service_tests();
static int run_ai_page_tests();
static int run_ai_bridge_tests();
static int run_ai_browse_notes_tests();
static int run_ai_notes_plan_tests();
static int run_ai_local_setup_tests();
static int run_passkey_tests();

#define CHECK(cond, msg)                                                                       \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            std::cerr << "[FAIL] " << msg << " (" << __FILE__ << ":" << __LINE__ << ")\n";     \
            return 1;                                                                          \
        }                                                                                      \
        ++g_passed;                                                                            \
    } while (0)

// Per-process scratch paths. Several test processes may run on one machine at once (CI shards, two coders), so a test
// never uses a fixed name under temp_root_dir(): test_tmp_path("name") gives "<name>-<pid>-<random>" (the extension, if
// any, stays last) and every path handed out is removed again when the process exits.
static std::vector<fs::path>& test_tmp_registry() {
    static std::vector<fs::path> v;
    return v;
}
static void test_tmp_cleanup() {
    std::error_code ec;
    for (const fs::path& p : test_tmp_registry()) fs::remove_all(p, ec);
}
static fs::path test_tmp_path(const std::string& name) {
    static const std::string tag = [] {
        std::random_device rd;
        std::ostringstream o;
        o << horeyeus::platform::current_pid() << "-" << std::hex << rd() << rd();
        test_tmp_registry();  // construct the list first, so it is destroyed after the exit sweep has used it
        std::atexit(test_tmp_cleanup);
        return o.str();
    }();
    const fs::path n(name);
    const fs::path p = horeyeus::platform::temp_root_dir() / (n.stem().string() + "-" + tag + n.extension().string());
    test_tmp_registry().push_back(p);
    return p;
}

// Ideas packages: each file defines static int run_pkgN_tests().
#include "test_pkg1.inc"
#include "test_pkg2.inc"
#include "test_pkg3.inc"
#include "test_pkg4.inc"
#include "test_tools.inc"
#include "test_scripts.inc"
#include "test_notes.inc"
#include "test_logic_a.inc"
#include "test_logic_b.inc"
#include "test_logic_c.inc"
#include "test_logic_d.inc"
#include "test_logic_e.inc"
#include "test_r2_pages.inc"
#include "test_r2_import.inc"
#include "test_r2_vault.inc"
#include "test_b1_01.inc"
#include "test_b1_02.inc"
#include "test_b1_03.inc"
#include "test_b1_04.inc"
#include "test_b1_05.inc"
#include "test_b1_06.inc"
#include "test_b1_07.inc"
#include "test_b1_08.inc"
#include "test_b1_09.inc"
#include "test_b1_10.inc"
#include "test_b1_11.inc"
#include "test_b1_12.inc"
#include "test_b1_13.inc"
#include "test_b2_01.inc"
#include "test_b2_02.inc"
#include "test_b2_03.inc"
#include "test_b2_04.inc"
#include "test_b2_05.inc"
#include "test_b2_06.inc"
#include "test_b2_07.inc"
#include "test_b2_08.inc"
#include "test_b2_09.inc"
#include "test_b2_10.inc"
#include "test_b2_11.inc"
#include "test_b2_12.inc"
#include "test_b2_13.inc"
#include "test_b3_01.inc"
#include "test_b3_02.inc"
#include "test_b3_03.inc"
#include "test_b3_04.inc"
#include "test_b3_05.inc"
#include "test_b3_06.inc"
#include "test_b3_07.inc"
#include "test_b3_08.inc"
#include "test_b3_09.inc"
#include "test_b3_10.inc"
#include "test_b3_11.inc"
#include "test_b3_12.inc"
#include "test_b3_13.inc"
#include "test_f01.inc"
#include "test_f02.inc"
#include "test_f03.inc"
#include "test_f04.inc"
#include "test_f05.inc"

// ==================== TEST MAIN ====================
// Code under test saves to the default profile path, so point that at a throwaway folder: a test run must never
// touch the settings of the person who runs it.
static fs::path use_throwaway_profile() {
    const fs::path dir = test_tmp_path("horeyeus-test-profile");
    fs::remove_all(dir);
    fs::create_directories(dir);
#if defined(_WIN32)
    _putenv_s("LOCALAPPDATA", dir.string().c_str());
#elif defined(__APPLE__)
    setenv("HOME", dir.string().c_str(), 1);
#else
    setenv("XDG_DATA_HOME", dir.string().c_str(), 1);
#endif
    return dir;
}

// Page-message names that a built-in page really posts but that are NOT on the whitelist in src/page_messages.hpp. They are
// listed here (instead of being added to the whitelist, which this test file does not own) so the scan stays green while the
// gap is visible; each entry names the page that posts it. Remove an entry as soon as the name is whitelisted: the test below
// also fails when an entry here is no longer a gap, so this list cannot go stale.
static const std::pair<const char*, const char*> kPageMessageKnownGaps[] = {
    // Auto-fullscreen script injected into ordinary web pages, not a built-in page (src/js_payloads.hpp:213/240); it is
    // accepted before the trusted-page check in browser_ui.cpp (media_fs:enter / media_fs:exit). Deliberately NOT on the
    // whitelist, which lists what built-in pages may post. Reviewed: enter is ignored unless auto_fullscreen_videos is on
    // (default off), and only for the visible, unsplit, non-horeyeus tab; exit only ends a fullscreen this script started.
    {"media_fs:", "auto-fullscreen content script (js_payloads.hpp:213, :240)"},
};
static bool horeyeus_test_known_gap(const std::string& name) {
    for (const auto& g : kPageMessageKnownGaps) if (name == g.first) return true;
    return false;
}

int main(int argc, char** argv) {
    const fs::path test_profile = use_throwaway_profile();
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
        std::ofstream(output / "passkey-shim.js") << horeyeus::passkeys::build_passkey_shim_script("emit-token", false);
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

    CHECK(horeyeus::UserConfig().config_path().rfind(test_profile.string(), 0) == 0, "tests never write to the real profile");

    // ==================== CONFIG, URL ENCODING AND SEARCH ROUTING ====================
    // 1. Config persistence, URL encoding & search engine routing
    CHECK(horeyeus::url_encode("hello world&a=1") == "hello%20world%26a%3D1",
          "url_encode should percent-encode spaces and reserved characters");

    // One private scratch folder per test process; the fixed file names below live inside it.
    const fs::path tmp_root = test_tmp_path("perow-test-root");
    fs::create_directories(tmp_root, ec);

    std::string tmp_cfg = (tmp_root / "perow-test-cfg.ini").string();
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

    // ==================== DEVELOPER BETA LAYOUTS ====================
    {
        namespace beta = horeyeus::beta;
        const char* prev_dev = std::getenv("HOREYEUS_DEV");
        const std::string saved_dev = prev_dev ? prev_dev : "";
        auto set_dev = [](const char* v) {
#if defined(_WIN32)
            _putenv_s("HOREYEUS_DEV", v ? v : "");
#else
            if (v) setenv("HOREYEUS_DEV", v, 1);
            else unsetenv("HOREYEUS_DEV");
#endif
        };

        set_dev(nullptr);
        CHECK(!beta::dev_enabled(), "Beta layouts must be off without HOREYEUS_DEV");
        beta::Layout fresh;
        CHECK(fresh.preset == "classic" && fresh.get(beta::kTabStyle) == "classic" &&
                  fresh.get(beta::kTabPosition) == "top" && !fresh.active(),
              "Fresh beta layout should be the classic layout");

        // ==================== BETA PRESETS ====================
        // Every preset is complete, uses only valid values and ships a theme that imports.
        for (const auto& p : beta::presets()) {
            CHECK(p.values.size() == beta::options().size(), std::string("Preset covers every option: ") + p.id);
            for (const auto& kv : p.values)
                CHECK(beta::valid_value(kv.first, kv.second), std::string("Preset value valid: ") + p.id + "/" + kv.first);
            if (*p.theme_code) {
                horeyeus::UserConfig tc;
                CHECK(tc.import_shared_theme(p.theme_code, true), std::string("Preset theme code imports: ") + p.id);
            }
        }

        beta::Layout l;
        CHECK(l.apply_preset("lagoon").empty() && l.preset == "classic" && !l.active(),
              "Uninstalled reskin must be refused without HOREYEUS_DEV");
        l.set_installed({"classic", "lagoon"});
        const std::string code = l.apply_preset("lagoon");
        CHECK(code.rfind("PTHEME1:", 0) == 0, "Applying an installed reskin returns its theme share code");
        CHECK(l.preset == "lagoon" && l.stored(beta::kTabPosition) == "left" && l.stored(beta::kTabStyle) == "pill",
              "Preset stores all of its option values");
        CHECK(l.get(beta::kTabPosition) == "left" && l.get(beta::kToolbar) == "classic" && l.get(beta::kHome) == "rail" && l.active(),
              "Installed reskin exposes its layout values without HOREYEUS_DEV");

        beta::Layout fallback_l;
        fallback_l.set_installed({"classic", "lagoon"});
        fallback_l.apply_preset("lagoon");
        fallback_l.set_installed({"classic"});
        CHECK(fallback_l.preset == "classic" && !fallback_l.active(),
              "Removing an active reskin from installed set falls back to classic");

        beta::Layout dev_only;
        dev_only.preset = "lagoon";
        dev_only.values.emplace_back(beta::kTabPosition, "left");
        dev_only.values.emplace_back(beta::kToolbar, "split");
        CHECK(dev_only.get(beta::kTabPosition) == "top" && !dev_only.active(),
              "Without HOREYEUS_DEV uninstalled preset values stay classic");
        set_dev("1");
        CHECK(beta::dev_enabled() && dev_only.get(beta::kTabPosition) == "left" &&
                  dev_only.get(beta::kToolbar) == "split" && dev_only.active(),
              "HOREYEUS_DEV=1 exposes any stored beta values");
        set_dev("0");
        CHECK(!beta::dev_enabled() && dev_only.get(beta::kTabPosition) == "top", "HOREYEUS_DEV must be exactly 1");
        set_dev("1");

        CHECK(l.apply_preset("no-such-preset").empty() && l.preset == "lagoon" && l.stored(beta::kTabPosition) == "left",
              "Unknown preset is rejected and leaves the layout unchanged");
        CHECK(!l.set(beta::kTabPosition, "diagonal") && l.stored(beta::kTabPosition) == "left" && l.preset == "lagoon",
              "Invalid option value is rejected");
        CHECK(!l.set("no_such_key", "classic"), "Unknown option key is rejected");
        CHECK(l.set(beta::kDensity, "compact") && l.preset == "custom" && l.get(beta::kDensity) == "compact",
              "Hand-mixing an option switches the preset to custom");

        // ==================== CONFIG.INI ROUND TRIP ====================
        // config.ini round-trip through UserConfig (file + text), invalid values ignored.
        const std::string beta_cfg = (tmp_root / "perow-test-beta.ini").string();
        fs::remove(beta_cfg, ec);
        horeyeus::UserConfig bc;
        bc.beta.set_installed({"classic", "walnut"});
        bc.beta.apply_preset("walnut");
        bc.beta.set(beta::kNewTabButton, "toolbar");
        bc.save(beta_cfg);
        horeyeus::UserConfig bc2;
        bc2.load(beta_cfg);
        CHECK(bc2.beta.preset == "custom" && bc2.beta.is_installed("walnut") &&
                  bc2.beta.stored(beta::kTabPosition) == "bottom" && bc2.beta.stored(beta::kTabStyle) == "folder" &&
                  bc2.beta.stored(beta::kNewTabButton) == "toolbar",
              "Beta layout should survive a config.ini save/load round-trip");
        fs::remove(beta_cfg, ec);

        horeyeus::UserConfig bc3;
        bc3.import_config_text(bc.export_config_text());
        CHECK(bc3.beta.stored(beta::kHome) == "shelf" && bc3.beta.stored(beta::kDensity) == "comfortable",
              "Beta layout should survive config export/import text");
        bc3.import_config_text("beta_tab_style=wobbly\nbeta_preset=not-a-preset\nbeta_bogus_key=1\n");
        CHECK(bc3.beta.stored(beta::kTabStyle) == "folder" && bc3.beta.preset == "custom",
              "Invalid beta values in config.ini are ignored");

        // ==================== HOME ENGAGEMENT STATS ====================
        // Home progress and badges: local-only engagement stats (engagement.hpp).
        {
            horeyeus::UserConfig eng_cfg;
            CHECK(eng_cfg.engagement_badges_enabled, "engagement_badges_enabled should default to on");

            const std::string eng_cfg_file = (tmp_root / "perow-test-engage.ini").string();
            fs::remove(eng_cfg_file, ec);
            eng_cfg.engagement_badges_enabled = false;
            eng_cfg.save(eng_cfg_file);
            horeyeus::UserConfig eng_cfg_loaded;
            eng_cfg_loaded.load(eng_cfg_file);
            CHECK(!eng_cfg_loaded.engagement_badges_enabled,
                  "engagement_badges_enabled should survive a config.ini round-trip");
            fs::remove(eng_cfg_file, ec);

            horeyeus::UserConfig eng_cfg_text;
            eng_cfg_text.import_config_text(eng_cfg.export_config_text());
            CHECK(!eng_cfg_text.engagement_badges_enabled,
                  "engagement_badges_enabled should survive config export/import text");

            horeyeus::EngagementStats eng_stats;
            horeyeus::engagement_record_page(eng_stats, 20261218);
            horeyeus::engagement_record_page(eng_stats, 20261219);
            horeyeus::engagement_record_page(eng_stats, 20261219);
            bool streak_ok = eng_stats.current_streak == 2 && eng_stats.pages_total == 3 && eng_stats.days_used == 2;
            horeyeus::engagement_mark_day(eng_stats, 20261221);
            streak_ok = streak_ok && eng_stats.current_streak == 1 && eng_stats.best_streak == 2;
            CHECK(streak_ok, "Engagement streak counts consecutive days and restarts after a gap");

            CHECK(horeyeus::engagement_days_between(20261231, 20270101) == 1, "Engagement day gap crosses year end");

            const std::string eng_file = (tmp_root / "perow-test-engagement.ini").string();
            fs::remove(eng_file, ec);
            horeyeus::save_engagement(eng_stats, eng_file);
            const horeyeus::EngagementStats eng_back = horeyeus::load_engagement(eng_file);
            CHECK(eng_back.last_day == eng_stats.last_day && eng_back.current_streak == eng_stats.current_streak &&
                      eng_back.best_streak == eng_stats.best_streak && eng_back.days_used == eng_stats.days_used &&
                      eng_back.pages_total == eng_stats.pages_total && eng_back.recent_days == eng_stats.recent_days,
                  "Engagement stats round-trip through engagement.ini");
            fs::remove(eng_file, ec);

            const horeyeus::BookmarkManager eng_bm;
            const horeyeus::UserConfig eng_home_cfg;
            const horeyeus::AccountSession eng_acc;
            const std::string shown = horeyeus::build_home_page_html(eng_bm, eng_home_cfg, nullptr, eng_acc, nullptr, &eng_stats);
            horeyeus::UserConfig eng_off_cfg;
            eng_off_cfg.engagement_badges_enabled = false;
            const std::string hidden_cfg = horeyeus::build_home_page_html(eng_bm, eng_off_cfg, nullptr, eng_acc, nullptr, &eng_stats);
            const std::string hidden_null = horeyeus::build_home_page_html(eng_bm, eng_home_cfg, nullptr, eng_acc, nullptr, nullptr);
            CHECK(shown.find("Your progress") != std::string::npos &&
                      hidden_cfg.find("Your progress") == std::string::npos &&
                      hidden_null.find("Your progress") == std::string::npos,
                  "Home progress card follows engagement_badges_enabled");

            CHECK(horeyeus::engagement_counts_url("https://example.org/") && !horeyeus::engagement_counts_url("perow://home/") &&
                      !horeyeus::engagement_counts_url("goudp://x") && !horeyeus::engagement_counts_url("about:blank"),
                  "Only web pages count toward engagement stats");

            const std::string ep = (tmp_root / "perow-test-engage-hook.ini").string();
            fs::remove(ep, ec);
            horeyeus::UserConfig hook_cfg;
            hook_cfg.engagement_badges_enabled = false;
            horeyeus::engagement_note_page(hook_cfg, "https://example.org/", ep);
            CHECK(!fs::exists(ep), "Engagement off writes no stats file");
            hook_cfg.engagement_badges_enabled = true;
            horeyeus::engagement_note_page(hook_cfg, "https://example.org/", ep);
            CHECK(horeyeus::load_engagement(ep).pages_total == 1, "Engagement on counts a web page visit");
            CHECK(horeyeus::engagement_open_home(hook_cfg, ep).days_used == 1, "Opening home on the same day does not add a day");
            fs::remove(ep, ec);
            hook_cfg.tor_whole_browser = true;
            horeyeus::engagement_note_page(hook_cfg, "https://example.org/", ep);
            horeyeus::engagement_open_home(hook_cfg, ep);
            CHECK(!fs::exists(ep), "Whole-browser Tor mode writes no engagement stats");
            hook_cfg.tor_whole_browser = false;
            {
                horeyeus::EngagementStats nb;
                nb.last_day = 20261220;
                nb.current_streak = 3;
                nb.best_streak = 9;
                CHECK(!horeyeus::engagement_badge_new("streak3", nb, 20261220), "A badge already earned is not marked New again");
                nb.best_streak = 3;
                CHECK(horeyeus::engagement_badge_new("streak3", nb, 20261220), "A badge earned today is marked New");
            }
        }
        bc3.import_config_text("beta_preset=switchyard\n");
        CHECK(bc3.beta.preset == "switchyard", "Known preset ids load from config.ini");

        // ==================== MOVE FROM THE REPLACED RESKINS ====================
        // People on a 2.2.5 reskin get its replacement: layout, colours, installed list, installer file.
        {
            set_dev("0");
            for (const auto& r : beta::replaced_reskins()) {
                const beta::Preset* to = beta::find_preset(r.id);
                CHECK(to && !beta::find_preset(r.old_id) && beta::current_id(r.old_id) == r.id,
                      std::string("Old reskin id has a replacement: ") + r.old_id);
                horeyeus::UserConfig mc;
                mc.import_config_text(std::string("theme=custom\ncustom_theme_code=PTHEME1:Old|101010|202020|303030|404040|F0F0F0|A0A0A0|505050|606060|FFFFFF|000000|80FF80|8080FF|FF8080|0\n") +
                    "beta_preset=" + r.old_id + "\nbeta_reskins_installed=classic," + r.old_id + "\nbeta_tab_style=classic\nbeta_home=" + r.old_home +
                    "\nbeta_voted=" + r.old_id + "|" + r.old_id + ",classic\n");
                CHECK(mc.beta.preset == r.id && mc.beta.active() && mc.beta.is_installed(r.id) &&
                          mc.beta.get(beta::kHome) == to->value(beta::kHome) && mc.beta.get(beta::kTabStyle) == to->value(beta::kTabStyle),
                      std::string("Saved reskin moves to its replacement with the new layout: ") + r.old_id);
                CHECK(mc.custom_theme_label == "Old", "Colours the user picked stay when the reskin is replaced");
                CHECK(mc.beta.voted.empty(), "A vote for a removed reskin is not counted for its replacement");
                horeyeus::UserConfig tc;
                std::string enc = r.old_name;
                while (enc.find(' ') != std::string::npos) enc.replace(enc.find(' '), 1, "%20");
                tc.import_shared_theme("PTHEME1:" + enc + "|101010|202020|303030|404040|F0F0F0|A0A0A0|505050|606060|FFFFFF|000000|80FF80|8080FF|FF8080|0", true);
                CHECK(horeyeus::reskin::theme_is_reskin_theme(tc), std::string("Colours of an old reskin are still known as reskin colours: ") + r.old_name);
                tc.import_config_text(std::string("beta_preset=") + r.old_id + "\nbeta_reskins_installed=classic," + r.old_id + "\n");
                CHECK(tc.custom_theme_label == to->name && tc.theme == horeyeus::ThemeMode::CustomShared,
                      std::string("The old reskin's own colours become the new reskin's: ") + r.old_id);
                horeyeus::UserConfig again;
                again.import_config_text(tc.export_config_text());
                CHECK(again.beta.preset == r.id && again.beta.get(beta::kHome) == to->value(beta::kHome) && again.beta.replaced_theme.empty(),
                      "The moved reskin saves and loads as a normal one");
                beta::Layout seed;
                seed.consume_seed_text(std::string("installed=classic,") + r.old_id + "\nactive=" + r.old_id + "\nvote=0\n");
                CHECK(seed.preset == r.id && seed.is_installed(r.id), std::string("Installer file with an old id picks the replacement: ") + r.old_id);
            }
            horeyeus::UserConfig mix;
            mix.import_config_text("beta_preset=custom\nbeta_home=hud\nbeta_tab_style=pill\n");
            CHECK(mix.beta.stored(beta::kHome) == "board" && mix.beta.stored(beta::kTabStyle) == "pill",
                  "A hand-made mix keeps its options and gets today's start page");
            set_dev("1");
        }

        // ==================== RESKIN PAGES ====================
        // Every reskin draws the same start page blocks on the shared page design, in its own arrangement.
        for (const auto& p : beta::presets()) {
            horeyeus::UserConfig rc;
            rc.beta.set_installed({p.id});
            rc.beta.apply_preset(p.id);
            horeyeus::BookmarkManager rbm;
            horeyeus::HoreyeusExtension ext;
            ext.id = "demo"; ext.name = "Demo <b>"; ext.enabled = true;
            const std::vector<horeyeus::HoreyeusExtension> exts = {ext};
            const std::string page = horeyeus::build_home_page_html(rbm, rc, nullptr, horeyeus::AccountSession(), &exts);
            const bool original = std::string(p.id) == "classic";
            CHECK(page.find(original ? "<body>" : "<body class=\"hl layout-" + p.value(beta::kHome) + "\">") != std::string::npos &&
                      page.find("id=\"q\"") != std::string::npos && page.find("Workspace tools") != std::string::npos,
                  std::string("Start page uses the shared page design: ") + p.id);
            CHECK((page.find("data-ext-id=\"demo\"") != std::string::npos) == !original && page.find("Demo <b>") == std::string::npos,
                  std::string("Extensions card on the reskin start pages, names escaped: ") + p.id);
            const std::string done = horeyeus::finish_builtin_page(page, rc, false);
            CHECK((done.find("horeyeus-reskin-corners") != std::string::npos) == !original, std::string("Reskin corner sizes reach the page: ") + p.id);
            rc.corner_style = "square";
            CHECK(horeyeus::finish_builtin_page(page, rc, false).find("horeyeus-reskin-corners") == std::string::npos &&
                      horeyeus::reskin_control_radius(rc) == -1,
                  "Square corners win over the reskin's corners");
            rc.home_show_greeting = rc.home_show_sites = rc.home_show_tools = rc.home_show_driftline = false;
            const std::string bare = horeyeus::build_home_page_html(rbm, rc);
            CHECK(bare.find("id=\"greet\"") == std::string::npos && bare.find("Workspace tools") == std::string::npos &&
                      bare.find("<summary>Driftline") == std::string::npos && bare.find("id=\"q\"") != std::string::npos,
                  std::string("Start page blocks can be hidden, search stays: ") + p.id);
        }
        CHECK(horeyeus::corners::gtk_css("round", 1.0, 2, true).find(".tab-item") == std::string::npos &&
                  horeyeus::corners::gtk_css("square", 1.0, -1, true).find(".tab-item") != std::string::npos,
              "Round corners leave a tab look's own shape alone; square corners apply to it");
        CHECK(horeyeus::corners::gtk_css("square", 1.0).find("border-radius: 0px") != std::string::npos &&
                  horeyeus::corners::gtk_css("square", 1.0).find("menu menuitem") != std::string::npos,
              "Square corners zero the menu radius and the menu item selectors are styled");
        CHECK(horeyeus::corners::native_radius("round", 32, 4) == 4 && horeyeus::corners::native_radius("round", 32) == 16 &&
                  horeyeus::corners::native_radius("square", 32, 4) == 0,
              "Native controls follow the reskin's corners unless square or angled is chosen");
        CHECK(horeyeus::corners::page_css("angle-l").find(".searchpill,.home-cards") != std::string::npos,
              "Angled corners do not clip the search box and its suggestions");

        // ==================== MORE CUSTOMIZATION SETTINGS ====================
        // Layout mix for everyone, start page, text and motion, startup and tabs (config.hpp, port_common.hpp).
        {
            set_dev("0");
            horeyeus::UserConfig d;
            CHECK(!d.restore_tabs && d.new_tab_page == "home" && d.page_animations && d.page_text_size == 100 && d.page_font == "default" &&
                      d.home_show_greeting && d.home_show_sites && d.home_background.empty() && d.download_dir.empty() &&
                      d.new_tab_url() == "perow://home/",
                  "New settings keep today's behaviour by default");
            CHECK(!d.hardware_acceleration && !d.vim_mode_enabled && !d.strip_tracking_params && !d.auto_fullscreen_videos,
                  "Protected defaults stay off");
            horeyeus::keybinds::Keymap km;
            horeyeus::site_modes::Rules sr;
            const std::string root = (tmp_root / "horeyeus-settings-test").string();
            fs::remove_all(root, ec);
            fs::create_directories(root, ec);
            namespace port = horeyeus::port;
            horeyeus::UserConfig c;
            auto run = [&](const std::string& m) { return port::apply_setting(m, c, km, sr, root); };
            port::SettingResult r = run("cfg_beta:tab_position=left");
            CHECK(r.handled && r.layout_changed && c.beta.preset == "custom" && c.beta.active() && c.beta.get(beta::kTabPosition) == "left",
                  "Anyone can mix a layout; the window lays itself out again");
            CHECK(!run("cfg_beta:tab_position=diagonal").layout_changed && c.beta.get(beta::kTabPosition) == "left", "Bad layout values are refused");
            CHECK(run("cfg_home_show:sites:0").pages_changed && !c.home_show_sites && run("cfg_home_show:sites:1").handled && c.home_show_sites,
                  "Start page blocks switch on and off");
            run("cfg_home_bg:#123abc");
            CHECK(c.home_background == "#123ABC", "Start page colour saved as #RRGGBB");
            run("cfg_home_bg:red;}body{x");
            CHECK(c.home_background.empty(), "A colour that is not #RRGGBB is not stored");
            CHECK(!run("cfg_home_bg_image:data:image/svg+xml;base64,PHN2Zz4=").pages_changed && !c.home_background_image,
                  "SVG and other non-picture data are refused as background");
            CHECK(!horeyeus::UserConfig::valid_background_image("data:image/png;base64,AA\"),url(x)") &&
                      horeyeus::UserConfig::valid_background_image("data:image/png;base64,iVBORw0KGgo="),
                  "Background picture must be plain base64");
            {
                // The largest picture must fit both ways it travels: one page message (route_script drops longer ones) and,
                // on Windows, the whole start page in NavigateToString (2 MB of UTF-16, so 1,048,576 characters).
                const std::string head = "data:image/jpeg;base64,";
                const std::string biggest = head + std::string(horeyeus::UserConfig::kMaxBackgroundText - head.size(), 'A');
                CHECK(horeyeus::UserConfig::valid_background_image(biggest) && !horeyeus::UserConfig::valid_background_image(biggest + "A"),
                      "Background pictures are limited to kMaxBackgroundText characters");
                CHECK(horeyeus::page_actions::route_script("t").find("m.length>" + std::to_string(horeyeus::page_actions::kMaxMessageChars) + ")") !=
                              std::string::npos &&
                          std::string("cfg_home_bg_image:").size() + biggest.size() <= horeyeus::page_actions::kMaxMessageChars,
                      "The largest background picture fits one page message");
                run("cfg_home_bg_image:" + biggest);
                CHECK(c.home_background_image, "The largest background picture is saved");
                for (const auto& p : beta::presets()) {
                    horeyeus::UserConfig look = c;
                    look.beta.set_installed({p.id});
                    look.beta.apply_preset(p.id);
                    const std::string home = horeyeus::finish_builtin_page(
                        horeyeus::build_home_page_html(horeyeus::BookmarkManager(), look, nullptr, horeyeus::AccountSession{}), look, false);
                    CHECK(home.find(biggest) != std::string::npos && home.size() + 128 * 1024 <= 1024 * 1024,
                          std::string("The start page with the largest picture stays under the WebView2 limit: ") + p.id);
                }
                run("cfg_home_bg_image:");
                CHECK(!c.home_background_image, "The background picture can be removed");
            }
            // Start page artwork: a scene name from the list, drawn for the light or dark theme.
            run("cfg_home_art:orbit");
            CHECK(c.home_art == "orbit", "A start page scene is stored");
            run("cfg_home_art:../x");
            CHECK(c.home_art == "orbit", "A scene name outside the list is not stored");
            {
                horeyeus::UserConfig dark = c, light = c;
                dark.set_theme_by_name("obsidian");
                light.set_theme_by_name("light");
                const std::string dark_css = horeyeus::home_background_css(dark);
                const std::string light_css = horeyeus::home_background_css(light);
                CHECK(dark_css.find("data:image/svg+xml") != std::string::npos && light_css.find("data:image/svg+xml") != std::string::npos &&
                          dark_css != light_css,
                      "The start page scene is drawn for the current light or dark theme");
            }
            run("cfg_home_art:sunrise");
            run("cfg_home_bg_image:data:image/png;base64,iVBORw0KGgo=");
            CHECK(c.home_art.empty(), "Saving a start page picture clears the scene artwork");
            run("cfg_home_bg_image:");
            run("cfg_home_art:sunrise");
            run("cfg_home_art:");
            CHECK(c.home_art.empty(), "An empty start page artwork value clears the scene");
            for (const char* name : {"mascot/welcome", "mascot/listening", "badge/sun", "badge/star", "drift/chat", "drift/welcome", "deco/sparkle",
                                     "empty/messages", "error/disconnected", "privacy/identity", "welcome/protect"})
                CHECK(!horeyeus::art::img(name, false, 64, 64).empty(), std::string("Artwork resolves: ") + name);
            CHECK(!horeyeus::art::icon("archive").empty() && !horeyeus::art::icon("storage").empty(), "Inline icons resolve");
            run("cfg_page_font:serif"); run("cfg_text_size:125"); run("cfg_motion:0");
            const std::string css = horeyeus::page_text_css(c);
            CHECK(css.find("Georgia") != std::string::npos && css.find("zoom:125%") != std::string::npos && css.find("animation:none") != std::string::npos,
                  "Font, text size and motion reach the built-in pages");
            run("cfg_text_size:999");
            CHECK(c.page_text_size == 150 && horeyeus::page_text_css(horeyeus::UserConfig()).empty(), "Text size is clamped; defaults add no style");
            run("cfg_newtab:blank");
            CHECK(c.new_tab_url() == "about:blank", "New tabs can open a blank page");
            for (const std::string& bad : {"http://example.com/?q=%s", "https://example.com/search", "https://%s.example.com/",
                                           "https://example.com/?q=%s&r=%s", "https://example.com/?q=%s\"><script>", "javascript:%s"})
                CHECK(!horeyeus::UserConfig::valid_custom_search_url(bad), "Unsafe custom search refused: " + bad);
            r = run("cfg_search_custom:https://search.example.org/find?q=%s");
            CHECK(c.search_engine == "custom" && c.search_url_for("a%20b") == "https://search.example.org/find?q=a%20b",
                  "Custom search address is used for searches");
            CHECK(!run("cfg_download_dir:/no/such/folder/xyz").toast.empty() && c.download_dir.empty(), "Missing download folder is refused");
            run("cfg_download_dir:" + root);
            CHECK(c.download_dir == root && c.download_folder("/fallback") == fs::path(root), "Download folder is used while it exists");
            horeyeus::UserConfig rt;
            rt.import_config_text(c.export_config_text());
            CHECK(rt.page_font == "serif" && rt.page_text_size == 150 && !rt.page_animations && rt.new_tab_page == "blank" &&
                      rt.custom_search_url == c.custom_search_url && rt.download_dir == root && rt.home_background.empty() &&
                      rt.beta.preset == "custom" && rt.beta.get(beta::kTabPosition) == "left",
                  "New settings survive export and import");
            // Logo on the built-in pages: four choices, classic by default, unknown ids refused and never stored.
            CHECK(d.brand_logo == "classic" && horeyeus::UserConfig::brand_logos().size() == 4, "The logo defaults to the classic mark");
            r = run("cfg_brand_logo:pirate");
            CHECK(r.handled && r.pages_changed && c.brand_logo == "pirate", "Choosing a logo stores it and redraws the built-in pages");
            for (const char* bad : {"cfg_brand_logo:", "cfg_brand_logo:Pirate", "cfg_brand_logo:../x", "cfg_brand_logo:eye\"><script>", "cfg_brand_logo:none"}) {
                CHECK(!run(bad).pages_changed && c.brand_logo == "pirate", std::string("A logo that is not on the list is refused: ") + bad);
            }
            run("cfg_brand_logo:pirate_deluxe");
            CHECK(c.brand_logo == "pirate_deluxe", "The detailed pirate logo can be chosen");
            {
                const std::string ini = (fs::path(root) / "brand-logo-config.ini").string();
                c.save(ini);
                horeyeus::UserConfig back_cfg;
                back_cfg.load(ini);
                CHECK(back_cfg.brand_logo == "pirate_deluxe", "The logo survives save and load");
                horeyeus::UserConfig imp;
                imp.import_config_text(c.export_config_text());
                CHECK(imp.brand_logo == "pirate_deluxe", "The logo survives export and import");
                imp.import_config_text("brand_logo=skull\n");
                CHECK(imp.brand_logo == "classic", "An unknown logo in a config file falls back to classic");
                imp.import_config_text("brand_logo=eye\n");
                CHECK(imp.brand_logo == "eye", "A known logo in a config file is read");
                fs::remove(ini, ec);
            }
            {
                const std::string classic = horeyeus::build_horeyeus_mark_svg(64);
                const std::string eye = horeyeus::build_horeyeus_mark_svg(64, "eye");
                const std::string pirate = horeyeus::build_horeyeus_mark_svg(64, "pirate");
                const std::string deluxe = horeyeus::build_horeyeus_mark_svg(64, "pirate_deluxe");
                CHECK(classic == horeyeus::build_horeyeus_mark_svg(64, "classic") && classic == horeyeus::build_horeyeus_mark_svg(64, "nonsense") &&
                          classic.find("id=\"hym-bg\"") != std::string::npos && classic.find("id=\"hym-acc\"") != std::string::npos &&
                          classic.find("<image") == std::string::npos,
                      "Classic (and any unknown id) is the purple square with the yellow eye");
                CHECK(eye.find("fill=\"#ffffff\"") != std::string::npos && eye.find("<image") != std::string::npos &&
                          eye.find("clip-path=\"url(#hym-eye-clip)\"") != std::string::npos && eye.find("hym-bg") == std::string::npos,
                      "The eye logo is the picture on a white rounded square");
                for (const std::string* m : {&pirate, &deluxe})
                    CHECK(m->find("<image") != std::string::npos && m->find("data:image/png;base64,iVBOR") != std::string::npos &&
                              m->find("<rect") == std::string::npos && m->find("hym-bg") == std::string::npos,
                          "The pirate logos are a plain transparent picture without a backing square");
                CHECK(pirate != deluxe && pirate != eye && eye != classic, "Each logo draws something different");
                for (const std::string* m : {&classic, &eye, &pirate, &deluxe})
                    CHECK(m->find("aria-label=\"PEROW eye mark\"") != std::string::npos && m->find("width=\"64\" height=\"64\"") != std::string::npos &&
                              m->find("viewBox=\"0 0 128 128\"") != std::string::npos && m->find("class=\"hyu-mark\"") != std::string::npos,
                          "Every logo keeps the label, size and class that pages and tests rely on");
                run("cfg_brand_logo:eye");
                const std::string st = horeyeus::build_settings_page_html(c, horeyeus::ExtensionsManager(), "appearance");
                for (const char* want : {"id=\"logo\"", "post('cfg_brand_logo:classic')", "post('cfg_brand_logo:eye')", "post('cfg_brand_logo:pirate')",
                                         "post('cfg_brand_logo:pirate_deluxe')", ">Classic</span>", ">Eye and key</span>", ">Pirate</span>", ">Pirate, detailed</span>",
                                         "data-keywords=\"logo icon brand mark\""})
                    CHECK(st.find(want) != std::string::npos, std::string("Settings has a logo tile: ") + want);
                CHECK(st.find("logo-pick on\" onclick=\"post('cfg_brand_logo:eye')") != std::string::npos &&
                          st.find("logo-pick\" onclick=\"post('cfg_brand_logo:classic')") != std::string::npos &&
                          st.find("logo-pick on\" onclick=\"post('cfg_brand_logo:pirate')") == std::string::npos,
                      "Only the chosen logo's tile is marked");
                CHECK(st.find("<div class=\"side-head\">" + horeyeus::build_horeyeus_mark_svg(32, "eye")) != std::string::npos,
                      "The Settings header shows the chosen logo");
                const std::string home = horeyeus::build_home_page_html(horeyeus::BookmarkManager(), c);
                CHECK(home.find(horeyeus::build_horeyeus_mark_svg(32, "eye")) != std::string::npos &&
                          home.find("aria-label=\"PEROW home\">" + horeyeus::build_horeyeus_mark_svg(32, "eye")) != std::string::npos,
                      "The start page header shows the chosen logo");
            }
            // Reopen last tabs: off by default, never Tor-wide, only safe addresses.
            port::save_open_tabs(c, {"https://example.org/"}, root);
            CHECK(!fs::exists(port::open_tabs_path(root)) && port::load_open_tabs(c, root).empty(), "Nothing is kept while the setting is off");
            run("cfg_restore_tabs:1");
            port::save_open_tabs(c, {"https://example.org/a", "javascript:alert(1)", "file:///etc/passwd", "perow://act/?t=x", "perow://notes/"}, root);
            const auto back = port::load_open_tabs(c, root);
            CHECK(back.size() == 2 && back[0] == "https://example.org/a" && back[1] == "perow://notes/", "Only websites and built-in pages reopen");
            // Pinned tabs: written as "pin <address>", loaded first; a file without any pin line (older builds) loads unchanged.
            const std::vector<port::SavedTab> to_save = {{"https://a.example/", false}, {"https://b.example/", true},
                                                         {"https://c.example/", false}, {"https://d.example/", true}};
            port::save_open_session(c, to_save, root);
            const auto sess = port::load_open_session(c, root);
            CHECK(sess.size() == 4 && sess[0].url == "https://b.example/" && sess[0].pinned && sess[1].url == "https://d.example/" &&
                      sess[1].pinned && sess[2].url == "https://a.example/" && !sess[2].pinned && !sess[3].pinned,
                  "Pinned tabs are saved with a flag and come back first");
            CHECK(port::load_open_tabs(c, root).size() == 4, "The plain address list still lists every tab");
            {
                std::ofstream old_file(port::open_tabs_path(root), std::ios::binary | std::ios::trunc);
                old_file << "https://old.example/1\nhttps://old.example/2\n";
            }
            const auto legacy = port::load_open_session(c, root);
            CHECK(legacy.size() == 2 && !legacy[0].pinned && !legacy[1].pinned && legacy[1].url == "https://old.example/2",
                  "A session file from before pinned tabs loads with no pinned tab");
            c.tor_whole_browser = true;
            CHECK(port::load_open_tabs(c, root).empty(), "Nothing reopens while Tor covers the whole browser");
            CHECK(port::opens_page({"https://a.example/", "perow://ai/"}, "perow://ai") &&
                      !port::opens_page({"https://a.example/ai"}, "perow://ai"),
                  "A restored AI tab is found, so start-up does not open a second one");
            c.tor_whole_browser = false;
            run("cfg_restore_tabs:0");
            CHECK(!fs::exists(port::open_tabs_path(root)), "Switching it off forgets the saved tabs");
            const std::string settings = horeyeus::build_settings_page_html(c, horeyeus::ExtensionsManager(), "appearance");
            for (const char* want : {"id=\"layout\"", "id=\"start-page\"", "id=\"text-motion\"", "data-post=\"cfg_newtab\"",
                                     "cfg_restore_tabs", "cfg_search_custom:", "cfg_download_dir:", "cfg_home_bg_image:", "function choose(", "function shrinkPicture("})
                CHECK(settings.find(want) != std::string::npos, std::string("Settings page has the control: ") + want);
            fs::remove_all(root, ec);
            set_dev("1");
        }

        // ==================== PAGES FOR MISSING FEATURES ====================
        {
            horeyeus::UserConfig uc;
            uc.bridge_token = "tok123";
            const std::string un = horeyeus::build_unavailable_page_html(uc, "Pass<words>", "Why & how");
            CHECK(un.find("Not available on this system yet") != std::string::npos && un.find("Pass<words>") == std::string::npos &&
                      un.find("Why &amp; how") != std::string::npos && un.find("--accent") != std::string::npos,
                  "Missing features get a page on the shared design, text escaped");
            const std::string le = horeyeus::build_load_error_page_html(uc, "https://a.example/?<x>", "Error resolving host");
            CHECK(le.find("could not be found") != std::string::npos && le.find("&lt;x&gt;") != std::string::npos &&
                      le.find("<x>") == std::string::npos,
                  "Load error page picks the not-found artwork and escapes the URL");
            const std::string le_js = horeyeus::build_load_error_page_html(uc, "javascript:alert(1)", "Error resolving host");
            CHECK(le_js.find("Try again") == std::string::npos, "Load error page has no retry link for javascript: URLs");
            const std::string le_missing = horeyeus::build_load_error_page_html(uc, "https://a.example/missing", "no such perow page");
            CHECK(le_missing.find("There is no such page") != std::string::npos && le_missing.find("Try again") == std::string::npos,
                  "Missing PEROW page shows its heading and no retry link");
            const std::string le_refused = horeyeus::build_load_error_page_html(uc, "https://a.example/", "Connection refused");
            CHECK(le_refused.find("The site refused the connection") != std::string::npos,
                  "Connection refused reason gives the refused-connection heading");
            const std::string tb = horeyeus::build_tor_blocked_page_html(uc);
            CHECK(tb.find("post('tor_retry')") != std::string::npos && tb.find("post('tor_direct')") != std::string::npos &&
                      tb.find("@internal:tok123:") != std::string::npos && tb.find("--accent") != std::string::npos,
                  "Tor-blocked page uses the shared design and keeps both buttons");
        }

        // ==================== WINDOW LAYOUT RULES ====================
        // Toolbar order, tab look and strip geometry every port follows (chrome_layout.hpp).
        {
            namespace ch = horeyeus::chrome;
            auto names = [](const ch::ToolbarPlan& p) { std::string o; for (const auto& s : p.order) o += std::to_string(static_cast<int>(s.item)) + ","; return o; };
            const ch::ToolbarPlan classic = ch::toolbar_plan("classic", "top", "end");
            CHECK(classic.order.front().item == ch::Item::Back && classic.order.back().item == ch::Item::Menu &&
                      !classic.has(ch::Item::NewTab) && !classic.has(ch::Item::InlineTabs) && classic.hidden.empty(),
                  "Classic toolbar: navigation left, menu last, nothing hidden");
            const ch::ToolbarPlan cen = ch::toolbar_plan("centered", "inline", "toolbar");
            CHECK(cen.centered && cen.inline_tabs && cen.has(ch::Item::SpacerLeft) && cen.has(ch::Item::SpacerRight) &&
                      cen.has(ch::Item::NewTab) && cen.has(ch::Item::InlineTabs),
                  "Centered toolbar holds spacers, inline tabs and the toolbar + button");
            for (const auto& s : cen.order) if (s.item == ch::Item::Address) CHECK(!s.expand, "Centered address keeps its width");
            const ch::ToolbarPlan split = ch::toolbar_plan("split", "top", "end");
            CHECK(split.order.front().item == ch::Item::Settings && split.order.back().item == ch::Item::Home,
                  "Split toolbar: actions left, navigation right");
            const ch::ToolbarPlan minimal = ch::toolbar_plan("minimal", "top", "end");
            CHECK(minimal.is_hidden(ch::Item::Forward) && minimal.is_hidden(ch::Item::Settings) && !minimal.is_hidden(ch::Item::Menu) &&
                      minimal.has(ch::Item::Reload),
                  "Minimal toolbar hides secondary buttons but keeps the menu");
            CHECK(ch::toolbar_plan("cockpit", "top", "end").order.front().item == ch::Item::Privacy, "Cockpit toolbar starts with status");
            CHECK(classic.has(ch::Item::Ai) && minimal.is_hidden(ch::Item::Ai), "AI button sits in the toolbar except in minimal");
            CHECK(names(ch::toolbar_plan("nonsense", "top", "end")) == names(classic), "Unknown toolbar values fall back to classic");
            CHECK(ch::tab_look("pill").mark == ch::Mark::Fill && ch::tab_look("pill").radius == -1 &&
                      ch::tab_look("bracket").mono_caps && ch::tab_look("indicator").mark == ch::Mark::SideBar &&
                      ch::tab_look("classic").mark == ch::Mark::ShortLine && ch::tab_look("folder").mark == ch::Mark::Folder &&
                      ch::tab_look("underline").mark == ch::Mark::Underline,
                  "Every tab style has a native look");
            const ch::Metrics m = ch::metrics("regular", ch::Place::Top);
            CHECK(ch::metrics("compact", ch::Place::Top).toolbar_h < m.toolbar_h && ch::metrics("comfortable", ch::Place::Top).toolbar_h > m.toolbar_h,
                  "Density changes toolbar height");
            const ch::StripGeom h = ch::strip_geom(3, 1000, 44, false, ch::PlusAt::End, m, 44);
            CHECK(h.tabs.size() == 3 && h.tabs[1].x > h.tabs[0].x && h.plus.x > h.tabs[2].x && h.tabs[0].w == m.tab_max &&
                      h.closes[0].x + h.closes[0].w == h.tabs[0].x + h.tabs[0].w,
                  "Horizontal strip: tabs in a row, + after them");
            const ch::StripGeom st = ch::strip_geom(3, 1000, 44, false, ch::PlusAt::Start, m, 44);
            CHECK(st.plus.x < st.tabs[0].x && ch::strip_geom(3, 1000, 44, false, ch::PlusAt::Toolbar, m, 44).plus.empty(),
                  "+ before the tabs, or none in the strip when it lives in the toolbar");
            const ch::StripGeom v = ch::strip_geom(3, 220, 800, true, ch::PlusAt::End, m, 44);
            CHECK(v.vertical && v.tabs[1].y > v.tabs[0].y && v.tabs[0].x == v.tabs[1].x && v.plus.y > v.tabs[2].y &&
                      ch::along(v.tabs[1], true) == v.tabs[1].y && ch::length(v.tabs[1], true) == m.strip_h,
                  "Side strip: tabs stacked, drag runs along y");
            const ch::StripGeom many = ch::strip_geom(40, 800, 44, false, ch::PlusAt::End, m, 44);
            CHECK(many.tabs[0].w == m.tab_min, "Many tabs shrink to the minimum width");
            const ch::TabFit few = ch::tab_fit(3, 1000, 2, 36, 220, 96), mid = ch::tab_fit(8, 1000, 2, 36, 220, 96);
            CHECK(few.tab == 220 && few.active == 220, "A few tabs keep the full width");
            CHECK(mid.tab == (1000 - 14) / 8 && mid.active == mid.tab, "More tabs share the strip evenly");
            CHECK(ch::tab_fit(8, 700, 2, 36, 220, 96).tab < mid.tab, "A narrower window makes the tabs smaller");
            const ch::TabFit tight = ch::tab_fit(15, 1000, 2, 36, 220, 96);
            CHECK(tight.active == 96 && tight.tab < 96 && tight.active + 14 * (tight.tab + 2) <= 1000,
                  "The active tab stays usable and all tabs still fit");
            const ch::TabFit full = ch::tab_fit(60, 1000, 2, 36, 220, 96);
            CHECK(full.tab == 36 && full.active == 96, "Tabs stop at the smallest size");
            CHECK(ch::tab_fit(0, 1000, 2, 36, 220, 96).tab == 220 && ch::tab_fit(1, 10, 2, 36, 220, 96).active == 96,
                  "No tabs and a tiny strip are safe");
            // Pinned tabs: group order, drop slots, width share, close rules.
            const std::vector<bool> pf{true, true, false, false, false};  // two pinned, three others
            CHECK(ch::pinned_count(pf) == 2 && ch::pin_slot(pf, 3) == 2 && ch::pin_slot(pf, 1) == 1 && ch::pin_slot(pf, 0) == 1,
                  "Pinning goes to the end of the pinned group, unpinning to the start of the others");
            const auto g_pinned = ch::group_range(pf, 0), g_other = ch::group_range(pf, 3);
            CHECK(g_pinned.first == 0 && g_pinned.second == 1 && g_other.first == 2 && g_other.second == 4,
                  "Each tab may move only inside its own group");
            CHECK(ch::clamp_drop_slot(pf, 4, 0) == 2 && ch::clamp_drop_slot(pf, 2, 1) == 2 && ch::clamp_drop_slot(pf, 3, 99) == 4,
                  "An unpinned tab dropped among the pinned ones lands right behind them");
            const std::vector<bool> none2, unpinned2{false, false};
            CHECK(ch::clamp_drop_slot(pf, 0, 4) == 1 && ch::clamp_drop_slot(pf, 1, 0) == 0 && ch::clamp_drop_slot(none2, 0, 7) == 7 &&
                      ch::clamp_drop_slot(unpinned2, 1, 0) == 0,
                  "A pinned tab cannot leave the pinned group; with no pinned tabs nothing changes");
            CHECK(ch::new_tab_slot(pf, 0) == 2 && ch::new_tab_slot(pf, 5) == 5 && ch::new_tab_slot(none2, 0) == 0,
                  "New tabs open after the pinned group");
            const ch::TabFit plain = ch::tab_fit(6, 1000 - 2 * (40 + 2), 2, 36, 220, 96);  // the two pinned tabs and their gaps come off first
            const ch::TabFit shared = ch::tab_fit_pinned(8, 2, 1000, 2, 40, 36, 220, 96);
            CHECK(shared.tab == plain.tab && shared.active == plain.active,
                  "Two pinned tabs are taken out of the share: the other six get what is left");
            CHECK(ch::tab_fit_pinned(3, 3, 1000, 2, 40, 36, 220, 96).tab == 220 && ch::tab_fit_pinned(4, 9, 1000, 2, 40, 36, 220, 96).tab == 220 &&
                      ch::tab_fit_pinned(5, 0, 700, 2, 40, 36, 220, 96).tab == ch::tab_fit(5, 700, 2, 36, 220, 96).tab,
                  "All-pinned and no-pinned strips are safe");
            const std::vector<bool> all_pinned{true, true}, none;
            CHECK(ch::next_unpinned(pf, 0) == 2 && ch::next_unpinned(pf, 4) == 2 && ch::next_unpinned(pf, 2) == 3 &&
                      !ch::next_unpinned(all_pinned, 0) && !ch::next_unpinned(none, 0),
                  "Ctrl+W on a pinned tab goes to the next unpinned one, or nowhere");
            const std::vector<bool> mixed{false, true, false, true, false};
            const std::vector<std::size_t> o04{0, 4}, r24{2, 4}, o024{0, 2, 4};
            CHECK(ch::close_others_slots(mixed, 2) == o04 && ch::close_right_slots(mixed, 0) == r24 &&
                      ch::close_right_slots(mixed, 4).empty() && ch::close_others_slots(mixed, 1) == o024,
                  "Close other tabs / to the right never include pinned tabs");
            CHECK(ch::tab_min_width("tiny", m) < ch::tab_min_width("small", m) &&
                      ch::tab_min_width("small", m) < ch::tab_min_width("readable", m) && ch::tab_min_width("readable", m) == m.tab_min,
                  "Smallest tab size: three steps");
            CHECK(v.tabs[0].contains(v.tabs[0].x + 1, v.tabs[0].y + 1) && !v.tabs[0].contains(v.tabs[1].x + 1, v.tabs[1].y + 1),
                  "Hit test of a tab box");
        }

        // ==================== PAGE ACTIONS ====================
        // Page actions routed around the bridge (page_actions.hpp): token required, batched, back stays internal.
        {
            namespace pa = horeyeus::page_actions;
            const std::string tok = "abc123";
            auto a = pa::parse_act("perow://act/?t=abc123&m=reskins_install%3Aclassic%2Clagoon&m=reskin_switch%3Alagoon&n=x1&back=perow%3A%2F%2Freskins%2F", tok);
            CHECK(a.ok && a.messages.size() == 2 && a.messages[0] == "reskins_install:classic,lagoon" &&
                      a.messages[1] == "reskin_switch:lagoon" && a.back == "perow://reskins/" && a.nonce == "x1",
                  "parse_act decodes batched messages, nonce and back page");
            CHECK(!pa::parse_act("perow://act/?t=wrong&m=priv_js_toggle", tok).ok, "Wrong token must be rejected");
            CHECK(!pa::parse_act("perow://act/?m=priv_js_toggle", tok).ok, "Missing token must be rejected");
            CHECK(!pa::parse_act("perow://act/?t=abc123&m=x", "").ok, "Empty bridge token never authorizes");
            CHECK(pa::parse_act("perow://act/?t=abc123&m=x&back=https%3A%2F%2Fevil.example%2F", tok).back == "perow://home/",
                  "back must stay on a perow:// page");
            CHECK(pa::return_page("perow://settings/?tab=themes').alert(1)//").find("').alert") == std::string::npos,
                  "return_page strips quote characters from back");
            CHECK(pa::route_script("tok<>\"1").find("<>") == std::string::npos, "route_script keeps only token characters");
            // Settings do not reload on every change: cfg_* keep the real bridge there, and any act round trip keeps the place.
            {
                const std::string plain = pa::route_script("tok");
                const std::string settings = pa::route_script("tok", pa::settings_direct_messages());
                CHECK(plain.find("'cfg_'") == std::string::npos, "Other built-in pages still route cfg_* through the act route");
                CHECK(settings.find("'cfg_'") != std::string::npos && settings.find("'websug:'") != std::string::npos,
                      "The settings page keeps the real bridge for cfg_* next to the live-page messages");
                CHECK(pa::route_script("tok", {"x'];alert(1);//"}).find("alert(1)") == std::string::npos,
                      "Extra direct prefixes cannot break out of the script");
                CHECK(settings.find("__hyKeep") != std::string::npos && settings.find("hy_pos") != std::string::npos &&
                          settings.find("window.scrollTo(0,o.y)") != std::string::npos && settings.find("hy-noenter") != std::string::npos,
                      "The act route remembers the scroll position and comes back without the entrance animation");
                CHECK(settings.find("keep();location.replace(u)") != std::string::npos,
                      "The place is remembered right before the act navigation");
                CHECK(settings.find("m.length>" + std::to_string(pa::kMaxMessageChars) + ")return") != std::string::npos,
                      "The message length cap stays on the routed post");
                namespace pm2 = horeyeus::page_actions;
                CHECK(!pm2::parse_act("perow://act/?t=abc123&m=cfg_x%3A1&back=perow%3A%2F%2Fact%2F", "abc123").back.empty() &&
                          pm2::parse_act("perow://act/?t=abc123&m=cfg_x%3A1&back=perow%3A%2F%2Fact%2F", "abc123").back == "perow://home/",
                      "back can never be the act page itself");
                horeyeus::UserConfig sc;
                const std::string page = horeyeus::build_settings_page_html(sc, horeyeus::ExtensionsManager(), "privacy");
                CHECK(page.find("function post(m){keepPlace();") != std::string::npos && page.find("window.__hyKeep=keepPlace") != std::string::npos &&
                          page.find("y:Math.round(window.pageYOffset||0)") != std::string::npos,
                      "Settings remembers its section and scroll position on every post");
                CHECK(page.find("window.scrollTo(0,y)") != std::string::npos,
                      "Settings scrolls back to the remembered position after a reload");
            }
            horeyeus::UserConfig rc;
            CHECK(rc.theme_follows_reskin, "Reskins bring their colours by default");
            rc.import_config_text("theme_follows_reskin=0\n");
            CHECK(!rc.theme_follows_reskin, "theme_follows_reskin=0 loads from config");
            CHECK(!horeyeus::beta::preset_theme_code("lagoon").empty() && horeyeus::beta::preset_theme_code("classic").empty(),
                  "preset_theme_code returns reskin colours, none for Original");
            CHECK(horeyeus::corners::gtk_css("round", 1.0).find("#url-entry") != std::string::npos &&
                      horeyeus::corners::gtk_css("round", 1.0).find("999px") != std::string::npos &&
                      horeyeus::corners::gtk_css("square", 1.0).find("#menu-btn") != std::string::npos,
                  "Toolbar controls become pills when round and rectangles when square");
        }

        // ==================== PAGE MESSAGES ====================
    {
        // Every button must post a name that is on the shared list, and every port must handle its names.
        namespace pmsg = horeyeus::page_messages;
        const fs::path dir = test_tmp_path("horeyeus_test_page_messages");
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        horeyeus::UserConfig cfg;
        horeyeus::BookmarkManager bm;
        bm.init((dir / "bookmarks.txt").string());
        bm.add_or_update_page("https://example.com/", "Example");
        horeyeus::ExtensionsManager em;
        em.init((dir / "extensions").string());
        horeyeus::HoreyeusExtension ext;
        ext.id = "one"; ext.name = "One"; ext.enabled = true; ext.dock_icon = "star"; ext.dock_actions = {{"go", "Go"}};
        em.install_or_update(ext);
        horeyeus::PrivacyManager pm;
        pm.init_directories((dir / "privacy").string());
        pm.save_site_data("saved.example", "{}");
        horeyeus::AccountSession in;
        in.username = "user"; in.token = "tok";
        const horeyeus::AccountSession anon;
        const std::vector<horeyeus::DownloadItemInfo> dls = {{1, "a.zip", "https://example.org/a.zip", "a.zip", "downloading", 0.5, 10}};
        const std::vector<horeyeus::VaultEntry> vault = {horeyeus::VaultEntry{}};
        const std::vector<horeyeus::passkeys::PasskeyEntry> keys = {horeyeus::passkeys::PasskeyEntry{}};
        std::vector<std::string> pages = {
            horeyeus::build_home_page_html(bm, cfg, &pm, in, &em.all()), horeyeus::build_bookmarks_page_html(bm, cfg),
            horeyeus::build_downloads_page_html(dls, cfg), horeyeus::build_history_page_html({"https://example.com/"}, cfg),
            horeyeus::build_account_page_html(in, cfg), horeyeus::build_account_page_html(anon, cfg),
            horeyeus::build_settings_page_html(cfg, em, "general", &pm, in, true), horeyeus::build_settings_page_html(cfg, em),
            horeyeus::build_reskins_page_html(cfg, false), horeyeus::build_reskins_page_html(cfg, true),
            horeyeus::build_notes_page_html(cfg), horeyeus::build_tor_blocked_page_html(cfg),
            horeyeus::build_passkeys_page_html(keys, cfg, ""),
            horeyeus::build_passwords_page_html(false, false, {}, cfg, ""), horeyeus::build_passwords_page_html(true, false, {}, cfg, ""),
            horeyeus::build_passwords_page_html(true, true, vault, cfg, ""),
            horeyeus::build_import_page_html({}, cfg, true, true),
            horeyeus::build_market_page_html(cfg), horeyeus::build_forum_page_html(cfg, in), horeyeus::build_ai_page_html(cfg)};
        size_t seen = 0;
        for (const auto& pg : pages)
            for (const auto& name : pmsg::posted_by(pg)) {
                ++seen;
                CHECK(pmsg::find(name) || horeyeus::ai::AiBridge::wants(name, "perow://ai/"),
                      "A built-in page posts '" + name + "', which no port handles");
            }
        CHECK(seen > 60, "The page message scan finds the buttons (" + std::to_string(seen) + ")");

        // ---- Second net: the pages above are only the ones this test happens to render. Render every other built-in page
        // builder as well (tools pages, reading list, onboarding, sessions, cookies, ...), then scan the SOURCE of every file
        // that holds page or content-script JavaScript, so a page nobody renders still cannot post an unlisted name.
        horeyeus::ReadingList reading_rl;
        reading_rl.init((dir / "reading").string());
        reading_rl.add("https://example.com/a", "A", 1000);
        horeyeus::PageInfoData pinfo;
        std::vector<std::string> more_pages = {
            horeyeus::build_reading_page_html(reading_rl, cfg, 1000),
            horeyeus::build_onboarding_page_html(cfg), horeyeus::build_onboarding_page_html(cfg, nullptr),
            horeyeus::build_unavailable_page_html(cfg, "Feature", "Why"),
            horeyeus::build_load_error_page_html(cfg, "https://a.example/", "Error"),
            horeyeus::build_http_fallback_page_html(cfg, "https://a.example/", "http://a.example/"),
            horeyeus::build_history_page_dated_html({}, cfg, 1000, 0),
            horeyeus::build_ai_page_html(cfg, true), horeyeus::build_notes_page_html(cfg),
            horeyeus::source_view_html("https://a.example/", "<p>x</p>"), horeyeus::recently_closed_html("[]", 1000),
            horeyeus::recently_closed_html("[{\"index\":1,\"url\":\"https://c.example/\",\"title\":\"C\",\"closed_at\":990}]", 1000),
            horeyeus::page_info_html(pinfo, &cfg), horeyeus::site_settings_html("{}", &cfg),
            horeyeus::site_settings_html("{\"a.example\":{\"reader\":\"1\"}}", &cfg), horeyeus::clear_data_html(&cfg),
            horeyeus::shortcuts_help_html("[]", &cfg), horeyeus::sessions_html({}, &cfg), horeyeus::sessions_html({"work"}, &cfg),
            horeyeus::cookies_html("[]", &cfg), horeyeus::privacy_report_html("{}", &cfg)};
        size_t seen_more = 0;
        std::set<std::string> unlisted;  // everything missing is reported together, not one name per run
        for (const auto& pg : more_pages)
            for (const auto& name : pmsg::posted_by(pg)) {
                ++seen_more;
                if (!horeyeus_test_known_gap(name) && !pmsg::find(name) && !horeyeus::ai::AiBridge::wants(name, "perow://ai/"))
                    unlisted.insert("rendered page posts '" + name + "'");
            }
        CHECK(seen_more > 25, "The extra page scan finds the buttons (" + std::to_string(seen_more) + ")");

        // Source scan. Wider than posted_by(): post("x"), post(`x`), post( 'x' ), window.post / bridge.post, postNative, a name
        // glued to the prefix (BRIDGE_PREFIX+'x:'+...), data-post / data-msg, and the concatenation 'x:'+JSON.stringify(...) /
        // 'x:'+encodeURIComponent(...) even when it is first stored in a variable. C++ source writes the quotes either plain
        // or escaped (\"), so both are accepted.
        const fs::path srcdir = fs::path(__FILE__).parent_path().parent_path() / "src";
        const char* const page_sources[] = {"builtin_pages.hpp", "builtin_extra_pages.hpp", "tools_pages.hpp", "notes_page.hpp",
                                            "content_scripts.hpp", "community_pages.hpp", "js_payloads.hpp", "page_actions.hpp",
                                            "ai_panel.hpp", "page_art.hpp", "page_finish.hpp", "home_layouts.hpp", "reskin_runtime.hpp"};
        size_t src_seen = 0, src_files = 0;
        for (const char* file : page_sources) {
            std::ifstream sf(srcdir / file);
            if (!sf) continue;  // built outside the checkout
            ++src_files;
            std::stringstream sbuf;
            sbuf << sf.rdbuf();
            const std::string code = sbuf.str();
            auto is_name_char = [](char c) { return (c >= 'a' && c <= 'z') || c == '_' || c == '-'; };
            auto take_name = [&](size_t p, bool must_follow_quote) -> std::string {
                while (p < code.size() && (code[p] == ' ' || code[p] == '\\')) ++p;
                if (p >= code.size()) return "";
                if (must_follow_quote) {
                    if (code[p] != '\'' && code[p] != '"' && code[p] != '`') return "";
                    ++p;
                }
                std::string n;
                while (p < code.size() && is_name_char(code[p])) n.push_back(code[p++]);
                if (n.size() > 1 && p < code.size() && code[p] == ':') n.push_back(':');
                return n.size() > 1 ? n : std::string();
            };
            std::vector<std::pair<std::string, std::string>> found;  // name, how it was found
            auto scan_after = [&](const std::string& mark, bool must_follow_quote) {
                for (size_t at = code.find(mark); at != std::string::npos; at = code.find(mark, at + 1)) {
                    const std::string n = take_name(at + mark.size(), must_follow_quote);
                    if (!n.empty()) found.emplace_back(n, mark);
                }
            };
            scan_after("post(", true);          // post('x'), post("x"), window.post(...), horeyeusBridge.post(...), postNative(...)
            scan_after("postNative(", true);
            scan_after("BRIDGE_PREFIX+", true);  // postMessage(BRIDGE_PREFIX+'x:'+...)
            scan_after("data-post=", true);
            scan_after("data-msg=", true);
            // 'x:'+JSON.stringify( ... ) / 'x:'+encodeURIComponent( ... ) anywhere in the source.
            for (const char* tail : {"'+JSON.stringify(", "'+encodeURIComponent(", "\"+JSON.stringify(", "\"+encodeURIComponent("}) {
                const std::string t = tail;
                for (size_t at = code.find(t); at != std::string::npos; at = code.find(t, at + 1)) {
                    size_t b = at;
                    while (b > 0 && (is_name_char(code[b - 1]) || code[b - 1] == ':')) --b;
                    std::string n = code.substr(b, at - b);
                    if (n.size() > 1 && n.find(':') == n.size() - 1 && b > 0 && (code[b - 1] == '\'' || code[b - 1] == '"')) found.emplace_back(n, "concat");
                }
            }
            for (const auto& [name, how] : found) {
                ++src_seen;
                if (!horeyeus_test_known_gap(name) && !pmsg::find(name) && !horeyeus::ai::AiBridge::wants(name, "perow://ai/"))
                    unlisted.insert(std::string(file) + " posts '" + name + "' (found by " + how + ")");
            }
        }
        {
            std::string all_unlisted;
            for (const auto& u : unlisted) all_unlisted += "\n  " + u;
            CHECK(unlisted.empty(), "A built-in page or content script posts a name that is not on the page_messages whitelist (add it to "
                                    "page_messages.hpp or, if it truly is handled elsewhere, to kPageMessageKnownGaps):" + all_unlisted);
        }
        // A known gap must really be a gap: once a name is whitelisted, delete it from the list.
        for (const auto& g : kPageMessageKnownGaps)
            CHECK(!pmsg::find(g.first), std::string("kPageMessageKnownGaps lists '") + g.first + "' (" + g.second +
                                            ") but it is on the whitelist now: remove it from the known gaps");
        CHECK(src_files == 0 || src_seen > 100, "The page source scan finds the posts (" + std::to_string(src_seen) + ")");
        CHECK(pmsg::data_command("clear_cookies") == "rc" && pmsg::data_command("cfg_theme:x").empty(),
              "Delete-browsing-data buttons map to browser commands");
        const fs::path src = fs::path(__FILE__).parent_path().parent_path() / "src";
        const std::pair<const char*, unsigned> ports[] = {{"browser_ui.cpp", pmsg::kLinux}, {"browser_ui_macos.mm", pmsg::kMac},
                                                          {"browser_ui_windows.cpp", pmsg::kWindows}};
        for (const auto& [file, bit] : ports) {
            std::ifstream in_file(src / file);
            if (!in_file) continue;  // built outside the checkout
            std::stringstream text;
            text << in_file.rdbuf();
            std::string code = text.str();
            if (code.find("port::apply_setting(") != std::string::npos) {  // messages handled by the shared code
                std::ifstream shared(src / "port_common.hpp");
                code.append(std::istreambuf_iterator<char>(shared), std::istreambuf_iterator<char>());
            }
            for (const auto& m : pmsg::all()) {
                if (!(m.ports & bit)) continue;
                const bool by_command = !pmsg::data_command(m.name).empty() && code.find("page_messages::data_command(") != std::string::npos;
                const bool vault_msg = std::string(m.name).rfind("vault_", 0) == 0 && code.find("\"vault_\"") != std::string::npos;
                CHECK(by_command || vault_msg || code.find("\"" + std::string(m.name) + "\"") != std::string::npos,
                      std::string(file) + " does not handle the page message '" + m.name + "'");
            }
        }
        fs::remove_all(dir, ec);
    }

    // ==================== BOOKMARK ICON CACHE ====================
    {
        namespace fc = horeyeus::favicon_cache;
        const fs::path dir = test_tmp_path("horeyeus_test_favicon_cache");
        fs::remove_all(dir, ec);
        fs::create_directories(fc::dir_of(dir), ec);
        CHECK(fc::host_of("https://www.Example.com/a?b#c") == "example.com", "host_of lower-cases and strips www.");
        CHECK(fc::host_of("http://user:pw@Sub.Example.org:8080/x") == "sub.example.org", "host_of drops credentials and port");
        CHECK(fc::host_of("ftp://example.com/").empty() && fc::host_of("perow://home/").empty() && fc::host_of("https://[::1]/").empty(),
              "host_of only accepts http(s) host names");
        CHECK(fc::valid_host("a-b.c9") && !fc::valid_host("") && !fc::valid_host("A.com") && !fc::valid_host("a/b") && !fc::valid_host("..%2f") &&
                  !fc::valid_host(std::string(254, 'a')) && fc::valid_host(std::string(253, 'a')),
              "valid_host allows [a-z0-9.-] up to 253 characters");
        CHECK(fc::hash_name("example.com").size() == 16 && fc::hash_name("example.com") != fc::hash_name("example.org"), "hash_name is 16 hex digits");
        CHECK(fc::hash_name("") == "cbf29ce484222325", "hash_name is FNV-1a 64 (offset basis for the empty text)");
        CHECK(fc::path_for(dir, "../x").empty(), "path_for refuses a host that is not a plain name");
        CHECK(fc::path_for(dir, "example.com") == fc::dir_of(dir) / (fc::hash_name("example.com") + ".png"), "path_for builds <root>/bookmark-icons/<hash>.png");
        auto put = [&](const std::string& host, size_t bytes) {
            std::ofstream out(fc::temp_path_for(dir, host), std::ios::binary);
            out << std::string(bytes, 'x');
        };
        CHECK(!fc::has(dir, "example.com"), "no icon before one is stored");
        put("example.com", 100);
        CHECK(fc::commit(dir, "example.com") && fc::has(dir, "example.com"), "commit moves a small file into place");
        CHECK(!fs::exists(fc::temp_path_for(dir, "example.com")), "commit leaves no temp file");
        CHECK(fc::fresh(dir, "example.com") && !fc::fresh(dir, "example.com", 0), "fresh checks the age of the stored icon");
        std::string bytes;
        CHECK(fc::read(dir, "example.com", bytes) && bytes.size() == 100, "read returns the stored bytes");
        put("big.example", fc::kMaxIconBytes + 1);
        CHECK(!fc::commit(dir, "big.example") && !fc::has(dir, "big.example") && !fs::exists(fc::temp_path_for(dir, "big.example")),
              "a file over 256 KB is rejected and removed");
        put("empty.example", 0);
        CHECK(!fc::commit(dir, "empty.example"), "an empty file is rejected");
        put("keep.example", 10);
        fc::commit(dir, "keep.example");
        put("drop.example", 10);
        fc::commit(dir, "drop.example");
        { std::ofstream stray(fc::dir_of(dir) / "notes.txt"); stray << "mine"; }
        const size_t gone = fc::prune(dir, {"keep.example", "example.com"});
        CHECK(gone == 1 && fc::has(dir, "keep.example") && fc::has(dir, "example.com") && !fc::has(dir, "drop.example"), "prune removes icons of hosts that are not kept");
        CHECK(fs::exists(fc::dir_of(dir) / "notes.txt"), "prune never touches files that are not icons");
        CHECK(fc::remove(dir, "example.com") && !fc::has(dir, "example.com"), "remove deletes one icon");
        // The pages ask only for icons that exist, and only for bookmarks.
        horeyeus::UserConfig cfg;
        horeyeus::BookmarkManager bm;
        bm.init((dir / "bm").string());
        bm.add_or_update_page("https://keep.example/page", "Keep");
        bm.add_or_update_page("https://plain.example/", "Plain");
        const std::set<std::string> icons = {"keep.example"};
        const std::string bpage = horeyeus::build_bookmarks_page_html(bm, cfg, &icons);
        CHECK(bpage.find("perow://favicon/?host=keep.example") != std::string::npos, "bookmarks page shows the cached icon");
        CHECK(bpage.find("host=plain.example") == std::string::npos, "bookmarks page does not ask for an icon that is not cached");
        CHECK(horeyeus::build_bookmarks_page_html(bm, cfg).find("perow://favicon/") == std::string::npos, "no icon host set, no icon requests");
        const std::string hpage = horeyeus::build_home_page_html(bm, cfg, nullptr, horeyeus::AccountSession(), nullptr, nullptr, &icons);
        CHECK(hpage.find("perow://favicon/?host=keep.example") != std::string::npos && hpage.find("host=plain.example") == std::string::npos,
              "start page tiles show cached bookmark icons only");
        // ----- background icon fetch: which hosts, HTML link parsing, URL resolving, failure file -----
        CHECK(fc::fetch_host("https://www.Example.com/a", false, "") == "example.com" && fc::fetch_host("http://sub.example.co.uk/", false, "std") == "sub.example.co.uk",
              "fetch_host accepts public http(s) bookmarks");
        CHECK(fc::fetch_host("https://example.com/", true, "").empty(), "no fetch in whole-browser Tor mode");
        CHECK(fc::fetch_host("https://example.com/", false, "tor").empty() && fc::fetch_host("https://example.com/", false, "iso").empty(),
              "no fetch for hosts with a tor or iso site rule");
        for (const char* bad : {"perow://home/", "file:///etc/passwd", "goudp://abc", "go://x.y", "ftp://example.com/", "https://localhost/", "https://intranet/",
                                "https://127.0.0.1/", "https://10.0.0.5/x", "https://192.168.1.1/", "https://[::1]/", "https://0x7f.1/", "https://printer.local/",
                                "https://nas.lan/", "https://wiki.corp/", "https://a.internal/", "https://-bad.example.com/", "https://a..b.com/", ""})
            CHECK(fc::fetch_host(bad, false, "").empty(), std::string("fetch_host refuses ") + bad);
        const std::string base = "https://example.com/dir/page.html?x=1#f";
        CHECK(fc::resolve_url(base, "/favicon.ico") == "https://example.com/favicon.ico", "resolve: absolute path");
        CHECK(fc::resolve_url(base, "icon.png") == "https://example.com/dir/icon.png", "resolve: relative file");
        CHECK(fc::resolve_url(base, "../img/a.png?v=2#x") == "https://example.com/img/a.png?v=2", "resolve: parent segment, query kept, fragment dropped");
        CHECK(fc::resolve_url(base, "./a/./b/../c.png") == "https://example.com/dir/a/c.png", "resolve: dot segments");
        CHECK(fc::resolve_url(base, "../../../x.png") == "https://example.com/x.png", "resolve: too many .. stay at the root");
        CHECK(fc::resolve_url(base, "//cdn.Example.net/i.png") == "https://cdn.example.net/i.png", "resolve: protocol-relative becomes https");
        CHECK(fc::resolve_url(base, "HTTPS://Other.com/i.png") == "https://other.com/i.png", "resolve: absolute https, host lower-cased");
        CHECK(fc::resolve_url(base, "?v=3") == "https://example.com/dir/page.html?v=3", "resolve: query only");
        CHECK(fc::resolve_url("https://example.com", "x.png") == "https://example.com/x.png", "resolve: base without a path");
        for (const char* bad : {"http://example.com/i.png", "data:image/png;base64,AAAA", "javascript:alert(1)", "mailto:a@b.c", "#frag", "", "   ",
                                "https://user@example.com/i.png", "https://example.com:8443/i.png", "https://exa mple.com/i.png", "https://example.com/a'b.png",
                                "//127.0.0.1:99999/x"})
            CHECK(fc::resolve_url(base, bad).empty(), std::string("resolve refuses ") + bad);
        CHECK(fc::resolve_url("http://example.com/", "x.png").empty(), "resolve needs an https base");
        {
            const std::string html =
                "<!DOCTYPE html><html><head><title>t</title>"
                "<link rel=\"stylesheet\" href=\"/s.css\">"
                "<LINK REL='Shortcut Icon' HREF='/fav-16.png' SIZES='16x16'>"
                "<link rel=icon href=/fav-32.png sizes=32x32 type=image/png>"
                "<link rel=\"apple-touch-icon\" sizes=\"180x180\" href=\"/apple-180.png\">"
                "<link rel=\"icon\" sizes=\"512x512\" href=\"/big-512.png\">"
                "<link rel=\"icon\" type=\"image/svg+xml\" href=\"/logo.svg\">"
                "<link rel=\"mask-icon\" href=\"/mask.svg\">"
                "<link rel=\"icon\" href=\"data:image/png;base64,AAAA\">"
                "<link rel=\"icon\" href=\"http://example.com/plain-http.png\">"
                "<!-- <link rel=\"icon\" href=\"/commented.png\"> -->"
                "</head><body><link rel=\"icon\" href=\"/in-body.png\"></body></html>";
            const auto c = fc::icon_candidates(html, "https://example.com/");
            CHECK(c.size() == 4 && c[0] == "https://example.com/apple-180.png" && c[1] == "https://example.com/fav-32.png" &&
                      c[2] == "https://example.com/fav-16.png" && c[3] == "https://example.com/big-512.png",
                  "icon_candidates: largest size up to 192 first, oversize last, svg/data/http/comment/body ignored");
            const auto q = fc::icon_candidates("<link href=\"a b.png\" rel=icon><link rel=\"icon\" href=\"x&amp;y.ico?a=1&amp;b=2\"><link rel=icon>", "https://e.com/p/");
            CHECK(q.size() == 1 && q[0] == "https://e.com/p/x&y.ico?a=1&b=2", "icon_candidates: entities decoded, bad or empty hrefs skipped");
            const auto order = fc::icon_candidates("<link rel=icon href=a.ico><link rel=icon href=b.png>", "https://e.com/");
            CHECK(order.size() == 2 && order[0] == "https://e.com/a.ico", "icon_candidates: unsized icons keep page order");
            CHECK(fc::icon_candidates("<link rel=icon href='/unterminated.png", "https://e.com/").empty() && fc::icon_candidates("", "https://e.com/").empty(),
                  "icon_candidates: broken or empty HTML gives nothing");
            const auto many = fc::icon_candidates("<link rel=icon href=1.png sizes='16x16 48x48'><link rel=icon href=2.png sizes=any><link rel=icon href=3.png sizes='64x64'>", "https://e.com/");
            CHECK(many.size() == 3 && many[0] == "https://e.com/3.png" && many[1] == "https://e.com/1.png",
                  "icon_candidates: a sizes list counts as its largest entry, sizes=any as unsized");
        }
        {
            auto png = [](int w, int h) {
                std::string b("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16);
                for (int v : {w, h}) for (int s = 24; s >= 0; s -= 8) b += static_cast<char>((v >> s) & 0xFF);
                return b + std::string(20, '\0');
            };
            int w = 0, h = 0;
            CHECK(fc::image_dims(png(32, 48), w, h) && w == 32 && h == 48, "image_dims reads a PNG header");
            CHECK(!fc::image_dims(png(30000, 30000), w, h) && !fc::image_dims(png(0, 5), w, h), "image_dims refuses huge or empty images");
            std::string ico("\0\0\1\0\2\0", 6);
            ico += std::string("\x10\x10\0\0\1\0\x20\0\x10\0\0\0\0\0\0\0", 16);
            ico += std::string("\0\0\0\0\1\0\x20\0\x10\0\0\0\0\0\0\0", 16);  // 0 means 256
            CHECK(fc::image_dims(ico, w, h) && w == 256 && h == 256, "image_dims takes the largest ICO entry");
            std::string jpg("\xFF\xD8\xFF\xE0\0\x04\0\0\xFF\xC0\0\x0B\x08\0\x40\0\x80\3", 18);
            jpg += std::string(10, '\0');
            CHECK(fc::image_dims(jpg, w, h) && w == 128 && h == 64, "image_dims reads a JPEG start-of-frame");
            CHECK(fc::image_dims(std::string("GIF89a\x10\0\x20\0\0\0\0\0\0\0", 16), w, h) && w == 16 && h == 32, "image_dims reads a GIF header");
            CHECK(!fc::image_dims("<svg xmlns='http://www.w3.org/2000/svg'/>", w, h) && !fc::image_dims("", w, h) && !fc::image_dims("\x89PNG", w, h),
                  "image_dims refuses SVG, empty and truncated data");
        }
        {
            const fs::path fdir = test_tmp_path("horeyeus_test_favicon_failures");
            fs::remove_all(fdir, ec);
            const long long t0 = 1700000000;
            CHECK(fc::read_failures(fdir).empty() && !fc::recently_failed(fc::read_failures(fdir), "a.example", t0), "no failure file, no failures");
            CHECK(fc::note_failure(fdir, "a.example", t0) && fc::note_failure(fdir, "b.example", t0 + 100) && !fc::note_failure(fdir, "Bad Host", t0),
                  "note_failure writes failed.tsv and refuses invalid hosts");
            fc::Failures f = fc::read_failures(fdir);
            CHECK(f.size() == 2 && f["a.example"] == t0 && f["b.example"] == t0 + 100, "failed.tsv round-trips host and time");
            CHECK(fc::recently_failed(f, "a.example", t0 + 86400 * 7 - 1) && !fc::recently_failed(f, "a.example", t0 + 86400 * 7) &&
                      !fc::recently_failed(f, "c.example", t0) && !fc::recently_failed(f, "a.example", t0 - 5),
                  "a failure lasts 7 days; unknown hosts and clock jumps do not count");
            fc::note_failure(fdir, "c.example", t0 + 86400 * 8);  // a and b are older than a week by now: dropped
            f = fc::read_failures(fdir);
            CHECK(f.size() == 1 && f.count("c.example"), "note_failure drops expired entries");
            fc::clear_failure(fdir, "c.example");
            CHECK(fc::read_failures(fdir).empty(), "clear_failure removes one host");
            { std::ofstream bad(fc::failures_path(fdir), std::ios::trunc); bad << "no-tab-here\nok.example\t123\nBAD HOST\t5\nx.example\tabc\n\n"; }
            f = fc::read_failures(fdir);
            CHECK(f.size() == 1 && f["ok.example"] == 123, "malformed failed.tsv lines are skipped");
            // prune never deletes failed.tsv (nor its temp file), only real icon files
            { std::ofstream icon(fc::path_for(fdir, "x.example")); icon << "png"; }
            const size_t pruned = fc::prune(fdir, {});
            CHECK(pruned == 1 && fs::exists(fc::failures_path(fdir)) && !fc::has(fdir, "x.example"), "prune keeps failed.tsv");
            fs::remove_all(fdir, ec);
        }
        fs::remove_all(dir, ec);
    }

    // ==================== SHARED PORT CODE ====================
    {
        namespace port = horeyeus::port;
        const fs::path dir = test_tmp_path("horeyeus_test_port_common");
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        horeyeus::UserConfig cfg;
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        const std::string root = dir.string();
        CHECK(port::apply_setting("kb_del:new_tab|ctrl+t", cfg, keys, rules, root).handled && keys.combos("new_tab").empty(),
              "kb_del removes a shortcut");
        CHECK(port::apply_setting("kb_reset_all", cfg, keys, rules, root).handled && keys.action_for("ctrl+t") == "new_tab",
              "kb_reset_all restores the defaults");
        CHECK(port::apply_setting("site_mode_set:example.com=iso", cfg, keys, rules, root).handled &&
                  rules.mode_for("www.example.com") == "iso", "site_mode_set stores a rule");
        horeyeus::site_modes::Rules reread;
        reread.load(root);
        CHECK(reread.mode_for("example.com") == "iso", "Site rules set from the page are saved");
        port::apply_setting("site_ask:0", cfg, keys, rules, root);
        CHECK(!rules.ask && !port::apply_setting("cfg_engine:ddg", cfg, keys, rules, root).handled, "Unknown messages are left to the port");
        CHECK(port::save_recorded_shortcut("reload", "ctrl+t", keys, root).find("removed from \"New tab\"") != std::string::npos &&
                  keys.action_for("ctrl+t") == "reload", "A recorded shortcut moves to the new action");
        CHECK(port::save_recorded_shortcut("reload", "k", keys, root).rfind("Not saved", 0) == 0, "A bare letter is refused as a shortcut");
        CHECK(port::is_altgr(true, true) && !port::is_altgr(true, false) && !port::is_altgr(false, true),
              "AltGr (Ctrl with the right Alt key) types a character and is no shortcut");
        {
            // Two browser processes share one WebView2 data folder: their isolated tabs must never share a profile name.
            const std::string a = port::new_private_profile_prefix(), b = port::new_private_profile_prefix();
            CHECK(a != b && a.rfind("iso", 0) == 0 && a.size() >= 35 && a.size() <= 50 &&
                      std::all_of(a.begin(), a.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '-'; }),
                  "Isolated tabs use profile names no other browser process has");
        }
        CHECK(port::tor_after_site_mode(true, "iso") && port::tor_after_site_mode(true, "tor") && port::tor_after_site_mode(false, "tor") &&
                  !port::tor_after_site_mode(false, "iso"), "A Tor tab stays on Tor when an isolated site mode is applied");
        {
            // Download folders with non-ASCII letters: UTF-8 text in, the same folder and UTF-8 text out.
            const std::string name = "Sta\xC5\xBE" "en\xC3\xA9 Ji\xC5\x99\xC3\xAD";
            const fs::path folder = dir / horeyeus::UserConfig::path_from_utf8(name);
            fs::create_directories(folder, ec);
            const std::string text = horeyeus::UserConfig::path_to_utf8(folder);
            horeyeus::UserConfig dc;
            dc.download_dir = text;
            CHECK(text.find(name) != std::string::npos && horeyeus::UserConfig::valid_download_dir(text) &&
                      fs::equivalent(dc.download_folder(dir), folder, ec), "A download folder with non-ASCII letters is accepted");
            const fs::path file = port::unique_download_path(folder, "p\xC5\x99\xC3\xADloha.pdf");
            // sanitize_filename keeps ASCII letters only; the folder keeps its own name.
            CHECK(horeyeus::UserConfig::path_to_utf8(file.filename()) == "ploha.pdf" && file.parent_path() == folder &&
                      horeyeus::UserConfig::path_to_utf8(file).find(name) != std::string::npos,
                  "A download lands in the folder with non-ASCII letters");
        }
        // asked, isolate-new-tabs setting, linked pop-up, its opener is isolated
        CHECK(!port::opens_isolated(false, true, true, false) && port::opens_isolated(false, false, true, true),
              "A linked pop-up is isolated exactly when its opener is");
        CHECK(port::opens_isolated(false, true, false, false) && port::opens_isolated(true, false, false, false) &&
                  !port::opens_isolated(false, false, false, false), "Other tabs follow the request and the isolate-new-tabs setting");
        {
            // Split screen: a page's message is answered in the half that sent it, never in the active tab.
            const fs::path src = fs::path(__FILE__).parent_path().parent_path() / "src";
            auto part = [&](const char* file, const char* from, const char* to) {
                std::ifstream in_file(src / file);
                const std::string code((std::istreambuf_iterator<char>(in_file)), std::istreambuf_iterator<char>());
                const size_t a = code.find(from), b = a == std::string::npos ? a : code.find(to, a);
                return b == std::string::npos ? std::string() : code.substr(a, b - a);
            };
            const std::string win = part("browser_ui_windows.cpp", "void handle_message(WinTab* tab", "// ==================== ADDRESS BAR AND ENGINE ERROR");
            const std::string mac = part("browser_ui_macos.mm", "// ==================== CONTROLLER: PAGE-TO-BROWSER MESSAGES", "// ==================== CONTROLLER: SHORTCUTS");
            if (fs::exists(src / "browser_ui_windows.cpp")) {
                CHECK(!win.empty() && !std::regex_search(win, std::regex("[^_a-z]navigate\\(")), "Windows answers page messages in the sending tab");
                CHECK(!mac.empty() && mac.find("impl->navigate(") == std::string::npos, "macOS answers page messages in the sending view");
                const std::string strip = part("browser_ui_macos.mm", "- (void)rebuildTabStrip {", "\n}\n");
                CHECK(strip.find("strip_inline_w") != std::string::npos, "macOS widens the inline tab strip when tabs open or close");
            }
        }

        const port::ApiCall call = port::parse_api_call("perow://market/__api/extensions?t=tok&q=a%20b&bad-key=1&post=1&body=%7B%7D", "tok");
        CHECK(call.ok && call.endpoint == "extensions" && call.query == "q=a%20b" && call.body == "{}", "API calls are parsed and re-encoded");
        CHECK(!port::parse_api_call("perow://market/__api/extensions?t=no", "tok").ok &&
                  !port::parse_api_call("perow://market/__api/admin?t=tok", "tok").ok &&
                  !port::parse_api_call("perow://market/__api/forum?t=", "").ok, "API calls need the token and a known endpoint");

        horeyeus::HoreyeusExtension on, off;
        on.id = "one"; on.name = "One"; on.enabled = true; on.dock_actions = {{"go", "Go now"}};
        off.id = "two"; off.name = "Two"; off.enabled = false;
        const std::vector<horeyeus::HoreyeusExtension> exts = {on, off};
        CHECK(port::find_ext_action("one:go", exts).ext == &exts[0] && port::find_ext_action("one:go", exts).label == "Go now" &&
                  !port::find_ext_action("two:go", exts).ext && !port::find_ext_action("one:');x('", exts).ext,
              "Only valid actions of enabled extensions run");

        CHECK(port::parse_resource_hosts("resources:a.com,,b-c.net,<x>,evil host").size() == 2 &&
                  port::parse_resource_hosts("resources:" + std::string(5000, 'a')).empty(), "Reported hosts are checked");
        CHECK(port::host_in_history("a.com", {"https://a.com/x"}) && !port::host_in_history("b.com", {"https://a.com/x"}), "Visited hosts are found");
        std::vector<horeyeus::DownloadItemInfo> dls(2);
        dls[1].status = "completed";
        port::drop_finished_downloads(dls);
        CHECK(dls.size() == 1 && dls[0].status == "downloading", "Clearing finished downloads keeps the running ones");
        port::TabTrail trail;
        trail.visit("a"); trail.visit("b"); trail.visit("b"); trail.visit("c");
        CHECK(trail.move(1).empty() && trail.move(-1) == "b" && trail.move(-1) == "a" && trail.move(-1).empty(), "Back walks the visited pages");
        trail.visit("d");
        CHECK(trail.peek(1).empty() && trail.peek(-1) == "a", "A new page drops the forward list");
        CHECK(port::mac_key_is_reserved(true, false, false, "q") && port::mac_key_is_reserved(false, false, true, "left") &&
                  port::mac_key_is_reserved(false, true, false, "a") && !port::mac_key_is_reserved(true, false, false, "t") &&
                  !port::mac_key_is_reserved(false, true, false, "tab"), "macOS keeps its own shortcuts");
        std::ofstream(dir / "a.zip") << "x";
        CHECK(port::unique_download_path(dir, "a.zip").filename() == "a-1.zip" && port::unique_download_path(dir, "../../b.txt").parent_path() == dir,
              "Downloads never overwrite a file or leave the folder");
        CHECK(port::key_name_from_windows_vk('T') == "t" && port::key_name_from_windows_vk(0xDC) == "backslash" &&
                  port::key_name_from_windows_vk(0x7A) == "f11" && port::key_name_from_windows_vk(0x11).empty(), "Windows key codes");
        CHECK(port::key_name_from_mac(17, "T") == "t" && port::key_name_from_mac(43, ",") == "comma" && port::key_name_from_mac(48, "\t") == "tab" &&
                  port::key_name_from_mac(103, "").compare("f11") == 0, "macOS key codes");
        fs::remove_all(dir, ec);
    }

    // ==================== QUICK FIND PALETTE ====================
    {
        namespace pal = horeyeus::palette;
        auto q = pal::parse_query("> close tab");
        CHECK(q.filter == pal::Filter::Actions && q.text == "close tab", "'>' selects actions and trims the rest");
        CHECK(pal::parse_query("@git").filter == pal::Filter::Tabs && pal::parse_query("*").filter == pal::Filter::Bookmarks &&
                  pal::parse_query("#x").filter == pal::Filter::History && pal::parse_query("  plain ").filter == pal::Filter::All &&
                  pal::parse_query("plain").text == "plain" && pal::parse_query("@").text.empty(),
              "prefixes @ * # pick tabs, bookmarks, history; plain text and a bare prefix parse");

        // Ranking: prefix > word start > substring > fuzzy; case-insensitive.
        const std::vector<pal::Item> items = {
            {"Reopen closed tab", "", 0},   // 0: "tab" at a word start
            {"Table of contents", "", 0},   // 1: prefix
            {"Wastable", "", 0},            // 2: substring
            {"Toggle all bars", "", 0},     // 3: fuzzy (t..a..b)
            {"Unrelated", "", 0},           // 4: no match
        };
        const auto order = pal::rank(items, "TAB");
        CHECK(order == std::vector<size_t>({1, 0, 2, 3}), "rank(): prefix, word start, substring, fuzzy, no match dropped");
        CHECK(pal::rank(items, "tab", 2) == std::vector<size_t>({1, 0}), "rank() honours the cap");

        // Ties keep source order; an empty query keeps everything in source order.
        const std::vector<pal::Item> same = {{"alpha one", "", 0}, {"alpha two", "", 0}, {"alpha three", "", 0}};
        CHECK(pal::rank(same, "alpha") == std::vector<size_t>({0, 1, 2}), "rank(): equal scores keep source order");
        CHECK(pal::rank(items, "") == std::vector<size_t>({0, 1, 2, 3, 4}), "rank(): empty query lists everything in source order");
        std::vector<pal::Item> many;
        for (int i = 0; i < 100; ++i) many.push_back({"tab " + std::to_string(i), "", 0});
        CHECK(pal::rank(many, "").size() == pal::kMaxResults && pal::rank(many, "tab").size() == pal::kMaxResults,
              "rank(): results are capped at kMaxResults");

        // Several words must all match; the address counts, without scheme and www.
        const std::vector<pal::Item> pages = {
            {"News front page", "https://www.example.org/news", 0},
            {"Docs", "https://github.com/user/repo", 0},
            {"Github Desktop", "https://desktop.github.com/", 0},
        };
        CHECK(pal::rank(pages, "git") == std::vector<size_t>({2, 1}), "rank(): title prefix beats an address word start; 'https' is ignored");
        CHECK(pal::rank(pages, "https").empty(), "the scheme is not matchable");
        CHECK(pal::rank(pages, "repo user") == std::vector<size_t>({1}) && pal::rank(pages, "news zzz").empty(),
              "rank(): every word must match");
        CHECK(pal::rank(pages, "example") == std::vector<size_t>({0}) && pal::rank(pages, "www").empty(),
              "rank(): www. is not part of the address");

        // A floor keeps a row another ranker already picked, below real matches.
        const std::vector<pal::Item> floor = {{"zzz", "http://x.test/", 300}, {"abc", "", 0}, {"abcd", "", 0}};
        CHECK(pal::rank(floor, "abc") == std::vector<size_t>({1, 2, 0}) , "rank(): floor_score rows stay listed but rank low");
        CHECK(pal::score({"Reader mode", "", 0}, "rm") == pal::kScoreFuzzy && pal::score({"x", "", 0}, "q") == 0,
              "score(): fuzzy needs letters in order; no match scores 0");
    }

    // ==================== REBINDABLE SHORTCUTS ====================
        // Rebindable shortcuts (keybinds.hpp): canonical form, display, several per action, conflicts, taps.
        {
            namespace kb = horeyeus::keybinds;
            CHECK(kb::canonical("Shift+Ctrl+T") == "ctrl+shift+t" && kb::canonical("ctrl+,") == "ctrl+comma" &&
                      kb::canonical("Ctrl++") == "ctrl+plus" && kb::canonical("Right Shift") == "shift_r" &&
                      kb::canonical("ctrl+shift_r").empty() && kb::canonical("ctrl+").empty(),
                  "canonical() normalizes combos and refuses modifier-only combos with other modifiers");
            CHECK(kb::display("ctrl+shift+t") == "Ctrl+Shift+T" && kb::display("shift_r") == "Right Shift" &&
                      kb::display("ctrl+comma") == "Ctrl+,", "display() renders readable combos");
            CHECK(!kb::is_safe("t") && !kb::is_safe("shift+a") && !kb::is_safe("space") && kb::is_safe("f5") &&
                      kb::is_safe("ctrl+k") && kb::is_safe("shift_r"), "is_safe() refuses combos that break typing");
            kb::Keymap km;
            CHECK(km.match(true, false, false, false, "t") == "new_tab" && km.match(true, false, true, false, "T") == "reopen_tab" &&
                      km.match(true, false, true, false, "ISO_Left_Tab") == "prev_tab" && km.match(true, false, true, false, "plus") == "zoom_in",
                  "Default shortcuts match, incl. Shift fallback for Ctrl++");
            CHECK(km.action_for("shift_r") == "tab_switcher", "Right Shift tap opens the tab switcher by default");
            CHECK(km.add("new_tab", "Ctrl+K") && km.add("new_tab", "ctrl+n") && km.combos("new_tab").size() == 3,
                  "An action can have several shortcuts");
            CHECK(km.add("find", "ctrl+t") && km.match(true, false, false, false, "t") == "find" &&
                      km.combos("new_tab").size() == 2, "A reused combo moves to the new action");
            CHECK(!km.add("find", "x") && !km.add("nope", "ctrl+y"), "Unsafe combos and unknown actions are refused");
            CHECK(km.remove("new_tab", "Ctrl+K") && km.combos("new_tab").size() == 1, "Shortcuts can be removed");
            kb::Keymap km2; km2.parse(km.serialize());
            CHECK(km2.combos("new_tab") == km.combos("new_tab") && km2.match(true, false, false, false, "t") == "find",
                  "Keymap round-trips through keybinds.ini");
            CHECK(kb::find_action("pin_tab") && kb::Keymap().combos("pin_tab").size() == 1 && kb::Keymap().combos("pin_tab")[0] == "ctrl+shift+p" &&
                      kb::Keymap().match(true, false, true, false, "p") == "pin_tab",
                  "Pin or unpin tab is bound to Ctrl+Shift+P");
            km2.reset_all();
            CHECK(km2.match(true, false, false, false, "t") == "new_tab", "reset_all restores defaults");
        }

        // ==================== SITE MODES ====================
        // Site modes (site_modes.hpp): parent-domain rules, no TLD match, ini round-trip, base domain.
        {
            namespace sm = horeyeus::site_modes;
            sm::Rules r;
            CHECK(r.ask && r.should_ask("example.com"), "New sites ask by default");
            CHECK(r.set("Example.COM", "tor") && r.mode_for("www.example.com") == "tor" && r.mode_for("a.b.example.com") == "tor",
                  "A rule for example.com covers its subdomains");
            r.set("mail.example.com", "iso");
            CHECK(r.mode_for("mail.example.com") == "iso" && r.mode_for("x.mail.example.com") == "iso",
                  "The closest rule wins");
            CHECK(r.mode_for("other.com").empty() && r.mode_for("com").empty(), "Unrelated hosts and bare TLDs never match");
            CHECK(!r.should_ask("example.com"), "Sites with a rule are not asked about");
            CHECK(!r.set("example.com", "weird") && !r.set("bad host!", "iso"), "Invalid modes and hosts are refused");
            r.ask = false;
            sm::Rules r2; r2.parse(r.serialize());
            CHECK(!r2.ask && r2.mode_for("example.com") == "tor" && r2.mode_for("mail.example.com") == "iso",
                  "Site modes round-trip through site_modes.ini");
            CHECK(sm::host_of_url("https://user@Sub.Example.com:8443/x?y") == "sub.example.com" &&
                      sm::host_of_url("perow://settings/").empty() && sm::host_of_url("ftp://x.com").empty(),
                  "host_of_url keeps only http(s) hosts");
            CHECK(sm::base_domain("a.b.example.com") == "example.com" && sm::base_domain("shop.x.co.uk") == "x.co.uk" &&
                      sm::base_domain("example.com") == "example.com" && sm::base_domain("192.168.1.5") == "192.168.1.5",
                  "base_domain finds the registrable domain");
            const fs::path sd = tmp_root / "horeyeus-site-modes-test";
            fs::remove_all(sd, ec);
            r.save(sd.string());
            sm::Rules r3; r3.load(sd.string());
            CHECK(r3.mode_for("example.com") == "tor", "site_modes.ini save/load");
            fs::remove_all(sd, ec);
        }

        // ==================== CORNER STYLES ====================
        // Themes -> Corners (corner_style.hpp): theme default changes nothing; square/round/angled apply.
        {
            namespace corners = horeyeus::corners;
            horeyeus::UserConfig cc;
            CHECK(cc.corner_style == "round", "corner_style must default to round");
            cc.import_config_text("corner_style=angle-l\n");
            CHECK(cc.corner_style == "angle-l", "corner_style=angle-l should load from config text");
            cc.import_config_text("corner_style=wobbly\n");
            CHECK(cc.corner_style == "round", "Unknown corner_style falls back to round");
            cc.import_config_text("corner_style=theme\n");
            CHECK(cc.corner_style == "round", "Legacy corner_style=theme loads as round");
            CHECK(corners::style_from_uri("perow://settings/?tab=themes&corners=round#corners") == "round",
                  "corners= parsed from settings URI");
            CHECK(corners::style_from_uri("perow://settings/?xcorners=round").empty(), "xcorners= must not match");
            CHECK(corners::style_from_uri("perow://settings/?corners=blob").empty(), "Unknown corner style ignored");
            const std::string pg = "<html><head><style>.a{}</style></head><body></body></html>";
            CHECK(corners::apply_to_page(pg, "") == pg, "An empty corner style leaves built-in pages unchanged");
            const std::string sq = corners::apply_to_page(pg, "square");
            CHECK(sq.find("horeyeus-corners") != std::string::npos && sq.find("horeyeus-corners") < sq.find("</head>") &&
                      sq.find("border-radius:0!important") != std::string::npos,
                  "Square injects a radius reset before </head>");
            CHECK(corners::page_css("round").find("border-radius:10px") != std::string::npos, "Round rounds elements");
            CHECK(corners::page_css("angle-s").find("--hx-cut:4px") != std::string::npos &&
                      corners::page_css("angle-l").find("--hx-cut:9px") != std::string::npos &&
                      corners::page_css("angle-l").find("clip-path:polygon(") != std::string::npos,
                  "Angled styles cut corners with small/large clip-path polygons");
            CHECK(corners::gtk_css("", 1.0).empty(), "An empty corner style adds no GTK frame CSS");
            CHECK(corners::gtk_css("square", 1.0).find("border-radius: 0px") != std::string::npos &&
                      corners::gtk_css("round", 1.0).find("border-radius: 8px") != std::string::npos,
                  "GTK frame CSS follows the chosen corner style");
            horeyeus::UserConfig sc2; sc2.corner_style = "round";
            const std::string settings_html = horeyeus::build_settings_page_html(sc2, horeyeus::ExtensionsManager(), "themes");
            CHECK(settings_html.find("corners=angle-s") != std::string::npos &&
                      settings_html.find("corners=square") != std::string::npos,
                  "Themes tab lists the corner options");
            // Every old tab id still opens the right section of the rebuilt settings page.
            horeyeus::UserConfig tabcfg;
            const horeyeus::ExtensionsManager tabext;
            const std::vector<std::pair<std::string, std::string>> tab_map = {
                {"general", "general"},   {"themes", "appearance"},    {"reskins", "appearance"}, {"corners", "appearance"},
                {"appearance", "appearance"}, {"privacy", "privacy"},  {"site-modes", "privacy"}, {"browsing", "browsing"},
                {"account", "account"},   {"extensions", "extensions"}, {"shortcuts", "shortcuts"}, {"advanced", "advanced"},
                {"no-such-tab", "general"}};  // "beta" depends on the developer flag
            for (const auto& [old_id, section] : tab_map) {
                const std::string page = horeyeus::build_settings_page_html(tabcfg, tabext, old_id);
                CHECK(page.find("id=\"sec-" + section + "\" class=\"sec active\"") != std::string::npos,
                      "Old settings tab id '" + old_id + "' must open section '" + section + "'");
                size_t actives = 0;
                for (size_t at = page.find("class=\"sec active\""); at != std::string::npos; at = page.find("class=\"sec active\"", at + 1)) ++actives;
                CHECK(actives == 1, "Exactly one settings section is active for tab '" + old_id + "'");
            }
            const std::string side = horeyeus::build_settings_page_html(tabcfg, tabext, "general");
            CHECK(side.find("id=\"s-q\"") != std::string::npos && side.find("data-keywords=") != std::string::npos &&
                      side.find("Privacy and security") != std::string::npos && side.find("Tabs and browsing") != std::string::npos &&
                      side.find("Account and sync") != std::string::npos,
                  "Settings sidebar offers search and the eight sections");
            CHECK(side.find("id=\"hy-saved\"") != std::string::npos, "Settings page has the Saved confirmation toast");
            {
                horeyeus::UserConfig wb;
                CHECK(wb.linux_window_buttons, "Linux window buttons are on by default");
                CHECK(wb.tab_min_size == "tiny" && wb.tab_close_button == "hover", "Tab size and close button defaults");
                CHECK(wb.tab_drag_mode == "animated", "Dragging tabs rearranges them live, with animation, by default");
                for (const char* mode : {"off", "instant", "animated"}) {
                    horeyeus::UserConfig from, to;
                    CHECK(from.set_tab_drag_mode(mode), "Tab drag setting accepts its three choices");
                    to.tab_drag_mode = "other";
                    to.import_config_text(from.export_config_text());
                    CHECK(to.tab_drag_mode == mode, "Tab drag setting survives export and import");
                    const std::string drag_ini = (test_tmp_path("perow-test-tabdrag.ini")).string();
                    from.save(drag_ini);
                    horeyeus::UserConfig loaded;
                    loaded.tab_drag_mode = "other";
                    loaded.load(drag_ini);
                    std::remove(drag_ini.c_str());
                    CHECK(loaded.tab_drag_mode == mode, "Tab drag setting survives save and load");
                }
                CHECK(!wb.set_tab_drag_mode("sideways") && wb.tab_drag_mode == "animated", "Invalid tab drag setting is ignored");
                horeyeus::UserConfig tc;
                tc.import_config_text("tab_min_size=small\ntab_close_button=always\n");
                horeyeus::UserConfig tc2;
                tc2.import_config_text(tc.export_config_text());
                CHECK(tc2.tab_min_size == "small" && tc2.tab_close_button == "always", "Tab options survive export and import");
                const std::string tab_ini = (test_tmp_path("perow-test-tabs.ini")).string();
                tc.save(tab_ini);
                horeyeus::UserConfig tc3;
                tc3.load(tab_ini);
                std::remove(tab_ini.c_str());
                CHECK(tc3.tab_min_size == "small" && tc3.tab_close_button == "always", "Tab options survive save and load");
                tc2.import_config_text("tab_min_size=huge\ntab_close_button=\n");
                CHECK(tc2.tab_min_size == "small" && tc2.tab_close_button == "always", "Invalid tab options are ignored");
#if defined(__linux__) && !defined(__APPLE__)
                CHECK(horeyeus::build_settings_page_html(wb, horeyeus::ExtensionsManager()).find("cfg_winbtn") != std::string::npos,
                      "Linux settings offer the window-buttons switch");
#endif
#if !defined(_WIN32)
                const std::string tab_page = horeyeus::build_settings_page_html(tc, horeyeus::ExtensionsManager());
                CHECK(tab_page.find("data-post=\"cfg_tab_min\"") != std::string::npos &&
                          tab_page.find("data-post=\"cfg_tab_close\"") != std::string::npos &&
                          tab_page.find("data-post=\"cfg_tab_drag\"") != std::string::npos,
                      "Linux and macOS settings offer the tab size, close button and tab drag choices");
#endif
            }
            {
                horeyeus::UserConfig sa;
                CHECK(sa.suggestion_animation_enabled, "suggestion_animation_enabled defaults to on");
                CHECK(horeyeus::build_settings_page_html(sa, horeyeus::ExtensionsManager()).find("cfg_suganim") != std::string::npos,
                      "Settings offer the Animate suggestions switch on every platform");
            }

            // First-run onboarding: shown only while beta.prompted is false (callers pass !prompted).
            horeyeus::UserConfig fresh;
            CHECK(!fresh.beta.prompted, "A fresh config has not been prompted yet");
            const std::string onboarding = horeyeus::build_reskins_page_html(fresh, !fresh.beta.prompted);
            CHECK(onboarding.find("data-step=\"welcome\"") != std::string::npos && onboarding.find("data-step=\"done\"") != std::string::npos &&
                      onboarding.find("data-step=\"5\"") == std::string::npos && onboarding.find("class=\"dots\"") != std::string::npos &&
                      onboarding.find("Welcome to PEROW") != std::string::npos && onboarding.find("name=\"engine\"") != std::string::npos &&
                      onboarding.find("name=\"mode\"") != std::string::npos && onboarding.find("Start browsing") != std::string::npos &&
                      onboarding.find("data-skip") != std::string::npos,
                  "Fresh config renders the 8-step skippable setup walkthrough");
            CHECK(onboarding.find("reskins_done") != std::string::npos && onboarding.find("reskins_install:") != std::string::npos &&
                      onboarding.find("reskin_switch:") != std::string::npos && onboarding.find("cfg_theme:") != std::string::npos &&
                      onboarding.find("cfg_engine:") != std::string::npos && onboarding.find("text-transform:uppercase") == std::string::npos,
                  "Onboarding finishes through the same bridge calls as the old chooser");
            horeyeus::UserConfig seen;
            seen.beta.prompted = true;
            const std::string reskins_page = horeyeus::build_reskins_page_html(seen, !seen.beta.prompted);
            CHECK(reskins_page.find("data-step=\"1\"") == std::string::npos && reskins_page.find("Welcome to PEROW") == std::string::npos &&
                      reskins_page.find("id=\"rk\"") != std::string::npos,
                  "An already-prompted config shows the Reskins page, never the onboarding");
        }

        // ==================== BUILT-IN PAGE LANGUAGES ====================
        // Built-in page languages (ui_i18n.hpp): English default, seed hand-off, URL switch, injection.
        {
            namespace ui_i18n = horeyeus::ui_i18n;
            horeyeus::UserConfig lc;
            CHECK(lc.ui_language == "en", "ui_language must default to English (US)");
            lc.import_config_text("ui_language=fr\n");
            CHECK(lc.ui_language == "fr", "ui_language=fr should load from config text");
            lc.import_config_text("ui_language=xx\n");
            CHECK(lc.ui_language == "en", "Unknown ui_language must fall back to English");
            CHECK(ui_i18n::lang_from_uri("perow://settings/?lang=de") == "de", "lang= parsed from settings URI");
            CHECK(ui_i18n::lang_from_uri("perow://settings/?tab=themes&lang=zh") == "zh", "lang= parsed after other params");
            CHECK(ui_i18n::lang_from_uri("perow://settings/?slang=fr").empty(), "slang= must not match lang=");
            CHECK(ui_i18n::lang_from_uri("perow://settings/?lang=xx").empty(), "Unsupported lang ignored");
            const std::string page = "<!doctype html><html><head><title>T</title></head><body>Hi</body></html>";
            CHECK(ui_i18n::localize(page, "en", false) == page, "English pages must be served unchanged");
            const std::string fr = ui_i18n::localize(page, "fr", false);
            CHECK(fr.find("__HOREYEUS_FORCE_LANG__=\"fr\"") != std::string::npos && fr.find("__HOREYEUS_I18N__") != std::string::npos,
                  "French pages get the forced language and dictionary");
            const std::string en_settings = ui_i18n::localize(page, "en", true);
            CHECK(en_settings.find("__HOREYEUS_LANG_URL__") != std::string::npos && en_settings.find("__HOREYEUS_I18N__=") == std::string::npos,
                  "English settings page gets the language picker but no dictionary");
            const fs::path lang_dir = tmp_root / "horeyeus-language-seed-test";
            fs::remove_all(lang_dir, ec);
            fs::create_directories(lang_dir, ec);
            { std::ofstream lf(lang_dir / "language.seed", std::ios::binary); lf << "RU\n"; }
            horeyeus::UserConfig sc;
            CHECK(ui_i18n::consume_language_seed(sc, lang_dir.string()) && sc.ui_language == "ru",
                  "language.seed should set ui_language");
            CHECK(!fs::exists(lang_dir / "language.seed"), "language.seed must be deleted after consumption");
            fs::remove_all(lang_dir, ec);
        }

        // ==================== RESKIN RUNTIME ====================
        // Reskin seed consumption, vote validation, and JSON payload builder (reskin_runtime.hpp).
        {
            namespace reskin = horeyeus::reskin;
            const fs::path seed_dir = tmp_root / "horeyeus-reskin-seed-test";
            fs::remove_all(seed_dir, ec);
            fs::create_directories(seed_dir, ec);
            {
                std::ofstream sf(reskin::seed_path(seed_dir.string()), std::ios::binary);
                sf << "installed=classic,atrium,lagoon\nactive=lagoon\nvote=1\n";
            }
            horeyeus::UserConfig scfg;
            CHECK(reskin::consume_seed_file(scfg, seed_dir.string()),
                  "consume_seed_file should read and consume reskins.seed");
            CHECK(!fs::exists(reskin::seed_path(seed_dir.string())),
                  "reskins.seed must be deleted after consumption");
            CHECK(scfg.beta.is_installed("atrium") && scfg.beta.is_installed("lagoon") &&
                      scfg.beta.preset == "lagoon" && scfg.beta.prompted && scfg.beta.vote_consent &&
                      scfg.has_custom_theme && scfg.custom_theme_label == "Sandbar Lagoon",
                  "Seed file should install picks, activate target preset/theme, and mark prompted");
            fs::remove_all(seed_dir, ec);

            CHECK(!reskin::parse_vote_payload("lagoon:classic,lagoon").ok,
                  "Vote without trailing :1 consent must fail");
            CHECK(!reskin::parse_vote_payload("bogus:classic:1").ok,
                  "Vote with unknown favourite id must fail");
            const reskin::VoteRequest vr = reskin::parse_vote_payload("lagoon:classic,walnut:1");
            CHECK(vr.ok && vr.favourite == "lagoon" && vr.picks.size() == 3 && vr.picks[0] == "lagoon",
                  "Valid vote payload should succeed and include favourite in picks");

            CHECK(reskin::build_vote_json("short", "lagoon", {"lagoon"}, "2.0.0").empty(),
                  "Invalid vote_id must return empty JSON");
            const std::string vj = reskin::build_vote_json(
                "0123456789abcdef0123456789abcdef", "lagoon", {"lagoon", "walnut"}, "2.0.0");
            CHECK(vj.find("\"vote_id\":\"0123456789abcdef0123456789abcdef\"") != std::string::npos &&
                      vj.find("\"favourite\":\"lagoon\"") != std::string::npos &&
                      vj.find("\"picks\":[\"lagoon\",\"walnut\"]") != std::string::npos &&
                      vj.find("\"version\":\"2.0.0\"") != std::string::npos,
                  "Vote JSON builder should produce valid JSON payload");
        }

        set_dev(saved_dev.empty() ? nullptr : saved_dev.c_str());
    }

    // ==================== ADDRESS BAR INPUT ====================
    // Shared native address-bar behavior: direct navigation, search shortcuts and unsafe schemes.
    {
        horeyeus::UserConfig cfg;
        for (const auto& [input, expected] : std::vector<std::pair<std::string, std::string>>{
                 {"  ", "perow://home/"}, {"ABOUT:NOTES", "perow://notes/"},
                 {"about:settings", "perow://settings/"}, {"perow://extensions", "perow://extensions/"},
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

#if !defined(_WIN32)
    // ==================== UPDATER PACKAGE APPLY ====================
    // An installed 2.1.0 launcher applies the Linux tar.gz with apply_update_package. HOREYEUS_TEST_PACKAGE
    // (make test-package) is the built one; otherwise a stand-in with the same layout.
    {
        namespace up = horeyeus::updater;
        const fs::path root = horeyeus::platform::temp_root_dir() / ("horeyeus-pkg-test-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
        const fs::path data = root / "data";
        fs::create_directories(data / "app");
        std::ofstream(data / "app" / "perow") << "old";
        std::vector<std::string> files = {"perow", "perow-launcher"};
        const char* built = std::getenv("HOREYEUS_TEST_PACKAGE");
        fs::path package = built ? fs::path(built) : root / "stand-in.tar.gz";
        if (built) {
            files.push_back("goruntime.wasm");
            files.push_back("horeyeus-udp");
        } else {
            fs::create_directories(root / "tree" / "perow-linux" / "assets");
            for (const auto& f : files) std::ofstream(root / "tree" / "perow-linux" / f) << "updated";
            CHECK(up::detail::run_argv({"tar", "-czf", package.string(), "-C", (root / "tree").string(), "perow-linux"},
                                       nullptr, nullptr), "build a stand-in package");
        }
        const fs::path downloaded = root / "download.tar.gz";  // apply may delete what it is given
        fs::copy_file(package, downloaded);
        const up::ReleaseManifest man{up::kHorEyeUsVersion, "https://horeyeus.com/p", up::sha256_file(downloaded), "p.tar.gz"};
        std::string err;
        CHECK(up::apply_update_package(downloaded, man, root / "launcher-dir", data.string(), err), "package applies: " + err);
        for (const auto& f : files) CHECK(fs::is_regular_file(data / "app" / f), "updated app has " + f);
        if (built)
            CHECK(fs::is_regular_file(data / "app" / "horeyeus-base") && fs::is_regular_file(data / "app" / "horeyeus-launcher"),
                  "the package still has the earlier program names, for installed copies");
        CHECK(fs::file_size(data / "app" / "perow") != 3, "old binary replaced");
        CHECK((fs::status(data / "app" / "perow").permissions() & fs::perms::owner_exec) != fs::perms::none,
              "updated browser is executable");
        CHECK(up::resolve_browser_binary(root / "launcher-dir", data.string()) == data / "app" / "perow",
              "the updated binary is the one started");
        CHECK(up::write_installed_version(data.string(), "2.1.0", man.sha256) &&
              up::resolve_browser_binary(root / "launcher-dir", data.string()) == root / "launcher-dir" / "perow",
              "a download older than the installed browser is not started");

        // The public channel still ships the earlier names: such a package applies and its programs are started.
        fs::create_directories(root / "old-tree" / "horeyeus-base-linux");
        for (const char* f : {"horeyeus-base", "horeyeus-launcher"}) std::ofstream(root / "old-tree" / "horeyeus-base-linux" / f) << "older names";
        const fs::path old_package = root / "old.tar.gz";
        CHECK(up::detail::run_argv({"tar", "-czf", old_package.string(), "-C", (root / "old-tree").string(), "horeyeus-base-linux"},
                                   nullptr, nullptr), "build a package with the earlier names");
        const up::ReleaseManifest old_man{up::kHorEyeUsVersion, "https://horeyeus.com/p", up::sha256_file(old_package), "p.tar.gz"};
        CHECK(up::apply_update_package(old_package, old_man, root / "launcher-dir", data.string(), err),
              "a package with the earlier names applies: " + err);
        CHECK(up::resolve_browser_binary(root / "launcher-dir", data.string()) == data / "app" / "horeyeus-base",
              "its browser is the one started");
        fs::create_directories(root / "installed");
        std::ofstream(root / "installed" / "horeyeus-base") << "x";
        CHECK(up::resolve_browser_binary(root / "installed", (root / "no-data").string()) == root / "installed" / "horeyeus-base",
              "an installed copy with the earlier name is found");
        std::ofstream(root / "installed" / "perow") << "x";
        CHECK(up::resolve_browser_binary(root / "installed", (root / "no-data").string()) == root / "installed" / "perow",
              "the new name is looked for first");
        fs::remove_all(root);
    }
#endif

    // ==================== GO PAGES ====================
    // go:// pages (Go compiled to WebAssembly).
    {
        horeyeus::UserConfig cfg;
        CHECK(horeyeus::is_go_url("go://example.org") && horeyeus::is_go_url("GO://example.org") &&
              !horeyeus::is_go_url("https://go.dev") && !horeyeus::is_go_url("go:example.org"), "go:// prefix detection");
        for (const auto& [input, expected] : std::vector<std::pair<std::string, std::string>>{
                 {"go://example.org/app.wasm?v=1#top", "https://example.org/app.wasm?v=1#top"},
                 {"GO://example.org:8443", "https://example.org:8443"},
                 {"go://localhost:8000/app.wasm", "http://localhost:8000/app.wasm"},
                 {"go://127.0.0.1/app.wasm", "http://127.0.0.1/app.wasm"},
                 {"go://[::1]:8000/app.wasm", "http://[::1]:8000/app.wasm"},
                 {"go://localhost.example.org/a", "https://localhost.example.org/a"}}) {
            CHECK(horeyeus::go_target_url(input) == expected, "go:// target of " + input);
            CHECK(horeyeus::normalize_browser_input(input, cfg) == input, "go:// address passes through: " + input);
        }
        for (const std::string input : {"go://", "go:///app.wasm", "go://:80/", "go://localhost@evil.org/",
                 "go://exa mple.org/", "go://example.org/<x>", "go://example.org/a\\b", "go://[::1]evil.org/"}) {
            CHECK(horeyeus::go_target_url(input).empty(), "Invalid go:// address: " + input);
            CHECK(horeyeus::normalize_browser_input(input, cfg) == cfg.search_url_for(horeyeus::url_encode(input)),
                  "Invalid go:// address must become a search: " + input);
        }
        CHECK(horeyeus::go_target_url("https://example.org/").empty(), "Only go:// has a go target");
        CHECK(horeyeus::go_origin("go://Example.org:443/a?b") == "https://example.org" &&
              horeyeus::go_origin("go://localhost:8000/x") == "http://localhost:8000", "Origin of a go:// page");
        const std::string print(43, 'A');
        for (const std::string& input : {"goudp://127.0.0.1:4433/" + print, "goudp://[::1]:1/" + print}) {
            CHECK(horeyeus::normalize_browser_input(input, cfg) == input, "goudp:// address passes through: " + input);
        }
        for (const std::string& input : {std::string("goudp://"), "goudp://host/" + print, std::string("goudp://host:1/"),
                 "goudp://a@host:1/" + print, "goudp://host:1/" + print + "?x", "goudp://host:x/" + print}) {
            CHECK(horeyeus::normalize_browser_input(input, cfg) == cfg.search_url_for(horeyeus::url_encode(input)),
                  "Invalid goudp:// address must become a search: " + input);
        }
    }

    // ==================== GOUDP HELPER LINES AND COMMANDS ====================
    // goudp:// helper lines and page commands (shared by the Linux, macOS and Windows ports).
    {
        using horeyeus::go_udp_filter_line;
        using horeyeus::go_udp_command_for;
        auto id = go_udp_filter_line("ID QUJD+/=");
        CHECK(id && id->kind == "ID" && id->value == "QUJD+/=" && !id->fatal, "goudp ID line passes");
        CHECK(!go_udp_filter_line("APP not base64!"), "goudp APP with non-base64 is dropped");
        CHECK(!go_udp_filter_line("EVAL alert(1)") && !go_udp_filter_line(""), "unknown goudp lines are dropped");
        auto st = go_udp_filter_line("STATE disconnected bad\x01thing\r");
        CHECK(st && st->kind == "STATE" && st->value == "disconnected bad thing", "goudp STATE is cleaned");
        auto err = go_udp_filter_line("ERR wrong server key");
        CHECK(err && err->fatal, "goudp ERR is fatal");
        CHECK(go_udp_command_for("ready", 0) == "READY", "goudp ready");
        CHECK(go_udp_command_for("send aGk=", 0) == "MSG aGk=\n", "goudp send -> MSG");
        CHECK(go_udp_command_for("save aGk=", 0) == "SAVE aGk=\n", "goudp save -> SAVE");
        CHECK(go_udp_command_for("send a\nSAVE x", 0).empty(), "goudp send cannot inject a second line");
        CHECK(go_udp_command_for("send ", 0).empty() && go_udp_command_for("exec x", 0).empty(), "goudp junk is dropped");
        CHECK(go_udp_command_for("send " + std::string(87401, 'A'), 0).empty(), "goudp MSG over 64 KiB is dropped");
        CHECK(!go_udp_command_for("save " + std::string(1400000, 'A'), 0).empty(), "goudp SAVE up to 1 MiB passes");
        CHECK(go_udp_command_for("send aGk=", horeyeus::kGoUdpMaxQueued + 1).empty(), "goudp queue limit");
        CHECK(go_udp_command_for("dgram aGk=", 0) == "DGRAM aGk=\n", "goudp dgram -> DGRAM (call media)");
        CHECK(go_udp_command_for("dgram " + std::string(1540, 'A'), 0).empty(), "goudp dgram size limit");
        CHECK(go_udp_command_for("dgram a\nMSG x", 0).empty(), "goudp dgram rejects newlines");
        CHECK(horeyeus::go_udp_filter_line("DGRAM aGk=").has_value(), "goudp DGRAM line reaches the page");
        CHECK(!horeyeus::go_udp_filter_line("DGRAM not base64!").has_value(), "goudp DGRAM must be base64");
        CHECK(horeyeus::go_udp_js_escape("a'b\\c\n") == "a\\'b\\\\c ", "goudp JS escaping");
    }

    // ==================== HISTORY SUGGESTIONS ====================
    // Address-bar recommendations from history.
    {
        using horeyeus::suggest_from_history;
        const std::vector<std::string> h = {
            "https://www.github.com/foo", "https://news.ycombinator.com/", "perow://settings/",
            "https://docs.github.com/en/get-started", "http://example.org/git-guide", "https://www.github.com/foo",
            "about:blank", "goudp://127.0.0.1:1/AAAA", "https://gitlab.com/"};
        auto r = suggest_from_history(h, "git");
        CHECK(r.size() == 4, "history suggest: four http(s) matches for 'git' (got " + std::to_string(r.size()) + ")");
        CHECK(!r.empty() && r[0] == "https://www.github.com/foo", "history suggest: prefix + most visited first");
        CHECK(r.size() > 1 && r[1] == "https://gitlab.com/", "history suggest: other prefix match second");
        CHECK(r.size() == 4 && r[2] == "http://example.org/git-guide" && r[3] == "https://docs.github.com/en/get-started",
              "history suggest: equal word-start matches, newer first");
        auto sub = suggest_from_history({"https://a.org/legit", "https://b.org/x-git"}, "git");
        CHECK(sub.size() == 2 && sub[0] == "https://b.org/x-git", "history suggest: word start beats substring");
        CHECK(std::find(r.begin(), r.end(), "goudp://127.0.0.1:1/AAAA") == r.end(), "history suggest: only http(s)");
        CHECK(suggest_from_history(h, "  ").empty() && suggest_from_history(h, "zzz").empty(), "history suggest: no junk");
        CHECK(suggest_from_history(h, "HTTPS://WWW.GitHub").size() == 2 && suggest_from_history(h, "HTTPS://WWW.GitHub")[0] == "https://www.github.com/foo", "history suggest: scheme/www/case ignored");
        CHECK(suggest_from_history(h, "g", 2).size() == 2, "history suggest: limit");
    }

    // ==================== SIMILAR SEARCHES AND COMBINED LIST ====================
    // Similar searches and the combined address-bar list.
    {
        using namespace horeyeus;
        CHECK(search_query_from_url("https://duckduckgo.com/?q=rust+async%20book&ia=web") == "rust async book", "search query: duckduckgo + decoding");
        CHECK(search_query_from_url("https://www.startpage.com/sp/search?query=Linux%20Mint") == "Linux Mint", "search query: startpage keeps case");
        CHECK(search_query_from_url("https://en.wikipedia.org/w/index.php?search=Ada+Lovelace") == "Ada Lovelace", "search query: wikipedia");
        CHECK(search_query_from_url("https://scholar.google.com/scholar?q=quic") == "quic", "search query: scholar");
        CHECK(search_query_from_url("https://www.google.de/search?client=x&q=wetter") == "wetter", "search query: google any tld");
        CHECK(search_query_from_url("https://example.com/?q=nope").empty() && search_query_from_url("https://notduckduckgo.com/?q=x").empty(),
              "search query: other sites ignored");
        CHECK(search_query_from_url("https://duckduckgo.com/?q=%0a%0d").empty(), "search query: control characters dropped");
        const std::vector<std::string> h = {
            "https://duckduckgo.com/?q=rust+async+book", "https://github.com/rust-lang/rust",
            "https://search.brave.com/search?q=rust+borrow+checker", "https://duckduckgo.com/?q=python+async",
            "https://duckduckgo.com/?q=Rust+async+book", "https://duckduckgo.com/?q=gardening+tips",
            "https://www.rust-lang.org/learn"};
        auto s = suggest_searches(h, "rust");
        CHECK(s.size() == 2 && s[0] == "Rust async book" && s[1] == "rust borrow checker",
              "similar searches: prefix matches, repeated + newest spelling first");
        auto s2 = suggest_searches(h, "async");
        CHECK(s2.size() == 2, "similar searches: shared word matches (got " + std::to_string(s2.size()) + ")");
        {
            auto same = suggest_searches(h, "rust async book");
            bool repeated = false;
            for (const auto& x : same) if (suggest_lower(x) == "rust async book") repeated = true;
            CHECK(!repeated && same.size() == 2, "similar searches: exact typed search not repeated");
        }
        CHECK(suggest_searches(h, "zzz").empty() && suggest_searches(h, " ").empty(), "similar searches: no junk");
        auto a = suggest_for_address_bar(h, "rust", 8);
        size_t sites = 0, searches = 0;
        for (const auto& x : a) (x.search ? searches : sites)++;
        CHECK(sites == 2 && searches == 2, "address bar: visited sites + similar searches (sites " + std::to_string(sites) +
              ", searches " + std::to_string(searches) + ")");
        CHECK(!a.empty() && !a[0].search && a.back().search, "address bar: sites first, searches after");
        bool no_results_pages = true;
        for (const auto& x : a) if (!x.search && !search_query_from_url(x.value).empty()) no_results_pages = false;
        CHECK(no_results_pages, "address bar: search-result pages shown as searches, not as sites");
        CHECK(suggest_for_address_bar(h, "r", 3).size() == 3, "address bar: limit");
    }

    // ==================== SCREENSHOT FILE NAMES ====================
    {
        std::tm t{};
        t.tm_year = 126; t.tm_mon = 11; t.tm_mday = 5; t.tm_hour = 9; t.tm_min = 7; t.tm_sec = 3;
        CHECK(horeyeus::port::screenshot_file_name("https://Sub.Example.com:8443/a/b?q=1", t) == "PEROW-sub.example.com-20261205-090703.png",
              "screenshot name: lower-case host, no port or path, local time stamp");
        CHECK(horeyeus::port::screenshot_file_name("perow://home/", t) == "PEROW-page-20261205-090703.png", "screenshot name: internal page falls back to \"page\"");
        CHECK(horeyeus::port::screenshot_file_name("https://[::1]/x", t).find('[') == std::string::npos &&
              horeyeus::port::screenshot_file_name("https://[::1]/x", t).find(':') == std::string::npos, "screenshot name: no brackets or colons");
        const std::string odd = horeyeus::port::screenshot_file_name("https://a..b/../../x", t);
        CHECK(odd.find('/') == std::string::npos && odd.find("..") == std::string::npos, "screenshot name: no path tricks (" + odd + ")");
        CHECK(horeyeus::port::screenshot_file_name("https://" + std::string(300, 'a') + ".com/", t).size() < 100, "screenshot name: long hosts are cut");
        CHECK(horeyeus::port::screenshot_blocked_for("perow://passwords/") && horeyeus::port::screenshot_blocked_for("perow://passkeys/") &&
              !horeyeus::port::screenshot_blocked_for("https://example.com/"), "screenshot: password and passkey pages are blocked");
        const auto* shot = horeyeus::keybinds::find_action("screenshot");
        const auto* shot_full = horeyeus::keybinds::find_action("screenshot_full");
        const auto* later = horeyeus::keybinds::find_action("read_later");
        CHECK(shot && shot_full && later && shot->defaults[0] == "ctrl+shift+s" && shot_full->defaults[0] == "ctrl+alt+s" && later->defaults[0] == "ctrl+shift+d",
              "screenshot and read-later actions exist with their default keys");
    }

    // ==================== READING LIST ====================
    {
        using horeyeus::ReadingList;
        const fs::path dir = test_tmp_path("horeyeus_test_reading_list");
        std::error_code ec;
        fs::remove_all(dir, ec);
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().empty(), "reading list: starts empty");
            CHECK(rl.add("https://example.com/a", "First", 1000) == ReadingList::AddResult::Added, "reading list: add");
            CHECK(rl.add("https://example.com/a", "Again", 2000) == ReadingList::AddResult::Already && rl.items().size() == 1, "reading list: same URL is not added twice");
            CHECK(rl.add("javascript:alert(1)", "x") == ReadingList::AddResult::Rejected &&
                  rl.add("file:///etc/passwd", "x") == ReadingList::AddResult::Rejected &&
                  rl.add("perow://home/", "x") == ReadingList::AddResult::Rejected &&
                  rl.add("https://a b.com/", "x") == ReadingList::AddResult::Rejected &&
                  rl.add("https://", "x") == ReadingList::AddResult::Rejected, "reading list: only plain http and https URLs");
            rl.add("http://example.org/b", "Second\twith\ttabs\nand newline", 3000);
            CHECK(rl.items().size() == 2 && rl.items()[0].url == "http://example.org/b", "reading list: newest first");
            CHECK(rl.items()[0].title == "Second with tabs and newline", "reading list: tabs and line breaks in a title become spaces");
            CHECK(rl.unread_count() == 2 && rl.toggle_read("https://example.com/a") && rl.unread_count() == 1 && rl.items()[1].read, "reading list: toggle read");
            CHECK(!rl.toggle_read("https://nope.example/") && !rl.remove("https://nope.example/"), "reading list: unknown URL is a no-op");
            rl.add("https://example.net/", "", 4000);
            CHECK(rl.items()[0].title == "https://example.net/", "reading list: empty title falls back to the URL");
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 3 && rl.items()[2].url == "https://example.com/a" && rl.items()[2].read && rl.items()[2].added == 1000,
                  "reading list: survives a restart (order, read flag, time)");
            CHECK(rl.remove("http://example.org/b") && rl.items().size() == 2, "reading list: remove");
            CHECK(!fs::exists(rl.file_path().string() + ".tmp"), "reading list: no temporary file is left behind");
        }
        {   // a damaged file costs the bad lines only
            std::ofstream(dir / "reading_list.tsv")
                << "garbage line without tabs\n"
                << "https://ok.example/one\tGood one\t1700000000\t0\n"
                << "javascript:alert(1)\tBad scheme\t1700000000\t0\n"
                << "https://ok.example/two\tBad time\tabc\t0\n"
                << "https://ok.example/three\tBad flag\t1700000000\t7\n"
                << "https://ok.example/one\tDuplicate\t1700000001\t1\n"
                << "https://ok.example/four\tCRLF line\t1700000002\t1\r\n"
                << "\n";
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 2 && rl.items()[0].url == "https://ok.example/one" && rl.items()[1].url == "https://ok.example/four" && rl.items()[1].read,
                  "reading list: corrupt lines are skipped, the rest is kept");
        }
        {   // cap: a full list drops its oldest read item, and refuses when everything is unread
            ReadingList rl;
            fs::remove_all(dir, ec);
            rl.init(dir.string());
            for (size_t i = 0; i < ReadingList::kMaxItems; ++i) rl.add("https://cap.example/" + std::to_string(i), "t", 100 + static_cast<long long>(i));
            CHECK(rl.items().size() == ReadingList::kMaxItems, "reading list: holds 500 items");
            CHECK(rl.add("https://cap.example/extra", "t") == ReadingList::AddResult::Full && rl.items().size() == ReadingList::kMaxItems, "reading list: full of unread items refuses a new one");
            rl.set_read("https://cap.example/7", true);
            CHECK(rl.add("https://cap.example/extra", "t") == ReadingList::AddResult::Added && rl.items().size() == ReadingList::kMaxItems && !rl.contains("https://cap.example/7"),
                  "reading list: a full list drops its oldest read item");
        }
        {
            std::string long_title(1000, 'e');
            long_title += "\xC3\xA9";
            CHECK(ReadingList::clean_title(long_title).size() <= ReadingList::kMaxTitle, "reading list: long titles are cut");
            const std::string cut = ReadingList::clean_title(std::string(299, 'a') + "\xC3\xA9\xC3\xA9");
            CHECK(cut.size() == 299, "reading list: titles are cut on a character boundary");
            CHECK(horeyeus::reading_age_text(1000, 990) == "just now" && horeyeus::reading_age_text(10000, 10000 - 60) == "1 minute ago" &&
                  horeyeus::reading_age_text(1000000, 1000000 - 3 * 86400) == "3 days ago" && horeyeus::reading_age_text(100, 5000) == "just now",
                  "reading list: age text");
        }
        {   // the page
            horeyeus::UserConfig cfg;
            ReadingList rl;
            fs::remove_all(dir, ec);
            rl.init(dir.string());
            const std::string empty = horeyeus::build_reading_page_html(rl, cfg, 5000);
            CHECK(empty.find("<p class=\"empty-title\">Nothing saved yet</p><p class=\"muted\">Press " + horeyeus::shortcut_kbd("Ctrl+Shift+D") + " on a page to save it here.</p>") != std::string::npos, "reading page: empty state text");
            rl.add("https://example.com/a?x=1&y=2", "<script>alert(1)</script> \"quoted\"", 1000);
            rl.add("https://example.org/b", "Newer unread", 2000);
            rl.add("https://example.net/c", "Old read", 500);
            rl.set_read("https://example.net/c", true);
            const std::string html = horeyeus::build_reading_page_html(rl, cfg, 2000 + 3 * 86400);
            CHECK(html.find("<script>alert(1)</script>") == std::string::npos && html.find("&lt;script&gt;alert(1)&lt;/script&gt;") != std::string::npos,
                  "reading page: titles are HTML-escaped");
            CHECK(html.find("x=1&amp;y=2") != std::string::npos, "reading page: URLs are escaped in attributes");
            const size_t unread_pos = html.find("Newer unread"), read_pos = html.find("Old read");
            CHECK(unread_pos != std::string::npos && read_pos != std::string::npos && unread_pos < read_pos, "reading page: unread items come first");
            CHECK(html.find("added 3 days ago") != std::string::npos && html.find(">Read again</button>") != std::string::npos && html.find(">Done</button>") != std::string::npos &&
                  html.find("reading_toggle:") != std::string::npos && html.find("reading_remove:") != std::string::npos && html.find("reading-search") != std::string::npos,
                  "reading page: buttons, filter and age text");
            CHECK(html.find("Nothing saved yet") == std::string::npos, "reading page: no empty text when there are items");
        }
        {
            CHECK(horeyeus::normalize_browser_input("about:reading", horeyeus::UserConfig{}) == "perow://reading/", "about:reading opens the reading list");
        }
        fs::remove_all(dir, ec);
    }

    // ==================== COMBINED SUGGESTIONS ====================
    // Combined suggestions: past searches, pages, bookmarks, recommended (one ranking rule, see history_suggest.hpp).
    {
        using namespace horeyeus;
        const std::vector<std::string> h = {  // oldest first
            "https://duckduckgo.com/?q=rust+async+book", "https://www.rust-lang.org/learn", "https://example.org/learn-rust",
            "https://duckduckgo.com/?q=trust+issues", "https://duckduckgo.com/?q=gardening+tips",
            "https://search.brave.com/search?q=rust+borrow+checker", "https://example.com/trusted", "goudp://x/AAAA",
            "https://duckduckgo.com/?q=rust+async+book"};
        const std::vector<SuggestBookmark> bm = {{"https://crates.io/", "Rust crates"}, {"https://example.net/x", "Cooking"}};
        auto kinds = [](const std::vector<Suggestion>& v) {
            std::string k;
            for (const auto& s : v) k += s.kind == SuggestKind::Past ? 'S' : s.kind == SuggestKind::Page ? 'P'
                                         : s.kind == SuggestKind::Bookmark ? 'B' : 'R';
            return k;
        };
        auto r = suggest_combined(h, bm, "rust");
        CHECK(kinds(r) == "SSPBPSP", "combined: one list, best rank first, then past < page < bookmark (" + kinds(r) + ")");
        CHECK(r.size() >= 3 && r[0].value == "rust async book" && r[1].value == "rust borrow checker",
              "combined: prefix past searches first, most recent first (got " + (r.empty() ? std::string("none") : r[0].value) + ")");
        CHECK(r.size() >= 6 && r[5].value == "trust issues", "combined: substring past search after the better-ranked rows");
        bool has_bm = false, has_page_prefix = false;
        for (const auto& s : r) {
            if (s.kind == SuggestKind::Bookmark && s.value == "https://crates.io/") has_bm = true;
            if (s.kind == SuggestKind::Page && s.value == "https://www.rust-lang.org/learn") has_page_prefix = true;
        }
        CHECK(has_bm && has_page_prefix, "combined: bookmarks and visited pages included");
        size_t first_page = 99;
        for (size_t i = 0; i < r.size(); ++i) if (r[i].kind == SuggestKind::Page) { first_page = i; break; }
        CHECK(first_page != 99 && r[first_page].value == "https://www.rust-lang.org/learn",
              "combined: page prefix match before word-start/substring page matches");
        CHECK(r.size() <= 8, "combined: at most 8 rows");
        bool rec_shown = false;
        for (const auto& s : r) if (s.kind == SuggestKind::Recommended) rec_shown = true;
        CHECK(!rec_shown, "combined: no recommended rows when no starter matches the text");
        CHECK([&] { for (const auto& s : suggest_combined(h, bm, "rust async book")) if (s.kind == SuggestKind::Past && s.value == "rust async book") return false; return true; }(),
              "combined: the exact typed search is not repeated");
        CHECK(suggest_combined(h, bm, "cook").size() == 1 && suggest_combined(h, bm, "cook")[0].kind == SuggestKind::Bookmark &&
                  suggest_combined(h, bm, "cook")[0].value == "https://example.net/x",
              "combined: bookmark matched by title");
        CHECK(suggest_combined(h, bm, "https://www.crates")[0].value == "https://crates.io/", "combined: scheme/www ignored for addresses");
        CHECK(suggest_combined(h, bm, "WEATHER").size() == 1 && suggest_combined(h, bm, "WEATHER")[0].kind == SuggestKind::Recommended &&
                  suggest_combined(h, bm, "WEATHER")[0].value == "weather today",
              "combined: recommended search shown when it is the only match");
        auto fallback = suggest_combined(h, bm, "qqzz");
        CHECK(fallback.size() == 6 && kinds(fallback) == "RRRRRR", "combined: starter list when nothing matches at all");
        CHECK(suggest_combined(h, bm, "qqzz.example").empty() && suggest_combined(h, bm, "  ").empty() &&
                  suggest_combined(h, bm, "qqzz wwxx").empty(),
              "combined: no starters for addresses, multi-word searches or empty input");
        CHECK(suggest_combined(h, bm, std::string(300, 'a')).empty(), "combined: oversized input ignored");
        // Cap of 8 with many matches of every kind.
        std::vector<std::string> many;
        for (int i = 0; i < 20; ++i) many.push_back("https://duckduckgo.com/?q=alpha+" + std::to_string(i));
        for (int i = 0; i < 20; ++i) many.push_back("https://site" + std::to_string(i) + ".org/alpha");
        std::vector<SuggestBookmark> mbm;
        for (int i = 0; i < 20; ++i) mbm.push_back({"https://b" + std::to_string(i) + ".org/", "alpha " + std::to_string(i)});
        auto capped = suggest_combined(many, mbm, "alpha");
        CHECK(capped.size() == 8 && kinds(capped) == "SSSSBBBP", "combined: cap of 8, per-kind limits 4/4/3/2 on the first pass (" + kinds(capped) + ")");
        // Recommended starters are mixed in, only slightly below the user's own data.
        {
            const std::vector<std::string> wh = {"https://example.org/news/world-clock", "https://duckduckgo.com/?q=world+cup"};
            auto w = suggest_combined(wh, {}, "world");
            CHECK(kinds(w) == "SRP" && w[0].value == "world cup" && w[1].value == "world clock",
                  "combined: same rank, past search beats recommended (" + kinds(w) + ")");
            CHECK(w.size() == 3 && w[2].value == "https://example.org/news/world-clock",
                  "combined: better-ranked recommended beats worse-ranked history page");
            auto w2 = suggest_combined({"https://world.example.org/"}, {}, "world");
            CHECK(kinds(w2) == "PR", "combined: same rank, page beats recommended (" + kinds(w2) + ")");
            auto w3 = suggest_combined({"https://duckduckgo.com/?q=reclock+tips"}, {}, "clock");
            CHECK(kinds(w3) == "RS" && w3[0].value == "world clock",
                  "combined: recommended word-start match beats a substring past search (" + kinds(w3) + ")");
        }
        CHECK(capped[0].value == "alpha 19", "combined: most recent past search first");
        // Unused share goes to the next kinds.
        auto only_pages = suggest_combined({"https://a.org/zeta1", "https://a.org/zeta2", "https://a.org/zeta3", "https://a.org/zeta4",
                                            "https://a.org/zeta5", "https://a.org/zeta6", "https://a.org/zeta7", "https://a.org/zeta8",
                                            "https://a.org/zeta9"}, {}, "a.org");
        CHECK(only_pages.size() == 8, "combined: unused share goes to other kinds");
        // Only local data: entries come from history and bookmarks, the recommended list is fixed and local.
        auto ents = suggest_entries(h, bm);
        size_t nrec = 0;
        for (const auto& e : ents) if (e.kind == SuggestKind::Recommended) ++nrec;
        CHECK(nrec == suggest_recommended_queries().size() && nrec == 6, "combined: six built-in starter searches");
        bool only_web = true;
        for (const auto& e : ents) if (e.value.find("goudp://") != std::string::npos) only_web = false;
        CHECK(only_web, "combined: only http(s) pages are suggested");
    }

    // Live search suggestions (web_suggest.hpp): parser, provider address, when to ask, merge. No network here.
    {
        using namespace horeyeus;
        auto p = parse_opensearch_suggestions(R"(["youtub",["youtube","youtube music","youtube kids"]])", 8);
        CHECK(p.size() == 3 && p[0] == "youtube" && p[2] == "youtube kids", "websug: OpenSearch list is parsed");
        p = parse_opensearch_suggestions("  [ \"a\" , [ \"x\" , \"y\" ] , [\"\"], [\"https://e.org\"] ]", 8);
        CHECK(p.size() == 2 && p[1] == "y", "websug: whitespace and the extra Wikipedia lists are accepted");
        p = parse_opensearch_suggestions(R"(["q",["a \"b\" c","back\\slash","sl\/ash"]])", 8);
        CHECK(p.size() == 3 && p[0] == "a \"b\" c" && p[1] == "back\\slash" && p[2] == "sl/ash", "websug: string escapes are decoded");
        p = parse_opensearch_suggestions(R"(["q",["caf\u00e9","\u20ac uro","\ud83d\ude00 smile"]])", 8);
        CHECK(p.size() == 3 && p[0] == "caf\xC3\xA9" && p[1] == "\xE2\x82\xAC uro" && p[2] == "\xF0\x9F\x98\x80 smile",
              "websug: \\uXXXX (with surrogate pairs) becomes UTF-8");
        CHECK(parse_opensearch_suggestions("", 8).empty() && parse_opensearch_suggestions("<html>", 8).empty() &&
              parse_opensearch_suggestions(R"(["q",["a","b")", 8).empty() && parse_opensearch_suggestions(R"(["q",["a",5]])", 8).empty() &&
              parse_opensearch_suggestions(R"({"q":["a"]})", 8).empty() && parse_opensearch_suggestions(R"(["q",["a\x"]])", 8).empty() &&
              parse_opensearch_suggestions(R"(["q",["\ud83d"]])", 8).empty() && parse_opensearch_suggestions(R"(["q",[]])", 8).empty() &&
              parse_opensearch_suggestions(R"(["q","a"])", 8).empty(),
              "websug: malformed answers give no rows");
        p = parse_opensearch_suggestions("[\"q\",[\"ok\",\"" + std::string(201, 'x') + "\",\"\",\"tab\\there\",\"" + std::string(200, 'y') + "\"]]", 8);
        CHECK(p.size() == 2 && p[0] == "ok" && p[1].size() == 200, "websug: empty, oversized and control-character entries are dropped");
        p = parse_opensearch_suggestions(R"(["q",["1","2","3","4","5"]])", 3);
        CHECK(p.size() == 3, "websug: parser keeps at most max rows");
        CHECK(parse_opensearch_suggestions("[\"q\",[\"" + std::string(70000, 'a') + "\"]]", 8).empty(), "websug: oversized body is refused");

        CHECK(web_suggest_url("ddg", "a%20b") == "https://duckduckgo.com/ac/?type=list&q=a%20b", "websug: DuckDuckGo address");
        CHECK(web_suggest_url("startpage", "x") == "https://duckduckgo.com/ac/?type=list&q=x" &&
              web_suggest_url("scholar", "x") == "https://duckduckgo.com/ac/?type=list&q=x" &&
              web_suggest_url("something-else", "x") == "https://duckduckgo.com/ac/?type=list&q=x",
              "websug: Startpage, Scholar and unknown engines use DuckDuckGo");
        CHECK(web_suggest_url("brave", "x") == "https://search.brave.com/api/suggest?q=x", "websug: Brave address");
        CHECK(web_suggest_url("wikipedia", "x") == "https://en.wikipedia.org/w/api.php?action=opensearch&limit=8&search=x" &&
              web_suggest_url("wiki", "x") == web_suggest_url("wikipedia", "x"), "websug: Wikipedia address");

        UserConfig wc;
        CHECK(wc.web_suggestions_enabled, "web_suggestions_enabled defaults to on");
        CHECK(web_suggest_wanted(wc, "youtub") && web_suggest_wanted(wc, "  Rust async "), "websug: asked for ordinary typed text");
        CHECK(!web_suggest_wanted(wc, "y") && !web_suggest_wanted(wc, "   ") && !web_suggest_wanted(wc, std::string(257, 'a')),
              "websug: not asked for under 2 or over 256 bytes");
        CHECK(!web_suggest_wanted(wc, "perow://settings") && !web_suggest_wanted(wc, "goudp://host/room") &&
              !web_suggest_wanted(wc, "go://x") && !web_suggest_wanted(wc, "file:///etc/hosts") && !web_suggest_wanted(wc, "about:blank") &&
              !web_suggest_wanted(wc, "PEROW://home"),
              "websug: the browser's own schemes are never sent");
        CHECK(!web_suggest_wanted(wc, "?w cats") && !web_suggest_wanted(wc, "?s cats") && !web_suggest_wanted(wc, "?b cats"),
              "websug: ?w / ?s / ?b prefixes are never sent");
        UserConfig tor_on;
        tor_on.tor_whole_browser = true;
        CHECK(tor_on.web_suggestions_enabled && !web_suggest_wanted(tor_on, "youtub"), "websug: Tor mode on + setting on => never asked");
        CHECK(!web_suggest_wanted(wc, "youtub", true), "websug: a Tor tab never asks either");
        UserConfig off;
        off.web_suggestions_enabled = false;
        CHECK(!web_suggest_wanted(off, "youtub"), "websug: setting off => never asked");
        UserConfig own;
        own.search_engine = "custom";
        CHECK(!web_suggest_wanted(own, "youtub"), "websug: a custom search address => never sent to another provider");
        CHECK(build_home_page_html(BookmarkManager(), own).find("const WEB_SUG=false;") != std::string::npos, "websug: the start page does not ask with a custom search address");
        {
            const fs::path dir = horeyeus::platform::temp_root_dir() / ("horeyeus-websug-test-" + UserConfig::new_bridge_token().substr(0, 12));
            std::error_code wec;
            fs::create_directories(dir, wec);
            const std::string ini = (dir / "config.ini").string();
            off.save(ini);
            UserConfig back;
            back.load(ini);
            CHECK(!back.web_suggestions_enabled, "web_suggestions_enabled=off survives save/load");
            wc.save(ini);
            UserConfig back_on;
            back_on.web_suggestions_enabled = false;
            back_on.load(ini);
            CHECK(back_on.web_suggestions_enabled, "web_suggestions_enabled=on survives save/load");
            fs::remove_all(dir, wec);
        }
        const std::string settings_html = build_settings_page_html(wc, ExtensionsManager());
        CHECK(settings_html.find("cfg_websug") != std::string::npos && settings_html.find("Live search suggestions") != std::string::npos &&
              settings_html.find("Off while Tor mode is on.") != std::string::npos,
              "Settings offer the Live search suggestions switch with its Tor note");

        const std::vector<Suggestion> starters = {{SuggestKind::Recommended, "weather today", "weather today"},
                                                  {SuggestKind::Recommended, "latest news", "latest news"}};
        auto m = suggest_merge_web(starters, {"youtube", "youtube music"}, "youtub");
        CHECK(m.size() == 2 && m[0].kind == SuggestKind::Recommended && m[0].label == "youtube" && m[0].value == "youtube" &&
              m[1].value == "youtube music", "websug merge: starters are dropped when web rows exist");
        m = suggest_merge_web(starters, {}, "youtub");
        CHECK(m.size() == 2 && m[0].value == "weather today", "websug merge: unchanged with no web rows");
        m = suggest_merge_web(starters, {"YouTub", " youtub "}, "youtub");
        CHECK(m.size() == 2 && m[0].value == "weather today", "websug merge: unchanged when every web row is the typed text");
        std::vector<Suggestion> local;
        for (int i = 0; i < 6; ++i) local.push_back({i % 2 ? SuggestKind::Page : SuggestKind::Past, "local " + std::to_string(i), "local " + std::to_string(i)});
        local.push_back({SuggestKind::Bookmark, "Rust Book", "https://doc.rust-lang.org/book/"});
        local.push_back({SuggestKind::Recommended, "world clock", "world clock"});
        m = suggest_merge_web(local, {"w1", "RUST", "Local 1", "w1", "rust", "w2", "w3", "w4", "w5", "w6"}, "rust");
        bool order_ok = m.size() == 8;
        for (size_t i = 0; order_ok && i < 4; ++i) order_ok = m[i].value == "local " + std::to_string(i) && m[i].kind != SuggestKind::Recommended;
        CHECK(order_ok, "websug merge: local rows first, at most 4, 8 rows in all");
        CHECK(m.size() == 8 && m[4].value == "w1" && m[5].value == "w2" && m[6].value == "w3" && m[7].value == "w4",
              "websug merge: typed text and duplicates (also of local rows) are skipped");
        m = suggest_merge_web({{SuggestKind::Bookmark, "YouTube", "https://www.youtube.com/"}}, {"youtube", "youtube music"}, "youtub");
        CHECK(m.size() == 2 && m[0].kind == SuggestKind::Bookmark && m[1].value == "youtube music", "websug merge: a web row equal to a local label is skipped");
        m = suggest_merge_web(local, {"a", "b", "c"}, "rust", 5);
        CHECK(m.size() == 5 && m[4].value == "a", "websug merge: max is respected");

        const std::string reply = home_web_suggest_reply_js("you\"tub", {"a</script>", "b"});
        CHECK(reply.find("</script>") == std::string::npos && reply.find("window.hyWebSug(\"you\\\"tub\",[") != std::string::npos,
              "websug: the start page answer is an escaped JS call");
        UserConfig hc;
        const std::string home_on = build_home_page_html(BookmarkManager(), hc);
        CHECK(home_on.find("const WEB_SUG=true;") != std::string::npos && home_on.find("post('websug:'") != std::string::npos &&
              home_on.find("window.hyWebSug=") != std::string::npos, "websug: the start page asks through the bridge");
        hc.tor_whole_browser = true;
        CHECK(build_home_page_html(BookmarkManager(), hc).find("const WEB_SUG=false;") != std::string::npos, "websug: the start page does not ask in Tor mode");
        hc.tor_whole_browser = false;
        hc.web_suggestions_enabled = false;
        CHECK(build_home_page_html(BookmarkManager(), hc).find("const WEB_SUG=false;") != std::string::npos, "websug: the start page does not ask when the setting is off");
    }

    // ==================== START PAGE SUGGESTION DROPDOWN ====================
    // Start page: suggestion dropdown and embedded data in the classic and beta layouts.
    {
        horeyeus::UserConfig sc;
        horeyeus::BookmarkManager sbm;
        horeyeus::PrivacyManager spm;
        spm.init_directories((tmp_root / "perow-test-suggest").string());
        spm.record_history("https://duckduckgo.com/?q=rust+async+book");
        spm.record_history("https://example.org/<script>alert(1)</script>");
        for (const char* layout : {"classic", "desk", "stage", "shelf", "board", "rail"}) {
            sc.beta.set(horeyeus::beta::kHome, layout);
            const std::string html = horeyeus::build_home_page_html(sbm, sc, &spm);
            CHECK(html.find("role=\"listbox\"") != std::string::npos && html.find("id=\"q-sugg\"") != std::string::npos &&
                      html.find("const SUGGEST_DATA=[") != std::string::npos && html.find("function suggest(") != std::string::npos &&
                      html.find("id=\"q\"") != std::string::npos && html.find("onsubmit=\"return goSearch();\"") != std::string::npos,
                  std::string("start page suggestion listbox + data on the ") + layout + " layout");
            CHECK(html.find("\"v\":\"rust async book\",\"t\":\"past\"") != std::string::npos, std::string("past search embedded on ") + layout);
            CHECK(html.find("example.org/<script>") == std::string::npos && html.find("\"t\":\"rec\"") != std::string::npos,
                  std::string("embedded suggestion data escaped, starters present on ") + layout);
        }
        const std::string empty_html = horeyeus::build_home_page_html(sbm, sc);
        CHECK(empty_html.find("const SUGGEST_DATA=[") != std::string::npos, "start page suggestion data exists without history");
    }

    // ==================== START PAGE DRIFTLINE PANEL ====================
    // Start page: Driftline button and panel in every home layout.
    {
        horeyeus::UserConfig hc;
        horeyeus::BookmarkManager hbm;
        for (const char* layout : {"classic", "desk", "stage", "shelf", "board", "rail"}) {
            hc.beta.set(horeyeus::beta::kHome, layout);
            const std::string html = horeyeus::build_home_page_html(hbm, hc);
            CHECK(html.find("Driftline chat") != std::string::npos && html.find("id=\"driftline\"") != std::string::npos &&
                      html.find("function openDriftline") != std::string::npos,
                  std::string("Driftline button and panel on the ") + layout + " start page");
        }
    }

    // ==================== GOUDP DIRECT CHAT LINKS ====================
    // goudp:// "#dm=<chat name>" links (direct chats from Driftline profiles).
    {
        const std::string base = "goudp://203.0.113.5:20001/" + std::string(43, 'A');
        CHECK(horeyeus::is_valid_goudp_url(base + "#dm=alice.b_1-x"), "goudp #dm link is valid");
        CHECK(horeyeus::goudp_dm(base + "#dm=alice") == "alice" && horeyeus::goudp_base(base + "#dm=alice") == base,
              "goudp #dm split");
        for (const std::string& bad : {base + "#dm=", base + "#dm=Alice", base + "#dm=a b", base + "#x=alice",
                                       base + "#dm=" + std::string(33, 'a'), base + "#dm=a'b"}) {
            CHECK(!horeyeus::is_valid_goudp_url(bad), "invalid goudp fragment rejected: " + bad);
        }
        CHECK(horeyeus::goudp_dm(base).empty() && horeyeus::goudp_base(base) == base, "goudp without #dm");
        horeyeus::UserConfig dcfg;
        CHECK(horeyeus::normalize_browser_input(base + "#dm=alice", dcfg) == base + "#dm=alice", "#dm link passes the address bar");
    }

    // ==================== MASCOT OUTLINE ====================
    {
        CHECK(horeyeus::art::svg("outline/mascot", false).find("\" stroke-linecap") != std::string::npos,
              "Mascot outline keeps its round line caps");
        CHECK(horeyeus::art::svg("mascot/saved", false).find("#b83b78") == std::string::npos,
              "Mascot artwork stays as drawn in the kit");
        for (const auto& [tk, tlabel] : horeyeus::UserConfig::all_themes()) {
            (void)tlabel;
            horeyeus::UserConfig oc;
            oc.set_theme_by_name(tk);
            const horeyeus::ThemePalette op = oc.palette();
            const std::string sheet = horeyeus::page_base_css(op);
            CHECK(sheet.find("html::before") != std::string::npos && sheet.find("data:image/svg+xml") != std::string::npos,
                  "Outline: the shared page sheet draws the mascot outline");
            const double alpha = horeyeus::outline_alpha(op);
            CHECK(alpha >= 0.10 - 1e-9 && alpha <= 0.28 + 1e-9, "Outline: alpha stays between 0.10 and 0.28");
            const std::string line = horeyeus::outline_detail::mix_hex(op.accent, op.bg, alpha);
            CHECK(horeyeus::outline_detail::contrast_ratio(op.muted, line) >= 4.5 || alpha <= 0.10 + 1e-9,
                  "Outline: muted text keeps 4.5:1 on the line colour, or the alpha is the floor");
        }
        horeyeus::UserConfig oc;
        oc.set_theme_by_name("obsidian");
        oc.home_art = "orbit";
        CHECK(horeyeus::build_home_page_html(horeyeus::BookmarkManager(), oc).find("html::before{content:none}") != std::string::npos,
              "Outline: a start page scene turns the outline off");
        oc.home_art.clear();
        CHECK(horeyeus::build_home_page_html(horeyeus::BookmarkManager(), oc).find("html::before{content:none}") == std::string::npos,
              "Outline: a start page without a scene keeps the outline");
        CHECK(horeyeus::build_notes_page_html(oc).find("html::before") == std::string::npos, "Outline: the Notes page has no outline");
    }

    // ==================== THEMES ====================
    // 2. All 9 High-Contrast Themes round-trip & cycle
    {
        horeyeus::UserConfig ucfg;
        CHECK(horeyeus::UserConfig::all_themes().size() == 9, "Should support 9 distinct high-contrast themes");
        for (const auto& [tk, tlabel] : horeyeus::UserConfig::all_themes()) {
            (void)tlabel;
            ucfg.set_theme_by_name(tk);
            CHECK(ucfg.theme_name() == tk, "Theme setter and getter should round-trip for " + tk);
            auto pal = ucfg.palette();
            CHECK(!pal.bg.empty() && !pal.fg.empty() && !pal.accent.empty(),
                  "Theme palette should be populated for " + tk);
        }
        ucfg.set_theme_by_name("obsidian");
        for (int i = 0; i < 9; ++i) ucfg.cycle_theme();
        CHECK(ucfg.theme_name() == "obsidian", "Cycling 9 times should wrap back to obsidian");
        // Inactive tabs stand out from the strip in every shipped theme and reskin, on both strip colours.
        auto check_tabs = [&](const horeyeus::ThemePalette& p, const std::string& name) -> int {  // 1 = a CHECK failed
            namespace tcol = horeyeus::tabcolors;
            for (const std::string& strip : {p.bar, p.panel}) {
                const tcol::TabColors t = tcol::tab_colors(p, strip);
                CHECK(tcol::contrast_ratio(t.fill, strip) >= 1.2 && tcol::contrast_ratio(t.line, strip) >= 3.0,
                      "Inactive tab fill and border stand out from the strip: " + name);
                CHECK(tcol::contrast_ratio(t.active, strip) >= 1.5 && t.active != t.fill && p.accent != t.line,
                      "Active tab differs from inactive tabs: " + name);
                CHECK(tcol::contrast_ratio(t.text, t.fill) >= 4.5 && tcol::contrast_ratio(t.accent_text, t.active) >= 4.5,
                      "Tab titles stay readable: " + name);
                for (const std::string& dot : {t.dot_iso, t.dot_tor, t.dot_split})
                    CHECK(tcol::contrast_ratio(dot, t.active) >= 3.0 && tcol::contrast_ratio(dot, t.fill) >= 3.0,
                          "Status dots are visible on active and inactive tabs: " + name);
            }
            return 0;
        };
        for (const auto& th : horeyeus::UserConfig::all_themes()) {
            horeyeus::UserConfig tc;
            tc.set_theme_by_name(th.first);
            if (check_tabs(tc.palette(), th.first) != 0) return 1;
        }
        for (const auto& preset : horeyeus::beta::presets()) {
            if (!*preset.theme_code) continue;
            horeyeus::UserConfig tc;
            CHECK(tc.import_shared_theme(preset.theme_code), std::string("Reskin colours import: ") + preset.id);
            if (check_tabs(tc.palette(), preset.id) != 0) return 1;
        }
        // Imported palette whose text colour equals the strip: the fallback still gives a visible border.
        CHECK(horeyeus::tabcolors::contrast_ratio(
                  horeyeus::tabcolors::step_to_contrast("#777777", "#777777", "#777777", 3.0), "#777777") >= 3.0,
              "Tab border contrast holds for odd imported palettes");
    }

    // ==================== PIRATE THEMES ====================
    // Pirate Night (dark) and Pirate Day (light): palette contrast limits and config round trip.
    {
        namespace tcol = horeyeus::tabcolors;
        for (const std::string key : {std::string("pirate"), std::string("pirate-day")}) {
            horeyeus::UserConfig pc;
            pc.set_theme_by_name(key);
            CHECK(pc.theme_name() == key, "Pirate theme setter and getter should round-trip for " + key);
            const horeyeus::ThemePalette pal = pc.palette();
            CHECK(pal.is_light == (key == "pirate-day"), "Pirate palette light flag matches its mode: " + key);
            for (const std::string* field : {&pal.bg, &pal.bar, &pal.panel, &pal.card, &pal.fg, &pal.muted,
                                             &pal.border, &pal.strong, &pal.accent, &pal.accent_fg, &pal.ok,
                                             &pal.info, &pal.danger, &pal.tor, &pal.on_ok, &pal.on_danger})
                CHECK(!field->empty(), "Pirate palette has every field set: " + key);
            for (const std::string& bg : {pal.bg, pal.bar, pal.panel, pal.card}) {
                for (const std::string& fg : {pal.fg, pal.muted, pal.accent, pal.strong, pal.ok, pal.info, pal.danger})
                    CHECK(tcol::contrast_ratio(fg, bg) >= 4.5, "Pirate text colour reads on the surface: " + key);
            }
            CHECK(tcol::contrast_ratio(pal.accent_fg, pal.accent) >= 4.5, "Pirate accent text reads on accent: " + key);
            CHECK(tcol::contrast_ratio(pal.on_ok, pal.ok) >= 4.5, "Pirate text reads on ok: " + key);
            CHECK(tcol::contrast_ratio(pal.on_danger, pal.danger) >= 4.5, "Pirate text reads on danger: " + key);
            CHECK(tcol::contrast_ratio(pal.tor, pal.card) >= 3.0, "Pirate Tor colour is visible on card: " + key);
            horeyeus::UserConfig restored;
            restored.import_config_text(pc.export_config_text());
            CHECK(restored.theme_name() == key, "Pirate theme survives the config round trip: " + key);
        }
    }

    // ==================== PRIVACY MANAGER ====================
    // 3. Isolated PrivacyManager (uses /tmp/perow-session-* & auto-deletes cache on close)
    std::string tmp_saved = (tmp_root / "perow-test-saved").string();
    fs::remove_all(tmp_saved, ec);
    {
        horeyeus::PrivacyManager pm;
        pm.init_directories(tmp_saved);
        CHECK(pm.session_dir().find("perow-session-") != std::string::npos,
              "PrivacyManager should use isolated perow session dir");
        std::string cdir = pm.cache_dir();
        { std::ofstream f(fs::path(cdir) / "c.bin"); f << "x"; }
        // Website icons: the open database survives a cache purge, private tabs get a path that does not exist.
        fs::create_directories(pm.favicon_dir());
        pm.purge_cache_now();
        CHECK(!fs::exists(fs::path(cdir) / "c.bin") && fs::exists(pm.favicon_dir()), "Cache purge keeps only the icon database");
        CHECK(pm.private_favicon_dir() != pm.favicon_dir() && !fs::exists(pm.private_favicon_dir()),
              "Isolated and Tor tabs get no icon folder");
        CHECK(pm.favicon_dir().rfind(cdir, 0) == 0, "The icon database is deleted with the session cache");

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

    // ==================== BOOKMARKS ====================
    // 4. Clean Bookmarks (zero AI claim fields)
    std::string tmp_bm = (tmp_root / "perow-test-bm").string();
    fs::remove_all(tmp_bm, ec);
    {
        horeyeus::BookmarkManager bm;
        bm.init(tmp_bm);
        CHECK(bm.add_or_update_page("https://duckduckgo.com", "DuckDuckGo"), "Should add bookmark");
        CHECK(bm.is_bookmarked("https://duckduckgo.com"), "Should report page bookmarked");
        CHECK(bm.export_all_text().find("PEROW") != std::string::npos, "Export should include PEROW header");

        horeyeus::BookmarkManager bm2;
        bm2.init(tmp_bm);
        CHECK(bm2.page_bookmarks().size() == 1 && bm2.is_bookmarked("https://duckduckgo.com"),
              "Bookmarks should persist across restarts");
        CHECK(bm2.remove_page("https://duckduckgo.com") && !bm2.is_bookmarked("https://duckduckgo.com"),
              "Should remove bookmark cleanly");
    }
    fs::remove_all(tmp_bm, ec);

    // ==================== BUILT-IN HOME AND BOOKMARKS PAGES ====================
    // 5. Built-in Home & Bookmarks HTML verify zero AI / Clearview Atlas / Deception Test Lab UI
    {
        horeyeus::BookmarkManager bm;
        std::string tmp_bm_html = (tmp_root / "perow-test-bm-html").string();
        bm.init(tmp_bm_html);
        horeyeus::UserConfig cfg;
        std::string home = horeyeus::build_home_page_html(bm, cfg);
        std::string bms = horeyeus::build_bookmarks_page_html(bm, cfg);
        CHECK(home.find("PEROW") != std::string::npos, "Home page should display PEROW");
        CHECK(home.find("by roman a. s. arco") != std::string::npos, "Home page should preserve author arch mark");
        CHECK(home.find("Clearview Atlas") == std::string::npos &&
              home.find("perow://test/") == std::string::npos &&
              home.find("perow://atlas/") == std::string::npos &&
              home.find("ASK AI") == std::string::npos,
              "Home page must contain zero AI, Clearview Atlas, or Test Lab links");
        CHECK(bms.find("Saved bookmarks") != std::string::npos &&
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
        CHECK(home.find("perow://notes/") != std::string::npos && home.find("class=\"tile\"") != std::string::npos &&
              bms.find("id=\"library-sort\"") != std::string::npos,
              "Workspace must expose notes, top-site tiles and library filtering/sorting controls");
        // Redesigned start page: greeting, search pill with engine badge, two collapsible cards, no extension dock.
        CHECK((home.find("Good morning") != std::string::npos || home.find("Good afternoon") != std::string::npos ||
               home.find("Good evening") != std::string::npos) &&
                  home.find("class=\"searchpill\"") != std::string::npos && home.find("id=\"eng-badge\"") != std::string::npos &&
                  home.find("<details class=\"card\" open><summary>Workspace tools</summary>") != std::string::npos &&
                  home.find("<details class=\"card\" open><summary>Driftline</summary>") != std::string::npos,
              "Start page has a greeting, search pill with engine badge, and the two collapsible cards");
        CHECK(home.find("aria-label=\"Extensions\"") == std::string::npos && home.find("dock-list") == std::string::npos &&
                  home.find("text-transform:uppercase") == std::string::npos && home.find("var(--accent)") != std::string::npos,
              "Start page has no extensions dock, no all-caps text, and uses palette variables");
        {
            horeyeus::BookmarkManager many;
            many.init((tmp_root / "perow-test-tiles").string());
            for (int i = 0; i < 12; ++i) many.add_or_update_page("https://site" + std::to_string(i) + ".example.org/", "Site " + std::to_string(i));
            const std::string tiles_html = horeyeus::build_home_page_html(many, cfg);
            size_t tiles = 0, at = 0;
            while ((at = tiles_html.find("class=\"tile\"", at)) != std::string::npos) { ++tiles; ++at; }
            CHECK(tiles == 8, "Start page shows at most 8 top-site tiles");
            CHECK(horeyeus::build_home_page_html(horeyeus::BookmarkManager(), cfg).find("aria-label=\"Top sites\"") == std::string::npos,
                  "Start page hides the tile row when there is no bookmark or history data");
            fs::remove_all(tmp_root / "perow-test-tiles", ec);
        }
        fs::remove_all(tmp_bm_html, ec);
    }

    // ==================== CONFIG EXPORT/IMPORT AND EXTENSIONS ====================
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

        std::string tmp_ext_dir = (tmp_root / "perow-test-exts").string();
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
            CHECK(!horeyeus::ExtensionsManager::matches_url(saved, "perow://settings/"),
                  "Extension must never inject into internal perow:// pages");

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
            // A switch is "on" when its input tag (data-post="KEY") carries the checked attribute.
            auto switch_on = [](const std::string& html, const std::string& key) {
                const auto at = html.find("data-post=\"" + key + "\"");
                if (at == std::string::npos) return false;
                const auto end = html.find('>', at);
                return html.substr(at, end - at).find(" checked") != std::string::npos;
            };
            auto has_switch = [](const std::string& html, const std::string& key) {
                return html.find("data-post=\"" + key + "\"") != std::string::npos;
            };
            CHECK(settings_html.find("Export config (.ini)") != std::string::npos &&
                  settings_html.find("Wiki Booster") != std::string::npos &&
                  settings_html.find("THEMES (7)") == std::string::npos &&
                  settings_html.find("text-transform:uppercase") == std::string::npos &&
                  has_switch(settings_html, "cfg_vim_mode") && !switch_on(settings_html, "cfg_vim_mode") &&
                  settings_html.find("cfg_store_url:") != std::string::npos &&
                  settings_html.find("cfg_forum_url:") != std::string::npos,
                  "Settings page should include config export, relocated themes, opt-in Vim mode (OFF default), store/forum URLs, and installed extensions");
            CHECK(!horeyeus::UserConfig().vim_mode_enabled, "Vim ':' mode must be disabled by default");

            std::string notes_html = horeyeus::build_notes_page_html(c2);
            CHECK(notes_html.find("horeyeus-sparse-notes-v1") != std::string::npos &&
                  notes_html.find("Corkboard") != std::string::npos &&
                  notes_html.find("Match the theme (default)") != std::string::npos &&
                  notes_html.find("Save as web page (.html)") != std::string::npos &&
                  notes_html.find("Search this board") != std::string::npos &&
                  notes_html.find("Connect items") != std::string::npos,
                  "Notes page should include the sparse board format, backgrounds, item search, connections and HTML export");

            auto tmp_dl = tmp_root / "perow-notes-dl";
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
            CHECK(has_switch(gen_default_settings, "cfg_autofs") && !switch_on(gen_default_settings, "cfg_autofs") &&
                      switch_on(gen_default_settings, "cfg_smooth_media") &&
                      switch_on(gen_default_settings, "cfg_auto_update") &&
                      gen_default_settings.find("check_updates") != std::string::npos &&
                      has_switch(gen_default_settings, "cfg_vim_mode") && !switch_on(gen_default_settings, "cfg_vim_mode") &&
                      gen_default_settings.find("Vim-style command prompt") != std::string::npos,
                  "Settings page must render default-off auto-fs and Vim prompt, default-on smooth media and auto-update");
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
            CHECK(switch_on(gen_settings, "cfg_autofs") && !switch_on(gen_settings, "cfg_smooth_media") &&
                  !switch_on(gen_settings, "cfg_auto_update"),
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
            CHECK(preset_code.rfind("PTHEME1:Sunset%20Pop|", 0) == 0, "Preset theme should export compact PTHEME1 share code");
            horeyeus::UserConfig imported_theme;
            CHECK(imported_theme.import_shared_theme("PTHEME1:Solar%20Gold|10141C|181E2A|FFFFFF|FFD400|00E5A8|FF4D4D|334155"),
                  "7-color PTHEME1 share code should import cleanly");
            CHECK(imported_theme.theme_name() == "custom" && imported_theme.custom_theme_label == "Solar Gold" &&
                  imported_theme.palette().bg == "#10141C" && imported_theme.palette().accent == "#FFD400",
                  "Imported shared theme should activate custom palette");
            CHECK(horeyeus::UserConfig::sanitize_hex_color("red;}</style><script>", "#090B10") == "#090B10",
                  "Hostile theme color strings must be rejected to prevent CSS/HTML injection");
            // 2.4 palette tokens: old 15-field PTHEME1 codes still import and derive tor/on_ok/on_danger;
            // new codes carry them and round-trip.
            horeyeus::UserConfig old15;
            CHECK(old15.import_shared_theme("PTHEME1:Old|090B10|11141C|0D1017|131722|FFFFFF|B6BFCC|353E52|FFFFFF|FFD400|000000|00E5A8|00D4FF|FF4D4D|0") &&
                      old15.palette().tor == "#A855F7" && old15.palette().on_ok == "#0E0E14" && old15.palette().on_danger == "#FFFFFF",
                  "15-field PTHEME1 (2.3.x) must import and derive the new tokens");
            horeyeus::UserConfig tokcfg;
            tokcfg.set_theme_by_name("obsidian");
            CHECK(tokcfg.palette().tor == "#A855F7" && !tokcfg.palette().on_ok.empty() && !tokcfg.palette().on_danger.empty(),
                  "Every preset palette carries tor/on_ok/on_danger");
            horeyeus::UserConfig lightcfg; lightcfg.set_theme_by_name("light");
            CHECK(lightcfg.palette().on_ok == "#0E0E14", "Light theme: text on ok picks the higher-contrast colour (>=4.5:1)");
            CHECK(horeyeus::page_base_css(lightcfg.palette()).find("font:400 14px/1.5") != std::string::npos, "Built-in pages use the 14px body token");
            CHECK(horeyeus::build_tor_blocked_page_html(lightcfg).find("--bg:") != std::string::npos, "Tor blocked page uses the palette tokens");
            CHECK(horeyeus::build_market_page_html(lightcfg).find("class=\"segmented\" role=\"group\" aria-label=\"Category\"") != std::string::npos,
                  "Market category switch uses the shared segmented control");
            std::string new_code = tokcfg.export_theme_share_code();
            CHECK(std::count(new_code.begin(), new_code.end(), '|') == 17, "New PTHEME1 share code appends the 3 optional tokens");
            horeyeus::UserConfig new_imp;
            CHECK(new_imp.import_shared_theme(new_code.substr(0, new_code.find('|', new_code.find('|') + 1)) + new_code.substr(new_code.find('|', new_code.find('|') + 1))) &&
                      new_imp.palette().bg == tokcfg.palette().bg && new_imp.palette().tor == tokcfg.palette().tor,
                  "New PTHEME1 share code round-trips with tokens");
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
            CHECK(themes_html.find("Copy share code") != std::string::npos &&
                  themes_html.find("Export .ptheme file") != std::string::npos &&
                  themes_html.find("Custom theme studio") != std::string::npos,
                  "Settings Themes tab should render share code copy, .ptheme export/import, and Custom Theme Studio");
        }
        fs::remove_all(tmp_ext_dir, ec);
    }

    // ==================== SITE DATA, HISTORY, ACCOUNT, EXTRA PAGES, UPDATER ====================
    // HOR EYE US: Per-site data saving, History, Unified Account, Extra UI pages, and Auto-Updater
    {
        std::error_code ec;
        const fs::path tmp_hyu = test_tmp_path("horeyeus_test_horeyeus");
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
        CHECK(pm2.save_site_domain("example.net") && pm2.is_site_saved("https://a.b.example.net/x") &&
                  pm2.is_site_saved("example.net") && !pm2.is_site_saved("notexample.net") && !pm2.is_site_saved("example.org"),
              "Whole-domain saving covers the domain and its subdomains only");
        CHECK(pm2.remove_saved_domain("example.net") && !pm2.is_site_saved("a.example.net"),
              "remove_saved_domain forgets the whole-domain entry");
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

        // 3. Built-in Extra Pages & PEROW mark
        const std::string mark_svg = horeyeus::build_horeyeus_mark_svg(64);
        CHECK(mark_svg.find("aria-label=\"PEROW eye mark\"") != std::string::npos &&
                  mark_svg.find("width=\"64\" height=\"64\"") != std::string::npos &&
                  mark_svg.find("<svg") != std::string::npos,
              "build_horeyeus_mark_svg should emit an accessible, correctly sized SVG mark");
        std::vector<horeyeus::DownloadItemInfo> dls = {
            {1, "perow.tar.gz", "https://example.org/dl", (tmp_hyu / "dl.tar.gz").string(), "completed", 1.0, 2048},
        };
        CHECK(horeyeus::build_downloads_page_html(dls, clean_cfg).find("perow.tar.gz") != std::string::npos,
              "Downloads page should render tracked download items");
        CHECK(horeyeus::build_history_page_html({"https://example.com"}, clean_cfg).find("https://example.com") !=
                  std::string::npos,
              "History page should render visited URLs");
        CHECK(horeyeus::build_account_page_html(acc, clean_cfg).find("@horus_dev") != std::string::npos &&
                  horeyeus::build_account_page_html(acc, clean_cfg).find("Karma: 42") != std::string::npos,
              "Account page should render active session username and karma");
        {
            // Redesign: every built-in page shares page_base_css (Inter, tokens) and never shouts in capitals.
            const std::string shared_marker = "--font:Inter";
            const std::string pages[] = {horeyeus::build_downloads_page_html(dls, clean_cfg),
                                         horeyeus::build_history_page_html({"https://example.com"}, clean_cfg),
                                         horeyeus::build_account_page_html(acc, clean_cfg),
                                         horeyeus::build_reskins_page_html(clean_cfg, false)};
            bool shared = true, no_caps = true;
            for (const auto& pg : pages) {
                shared = shared && pg.find(shared_marker) != std::string::npos;
                no_caps = no_caps && pg.find("text-transform:uppercase") == std::string::npos;
            }
            CHECK(shared, "Downloads, history, account and reskins pages use the shared stylesheet");
            CHECK(no_caps, "Built-in pages use sentence case, not text-transform:uppercase");
        }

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
        const std::string expected_bin_name = "perow.exe";
#else
        const std::string expected_bin_name = "perow";
#endif
        CHECK(horeyeus::updater::resolve_browser_binary(bin_dir, upd_data.string()) == (bin_dir / expected_bin_name),
              "resolve_browser_binary should fall back to sibling binary before an update is staged");
        fs::create_directories(upd_data / "app", ec);
        {
            std::ofstream bf(upd_data / "app" / expected_bin_name, std::ios::binary | std::ios::trunc);
            bf << "stub";
        }
        CHECK(horeyeus::updater::write_installed_version(upd_data.string(), "999.0.0", parsed.sha256),
              "write_installed_version should record staged version metadata");
        CHECK(horeyeus::updater::resolve_browser_binary(bin_dir, upd_data.string()) ==
                  (upd_data / "app" / expected_bin_name),
              "resolve_browser_binary should launch staged app binary when newer version is recorded");

        {
            const std::string cur_ver = horeyeus::updater::kHorEyeUsVersion;
            const std::string old_sha(64, 'a');
            const std::string new_sha(64, 'b');
            horeyeus::updater::ReleaseManifest eq_man{cur_ver, "https://horeyeus.com/api/download?edition=base&os=linux", new_sha, "horeyeus-base-1.0.0-linux-x86_64.tar.gz"};
            horeyeus::updater::ReleaseManifest newer_man{"999.0.0", "https://horeyeus.com/api/download?edition=base&os=linux", new_sha, "horeyeus-base-1.0.0-linux-x86_64.tar.gz"};
            horeyeus::updater::ReleaseManifest older_man{"0.1.0", "https://horeyeus.com/api/download?edition=base&os=linux", new_sha, "horeyeus-base-1.0.0-linux-x86_64.tar.gz"};
            CHECK(horeyeus::updater::should_apply_update(newer_man, cur_ver, new_sha),
                  "should_apply_update must return true for newer semver");
            CHECK(!horeyeus::updater::should_apply_update(eq_man, cur_ver, ""),
                  "should_apply_update must not trigger on fresh install with equal version and empty installed_sha");
            CHECK(!horeyeus::updater::should_apply_update(eq_man, cur_ver, new_sha),
                  "should_apply_update must return false when equal version matches installed_sha");
            CHECK(horeyeus::updater::should_apply_update(eq_man, cur_ver, old_sha),
                  "should_apply_update must detect same-version rebuilds when installed_sha differs");
            CHECK(!horeyeus::updater::should_apply_update(older_man, cur_ver, old_sha),
                  "should_apply_update must return false for older semver");

            const fs::path stale_dir = tmp_hyu / "stale_ver_data";
            CHECK(horeyeus::updater::write_installed_version(stale_dir.string(), "2.0.0", old_sha),
                  "write_installed_version should persist stale version fixture");
            CHECK(horeyeus::updater::read_installed_version(stale_dir.string()) == cur_ver,
                  "read_installed_version must not downgrade below built-in kHorEyeUsVersion");
            CHECK(horeyeus::updater::read_installed_sha256(stale_dir.string()).empty(),
                  "read_installed_sha256 must ignore sha256 recorded for versions older than kHorEyeUsVersion");

            const fs::path rec_dir = tmp_hyu / "rec_ver_data";
            CHECK(horeyeus::updater::write_installed_version(rec_dir.string(), "999.0.0", new_sha),
                  "write_installed_version should persist newer version fixture");
            CHECK(horeyeus::updater::read_installed_version(rec_dir.string()) == "999.0.0" &&
                      horeyeus::updater::read_installed_sha256(rec_dir.string()) == new_sha,
                  "read_installed_version and read_installed_sha256 must return recorded newer metadata");
        }

        fs::remove_all(tmp_hyu, ec);
    }

    // ==================== LEGACY COMPATIBILITY ====================
    // Legacy (pre-rename) compatibility: saved URLs, prowseir:// links, data dir, extension + bridge aliases
    {
        const std::string cur(horeyeus::kDefaultOrigin);
        const std::string old(horeyeus::kLegacyOrigin);
        CHECK(horeyeus::migrate_legacy_url(old + "/forum") == cur + "/forum", "Legacy origin URL should map to current origin");
        CHECK(horeyeus::migrate_legacy_url(old) == cur, "Bare legacy origin should map to current origin");
        CHECK(horeyeus::migrate_legacy_url(old + ".evil.com/x") == old + ".evil.com/x",
              "Look-alike host must not be rewritten");
        CHECK(horeyeus::migrate_legacy_url("PROWSEIR://notes/") == "perow://notes/", "Legacy scheme should map case-insensitively");
        CHECK(horeyeus::migrate_legacy_url("https://example.org/prowseir://x") == "https://example.org/prowseir://x",
              "Unrelated URLs must stay untouched");

        horeyeus::UserConfig nav_cfg;
        CHECK(horeyeus::normalize_browser_input("prowseir://settings/", nav_cfg) == "perow://settings/",
              "Old prowseir:// bookmarks should open the matching built-in page");

        horeyeus::UserConfig lc;
        lc.import_config_text("homepage=prowseir://home/\nextensions_store_url=" + old + "/extensions\nforum_url=" + old +
                              "/forum\nupdate_manifest_url=" + old + "/api/releases\n");
        CHECK(lc.homepage == "perow://home/" && lc.extensions_store_url == cur + "/extensions" &&
                  lc.forum_url == cur + "/forum" && lc.update_manifest_url == cur + "/api/releases",
              "Legacy config values should be rewritten on import/load");
        lc.import_config_text("forum_url=https://forum.example.org/\n");
        CHECK(lc.forum_url == "https://forum.example.org/", "Custom user URLs must be preserved");

        std::error_code ec;
        const fs::path root = test_tmp_path("horeyeus_test_legacy_migration");
        fs::remove_all(root, ec);
        const fs::path old_dir = root / "prowseir-base";
        const fs::path new_dir = root / "perow";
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
        CHECK(apply_js.find("new Function('perowExt', 'horeyeusExt', 'prowseirExt', code)") != std::string::npos,
              "Extensions written for the old prowseirExt name should still run");
        CHECK(std::string(horeyeus::kBootUserScript).find("window.prowseirBridge = window.prowseirBridge || window.horeyeusBridge") !=
                  std::string::npos,
              "Boot script should expose the legacy prowseirBridge alias");
    }

    // The horeyeus:// generation: older addresses are rewritten when they are read; only perow:// is current.
    {
        using horeyeus::has_legacy_scheme;
        CHECK(horeyeus::migrate_legacy_url("horeyeus://notes/") == "perow://notes/", "horeyeus:// maps to perow://");
        CHECK(horeyeus::migrate_legacy_url("HorEYEuS://settings/?tab=Beta") == "perow://settings/?tab=Beta",
              "the old scheme maps in any letter case and the rest is kept");
        CHECK(!has_legacy_scheme("perow://home/") && !has_legacy_scheme("https://example.org/horeyeus://x") &&
                  !has_legacy_scheme("horeyeus-go://runtime/x") && !has_legacy_scheme("horeyeus:/x") && !has_legacy_scheme(""),
              "only an address that starts with an older scheme is rewritten");
        horeyeus::UserConfig nav;
        for (const char* typed : {"horeyeus://settings", "horeyeus://settings/", "prowseir://settings/", "about:settings", "settings"})
            CHECK(horeyeus::normalize_browser_input(typed, nav) == "perow://settings/", std::string("typed opens the page: ") + typed);
        horeyeus::UserConfig saved;
        saved.import_config_text("homepage=horeyeus://home/\nstartup_url=horeyeus://notes/\n");
        CHECK(saved.homepage == "perow://home/" && saved.startup_url == "perow://notes/", "stored home and start pages are migrated");
        const auto pages = horeyeus::startup_pages::parse("horeyeus://bookmarks/\nperow://bookmarks/\nprowseir://notes/");
        CHECK(pages.size() == 2 && pages[0] == "perow://bookmarks/" && pages[1] == "perow://notes/",
              "stored start-up pages are migrated and not listed twice");

        std::error_code ec;
        const fs::path dir = test_tmp_path("perow_test_old_addresses");
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        std::ofstream(dir / "history.txt") << "horeyeus://notes/\nhttps://example.org/\n";
        std::ofstream(dir / "history_times.txt") << "7\thoreyeus://notes/\n8\thttps://example.org/\n";
        const auto visits = horeyeus::history_keep::read(dir);
        CHECK(visits.size() == 2 && visits[0].url == "perow://notes/" && visits[0].time == 7, "stored history is migrated with its time");
        std::ofstream(dir / "bookmarks.tsv") << "horeyeus://notes/\tNotes\t1\n";
        horeyeus::BookmarkManager marks;
        marks.init(dir.string());
        CHECK(marks.page_bookmarks().size() == 1 && marks.is_bookmarked("perow://notes/"), "stored bookmarks are migrated");
        fs::remove_all(dir, ec);
    }

    // The profile folder moves to "perow": fresh profile, older only, both present, oldest only.
    {
        std::error_code ec;
        const fs::path root = test_tmp_path("perow_test_data_chain");
        fs::remove_all(root, ec);
        fs::create_directories(root, ec);
        const fs::path now = root / "perow", prior = root / "horeyeus-base", oldest = root / "prowseir-base";
        const std::vector<std::string> older = {prior.string(), oldest.string()};
        const auto put = [](const fs::path& file, const std::string& text) {
            fs::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << text;
        };
        const auto read = [](const fs::path& file) {
            std::ifstream in(file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        CHECK(std::string(horeyeus::kDataDirName) == "perow" && std::string(horeyeus::kLegacyDataDirNames[0]) == "horeyeus-base" &&
                  std::string(horeyeus::kLegacyDataDirNames[1]) == "prowseir-base",
              "data folder names, newest older one first");
        CHECK(fs::path(horeyeus::UserConfig::data_root_dir()).filename().string().find("perow") != std::string::npos, "the profile folder is perow");
        CHECK(!horeyeus::migrate_data_dir_chain(now.string(), older) && !fs::exists(now), "fresh profile: nothing to carry, nothing made");

        put(oldest / "bookmarks.tsv", "oldest");
        CHECK(horeyeus::migrate_data_dir_chain(now.string(), older) && read(now / "bookmarks.tsv") == "oldest", "the oldest name alone moves to perow");
        fs::remove_all(now, ec);

        put(prior / "bookmarks.tsv", "prior");
        put(prior / "app" / "horeyeus-base", "binary");
        put(prior / "updates" / "p.tar.gz", "download");
        CHECK(horeyeus::migrate_data_dir_chain(now.string(), older) && read(now / "bookmarks.tsv") == "prior", "the newer older folder wins");
        CHECK(!fs::exists(now / "app") && !fs::exists(now / "updates") && fs::exists(prior / "bookmarks.tsv"),
              "updater files are left behind and the old folder stays");
        put(now / "bookmarks.tsv", "mine");
        CHECK(!horeyeus::migrate_data_dir_chain(now.string(), older) && read(now / "bookmarks.tsv") == "mine", "both present: the new one wins");

        // A folder with only what an install put there is not a profile yet.
        fs::remove_all(now, ec);
        put(now / "language.seed", "fr\n");
        put(now / "goruntime.wasm", "new wasm");
        put(prior / "goruntime.wasm", "old wasm");
        CHECK(horeyeus::migrate_data_dir_chain(now.string(), older) && read(now / "bookmarks.tsv") == "prior", "older data joins install files");
        CHECK(read(now / "language.seed") == "fr\n" && read(now / "goruntime.wasm") == "new wasm", "what the install put there stays");
        fs::remove_all(now, ec);
        fs::remove_all(prior, ec);
        put(prior / "chatd", "helper");
        CHECK(horeyeus::migrate_data_dir_chain(now.string(), older) && read(now / "bookmarks.tsv") == "oldest",
              "a folder with only install files does not hide an older profile");
        int entries = 0;
        for (const auto& e : fs::directory_iterator(root, ec)) { (void)e; ++entries; }
        CHECK(entries == 3, "no staging folder is left");
        fs::remove_all(root, ec);
    }

    // Names kept from earlier releases: variables, user agent, page bridges, reading copies, the AI board.
    {
        const auto set_env = [](const char* name, const char* value) {
#if defined(_WIN32)
            _putenv_s(name, value ? value : "");
#else
            if (value) setenv(name, value, 1);
            else unsetenv(name);
#endif
        };
        set_env("HOREYEUS_VOTE_ORIGIN", "old");
        horeyeus::apply_env_aliases();
        CHECK(std::string(std::getenv("HOREYEUS_VOTE_ORIGIN")) == "old", "the earlier variable still works alone");
        set_env("PEROW_VOTE_ORIGIN", "new");
        horeyeus::apply_env_aliases();
        CHECK(std::string(std::getenv("HOREYEUS_VOTE_ORIGIN")) == "new", "the PEROW_ variable wins");
        set_env("PEROW_VOTE_ORIGIN", nullptr);
        set_env("HOREYEUS_VOTE_ORIGIN", nullptr);

        const std::string token = horeyeus::community::client_token("light");
        CHECK(token.rfind("PEROW/", 0) == 0 && token.find(" Horeyeus/") != std::string::npos && token.find("Theme/light") != std::string::npos,
              "user agent: PEROW, and the token the services recognise");

        const std::string boot = horeyeus::kBootUserScript;
        CHECK(boot.find("window.perowBridge = window.perowBridge || window.horeyeusBridge || {") != std::string::npos &&
                  boot.find("window.horeyeusBridge = window.horeyeusBridge || window.perowBridge;") != std::string::npos,
              "perowBridge is the bridge, horeyeusBridge stays an alias");

        std::error_code ec;
        const fs::path dir = test_tmp_path("perow_test_moved_copies");
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "reading_offline", ec);
        std::ofstream(dir / "reading_offline" / "a.mhtml") << "copy";
        horeyeus::ReadingList first;
        first.init(dir.string());
        first.add("https://a.example/", "A", 100);
        first.set_offline_path("https://a.example/", (dir / "older" / "reading_offline" / "a.mhtml").string());
        horeyeus::ReadingList again;
        again.init(dir.string());
        CHECK(again.offline_path_of("https://a.example/") == (dir / "reading_offline" / "a.mhtml").string(),
              "an offline copy recorded in the older folder is found in this one");

        const fs::path notes = dir / "notes_boards.json";
        std::ofstream(notes) << R"({"activeBoardId":"brd-prowseir-ai","boards":[{"id":"brd-prowseir-ai","name":"Research","elements":[],"links":[]}]})";
        CHECK(horeyeus::ai::add_note_to_board(notes, "t", "body", "").empty(), "a card goes onto the board of an earlier release");
        const std::string stored = horeyeus::load_notes_store_json(notes);
        CHECK(stored.find("brd-prowseir-ai") == std::string::npos && stored.find("brd-perow-ai") != std::string::npos &&
                  stored.find("brd-perow-ai\",\"name\":\"PEROW AI research") == std::string::npos,
              "the board keeps its cards under the new id and no second board appears");
        fs::remove_all(dir, ec);
    }

    {
        // GTK toolbar/menu icons: every embedded path parses, stays inside the 24x24 grid and has a name.
        struct Counter {
            int segs = 0;
            bool inside = true;
            void pt(double x, double y) { if (x < -1 || x > 25 || y < -1 || y > 25) inside = false; }
            void move_to(double x, double y) { ++segs; pt(x, y); }
            void line_to(double x, double y) { ++segs; pt(x, y); }
            void curve_to(double a, double b, double c, double d, double e, double f) { ++segs; pt(a, b); pt(c, d); pt(e, f); }
            void close() {}
        };
        bool all_ok = true;
        for (const auto& icon : horeyeus::gtk_icons::kIcons) {
            Counter c;
            if (!horeyeus::gtk_icons::parse_path(icon.d, c) || c.segs < 2 || !c.inside) all_ok = false;
        }
        CHECK(all_ok, "every embedded toolbar icon path parses inside the 24x24 grid");
        CHECK(horeyeus::gtk_icons::find("shield") && horeyeus::gtk_icons::find("ellipsis-vertical") && horeyeus::gtk_icons::find("puzzle") &&
              horeyeus::gtk_icons::find("volume-2") && horeyeus::gtk_icons::find("pin") && horeyeus::gtk_icons::find("volume-x") && !horeyeus::gtk_icons::find("nope"),
              "icon table lookup by name");
    }

    {
        // Tab drag maths (no display needed).
        namespace td = horeyeus::tabdrag;
        const std::vector<int> st{0, 100, 200, 300}, sz{100, 100, 100, 100};  // four tabs, mids 50 150 250 350
        CHECK(td::target_index(st, sz, 0, 20) == 0 && td::target_index(st, sz, 0, 149) == 0,
              "tab drag: pointer left of the neighbour's midpoint keeps the slot");
        CHECK(td::target_index(st, sz, 0, 151) == 1 && td::target_index(st, sz, 0, 251) == 2 && td::target_index(st, sz, 0, 999) == 3,
              "tab drag: crossing midpoints moves right one slot at a time, up to the last");
        CHECK(td::target_index(st, sz, 3, 340) == 3 && td::target_index(st, sz, 3, 249) == 2 && td::target_index(st, sz, 3, -50) == 0,
              "tab drag: moving left past midpoints, and past the strip start, lands in slot 0");
        const std::vector<int> st2{0, 200, 300}, sz2{200, 100, 40};  // after A (wide) hopped over B: B at 0..100
        CHECK(td::target_index({0, 100}, {100, 200}, 1, 40) == 0 && td::target_index({0, 100}, {100, 200}, 1, 60) == 1,
              "tab drag: the swap point depends on the neighbour's own midpoint, not the dragged tab's width");
        CHECK(td::target_index(st2, sz2, 9, 10) == 9 && td::target_index(st2, {1}, 0, 10) == 0 &&
                  td::target_index({}, {}, 0, 10) == 0,
              "tab drag: bad index or mismatched layout returns the dragged index");
        CHECK(!td::exceeds_threshold(5, 5) && td::exceeds_threshold(9, 0) && td::exceeds_threshold(0, -9) && !td::exceeds_threshold(8, 0),
              "tab drag starts only after more than 8px of travel");
        CHECK(!td::pulled_out(20, 40) && !td::pulled_out(-39, 40) && td::pulled_out(-41, 40) && !td::pulled_out(79, 40) && td::pulled_out(81, 40),
              "pull-out needs 40px beyond the strip across its axis");
        CHECK(!td::outside_window(0, 0, 800, 600) && td::outside_window(-1, 10, 800, 600) && td::outside_window(800, 10, 800, 600) &&
                  td::outside_window(10, 600, 800, 600),
              "pointer outside the window client area counts as leaving the window");
        CHECK(!td::left_window(-1, 10, 800, 600) && !td::left_window(-td::kSideOutMarginPx, 10, 800, 600) &&
                  !td::left_window(800 + td::kSideOutMarginPx, 10, 800, 600) && td::left_window(-td::kSideOutMarginPx - 1, 10, 800, 600) &&
                  td::left_window(801 + td::kSideOutMarginPx, 10, 800, 600),
              "tab drag: overshooting the window along the strip keeps rearranging until the side margin is passed");
        CHECK(td::left_window(10, -1, 800, 600) && td::left_window(10, 600, 800, 600) && !td::left_window(10, 0, 800, 600),
              "tab drag: leaving the window across the strip counts at once");
        CHECK(td::edge_scroll_speed(400, 800) == 0 && td::edge_scroll_speed(td::kScrollEdgePx, 800) == 0 && td::edge_scroll_speed(10, 0) == 0,
              "tab drag: no scrolling away from the ends of the strip");
        CHECK(td::edge_scroll_speed(5, 800) < 0 && td::edge_scroll_speed(795, 800) > 0 &&
                  td::edge_scroll_speed(1, 800) < td::edge_scroll_speed(20, 800) &&
                  td::edge_scroll_speed(-500, 800) == -td::kScrollMaxPxPerMs && td::edge_scroll_speed(1500, 800) == td::kScrollMaxPxPerMs,
              "tab drag: near an end the strip scrolls that way, faster towards the edge, with a top speed");

        // Live preview maths: easing, slot changes, clamping, edge-based swap point, margin pair.
        CHECK(td::ease_out(-1) == 0.0 && td::ease_out(0) == 0.0 && td::ease_out(1) == 1.0 && td::ease_out(7) == 1.0,
              "tab slide: easing clamps to 0..1");
        CHECK(td::ease_out(0.5) > 0.5 && td::ease_out(0.25) > td::ease_out(0.1) && td::ease_out(0.9) < 1.0,
              "tab slide: ease-out is front-loaded and monotonic");
        CHECK(td::slide_offset(-100, 0) == -100 && td::slide_offset(-100, td::kSlideMs) == 0 && td::slide_offset(-100, td::kSlideMs + 50) == 0 &&
                  std::fabs(td::slide_offset(80, td::kSlideMs / 2.0)) < 40.0 && td::slide_offset(80, 10, 0) == 0,
              "tab slide: offset starts at its value, passes half-way early, and ends at exactly 0");
        CHECK(td::clamp_start(-30, 0, 400, 100) == 0 && td::clamp_start(150, 0, 400, 100) == 150 && td::clamp_start(380, 0, 400, 100) == 300 &&
                  td::clamp_start(5, 10, 50, 100) == 10,
              "tab drag: dragged tab is kept inside the strip (and pinned when wider than it)");
        // Four 100px tabs, slots 0/100/200/300. Dragging tab 0: swaps once its right edge passes the neighbour's mid.
        CHECK(td::target_index_visual(st, sz, 0, 0) == 0 && td::target_index_visual(st, sz, 0, 49) == 0 && td::target_index_visual(st, sz, 0, 51) == 1 &&
                  td::target_index_visual(st, sz, 0, 151) == 2 && td::target_index_visual(st, sz, 0, 300) == 3,
              "tab drag: dragging right swaps after half a tab of overlap, one slot per neighbour");
        CHECK(td::target_index_visual(st, sz, 3, 300) == 3 && td::target_index_visual(st, sz, 3, 251) == 3 && td::target_index_visual(st, sz, 3, 249) == 2 &&
                  td::target_index_visual(st, sz, 3, 0) == 0 && td::target_index_visual(st, sz, 9, 0) == 9 && td::target_index_visual(st, {1}, 0, 0) == 0,
              "tab drag: dragging left swaps when the near edge passes the neighbour's midpoint; bad input is inert");
        {
            // No flicker: after tab 0 hops over tab 1 (slots now B 0..100, A 100..200) a pointer-held A at 60 stays put.
            const auto r = td::reorder_layout(st, sz, 0, 1);
            CHECK(td::target_index_visual(r.starts, r.sizes, 1, 51) == 1 && td::target_index_visual(r.starts, r.sizes, 1, 49) == 0,
                  "tab drag: swapping back needs real travel back, no flicker at the swap point");
        }
        {
            const auto r = td::reorder_layout(st, sz, 0, 2);  // A hops over B and C
            CHECK(r.starts == std::vector<int>({0, 100, 200, 300}) && r.sizes == std::vector<int>({100, 100, 100, 100}) &&
                      r.deltas == std::vector<int>({200, -100, -100, 0}),
                  "tab slide: moving a tab right shifts the jumped-over neighbours back by its width and moves it by theirs");
            const auto l = td::reorder_layout(st, sz, 3, 1);  // D hops left over C and B
            CHECK(l.deltas == std::vector<int>({0, 100, 100, -200}), "tab slide: moving a tab left shifts the neighbours forward");
            const auto none = td::reorder_layout(st, sz, 2, 2);
            const auto bad = td::reorder_layout(st, sz, 9, 1);
            CHECK(none.deltas == std::vector<int>({0, 0, 0, 0}) && bad.deltas == std::vector<int>({0, 0, 0, 0}) && bad.starts == st,
                  "tab slide: no move or a bad index changes nothing");
            // Unequal widths with a 4px gap: the hop keeps the strip's end where it was.
            const std::vector<int> ws{0, 204, 308}, wz{200, 100, 40};
            const auto u = td::reorder_layout(ws, wz, 0, 1);
            CHECK(u.starts == std::vector<int>({0, 104, 308}) && u.sizes == std::vector<int>({100, 200, 40}) && u.deltas == std::vector<int>({104, -204, 0}),
                  "tab slide: slots stack with the original gap and the rest of the strip stays put");
        }
        {
            const auto m = td::offset_margins(0, 2, -37.4);
            const auto z = td::offset_margins(6, 2, 0.0);
            CHECK(m.first == -37 && m.second == 39 && z.first == 6 && z.second == 2 &&
                      td::offset_margins(2, 2, 12.6).first + td::offset_margins(2, 2, 12.6).second == 4,
                  "tab slide: margin pair shifts the tab and keeps its total footprint");
        }

        // Hand-over payload between windows.
        {
            const std::string enc = td::encode_payload("https://example.com/a?b=1#c", "Example\nSite\t\"quoted\"");
            const auto dec = td::decode_payload(enc.data(), enc.size());
            CHECK(enc == "https://example.com/a?b=1#c\nExample Site \"quoted\"" && dec && dec->url == "https://example.com/a?b=1#c" &&
                      dec->title == "Example Site \"quoted\"",
                  "tab payload: round trip keeps the url, newlines in the title become spaces");
            const std::string home = td::encode_payload("perow://settings/", "");
            const auto hd = td::decode_payload(home.data(), home.size());
            CHECK(hd && hd->url == "perow://settings/" && hd->title.empty() && td::decode_payload("http://x.test", 13) &&
                      td::decode_payload("HTTPS://X.TEST/p\nT", 18),
                  "tab payload: own pages, a bare url and an upper-case scheme are accepted");
            auto rej = [&](const std::string& s) { return !td::decode_payload(s.data(), s.size()); };
            CHECK(rej("javascript:alert(1)\nx") && rej("file:///etc/passwd\nx") && rej("data:text/html,hi\nx") && rej("ftp://x.test/\nx") &&
                      rej("goudp://room\nx") && rej("about:blank\nx") && rej("blob:https://x.test/1\nx"),
                  "tab payload: javascript:, file:, data:, ftp:, goudp:, about: and blob: are rejected");
            CHECK(rej("") && rej("garbage") && rej("\n\n") && rej("\nhttps://x.test") && rej("https://\nx") && rej("http://\nx") &&
                      rej("https://a b.test/\nx") && rej(std::string("https://x.test/") + std::string(1, '\0') + "y\nz") && rej("https://x.test/\rz\nt") &&
                      !td::decode_payload(nullptr, 5) && !td::decode_payload("https://x.test", 0),
                  "tab payload: garbage, empty, missing scheme target, whitespace and control characters are rejected");
            const std::string big_url = "https://x.test/" + std::string(td::kMaxUrlBytes, 'a');
            const std::string big_all = "https://x.test/\n" + std::string(td::kMaxPayloadBytes, 'T');
            CHECK(rej(big_url + "\nt") && rej(big_all) && td::encode_payload(big_url, "t").empty() &&
                      td::encode_payload("javascript:1", "t").empty() && td::encode_payload("https://x.test/\nfoo", "t").empty(),
                  "tab payload: oversized payloads and urls, and unsafe urls, are not encoded or decoded");
            const std::string longt = td::clean_title(std::string(300, 'x'));
            const std::string utf = td::clean_title(std::string(255, 'x') + "\xC3\xA9\xC3\xA9");  // e-acute straddles the limit
            CHECK(longt.size() == td::kMaxTitleBytes && utf.size() == 255 && td::clean_title("  a \n\n b  ") == "a b" &&
                      td::clean_title("\n\t ").empty(),
                  "tab payload: titles are trimmed, collapsed, and cut at 256 bytes on a character boundary");
            CHECK(td::transferable_url("https://a.test/x") && !td::transferable_url("https://") && !td::transferable_url("") &&
                      !td::transferable_url("https://a.test/\n") && std::string(td::kTabMime) == "application/x-horeyeus-tab",
                  "tab payload: transferable_url and the MIME type");
        }
    }

    if (run_vault_tests() != 0) return 1;
    if (run_data_import_tests() != 0) return 1;
    if (run_ai_tests() != 0) return 1;
    if (run_ai_net_tests() != 0) return 1;
    if (run_debug_log_tests() != 0) return 1;
    if (run_ai_service_tests() != 0) return 1;
    if (run_ai_page_tests() != 0) return 1;
    if (run_ai_bridge_tests() != 0) return 1;
    if (run_ai_browse_notes_tests() != 0) return 1;
    if (run_ai_notes_plan_tests() != 0) return 1;
    if (run_ai_local_setup_tests() != 0) return 1;

    if (run_passkey_tests() != 0) return 1;

    if (run_pkg1_tests() != 0) return 1;
    if (run_pkg2_tests() != 0) return 1;
    if (run_pkg3_tests() != 0) return 1;
    if (run_pkg4_tests() != 0) return 1;
    if (run_tools_tests() != 0) return 1;
    if (run_scripts_tests() != 0) return 1;
    if (run_notes_tests() != 0) return 1;
    if (run_logic_a_tests() != 0) return 1;
    if (run_logic_b_tests() != 0) return 1;
    if (run_logic_c_tests() != 0) return 1;
    if (run_logic_d_tests() != 0) return 1;
    if (run_logic_e_tests() != 0) return 1;
    if (run_r2_pages_tests() != 0) return 1;
    if (r2_import_tests() != 0) return 1;
    if (r2_vault_tests() != 0) return 1;
    if (run_b1_01_tests() != 0) return 1;
    if (run_b1_02_tests() != 0) return 1;
    if (run_b1_03_tests() != 0) return 1;
    if (run_b1_04_tests() != 0) return 1;
    if (run_b1_05_tests() != 0) return 1;
    if (run_b1_06_tests() != 0) return 1;
    if (run_b1_07_tests() != 0) return 1;
    if (run_b1_08_tests() != 0) return 1;
    if (run_b1_09_tests() != 0) return 1;
    if (run_b1_10_tests() != 0) return 1;
    if (run_b1_11_tests() != 0) return 1;
    if (run_b1_12_tests() != 0) return 1;
    if (run_b1_13_tests() != 0) return 1;
    if (run_b2_01_tests() != 0) return 1;
    if (run_b2_02_tests() != 0) return 1;
    if (run_b2_03_tests() != 0) return 1;
    if (run_b2_04_tests() != 0) return 1;
    if (run_b2_05_tests() != 0) return 1;
    if (run_b2_06_tests() != 0) return 1;
    if (run_b2_07_tests() != 0) return 1;
    if (run_b2_08_tests() != 0) return 1;
    if (run_b2_09_tests() != 0) return 1;
    if (run_b2_10_tests() != 0) return 1;
    if (run_b2_11_tests() != 0) return 1;
    if (run_b2_12_tests() != 0) return 1;
    if (run_b2_13_tests() != 0) return 1;
    if (run_b3_01_tests() != 0) return 1;
    if (run_b3_02_tests() != 0) return 1;
    if (run_b3_03_tests() != 0) return 1;
    if (run_b3_04_tests() != 0) return 1;
    if (run_b3_05_tests() != 0) return 1;
    if (run_b3_06_tests() != 0) return 1;
    if (run_b3_07_tests() != 0) return 1;
    if (run_b3_08_tests() != 0) return 1;
    if (run_b3_09_tests() != 0) return 1;
    if (run_b3_10_tests() != 0) return 1;
    if (run_b3_11_tests() != 0) return 1;
    if (run_b3_12_tests() != 0) return 1;
    if (run_b3_13_tests() != 0) return 1;
    if (run_f01_tests() != 0) return 1;
    if (run_f02_tests() != 0) return 1;
    if (run_f03_tests() != 0) return 1;
    if (run_f04_tests() != 0) return 1;
    if (run_f05_tests() != 0) return 1;

    std::cout << "[PASS] All " << g_passed << " PEROW tests passed!\n";
    return 0;
}

// ==================== PASSKEY TEST HELPERS ====================
namespace pk = horeyeus::passkeys;

namespace {

std::string bytes_hex(const pk::Bytes& b) {
    static const char* k = "0123456789abcdef";
    std::string s;
    for (uint8_t c : b) { s.push_back(k[c >> 4]); s.push_back(k[c & 15]); }
    return s;
}

pk::Bytes cbor_int(int64_t v) { pk::CborWriter w; w.integer(v); return w.out; }

#if defined(__linux__)
struct ScriptedResponse {
    bool ok = true;
    std::string pin;
    std::string confirm;
    size_t index = 0;
};

class ScriptedUi final : public pk::PromptUi {
public:
    std::vector<ScriptedResponse> script;
    std::vector<pk::PromptRequest> seen;
    bool prompt(const pk::PromptRequest& request, pk::PromptResult& result) override {
        seen.push_back(request);
        if (script.empty()) return false;
        ScriptedResponse r = script.front();
        script.erase(script.begin());
        if (!r.ok) return false;
        result.pin = r.pin;
        result.pin_confirm = r.confirm;
        result.account_index = r.index;
        return true;
    }
};

std::string create_request(const std::string& rp_id, const std::string& user_id_b64, const std::string& name,
                           const std::string& extra = "", const std::string& params = "[{\"type\":\"public-key\",\"alg\":-7}]") {
    return "{\"token\":\"t\",\"op\":\"create\",\"requestId\":\"r1\",\"timeout\":60000,\"publicKey\":{"
           "\"challenge\":\"Y2hhbGxlbmdlLWNyZWF0ZQ\",\"rp\":{\"name\":\"Example <Corp>\"" +
           (rp_id.empty() ? std::string() : ",\"id\":\"" + rp_id + "\"") +
           "},\"user\":{\"id\":\"" + user_id_b64 + "\",\"name\":\"" + name + "\",\"displayName\":\"" + name +
           " Display\"},\"pubKeyCredParams\":" + params + ",\"extensions\":{\"credProps\":true}" + extra + "}}";
}

std::string get_request(const std::string& allow_json = "[]", const std::string& rp = "example.com") {
    return "{\"token\":\"t\",\"op\":\"get\",\"requestId\":\"r2\",\"timeout\":60000,\"publicKey\":{"
           "\"challenge\":\"Z2V0LWNoYWxsZW5nZQ\",\"rpId\":\"" + rp + "\",\"allowCredentials\":" + allow_json + "}}";
}
#endif

}  // namespace

// ==================== PASSWORD VAULT TESTS ====================
static int run_vault_tests() {
#if defined(__linux__)
    namespace hy = horeyeus;
    std::error_code ec;
    const fs::path dir = hy::platform::temp_root_dir() / ("horeyeus_vault_test_" + std::to_string(hy::platform::current_pid()));
    fs::remove_all(dir, ec);
    const fs::path file = dir / "vault.bin";
    const auto slurp = [&] {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const std::string master = "correct horse battery";
    const std::string tricky = "p\"a\nss\\}{ word<>&";
    hy::passkeys::OpenSslCryptoBackend crypto;
    {
        hy::Vault v(crypto, file);
        CHECK(!v.exists() && !v.unlocked(), "new vault does not exist");
        CHECK(!v.create("short").empty() && !v.exists(), "vault: short master rejected");
        CHECK(v.create(master).empty() && v.exists() && v.unlocked(), "vault create");
        CHECK(!v.create(master).empty(), "vault: second create rejected");
        CHECK((fs::status(file).permissions() & fs::perms::all) == (fs::perms::owner_read | fs::perms::owner_write),
              "vault file is 0600");
        const std::string first = slurp();
        CHECK(v.add("https://Example.com/login", "alice", tricky).empty(), "vault add");
        CHECK(slurp().substr(24, 12) != first.substr(24, 12), "vault: fresh IV per write");
        CHECK(slurp().find("alice") == std::string::npos, "vault: nothing in clear text");
        CHECK(!v.add("not a host", "x", "y").empty() && !v.add("example.com", "x", "").empty(), "vault: bad entry rejected");
    }
    {
        hy::Vault v(crypto, file);
        const std::string before = slurp();
        CHECK(!v.unlock("wrong password").empty() && !v.unlocked(), "vault: wrong master rejected");
        CHECK(slurp() == before, "vault: wrong master leaves the file unchanged");
        CHECK(!v.add("example.com", "x", "y").empty() && v.list().empty() && slurp() == before, "vault: locked is read-only");
        CHECK(v.unlock(master).empty(), "vault unlock");
        auto all = v.list();
        CHECK(all.size() == 1 && all[0].host == "example.com" && all[0].username == "alice" && all[0].password == tricky,
              "vault round trip keeps newline, quote and braces");
        // Adding after a fresh unlock must keep the existing entries.
        CHECK(v.add("other.org", "bob", "b-secret").empty() && v.list().size() == 2, "vault keeps old entries");
        CHECK(v.for_host("example.com").size() == 1, "for_host exact match");
        CHECK(v.for_host("sub.example.com").empty() && v.for_host("example.co").empty() &&
                  v.for_host("example.com.evil.org").empty() && v.for_host("").empty(),
              "for_host: exact host only");
        CHECK(v.update(all[0].id, "example.com", "alice2", "").empty() &&
                  v.for_host("example.com")[0].password == tricky && v.for_host("example.com")[0].username == "alice2",
              "vault update with empty password keeps it");
        CHECK(v.update(all[0].id, "example.com", "alice2", "changed").empty() &&
                  v.for_host("example.com")[0].password == "changed",
              "vault update password");
        CHECK(!v.remove("nope").empty() && v.remove(all[0].id).empty() && v.list().size() == 1, "vault remove");
        v.lock();
        CHECK(!v.unlocked() && v.list().empty(), "vault lock");
    }
    {
        const std::string good = slurp();
        for (const size_t at : {size_t(0), size_t(10), size_t(30), good.size() - 1}) {
            std::string bad = good;
            bad[at] = static_cast<char>(bad[at] ^ 1);
            std::ofstream(file, std::ios::binary | std::ios::trunc) << bad;
            hy::Vault v(crypto, file);
            CHECK(!v.unlock(master).empty() && !v.unlocked() && slurp() == bad, "vault: tampered file rejected");
        }
    }
    {
        // Built-in "Password Manager" extension: off refuses everything and leaves the file alone.
        hy::Vault v(crypto, file);
        fs::remove(file, ec);
        CHECK(v.enabled() && v.create(master).empty() && v.add("other.org", "bob", "b-secret").empty(),
              "password manager is on by default");
        const std::string before = slurp();
        v.set_enabled(false);
        CHECK(!v.unlocked() && v.list().empty() && v.for_host("other.org").empty(), "password manager off: locked");
        CHECK(!v.unlock(master).empty() && !v.unlocked() && !v.add("example.com", "x", "y").empty() &&
                  !v.update("x", "example.com", "x", "y").empty() && !v.remove("x").empty(),
              "password manager off: unlock and changes refused");
        hy::Vault fresh(crypto, dir / "none.bin");
        fresh.set_enabled(false);
        CHECK(!fresh.create(master).empty() && !fresh.exists(), "password manager off: no new vault");
        CHECK(slurp() == before, "password manager off: vault file untouched");
        v.set_enabled(true);
        CHECK(v.unlock(master).empty() && v.list().size() == 1, "password manager back on: entries still there");

        hy::UserConfig off;
        CHECK(off.password_manager_enabled, "password_manager_enabled defaults to on");
        off.password_manager_enabled = false;
        const fs::path ini = dir / "config.ini";
        std::ofstream(ini) << off.export_config_text();
        hy::UserConfig back;
        std::ifstream in(ini);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("password_manager_enabled=0") != std::string::npos, "password manager setting is saved");

        hy::ExtensionsManager none;
        const std::string on_page = hy::build_settings_page_html(hy::UserConfig(), none, "extensions", nullptr,
                                                                 hy::AccountSession(), true);
        const std::string off_page = hy::build_settings_page_html(off, none, "extensions", nullptr, hy::AccountSession(), true);
        const std::string pwm_switch = "<input type=\"checkbox\" role=\"switch\" data-exs=\"pwm\" autocomplete=\"off\"";
        CHECK(on_page.find("id=\"builtin-passwords\"") != std::string::npos && on_page.find(pwm_switch + " checked>") != std::string::npos,
              "extensions page lists the built-in password manager");
        CHECK(off_page.find(pwm_switch + ">") != std::string::npos &&
                  off_page.find("href=\"perow://passwords/\"") == std::string::npos,
              "extensions page shows the password manager switched off");
        CHECK(on_page.find("ext_delete:builtin") == std::string::npos && !none.remove("builtin-passwords"),
              "built-in password manager cannot be uninstalled");
        CHECK(hy::build_settings_page_html(off, none, "extensions").find("builtin-passwords") == std::string::npos,
              "platforms without a vault do not list it");
        const std::string page_off =
            hy::build_passwords_page_html(true, true, {{"id1", "example.com", "alice", "s"}}, off);
        CHECK(page_off.find("turned off") != std::string::npos && page_off.find("alice") == std::string::npos &&
                  page_off.find("onsubmit") == std::string::npos,
              "passwords page is inert when off");
    }
    fs::remove_all(dir, ec);

    const std::string js = hy::build_vault_fill_script("example.com", "a\"b", "</script>\n'");
    CHECK(js.find("location.hostname!==h") != std::string::npos && js.find("</script>") == std::string::npos &&
              js.find("\"a\\\"b\"") != std::string::npos,
          "vault fill script: host re-checked, values JSON encoded");
    CHECK(hy::Vault::normalize_host("HTTPS://WWW.Example.com:8443/a?b") == "www.example.com" &&
              hy::Vault::normalize_host("https://example.com@evil.org/").empty(),
          "vault host normalisation");
    const hy::UserConfig cfg;
    const std::string page = hy::build_passwords_page_html(true, true, {{"id1", "example.com", "<img src=x>\"", "TOPSECRET"}}, cfg);
    CHECK(page.find("<img src=x>") == std::string::npos && page.find("&lt;img src=x&gt;&quot;") != std::string::npos &&
              page.find("TOPSECRET") == std::string::npos,
          "passwords page escapes values and never contains passwords");
#endif
    return 0;
}

static int run_data_import_tests() {
    namespace di = horeyeus::data_import;

    // Chromium passwords CSV (standard export header order).
    {
        const std::string csv =
            "name,url,username,password,note\n"
            "Example,https://example.com/,alice,\"p,a\"\"ss\",hello\n"
            "Multi,https://b.test/,bob,\"line1\nline2\",\n";
        auto logins = di::parse_passwords_csv(csv);
        CHECK(logins.size() == 2, "CSV: two records parsed");
        CHECK(logins[0].host == "https://example.com/" && logins[0].username == "alice" &&
                  logins[0].password == "p,a\"ss",
              "CSV: quoted comma and escaped quote decoded");
        CHECK(logins[1].password == "line1\nline2", "CSV: embedded newline inside quotes kept");
    }

    // Firefox CSV (login_uri / login_username / login_password header names).
    {
        const std::string csv =
            "\"url\",\"username\",\"password\"\n\"https://c.test\",\"carol\",\"pw\"\n";
        auto logins = di::parse_passwords_csv(csv);
        CHECK(logins.size() == 1 && logins[0].username == "carol" && logins[0].password == "pw",
              "CSV: fully quoted header and row");
    }

    // A CSV with no password column yields nothing.
    {
        auto logins = di::parse_passwords_csv("a,b\n1,2\n");
        CHECK(logins.empty(), "CSV: no password column -> empty");
    }

    // Chromium Bookmarks JSON tree is flattened, folders dropped, urls kept with titles.
    {
        const std::string json = R"({"roots":{"bookmark_bar":{"type":"folder","children":[
            {"type":"url","name":"A","url":"https://a.test/"},
            {"type":"folder","name":"sub","children":[{"type":"url","name":"B","url":"https://b.test/"}]}
        ]},"other":{"type":"folder","children":[{"type":"url","name":"C","url":"https://c.test/"}]}}})";
        horeyeus::passkeys::Json root;
        CHECK(horeyeus::passkeys::JsonParser(json, 50).parse(root), "bookmarks JSON parses");
        std::vector<di::ImportedBookmark> out;
        for (const auto& [k, v] : root.find("roots")->members) di::collect_chromium_bookmarks(v, out);
        CHECK(out.size() == 3, "bookmarks: three urls collected across nested folders");
        bool a = false, b = false, c = false;
        for (const auto& bm : out) {
            if (bm.url == "https://a.test/" && bm.title == "A") a = true;
            if (bm.url == "https://b.test/" && bm.title == "B") b = true;
            if (bm.url == "https://c.test/" && bm.title == "C") c = true;
        }
        CHECK(a && b && c, "bookmarks: titles and urls preserved");
    }

    // import_history de-duplicates, skips about:, persists, and reports the added count.
    {
        const fs::path dir = test_tmp_path("horeyeus_test_import_history");
        std::error_code ec;
        fs::remove_all(dir, ec);
        horeyeus::PrivacyManager pm;
        pm.init_directories(dir.string());
        const size_t added = pm.import_history({"https://x.test/", "about:blank", "https://x.test/", "https://y.test/"});
        CHECK(added == 2, "import_history: de-dupes and skips about:");
        CHECK(std::ifstream(dir / "history.txt").good(), "import_history: persisted history.txt");
        fs::remove_all(dir, ec);
    }

    // The import page offers CSV import only when a vault is available.
    {
        horeyeus::UserConfig cfg;
        const std::string with = horeyeus::build_import_page_html({}, cfg, true, true);
        const std::string without = horeyeus::build_import_page_html({}, cfg, false, false);
        CHECK(with.find("import_csv:") != std::string::npos, "import page: CSV import shown when vault available");
        CHECK(without.find("import_csv:") == std::string::npos, "import page: no CSV import without a vault");
    }
    return 0;
}

static int run_passkey_tests() {
    std::error_code ec;

    // ==================== BASE64URL ====================
    const std::pair<const char*, const char*> b64v[] = {
        {"", ""}, {"f", "Zg"}, {"fo", "Zm8"}, {"foo", "Zm9v"}, {"foob", "Zm9vYg"}, {"fooba", "Zm9vYmE"}, {"foobar", "Zm9vYmFy"}};
    for (const auto& v : b64v) {
        CHECK(pk::b64url_encode(std::string(v.first)) == v.second, "b64url_encode RFC 4648 vector " << v.first);
        pk::Bytes d;
        CHECK(pk::b64url_decode(v.second, d) && std::string(d.begin(), d.end()) == v.first, "b64url_decode vector " << v.second);
    }
    CHECK(pk::b64url_encode(pk::Bytes{0xfb, 0xff, 0xbf}) == "-_-_", "b64url uses the URL-safe alphabet");
    {
        pk::Bytes d;
        CHECK(pk::b64url_decode("Zg==", d) && d.size() == 1 && d[0] == 'f', "b64url_decode accepts trailing padding");
        CHECK(!pk::b64url_decode("Zm9v+", d) && !pk::b64url_decode("Z", d) && !pk::b64url_decode("Zm9v/w", d),
              "b64url_decode rejects the standard alphabet and impossible lengths");
    }

    // ==================== CBOR AND COSE BYTES ====================
    CHECK(bytes_hex(cbor_int(0)) == "00" && bytes_hex(cbor_int(23)) == "17" && bytes_hex(cbor_int(24)) == "1818" &&
              bytes_hex(cbor_int(500)) == "1901f4" && bytes_hex(cbor_int(70000)) == "1a00011170",
          "CBOR unsigned integer encodings");
    CHECK(bytes_hex(cbor_int(-1)) == "20" && bytes_hex(cbor_int(-7)) == "26" && bytes_hex(cbor_int(-24)) == "37" &&
              bytes_hex(cbor_int(-25)) == "3818" && bytes_hex(cbor_int(-257)) == "390100",
          "CBOR negative integer encodings");
    {
        pk::CborWriter w;
        w.text("fmt");
        w.bytes(pk::Bytes(32, 0xAB));
        w.map(0);
        CHECK(bytes_hex(w.out).rfind("63666d745820abab", 0) == 0 && w.out.back() == 0xa0 && w.out.size() == 4 + 2 + 32 + 1,
              "CBOR text/byte-string/map heads");
        const pk::Bytes x(32, 0x01), y(32, 0x02);
        const pk::Bytes cose = pk::cose_ec2_p256_key(x, y);
        const std::string expect = "a5010203262001215820" + bytes_hex(x) + "225820" + bytes_hex(y);
        CHECK(bytes_hex(cose) == expect && cose.size() == 77, "COSE EC2 key {1:2,3:-7,-1:1,-2:x,-3:y}");
        CHECK(pk::cose_ec2_p256_key(pk::Bytes(31, 1), y).empty(), "COSE key rejects bad coordinate sizes");

        // ==================== AUTHENTICATOR DATA LAYOUT ====================
        const pk::Bytes rp_hash(32, 0xAA);
        const pk::Bytes cred(16, 0x5C);
        const pk::Bytes ad = pk::build_auth_data(rp_hash, 0x45, 0x01020304u, &cred, &cose);
        CHECK(ad.size() == 37 + 16 + 2 + 16 + 77, "attested authData length");
        CHECK(pk::Bytes(ad.begin(), ad.begin() + 32) == rp_hash && ad[32] == 0x45 && ad[33] == 1 && ad[34] == 2 &&
                  ad[35] == 3 && ad[36] == 4,
              "authData rpIdHash | flags | signCount (big endian)");
        CHECK(std::equal(pk::kAaguid.begin(), pk::kAaguid.end(), ad.begin() + 37) && ad[53] == 0 && ad[54] == 16 &&
                  pk::Bytes(ad.begin() + 55, ad.begin() + 71) == cred && pk::Bytes(ad.begin() + 71, ad.end()) == cose,
              "authData attestedCredentialData aaguid | credIdLen | credId | COSE key");
        const pk::Bytes plain = pk::build_auth_data(rp_hash, 0x05, 7);
        CHECK(plain.size() == 37 && plain[32] == 0x05 && plain[36] == 7, "assertion authData is 37 bytes");
        const pk::Bytes att = pk::build_attestation_object_none(ad);
        CHECK(bytes_hex(pk::Bytes(att.begin(), att.begin() + 30)) ==
                  "a363666d74646e6f6e656761747453746d74a068617574684461746158" + bytes_hex(pk::Bytes{static_cast<uint8_t>(ad.size())}) &&
                  pk::Bytes(att.begin() + 30, att.end()) == ad,
              "attestationObject {fmt:none, attStmt:{}, authData}");
    }

    // ==================== CLIENT DATA JSON AND ESCAPING ====================
    CHECK(pk::build_client_data_json("webauthn.get", "abc-_", "https://example.com") ==
              "{\"type\":\"webauthn.get\",\"challenge\":\"abc-_\",\"origin\":\"https://example.com\",\"crossOrigin\":false}",
          "clientDataJSON field order and challenge kept verbatim");
    CHECK(pk::build_client_data_json("webauthn.create", "c", std::string("a\"b\\c\x01\n</") + "\xE2\x80\xA8") ==
              "{\"type\":\"webauthn.create\",\"challenge\":\"c\",\"origin\":\"a\\\"b\\\\c\\u0001\\u000a</\xE2\x80\xA8\",\"crossOrigin\":false}",
          "clientDataJSON uses WebAuthn CCDToString escaping");
    CHECK(pk::json_quote(std::string("</script>&\xE2\x80\xA8\xE2\x80\xA9\"")) == "\"\\u003c/script\\u003e\\u0026\\u2028\\u2029\\\"\"",
          "json_quote is safe to splice into JavaScript");
    CHECK(pk::json_quote(std::string("bad\xC3(utf8")) == "\"bad\xEF\xBF\xBD(utf8\"", "json_quote replaces invalid UTF-8");
    {
        pk::Json j;
        CHECK(pk::json_parse("{\"a\":[1,-2.5,true,null,\"x\\u00e9\\ud83d\\ude00\"],\"b\":{}}", j) &&
                  j.find("a")->items.size() == 5 && j.find("a")->items[4].string == "x\xC3\xA9\xF0\x9F\x98\x80",
              "JSON parser handles arrays, numbers, escapes and surrogate pairs");
        CHECK(!pk::json_parse("{\"a\":1,}", j) && !pk::json_parse("[1] x", j) && !pk::json_parse("{\"a\":\"\x01\"}", j),
              "JSON parser rejects trailing commas, garbage and raw control characters");
    }

    // ==================== RP ID VALIDATION ====================
    struct RpCase { const char* origin; const char* rp; bool present; bool ok; const char* expect_rp; const char* expect_origin; };
    const RpCase cases[] = {
        {"https://example.com/login?x=1", "", false, true, "example.com", "https://example.com"},
        {"https://login.example.com/path", "example.com", true, true, "example.com", "https://login.example.com"},
        {"https://example.com", "EXAMPLE.COM", true, true, "example.com", "https://example.com"},
        {"https://example.com:443/", "", false, true, "example.com", "https://example.com"},
        {"https://example.com:8443/", "", false, true, "example.com", "https://example.com:8443"},
        {"https://user:pw@example.com/", "", false, true, "example.com", "https://example.com"},
        {"http://localhost:8080/", "", false, true, "localhost", "http://localhost:8080"},
        {"http://127.0.0.1:3000/", "", false, true, "127.0.0.1", "http://127.0.0.1:3000"},
        {"https://user.github.io/", "", false, true, "user.github.io", "https://user.github.io"},
        {"https://example.com", "login.example.com", true, false, "", ""},
        {"https://notexample.com", "example.com", true, false, "", ""},
        {"https://a.b.example.com", "com", true, false, "", ""},
        {"https://example.com", "", true, false, "", ""},
        {"http://example.com", "", false, false, "", ""},
        {"https://192.168.1.10", "", false, false, "", ""},
        {"https://1.2.3.4", "3.4", true, false, "", ""},
        {"https://foo.1.2.3.4", "3.4", true, false, "", ""},
        {"https://[::1]/", "", false, false, "", ""},
        {"http://127.0.0.1:3000/", "0.0.1", true, false, "", ""},
        {"https://foo.co.uk", "co.uk", true, false, "", ""},
        {"https://user.github.io", "github.io", true, false, "", ""},
        {"https://site.pages.dev", "pages.dev", true, false, "", ""},
        {"https://w.workers.dev", "workers.dev", true, false, "", ""},
        {"https://shop.com.au", "com.au", true, false, "", ""},
        {"file:///etc/hosts", "", false, false, "", ""},
        {"perow://home/", "", false, false, "", ""},
        {"about:blank", "", false, false, "", ""},
        {"https://exa mple.com", "", false, false, "", ""},
    };
    for (const auto& c : cases) {
        const pk::RpIdResult r = pk::resolve_rp_id(c.origin, c.rp, c.present);
        CHECK(r.ok == c.ok, "rpId case " << c.origin << " / " << c.rp << " expected ok=" << c.ok << " (" << r.message << ")");
        if (c.ok) CHECK(r.rp_id == c.expect_rp && r.origin == c.expect_origin, "rpId case " << c.origin << " resolves " << r.rp_id << " " << r.origin);
        else CHECK(r.error_name == "SecurityError" && !r.message.empty(), "rejected rpId case reports SecurityError");
    }

    // ==================== SHIM ENVELOPE AND SOURCE ====================
    {
        const std::string tok = "tok_ABC-123";
        {
            const pk::ShimEnvelope env = pk::parse_shim_envelope(
                "{\"token\":\"tok_ABC-123\",\"op\":\"get\",\"requestId\":\"abc_-1\",\"origin\":\"https://a.example:8443\"}", tok);
            CHECK(env.ok && env.origin == "https://a.example:8443", "valid envelope accepted (with the shim's document origin)");
        }
        CHECK(!pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"get\",\"requestId\":\"abc\"}", tok).ok,
              "create/get envelope without the document origin rejected");
        CHECK(!pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"create\",\"requestId\":\"abc\",\"origin\":\"https://a.example/\"}", tok).ok &&
                  !pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"get\",\"requestId\":\"abc\",\"origin\":\"null\"}", tok).ok,
              "envelope origin must be a serialized origin");
        CHECK(pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"cancel\",\"requestId\":\"abc\"}", tok).ok, "cancel needs no origin");
        CHECK(!pk::parse_shim_envelope("{\"token\":\"nope\",\"op\":\"get\",\"requestId\":\"abc\"}", tok).ok, "envelope without the session token rejected");
        CHECK(!pk::parse_shim_envelope("{\"op\":\"get\",\"requestId\":\"abc\"}", tok).ok, "envelope missing the token rejected");
        CHECK(!pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"delete\",\"requestId\":\"abc\"}", tok).ok, "unknown op rejected");
        CHECK(!pk::parse_shim_envelope("{\"token\":\"tok_ABC-123\",\"op\":\"get\",\"requestId\":\"a');x('\"}", tok).ok, "unsafe requestId rejected");
        CHECK(!pk::parse_shim_envelope("{\"token\":\"\",\"op\":\"get\",\"requestId\":\"abc\"}", "").ok, "empty session token never matches");
        const std::string js = pk::build_shim_delivery_script("abc", "{\"x\":\"</script>\\u2028\"}");
        CHECK(js.find('<') == std::string::npos && js.find("\"abc\"") != std::string::npos, "delivery script JSON-encodes its values");
        const std::string shim = pk::build_passkey_shim_script("SeSsIoN_tok", false);
        CHECK(shim.find("var TOKEN = \"SeSsIoN_tok\";") != std::string::npos && shim.find("var FORCE = false;") != std::string::npos &&
                  shim.find("__HOREYEUS_PK_") == std::string::npos && shim.find("horeyeusPasskey") != std::string::npos,
              "shim bakes in the session token and the install policy");
        CHECK(pk::build_passkey_shim_script("t", true).find("var FORCE = true;") != std::string::npos, "shim force-install flag (macOS)");
        CHECK(shim.find("ORIGIN = String(window.location.origin)") != std::string::npos && shim.find("\"origin\":'") != std::string::npos,
              "shim captures location.origin at document start and sends it");
        CHECK(shim.find("window.top !== window.self") != std::string::npos && shim.find("@internal") == std::string::npos &&
                  shim.find("messageHandlers.horeyeus.") == std::string::npos,
              "shim is top-frame only and never touches the privileged bridge");
    }

    // ==================== DISPLAY STRING SANITIZER ====================
    {
        CHECK(pk::sanitize_display_text("Evil\n\nSite (passkey is bound to): bank.example\r\nVerified") ==
                  "Evil Site (passkey is bound to): bank.example Verified",
              "sanitizer collapses newlines into one line");
        CHECK(pk::sanitize_display_text("a\xE2\x80\xAE" "cba\xE2\x80\x8B" "x\xE2\x81\xA6y\x01\x7f") == "acbaxy",
              "sanitizer strips RLO, zero-width, isolates and controls");
        const std::string longname(100, 'n');
        const std::string cut = pk::sanitize_display_text(longname);
        CHECK(pk::utf8_length(cut) == 65 && cut.substr(cut.size() - 3) == "\xE2\x80\xA6", "sanitizer limits to 64 chars + ellipsis");
        CHECK(pk::account_label("bob\nAccount: admin", "") == "bob Account: admin", "account labels are sanitized too");
        std::string secret = "123456";
        const char* buf = secret.data();
        std::string dst;
        pk::take_secret(dst, secret);
        CHECK(dst == "123456" && secret.empty() && buf[0] == 0 && buf[5] == 0, "take_secret copies then wipes the source buffer (SSO)");
    }

    // ==================== DOCUMENT TRACKER (REGRESSION: LOADING-URI ORIGIN SPOOF) ====================
    {
        pk::DocumentTracker docs;
        int view_obj = 0;
        const void* v = &view_obj;
        long long now = 5000000;
        CHECK(!docs.begin(v, "https://evil.example", now).ok, "no committed document -> refused");
        docs.navigation(v, pk::NavEvent::Started);
        docs.navigation(v, pk::NavEvent::Committed, "https://evil.example/login?x=1");
        const pk::DocTicket t1 = docs.begin(v, "https://evil.example", now);
        CHECK(t1.ok && t1.origin == "https://evil.example", "ticket carries the committed origin");
        // The page starts a navigation to the victim; the view's active URI is now the victim's, the
        // document still running (and sending) is evil.example.
        docs.navigation(v, pk::NavEvent::Started);
        CHECK(!docs.still_current(v, t1), "navigation start invalidates an open ceremony (no reply after it)");
        const pk::DocTicket t2 = docs.begin(v, "https://evil.example", now);
        CHECK(t2.ok && t2.origin == "https://evil.example", "during a provisional load the origin stays the committed one");
        CHECK(!pk::resolve_rp_id(t2.origin, "google.com", true).ok, "so a victim rpId is refused while the victim URL loads");
        CHECK(!docs.begin(v, "https://www.google.com", now).ok, "a claimed origin other than the committed one is refused");
        docs.navigation(v, pk::NavEvent::Redirected);
        CHECK(!docs.still_current(v, t2), "a redirect invalidates too");
        docs.navigation(v, pk::NavEvent::Committed, "https://www.google.com/");
        const pk::DocTicket late = docs.begin(v, "https://evil.example", now);
        CHECK(!late.ok && !late.doc_ok && !docs.still_current(v, late), "a late message from the replaced document is refused");
        const pk::DocTicket t3 = docs.begin(v, "https://www.google.com", now);
        CHECK(t3.ok && docs.still_current(v, t3), "the new document gets its own ticket");
        // Back-off after a dismissed prompt; reloading the same origin keeps it, another origin clears it.
        docs.record_dismissal(v, t3.origin, now);
        const pk::DocTicket blocked = docs.begin(v, "https://www.google.com", now + 9000);
        CHECK(!blocked.ok && blocked.doc_ok && docs.still_current(v, blocked) && blocked.error.find("paused") != std::string::npos,
              "dismissed prompt -> site paused 10 s (the refusal can still be delivered to that document)");
        CHECK(docs.begin(v, "https://www.google.com", now + 10001).ok, "pause ends after 10 s");
        docs.record_dismissal(v, t3.origin, now + 10001);
        docs.navigation(v, pk::NavEvent::Committed, "https://www.google.com/again");
        CHECK(!docs.begin(v, "https://www.google.com", now + 10001 + 19000).ok &&
                  docs.begin(v, "https://www.google.com", now + 10001 + 20001).ok,
              "second dismissal doubles the pause and a same-origin reload keeps it");
        docs.record_dismissal(v, t3.origin, now + 40000);
        docs.navigation(v, pk::NavEvent::Committed, "https://other.example/");
        CHECK(docs.begin(v, "https://other.example", now + 40001).ok, "committing another origin clears the pause");
        docs.record_dismissal(v, "https://other.example", now + 40001);
        docs.record_success(v);
        CHECK(docs.begin(v, "https://other.example", now + 40002).ok, "a successful ceremony clears the pause");
        docs.forget(v);
        CHECK(!docs.begin(v, "https://other.example", now).ok, "forgotten view -> refused");
        CHECK(pk::reply_is_success("{\"ok\":true,\"credential\":{}}") && !pk::reply_is_success(pk::error_reply("NotAllowedError", "x")),
              "reply_is_success");
    }

#if defined(__linux__)
    // ==================== OPENSSL BACKEND PRIMITIVES ====================
    pk::OpenSslCryptoBackend crypto;
    CHECK(bytes_hex(crypto.hash(std::string("abc"))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256 test vector");
    {
        pk::Bytes out;
        CHECK(crypto.pbkdf2_sha256("password", pk::to_bytes("salt"), 1, 32, out) &&
                  bytes_hex(out) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b",
              "PBKDF2-HMAC-SHA256 test vector");
        CHECK(bytes_hex(pk::hmac_sha256(crypto, pk::Bytes(20, 0x0b), pk::to_bytes("Hi There"))) ==
                  "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
              "HMAC-SHA256 RFC 4231 test case 1");
        pk::Bytes hsalt, hinfo;
        for (int i = 0; i <= 0x0c; ++i) hsalt.push_back(static_cast<uint8_t>(i));
        for (int i = 0xf0; i <= 0xf9; ++i) hinfo.push_back(static_cast<uint8_t>(i));
        CHECK(bytes_hex(pk::hkdf_sha256(crypto, pk::Bytes(22, 0x0b), hsalt, hinfo, 42)) ==
                  "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865",
              "HKDF-SHA256 RFC 5869 test case 1");
        const pk::Bytes key(32, 0x11), iv(12, 0x22), aad = pk::to_bytes("aad");
        pk::Bytes ct, pt;
        CHECK(crypto.aes256gcm_encrypt(key, iv, aad, pk::to_bytes("secret"), ct) && ct.size() == 6 + 16, "AES-256-GCM encrypt");
        CHECK(crypto.aes256gcm_decrypt(key, iv, aad, ct, pt) && pt == pk::to_bytes("secret"), "AES-256-GCM round trip");
        ct[0] ^= 1;
        CHECK(!crypto.aes256gcm_decrypt(key, iv, aad, ct, pt), "AES-256-GCM rejects tampered ciphertext");
        CHECK(!crypto.aes256gcm_decrypt(pk::Bytes(32, 0x12), iv, aad, pk::Bytes(22, 0), pt), "AES-256-GCM rejects the wrong key");
    }

    // ==================== AUTHENTICATOR CREATE AND GET, PIN RULES, STORE ====================
    const fs::path pk_dir = test_tmp_path("horeyeus_test_passkeys");
    fs::remove_all(pk_dir, ec);
    const fs::path store_path = pk_dir / "passkeys.json";
    pk::Authenticator auth(crypto, store_path);
    auth.set_new_pin_iterations(1000);
    long long fake_now = 1000000;
    auth.set_clock([&fake_now] { return fake_now; });
    pk::CeremonyContext ctx;
    ctx.origin_url = "https://login.example.com/signup";
    ctx.private_mode = true;
    const std::string pin = "correct horse";

    ScriptedUi ui;
    ui.script = {{true, "123", "123"}, {true, "12345678", "12345678"}, {true, "abcdefgh", "abcdefgX"}, {true, pin, pin}};
    const std::string alice_uid = pk::b64url_encode(std::string("alice-user-id"));
    std::string reply = auth.handle(create_request("example.com", alice_uid, "alice"), ctx, ui);
    pk::Json rj;
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok"), "create succeeds after PIN setup: " << reply);
    CHECK(ui.seen.size() == 4 && ui.seen[0].setup_pin && ui.seen[0].error.empty() &&
              ui.seen[0].pin_rule.find("8") != std::string::npos && ui.seen[1].error.find("at least 8") != std::string::npos &&
              ui.seen[2].error.find("only digits") != std::string::npos && ui.seen[3].error.find("do not match") != std::string::npos,
          "first use asks to set a PIN (no keyring: min 8 chars, not only digits, confirmation)");
    CHECK(ui.seen[0].kind == pk::CeremonyKind::Create && ui.seen[0].rp_id == "example.com" &&
              ui.seen[0].origin == "https://login.example.com" && ui.seen[0].private_mode && ui.seen[0].user_name == "alice" &&
              ui.seen[0].rp_name == "Example <Corp>",
          "prompt shows origin, rpId, account and the Isolation/Tor note");
    const pk::Json& cred = *rj.find("credential");
    const pk::Json& resp = *cred.find("response");
    const std::string alice_id = cred.get_string("id");
    pk::Bytes alice_raw, att, cdj, alice_spki;
    CHECK(pk::b64url_decode(alice_id, alice_raw) && alice_raw.size() == 16 && cred.get_string("rawId") == alice_id &&
              cred.get_string("type") == "public-key" && cred.get_string("authenticatorAttachment") == "platform",
          "credential id is 16 random bytes, platform attachment");
    CHECK(pk::b64url_decode(resp.get_string("attestationObject"), att) && att.size() > 30 && att[28] == 0x58,
          "attestationObject decodes");
    const pk::Bytes ad(att.begin() + 30, att.end());
    CHECK(ad.size() == att[29] && ad.size() == 37 + 18 + 16 + 77, "attestationObject carries the attested authData");
    CHECK(pk::Bytes(ad.begin(), ad.begin() + 32) == crypto.hash(std::string("example.com")) && ad[32] == 0x45 &&
              ad[33] == 0 && ad[34] == 0 && ad[35] == 0 && ad[36] == 0,
          "create authData: rpIdHash, flags UP|UV|AT, signCount 0");
    CHECK(pk::Bytes(ad.begin() + 55, ad.begin() + 71) == alice_raw, "authData credential id matches the credential");
    CHECK(pk::b64url_decode(resp.get_string("publicKey"), alice_spki) && alice_spki.size() == 91 &&
              alice_spki[alice_spki.size() - 65] == 0x04 &&
              pk::Bytes(alice_spki.end() - 64, alice_spki.end() - 32) == pk::Bytes(ad.begin() + 71 + 10, ad.begin() + 71 + 42) &&
              pk::Bytes(alice_spki.end() - 32, alice_spki.end()) == pk::Bytes(ad.end() - 32, ad.end()),
          "COSE x/y match the SPKI public key");
    CHECK(resp.get_number("publicKeyAlgorithm") == -7 && resp.find("transports")->items.size() == 1 &&
              resp.find("transports")->items[0].string == "internal" && resp.get_string("authenticatorData") == pk::b64url_encode(ad),
          "create response exposes alg -7, transports [internal], authenticatorData");
    CHECK(cred.find("clientExtensionResults")->find("credProps")->get_bool("rk"), "credProps extension -> {rk:true}");
    CHECK(pk::b64url_decode(resp.get_string("clientDataJSON"), cdj) &&
              std::string(cdj.begin(), cdj.end()) ==
                  "{\"type\":\"webauthn.create\",\"challenge\":\"Y2hhbGxlbmdlLWNyZWF0ZQ\",\"origin\":\"https://login.example.com\",\"crossOrigin\":false}",
          "clientDataJSON uses the native origin and the page's challenge");

    // Store file: 0600, KDF parameters, PIN verifier, wrapped key.
    {
        auto perms = fs::status(store_path, ec).permissions();
        CHECK(!ec && (perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "passkeys.json is mode 0600");
        pk::PasskeyStoreData d;
        std::string err;
        CHECK(pk::PasskeyStore(store_path).load(d, &err) && d.has_pin() && d.iterations == 1000 && d.entries.size() == 1,
              "store reloads with PIN verifier and KDF parameters: " << err);
        const pk::PasskeyEntry& e = d.entries[0];
        CHECK(e.cred_id == alice_id && e.rp_id == "example.com" && e.user_handle == alice_uid && e.user_name == "alice" &&
                  e.display_name == "alice Display" && e.alg == -7 && e.sign_count == 0 && e.created_at > 0 && !e.priv_enc.empty() &&
                  !e.iv.empty() && e.key_ref.empty(),
              "store entry fields");
        std::ifstream in(store_path);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("PBKDF2-HMAC-SHA256") != std::string::npos && text.find("BEGIN") == std::string::npos,
              "store names the KDF and holds no plaintext key");
        // Save/load round trip is lossless.
        CHECK(pk::PasskeyStore(pk_dir / "copy.json").save(d, &err), "store save");
        pk::PasskeyStoreData d2;
        CHECK(pk::PasskeyStore(pk_dir / "copy.json").load(d2, &err) && d2.salt == d.salt && d2.verifier == d.verifier &&
                  d2.entries.size() == 1 && d2.entries[0].priv_enc == e.priv_enc && d2.entries[0].public_key == e.public_key,
              "store round trip");
        bool tmp_left = false;
        for (const auto& f : fs::directory_iterator(pk_dir, ec)) if (f.path().string().find(".tmp-") != std::string::npos) tmp_left = true;
        CHECK(!tmp_left, "atomic store write leaves no temp files");
    }

    // excludeCredentials match -> InvalidStateError only after the user consented (no PIN); cancel -> NotAllowedError.
    ui.seen.clear();
    const std::string exclude_alice = ",\"excludeCredentials\":[{\"type\":\"public-key\",\"id\":\"" + alice_id + "\"}]";
    ui.script = {{true, "", ""}};
    reply = auth.handle(create_request("example.com", alice_uid, "alice", exclude_alice), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "InvalidStateError" && ui.seen.size() == 1 &&
              ui.seen[0].consent_only && !ui.seen[0].pin_required && ui.seen[0].notice.find("already has") != std::string::npos,
          "excludeCredentials match -> consent prompt, then InvalidStateError");
    ui.seen.clear();
    reply = auth.handle(create_request("example.com", alice_uid, "alice", exclude_alice), ctx, ui);  // empty script = cancel
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && ui.seen.size() == 1,
          "excludeCredentials match never answers without user interaction");
    ui.seen.clear();
    reply = auth.handle(create_request("example.com", alice_uid, "x\\n\\nSite: bank.example\\u202e"), ctx, ui);
    CHECK(ui.seen.size() == 1 && ui.seen[0].user_name.find('\n') == std::string::npos &&
              ui.seen[0].user_name.find("\xE2\x80\xAE") == std::string::npos,
          "page-supplied user.name reaches the prompt as one sanitized line");
    ui.seen.clear();
    reply = auth.handle(create_request("example.com", alice_uid, "alice", "", "[{\"type\":\"public-key\",\"alg\":-257}]"), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotSupportedError", "no ES256 in pubKeyCredParams -> NotSupportedError");
    reply = auth.handle(create_request("evil.com", alice_uid, "alice"), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "SecurityError" && ui.seen.empty(), "foreign rp.id -> SecurityError");

    // Second credential (bob); wrong PIN once, then right.
    ui.script = {{true, "wrong-pin", ""}, {true, pin, ""}};
    const std::string bob_uid = pk::b64url_encode(std::string("bob-user-id"));
    reply = auth.handle(create_request("", bob_uid, "bob"), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok"), "second create (rpId defaults to the origin host) " << reply);
    CHECK(ui.seen.size() == 2 && !ui.seen[0].setup_pin && ui.seen[1].error.find("Wrong PIN") != std::string::npos,
          "wrong PIN is reported and retried");
    CHECK(rj.find("credential")->find("response")->get_string("attestationObject").size() > 0, "bob attestation present");
    const std::string bob_id = rj.find("credential")->get_string("id");
    pk::Bytes bob_spki;
    CHECK(pk::b64url_decode(rj.find("credential")->find("response")->get_string("publicKey"), bob_spki), "bob public key decodes");
    // bob's rpId defaulted to login.example.com; register one more on example.com for the chooser test.
    ui.script = {{true, pin, ""}};
    const std::string carol_uid = pk::b64url_encode(std::string("carol-user-id"));
    reply = auth.handle(create_request("example.com", carol_uid, "carol"), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok"), "third create");
    const std::string carol_id = rj.find("credential")->get_string("id");
    pk::Bytes carol_spki;
    CHECK(pk::b64url_decode(rj.find("credential")->find("response")->get_string("publicKey"), carol_spki), "carol public key decodes");

    // get: chooser with two example.com accounts; pick carol (index 1).
    ui.seen.clear();
    ui.script = {{true, pin, "", 1}};
    reply = auth.handle(get_request(), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok"), "get succeeds " << reply);
    CHECK(ui.seen.size() == 1 && ui.seen[0].kind == pk::CeremonyKind::Get && ui.seen[0].accounts.size() == 2 &&
              ui.seen[0].accounts[1].find("carol") != std::string::npos && ui.seen[0].rp_id == "example.com",
          "get offers an account chooser for several passkeys");
    {
        const pk::Json& c = *rj.find("credential");
        const pk::Json& r = *c.find("response");
        pk::Bytes gad, gcdj, sig, uh;
        CHECK(c.get_string("id") == carol_id && pk::b64url_decode(r.get_string("authenticatorData"), gad) &&
                  pk::b64url_decode(r.get_string("clientDataJSON"), gcdj) && pk::b64url_decode(r.get_string("signature"), sig) &&
                  pk::b64url_decode(r.get_string("userHandle"), uh),
              "assertion fields decode");
        CHECK(gad.size() == 37 && gad[32] == 0x05 && gad[36] == 1 && pk::Bytes(gad.begin(), gad.begin() + 32) == crypto.hash(std::string("example.com")),
              "assertion authData: flags UP|UV, signCount 1");
        CHECK(std::string(uh.begin(), uh.end()) == "carol-user-id", "assertion returns the userHandle");
        CHECK(std::string(gcdj.begin(), gcdj.end()) ==
                  "{\"type\":\"webauthn.get\",\"challenge\":\"Z2V0LWNoYWxsZW5nZQ\",\"origin\":\"https://login.example.com\",\"crossOrigin\":false}",
              "assertion clientDataJSON");
        pk::Bytes msg = gad;
        const pk::Bytes h = crypto.hash(gcdj);
        msg.insert(msg.end(), h.begin(), h.end());
        CHECK(sig.size() >= 8 && sig[0] == 0x30, "signature is DER");
        CHECK(pk::OpenSslCryptoBackend::verify_es256(carol_spki, msg, sig), "ES256 signature verifies with OpenSSL");
        CHECK(!pk::OpenSslCryptoBackend::verify_es256(alice_spki, msg, sig), "signature does not verify under another key");
        msg[0] ^= 1;
        CHECK(!pk::OpenSslCryptoBackend::verify_es256(carol_spki, msg, sig), "signature binds authData");
    }

    // allowCredentials narrows to alice; signCount persists and increments.
    ui.seen.clear();
    ui.script = {{true, pin, ""}, {true, pin, ""}};
    const std::string allow_alice = "[{\"type\":\"public-key\",\"id\":\"" + alice_id + "\"}]";
    reply = auth.handle(get_request(allow_alice), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok") && rj.find("credential")->get_string("id") == alice_id &&
              ui.seen.size() == 1 && ui.seen[0].accounts.size() == 1,
          "allowCredentials filters candidates");
    reply = auth.handle(get_request(allow_alice), ctx, ui);
    {
        pk::Bytes gad;
        CHECK(pk::json_parse(reply, rj) && pk::b64url_decode(rj.find("credential")->find("response")->get_string("authenticatorData"), gad) &&
                  gad.size() == 37 && gad[36] == 2,
              "signCount increments per assertion");
        pk::PasskeyStoreData d;
        pk::PasskeyStore(store_path).load(d);
        bool persisted = false;
        for (const auto& e : d.entries) if (e.cred_id == alice_id && e.sign_count == 2) persisted = true;
        CHECK(persisted, "signCount is persisted");
    }
    ui.seen.clear();
    reply = auth.handle(get_request("[{\"type\":\"public-key\",\"id\":\"" + bob_id + "\"}]"), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && ui.seen.size() == 1 &&
              ui.seen[0].notice_only && ui.seen[0].accounts.empty(),
          "a passkey for another rpId is never offered (notice shown before NotAllowedError)");
    ui.seen.clear();
    {
        pk::CeremonyContext other;
        other.origin_url = "https://other.org/";
        reply = auth.handle(get_request("[]", "other.org"), other, ui);
        CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && ui.seen.size() == 1 && ui.seen[0].notice_only &&
                  ui.seen[0].notice.find("no passkey for other.org") != std::string::npos &&
                  rj.get_string("message") == "The operation either timed out or was not allowed.",
              "no credential -> notice, then the same NotAllowedError as a cancel (no silent existence probe)");
    }
    ui.script = {{false, "", ""}};
    reply = auth.handle(get_request(), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError", "cancelled prompt -> NotAllowedError");

    // 5 wrong PINs -> 60 s lockout (no prompt while locked), then usable again.
    ui.seen.clear();
    ui.script = {{true, "bad1", ""}, {true, "bad2", ""}, {true, "bad3", ""}, {true, "bad4", ""}, {true, "bad5", ""}};
    reply = auth.handle(get_request(allow_alice), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && ui.seen.size() == 5 && auth.is_locked_out(),
          "five wrong PINs lock the authenticator");
    ui.seen.clear();
    ui.script = {{true, pin, ""}};
    reply = auth.handle(get_request(allow_alice), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && ui.seen.size() == 1 &&
              ui.seen[0].notice_only && rj.get_string("message").find("Try again") != std::string::npos,
          "locked authenticator refuses with a notice and never asks for a PIN");
    ui.script = {{true, pin, ""}};
    fake_now += pk::kLockoutMs + 1000;
    reply = auth.handle(get_request(allow_alice), ctx, ui);
    CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok") && !auth.is_locked_out(), "lockout expires after 60 s");

    // Malformed requests.
    reply = auth.handle("not json", ctx, ui);
    CHECK(pk::json_parse(reply, rj) && !rj.get_bool("ok", true) && rj.get_string("name") == "TypeError", "malformed request rejected");
    {
        pk::CeremonyContext insecure;
        insecure.origin_url = "http://example.com/";
        reply = auth.handle(get_request(), insecure, ui);
        CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "SecurityError", "insecure origin -> SecurityError");
    }

    // Delete + corrupt store handling.
    CHECK(auth.delete_credential(carol_id) && auth.list_credentials().size() == 2, "delete_credential removes one passkey");
    {
        std::ofstream(store_path, std::ios::trunc) << "{corrupt";
        ui.script = {{true, pin, pin}};
        reply = auth.handle(create_request("example.com", alice_uid, "alice"), ctx, ui);
        std::ifstream in(store_path);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "UnknownError" && text == "{corrupt",
              "a corrupt store is reported and never overwritten");
    }

    // ==================== PIN KEK BOUND TO OS SECRET ====================
    {
        struct FakeOs final : pk::OsSecretStore {
            bool avail = true;
            bool fail_store = false;
            std::map<std::string, pk::Bytes> items;
            std::string provider() const override { return "fake-keyring"; }
            bool available() override { return avail; }
            bool store(const std::string& id, const pk::Bytes& sec) override {
                if (fail_store) return false;
                items[id] = sec;
                return true;
            }
            bool load(const std::string& id, pk::Bytes& sec) override {
                auto it = items.find(id);
                if (!avail || it == items.end()) return false;
                sec = it->second;
                return true;
            }
        };
        FakeOs os;
        const fs::path bound_path = pk_dir / "bound.json";
        pk::Authenticator ba(crypto, bound_path);
        ba.set_new_pin_iterations(1000);
        ba.set_os_secret_store(&os);
        ScriptedUi bui;
        bui.script = {{true, "12345", "12345"}, {true, "123456", "123456"}};
        reply = ba.handle(create_request("example.com", alice_uid, "alice"), ctx, bui);
        CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok") && bui.seen.size() == 2 && bui.seen[0].pin_rule.find("6") != std::string::npos &&
                  bui.seen[1].error.find("at least 6") != std::string::npos,
              "with a keyring secret a 6-character PIN is accepted: " << reply);
        pk::PasskeyStoreData d;
        CHECK(pk::PasskeyStore(bound_path).load(d) && d.os_secret_provider == "fake-keyring" && !d.os_secret_id.empty() &&
                  os.items.count(d.os_secret_id) == 1 && os.items[d.os_secret_id].size() == 32,
              "store records the keyring binding (provider + id, never the secret)");
        {
            pk::Bytes salt, iv, ct, kek, plain;
            CHECK(pk::b64url_decode(d.salt, salt) && pk::b64url_decode(d.verifier_iv, iv) && pk::b64url_decode(d.verifier, ct) &&
                      crypto.pbkdf2_sha256("123456", salt, d.iterations, 32, kek) &&
                      !crypto.aes256gcm_decrypt(kek, iv, pk::to_bytes(pk::kPinVerifierAad), ct, plain),
                  "a copied passkeys.json + the PIN alone cannot open a bound store");
        }
        bui.seen.clear();
        bui.script = {{true, "123456", ""}};
        reply = ba.handle(get_request(), ctx, bui);
        CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok"), "bound store: get works with PIN + keyring secret");
        os.items[d.os_secret_id][0] ^= 1;
        bui.seen.clear();
        bui.script = {{true, "123456", ""}};
        reply = ba.handle(get_request(), ctx, bui);
        CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && bui.seen.size() == 2 &&
                  bui.seen[1].error.find("Wrong PIN") != std::string::npos,
              "a different keyring secret makes the right PIN fail");
        os.items[d.os_secret_id][0] ^= 1;
        os.avail = false;
        bui.seen.clear();
        bui.script = {{true, "123456", ""}};
        reply = ba.handle(get_request(), ctx, bui);
        CHECK(pk::json_parse(reply, rj) && rj.get_string("name") == "NotAllowedError" && bui.seen.size() == 1 && bui.seen[0].notice_only &&
                  bui.seen[0].notice.find("keyring") != std::string::npos,
              "keyring unavailable -> notice, no PIN prompt");
        FakeOs refusing;
        refusing.fail_store = true;
        pk::Authenticator ra(crypto, pk_dir / "refused.json");
        ra.set_new_pin_iterations(1000);
        ra.set_os_secret_store(&refusing);
        ScriptedUi rui;
        rui.script = {{true, "123456", "123456"}, {true, "longer-pin", "longer-pin"}};
        reply = ra.handle(create_request("example.com", alice_uid, "alice"), ctx, rui);
        pk::PasskeyStoreData rd;
        CHECK(pk::json_parse(reply, rj) && rj.get_bool("ok") && rui.seen.size() == 2 &&
                  rui.seen[1].error.find("keyring") != std::string::npos && pk::PasskeyStore(pk_dir / "refused.json").load(rd) &&
                  rd.os_secret_id.empty() && rd.has_pin(),
              "a keyring that refuses the secret falls back to an unbound store with the stricter PIN rule");
    }
    fs::remove_all(pk_dir, ec);
#endif
    return 0;
}

static int run_ai_tests() {
    namespace ai = horeyeus::ai;
    std::error_code ec;
    // Config defaults and round trip
    {
        horeyeus::UserConfig c;
        CHECK(c.ai_mode == "off" && !c.debug_logs_enabled && c.ai_idle_unload_min == 10 && c.ai_onboarded_version.empty(),
              "AI config defaults: mode off, debug logs off, idle unload 10 min, not onboarded");
        CHECK(!c.hardware_acceleration && !c.vim_mode_enabled && !c.strip_tracking_params && !c.auto_fullscreen_videos,
              "protected defaults stay off");
    }
    // Redaction
    {
        const std::string key = "sk-ant-" "api03-AbCdEfGhIjKlMnOp_123456";
        CHECK(ai::redact("my key is " + key + " ok").find("sk-ant") == std::string::npos, "sk-ant key is redacted");
        CHECK(ai::redact("my key is " + key + " ok") == "my key is [redacted] ok", "text around a key is kept");
        CHECK(ai::redact("Authorization: Bearer " "abcdef1234567890") == "Authorization: Bearer [redacted]", "Bearer value is redacted");
        CHECK(ai::redact("x-api-key: " "abcdef1234567890xyz").find("abcdef") == std::string::npos, "x-api-key value is redacted");
        CHECK(ai::redact("token hya" "_9f8e7d6c5b4a3210ffee here").find("hya" "_9f8e") == std::string::npos, "gateway token is redacted");
        CHECK(ai::redact("The bearer of bad news and a task-list") == "The bearer of bad news and a task-list", "ordinary words are not redacted");
        CHECK(ai::redact("") == "", "empty string stays empty");
    }
    // Onboarding flag
    {
        CHECK(ai::needs_onboarding(""), "first run asks the AI mode question");
        CHECK(!ai::needs_onboarding(ai::onboarding_done_value()), "answered current revision does not ask again");
        CHECK(ai::needs_onboarding("0"), "older revision asks again");
        CHECK(ai::needs_onboarding("junk"), "unreadable flag asks again");
    }
    // Tier choice
    {
        ai::Hardware hw;
        hw.disk_free_mb = 100000;
        hw.ram_free_mb = 3000;
        CHECK(!ai::pick_tier(hw).ok && ai::pick_tier(hw).reason.find("GB free RAM") != std::string::npos, "3 GB free RAM disables the free option with a reason");
        hw.ram_free_mb = 5000;
        CHECK(ai::pick_tier(hw).ok && ai::pick_tier(hw).tier.name == "tiny", "5 GB free picks tiny");
        hw.ram_free_mb = 14000;
        CHECK(ai::pick_tier(hw).tier.name == "small", "14 GB free picks small");
        hw.ram_free_mb = 30000;
        CHECK(ai::pick_tier(hw).tier.name == "medium", "30 GB free picks medium");
        hw.disk_free_mb = 800;
        CHECK(!ai::pick_tier(hw).ok && ai::pick_tier(hw).reason.find("disk") != std::string::npos, "no disk space disables the free option");
    }
    // Sandbox
    {
        const fs::path root = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-test-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
        const fs::path outside = root.parent_path() / (root.filename().string() + "-outside");
        fs::create_directories(outside, ec);
        ai::Sandbox sb(root / "ai-sandbox");
        CHECK(sb.ensure_layout() && fs::exists(root / "ai-sandbox" / "claude.md") && fs::exists(root / "ai-sandbox" / "notes"), "layout and claude.md are created");
        {
            std::ofstream(root / "ai-sandbox" / "claude.md", std::ios::trunc) << "mine";
            sb.ensure_layout();
            CHECK(sb.read_file("claude.md").data == "mine", "an edited claude.md is kept");
        }
        for (const char* bad : {"../x", "notes/../../x", "/etc/passwd", "\\\\host\\share", "C:\\Windows\\a", "~/x", ".ai/journal.tsv", "notes/.ai/x"})
            CHECK(!sb.resolve(std::string(bad, std::char_traits<char>::length(bad))), std::string("path refused: ") + bad);
        CHECK(!sb.resolve(std::string("a\0b", 3)), "path with a NUL byte is refused");
        CHECK(sb.resolve("notes/a.md").has_value(), "a normal path resolves");
        CHECK(sb.write_file("notes/a.md", "hello").ok && sb.read_file("notes/a.md").data == "hello", "write then read");
        const std::string wrote_secret = "key sk-ant-" "api03-ZZZZZZZZZZZZZZZZ end";
        CHECK(sb.write_file("notes/s.md", wrote_secret).ok && sb.read_file("notes/s.md").data.find("sk-ant") == std::string::npos, "secrets are redacted before a file is written");
        CHECK(!sb.write_file("big.md", std::string(ai::kMaxFileBytes + 1, 'a')).ok, "oversize write is refused");
        CHECK(sb.list_dir("notes").data.find("a.md") != std::string::npos && sb.list_dir("").data.find(".ai") == std::string::npos, "list works and hides .ai");
        // symlink out of the sandbox
        fs::create_directory_symlink(outside, root / "ai-sandbox" / "docs" / "link", ec);
        if (!ec) {
            CHECK(!sb.write_file("docs/link/evil.md", "x").ok && !fs::exists(outside / "evil.md"), "symlink out of the sandbox is refused");
            CHECK(!sb.resolve("docs/link").has_value(), "symlink target outside is not resolved");
        }
        // move, mkdir, undo
        CHECK(sb.move_file("notes/a.md", "docs/a.md").ok && !fs::exists(root / "ai-sandbox" / "notes" / "a.md"), "move works");
        CHECK(!sb.move_file("docs/a.md", "../escape.md").ok, "move out is refused");
        CHECK(sb.undo_last().ok && fs::exists(root / "ai-sandbox" / "notes" / "a.md"), "undo restores a move");
        CHECK(sb.write_file("notes/a.md", "second").ok && sb.undo_last().ok && sb.read_file("notes/a.md").data == "hello", "undo restores the previous file content");
        CHECK(sb.write_file("notes/new.md", "n").ok && sb.undo_last().ok && !fs::exists(root / "ai-sandbox" / "notes" / "new.md"), "undo removes a new file");
        CHECK(sb.make_dir("docs/sub").ok && sb.undo_last().ok && !fs::exists(root / "ai-sandbox" / "docs" / "sub"), "undo removes a new folder");
        // no secret reached any file under the sandbox
        bool leaked = false;
        for (auto& e : fs::recursive_directory_iterator(root / "ai-sandbox", ec)) {
            if (!e.is_regular_file()) continue;
            std::ifstream in(e.path(), std::ios::binary);
            std::stringstream b;
            b << in.rdbuf();
            if (b.str().find("sk-ant-api03") != std::string::npos) leaked = true;
        }
        CHECK(!leaked, "no sandbox file contains a secret");
        CHECK(sb.clear() && fs::exists(root / "ai-sandbox" / "claude.md") && !fs::exists(root / "ai-sandbox" / "notes" / "a.md"), "clear keeps only the default layout");
        fs::remove_all(root, ec);
        fs::remove_all(outside, ec);
    }
    return 0;
}

namespace {
struct FakeKeyring final : horeyeus::passkeys::OsSecretStore {
    std::map<std::string, horeyeus::passkeys::Bytes> m;
    std::string provider() const override { return "fake"; }
    bool available() override { return true; }
    bool store(const std::string& id, const horeyeus::passkeys::Bytes& s) override { m[id] = s; return true; }
    bool load(const std::string& id, horeyeus::passkeys::Bytes& s) override {
        auto it = m.find(id);
        if (it == m.end()) return false;
        s = it->second;
        return true;
    }
};
}  // namespace

static int run_ai_net_tests() {
    namespace ai = horeyeus::ai;
    std::error_code ec;
    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-net-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    fs::create_directories(base, ec);
    // ---- request and reply shapes
    {
        ai::ToolDef t{"read_file", "d", ai::schema_obj({{"path", "p"}})};
        ai::Turn u;
        u.text = "hi";
        const std::string byok = ai::build_anthropic_body("sys", {u}, {t}, false);
        CHECK(byok.find("\"model\":\"claude-sonnet-5-5\"") != std::string::npos && byok.find("\"effort\":\"medium\"") != std::string::npos &&
                  byok.find("output_config") != std::string::npos,
              "BYOK request pins Sonnet 5.5 at medium effort");
        const std::string gw = ai::build_anthropic_body("sys", {u}, {t}, true);
        CHECK(gw.find("\"model\"") == std::string::npos && gw.find("output_config") == std::string::npos,
              "gateway request leaves model and effort to the server");
        ai::Turn a;
        a.role = ai::Turn::Role::Assistant;
        a.calls = {{"id1", "read_file", ai::Json::object()}, {"id2", "list_dir", ai::Json::object()}};
        ai::Turn r1, r2;
        r1.role = r2.role = ai::Turn::Role::ToolResult;
        r1.call_id = "id1"; r2.call_id = "id2";
        const std::string multi = ai::build_anthropic_body("s", {u, a, r1, r2}, {}, true);
        std::size_t users = 0;
        for (std::size_t p = 0; (p = multi.find("\"role\":\"user\"", p)) != std::string::npos; ++p) ++users;
        CHECK(users == 2, "tool results of one assistant turn share one user message");
    }
    {
        ai::HttpResult ok;
        ok.status = 200;
        ok.body = R"({"content":[{"type":"text","text":"hello"},{"type":"tool_use","id":"t1","name":"read_file","input":{"path":"a.md"}}],"stop_reason":"tool_use"})";
        ok.headers = {{"x-hyai-5h-cap", "500000"}, {"x-hyai-5h-used", "1000"}, {"x-hyai-week-cap", "1500000"}};
        const ai::Reply r = ai::parse_anthropic_reply(ok);
        CHECK(r.ok && r.text == "hello" && r.calls.size() == 1 && r.calls[0].args.get_string("path") == "a.md", "text and tool_use are parsed");
        CHECK(r.quota.known && r.quota.cap_5h == 500000 && r.quota.used_5h == 1000, "quota headers are parsed");
        ai::HttpResult cap;
        cap.status = 429;
        cap.body = R"({"error":"cap","window":"week","reset":1800000000})";
        const ai::Reply c = ai::parse_anthropic_reply(cap);
        CHECK(!c.ok && c.cap_hit && c.cap_window == "week" && c.cap_reset == 1800000000, "a cap answer is recognised");
        ai::HttpResult bad;
        bad.status = 401;
        bad.body = "invalid x-api-key sk-ant-" "api03-LEAKEDLEAKEDLEAKED";
        CHECK(ai::parse_anthropic_reply(bad).error.find("sk-ant") == std::string::npos, "an auth error never echoes the response body");
        ai::HttpResult broke;
        broke.status = 400;
        broke.body = R"({"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low to access the Anthropic API."}})";
        CHECK(ai::parse_anthropic_reply(broke).error.find("no API credit") != std::string::npos, "an empty Anthropic balance is explained");
        CHECK(ai::parse_anthropic_reply(broke, true).error == "AI service error 400", "a subscriber is never told to buy Anthropic credit");
        broke.body = R"({"type":"error","error":{"type":"invalid_request_error","message":"max_tokens: too large"}})";
        CHECK(ai::parse_anthropic_reply(broke).error == "AI service error 400: max_tokens: too large", "a refused request shows Anthropic's reason");
        broke.body = "{\"error\":{\"message\":\"bad sk-ant-" "api03-LEAKED\"}}";
        CHECK(ai::parse_anthropic_reply(broke).error == "AI service error 400", "a reason that holds a key is dropped");
        std::string seen_header;
        ai::HttpFn spy = [&](const ai::HttpRequest& q) { for (auto& h : q.headers) if (h.rfind("x-api-key:", 0) == 0 || h.rfind("authorization:", 0) == 0) seen_header = h; ai::HttpResult x; x.status = 200; x.body = ok.body; return x; };
        ai::call_anthropic(spy, "KEY12345678", false, "", "{}");
        CHECK(seen_header == "x-api-key: KEY12345678", "BYOK key goes in the x-api-key header");
        ai::call_anthropic(spy, "hya" "_TOKEN12345678", true, "https://horeyeus.com", "{}");
        CHECK(seen_header == "authorization: Bearer hya" "_TOKEN12345678", "gateway token goes in the authorization header");
        ai::HttpResult limited; limited.status = 429; limited.body = "{\"error\":{\"type\":\"rate_limit_error\",\"message\":\"This request would exceed your account's rate limit.\"}}";
        CHECK(ai::parse_anthropic_reply(limited).error.find("exceed your account's rate limit") != std::string::npos, "a 429 from Anthropic shows Anthropic's reason");
        CHECK(ai::parse_anthropic_reply(limited, true).error == "rate limited, try again in a minute", "a 429 from the gateway keeps the plain message");
        limited.body = "";
        CHECK(ai::parse_anthropic_reply(limited).error == "rate limited, try again in a minute", "a 429 without a reason keeps the plain message");
        // An OAuth access token (sk-ant-oat...) is not an API key: the API takes it only as a Bearer token.
        std::vector<std::string> seen_all;
        ai::HttpFn spy_all = [&](const ai::HttpRequest& q) { seen_all = q.headers; ai::HttpResult x; x.status = 200; x.body = ok.body; return x; };
        const std::string oat = "sk-ant-" "oat01-OAUTHTOKENOAUTHTOKEN";
        ai::call_anthropic(spy_all, oat, false, "", "{}");
        auto has_header = [&](const std::string& h) { return std::find(seen_all.begin(), seen_all.end(), h) != seen_all.end(); };
        bool sent_x_api_key = false;
        for (auto& h : seen_all) if (h.rfind("x-api-key:", 0) == 0) sent_x_api_key = true;
        CHECK(ai::is_oauth_token(oat) && !ai::is_oauth_token("sk-ant-" "api03-KEYKEYKEYKEY") && !ai::is_oauth_token("hya" "_TOKEN12345678"), "only sk-ant-oat tokens count as OAuth tokens");
        CHECK(has_header("authorization: Bearer " + oat) && !sent_x_api_key, "BYOK OAuth token goes in the authorization header, not x-api-key");
        CHECK(has_header("anthropic-beta: oauth-2025-04-20"), "BYOK OAuth token request carries the oauth beta header");
        ai::call_anthropic(spy_all, "sk-ant-" "api03-KEYKEYKEYKEY", false, "", "{}");
        CHECK(has_header("x-api-key: sk-ant-" "api03-KEYKEYKEYKEY") && !has_header("anthropic-beta: oauth-2025-04-20"), "an API key still goes in x-api-key without the oauth header");
        ai::HttpResult rejected; rejected.status = 401; rejected.body = "{\"error\":{\"type\":\"authentication_error\",\"message\":\"OAuth token has expired\"}}";
        ai::HttpFn spy_401 = [&](const ai::HttpRequest&) { return rejected; };
        CHECK(ai::call_anthropic(spy_401, oat, false, "", "{}").error.find("OAuth token") != std::string::npos, "a rejected OAuth token says the token expired or was refused");
        CHECK(ai::call_anthropic(spy_401, "sk-ant-" "api03-KEYKEYKEYKEY", false, "", "{}").error == "not signed in or key rejected", "a rejected API key keeps its message");
    }
    // ---- Ollama
    {
        ai::HttpResult n;
        n.status = 200;
        n.body = R"({"message":{"role":"assistant","content":"","tool_calls":[{"function":{"name":"list_dir","arguments":{"path":"notes"}}}]}})";
        const ai::Reply r = ai::parse_ollama_reply(n);
        CHECK(r.ok && r.calls.size() == 1 && r.calls[0].name == "list_dir" && r.calls[0].args.get_string("path") == "notes", "native Ollama tool call is parsed");
        ai::HttpResult t;
        t.status = 200;
        t.body = R"({"message":{"role":"assistant","content":"```tool\n{\"name\":\"read_file\",\"args\":{\"path\":\"a.md\"}}\n```"}})";
        const ai::Reply r2 = ai::parse_ollama_reply(t);
        CHECK(r2.ok && r2.calls.size() == 1 && r2.calls[0].name == "read_file" && r2.text.empty(), "text-format tool call is accepted for models without tool support");
        ai::HttpResult j3;
        j3.status = 200;
        j3.body = R"({"message":{"role":"assistant","content":"```json\n{\"name\": \"write_file\", \"arguments\": {\"path\": \"a.md\", \"content\": \"x\"}}\n```"}})";
        const ai::Reply r3 = ai::parse_ollama_reply(j3);
        CHECK(r3.calls.size() == 1 && r3.calls[0].args.get_string("path") == "a.md", "a json-fenced call with 'arguments' is accepted");
        ai::HttpResult j4;
        j4.status = 200;
        j4.body = R"({"message":{"role":"assistant","content":"Here is data:\n```json\n{\"name\": \"Bob\", \"age\": 3}\n```"}})";
        CHECK(ai::parse_ollama_reply(j4).calls.empty(), "ordinary JSON in an answer is not taken for a tool call");
        ai::HttpResult down;
        CHECK(ai::parse_ollama_reply(down).error.find("not running") != std::string::npos, "Ollama not running gives a clear error");
        ai::ToolDef td{"read_file", "d", ai::schema_obj({{"path", "p"}})};
        ai::Turn u;
        u.text = "hi";
        const std::string body = ai::build_ollama_body("qwen2.5:7b", "sys", {u}, {td}, 10);
        CHECK(body.find("\"keep_alive\":\"10m\"") != std::string::npos && body.find("\"stream\":false") != std::string::npos, "chat body sets keep_alive and no streaming");
        ai::HttpFn tags = [](const ai::HttpRequest&) { ai::HttpResult x; x.status = 200; x.body = R"({"models":[{"name":"qwen2.5:7b"},{"name":"llama3:latest"}]})"; return x; };
        const ai::OllamaStatus st = ai::ollama_status(tags);
        CHECK(st.running && ai::ollama_has_model(st, "qwen2.5:7b") && ai::ollama_has_model(st, "llama3") && !ai::ollama_has_model(st, "qwen2.5:14b"), "model list detection");
        ai::HttpFn none = [](const ai::HttpRequest&) { return ai::HttpResult{}; };
        CHECK(!ai::ollama_status(none).running, "no Ollama means not running");
        // streaming pull with progress and cancel
        ai::HttpFn pull = [](const ai::HttpRequest& q) {
            const std::string chunks = "{\"status\":\"pulling\",\"total\":100,\"completed\":25}\n{\"status\":\"pulling\",\"total\":100,\"completed\":100}\n{\"status\":\"success\"}\n";
            if (q.on_data) q.on_data(chunks.data(), 40), q.on_data(chunks.data() + 40, chunks.size() - 40);
            ai::HttpResult x;
            x.status = 200;
            return x;
        };
        std::vector<int> pct;
        std::string err;
        CHECK(ai::ollama_pull(pull, "m", [&](int p, const std::string&) { pct.push_back(p); return true; }, err) && pct.size() == 3 && pct[0] == 25 && pct[1] == 100,
              "pull reports progress across split chunks and ends on success");
        CHECK(!ai::ollama_pull(pull, "m", [](int, const std::string&) { return false; }, err), "pull can be cancelled");
        ai::HttpFn perr = [](const ai::HttpRequest& q) { const std::string c = "{\"error\":\"pull model manifest: file does not exist\"}\n"; if (q.on_data) q.on_data(c.data(), c.size()); ai::HttpResult x; x.status = 200; return x; };
        CHECK(!ai::ollama_pull(perr, "nope", [](int, const std::string&) { return true; }, err) && err.find("does not exist") != std::string::npos, "pull error text is passed on");
    }
    // ---- web safety
    {
        for (const char* bad : {"http://localhost/", "http://127.0.0.1/", "http://10.0.0.5/x", "http://192.168.1.1/", "http://172.20.0.1/", "http://169.254.169.254/latest",
                                "http://2130706433/", "http://0x7f.1/", "http://[::1]/", "http://user@example.com/", "http://example.com:8080/", "ftp://example.com/",
                                "http://intranet/", "http://printer.local/", "file:///etc/passwd", "perow://settings/", "http://100.64.0.1/"})
            CHECK(!ai::is_public_http_url(bad, false), std::string("address refused: ") + bad);
        CHECK(ai::is_public_http_url("https://example.com/a?b=1", false) && ai::is_public_http_url("http://93.184.216.34/", false), "public addresses pass");
        CHECK(ai::html_to_text("<html><script>evil()</script><p>Hi &amp; <b>there</b></p><style>x{}</style></html>", 100) == "Hi & there ", "html is reduced to text");
        const std::string ddg = "<a rel=\"nofollow\" class=\"result__a\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.org%2Fp&amp;rut=1\">Example <b>Org</b></a>"
                                "<a class=\"result__a\" href=\"//duckduckgo.com/l/?uddg=http%3A%2F%2F127.0.0.1%2Fx\">Local</a>";
        const std::string found = ai::parse_search_results(ddg, 5);
        CHECK(found.find("https://example.org/p") != std::string::npos && found.find("127.0.0.1") == std::string::npos, "search results parsed and private links dropped");
    }
    // ---- agent loop, tools and secrets
    {
        ai::Sandbox sb(base / "ai-sandbox");
        sb.ensure_layout();
        int fetches = 0;
        ai::ToolEnv env;
        env.tor = true; // skips DNS in tests
        env.today = "2026-12-20";
        env.now_hm = "10:00";
        env.http = [&](const ai::HttpRequest& q) {
            ++fetches;
            ai::HttpResult x;
            if (q.url == "https://example.com/r") { x.status = 302; x.headers["location"] = "http://127.0.0.1/admin"; return x; }
            x.status = 200;
            x.body = "<p>page text</p>";
            return x;
        };
        std::vector<ai::Turn> history;
        int calls = 0;
        std::string seen_user;
        ai::ChatFn chat = [&](const std::string&, const std::vector<ai::Turn>& h, const std::vector<ai::ToolDef>& tools) {
            ai::Reply r;
            r.ok = true;
            if (calls++ == 0) {
                for (const auto& t : h) if (t.role == ai::Turn::Role::User) seen_user = t.text;
                ai::ToolCall w;
                w.id = "c1"; w.name = "write_file";
                w.args.set("path", "research/x.md").set("content", "found sk-ant-" "api03-SECRETSECRETSECRET");
                ai::ToolCall f;
                f.id = "c2"; f.name = "fetch_url";
                f.args.set("url", "https://example.com/r");
                ai::ToolCall e;
                e.id = "c3"; e.name = "read_file";
                e.args.set("path", "../outside");
                ai::ToolCall n;
                n.id = "c4"; n.name = "save_note";
                n.args.set("title", "T").set("text", "body").set("source_url", "https://example.com");
                r.calls = {w, f, e, n};
                return r;
            }
            r.text = "done";
            (void)tools;
            return r;
        };
        const ai::RunResult rr = ai::run_task(chat, sb, env, history, "please use my key sk-ant-" "api03-USERPASTEDKEYKEY now", false, "", nullptr);
        CHECK(rr.ok && rr.text == "done" && rr.files_written.size() == 2, "the tool loop finishes with the files it wrote");
        CHECK(seen_user.find("sk-ant") == std::string::npos, "a key pasted into the chat never reaches the model");
        CHECK(sb.read_file("research/x.md").data.find("sk-ant") == std::string::npos, "model-written file is redacted");
        CHECK(sb.read_file("notes/2026-12-20.md").data.find("Source: https://example.com") != std::string::npos, "save_note writes the dated note with its source");
        bool tool_err_seen = false, ssrf_seen = false, hist_secret = false;
        for (const auto& t : history) {
            if (t.role == ai::Turn::Role::ToolResult && t.text.find("error: path not allowed") != std::string::npos) tool_err_seen = true;
            if (t.role == ai::Turn::Role::ToolResult && t.call_name == "fetch_url" && t.text.find("address not allowed") != std::string::npos) ssrf_seen = true;
            if (t.text.find("sk-ant") != std::string::npos) hist_secret = true;
        }
        CHECK(tool_err_seen, "a path escape through a tool call is refused");
        CHECK(ssrf_seen, "a redirect to a private address is refused");
        CHECK(!hist_secret, "chat history holds no secret");
        // page budget
        env.pages_left = 0;
        ai::ToolCall f;
        f.name = "fetch_url";
        f.args.set("url", "https://example.com/ok");
        CHECK(ai::run_tool(env, f).find("limit") != std::string::npos, "page budget stops fetches");
        // cancel
        std::atomic<bool> cancel{true};
        std::vector<ai::Turn> h2;
        CHECK(ai::run_task(chat, sb, env, h2, "x", false, "", &cancel).cancelled, "a task can be cancelled");
    }
#if defined(__linux__)
    {
        horeyeus::passkeys::OpenSslCryptoBackend crypto;
        const fs::path dir = base / "secrets";
        ai::SecretStore file_only(crypto, nullptr, dir);
        CHECK(!file_only.has("byok_key"), "no secret stored yet");
        const std::string key = "sk-ant-" "api03-FILEFALLBACKKEY0000";
        CHECK(file_only.set("byok_key", key) && file_only.has("byok_key"), "secret is stored in the file fallback");
        std::string got;
        CHECK(file_only.get("byok_key", got) && got == key, "secret reads back");
        std::ifstream in(file_only.data_path(), std::ios::binary);
        std::stringstream raw;
        raw << in.rdbuf();
        CHECK(raw.str().find("FILEFALLBACK") == std::string::npos, "the secret file holds no plaintext");
        CHECK(file_only.set("gateway_token", "hya" "_abcdef0123456789") && file_only.has("byok_key"), "a second secret does not replace the first");
        CHECK(file_only.remove("byok_key") && !file_only.has("byok_key") && file_only.has("gateway_token"), "remove deletes one secret only");
        CHECK(!file_only.set("Bad Name", "x") && !file_only.set("byok_key", ""), "bad names and empty values are refused");
        std::error_code pec;
        CHECK((fs::status(file_only.key_path(), pec).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "the key file is private (0600)");
        // tampering is detected
        {
            std::fstream f(file_only.data_path(), std::ios::in | std::ios::out | std::ios::binary);
            f.seekg(25);
            const char old = static_cast<char>(f.get());  // random ciphertext: flip a bit, a fixed byte could equal it
            f.seekp(25);
            f.put(static_cast<char>(old ^ 0x01));
        }
        ai::SecretStore again(crypto, nullptr, dir);
        std::string t;
        CHECK(!again.get("gateway_token", t), "a tampered secret file is rejected");
        // keyring path
        FakeKeyring kr;
        ai::SecretStore with_kr(crypto, &kr, base / "secrets2");
        CHECK(with_kr.set("gateway_token", "hya" "_keyring0123456789") && !fs::exists(with_kr.data_path()) && with_kr.has("gateway_token"), "with a keyring nothing is written to a file");
        CHECK(with_kr.remove("gateway_token") && !with_kr.has("gateway_token"), "removing a keyring secret works");
    }
#endif
    fs::remove_all(base, ec);
    return 0;
}

#if defined(__linux__)
#include <sys/wait.h>
#include <unistd.h>
#endif

static int run_debug_log_tests() {
    namespace dl = horeyeus::debuglog;
    namespace ai = horeyeus::ai;
    std::error_code ec;
    const fs::path dir = horeyeus::platform::temp_root_dir() / ("horeyeus-dbg-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    fs::create_directories(dir, ec);
    auto& log = dl::DebugLog::instance();
    long long fake_now = 1000;
    const std::string home = "/home/someone";
    // off by default: nothing is kept, no trigger
    log.configure(false, dir.string(), home, "9.9.9", "linux", [&] { return fake_now; });
    log.log("ai", "should vanish");
    CHECK(log.line_count() == 0 && !log.install_crash_trigger() && !log.may_upload(), "with the setting off nothing is logged and no trigger is installed");
    {
        horeyeus::UserConfig c;
        CHECK(!c.debug_logs_enabled, "debug logs default to off");
    }
    log.configure(true, dir.string(), home, "9.9.9", "linux", [&] { return fake_now; });
    log.log("ai", "failed with key sk-ant-" "api03-DEBUGKEYDEBUGKEY in /home/someone/.config/x");
    log.log("net", std::string(1000, 'x'));
    log.log("ui", "line1\nline2\x01");
    const std::string snap = log.snapshot("local");
    CHECK(snap.find("sk-ant") == std::string::npos && snap.find("/home/someone") == std::string::npos && snap.find("~/.config/x") != std::string::npos,
          "log lines are redacted and the home folder is masked");
    CHECK(snap.find("app 9.9.9 os linux ai_mode local") == 0, "snapshot starts with version, OS and AI mode");
    CHECK(snap.find(std::string(400, 'x')) == std::string::npos && snap.find("line1 line2") != std::string::npos, "long lines are cut and control characters removed");
    for (int i = 0; i < 600; ++i) log.log("spam", "n" + std::to_string(i));
    CHECK(log.line_count() == dl::kMaxLines && log.snapshot("off").find("n599") != std::string::npos && log.snapshot("off").find("n100\n") == std::string::npos, "ring buffer keeps the newest lines");
    // upload gating
    int posts = 0;
    std::string last_body, last_url;
    ai::HttpFn http = [&](const ai::HttpRequest& r) { ++posts; last_body = r.body; last_url = r.url; ai::HttpResult x; x.status = 200; return x; };
    CHECK(log.upload(http, "https://horeyeus.com", "error", "sub", false) && posts == 1 && last_url == "https://horeyeus.com/api/debuglog", "an error event uploads to /api/debuglog");
    CHECK(!log.upload(http, "https://horeyeus.com", "error", "sub", false) && posts == 1, "a second automatic upload inside 10 minutes is held back");
    CHECK(log.upload(http, "https://horeyeus.com", "manual", "sub", true) && posts == 2, "Send now skips the gap");
    fake_now += dl::kMinUploadGapSec + 1;
    CHECK(log.upload(http, "https://horeyeus.com", "error", "sub", false) && posts == 3, "automatic uploads resume after the gap");
    CHECK(last_body.size() <= dl::kMaxUploadBytes + 512 && last_body.find("sk-ant") == std::string::npos && last_body.find("\"reason\":\"error\"") != std::string::npos, "upload body is capped and secret-free");
    ai::HttpFn failing = [&](const ai::HttpRequest&) { ai::HttpResult x; x.status = 500; return x; };
    fake_now += dl::kMinUploadGapSec + 1;
    CHECK(!log.upload(failing, "https://horeyeus.com", "error", "sub", false) && log.may_upload(), "a failed upload does not start the rate gap");
    log.configure(false, dir.string(), home, "9.9.9", "linux");
    CHECK(!log.upload(http, "https://horeyeus.com", "manual", "off", true) && posts == 3, "turning the setting off stops uploads");
#if defined(__linux__)
    // crash trigger: a child process logs, installs the trigger and crashes
    {
        const pid_t pid = fork();
        if (pid == 0) {
            log.configure(true, dir.string(), home, "9.9.9", "linux");
            log.log("ai", "before crash");
            log.install_crash_trigger();
            ::raise(SIGSEGV);
            _exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV, "the child still dies from the original signal");
        CHECK(fs::exists(dir / "debug-crash.log"), "the crash trigger wrote a crash file");
        log.configure(true, dir.string(), home, "9.9.9", "linux");
        CHECK(log.collect_previous_crash() && !fs::exists(dir / "debug-crash.log") && log.snapshot("off").find("before crash") != std::string::npos,
              "the next start collects and removes the crash file");
    }
#endif
    log.configure(false, dir.string(), home, "9.9.9", "linux");
    fs::remove_all(dir, ec);
    return 0;
}

#if defined(__linux__)
static int run_ai_service_tests() {
    namespace ai = horeyeus::ai;
    namespace pk = horeyeus::passkeys;
    std::error_code ec;
    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-svc-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    pk::OpenSslCryptoBackend crypto;
    ai::SecretStore secrets(crypto, nullptr, base / "sec");
    std::mutex hm;
    std::vector<ai::HttpRequest> seen;
    int mode = 0; // 0 = tool call first then text, 1 = cap
    int chat_calls = 0;
    ai::HttpFn http = [&](const ai::HttpRequest& r) {
        std::lock_guard<std::mutex> g(hm);
        seen.push_back(r);
        ai::HttpResult x;
        x.status = 200;
        if (r.url.find("/api/ai/token") != std::string::npos) { x.body = R"({"token":"hya)" "_0123456789abcdef0123" R"("})"; return x; }
        if (r.url.find("/api/ai/revoke") != std::string::npos) { x.body = "{}"; return x; }
        if (r.url.find("/api/tags") != std::string::npos) { x.body = R"({"models":[{"name":"qwen2.5:1.5b"},{"name":"qwen2.5:3b"},{"name":"qwen2.5:7b"},{"name":"qwen2.5:14b"}]})"; return x; }
        if (r.url.find("/api/chat") != std::string::npos) { x.body = R"({"message":{"role":"assistant","content":"local says hi"}})"; return x; }
        if (r.url.find("/api/generate") != std::string::npos) { x.body = "{}"; return x; }
        if (mode == 1) { x.status = 429; x.body = R"({"error":"cap","window":"5h","reset":1800000000})"; return x; }
        x.headers = {{"x-hyai-5h-cap", "500000"}, {"x-hyai-5h-used", "250"}};
        if (chat_calls++ == 0)
            x.body = R"({"content":[{"type":"tool_use","id":"u1","name":"write_file","input":{"path":"docs/a.md","content":"# A"}}],"stop_reason":"tool_use"})";
        else
            x.body = R"({"content":[{"type":"text","text":"All done"}],"stop_reason":"end_turn"})";
        return x;
    };
    horeyeus::UserConfig cfg;
    auto wait_idle = [&](ai::AiService& svc) {
        for (int i = 0; i < 400; ++i) {
            pk::Json j;
            pk::json_parse(svc.status_json(cfg, false), j);
            const pk::Json* b = j.find("busy");
            if (b && !b->boolean) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    {
        ai::AiService svc(secrets, base, http);
        ai::AiSettings st;
        st.mode = "off";
        svc.apply_settings(st);
        CHECK(svc.send("hello", "") && wait_idle(svc) && svc.status_json(cfg, false).find("turned off") != std::string::npos, "mode off answers with a clear message");
        // BYOK
        st.mode = "byok";
        svc.apply_settings(st);
        svc.clear_chat();
        CHECK(svc.send("make a doc", "") && wait_idle(svc) && svc.status_json(cfg, false).find("No API key saved") != std::string::npos, "BYOK without a key says so");
        CHECK(secrets.set("byok_key", "sk-ant-" "api03-SERVICEKEYSERVICEKEY") , "key saved");
        svc.invalidate_secrets();
        svc.clear_chat();
        CHECK(svc.send("make a doc", "") && wait_idle(svc), "BYOK task runs");
        std::string status = svc.status_json(cfg, false);
        CHECK(status.find("All done") != std::string::npos && status.find("docs/a.md") != std::string::npos && status.find("\"cap_5h\":500000") != std::string::npos, "answer, written file and quota show in the status");
        CHECK(status.find("sk-ant") == std::string::npos && status.find("SERVICEKEY") == std::string::npos && status.find("\"has_key\":true") != std::string::npos, "status never contains the key");
        CHECK(fs::exists(base / "ai-sandbox" / "docs" / "a.md"), "the tool wrote into the sandbox");
        bool key_header = false;
        { std::lock_guard<std::mutex> g(hm); for (auto& r : seen) for (auto& h : r.headers) if (h == "x-api-key: sk-ant-" "api03-SERVICEKEYSERVICEKEY") key_header = true; }
        CHECK(key_header, "the key was sent as a header");
        std::string what;
        CHECK(svc.undo_last(what) && !fs::exists(base / "ai-sandbox" / "docs" / "a.md"), "undo removes the file the AI wrote");
        // cap hit
        mode = 1;
        svc.clear_chat();
        CHECK(svc.send("again", "") && wait_idle(svc) && svc.status_json(cfg, false).find("Usage limit reached") != std::string::npos, "a cap shows the limit message");
        mode = 0;
        // subscription
        horeyeus::AccountSession acc;
        acc.username = "u";
        acc.token = "acctoken";
        acc.api_origin = "https://horeyeus.com";
        std::string err;
        CHECK(svc.link_subscription(acc, err) && secrets.has("gateway_token"), "the gateway token is fetched and stored");
        st.mode = "sub";
        svc.apply_settings(st);
        svc.invalidate_secrets();
        chat_calls = 1;
        { std::lock_guard<std::mutex> g(hm); seen.clear(); }
        svc.clear_chat();
        CHECK(svc.send("hi", "") && wait_idle(svc), "subscription task runs");
        bool bearer = false, body_has_model = false;
        { std::lock_guard<std::mutex> g(hm); for (auto& r : seen) { if (r.url == "https://horeyeus.com/api/ai/claude") { body_has_model = r.body.find("\"model\"") != std::string::npos; for (auto& h : r.headers) if (h == "authorization: Bearer hya" "_0123456789abcdef0123") bearer = true; } } }
        CHECK(bearer && !body_has_model, "the gateway call carries the token and leaves model and effort to the server");
        CHECK(svc.status_json(cfg, false).find("hya_") == std::string::npos, "status never contains the gateway token");
        svc.sign_out_subscription("https://horeyeus.com");
        bool revoked = false;
        { std::lock_guard<std::mutex> g(hm); for (auto& r : seen) if (r.url.find("/api/ai/revoke") != std::string::npos) revoked = true; }
        CHECK(revoked && !secrets.has("gateway_token"), "sign out revokes on the server and deletes the token");
        // local
        st.mode = "local";
        svc.apply_settings(st);
        svc.clear_chat();
        CHECK(svc.send("hi", "") && wait_idle(svc), "local task runs");
        const std::string ls = svc.status_json(cfg, false);
        const ai::TierChoice tc = svc.local_choice(st);
        (void)tc;  // free RAM can change between the choice and the send, so accept either outcome
        CHECK(ls.find("local says hi") != std::string::npos || ls.find("cannot run") != std::string::npos, "local mode answers, or explains why this computer cannot run it");
        svc.unload_model();
        const std::string detailed = svc.status_json(cfg, true);
        CHECK(detailed.find("\"hw\"") != std::string::npos && detailed.find("\"ollama\":true") != std::string::npos, "detailed status includes hardware and Ollama state");
    }
    {
        // Pressing Send just as a reply arrives must never reuse a joinable worker thread (that would std::terminate).
        ai::AiService svc(secrets, base, http);
        ai::AiSettings st;
        st.mode = "off"; // answers at once, so tasks finish while the next send is being issued
        svc.apply_settings(st);
        int accepted = 0;
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < until && accepted < 400) if (svc.send("x", "")) ++accepted;
        CHECK(accepted >= 20 && wait_idle(svc), "rapid sends neither crash nor hang");
    }
    {
        // Signing out while a link is still running cancels the link and still revokes and deletes the token.
        CHECK(secrets.set("gateway_token", "hya" "_previoustokenpreviousto"), "an old token is stored");
        std::mutex m2;
        bool revoke_seen = false;
        ai::HttpFn slow = [&](const ai::HttpRequest& r) {
            ai::HttpResult x;
            if (r.url.find("/api/ai/token") != std::string::npos) {
                for (int i = 0; i < 300; ++i) {
                    if (ai::tl_cancel && ai::tl_cancel->load()) { x.error = "stopped"; return x; }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                x.status = 200;
                x.body = R"({"token":"hya)" "_0123456789abcdef0123" R"("})";
                return x;
            }
            if (r.url.find("/api/ai/revoke") != std::string::npos) { std::lock_guard<std::mutex> g(m2); revoke_seen = true; x.status = 200; x.body = "{}"; }
            return x;
        };
        ai::AiService svc(secrets, base, slow);
        horeyeus::AccountSession acc;
        acc.username = "u";
        acc.token = "acctoken";
        acc.api_origin = "https://horeyeus.com";
        svc.link_subscription_async(acc);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        svc.sign_out_subscription_async(acc.api_origin);
        for (int i = 0; i < 200; ++i) {
            { std::lock_guard<std::mutex> g(m2); if (revoke_seen) break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::lock_guard<std::mutex> g(m2);
        CHECK(revoke_seen && !secrets.has("gateway_token"), "sign out during a running link revokes and leaves no token");
    }
    fs::remove_all(base, ec);
    return 0;
}
#else
static int run_ai_service_tests() { return 0; }
#endif

// The AI page and the debug-log setting: bridge token present, no secret-looking text, switches wired, page routed.
static int run_ai_page_tests() {
    horeyeus::UserConfig cfg;
    cfg.bridge_token = "tok123";
    const std::string page = horeyeus::build_ai_page_html(cfg);
    CHECK(page.find("@internal:tok123:") != std::string::npos, "ai page uses the bridge token");
    CHECK(page.find("sk-ant-") == std::string::npos || page.find("placeholder=\\\"sk-ant-") != std::string::npos ||
              page.find("placeholder=\"sk-ant-") != std::string::npos,
          "ai page only mentions sk-ant- as the field hint");
    CHECK(page.find("type=\"password\"") != std::string::npos, "api key field is a password field");
    CHECK(page.find("innerHTML") == std::string::npos, "ai page never writes model text as HTML");
    CHECK(page.find("ai_debug:") != std::string::npos && page.find("ai_download_model") != std::string::npos, "ai page has settings actions");
    CHECK(horeyeus::kAiCompanionAvailable == (horeyeus::normalize_browser_input("about:ai", cfg) == "perow://ai/"), "the ai shortcut exists only where the AI page does");
    CHECK(!horeyeus::UserConfig().debug_logs_enabled, "debug logs are off by default");

    // The drop-down panel variant (?panel=1): compact CSS and the "Open in a tab" control, only there.
    namespace panel = horeyeus::ai_panel;
    const std::string compact = horeyeus::build_ai_page_html(cfg, true);
    CHECK(compact.find("ai_open_tab") != std::string::npos && compact.find("Open in a tab") != std::string::npos,
          "the panel page has the Open in a tab button");
    CHECK(compact.find("#aichat{flex:1 1 auto") != std::string::npos && compact.find(".top .eyebrow{display:none;}") != std::string::npos,
          "the panel page carries the compact layout CSS");
    CHECK(compact.find("@internal:tok123:") != std::string::npos && compact.find("ai_send:") != std::string::npos,
          "the panel page keeps the bridge token and the chat");
    CHECK(page.find("ai_open_tab") == std::string::npos && page.find("#aichat{flex") == std::string::npos &&
              page.find("perow://home/") != std::string::npos,
          "the full page is unchanged: no panel button or panel CSS, still has Home");
    CHECK(compact.find("perow://home/") == std::string::npos, "the panel has no Home link that would navigate it away");
    CHECK(panel::wants_panel_layout("perow://ai/?panel=1") && panel::wants_panel_layout("perow://ai/?x=2&panel=1#top") &&
              !panel::wants_panel_layout("perow://ai/") && !panel::wants_panel_layout("perow://ai/?panel=10") &&
              !panel::wants_panel_layout("perow://ai/#panel=1"),
          "?panel=1 in the query selects the compact page");
    CHECK(std::string(panel::kPanelUrl) == "perow://ai/?panel=1" && panel::wants_panel_layout(panel::kPanelUrl),
          "the panel url asks for the compact page");
    const panel::Size big = panel::clamp_size(1.0, 1920, 1080, 60);
    CHECK(big.w == 420 && big.h == 600, "the panel is 420 x 600 in a big window");
    const panel::Size scaled = panel::clamp_size(1.5, 1920, 1080, 60);
    CHECK(scaled.w == 630 && scaled.h == 900, "the panel grows with the UI scale");
    const panel::Size small = panel::clamp_size(1.0, 400, 500, 80);
    CHECK(small.w == 376 && small.h == 396, "the panel keeps 24 px of room to the window edges and the toolbar");
    const panel::Size tiny = panel::clamp_size(1.0, 100, 100, 90);
    CHECK(tiny.w >= 200 && tiny.h >= 200, "the panel never shrinks to nothing");
    CHECK(panel::clamp_size(std::nan(""), 1280, 800, 50).w == 420 && panel::clamp_size(9.0, 5000, 5000, 0).w == 840,
          "a bad UI scale is clamped");
    CHECK(panel::stays_in_panel("perow://ai/?panel=1") && panel::stays_in_panel("perow://ai/") && panel::stays_in_panel("about:blank") &&
              !panel::stays_in_panel("perow://home/") && !panel::stays_in_panel("https://ollama.com") &&
              !panel::stays_in_panel("perow://aix/") && !panel::stays_in_panel("javascript:alert(1)"),
          "the panel view stays on the AI page; every other address goes to a tab");
    {
        const auto* act = horeyeus::keybinds::find_action("ai_panel");
        CHECK(act && !act->defaults.empty() && act->defaults[0] == "ctrl+shift+space", "the AI panel shortcut exists");
    }

    horeyeus::ExtensionsManager em;
    const std::string settings = horeyeus::build_settings_page_html(cfg, em, "privacy");
    CHECK((settings.find("cfg_debuglogs") != std::string::npos) == horeyeus::kAiCompanionAvailable, "debug log switch is shown only where it works");
    CHECK((settings.find("perow://ai/") != std::string::npos) == horeyeus::kAiCompanionAvailable, "AI link is shown only where the AI page exists");
    return 0;
}

// The shared page-to-native bridge that all three UIs use (ai_bridge.hpp).
// These need the OpenSSL crypto backend (Linux); macOS and Windows have their own secret stores.
#if defined(__linux__)
static int run_ai_bridge_tests() {
    namespace ai = horeyeus::ai;
    namespace pk = horeyeus::passkeys;
    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-bridge-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    std::error_code ec;
    pk::OpenSslCryptoBackend crypto;
    ai::SecretStore secrets(crypto, nullptr, base / "sec");
    ai::HttpFn offline = [](const ai::HttpRequest&) { ai::HttpResult r; r.error = "offline"; return r; };
    ai::AiService svc(secrets, base, offline);
    horeyeus::UserConfig cfg;
    horeyeus::AccountSession acc;
    std::vector<std::string> toasts, tabs;
    std::string folder;
    int saved = 0;
    ai::BridgeHost h;
    h.toast = [&](const std::string& t) { toasts.push_back(t); };
    h.open_tab = [&](const std::string& u) { tabs.push_back(u); };
    h.open_folder = [&](const std::string& p) { folder = p; };
    h.run_on_ui = [](std::function<void()> f) { f(); };
    h.save_config = [&]() { ++saved; };
    h.last_page = []() { return std::string(); };
    {
        ai::AiBridge br(cfg, acc, svc, secrets, h);
        CHECK(ai::AiBridge::wants("ai_status", "perow://ai/") && !ai::AiBridge::wants("ai_status", "https://evil.example/") &&
                  !ai::AiBridge::wants("vault_unlock:x", "perow://ai/"),
              "only ai_ messages from the AI page reach the bridge");
        const std::string st = br.handle("ai_status:d");
        CHECK(st.rfind("if(window.__aiUpdate)window.__aiUpdate({", 0) == 0, "status comes back as a page script");
        CHECK(br.handle("ai_set_mode:bogus").empty() && cfg.ai_mode == "off", "an unknown mode is refused");
        CHECK(!br.handle("ai_set_mode:byok").empty() && cfg.ai_mode == "byok" && saved == 1, "a valid mode is saved");
        toasts.clear();
        br.handle("ai_save_key:not-a-key");
        CHECK(!secrets.has("byok_key") && !toasts.empty() && toasts.back().find("does not look") != std::string::npos, "a wrong key is refused");
        const std::string js = br.handle("ai_save_key:sk-ant-" "api03-BRIDGEKEYBRIDGEKEY123");
        CHECK(secrets.has("byok_key") && js.find("BRIDGEKEY") == std::string::npos && js.find("\"has_key\":true") != std::string::npos,
              "a good key is stored and never echoed to the page");
        br.handle("ai_remove_key");
        CHECK(!secrets.has("byok_key") && cfg.ai_mode == "off", "removing the key turns the mode off");
        br.handle("ai_save_key:  sk-ant-" "oat01-BRIDGEOAUTHTOKEN1234567  ");
        CHECK(secrets.has("byok_key") && cfg.ai_mode == "byok", "an OAuth token is accepted as the user's own key");
        br.handle("ai_remove_key");
        CHECK(ai::needs_onboarding(cfg.ai_onboarded_version), "onboarding is pending at first");
        br.handle("ai_onboard_done");
        CHECK(!ai::needs_onboarding(cfg.ai_onboarded_version), "onboarding is remembered");
        br.handle("ai_set_local_model:qwen2.5%3A7b");
        CHECK(cfg.ai_local_model == "qwen2.5:7b", "a known model is accepted");
        br.handle("ai_set_local_model:evil%3Amodel");
        CHECK(cfg.ai_local_model == "qwen2.5:7b", "an unknown model is refused");
        br.handle("ai_idle:9999");
        CHECK(cfg.ai_idle_unload_min == 240, "idle minutes are clamped");
        br.handle("ai_open_folder");
        CHECK(folder == svc.sandbox_path().string(), "the sandbox folder is opened");
        toasts.clear();
        br.handle("ai_open_checkout");
        CHECK(tabs.empty() && !toasts.empty() && toasts.back().find("coming soon") != std::string::npos, "the subscription says coming soon");
        toasts.clear();
        br.handle("ai_link_sub");
        CHECK(!toasts.empty() && toasts.back().find("coming soon") != std::string::npos && br.handle("ai_set_mode:sub").empty() && cfg.ai_mode != "sub",
              "the subscription cannot be linked or chosen yet");
        br.handle("ai_open_ollama");
        CHECK(!tabs.empty() && tabs.back() == "https://ollama.com/download", "Install Ollama opens the download page");
        toasts.clear();
        br.handle("ai_send_page:hello");
        CHECK(!toasts.empty() && toasts.back().find("Open a web page") != std::string::npos, "research needs a page");
        CHECK(br.handle("ai_nonsense:1").empty(), "an unknown command is ignored");
    }
    fs::remove_all(base, ec);
    return 0;
}
#else
static int run_ai_bridge_tests() { return 0; }
#endif

// Hidden-browser and Notes-board tools of the agent.
static int run_ai_browse_notes_tests() {
    namespace ai = horeyeus::ai;
    namespace pk = horeyeus::passkeys;
    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-notes-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    std::error_code ec;
    fs::create_directories(base, ec);
    const fs::path store = base / "notes_boards.json";
    CHECK(ai::add_note_to_board(store, "First", "body one", "https://example.com/a").empty(), "a card is added to a new board file");
    CHECK(ai::add_note_to_board(store, "Second", "body two", "").empty(), "a second card is added");
    const std::string raw = horeyeus::load_notes_store_json(store);
    pk::Json j;
    CHECK(pk::json_parse(raw, j) && j.find("boards") && j.find("boards")->items.size() == 1, "one AI board exists");
    const pk::Json& els = *j.find("boards")->items[0].find("elements");
    CHECK(els.items.size() == 2 && els.items[0].get_string("type") == "clip" && els.items[1].get_string("type") == "note" &&
              els.items[0].get_string("url") == "https://example.com/a" && els.items[1].find("url") == nullptr,
          "link cards are clips, plain ones are notes");
    CHECK(els.items[0].get_string("id") != els.items[1].get_string("id"), "card ids are unique");
    // an existing user board is kept
    fs::remove(store, ec);
    {
        std::ofstream o(store, std::ios::binary);
        o << R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Mine","elements":[{"id":"e1","type":"note","title":"keep"}],"links":[]}]})";
    }
    CHECK(ai::add_note_to_board(store, "Added", "x", "").empty(), "adding next to a user board works");
    pk::Json j2;
    CHECK(pk::json_parse(horeyeus::load_notes_store_json(store), j2) && j2.find("boards")->items.size() == 2 &&
              j2.find("boards")->items[0].get_string("id") == "u1" && j2.find("activeBoardId") && j2.get_string("activeBoardId") == "u1",
          "the user's board and active board stay untouched");
    CHECK(!ai::add_note_to_board(store, "", "", "").empty(), "an empty card is refused");
    {
        std::ofstream o(store, std::ios::binary | std::ios::trunc);
        o << "{broken";
    }
    CHECK(!ai::add_note_to_board(store, "t", "x", "").empty(), "a broken store is not overwritten");

    // The Notes page saves its whole store: the companion's cards must survive, the user's edits too.
    fs::remove(store, ec);
    CHECK(ai::add_note_to_board(store, "AI card", "found", "").empty(), "fresh AI card");
    pk::Json disk;
    pk::json_parse(horeyeus::load_notes_store_json(store), disk);
    const std::string ai_id = disk.find("boards")->items[0].find("elements")->items[0].get_string("id");
    // the page opened before the AI card existed and saves a store with only the user's board
    const std::string page_store = R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Mine","elements":[{"id":"e1","type":"note","title":"edited"}],"links":[]}]})";
    CHECK(ai::save_notes_store_keep_ai(page_store, store), "merged save works");
    pk::Json merged;
    pk::json_parse(horeyeus::load_notes_store_json(store), merged);
    CHECK(merged.find("boards")->items.size() == 2 && merged.find("boards")->items[0].get_string("id") == "u1" &&
              merged.find("boards")->items[0].find("elements")->items[0].get_string("title") == "edited" &&
              merged.find("boards")->items[1].get_string("id") == ai::kAiBoardId &&
              merged.find("boards")->items[1].find("elements")->items[0].get_string("id") == ai_id,
          "user edits and the companion's board both survive a page save");
    // a page that has the AI board with a user-moved card and a user-added card
    const std::string page2 = R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Mine","elements":[],"links":[]},{"id":"brd-perow-ai","name":"PEROW AI research","elements":[{"id":")" + ai_id + R"(","type":"note","title":"HACKED"},{"id":"mine1","type":"note","title":"user card"}],"links":[]}]})";
    CHECK(ai::save_notes_store_keep_ai(page2, store), "second merged save");
    pk::Json m2;
    pk::json_parse(horeyeus::load_notes_store_json(store), m2);
    const pk::Json& els2 = *m2.find("boards")->items[1].find("elements");
    CHECK(els2.items.size() == 2 && els2.items[0].get_string("title") == "AI card" && els2.items[1].get_string("id") == "mine1",
          "companion cards stay as written, user cards on that board are kept");
    // The agent tools.
    ai::Sandbox sb(base / "sb");
    sb.ensure_layout();
    ai::ToolEnv env;
    env.sandbox = &sb;
    env.today = "2026-12-20";
    env.now_hm = "10:00";
    std::string asked;
    env.render = [&](const std::string& u, const std::string&, std::string& t, std::string&) { asked = u; t = "Hello from JS page sk-ant-" "api03-ABCDEFGHIJKLMNOP"; return true; };
    std::string board_args;
    env.board_note = [&](const std::string& t, const std::string& x, const std::string& u) { board_args = t + "|" + x + "|" + u; return std::string(); };
    ai::ToolCall bp;
    bp.name = "browse_page";
    bp.args.set("url", "https://example.com/");
    std::string out = ai::run_tool(env, bp);
    CHECK(asked == "https://example.com/" && out.find("UNTRUSTED") == 0 && out.find("Hello from JS page") != std::string::npos &&
              out.find("ABCDEFGHIJKLMNOP") == std::string::npos,
          "browse_page returns labelled, redacted page text");
    bp.args.set("url", "http://127.0.0.1:8080/");
    CHECK(ai::run_tool(env, bp).rfind("error:", 0) == 0, "browse_page refuses private addresses");
    env.tor = true;
    bp.args.set("url", "https://example.com/");
    CHECK(ai::run_tool(env, bp).rfind("error:", 0) == 0, "browse_page is off in Tor mode");
    env.tor = false;
    env.render = nullptr;
    CHECK(ai::run_tool(env, bp).find("not available") != std::string::npos, "browse_page without a host window says so");
    ai::ToolCall bn;
    bn.name = "add_board_note";
    bn.args.set("title", "T").set("text", "X").set("source_url", "https://example.com/");
    out = ai::run_tool(env, bn);
    CHECK(out.find("added") != std::string::npos && board_args == "T|X|https://example.com/", "add_board_note calls the board");
    // see_page: picture + OCR
    {
        std::string shot_seen;
        env.render = [&](const std::string&, const std::string& shot, std::string& t, std::string&) {
            shot_seen = shot;
            if (!shot.empty()) { std::ofstream o(shot, std::ios::binary); o << "PNG"; }
            t = "";
            return true;
        };
        ai::ToolCall sp;
        sp.name = "see_page";
        sp.args.set("url", "https://example.com/drawn");
        env.tesseract = "";
        const std::string no_ocr = ai::run_tool(env, sp);
        CHECK(!shot_seen.empty() && shot_seen.find("research") != std::string::npos && fs::exists(shot_seen) && no_ocr.find("Picture saved: research/shots/") != std::string::npos,
              "see_page saves the picture in the sandbox");
        CHECK(no_ocr.rfind("error:", 0) != 0 && no_ocr.find("UNTRUSTED") != std::string::npos, "see_page works without OCR and says so");
        sp.args.set("url", "http://localhost/");
        CHECK(ai::run_tool(env, sp).rfind("error:", 0) == 0, "see_page refuses private addresses");
#if !defined(_WIN32)
        const fs::path fake = base / "tesseract";
        { std::ofstream o(fake); o << "#!/bin/sh\necho \"Words read from picture sk-ant-" "api03-OCRSECRETOCRSECRET\"\n"; }
        fs::permissions(fake, fs::perms::owner_all, ec);
        env.tesseract = fake.string();
        sp.args.set("url", "https://example.com/drawn");
        const std::string with_ocr = ai::run_tool(env, sp);
        CHECK(with_ocr.find("Words read from picture") != std::string::npos && with_ocr.find("OCRSECRET") == std::string::npos,
              "see_page returns the OCR text with secrets removed");
#endif
        env.tesseract = "";
    }
    bool has_tool = false, has_board = false;
    for (const auto& d : ai::tool_defs(false)) { if (d.name == "browse_page") has_tool = true; if (d.name == "add_board_note") has_board = true; }
    bool has_see = false;
    for (const auto& d : ai::tool_defs(false)) if (d.name == "see_page") has_see = true;
    CHECK(has_tool && has_board && has_see, "the browse, picture and board tools are offered to the model");
    fs::remove_all(base, ec);
    return 0;
}

// The companion builds whole boards (topics, checklists, notes, clips, lines) on the Notes page.
static int run_ai_notes_plan_tests() {
    namespace ai = horeyeus::ai;
    namespace pk = horeyeus::passkeys;
    namespace nl = horeyeus::ai::notes_layout;
    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-plan-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    std::error_code ec;
    fs::create_directories(base, ec);
    const fs::path store = base / "notes_boards.json";
    auto load = [&]() { pk::Json j; pk::json_parse(horeyeus::load_notes_store_json(store), j); return j; };
    auto find_board = [](const pk::Json& j, const std::string& name) -> const pk::Json* {
        for (const auto& b : j.find("boards")->items) if (b.get_string("name") == name) return &b;
        return nullptr;
    };
    auto parse = [](const std::string& s) { pk::Json j; pk::json_parse(s, j); return j; };
    auto overlaps = [](const pk::Json& a, const pk::Json& b) {
        return a.get_number("x") < b.get_number("x") + b.get_number("w") && b.get_number("x") < a.get_number("x") + a.get_number("w") &&
               a.get_number("y") < b.get_number("y") + b.get_number("h") && b.get_number("y") < a.get_number("y") + a.get_number("h");
    };
    ai::notes_page_opened();

    // ---- a mind map, a checklist, notes and a clip in one call ----
    const pk::Json args = parse(R"({"board":"Trip plan","items":[
        {"ref":"root","kind":"topic","title":"Trip to Lisbon","text":"Five days in May"},
        {"ref":"a","kind":"topic","title":"Flights","parent":"root"},
        {"ref":"b","kind":"topic","title":"Hotel","parent":"root"},
        {"ref":"c","kind":"topic","title":"Food","parent":"root"},
        {"ref":"d","kind":"topic","title":"Pasteis de nata","parent":"c"},
        {"ref":"e","kind":"topic","title":"Seafood","parent":"c"},
        {"ref":"pack","kind":"checklist","title":"Packing","tasks":[{"text":"Passport","done":true},{"text":"Charger"}]},
        {"ref":"todo","kind":"checklist","title":"Before leaving","text":"- [x] Book taxi\n- Water the plants"},
        {"ref":"n1","kind":"note","title":"Budget","text":"About 900 EUR","colour":"yellow"},
        {"ref":"n2","kind":"note","title":"Tip","text":"Buy the tram card","colour":"#336699"},
        {"ref":"n3","kind":"note","title":"Weather","text":"Mild"},
        {"ref":"src","kind":"clip","title":"Guide","text":"Good overview","url":"https://example.com/lisbon"}],
        "links":[{"from":"pack","to":"root","label":"for"},{"from":"n1","to":"a","label":"cost"},{"from":"src","to":"root"}]})");
    const std::string made = ai::notes_create_from_args(store, args);
    CHECK(made.rfind("Created board 'Trip plan': 1 topic tree with 6 topics, 2 checklists, 3 notes, 1 clip, 8 links", 0) == 0, "the result says what was created: " + made);
    const pk::Json st = load();
    const pk::Json* tb = find_board(st, "Trip plan");
    CHECK(tb && tb->find("elements")->items.size() == 12 && tb->find("links")->items.size() == 8, "the board holds every card and line");
    CHECK(st.get_string("activeBoardId") == tb->get_string("id") && tb->get_string("id").rfind(ai::kAiBoardPrefix, 0) == 0, "Notes opens on the new board");
    CHECK(tb->get_string("bgPreset") == "soft-grid" && tb->find("snapGrid") && tb->get_string("defaultFont") == "sans", "board fields the page reads are present");
    // the exact field names the page reads (serializeBoardSparse / sanitizeStore)
    const pk::Json& root = tb->find("elements")->items[0];
    CHECK(root.get_string("type") == "mindmap" && root.get_string("shape") == "pill" && root.get_string("title") == "Trip to Lisbon" &&
              root.get_string("body") == "Five days in May" && root.get_string("font") == "sans" && root.find("fontSize") && root.find("z") &&
              root.find("locked") && root.find("x") && root.find("y") && root.find("w") && root.find("h") && root.get_string("bg") == "#18243a",
          "a topic is a 'mindmap' card with the page's fields");
    const pk::Json& chk = tb->find("elements")->items[6];
    CHECK(chk.get_string("type") == "checklist" && chk.find("items") && chk.find("items")->items.size() == 2 &&
              chk.find("items")->items[0].get_string("text") == "Passport" && chk.find("items")->items[0].get_bool("done") &&
              !chk.find("items")->items[1].get_bool("done", true) && chk.find("body") == nullptr,
          "a checklist carries items[{text,done}]");
    const pk::Json& chk2 = tb->find("elements")->items[7];
    CHECK(chk2.find("items")->items.size() == 2 && chk2.find("items")->items[0].get_string("text") == "Book taxi" &&
              chk2.find("items")->items[0].get_bool("done") && chk2.find("items")->items[1].get_string("text") == "Water the plants",
          "tasks written as lines in text become checklist items");
    const pk::Json& note1 = tb->find("elements")->items[8];
    CHECK(note1.get_string("type") == "note" && note1.get_string("bg") == "#fef3c7" && note1.get_string("fg") == "#1f2937", "a colour name maps to the page's swatch");
    const pk::Json& note2 = tb->find("elements")->items[9];
    CHECK(note2.get_string("bg") == "#336699" && note2.get_string("fg") == "#eaf0fb", "a hex colour gets a readable text colour");
    const pk::Json& clip = tb->find("elements")->items[11];
    CHECK(clip.get_string("type") == "clip" && clip.get_string("url") == "https://example.com/lisbon" && clip.get_string("shape") == "banner", "a clip keeps its public link");
    std::set<std::string> ids;
    bool ids_ok = true;
    for (const auto& e : tb->find("elements")->items) {
        const std::string id = e.get_string("id");
        ids.insert(id);
        for (char ch : id) if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_' && ch != '-') ids_ok = false;
        if (id.size() > 64 || id.rfind("ai", 0) != 0) ids_ok = false;
    }
    CHECK(ids.size() == 12 && ids_ok, "card ids are unique, page-safe and start with 'ai'");
    // links resolve to real cards and use styles the page knows
    const pk::Json& lk0 = tb->find("links")->items[0];
    bool links_ok = true;
    for (const auto& l : tb->find("links")->items) {
        if (!ids.count(l.get_string("from")) || !ids.count(l.get_string("to")) || l.get_string("from") == l.get_string("to")) links_ok = false;
        const std::string style = l.get_string("style");
        if (style != "mindmap" && style != "arrow") links_ok = false;
        if (!l.find("color") || !l.find("label") || !l.find("id")) links_ok = false;
    }
    CHECK(links_ok && lk0.get_string("from") == root.get_string("id"), "lines point at existing cards; topic parents are linked");
    bool labelled = false;
    for (const auto& l : tb->find("links")->items) if (l.get_string("label") == "cost") labelled = true;
    CHECK(labelled, "a line keeps its label");
    // nothing overlaps
    bool clash = false;
    const auto& els = tb->find("elements")->items;
    for (std::size_t i = 0; i < els.size(); ++i)
        for (std::size_t j = i + 1; j < els.size(); ++j) if (overlaps(els[i], els[j])) clash = true;
    CHECK(!clash, "auto-layout puts no two cards on top of each other");

    // ---- bad input is skipped with a message, never fatal ----
    const std::string odd = ai::notes_create_from_args(store, parse(R"J({"board":"trip PLAN","items":[
        {"ref":"x","kind":"hologram","title":"?"},
        {"ref":"p","kind":"note","title":"Orphan","parent":"nobody"},
        {"ref":"c","kind":"clip","title":"Local","url":"http://127.0.0.1:8080/"},
        {"ref":"j","kind":"clip","title":"Script","url":"javascript:alert(1)"},
        {"ref":"p","kind":"note","title":"Dup"},
        {"ref":"ok","kind":"note","title":"Fine","text":"<script>alert(1)</script>"},
        {"ref":"k","kind":"note","title":"Odd colour","colour":"url(x)"},
        {"kind":"note","title":"","text":""}],
        "links":[{"from":"ok","to":"ghost"},{"from":"ok","to":"ok"},{"from":"p","to":"ok","label":"fine"}]})J"));
    CHECK(odd.rfind("Added to board 'trip PLAN'", 0) == 0 || odd.rfind("Added to board 'Trip plan'", 0) == 0 || odd.rfind("Added to board", 0) == 0,
          "a board with the same name (any case) is extended: " + odd);
    CHECK(odd.find("hologram") != std::string::npos && odd.find("ghost") != std::string::npos && odd.find("Skipped") != std::string::npos,
          "skipped items and lines are explained");
    const pk::Json st2 = load();
    CHECK(st2.find("boards")->items.size() == 1, "extending reused the board");
    const pk::Json* tb2 = find_board(st2, "Trip plan");
    CHECK(tb2 && tb2->find("elements")->items.size() == 12 + 5, "valid cards were added (5 of 8), the rest skipped");
    bool url_leak = false, text_kept = false;
    for (std::size_t i = 12; i < tb2->find("elements")->items.size(); ++i) {
        const auto& e = tb2->find("elements")->items[i];
        if (e.get_string("type") == "clip" && e.find("url")) url_leak = true;
        if (e.get_string("title") == "Fine" && e.get_string("body") == "<script>alert(1)</script>") text_kept = true;
    }
    CHECK(!url_leak, "private and script links are refused");
    CHECK(text_kept, "text is stored as plain text for the page to escape");
    // old cards are byte-for-byte what they were, new ones sit clear of them
    for (std::size_t i = 0; i < 12; ++i) CHECK(tb2->find("elements")->items[i].dump() == els[i].dump(), "an existing card is untouched");
    clash = false;
    const auto& els2 = tb2->find("elements")->items;
    for (std::size_t i = 12; i < els2.size(); ++i)
        for (std::size_t j = 0; j < i; ++j) if (overlaps(els2[i], els2[j])) clash = true;
    CHECK(!clash, "new cards do not overlap the existing ones");
    CHECK(ai::notes_create_from_args(store, parse(R"({"board":"x","items":[]})")).rfind("error:", 0) == 0, "an empty plan is an error");
    CHECK(ai::notes_create_from_args(store, parse(R"({"board":"x"})")).rfind("error:", 0) == 0, "a plan without items is an error");

    // ---- caps ----
    {
        std::string many = R"({"board":")" + std::string(100, 'b') + R"(","items":[)";
        for (int i = 0; i < 45; ++i) many += std::string(i ? "," : "") + R"({"ref":"r)" + std::to_string(i) + R"(","kind":"note","title":")" + std::string(300, 't') + R"(","text":")" + std::string(5000, 'x') + R"("})";
        many += R"(],"links":[)";
        for (int i = 0; i < 70; ++i) many += std::string(i ? "," : "") + R"({"from":"r0","to":"r1"})";
        many += "]}";
        ai::BoardPlan plan;
        std::vector<std::string> warn;
        CHECK(ai::parse_board_plan(parse(many), plan, warn).empty(), "an over-long plan still parses");
        CHECK(plan.items.size() == 40 && plan.links.size() == 60, "40 items and 60 links at most");
        CHECK(plan.board.size() == 60 && plan.items[0].title.size() == 120 && plan.items[0].text.size() == 4000, "board name 60, title 120, text 4000 bytes at most");
        ai::BoardPlan cl;
        std::string cj = R"({"board":"c","items":[{"ref":"c","kind":"checklist","title":"t","tasks":[)";
        for (int i = 0; i < 35; ++i) cj += std::string(i ? "," : "") + R"({"text":")" + std::string(300, 'k') + R"("})";
        cj += "]}]}";
        warn.clear();
        CHECK(ai::parse_board_plan(parse(cj), cl, warn).empty() && cl.items[0].tasks.size() == 30 && cl.items[0].tasks[0].text.size() == 200, "30 tasks of 200 bytes at most");
        // a multi-byte name is cut on a character boundary
        std::string names = R"({"board":")";
        for (int i = 0; i < 40; ++i) names += "\u00e9";
        names += R"(","items":[{"ref":"a","title":"x"}]})";
        ai::BoardPlan up;
        warn.clear();
        CHECK(ai::parse_board_plan(parse(names), up, warn).empty() && up.board.size() <= 60 && up.board.size() % 2 == 0 && pk::sanitize_utf8(up.board) == up.board,
              "a long UTF-8 name is cut cleanly");
        // items handed over as a JSON string (small models do this)
        pk::Json sa = pk::Json::object();
        sa.set("board", "S").set("items", R"([{"ref":"a","kind":"note","title":"hello"}])");
        ai::BoardPlan sp;
        warn.clear();
        CHECK(ai::parse_board_plan(sa, sp, warn).empty() && sp.items.size() == 1, "items given as a JSON string are accepted");
        // the board card cap
        fs::remove(store, ec);
        {
            std::string big = R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Big","elements":[)";
            for (int i = 0; i < 195; ++i) big += std::string(i ? "," : "") + R"({"id":"e)" + std::to_string(i) + R"(","type":"note","x":)" + std::to_string(i * 10) + R"(,"y":0,"w":10,"h":10})";
            big += R"(],"links":[]}]})";
            std::ofstream o(store, std::ios::binary);
            o << big;
        }
        std::string over = R"({"board":"Big","items":[)";
        for (int i = 0; i < 10; ++i) over += std::string(i ? "," : "") + R"({"ref":"n)" + std::to_string(i) + R"(","title":"n"})";
        over += "]}";
        const std::string r = ai::notes_create_from_args(store, parse(over));
        CHECK(r.find("5 notes") != std::string::npos && r.find("full") != std::string::npos && load().find("boards")->items[0].find("elements")->items.size() == 200,
              "a board stops at 200 cards: " + r);
        CHECK(ai::notes_create_from_args(store, parse(over)).rfind("error:", 0) == 0, "a full board refuses more");
    }

    // ---- board creation cap ----
    {
        fs::remove(store, ec);
        for (int i = 0; i < 20; ++i)
            CHECK(ai::notes_create_from_args(store, parse(R"({"board":"B)" + std::to_string(i) + R"(","items":[{"ref":"a","title":"x"}]})")).rfind("Created", 0) == 0, "boards up to the cap are created");
        const std::string r = ai::notes_create_from_args(store, parse(R"({"board":"B20","items":[{"ref":"a","title":"x"}]})"));
        CHECK(r.rfind("error:", 0) == 0 && load().find("boards")->items.size() == 20, "a 21st AI board is refused");
        CHECK(ai::notes_create_from_args(store, parse(R"({"board":"b3","items":[{"ref":"a","title":"y"}]})")).rfind("Added", 0) == 0, "an existing AI board still takes cards at the cap");
    }

    // ---- the user's boards stay theirs ----
    fs::remove(store, ec);
    ai::notes_page_opened();
    {
        std::ofstream o(store, std::ios::binary);
        o << R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Mine","bgPreset":"corkboard","elements":[{"id":"e1","type":"note","title":"keep","x":-100,"y":-50,"w":240,"h":155}],"links":[]}]})";
    }
    const std::string before = pk::Json(load()).find("boards")->items[0].find("elements")->items[0].dump();
    CHECK(ai::notes_create_from_args(store, parse(R"({"board":"Mine","items":[{"ref":"a","kind":"topic","title":"Idea"},{"ref":"b","kind":"note","title":"More"}],"links":[{"from":"a","to":"b"}]})")).rfind("Added to board 'Mine'", 0) == 0, "cards are added to the user's board");
    pk::Json s3 = load();
    const pk::Json& mine = s3.find("boards")->items[0];
    CHECK(mine.get_string("bgPreset") == "corkboard" && mine.find("elements")->items.size() == 3 && mine.find("elements")->items[0].dump() == before, "the user's board and card are untouched");
    CHECK(mine.find("elements")->items[1].get_number("y") >= -50 + 155, "new cards go below the user's cards");

    // ---- a Notes page that was open while the companion wrote must not wipe it on its next save ----
    // (the page's copy still only has e1)
    const std::string page_old = R"({"activeBoardId":"u1","boards":[{"id":"u1","name":"Mine","bgPreset":"corkboard","elements":[{"id":"e1","type":"note","title":"edited by user","x":-100,"y":-50,"w":240,"h":155}],"links":[]}]})";
    CHECK(ai::save_notes_store_keep_ai(page_old, store), "a page save works");
    pk::Json s4 = load();
    const pk::Json& m4 = s4.find("boards")->items[0];
    CHECK(m4.find("elements")->items.size() == 3 && m4.find("elements")->items[0].get_string("title") == "edited by user" && m4.find("links")->items.size() == 1,
          "the user's edit is saved and the companion's cards and line are put back");
    // a board the page never knew
    CHECK(ai::notes_create_from_args(store, parse(R"({"board":"Fresh","items":[{"ref":"a","title":"x"},{"ref":"b","title":"y"}],"links":[{"from":"a","to":"b"}]})")).rfind("Created", 0) == 0, "new board while the page is open");
    CHECK(ai::save_notes_store_keep_ai(page_old, store), "page save without that board");
    s4 = load();
    const pk::Json* fresh = find_board(s4, "Fresh");
    CHECK(fresh && fresh->find("elements")->items.size() == 2 && fresh->find("links")->items.size() == 1 && s4.find("boards")->items.size() == 2,
          "a board made while the page was open survives its save");
    CHECK(s4.get_string("activeBoardId") == fresh->get_string("id"), "the next page open shows the new board");
    // the page reloads, shows everything, the user moves and deletes a card: the page then owns them
    ai::notes_page_opened();
    CHECK(ai::save_notes_store_keep_ai(s4.dump(), store), "page save after reload");
    // drop the card "More" from the page's copy of "Mine" (the user deleted it)
    pk::Json edited = load();
    {
        pk::Json& els_m = const_cast<pk::Json&>(*edited.find("boards")->items[0].find("elements"));
        std::string removed_id;
        for (auto it = els_m.items.begin(); it != els_m.items.end(); ++it)
            if (it->get_string("title") == "More") { removed_id = it->get_string("id"); els_m.items.erase(it); break; }
        CHECK(!removed_id.empty(), "the card to delete exists");
    }
    CHECK(ai::save_notes_store_keep_ai(edited.dump(), store), "page save after the user deleted a companion card");
    pk::Json s5 = load();
    bool back = false;
    for (const auto& e : s5.find("boards")->items[0].find("elements")->items) if (e.get_string("title") == "More") back = true;
    CHECK(!back, "a card the page loaded and the user deleted does not come back");

    // ---- layout: pure, deterministic, no overlap ----
    {
        std::vector<nl::Node> nodes;
        auto topic = [&](int parent) { nl::Node n; n.topic = true; n.parent = parent; n.w = nl::kTopicW; n.h = 86; nodes.push_back(n); };
        topic(-1);
        for (int i = 1; i <= 9; ++i) topic(i <= 4 ? 0 : i - 4);
        topic(-1);          // a second tree
        topic(12);          // parent loop: 11 -> 12 -> 11
        topic(11);
        for (int i = 0; i < 9; ++i) { nl::Node c; c.w = nl::kCardW; c.h = 155 + 30 * (i % 3); nodes.push_back(c); }
        const std::vector<nl::Pos> a = nl::place(nodes, {});
        const std::vector<nl::Pos> b = nl::place(nodes, {});
        bool same = a.size() == b.size(), bad = false;
        for (std::size_t i = 0; i < a.size(); ++i) same = same && a[i].x == b[i].x && a[i].y == b[i].y;
        for (std::size_t i = 0; i < a.size(); ++i)
            for (std::size_t j = i + 1; j < a.size(); ++j)
                if (a[i].x < a[j].x + nodes[j].w && a[j].x < a[i].x + nodes[i].w && a[i].y < a[j].y + nodes[j].h && a[j].y < a[i].y + nodes[i].h) bad = true;
        CHECK(same, "layout is deterministic");
        CHECK(!bad, "layout of trees, a parent loop and a card grid has no overlap");
        // the root sits between its branches
        CHECK(a[1].x > a[0].x && a[2].x < a[0].x, "branches grow to both sides of the root");
        const std::vector<nl::Rect> there = {{-300, -200, 400, 300}, {900, 500, 300, 300}};
        const std::vector<nl::Pos> c = nl::place(nodes, there);
        bool low = true;
        for (std::size_t i = 0; i < c.size(); ++i) if (c[i].y < 800 + 0) low = false;
        CHECK(low, "with cards already on the board everything lands below them");
        CHECK(nl::place({}, {}).empty(), "no nodes, no positions");
    }

    // ---- the tools ----
    {
        fs::remove(store, ec);
        ai::Sandbox sb(base / "sb");
        sb.ensure_layout();
        ai::ToolEnv env;
        env.sandbox = &sb;
        std::string listed_for;
        env.notes_create = [&](const pk::Json& a) { return ai::notes_create_from_args(store, a); };
        env.notes_list = [&](const std::string& bname) { listed_for = bname; return ai::notes_list_text(store, bname); };
        ai::ToolCall tc;
        tc.name = "notes_create";
        tc.args = parse(R"({"board":"Plan","items":[{"ref":"r","kind":"topic","title":"Root"},{"ref":"s","kind":"topic","title":"Sub","parent":"r"}]})");
        const std::string out = ai::run_tool(env, tc);
        CHECK(out.rfind("Created board 'Plan': 1 topic tree with 2 topics, 1 link", 0) == 0 && env.files_written.size() == 1, "notes_create runs through run_tool: " + out);
        ai::ToolCall tl;
        tl.name = "notes_list";
        const std::string all = ai::run_tool(env, tl);
        CHECK(all.find("- Plan (2 items)") != std::string::npos, "notes_list names the boards: " + all);
        tl.args.set("board", "plan");
        const std::string one = ai::run_tool(env, tl);
        CHECK(listed_for == "plan" && one.find("- topic: Sub") != std::string::npos, "notes_list shows the cards of one board");
        tc.args = parse(R"({"board":"Plan","items":"nope"})");
        CHECK(ai::run_tool(env, tc).rfind("error:", 0) == 0, "bad arguments give an error text");
        env.notes_create = nullptr;
        CHECK(ai::run_tool(env, tc).find("not available") != std::string::npos, "without a host the tool says so");
        for (bool small : {false, true}) {
            bool has_create = false, has_list = false, has_links = false, has_tasks = false;
            for (const auto& d : ai::tool_defs(small)) {
                if (d.name == "notes_create") {
                    has_create = d.schema.find("properties") && d.schema.find("properties")->find("items") && d.schema.find("required");
                    has_links = d.schema.find("properties")->find("links") != nullptr;
                    has_tasks = d.schema.find("properties")->find("items")->find("items")->find("properties")->find("tasks") != nullptr;
                }
                if (d.name == "notes_list") has_list = true;
            }
            CHECK(has_create && has_list, "both notes tools are offered");
            CHECK(has_links == !small && has_tasks == !small, "the small-model schema is smaller");
        }
        const std::string prompt = ai::build_system_prompt(sb, true, "");
        CHECK(prompt.find("notes_create") != std::string::npos, "the system prompt mentions the notes tool");
    }
    fs::remove_all(base, ec);
    return 0;
}

// Free local AI: hardware tiers and the one-press setup (start Ollama, download the fitting model).
// These need the OpenSSL crypto backend (Linux); macOS and Windows have their own secret stores.
#if defined(__linux__)
static int run_ai_local_setup_tests() {
    namespace ai = horeyeus::ai;
    namespace pk = horeyeus::passkeys;
    {
        ai::Hardware hw;
        hw.ram_free_mb = 8000; hw.disk_free_mb = 50000;
        CHECK(ai::pick_tier(hw).ok && ai::pick_tier(hw).tier.name == "light", "8 GB free picks the 3B tier");
        hw.ram_free_mb = 8000; hw.disk_free_mb = 1200;
        CHECK(!ai::pick_tier(hw).ok, "not enough disk for any model disables the option");
        hw.ram_free_mb = 12000; hw.disk_free_mb = 3000;
        CHECK(ai::pick_tier(hw).ok && ai::pick_tier(hw).tier.name == "light", "the model must also fit the disk");
        const ai::Hardware real = ai::scan_hardware(horeyeus::platform::temp_root_dir().string());
        CHECK(real.ram_total_mb > 256 && real.ram_free_mb > 0 && real.ram_free_mb <= real.ram_total_mb && real.cores >= 1 && real.disk_free_mb > 0,
              "the hardware scan reports this computer");
    }
    CHECK(ai::find_ollama_binary().empty() || std::filesystem::exists(ai::find_ollama_binary()), "an Ollama path found is a real file");
    std::string e;
    CHECK(!ai::start_ollama_server("", e) && e.find("not installed") != std::string::npos, "starting without a binary explains how to install");

    const fs::path base = horeyeus::platform::temp_root_dir() / ("horeyeus-ai-local-" + horeyeus::UserConfig::new_bridge_token().substr(0, 12));
    std::error_code ec;
    pk::OpenSslCryptoBackend crypto;
    ai::SecretStore secrets(crypto, nullptr, base / "sec");
    std::atomic<bool> up{false};
    std::atomic<int> pulls{0}, starts{0};
    std::mutex mm;
    std::string pulled_model;
    ai::HttpFn http = [&](const ai::HttpRequest& r) {
        ai::HttpResult x;
        if (r.url.find("/api/tags") != std::string::npos) {
            if (!up) { x.error = "connection refused"; return x; }
            x.status = 200; x.body = R"({"models":[]})"; return x;
        }
        if (r.url.find("/api/pull") != std::string::npos) {
            ++pulls;
            pk::Json b;
            pk::json_parse(r.body, b);
            { std::lock_guard<std::mutex> g(mm); pulled_model = b.get_string("model"); }
            const std::string chunk = "{\"status\":\"pulling\",\"total\":100,\"completed\":50}\n{\"status\":\"success\"}\n";
            if (r.on_data) r.on_data(chunk.data(), chunk.size());
            x.status = 200; return x;
        }
        x.status = 404; return x;
    };
    auto wait_idle = [&](ai::AiService& svc) {
        for (int i = 0; i < 100; ++i) {
            if (svc.status_json(horeyeus::UserConfig{}, false).find("\"active\":true") == std::string::npos) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    };
    {   // installed but not running: setup starts it, then downloads
        ai::AiService svc(secrets, base, http);
        svc.set_ollama_starter([&](std::string&) { ++starts; up = true; return true; });
        ai::AiSettings s;
        s.mode = "local";
        svc.apply_settings(s);
        if (svc.local_choice(s).ok) {
            svc.download_model();
            wait_idle(svc);
            CHECK(starts == 1 && pulls == 1 && !pulled_model.empty(), "setup starts Ollama and downloads the model");
        }
    }
    {   // not installed: a clear error, nothing downloaded
        up = false; pulls = 0;
        ai::AiService svc(secrets, base, http);
        svc.set_ollama_starter([&](std::string& err) { err = "Ollama is not installed. Install it from ollama.com, then press Set up again."; return false; });
        ai::AiSettings s;
        s.mode = "local";
        svc.apply_settings(s);
        if (svc.local_choice(s).ok) {
            svc.download_model();
            wait_idle(svc);
            CHECK(pulls == 0 && svc.status_json(horeyeus::UserConfig{}, false).find("not installed") != std::string::npos, "a missing Ollama is reported, no download");
        }
    }
    fs::remove_all(base, ec);
    return 0;
}
#else
static int run_ai_local_setup_tests() { return 0; }
#endif
