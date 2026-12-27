// Tests for Settings > Extensions (extensions_section.hpp).
// Included by tests/test_suite.cpp after the CHECK macro. Files only below the temporary folder.
#include "../src/extensions_section.hpp"
#include "../src/page_messages.hpp"

#include <set>
#include <string>
#include <vector>

static size_t b3_11_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int run_b3_11_tests() {
    namespace xs = horeyeus::extensions_section;
    namespace pmsg = horeyeus::page_messages;
    using horeyeus::HoreyeusExtension;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // ---- where it runs ----
    {
        HoreyeusExtension e;
        CHECK(xs::runs_on_text(e) == "Runs on every website", "b3-11: a global extension");
        e.global = false;
        e.site_pattern = "*";
        CHECK(xs::runs_on_text(e) == "Runs on every website", "b3-11: a star means every website");
        e.site_pattern = "example.org, <all_urls>";
        CHECK(xs::runs_on_text(e) == "Runs on every website", "b3-11: all_urls means every website");
        e.site_pattern = "wikipedia.org";
        CHECK(xs::runs_on_text(e) == "Runs only on wikipedia.org", "b3-11: one website");
        e.site_pattern = "wikipedia.org; *.example.com";
        CHECK(xs::runs_on_text(e) == "Runs only on wikipedia.org and example.com", "b3-11: two websites");
        e.site_pattern = "a.org,b.org c.org";
        CHECK(xs::runs_on_text(e) == "Runs only on a.org, b.org and c.org", "b3-11: three websites");
        e.site_pattern = "a.org,b.org,c.org,d.org,e.org";
        CHECK(xs::runs_on_text(e) == "Runs only on a.org, b.org and 3 more websites", "b3-11: many websites");
        e.site_pattern = "";
        CHECK(xs::runs_on_text(e) == "Runs nowhere: no website is set", "b3-11: no website");
        e.site_pattern = " , ; ";
        CHECK(xs::runs_on_text(e) == "Runs nowhere: no website is set", "b3-11: only separators");

        CHECK(xs::excluded_text(e).empty(), "b3-11: no website switched off");
        e.excluded_hosts = {"de.wikipedia.org"};
        CHECK(xs::excluded_text(e) == "Off on 1 website", "b3-11: one website switched off");
        e.excluded_hosts.push_back("fr.wikipedia.org");
        CHECK(xs::excluded_text(e) == "Off on 2 websites", "b3-11: two websites switched off");
    }

    // ---- one row ----
    {
        HoreyeusExtension e;
        e.id = "wiki-wide";
        e.name = "Wiki wide";
        e.global = false;
        e.enabled = false;
        e.site_pattern = "wikipedia.org";
        e.version = "2.1";
        e.author = "sam";
        const std::string plain = xs::row_html(e);
        CHECK(has(plain, "The author did not say what it does.") && has(plain, ">Runs only on wikipedia.org</p>") &&
                  has(plain, ">Off</span>") && !has(plain, " checked><span class=\"track\">") && has(plain, "Version 2.1 by sam"),
              "b3-11: an extension that is off, without a description");
        CHECK(has(plain, "value=\"only\" data-exs=\"where\" autocomplete=\"off\" checked") && has(plain, "value=\"wikipedia.org\"") &&
                  !has(plain, "To change that") && has(plain, "data-exs=\"save\" disabled"),
              "b3-11: where it runs shows what is saved");
        CHECK(has(plain, "Remove Wiki wide? Its settings and code are deleted.") && has(plain, "Export first") &&
                  has(plain, "aria-label=\"More for Wiki wide\"") && has(plain, "class=\"ext-edit\" hidden"),
              "b3-11: removing asks and names the extension");
        CHECK(!has(plain, "<textarea") && !has(plain, "onclick"), "b3-11: a row has no code field and no inline script");

        e.excluded_hosts = {"de.wikipedia.org"};
        const std::string off_on = xs::row_html(e);
        CHECK(has(off_on, "Runs only on wikipedia.org. Off on 1 website</p>") &&
                  has(off_on, "Off on de.wikipedia.org. To change that, right-click a tab with that website and choose Extensions on this site."),
              "b3-11: websites it is switched off on are named");
        e.excluded_hosts.push_back("fr.wikipedia.org");
        CHECK(has(xs::row_html(e), "Off on de.wikipedia.org and fr.wikipedia.org. To change that, right-click a tab with one of those websites"),
              "b3-11: two websites switched off");
    }

    // ---- the section: escaping, code, order, search words ----
    {
        const fs::path dir = test_tmp_path("horeyeus_test_b3_11");
        std::error_code ec;
        fs::remove_all(dir, ec);
        horeyeus::ExtensionsManager exts;
        exts.init(dir.string());
        horeyeus::UserConfig cfg;

        const std::string empty_page = xs::section_html(cfg, exts, true, "<section id=\"sec-extensions\">");
        CHECK(has(empty_page, "No extensions yet") && b3_11_count(empty_page, "href=\"perow://market/\">Open the market</a>") == 1 &&
                  !has(empty_page, "id=\"ext-more\"") && has(empty_page, "Installed extensions (1)"),
              "b3-11: empty, with one button to the market");
        CHECK(has(xs::section_html(cfg, exts, false, "<section>"), "Installed extensions (0)"), "b3-11: empty without a vault");

        HoreyeusExtension e;
        e.name = "\"><img src=x> & co";
        e.description = "<script>alert(1)</script>";
        e.author = "<b>me</b>";
        e.version = "<i>1</i>";
        e.js_code = "/*B3CODE*/</textarea></script><script>alert(2)</script>";
        e.css_code = "/*B3STYLE*/</style>";
        CHECK(!exts.install_or_update(e).id.empty(), "b3-11: the test extension is saved");

        const std::string page = xs::section_html(cfg, exts, true, "<section id=\"sec-extensions\">");
        CHECK(!has(page, "<img src=x>") && !has(page, "<script>alert") && !has(page, "<b>me</b>") && !has(page, "<i>1</i>") &&
                  has(page, "&quot;&gt;&lt;img src=x&gt; &amp; co") && has(page, "&lt;script&gt;alert(1)&lt;/script&gt;") &&
                  has(page, "Version &lt;i&gt;1&lt;/i&gt; by &lt;b&gt;me&lt;/b&gt;"),
              "b3-11: name, text, author and version are escaped");
        const size_t data = page.find("<script>const EXT_LIST=");
        const size_t data_end = page.find("</script>", data);
        const size_t code = page.find("B3CODE"), css = page.find("B3STYLE");
        CHECK(data != std::string::npos && b3_11_count(page, "B3CODE") == 1 && b3_11_count(page, "B3STYLE") == 1 && code > data &&
                  code < data_end && css > data && css < data_end && b3_11_count(page, "</script>") == 1,
              "b3-11: the code stands only in the script data and cannot end it");

        const size_t list = page.find("id=\"ext-list\""), more = page.find("id=\"ext-more\""), dev = page.find("id=\"ext-dev\"");
        CHECK(list != std::string::npos && list < more && more < dev && has(page, "<details class=\"card\" id=\"ext-dev\" data-keywords=") &&
                  !has(page, "No extensions yet") && has(page, "Installed extensions (2)") &&
                  page.find("id=\"builtin-passwords\"") < page.find("data-ext=\"img-srcx-co\""),
              "b3-11: the list, then the market, then the closed developer card");
        CHECK(has(page, "data-keywords=\"extensions extension add-on addon plugin installed pext password manager &quot;&gt;&lt;img") &&
                  has(page, "create extension import export pext") && !has(page, "class=\"row\""),
              "b3-11: the settings search finds the section, also by name");
        for (const char* id : {"nx-name", "nx-id", "nx-ver", "nx-desc", "nx-site", "nx-js", "nx-css"})
            CHECK(b3_11_count(page, "id=\"" + std::string(id) + "\"") == 1, std::string("b3-11: the field keeps its id ") + id);
        CHECK(has(page, "Extensions for Chrome and Firefox do not run in PEROW.") && has(page, "in the market to start building") &&
                  !has(page, "Extensions Store"),
              "b3-11: the market and what cannot be installed");

        // ---- messages ----
        std::set<std::string> posted;
        for (const auto& name : pmsg::posted_by(page)) {
            const pmsg::Message* m = pmsg::find(name);
            CHECK(m != nullptr && m->ports == pmsg::kAll, "b3-11: every system handles the message " + name);
            posted.insert(name);
        }
        CHECK(posted == (std::set<std::string>{"ext_delete:", "ext_install:", "ext_save:", "ext_toggle:", "notes_save:", "pwm_toggle"}),
              "b3-11: the messages of the section");
        for (const char* text : {"Enter at least one website, for example wikipedia.org.", "Enter a name for the extension.",
                                 " is not an extension. Nothing was installed.", "PEROW asks in a window of its own where ",
                                 "'Installed '", "'Updated '", "'Removed '", "'Saved '",
                                 "Not saved yet. Changes are lost when you leave this page.", "const EXT_KEY='hy_ext'"})
            CHECK(has(page, text), std::string("b3-11: the script says: ") + text);
        CHECK(has(page, "const EXT_MAX=" + std::to_string(horeyeus::kMaxPextBytes) + ";"), "b3-11: the size limit of a .pext file");

        // ---- the built-in password manager ----
        const std::string on = xs::builtin_row_html(true), off = xs::builtin_row_html(false);
        CHECK(has(on, "Built in") && has(on, "Open passwords") && has(on, "Works on https pages of the same website") &&
                  has(on, " checked><span class=\"track\">") && !has(on, "data-exs=\"remove\"") && !has(on, "data-exs=\"more\"") &&
                  !has(on, "ext_delete"),
              "b3-11: the password manager is a row with a switch and no Remove");
        CHECK(has(off, "Saved passwords stay on this computer. They are not offered until you switch it on again.") &&
                  !has(off, "Open passwords") && !has(off, " checked><span class=\"track\">") && has(off, ">Off</span>"),
              "b3-11: switched off, it says what follows");
        const std::string without = xs::section_html(cfg, exts, false, "<section>");
        CHECK(!has(without, "builtin-passwords") && !has(without, "password manager") && has(without, "Installed extensions (1)"),
              "b3-11: the section without the password manager");

        // ---- inside the settings page ----
        const std::string whole = horeyeus::build_settings_page_html(cfg, exts, "extensions");
        CHECK(has(whole, "<section id=\"sec-extensions\" class=\"sec active\"") && b3_11_count(whole, "const EXT_LIST=") == 1 &&
                  whole.find("const EXT_LIST=") > whole.find("</head>"),
              "b3-11: the settings page holds the section and the list once");
        fs::remove_all(dir, ec);
    }
    return 0;
}
