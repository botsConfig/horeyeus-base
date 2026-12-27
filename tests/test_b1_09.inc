// Tests for release 2.6.4-1 item 09 "Never ask me for this": kinds of permission refused for every website.
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/keybinds.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/permission_defaults.hpp"
#include "../src/port_common.hpp"
#include "../src/privacy_manager.hpp"

#include <algorithm>
#include <string>
#include <vector>

static int run_b1_09_tests() {
    namespace pd = horeyeus::permission_defaults;
    namespace pmsg = horeyeus::page_messages;
    using horeyeus::Perm;
    using Kinds = std::vector<std::string>;
    using Answers = std::vector<Perm>;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // ---- stored form ----
    CHECK(pd::sanitize("").empty() && pd::sanitize(" , ,").empty(), "b1-09: an empty value stays empty");
    CHECK(pd::sanitize("notifications,location") == "location,notifications", "b1-09: fixed order");
    CHECK(pd::sanitize("microphone,camera,camera,microphone") == "camera,microphone", "b1-09: no repeats");
    CHECK(pd::sanitize("  Location , NOTIFICATIONS ") == "location,notifications", "b1-09: spaces and upper case");
    CHECK(pd::sanitize("popups,autoplay,all,*,cameras,cam era").empty(), "b1-09: unknown names are dropped");
    CHECK(pd::sanitize("notifications=allow,location=block,camera=ask").empty(), "b1-09: a key=value entry is unknown and means ask");
    CHECK(pd::blocked("camera,location", "camera") && !pd::blocked("camera,location", "microphone"), "b1-09: blocked");
    CHECK(!pd::blocked("camera", "") && !pd::blocked("camera,location", "camera,location") && !pd::blocked("popups", "popups"),
          "b1-09: only one known kind can be blocked");

    // ---- set ----
    std::string text;
    CHECK(pd::set(text, "notifications", "block") && text == "notifications", "b1-09: set block");
    CHECK(pd::set(text, "camera", "block") && text == "camera,notifications", "b1-09: set keeps the order");
    CHECK(pd::set(text, "camera", "block") && text == "camera,notifications", "b1-09: set twice adds no repeat");
    for (const char* bad : {"allow", "", "Block", "1", "block,location"})
        CHECK(!pd::set(text, "location", bad) && text == "camera,notifications", std::string("b1-09: value changes nothing: ") + bad);
    CHECK(!pd::set(text, "popups", "block") && !pd::set(text, "", "block") && !pd::set(text, "camera,location", "block") &&
              text == "camera,notifications",
          "b1-09: an unknown kind changes nothing");
    CHECK(pd::set(text, "camera", "ask") && text == "notifications", "b1-09: set ask");
    CHECK(pd::set(text, "notifications", "ask") && text.empty(), "b1-09: back to asking for everything");

    // ---- the decision ----
    for (const char* kind : {"camera", "microphone", "location", "notifications"}) {
        const std::string k = kind;
        CHECK(pd::refuse(Kinds{k}, Answers{Perm::Ask}, k), "b1-09: never refuses a site with no own choice: " + k);
        CHECK(!pd::refuse(Kinds{k}, Answers{Perm::Allow}, k), "b1-09: the site's own Allow still works: " + k);
        CHECK(!pd::refuse(Kinds{k}, Answers{Perm::Block}, k), "b1-09: a blocked site is left to the per-site path: " + k);
        for (Perm p : {Perm::Ask, Perm::Allow, Perm::Block})
            CHECK(!pd::refuse(Kinds{k}, Answers{p}, ""), "b1-09: an empty setting never refuses: " + k);
        CHECK(!pd::refuse(Kinds{k}, Answers{Perm::Ask}, "popups,bogus"), "b1-09: a broken setting never refuses: " + k);
    }
    CHECK(!pd::refuse(Kinds{"location"}, Answers{Perm::Ask}, "camera,microphone,notifications"), "b1-09: other kinds are not affected");
    const Kinds both = {"camera", "microphone"};
    CHECK(pd::refuse(both, Answers{Perm::Ask, Perm::Ask}, "camera") && pd::refuse(both, Answers{Perm::Ask, Perm::Ask}, "microphone"),
          "b1-09: camera and microphone together, one refused");
    CHECK(!pd::refuse(both, Answers{Perm::Allow, Perm::Ask}, "camera"), "b1-09: the refused one is allowed by the site");
    CHECK(pd::refuse(both, Answers{Perm::Ask, Perm::Allow}, "camera"), "b1-09: only the other one is allowed by the site");
    CHECK(!pd::refuse(both, Answers{Perm::Allow, Perm::Allow}, "camera,microphone"), "b1-09: the site allows both");
    CHECK(!pd::refuse(Kinds{}, Answers{}, "camera"), "b1-09: no kinds, nothing to refuse");

    // ---- message texts ----
    CHECK(pd::notice_text("example.com", "show notifications") == "example.com asked to show notifications. Refused by your settings.",
          "b1-09: notice for notifications");
    CHECK(pd::notice_text("example.com", "use your location") == "example.com asked for your location. Refused by your settings.",
          "b1-09: notice for location");
    CHECK(pd::notice_text("example.com", "use your camera") == "example.com asked to use your camera. Refused by your settings.",
          "b1-09: notice for the camera");
    CHECK(pd::notice_text("example.com", "use your microphone") == "example.com asked to use your microphone. Refused by your settings.",
          "b1-09: notice for the microphone");
    CHECK(pd::notice_text("", "use your camera and microphone") == "A site asked to use your camera and microphone. Refused by your settings.",
          "b1-09: notice without a host");

    // ---- config ----
    std::error_code ec;
    const fs::path dir = test_tmp_path("horeyeus_test_b1_09");
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    horeyeus::UserConfig cfg;
    CHECK(cfg.permission_defaults.empty(), "b1-09: a fresh profile asks for everything");
    cfg.permission_defaults = "notifications,location,bogus";
    CHECK(has(cfg.export_config_text(), "\npermission_defaults=location,notifications\n"), "b1-09: export is sanitized");
    const std::string ini = (dir / "config.ini").string();
    cfg.save(ini);
    {
        std::ifstream in(ini);
        const std::string saved((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(has(saved, "\npermission_defaults=location,notifications\n"), "b1-09: save is sanitized");
        horeyeus::UserConfig back;
        back.import_config_text(saved);
        CHECK(back.permission_defaults == "location,notifications", "b1-09: config round trip");
        back.import_config_text("permission_defaults=notifications=allow,everything\n");
        CHECK(back.permission_defaults.empty(), "b1-09: an unknown stored value means ask");
        back.permission_defaults = "camera";
        back.reset_to_defaults();
        CHECK(back.permission_defaults.empty(), "b1-09: reset asks again");
    }

    // ---- apply_setting ----
    {
        horeyeus::UserConfig c;
        horeyeus::keybinds::Keymap km;
        horeyeus::site_modes::Rules sr;
        const std::string root = (dir / "root").string();
        fs::create_directories(root, ec);
        auto r = horeyeus::port::apply_setting("cfg_perm_default:notifications=block", c, km, sr, root);
        CHECK(r.handled && c.permission_defaults == "notifications" && r.toast == "Sites will be refused without asking",
              "b1-09: cfg_perm_default block");
        r = horeyeus::port::apply_setting("cfg_perm_default:location=block", c, km, sr, root);
        CHECK(r.handled && c.permission_defaults == "location,notifications", "b1-09: cfg_perm_default adds a kind");
        r = horeyeus::port::apply_setting("cfg_perm_default:notifications=ask", c, km, sr, root);
        CHECK(r.handled && c.permission_defaults == "location" && r.toast == "Sites can ask again", "b1-09: cfg_perm_default ask");
        for (const char* bad : {"cfg_perm_default:", "cfg_perm_default:location", "cfg_perm_default:location=allow",
                                "cfg_perm_default:popups=block", "cfg_perm_default:=block"}) {
            r = horeyeus::port::apply_setting(bad, c, km, sr, root);
            CHECK(r.handled && r.toast.empty() && c.permission_defaults == "location", std::string("b1-09: bad payload changes nothing: ") + bad);
        }
    }

    // ---- message names ----
    {
        const auto* m = pmsg::find("cfg_perm_default:");
        CHECK(m && m->ports == pmsg::kLinux, "b1-09: cfg_perm_default: is on the whitelist for Linux");
        const auto& live = horeyeus::page_actions::live_page_messages();
        CHECK(std::find(live.begin(), live.end(), "cfg_perm_default:") != live.end(), "b1-09: the page is not redrawn before the choice is saved");
    }

    // ---- the card ----
    {
        horeyeus::ExtensionsManager em;
        em.init((dir / "extensions").string());
        horeyeus::PrivacyManager pm;
        pm.init_directories((dir / "privacy").string());
        horeyeus::UserConfig c;
        c.permission_defaults = "notifications,location";
        const std::string html = horeyeus::build_settings_page_html(c, em, "privacy", &pm);
#if defined(__linux__) && !defined(__APPLE__)
        const size_t card = html.find("id=\"site-asks\"");
        const size_t next = html.find("Your data and tools");
        CHECK(card != std::string::npos && next != std::string::npos && card < next, "b1-09: the card is before Your data and tools");
        CHECK(has(html, "What sites may ask for") && has(html, "onchange=\"event.stopPropagation()\"") &&
                  has(html, "#site-asks select{width:260px;max-width:100%}"),
              "b1-09: heading, no reload hint, wider drop-downs");
        for (const char* kind : {"notifications", "location", "camera", "microphone"}) {
            const std::string k = kind;
            const bool on = k == "notifications" || k == "location";
            const std::string ask = "<option value=\"" + k + "=ask\"" + (on ? "" : " selected") + ">Ask me each time</option>";
            const std::string never = "<option value=\"" + k + "=block\"" + (on ? " selected" : "") + ">Never: refuse without asking</option>";
            CHECK(has(html, ask + never), "b1-09: options and selection for " + k);
        }
        CHECK(has(html, "data-post=\"cfg_perm_default\" aria-label=\"Camera\""), "b1-09: the drop-down is named after its row");
        CHECK(has(html, "href=\"perow://site-settings/\">Open site settings</a>"), "b1-09: link to the exceptions");
        const std::vector<std::string> posted = pmsg::posted_by(html);
        CHECK(std::find(posted.begin(), posted.end(), "cfg_perm_default:") != posted.end(), "b1-09: the card posts cfg_perm_default:");
#else
        CHECK(!has(html, "id=\"site-asks\""), "b1-09: no card where the ports cannot refuse");
#endif
    }
    fs::remove_all(dir, ec);
    return 0;
}
