// Tests for release 2.6.4-2 item 10 "The sites I really use on the start page". Included by tests/test_suite.cpp after the
// CHECK macro.
#include "../src/builtin_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/top_sites.hpp"

static int run_b2_10_tests() {
    namespace ts = horeyeus::top_sites;
    using horeyeus::UserConfig;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) ++n;
        return n;
    };
    const int64_t day = 86400, now = 1800000000;

    // ---- the values of the settings ----
    CHECK(ts::valid_source("bookmarks") && ts::valid_source("visited") && ts::valid_source("own") && !ts::valid_source("") && !ts::valid_source("Own"),
          "b2-10: three sources");
    CHECK(ts::valid_count("4") && ts::valid_count("8") && ts::valid_count("12") && ts::valid_count("16") && !ts::valid_count("0") &&
              !ts::valid_count("08") && !ts::valid_count("20") && !ts::valid_count(""),
          "b2-10: four numbers");

    // ---- rank ----
    auto hosts = [](const std::vector<ts::Site>& sites) {
        std::string out;
        for (const auto& s : sites) out += (out.empty() ? "" : " ") + s.host;
        return out;
    };
    {
        const auto r = ts::rank({"https://recent.example/", "https://month.example/", "https://month.example/a", "https://old.example/", "https://unknown.example/"},
                                {now - day, now - 8 * day, now - 30 * day, now - 31 * day, 0}, now, 10);
        CHECK(hosts(r) == "month.example recent.example unknown.example old.example", "b2-10: score, then the site visited last");
        CHECK(r[0].score == 4 && r[0].visits == 2 && r[1].score == 3 && r[2].score == 1 && r[3].score == 1, "b2-10: a visit counts 3, 2 or 1");
    }
    {
        const auto r = ts::rank({"https://soon.example/", "https://week.example/"}, {now + 400 * day, now - 7 * day}, now, 10);
        CHECK(hosts(r) == "week.example soon.example" && r[0].score == 3 && r[1].score == 3, "b2-10: a future time counts as today");
        CHECK(ts::rank({"https://a.example/", "https://b.example/"}, {}, now, 10)[0].score == 1, "b2-10: missing times are unknown times");
    }
    {
        const auto r = ts::rank({"https://WWW.Site.Example/x", "http://site.example/y", "https://other.example/"}, {now, now, now}, now, 10);
        CHECK(hosts(r) == "site.example other.example" && r[0].visits == 2, "b2-10: one site for www. and capitals");
    }
    {
        const auto most = ts::rank({"https://a.example/one", "https://a.example/two", "https://a.example/one"}, {}, now, 10);
        CHECK(most.size() == 1 && most[0].url == "https://a.example/one" && most[0].visits == 3, "b2-10: the address opened most often");
        const auto tie = ts::rank({"https://a.example/two", "https://a.example/one"}, {}, now, 10);
        CHECK(tie[0].url == "https://a.example/one", "b2-10: at a tie the newest address");
    }
    {
        const auto r = ts::rank({"https://duckduckgo.com/?q=test", "https://www.google.com/search?q=cats", "https://duckduckgo.com/?q=more",
                                 "javascript:alert(1)", "data:text/html,x", "perow://home/", "file:///etc/hosts", "plain words",
                                 "https://once.example/"},
                                {}, now, 10);
        CHECK(hosts(r) == "once.example", "b2-10: search pages and addresses that are not http or https do not count");
        CHECK(hosts(ts::rank({"https://duckduckgo.com/"}, {}, now, 10)) == "duckduckgo.com", "b2-10: a search engine's own page counts");
    }
    {
        const auto r = ts::rank({"https://user:secret@login.example/a?x=@y"}, {}, now, 10);
        CHECK(r.size() == 1 && r[0].url == "https://login.example/a?x=@y", "b2-10: no user name or password in the address");
        std::vector<std::string> big;
        std::vector<int64_t> times;
        for (size_t i = 0; i < 5000; ++i) {
            big.push_back("https://s" + std::to_string(i % 700) + ".example/p" + std::to_string(i % 3));
            times.push_back(now - static_cast<int64_t>(5000 - i));
        }
        const auto all = ts::rank(big, times, now, big.size());
        CHECK(all.size() == 700 && all[0].visits == 8 && ts::rank(big, times, now, 5).size() == 5, "b2-10: 5000 entries");
        CHECK(ts::rank(big, times, now, 0).empty() && ts::rank({}, {}, now, 8).empty(), "b2-10: max 0 and an empty history");
    }

    // ---- choose ----
    std::vector<horeyeus::PageBookmark> marks;
    for (int i = 0; i < 9; ++i) {
        horeyeus::PageBookmark b;
        b.url = "https://mark" + std::to_string(i) + ".example/";
        b.title = "Mark " + std::to_string(i);
        marks.push_back(b);
    }
    std::vector<ts::Site> ranked = {{"mark1.example", "https://www.mark1.example/x", 9, 3}};
    for (int i = 0; i < 20; ++i) ranked.push_back({"v" + std::to_string(i) + ".example", "https://v" + std::to_string(i) + ".example/", 3, 1});
    auto keep_all = [](const std::string&) { return false; };
    for (const size_t own : {size_t{0}, size_t{3}, size_t{8}, size_t{9}}) {
        for (const size_t total : {size_t{4}, size_t{16}}) {
            const size_t room = total > own ? total - own : 0;
            const std::string what = std::to_string(own) + " own, " + std::to_string(total) + " in all";
            const auto both = ts::choose("bookmarks", total, own, marks, ranked, keep_all);
            const auto seen = ts::choose("visited", total, own, marks, ranked, keep_all);
            CHECK(both.size() == room && seen.size() == room && ts::choose("own", total, own, marks, ranked, keep_all).empty(),
                  "b2-10: the other tiles fill up to the number: " + what);
            for (size_t i = 0; i < room; ++i) {
                CHECK(both[i].bookmarked == (i < marks.size()) && !seen[i].bookmarked, "b2-10: bookmarks first, or visited sites only: " + what);
                CHECK(i >= marks.size() || both[i].label == marks[i].title, "b2-10: bookmarks keep their order: " + what);
            }
            if (room > marks.size()) CHECK(both[marks.size()].label == "v0.example", "b2-10: no second tile for a bookmarked site: " + what);
            if (room) CHECK(seen[0].label == "mark1.example" && seen[0].url == "https://www.mark1.example/x", "b2-10: a visited tile is named by its site");
        }
    }
    {
        const auto out = ts::choose("bookmarks", 16, 0, marks, ranked, [&](const std::string& url) { return has(url, "mark3.") || has(url, "v2."); });
        for (const auto& t : out) CHECK(!has(t.url, "mark3.") && !has(t.url, "v2."), "b2-10: removed and own sites are left out");
        std::vector<horeyeus::PageBookmark> odd(4);
        odd[0].url = "javascript:alert(1)";
        odd[1].url = " Java\tScript:alert(1)";
        odd[2].url = "data:text/html,x";
        odd[3].url = "https://name:pw@kept.example/p";
        odd[3].title = odd[3].url;
        const auto kept = ts::choose("bookmarks", 8, 0, odd, {}, keep_all);
        CHECK(kept.size() == 1 && kept[0].url == "https://kept.example/p" && kept[0].label == kept[0].url,
              "b2-10: no tile runs a script, and none shows a password");
        CHECK(ts::choose("nonsense", 4, 0, marks, ranked, keep_all)[0].bookmarked, "b2-10: an unknown source reads as the default");
    }

    // ---- config ----
    {
        UserConfig c;
        CHECK(c.home_sites == "bookmarks" && c.home_sites_count == 8, "b2-10: the defaults");
        c.home_sites = "own";
        c.home_sites_count = 16;
        UserConfig back;
        back.import_config_text(c.export_config_text());
        CHECK(back.home_sites == "own" && back.home_sites_count == 16, "b2-10: both survive export and import");
        back.import_config_text("home_sites=everything\nhome_sites_count=1000\n");
        CHECK(back.home_sites == "bookmarks" && back.home_sites_count == 8, "b2-10: unknown values read as the default");

        const fs::path dir = test_tmp_path("b2-10-config");
        fs::create_directories(dir);
        const std::string ini = (dir / "config.ini").string();
        UserConfig{}.save(ini);
        UserConfig first, second;
        first.load(ini);
        second.load(ini);
        first.home_sites = "visited";
        first.home_sites_count = 12;
        first.save(ini);
        second.save(ini);  // a window that did not touch the two rows
        UserConfig read;
        read.load(ini);
        CHECK(read.home_sites == "visited" && read.home_sites_count == 12, "b2-10: another window's save does not undo the choice");
        second.reset_to_defaults();
        second.save(ini);
        read.load(ini);
        CHECK(read.home_sites == "bookmarks" && read.home_sites_count == 8, "b2-10: reset to defaults is written");
    }

    // ---- the page messages ----
    {
        const fs::path dir = test_tmp_path("b2-10-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        fs::remove(ini, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        auto apply = [&](const std::string& msg, UserConfig& cfg) { return horeyeus::port::apply_setting(msg, cfg, keys, rules, dir.string()); };
        UserConfig s;
        for (const char* bad : {"cfg_home_sites:", "cfg_home_sites:all", "cfg_home_sites_count:", "cfg_home_sites_count:9", "cfg_home_sites_count:12x",
                                "cfg_home_sites_count:99999999999999999999"}) {
            const auto r = apply(bad, s);
            CHECK(r.handled && !r.pages_changed && s.home_sites == "bookmarks" && s.home_sites_count == 8 && !fs::exists(ini),
                  std::string("b2-10: a bad message changes nothing: ") + bad);
        }
        const auto a = apply("cfg_home_sites:visited", s);
        const auto b = apply("cfg_home_sites_count:12", s);
        UserConfig loaded;
        loaded.load();
        CHECK(a.handled && a.pages_changed && b.handled && b.pages_changed && loaded.home_sites == "visited" && loaded.home_sites_count == 12,
              "b2-10: both choices are saved and the pages redrawn");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);

        for (const char* name : {"cfg_home_sites:", "cfg_home_sites_count:"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string("b2-10: whitelisted: ") + name);
            bool live = false;
            for (const auto& p : horeyeus::page_actions::live_page_messages()) live = live || std::string(name).rfind(p, 0) == 0;
            CHECK(live, std::string("b2-10: the settings page keeps the chosen value: ") + name);
        }
    }

    // ---- the settings rows ----
    {
        UserConfig c;
        const std::string rows = horeyeus::home_sites_rows_html(c);
        CHECK(has(rows, "Sites to show") && has(rows, "Number of sites") && has(rows, "data-post=\"cfg_home_sites\"") &&
                  has(rows, "data-post=\"cfg_home_sites_count\"") && has(rows, "choose(this);homeSitesSource(this)") && has(rows, "class=\"ctl-short\""),
              "b2-10: two rows");
        CHECK(has(rows, "<option value=\"bookmarks\" selected>My bookmarks, then sites I visit most</option>") &&
                  has(rows, "<option value=\"8\" selected>8</option>") && count(rows, "<select disabled") + count(rows, "\" disabled") == 0,
              "b2-10: both are usable and show the values");
        c.home_sites = "own";
        const std::string own = horeyeus::home_sites_rows_html(c);
        CHECK(count(own, "<select disabled") == 1 && has(own, "<span class=\"row-desc\">Only used when PEROW fills up the tiles.</span>"),
              "b2-10: with own sites only the number has no effect");
        c.home_show_sites = false;
        const std::string off = horeyeus::home_sites_rows_html(c);
        CHECK(count(off, "<span class=\"row-desc\">Turn on Top sites first.</span>") == 2 && count(off, "<select disabled") == 1 &&
                  has(off, "max-width:100%\" disabled"),
              "b2-10: with Top sites off both rows are disabled");
#if defined(__linux__) && !defined(__APPLE__)
        const std::string cards = horeyeus::build_layout_settings_cards_html(UserConfig());
        const size_t top = cards.find("Tiles under the search box"), source = cards.find("Sites to show"), tools = cards.find("Workspace tools</span>");
        CHECK(top < source && source < tools && tools != std::string::npos, "b2-10: the rows stand directly after Top sites");
        for (const auto& name : horeyeus::page_messages::posted_by(cards))
            CHECK(horeyeus::page_messages::find(name) != nullptr, "b2-10: the card posts a listed name: " + name);
#endif
    }

    // ---- the start page ----
    const fs::path dir = test_tmp_path("b2-10-page");
    fs::create_directories(dir);
    horeyeus::BookmarkManager bm;
    bm.init((dir / "bookmarks.tsv").string());
    for (int i = 9; i >= 1; --i)
        bm.add_or_update_page("https://mark" + std::to_string(i) + ".example/", "Mark " + std::to_string(i));
    const std::string before = horeyeus::build_home_page_html(bm, UserConfig());
    CHECK(count(before, "class=\"tile\"") == 8 && has(before, "title=\"Mark 1\"") && has(before, "title=\"Mark 8\"") && !has(before, "title=\"Mark 9\""),
          "b2-10: without visits the default shows the eight newest bookmarks");

    horeyeus::PrivacyManager pm;
    const int64_t today = static_cast<int64_t>(std::time(nullptr));
    pm.record_history_at("https://once.example/", today);
    for (int i = 0; i < 2; ++i) {
        pm.record_history_at("https://www.weekly.example/", today - (6 - i) * day);
        pm.record_history_at("https://daily.example/start", today - 3 * day);
    }
    for (int i = 0; i < 3; ++i) {
        pm.record_history_at("https://daily.example/start", today - day);
        pm.record_history_at("https://duckduckgo.com/?q=test", today);
    }
    UserConfig visited;
    visited.home_sites = "visited";
    const std::string used = horeyeus::build_home_page_html(bm, visited, &pm);
    const size_t a = used.find("title=\"daily.example\""), b = used.find("title=\"weekly.example\""), c = used.find("title=\"once.example\"");
    CHECK(a != std::string::npos && a < b && b < c && c != std::string::npos && count(used, "class=\"tile\"") == 3 &&
              !has(used, "title=\"duckduckgo.com\"") && !has(used, "title=\"Mark 1\""),
          "b2-10: visited sites by use, no search engine, no bookmark");
    UserConfig twelve;
    twelve.home_sites_count = 12;
    const std::string more = horeyeus::build_home_page_html(bm, twelve, &pm);
    CHECK(count(more, "class=\"tile\"") == 12 && more.find("title=\"Mark 9\"") < more.find("title=\"daily.example\"") &&
              has(more, "title=\"once.example\""),
          "b2-10: twelve tiles are nine bookmarks and three visited sites");
    visited.hide_top_site("daily.example");
    CHECK(!has(horeyeus::build_home_page_html(bm, visited, &pm), "title=\"daily.example\""), "b2-10: a removed site stays away");

    UserConfig own;
    own.home_sites = "own";
    const std::string none = horeyeus::build_home_page_html(bm, own, &pm);
    CHECK(has(none, "Add the sites you want to see here.</p><button type=\"button\" class=\"btn btn-sm\" id=\"site-add\"") &&
              !has(none, "Sites you visit often") && !has(none, "class=\"tile\""),
          "b2-10: only own sites, and none yet");
    visited.home_show_sites = false;
    CHECK(!has(horeyeus::build_home_page_html(bm, visited, &pm), "class=\"tile"), "b2-10: Top sites off");
    UserConfig empty;
    empty.home_sites = "visited";
    CHECK(has(horeyeus::build_home_page_html(bm, empty), "Sites you visit often will show up here."), "b2-10: nothing visited yet");
    return 0;
}
