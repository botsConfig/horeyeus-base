// Tests for round 2, coder B: home page import and setup cards, setup walkthrough, keybind presets, platform shortcut labels.
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/bookmarks.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/keybinds.hpp"
#include "../src/page_messages.hpp"
#include "../src/platform.hpp"
#include "../src/port_common.hpp"
#include "../src/privacy_manager.hpp"

#include <string>
#include <vector>

static bool r2_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static int run_r2_pages_tests() {
    namespace pfs = std::filesystem;
    namespace kb = horeyeus::keybinds;
    namespace pmsg = horeyeus::page_messages;
    std::error_code ec;
    const pfs::path dir = test_tmp_path("horeyeus_test_r2_pages");
    pfs::remove_all(dir, ec);
    pfs::create_directories(dir, ec);
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager em;
    em.init((dir / "extensions").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());
    horeyeus::BookmarkManager bm;
    bm.init((dir / "bookmarks.txt").string());
    auto home = [&](const horeyeus::UserConfig& c, const std::vector<std::string>* names) {
        return horeyeus::build_home_page_html(bm, c, &pm, horeyeus::AccountSession(), nullptr, nullptr, nullptr, names);
    };

    // ---- B1: the import card on the start page ----
    {
        const std::vector<std::string> names = {"Google Chrome", "Firefox", "Firefox", "<b>Evil</b>"};
        const std::string with = home(cfg, &names);
        CHECK(r2_has(with, "Switching from another browser?") && r2_has(with, "Bring your bookmarks and history from Google Chrome, Firefox, &lt;b&gt;Evil&lt;/b&gt;") &&
                  r2_has(with, "href=\"perow://import/\"") && r2_has(with, "data-hide-card=\"import\""),
              "r2 B1: the import card names each browser once, escaped, links to perow://import/ and can be dismissed");
        CHECK(!r2_has(with, "<b>Evil</b>"), "r2 B1: browser names are escaped");
        const std::vector<std::string> none;
        CHECK(!r2_has(home(cfg, nullptr), "Switching from another browser?") && !r2_has(home(cfg, &none), "Switching from another browser?") &&
                  !r2_has(home(cfg, &none), "data-hide-card=\"import\""),
              "r2 B1: no card without detected browsers (null or empty list)");
        horeyeus::UserConfig hid = cfg;
        CHECK(hid.hide_home_card("import") && hid.hidden_home_cards.find("import") != std::string::npos && hid.is_home_card_hidden("import"), "r2 B1: import is a home card id");
        CHECK(!r2_has(home(hid, &names), "Switching from another browser?"), "r2 B1: a hidden import card is not drawn");
        CHECK(hid.show_home_card("import") && r2_has(home(hid, &names), "Switching from another browser?"), "r2 B1: a shown import card comes back");
        // the dismiss control posts the existing cfg_home_show message
        CHECK(r2_has(with, "post('cfg_home_show:'+(id==='tools'||id==='driftline'?id:'card-'+id)+':0')"), "r2 B1: the dismiss control posts cfg_home_show:card-<id>:0");
        horeyeus::UserConfig c2;
        horeyeus::keybinds::Keymap km;
        horeyeus::site_modes::Rules sr;
        const std::string root = (dir / "root").string();
        pfs::create_directories(root, ec);
        auto r = horeyeus::port::apply_setting("cfg_home_show:card-import:0", c2, km, sr, root);
        CHECK(r.handled && r.pages_changed && c2.is_home_card_hidden("import"), "r2 B1: cfg_home_show:card-import:0 hides the card");
        r = horeyeus::port::apply_setting("cfg_home_show:card-import:1", c2, km, sr, root);
        CHECK(r.handled && !c2.is_home_card_hidden("import"), "r2 B1: cfg_home_show:card-import:1 shows it again");
        CHECK(horeyeus::UserConfig::sanitize_hidden_home_cards("setup,Import,bogus") == "import,setup", "r2 B1/B2: import and setup are known card ids");
    }

    // ---- B2: the setup card ----
    {
        const std::string page = home(cfg, nullptr);
        CHECK(r2_has(page, "href=\"perow://onboarding/\"") && r2_has(page, "Set up PEROW") && r2_has(page, "data-hide-card=\"setup\""),
              "r2 B2: the start page has a Set up PEROW card that links to the walkthrough");
        horeyeus::UserConfig c = cfg;
        c.hide_home_card("setup");
        CHECK(!r2_has(home(c, nullptr), "data-hide-card=\"setup\"") && !r2_has(home(c, nullptr), "id=\"home-setup\""), "r2 B2: a dismissed setup card is gone");
    }

    // ---- B3: Settings rows ----
    {
        const std::string st = horeyeus::build_settings_page_html(cfg, em, "general", &pm);
        CHECK(r2_has(st, "Import from another browser") && r2_has(st, "href=\"perow://import/\"") && r2_has(st, "chrome firefox edge") && r2_has(st, "switch"),
              "r2 B3: Settings has the Import from another browser row with search keywords");
        CHECK(r2_has(st, "href=\"perow://onboarding/\">Set up PEROW</a>") && !r2_has(st, "Run setup again"), "r2 B3: Run setup again is now Set up PEROW");
        // B6: the default-browser row is no longer Linux only
        CHECK(r2_has(st, "Make PEROW the default browser") && r2_has(st, "setDefaultBrowser()"), "r2 B6: the default browser row is on every platform");
        CHECK(r2_has(st, "post('kb_preset:firefox')") && r2_has(st, "post('kb_preset:default')"), "r2 B5: Settings -> Shortcuts has the preset picker");
    }

    // ---- B4: the setup walkthrough ----
    {
        const std::vector<std::string> found = {"Firefox", "Brave"};
        const std::string plain = horeyeus::build_onboarding_page_html(cfg);
        const std::string html = horeyeus::build_onboarding_page_html(cfg, &found);
        for (const std::string* page : {&plain, &html})
            for (const char* step : {"welcome", "import", "look", "search", "shortcuts", "newtab", "privacy", "done"})
                CHECK(r2_has(*page, std::string("data-step=\"") + step + "\""), std::string("r2 B4: the step ") + step + " is on the page");
        CHECK(r2_has(plain, "href=\"perow://import/?from=setup\"") && !r2_has(plain, "data-import-from"), "r2 B4: the import step is there with no browser found");
        CHECK(r2_has(html, "data-import-from=\"Firefox\"") && r2_has(html, "data-import-from=\"Brave\"") && r2_has(html, "PEROW found Firefox and Brave"),
              "r2 B4: the import step lists the browsers found");
        CHECK(!r2_has(html, "perow://import/?from=setup\" target"), "r2 B4: the import link opens in the same tab");
        CHECK(r2_has(html, "id=\"step-count\"") && r2_has(html, "'Step '+cur+' of '+LAST") && r2_has(html, "URLSearchParams(pageQuery()).get('step')"),
              "r2 B4: Step n of N and the ?step= deep link");
        CHECK(r2_has(html, "e.key==='Enter'") && r2_has(html, "data-back") && r2_has(html, "data-skip") && r2_has(html, "data-next"), "r2 B4: Enter, Back, Skip and Next");
        CHECK(r2_has(html, "Make PEROW my default browser") && r2_has(html, "DEFAULT_BROWSER_MSG='set-default-browser'") && r2_has(html, "href=\"perow://settings/?tab=shortcuts\""),
              "r2 B4: default browser button and shortcuts link");
        CHECK(r2_has(html, "post('cfg_home_show:card-setup:0')") && r2_has(html, "location.href='perow://home/'") && r2_has(html, "Start browsing"),
              "r2 B4: finishing hides the setup card and goes to the start page");
        CHECK(r2_has(html, "post('kb_preset:'+p.value)") && r2_has(html, "post('cfg_vim_mode:'") && r2_has(html, "post('cfg_newtab:'+n.value)") && r2_has(html, "post('cfg_homepage:'+"),
              "r2 B4: the walkthrough posts its choices through the existing messages");
        CHECK(!cfg.vim_mode_enabled && !r2_has(plain, "name=\"vim\" value=\"1\" checked") && r2_has(plain, "START_VIM=false"), "r2 B4: Vim mode stays off by default");
        horeyeus::UserConfig vim = cfg;
        vim.vim_mode_enabled = true;
        vim.new_tab_page = "homepage";
        vim.homepage = "https://example.org/\"><script>";
        const std::string vp = horeyeus::build_onboarding_page_html(vim);
        CHECK(r2_has(vp, "name=\"vim\" value=\"1\" checked") && r2_has(vp, "value=\"homepage\" checked") && !r2_has(vp, "\"><script>"), "r2 B4: saved choices show and the address is escaped");
        // every message the pages post is on the whitelist
        for (const std::string& page : {plain, html, vp, home(cfg, &found), horeyeus::build_settings_page_html(cfg, em, "general", &pm)})
            for (const auto& name : pmsg::posted_by(page)) CHECK(pmsg::find(name) != nullptr, "r2: '" + name + "' is on the page_messages whitelist");
        for (const char* m : {"set-default-browser", "import-bookmarks-html"}) {
            const auto* e = pmsg::find(m);
            CHECK(e && e->ports == pmsg::kAll, std::string("r2 B6: ") + m + " is allowed on all ports");
        }
    }

    // ---- B5: keybind presets ----
    {
        kb::Keymap km;
        CHECK(!kb::apply_preset(km, "bogus") && km.overrides.empty(), "r2 B5: an unknown preset returns false and changes nothing");
        km.add("new_tab", "ctrl+alt+t");
        const auto before = km.overrides;
        CHECK(!kb::apply_preset(km, "") && !kb::apply_preset(km, "Firefox") && km.overrides == before, "r2 B5: names are exact; an unknown name leaves a custom map alone");
        CHECK(kb::apply_preset(km, "firefox") && km.action_for("ctrl+shift+p") == "new_iso_tab" && km.action_for("ctrl+k") == "focus_url" &&
                  km.action_for("ctrl+shift+y") == "downloads" && km.action_for("ctrl+t") == "new_tab",
              "r2 B5: firefox binds its combos and keeps the default map for the rest");
        CHECK(km.action_for("ctrl+alt+t").empty(), "r2 B5: a preset replaces earlier custom shortcuts");
        CHECK(km.action_for("ctrl+shift+a") == "palette" && km.action_for("ctrl+shift+p") != "pin_tab", "r2 B5: a taken-over combo leaves its old action, Quick find keeps Ctrl+Shift+A");
        CHECK(kb::apply_preset(km, "default") && km.overrides.empty() && km.action_for("ctrl+k") == "palette", "r2 B5: default is the same as reset all");
        // every combo the preset binds is safe and belongs to an existing action
        kb::apply_preset(km, "firefox");
        for (const auto& [id, list] : km.overrides) {
            CHECK(kb::find_action(id) != nullptr, "r2 B5: preset action exists: " + id);
            for (const auto& c : list) CHECK(kb::is_safe(c) && kb::canonical(c) == c, "r2 B5: preset combo is safe and canonical: " + c);
        }
        // L4: no action that had a shortcut loses all of them, and no combo is bound to two actions
        {
            kb::Keymap fk;
            CHECK(kb::apply_preset(fk, "firefox"), "r2 L4: the firefox preset applies");
            CHECK(fk.action_for("alt+p") == "pin_tab" && fk.combos("pin_tab") == std::vector<std::string>{"alt+p"}, "r2 L4: pin tab moves to Alt+P");
            std::map<std::string, std::string> owner;
            for (const auto& a : kb::actions()) {
                if (!a.defaults.empty()) CHECK(!fk.combos(a.id).empty(), std::string("r2 L4: ") + a.id + " still has a shortcut in the firefox preset");
                for (const auto& c : fk.combos(a.id)) {
                    CHECK(owner.find(c) == owner.end(), "r2 L4: combo bound to one action only: " + c);
                    owner[c] = a.id;
                }
            }
        }
        // through apply_setting: changes and persists
        horeyeus::UserConfig c;
        kb::Keymap k2;
        horeyeus::site_modes::Rules sr;
        const std::string root = (dir / "kbroot").string();
        pfs::remove_all(root, ec);
        pfs::create_directories(root, ec);
        auto r = horeyeus::port::apply_setting("kb_preset:firefox", c, k2, sr, root);
        CHECK(r.handled && k2.action_for("ctrl+k") == "focus_url", "r2 B5: kb_preset:firefox through apply_setting changes the keymap");
        kb::Keymap loaded;
        loaded.load(root);
        CHECK(loaded.action_for("ctrl+k") == "focus_url" && loaded.action_for("ctrl+shift+y") == "downloads", "r2 B5: the preset is persisted to keybinds.ini");
        r = horeyeus::port::apply_setting("kb_preset:nope", c, k2, sr, root);
        CHECK(r.handled && k2.action_for("ctrl+k") == "focus_url", "r2 B5: an unknown preset through apply_setting changes nothing");
        r = horeyeus::port::apply_setting("kb_preset:default", c, k2, sr, root);
        loaded.load(root);
        CHECK(r.handled && k2.overrides.empty() && loaded.overrides.empty() && loaded.action_for("ctrl+k") == "palette", "r2 B5: kb_preset:default resets and persists");
        const auto* e = pmsg::find("kb_preset:");
        CHECK(e && e->ports == pmsg::kAll, "r2 B5: kb_preset: is on the whitelist for all ports");
    }

    // ---- B7: platform shortcut labels ----
    {
        CHECK(horeyeus::shortcut_text("Ctrl+Shift+T", false) == "Ctrl+Shift+T" && horeyeus::shortcut_kbd("Ctrl+T", false) == "<kbd>Ctrl</kbd>+<kbd>T</kbd>",
              "r2 B7: Linux and Windows keep Ctrl");
        CHECK(horeyeus::shortcut_text("Ctrl+Shift+T", true) == "\xE2\x87\xA7\xE2\x8C\x98T" && horeyeus::shortcut_text("Ctrl+Alt+I", true) == "\xE2\x8C\xA5\xE2\x8C\x98I" &&
                  horeyeus::shortcut_kbd("Ctrl+K", true) == "<kbd>\xE2\x8C\x98</kbd><kbd>K</kbd>" && horeyeus::shortcut_text("F12", true) == "F12",
              "r2 B7: macOS shows the Command, Option and Shift symbols");
    }

    // ---- L2: start page tips and empty-state hints follow the platform spelling; L3: walkthrough buttons ----
    {
        const auto linux_tips = horeyeus::home_tips(false);
        const auto mac_tips = horeyeus::home_tips(true);
        CHECK(linux_tips.size() == mac_tips.size() && linux_tips.size() >= 5, "r2 L2: both spellings have every tip");
        std::string lj, mj;
        for (const auto& t : linux_tips) lj += t + "\n";
        for (const auto& t : mac_tips) mj += t + "\n";
        CHECK(r2_has(lj, "<kbd>Ctrl+Shift+T</kbd> reopens") && r2_has(lj, "<kbd>Ctrl+K</kbd>") && !r2_has(lj, "\xE2\x8C\x98"), "r2 L2: Linux and Windows tips keep Ctrl");
        CHECK(r2_has(mj, "<kbd>\xE2\x87\xA7\xE2\x8C\x98T</kbd> reopens") && r2_has(mj, "<kbd>\xE2\x8C\x98K</kbd>") && r2_has(mj, "<kbd>\xE2\x87\xA7\xE2\x8C\x98" "Delete</kbd>") &&
                  !r2_has(mj, "Ctrl"),
              "r2 L2: macOS tips show the Command and Shift symbols");
        horeyeus::UserConfig tc;
        tc.show_tips = true;
        CHECK(r2_has(horeyeus::home_tip_html(tc, 1, true), "\xE2\x87\xA7\xE2\x8C\x98T") && r2_has(horeyeus::home_tip_html(tc, 1, false), "Ctrl+Shift+T"),
              "r2 L2: home_tip_html takes the spelling");
        // L3: Skip this step only on the middle steps
        const std::string ob = horeyeus::build_onboarding_page_html(tc, nullptr);
        CHECK(r2_has(ob, ">Skip this step</button>") && !r2_has(ob, "data-skip>Skip</button>") && !r2_has(ob, "\">Skip</button>"),
              "r2 L3: the per-step button reads Skip this step");
    }

    // ---- the setup walkthrough reads ?step= through a fallback for ports that load pages from a string ----
    {
        horeyeus::UserConfig qcfg;
        const std::string ob = horeyeus::build_onboarding_page_html(qcfg, nullptr);
        CHECK(r2_has(ob, "location.search||window.__pageQuery||''") && r2_has(ob, "new URLSearchParams(pageQuery())") &&
                  !r2_has(ob, "URLSearchParams(location.search)"),
              "r2 setup: the onboarding page reads ?step= from location.search or window.__pageQuery");
    }

    pfs::remove_all(dir, ec);
    return 0;
}
