// Tests for 2.6.4-1 item 03: more search engines in one click.
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/search_presets.hpp"
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/keybinds.hpp"
#include "../src/page_actions.hpp"
#include "../src/port_common.hpp"
#include "../src/privacy_manager.hpp"

#include <set>
#include <string>

static bool b103_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static int run_b1_03_tests() {
    namespace pfs = std::filesystem;
    namespace sp = horeyeus::search_presets;
    std::error_code ec;
    const pfs::path dir = test_tmp_path("horeyeus_test_b1_03");
    pfs::remove_all(dir, ec);
    pfs::create_directories(dir, ec);
    horeyeus::ExtensionsManager em;
    em.init((dir / "extensions").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());
    horeyeus::BookmarkManager bm;
    bm.init((dir / "bookmarks.txt").string());
    auto home = [&](const horeyeus::UserConfig& c) { return horeyeus::build_home_page_html(bm, c, &pm); };
    auto settings = [&](const horeyeus::UserConfig& c) { return horeyeus::build_settings_page_html(c, em, "general", &pm); };
    auto custom = [](const std::string& url) {
        horeyeus::UserConfig c;
        c.search_engine = "custom";
        c.custom_search_url = url;
        return c;
    };

    // ---- the list of presets ----
    {
        std::set<std::string> ids, names;
        for (const sp::Preset& p : sp::all()) {
            ids.insert(p.id);
            names.insert(p.name);
            CHECK(horeyeus::UserConfig::valid_custom_search_url(p.url), "b1-03: a valid search address: " + p.name);
            CHECK(sp::find_by_url(p.url) == &p && sp::label_for(p.url, "x") == p.name, "b1-03: found by its address: " + p.name);
        }
        CHECK(sp::all().size() == 5 && ids.size() == 5 && names.size() == 5, "b1-03: five presets, ids and names unique");
        CHECK(!sp::find_by_url("") && !sp::find_by_url("https://search.example.com/?q=%s") &&
                  !sp::find_by_url("https://www.google.com/search?q=%s&hl=en"),
              "b1-03: an own address is not a preset");
        CHECK(sp::label_for("https://search.example.com/?q=%s", "Custom") == "Custom", "b1-03: an own address keeps the fallback");
    }

    // ---- defaults are unchanged ----
    {
        const horeyeus::UserConfig def;
        CHECK(def.search_engine == "ddg" && def.custom_search_url.empty(), "b1-03: a new profile still searches with DuckDuckGo");
        const std::string html = settings(def);
        CHECK(b103_has(html, "id=\"sp-group\"") && !b103_has(html, "id=\"sp-ask\""), "b1-03: the row is there, without a question");
        for (const sp::Preset& p : sp::all())
            CHECK(b103_has(html, "<button type=\"button\" aria-pressed=\"false\" data-url=\"" + p.url + "\">" + p.name + "</button>"),
                  "b1-03: unmarked button " + p.name);
        CHECK(b103_has(html, "Google and Bing can link your searches to you."), "b1-03: the privacy sentence");
        CHECK(html.find("Google and Bing can link") == html.rfind("Google and Bing can link"), "b1-03: said once");
    }

    // ---- a preset is shown under its own name ----
    for (const sp::Preset& p : sp::all()) {
        const horeyeus::UserConfig c = custom(p.url);
        const std::string h = home(c);
        CHECK(b103_has(h, ">" + p.name + "</summary>") && b103_has(h, "pickEngine('custom','" + p.name + "')"), "b1-03: badge and menu name " + p.name);
        CHECK(b103_has(h, "placeholder=\"Search with " + p.name + " or type an address\""), "b1-03: placeholder names " + p.name);
        const std::string s = settings(c);
        CHECK(b103_has(s, "post('cfg_engine:custom');setTimeout(()=>location.reload(),120);\">" + p.name + "</button>") &&
                  !b103_has(s, ">Custom</button>"),
              "b1-03: the Search engine choice names " + p.name);
        CHECK(b103_has(s, "<button type=\"button\" class=\"on\" aria-pressed=\"true\" data-url=\"" + p.url + "\">" + p.name + "</button>"),
              "b1-03: marked in the new row: " + p.name);
        CHECK(horeyeus::settings_engine_name(c) == p.name, "b1-03: sentences name " + p.name);
        CHECK(!b103_has(s, "id=\"sp-ask\""), "b1-03: no question for a preset address");
    }

    // ---- an own address stays "Custom" and is not replaced without asking ----
    {
        const horeyeus::UserConfig c = custom("https://search.example.com/?q=%s");
        const std::string h = home(c);
        CHECK(b103_has(h, ">Custom</summary>") && b103_has(h, "placeholder=\"Search or type an address\""), "b1-03: own address on the start page");
        const std::string s = settings(c);
        CHECK(b103_has(s, "\">Custom</button>"), "b1-03: own address in Settings");
        CHECK(horeyeus::settings_engine_name(c) == "your custom search engine", "b1-03: own address in sentences");
        CHECK(b103_has(s, "id=\"sp-ask\"") && b103_has(s, "This replaces your own search address <b>search.example.com</b>.") &&
                  b103_has(s, ">Replace</button>") && b103_has(s, ">Cancel</button>"),
              "b1-03: the question names the host");
        CHECK(!b103_has(s, "class=\"on\" aria-pressed=\"true\" data-url="), "b1-03: no preset is marked");
        horeyeus::UserConfig idle = c;
        idle.search_engine = "ddg";
        CHECK(b103_has(settings(idle), "id=\"sp-ask\""), "b1-03: a saved address that is not in use is asked about too");
        CHECK(sp::own_host_html(custom("https://a&b.example/?q=%s")) == "a&amp;b.example", "b1-03: the host is escaped");
        CHECK(sp::own_host_html(custom("https://me:secret@s.example/?q=%s")) == "s.example", "b1-03: a password in the address is not shown");
    }

    // ---- names of the built-in engines are unchanged ----
    {
        for (const auto& [key, name] : std::vector<std::pair<std::string, std::string>>{
                 {"ddg", "DuckDuckGo"}, {"brave", "Brave Search"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Google Scholar"}}) {
            horeyeus::UserConfig c;
            c.search_engine = key;
            CHECK(horeyeus::settings_engine_name(c) == name, "b1-03: built-in name " + name);
        }
    }

    // ---- the live suggestions row says what happens ----
    {
        const std::string unused = "Not used with this search engine. What you type is sent only when you press Enter.";
        for (const std::string& url : {sp::all()[2].url, std::string("https://search.example.com/?q=%s")}) {
            const std::string s = settings(custom(url));
            CHECK(b103_has(s, unused) && !b103_has(s, "What you type in the address bar is sent to ") && b103_has(s, "data-post=\"cfg_websug\" checked"),
                  "b1-03: suggestions not used, the switch keeps its value");
        }
        const std::string def = settings(horeyeus::UserConfig());
        CHECK(b103_has(def, "What you type in the address bar is sent to DuckDuckGo to get suggestions.") && !b103_has(def, unused),
              "b1-03: built-in engines keep the old text");
    }

    // ---- choosing a preset ----
    {
        horeyeus::UserConfig c;
        horeyeus::keybinds::Keymap km;
        horeyeus::site_modes::Rules sr;
        const std::string root = (dir / "root").string();
        pfs::create_directories(root, ec);
        auto r = horeyeus::port::apply_setting("cfg_search_custom:" + sp::all()[2].url, c, km, sr, root);
        CHECK(r.handled && r.pages_changed && r.toast == "Search engine set to Ecosia", "b1-03: the message names the engine");
        CHECK(c.search_engine == "custom" && c.custom_search_url == sp::all()[2].url, "b1-03: the preset is saved and selected");
        CHECK(c.search_url_for("a") == "https://www.ecosia.org/search?q=a", "b1-03: searches go to the preset");
        r = horeyeus::port::apply_setting("cfg_search_custom:https://search.example.com/?q=%s", c, km, sr, root);
        CHECK(r.toast == "Custom search saved and selected", "b1-03: an own address keeps its message");
        CHECK(b103_has(horeyeus::page_actions::route_script("tok"), "'cfg_search_custom:'"), "b1-03: the message keeps the real bridge");
    }

    pfs::remove_all(dir, ec);
    return 0;
}
