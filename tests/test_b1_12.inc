// Tests for 2.6.4-1 item 12: the Delete browsing data page. Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_pages.hpp"
#include "../src/clear_data_form.hpp"
#include "../src/page_messages.hpp"
#include "../src/tools_pages.hpp"

namespace b1_12 {

static std::size_t count(const std::string& hay, const std::string& needle) {
    std::size_t n = 0;
    for (std::size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

}  // namespace b1_12

static int run_b1_12_tests() {
    namespace f = horeyeus::clear_data_form;
    using b1_12::count;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // ---- defaults ----
    CHECK((f::default_items() == std::vector<std::string>{"history", "cookies", "cache"}), "b1-12: history, cookies and cache are chosen on opening");
    CHECK(std::string(f::default_range()) == "hour", "b1-12: the last hour is chosen on opening");

    // ---- the tables and the message check name the same things and ranges ----
    std::vector<std::string> thing_ids, range_ids;
    for (const auto& t : f::things()) thing_ids.push_back(t.id);
    for (const auto& r : f::ranges()) range_ids.push_back(r.id);
    CHECK(thing_ids == horeyeus::clear_data_items(), "b1-12: the page offers exactly the things the browser accepts");
    CHECK(range_ids == horeyeus::clear_data_ranges(), "b1-12: the page offers exactly the ranges the browser accepts");
    for (const auto& id : thing_ids)
        for (const auto& r : range_ids)
            CHECK(horeyeus::valid_clear_data_payload("{\"items\":[\"" + id + "\"],\"range\":\"" + r + "\"}"), "b1-12: accepted " + id + " " + r);

    // ---- result text ----
    CHECK(f::result_text({"history"}, "hour") == "Deleted from the last hour: browsing history.", "b1-12: one thing");
    CHECK(f::result_text({"cache", "history"}, "day") == "Deleted from the last 24 hours: browsing history, cached files.", "b1-12: two things in table order");
    CHECK(f::result_text({"history", "cookies", "cache"}, "hour") == "Deleted from the last hour: browsing history, cookies and site data, cached files.",
          "b1-12: the everyday case");
    CHECK(f::result_text(thing_ids, "week") == "Deleted from the last 7 days: browsing history, cookies and site data, cached files, recently closed tabs. "
                                               "The whole download list was cleared.", "b1-12: five things, the download list has its own sentence");
    CHECK(f::result_text(thing_ids, "all") == "Deleted from all time: browsing history, cookies and site data, cached files, download list, "
                                              "recently closed tabs.", "b1-12: five things from all time");
    CHECK(f::result_text({"downloads"}, "hour") == "The whole download list was cleared.", "b1-12: only the download list");
    CHECK(f::result_text({"downloads"}, "all") == "Deleted from all time: download list.", "b1-12: only the download list, all time");
    CHECK(f::result_text({}, "hour").empty() && f::result_text({"bogus"}, "hour").empty() && f::result_text({"history"}, "year").empty(),
          "b1-12: nothing to say for unknown input");

    // ---- the page ----
    horeyeus::UserConfig cfg;
    cfg.bridge_token = horeyeus::UserConfig::new_bridge_token();
    const std::string page = horeyeus::clear_data_html(&cfg);
    CHECK(has(page, "<title>Delete browsing data</title>") && has(page, "<h1>Delete browsing data</h1>") && has(page, "PEROW &middot; Delete browsing data"),
          "b1-12: one name for title, heading and footer");
    for (const auto& id : thing_ids) {
        const bool on = std::find(f::default_items().begin(), f::default_items().end(), id) != f::default_items().end();
        CHECK(has(page, "name=\"item\" value=\"" + id + "\"" + (on ? " checked" : "") + " onchange=\"updateClear()\">"), "b1-12: tick matches the default " + id);
    }
    CHECK(has(page, "name=\"range\" value=\"hour\" checked onchange") && count(page, "\" checked onchange=") == 4, "b1-12: one range and three things checked");
    for (const auto& t : f::things()) CHECK(has(page, std::string("<span class=\"row-desc\">") + t.sentence + "</span>"), std::string("b1-12: sentence of ") + t.id);
    CHECK(page.find("<h2>Time range</h2>") < page.find("What to delete</h2>"), "b1-12: the time range comes first");
    CHECK(has(page, "onsubmit=\"doClear();return false\"") && has(page, "<button type=\"submit\" class=\"btn btn-del\" id=\"clear-btn\">Delete data from the last hour</button>"),
          "b1-12: Enter and the button do the same");
    CHECK(has(page, "Bookmarks, saved passwords and downloaded files are never deleted here."), "b1-12: what stays");
    CHECK(has(page, "id=\"clear-done\" role=\"status\" tabindex=\"-1\" hidden>"), "b1-12: no result before a click");

    // ---- the script ----
    const std::string js = f::script();
    CHECK(count(js, "var CD_ITEMS=[") == 1 && count(js, "CD_BTN={") == 1 && count(js, "CD_DONE={") == 1, "b1-12: the script holds the tables once");
    for (const auto& r : f::ranges()) CHECK(count(js, std::string("'") + r.button + "'") == 1, std::string("b1-12: button text written once ") + r.id);
    CHECK(has(js, "'Choose what to delete'") && has(js, "'You will be signed out of all websites.'"), "b1-12: empty state and warning");
    CHECK(count(js, "post(") == 1 && has(js, "post('clear-data:'+JSON.stringify({items:items,range:range}));"), "b1-12: one message, posted from one place");
    CHECK(count(js, "doClear(") == 1, "b1-12: only the form calls the delete function");
    CHECK(js.find("cdStore({items:items,range:range,t:t})") < js.find("post('clear-data:'"), "b1-12: the choice is kept before it is posted");

    // ---- names ----
    for (const auto& name : horeyeus::page_messages::posted_by(page))
        CHECK(horeyeus::page_messages::find(name) != nullptr, "b1-12: posted name is on the whitelist: " + name);
    const fs::path dir = test_tmp_path("horeyeus_test_b1_12");
    fs::create_directories(dir);
    horeyeus::ExtensionsManager em;
    em.init((dir / "extensions").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((dir / "privacy").string());
    const std::string settings = horeyeus::build_settings_page_html(cfg, em, "privacy", &pm);
    const std::string report = horeyeus::privacy_report_html("{}", &cfg);
    CHECK(!has(page, "Clear browsing data") && !has(report, "Clear browsing data") && !has(settings, "Clear browsing data"),
          "b1-12: the old name is gone from the page, the privacy report and Settings");
    CHECK(has(settings, "Delete browsing data&hellip;</a>") && has(settings, "Remove history, cookies and the cache for a time range") &&
          has(settings, "clear browsing data history cookies cache delete erase"), "b1-12: the Settings row, search words kept");
    // The Shortcuts section lists the command under the same name; the privacy section must not have two such rows.
    CHECK(has(settings, "clear trackers session\"><div><span class=\"row-title\">Data from this session</span>"),
          "b1-12: the saved-data card's row has its own name");
    CHECK(has(report, "href=\"perow://clear-data\">Delete browsing data</a>"), "b1-12: the privacy report button");
    std::error_code ec;
    fs::remove_all(dir, ec);
    return 0;
}
