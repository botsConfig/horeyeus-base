// Tests for release 2.6.4-1 item 01 "Your own sites on the start page". Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/start_tiles.hpp"
#include "../src/ui_fix4.hpp"

static int run_b1_01_tests() {
    namespace st = horeyeus::start_tiles;
    using horeyeus::UserConfig;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) ++n;
        return n;
    };

    // ---- addresses ----
    CHECK(st::clean_url("example.com") == "https://example.com", "b1-01: a bare host is saved with https://");
    CHECK(st::clean_url("  http://example.com/a?b=c  ") == "http://example.com/a?b=c", "b1-01: an http address is kept as typed");
    CHECK(st::clean_url("https://x.example/O'Brien") == "https://x.example/O%27Brien", "b1-01: a quote is percent-encoded");
    CHECK(st::clean_url("localhost:8080") == "http://localhost:8080", "b1-01: a local address gets http://");
    for (const char* bad : {"javascript:alert(1)", "data:text/html,x", "ftp://files.example/", "https://user:pw@x.example/", "user@x.example",
                            "two words", "https://a.example/a b", "perow://settings/", "file:///etc/passwd", "word", "", "   ",
                            "https://a.example/<b>", "https://"})
        CHECK(st::clean_url(bad).empty(), std::string("b1-01: address refused: ") + bad);
    CHECK(st::clean_url("https://a.example/" + std::string(2000 - 18, 'a')).size() == 2000, "b1-01: 2000 characters are accepted");
    CHECK(st::clean_url("https://a.example/" + std::string(2000 - 17, 'a')).empty(), "b1-01: 2001 characters are refused");

    // ---- add, edit, remove, move ----
    std::vector<st::Tile> t;
    CHECK(st::add(t, "My News", "news.example") == "Added My News" && t.size() == 1 && t[0].url == "https://news.example", "b1-01: add");
    CHECK(st::add(t, "", "https://mail.example/") == "Added mail.example" && t[1].title == "mail.example", "b1-01: an empty name becomes the host");
    CHECK(st::add(t, "News again", "HTTPS://News.example/") == "Updated News again" && t.size() == 2 && t[0].title == "News again",
          "b1-01: the same address twice changes the name, no second tile");
    CHECK(st::add(t, "x", "javascript:alert(1)") == "That address cannot be used" && t.size() == 2, "b1-01: a bad address adds nothing");
    st::add(t, "a\tb\nc <b>", "three.example");
    CHECK(t[2].title == "a b c <b>", "b1-01: a name is one line");
    st::add(t, std::string(100, 'n'), "long.example");
    CHECK(t[3].title == std::string(60, 'n'), "b1-01: a name is cut at 60 characters");
    CHECK(st::edit(t, "https://three.example", "Three", "3.example.org") == "Saved Three" && t[2].url == "https://3.example.org" && t[2].title == "Three",
          "b1-01: edit keeps the place");
    CHECK(st::edit(t, "https://3.example.org", "Three", "data:text/html,x") == "That address cannot be used" && t[2].url == "https://3.example.org",
          "b1-01: a bad address changes nothing");
    CHECK(st::edit(t, "https://3.example.org", "Post", "mail.example") == "Updated Post" && t.size() == 3 && t[1].title == "Post",
          "b1-01: editing to another own address merges the two");
    CHECK(st::edit(t, "https://gone.example", "x", "x.example").empty() && t.size() == 3, "b1-01: editing a removed site does nothing");
    st::move(t, t[0].url, -1);
    CHECK(t[0].url == "https://news.example", "b1-01: the first tile cannot move earlier");
    st::move(t, t[2].url, 3);
    CHECK(t[2].url == "https://long.example", "b1-01: the last tile cannot move later");
    st::move(t, "https://long.example", 0);
    CHECK(t[0].url == "https://long.example" && t[1].url == "https://news.example", "b1-01: move to the front");
    CHECK(st::remove(t, "https://long.example").rfind("Removed ", 0) == 0 && t.size() == 2, "b1-01: remove");
    for (int i = 0; t.size() < st::kMaxTiles; ++i) st::add(t, "", "n" + std::to_string(i) + ".example");
    CHECK(st::add(t, "Nine", "nine.example") == "You can keep up to 8 sites" && t.size() == 8, "b1-01: a ninth site is refused");
    CHECK(st::add(t, "Still", t[7].url) == "Updated Still", "b1-01: a full list still renames");

    // ---- the saved text and the page message ----
    const std::string two = "https://news.example/\tMy News\nhttps://mail.example/\tMail";
    CHECK(st::serialize(st::parse(two)) == two, "b1-01: parse and serialize round trip");
    CHECK(st::parse("javascript:alert(1)\tbad\ndata:x\tbad\n\nhttps://ok.example/\n").size() == 1, "b1-01: unusable saved lines are left out");
    st::Applied a = st::apply("add|A%20%7C%20B%2BC|https%3A%2F%2Fab.example%2F%3Fq%3D1%26r%3D2", two);
    CHECK(a.message == "Added A | B+C" && a.text == two + "\nhttps://ab.example/?q=1&r=2\tA | B+C", "b1-01: add message with encoded fields");
    a = st::apply("move|https%3A%2F%2Fmail.example%2F|0", two);
    CHECK(a.message.empty() && a.text == "https://mail.example/\tMail\nhttps://news.example/\tMy News", "b1-01: a move says nothing");
    a = st::apply("del|https%3A%2F%2Fmail.example%2F", two);
    CHECK(a.message == "Removed Mail" && a.text == "https://news.example/\tMy News", "b1-01: del message");
    a = st::apply("edit|https%3A%2F%2Fmail.example%2F|Post|post.example", two);
    CHECK(a.message == "Saved Post" && has(a.text, "https://post.example\tPost"), "b1-01: edit message");
    for (const char* junk : {"", "add", "add|only", "del", "move|x|99", "move|https%3A%2F%2Fmail.example%2F|-1", "nothing|a|b"})
        CHECK(st::apply(junk, two).text == two, std::string("b1-01: a malformed message changes nothing: ") + junk);

    // ---- config ----
    UserConfig c;
    c.home_pins = two;
    UserConfig back;
    back.import_config_text(c.export_config_text());
    CHECK(back.home_pins == two, "b1-01: home_pins survives export and import");
    back.reset_to_defaults();
    CHECK(back.home_pins == two, "b1-01: reset to defaults keeps the own sites");

    // ---- apply_setting saves and reloads ----
    {
        const fs::path dir = test_tmp_path("b1-01-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        UserConfig s;
        const auto r = horeyeus::port::apply_setting("cfg_home_pin:add|Docs|docs.example", s, keys, rules, dir.string());
        CHECK(r.handled && r.pages_changed && r.toast == "Added Docs" && s.home_pins == "https://docs.example\tDocs",
              "b1-01: apply_setting adds the site and asks for a redraw");
        UserConfig loaded;
        loaded.load();
        CHECK(loaded.home_pins == s.home_pins, "b1-01: the new site is saved");
        const auto refused = horeyeus::port::apply_setting("cfg_home_pin:add|x|javascript%3Aalert(1)", s, keys, rules, dir.string());
        CHECK(refused.handled && refused.pages_changed && refused.toast == "That address cannot be used" && s.home_pins == loaded.home_pins,
              "b1-01: a refused address still brings the page back");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);
    }

    // ---- routes and lists ----
    {
        using horeyeus::ui_fix4::act_applies_before_answer;
        CHECK(act_applies_before_answer({"cfg_home_pin:del|x"}) && act_applies_before_answer({"cfg_home_pin:add|" + std::string(4000, 'a')}),
              "b1-01: own-site messages are applied before the answer");
        CHECK(act_applies_before_answer({"cfg_home_pin:del|x", "cfg_home_show:tips:0"}), "b1-01: together with a start page switch too");
        CHECK(!act_applies_before_answer({"cfg_home_pin:" + std::string(8192, 'a')}) && !act_applies_before_answer({"cfg_home_show:" + std::string(100, 'a')}),
              "b1-01: the length limits stay");
        const auto& live = horeyeus::page_actions::live_page_messages();
        CHECK(std::find(live.begin(), live.end(), "top-site-hide:") != live.end(), "b1-01: top-site-hide keeps the page for Undo");
    }

    // ---- the start page ----
    const fs::path dir = test_tmp_path("b1-01-page");
    fs::create_directories(dir);
    horeyeus::BookmarkManager bm;
    bm.init((dir / "bookmarks.tsv").string());
    for (int i = 0; i < 12; ++i) bm.add_or_update_page("https://site" + std::to_string(i) + ".example.org/", "Site " + std::to_string(i));
    bm.add_or_update_page("https://www.news.example/front", "News mark");  // the newest bookmark is listed first
    bm.add_or_update_page("https://other.example/", "Other mark");
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());
    pm.record_history("https://mail.example/inbox");
    UserConfig cfg;
    cfg.home_pins = two;
    const std::string page = horeyeus::build_home_page_html(bm, cfg, &pm);
    CHECK(count(page, "class=\"tile tile-own\"") == 2 && count(page, "class=\"tile\"") == 6, "b1-01: two own and six automatic tiles, eight in all");
    const size_t first = page.find("data-pin-name=\"My News\" data-pin-i=\"0\" data-pin-n=\"2\""), second = page.find("data-pin-name=\"Mail\" data-pin-i=\"1\""),
                 mark = page.find("title=\"Other mark\""), add = page.find("class=\"tile tile-add\""), form = page.find("id=\"site-form\" hidden");
    CHECK(first != std::string::npos && second != std::string::npos && first < second && second < mark && mark < add && add < form &&
              form < page.find("</nav>", add),
          "b1-01: own sites, then bookmarks, then the Add button and the form inside the tile row");
    // (the suggestion data of the script names every bookmark, so only the tiles are looked at)
    CHECK(!has(page, "title=\"News mark\"") && !has(page, "href=\"https://mail.example/inbox\""), "b1-01: no automatic tile for a host that is an own site");
    CHECK(has(page, "aria-label=\"Edit site: My News\" title=\"Edit site\""), "b1-01: an own tile has a named edit button");
    CHECK(has(page, "data-pin-act=\"keep\" data-pin-url=\"https://other.example/\" data-pin-name=\"Other mark\"") &&
              has(page, "aria-label=\"Always show this site: Other mark\" title=\"Always show this site\""),
          "b1-01: an automatic tile has a named keep button");
    CHECK(count(page, "data-pin-act=\"keep\"") == 6 && count(page, "data-host=\"") == 6, "b1-01: own tiles have no x");

    // no automatic data
    const horeyeus::BookmarkManager none;
    const std::string empty = horeyeus::build_home_page_html(none, UserConfig());
    CHECK(has(empty, "Sites you visit often will show up here.</p><button type=\"button\" class=\"btn btn-sm\" id=\"site-add\"") &&
              has(empty, "id=\"site-form\" hidden") && !has(empty, "aria-label=\"Top sites\""),
          "b1-01: with no tiles the Add button stands under the note");
    const std::string only = horeyeus::build_home_page_html(none, cfg);
    CHECK(has(only, "aria-label=\"Top sites\"") && count(only, "class=\"tile tile-own\"") == 2 && !has(only, "Sites you visit often"),
          "b1-01: own sites alone make the tile row");

    // eight own sites
    UserConfig full;
    for (int i = 0; i < 8; ++i) full.home_pins += (i ? "\n" : "") + std::string("https://p") + std::to_string(i) + ".example/\tP";
    const std::string eight = horeyeus::build_home_page_html(bm, full, &pm);
    CHECK(count(eight, "class=\"tile tile-own\"") == 8 && count(eight, "class=\"tile\"") == 0 && !has(eight, "id=\"site-add\"") &&
              has(eight, "id=\"site-form\""),
          "b1-01: eight own sites leave no room and no Add button");

    // names and saved text are escaped, never a script link
    UserConfig evil;
    evil.home_pins = "https://e.example/\t\"><img src=x>\njavascript:alert(1)\tJs";
    const std::string ev = horeyeus::build_home_page_html(none, evil);
    CHECK(!has(ev, "<img src=x>") && has(ev, "&quot;&gt;&lt;img src=x&gt;") && !has(ev, "href=\"javascript:") && count(ev, "class=\"tile tile-own\"") == 1,
          "b1-01: own names are escaped and unusable addresses dropped");

    // Top sites off
    UserConfig off = cfg;
    off.home_show_sites = false;
    const std::string hidden = horeyeus::build_home_page_html(bm, off, &pm);
    CHECK(!has(hidden, "class=\"tile") && !has(hidden, "id=\"site-add\"") && !has(hidden, "id=\"site-form\"") && off.home_pins == two,
          "b1-01: with Top sites off there are no tiles and no button");

    // every posted name is on the whitelist
    bool posts_pin = false;
    for (const auto& name : horeyeus::page_messages::posted_by(page)) {
        posts_pin = posts_pin || name == "cfg_home_pin:";
        CHECK(horeyeus::page_messages::find(name) != nullptr, "b1-01: the start page posts a listed name: " + name);
    }
    CHECK(posts_pin, "b1-01: the start page posts cfg_home_pin:");
    return 0;
}
