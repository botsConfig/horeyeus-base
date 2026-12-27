// Tests for several pages at start-up (startup_pages.hpp, the config key startup_pages and the card "When PEROW
// starts"). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/startup_pages.hpp"

static bool b2_01_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static int run_b2_01_tests() {
    namespace sp = horeyeus::startup_pages;
    namespace fs = std::filesystem;
    using horeyeus::UserConfig;
    using List = std::vector<std::string>;

    // ---- one address ----
    CHECK(sp::clean("example.org") == "https://example.org", "b2-01: no scheme gets https");
    CHECK(sp::clean(" https://a.example/x ") == "https://a.example/x", "b2-01: outer spaces are cut");
    CHECK(sp::clean("http://a.example/") == "http://a.example/", "b2-01: http is kept");
    CHECK(sp::clean("perow://notes/") == "perow://notes/", "b2-01: a PEROW page");
    for (const std::string& bad : {std::string(), std::string("https://user:pw@a.example/"), std::string("perow://user:pw@notes/"),
                                   std::string("javascript:alert(1)"), std::string("file:///etc/hosts"), std::string("https://a b.example/"),
                                   std::string("a.example/one two"), std::string("about:blank"), std::string("goudp://room"), std::string("words"),
                                   "https://a.example/" + std::string(2001 - 18, 'a')})
        CHECK(sp::clean(bad).empty(), "b2-01: refused: " + bad.substr(0, 60));

    // ---- the saved text ----
    std::string eleven;
    for (int i = 0; i < 11; ++i) eleven += "https://s" + std::to_string(i) + ".example/\n";
    CHECK(sp::parse(eleven).size() == sp::kMax && sp::parse(eleven).back() == "https://s9.example/", "b2-01: at most ten pages");
    CHECK(sp::parse("a.example\njavascript:x\n\nhttps://a.example/\nhttps://b.example/\r\n") == (List{"https://a.example", "https://b.example/"}),
          "b2-01: invalid lines and repeats are left out");
    CHECK(sp::serialize({"a.example", "", "https://A.example/", "perow://notes/"}) == "https://a.example\nperow://notes/",
          "b2-01: one address per line");
    {
        std::string out = "kept";
        CHECK(!sp::read_list("a.example\nfile:///etc/hosts", out) && out == "kept", "b2-01: one bad entry refuses the list");
        CHECK(sp::read_list("a.example\n\nb.example", out) && out == "https://a.example\nhttps://b.example", "b2-01: empty fields are left out");
        CHECK(sp::read_list("", out) && out.empty(), "b2-01: an empty list can be saved");
    }

    // ---- what opens ----
    CHECK(sp::effective("https://a.example/\nperow://notes/", "") == (List{"https://a.example/", "perow://notes/"}), "b2-01: the new list");
    CHECK(sp::effective("", "https://old.example/") == List{"https://old.example/"}, "b2-01: the old address keeps working");
    CHECK(sp::effective("https://new.example/", "https://old.example/") == List{"https://new.example/"}, "b2-01: the list counts before the old address");
    CHECK(sp::effective("", "").empty() && sp::effective("", "javascript:alert(1)").empty(), "b2-01: nothing to open");

    // ---- the pages open now ----
    {
        const std::vector<sp::OpenTab> tabs = {{"https://a.example/", false, false},  {"https://secret.example/", true, false},
                                               {"perow://settings/", false, true}, {"perow://notes/", false, false},
                                               {"https://a.example/", false, false},  {"https://u:p@b.example/", false, false},
                                               {"about:blank", false, false},         {"perow://act/?t=x", false, false}};
        const sp::FromTabs got = sp::from_open_tabs(tabs, false);
        CHECK(got.urls == (List{"https://a.example/", "perow://notes/"}) && got.candidates == 2, "b2-01: web and PEROW pages in tab order");
        const sp::FromTabs tor = sp::from_open_tabs(tabs, true);
        CHECK(tor.urls.empty() && tor.candidates == 0, "b2-01: nothing while whole-browser Tor is on");
        std::vector<sp::OpenTab> many;
        for (int i = 0; i < 14; ++i) many.push_back({"https://t" + std::to_string(i) + ".example/", false, false});
        const sp::FromTabs cut = sp::from_open_tabs(many, false);
        CHECK(cut.urls.size() == 10 && cut.candidates == 14 && cut.urls.front() == "https://t0.example/", "b2-01: ten of fourteen");
    }
    CHECK(sp::result_text(0, 0) == "There are no pages to save", "b2-01: nothing saved");
    CHECK(sp::result_text(1, 1) == "Saved 1 page", "b2-01: one page");
    CHECK(sp::result_text(4, 4) == "Saved 4 pages", "b2-01: four pages");
    CHECK(sp::result_text(10, 14) == "Saved 10 of 14 pages", "b2-01: cut at ten");

    // ---- config.ini ----
    {
        UserConfig a;
        CHECK(a.startup_pages.empty(), "b2-01: the list is empty by default");
        sp::store(a, "https://a.example/?x=1#y\nperow://notes/");
        CHECK(a.startup_url == "https://a.example/?x=1#y", "b2-01: the first page stays readable for an older version");
        const std::string text = a.export_config_text();
        CHECK(b2_01_has(text, "startup_pages=https://a.example/?x=1#y\\nperow://notes/\n"), "b2-01: one config line");
        UserConfig b;
        b.import_config_text(text + "a_key_from_the_future=1\n");
        CHECK(b.startup_pages == a.startup_pages && b.startup_url == a.startup_url, "b2-01: the list survives export and import");
        sp::store(b, "");
        CHECK(b.startup_pages.empty() && b.startup_url.empty(), "b2-01: an empty list clears the old address too");
    }

    // ---- apply_setting ----
    {
        const fs::path dir = test_tmp_path("b2-01-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        UserConfig s;
        const auto ok = horeyeus::port::apply_setting("cfg_startup_pages:a.example\nperow://notes/", s, keys, rules, dir.string());
        CHECK(ok.handled && s.startup_pages == "https://a.example\nperow://notes/" && s.startup_url == "https://a.example", "b2-01: the list is saved");
        UserConfig loaded;
        loaded.load();
        CHECK(loaded.startup_pages == s.startup_pages, "b2-01: the list is in config.ini");
        const auto bad = horeyeus::port::apply_setting("cfg_startup_pages:b.example\njavascript:alert(1)", s, keys, rules, dir.string());
        CHECK(bad.handled && !bad.toast.empty() && s.startup_pages == loaded.startup_pages && s.startup_url == "https://a.example",
              "b2-01: one bad address changes nothing");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);
    }

    // ---- messages ----
    {
        const auto& live = horeyeus::page_actions::live_page_messages();
        for (const char* name : {"cfg_startup_pages:", "startup-from-tabs"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string("b2-01: whitelisted: ") + name);
            CHECK(std::find(live.begin(), live.end(), name) != live.end(), std::string("b2-01: keeps the page: ") + name);
        }
    }

    // ---- the card ----
    {
        const auto row = [](const std::string& title, const std::string&, const std::string&, const std::string& ctl) { return "[" + title + "]" + ctl; };
        const auto toggle = [](const std::string& key, bool on, const std::string&) { return "{" + key + (on ? " on}" : " off}"); };
        UserConfig cfg;
        const std::string none = sp::card_html(cfg, "<h2>H</h2>", row, toggle, true);
        CHECK(b2_01_has(none, "id=\"startup\"") && b2_01_has(none, "<h2>H</h2>[Reopen tabs from last time]{cfg_restore_tabs off}"),
              "b2-01: the reopen row is in the card");
        CHECK(b2_01_has(none, "id=\"su-empty\" style=\"margin:0 0 8px\">PEROW starts with your home page.") &&
                  b2_01_has(none, "id=\"su-when\" hidden>") && !b2_01_has(none, "id=\"su-add\" disabled"),
              "b2-01: the empty list");
        cfg.restore_tabs = true;
        cfg.startup_pages = "https://a.example/?q=1&r=\"><b>\nhttps://b.example/?q=1&r=2";
        const std::string two = sp::card_html(cfg, "", row, toggle, true);
        CHECK(!b2_01_has(two, "\"><b>") && b2_01_has(two, "value=\"https://b.example/?q=1&amp;r=2\""), "b2-01: addresses are checked and escaped");
        CHECK(sp::detail::address_line("a\"<'", 1).find("value=\"a&quot;&lt;&#39;\"") != std::string::npos, "b2-01: quotes and < are escaped");
        CHECK(b2_01_has(two, "id=\"su-when\">") && b2_01_has(two, "id=\"su-empty\" style=\"margin:0 0 8px\" hidden>"), "b2-01: a filled list");
        cfg.startup_pages = eleven;
        const std::string full = sp::card_html(cfg, "", row, toggle, true);
        CHECK(b2_01_has(full, "id=\"su-add\" disabled") && b2_01_has(full, ">You can open up to 10 pages.</span>") &&
                  b2_01_has(full, "aria-label=\"Remove page 10\"") && !b2_01_has(full, "aria-label=\"Remove page 11\""),
              "b2-01: a full list says why nothing can be added");
        cfg.startup_url = "https://old.example/";
        const std::string single = sp::card_html(cfg, "", row, toggle, false);
        CHECK(b2_01_has(single, "[Open a specific page at start-up]") && b2_01_has(single, "value=\"https://old.example/\"") &&
                  !b2_01_has(single, "su-list"),
              "b2-01: macOS and Windows keep the single field");

        horeyeus::ExtensionsManager em;
        em.init(test_tmp_path("b2-01-extensions").string());
        const std::string page = horeyeus::build_settings_page_html(UserConfig(), em, "general");
        const size_t search = page.find("id=\"search\""), card = page.find("<div class=\"card\" id=\"startup\""),
                     keywords = page.find("<div class=\"card\" id=\"downloads\""), reopen = page.find("data-post=\"cfg_restore_tabs\"");
        CHECK(search != std::string::npos && card != std::string::npos && search < card && card < keywords && reopen > card &&
                  page.find("data-post=\"cfg_restore_tabs\"", reopen + 1) == std::string::npos,
              "b2-01: the card stands after Search and startup and holds the only reopen switch");
    }
    return 0;
}
