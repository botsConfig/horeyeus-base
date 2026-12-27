// Tests for the history page redesign (rows with title and time, one row per day and address, a question before
// "Clear history"). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_extra_pages.hpp"
#include "../src/history_page_rows.hpp"
#include "../src/page_messages.hpp"

static int run_b1_11_tests() {
    namespace hy = horeyeus;
    namespace hp = horeyeus::history_page;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
        return n;
    };
    hy::UserConfig cfg;
    cfg.bridge_token = "tokb111";
    const long long day = hy::history_days_from_civil(2026, 12, 25) * 86400;  // 25 Dec 2026, 00:00 UTC
    const long long now = day + 15 * 3600;

    // ---- merging per day and address, newest first ----
    {
        const std::vector<hy::HistoryEntry> entries = {{"https://a.example/", day - 3600}, {"https://a.example/", day + 100},
                                                         {"https://b.example/", day + 200, "B"}, {"https://a.example/", day + 300, "A now"},
                                                         {"https://c.example/", day + 400}, {"https://a.example/", day + 500}};
        const auto rows = hp::rows(entries, now, 0);
        CHECK(rows.size() == 4, "one row per day and address: " + std::to_string(rows.size()));
        CHECK(rows[0].url == "https://a.example/" && rows[0].visits == 3 && rows[0].ts == day + 500, "three visits today, the latest time wins");
        CHECK(rows[1].url == "https://c.example/" && rows[2].url == "https://b.example/", "rows are newest first");
        CHECK(rows[3].url == "https://a.example/" && rows[3].visits == 1 && rows[3].ts == day - 3600 && rows[3].day == rows[0].day - 1,
              "a visit on the day before stays a row of its own");
        CHECK(rows[0].title == "A now" && rows[0].link_text == "A now" && rows[0].second_line == "a.example", "the known title is the link");
        CHECK(rows[1].title.empty() && rows[1].link_text == "c.example" && rows[1].second_line.empty(), "without a title there is no second line");
        // The day follows the viewer's clock: 23:00 and 01:00 UTC are one day two hours east.
        const std::vector<hy::HistoryEntry> night = {{"https://a.example/", day - 3600}, {"https://a.example/", day + 3600}};
        CHECK(hp::rows(night, now, 0).size() == 2 && hp::rows(night, now, 2 * 3600).size() == 1, "merging follows the time zone");
        // A time from a clock that was ahead is under "Today" and merges there.
        CHECK(hp::rows(std::vector<hy::HistoryEntry>{{"https://a.example/", day + 10}, {"https://a.example/", now + 2 * 86400}}, now, 0).size() == 1,
              "a time in the future counts as today");
        const auto untimed = hp::rows(std::vector<hy::HistoryEntry>{{"https://a.example/", 0}, {"https://b.example/", 0}, {"https://a.example/", 0}}, 0, 0);
        CHECK(untimed.size() == 2 && untimed[0].url == "https://a.example/" && untimed[0].visits == 2 && untimed[0].time_text.empty(),
              "visits without a time merge and have no time text");
        CHECK(hp::rows(std::vector<hy::HistoryEntry>{}, now, 0).empty(), "no entries, no rows");
    }

    // ---- time text ----
    {
        CHECK(hp::clock_text(day, 0) == "00:00" && hp::clock_text(day - 1, 0) == "23:59", "midnight");
        CHECK(hp::clock_text(day + 14 * 3600 + 32 * 60 + 59, 0) == "14:32", "hours and minutes");
        CHECK(hp::clock_text(day + 20 * 3600, 5 * 3600 + 1800) == "01:30", "offset +5:30 runs into the next day");
        CHECK(hp::clock_text(day + 3600, -8 * 3600) == "17:00", "offset -8 runs into the day before");
        CHECK(hp::clock_text(0, 0).empty() && hp::clock_text(-4, 3600).empty(), "no time known, no text");
    }

    // ---- readable address ----
    {
        CHECK(hp::readable_address("https://www.example.org/docs/setup") == "example.org/docs/setup", "no https:// and no www.");
        CHECK(hp::readable_address("http://example.org/a") == "http://example.org/a", "an unencrypted address keeps its scheme");
        CHECK(hp::readable_address("https://example.org/") == "example.org" && hp::readable_address("https://Example.org") == "example.org",
              "an address with only a host");
        CHECK(hp::readable_address("https://www.com/") == "www.com", "www. stays when it is the name itself");
        CHECK(hp::readable_address("https://bank.example:pw@evil.example/x") == "evil.example/x", "user name and password never stand before the host");
        CHECK(hp::readable_address("https://localhost:3000/x") == "localhost:3000/x" && hp::readable_address("https://[::1]:8/x") == "[::1]:8/x", "the port stays");
        CHECK(hp::readable_address("https://a.example/a%20b/%C3%A9?q=%E2%9C%93") == "a.example/a b/\xC3\xA9?q=\xE2\x9C\x93", "printable text is decoded");
        CHECK(hp::readable_address("https://a.example/%00%0A%7F%C2%85%E2%80%AE%E2%80%8B") == "a.example/%00%0A%7F%C2%85%E2%80%AE%E2%80%8B",
              "encoded control, direction and invisible characters stay encoded");
        CHECK(hp::readable_address("https://a.example/a%2Fb%3Fc%23d%2541") == "a.example/a%2Fb%3Fc%23d%2541", "%2F and other separators stay encoded");
        CHECK(hp::readable_address("https://a.example/%C3x%FF%2") == "a.example/%C3x%FF%2", "broken sequences stay as written");
        CHECK(hp::readable_address(std::string("https://a.example/\x01\xE2\x80\xAE")) == "a.example/%01%E2%80%AE", "raw control characters are written out");
        CHECK(hp::readable_address("https://%77ww.a.example/") == "%77ww.a.example", "nothing is decoded in the host");
        const std::string longp = "https://a.example/" + std::string(5000, 'x');
        CHECK(hp::readable_address(longp) == "a.example/" + std::string(5000, 'x'), "a very long path is not cut and the host stays first");
        CHECK(hp::readable_address("file:///home/u/My%20Notes.txt") == "file:///home/u/My Notes.txt" && hp::readable_address("file:///") == "file:///", "file addresses");
        CHECK(hp::readable_address("perow://settings/") == "perow://settings" && hp::readable_address("data:text/plain,a%20b") == "data:text/plain,a%20b",
              "other schemes");
    }

    // ---- the page: titled and untitled rows ----
    {
        const std::vector<hy::HistoryEntry> entries = {{"https://news.example/a", day - 100}, {"https://www.example.org/docs/setup", day + 60},
                                                         {"https://news.example/a", day + 3600, "Big <b>news</b>"},
                                                         {"https://news.example/a", day + 7200, "Big <b>news</b>"},
                                                         {"https://news.example/a", day + 14 * 3600 + 32 * 60, "Big <b>news</b>"},
                                                         {"file:///srv/x", day + 14 * 3600 + 40 * 60, "Local"}};
        const std::string page = hy::build_history_page_dated_html(entries, cfg, now, 0);
        CHECK(count(page, "<div class=\"row hist-row\" data-hist ") == 4, "four rows: three today, one yesterday");
        CHECK(has(page, "<span class=\"muted hist-t\">14:32</span><div class=\"hist-m\"><a class=\"hist-a\" href=\"https://news.example/a\" title=\"https://news.example/a\">"
                        "Big &lt;b&gt;news&lt;/b&gt;</a>"),
              "time, then the escaped title as the link");
        CHECK(!has(page, "<b>news"), "the title is never markup");
        CHECK(has(page, "<div class=\"muted hist-s\"><a class=\"muted\" href=\"#\" data-host=\"news.example\" title=\"More from this site\" "
                        "onclick=\"histSite(this);return false\">news.example</a><span>/a</span></div>"),
              "under the title: site as the filter, then the path");
        CHECK(has(page, "<span class=\"badge\">3 visits</span>") && count(page, " visits</span>") == 1, "3 visits on one row, no badge for single visits");
        CHECK(has(page, "title=\"https://www.example.org/docs/setup\">example.org/docs/setup</a></div>"), "without a title the readable address is the link, no second line");
        CHECK(has(page, "<a class=\"btn btn-sm btn-ghost\" aria-label=\"More from this site\" href=\"#\" data-host=\"www.example.org\"") &&
                  count(page, "aria-label=\"More from this site\"") == 2,
              "rows without a title have the filter button before the remove button");
        CHECK(has(page, "<div class=\"muted hist-s\"><span>file:///srv/x</span></div>"), "no site filter for an address without a site");
        CHECK(!has(page, ">Open</a>"), "no Open buttons");
        CHECK(has(page, ">4 pages</span>") && has(page, "role=\"status\" aria-live=\"polite\""), "the counter counts rows");
        CHECK(has(page, "(active?n+' of ':'')+total+(total===1?' page':' pages')"), "while searching: 3 of 12 pages");
        CHECK(has(hy::build_history_page_dated_html({{"https://a.example/", day}}, cfg, now, 0), ">1 page</span>"), "one page");
        CHECK(has(page, "<div class=\"muted\">Isolated and Tor tabs are never recorded. <span>Forgotten when you close PEROW.</span>") &&
                  !has(page, "The cache is deleted"),
              "header line");
    }

    // ---- header: one Export menu, search tips closed, the question ----
    {
        const std::string page = hy::build_history_page_html({"https://a.example/"}, cfg);
        CHECK(has(page, "<details class=\"hist-menu\" id=\"hist-exp\"><summary class=\"btn\">Export</summary>"), "the exports are in one menu, closed");
        CHECK(has(page, "id=\"hist-exp-off\" disabled hidden>Export</button>"), "the disabled button is hidden while there are entries");
        CHECK(has(page, "<details class=\"hist-tips\"><summary class=\"muted\">Search tips</summary>"), "search tips are closed at first");
        CHECK(has(page, "aria-expanded=\"false\" aria-controls=\"hist-ask\" onclick="), "Clear history opens the question");
        CHECK(has(page, "<section class=\"card\" id=\"hist-ask\" role=\"group\" aria-labelledby=\"hist-ask-h\" hidden>") &&
                  has(page, "Delete all history? This cannot be undone.") &&
                  has(page, "<a class=\"btn\" href=\"perow://clear-data/?items=history\">Choose a time range</a>") && has(page, ">Cancel</button>"),
              "the question is hidden at first and has its three controls");
        CHECK(count(page, "history_clear:") == 1 &&
                  has(page, "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('history_clear:');histAskSent()\">Delete all history</button>"),
              "only the button in the question posts history_clear:");
        CHECK(has(page, "(open?document.getElementById('hist-no'):b).focus()"), "Cancel gets the focus");
        for (const auto& name : hy::page_messages::posted_by(page)) CHECK(hy::page_messages::find(name) != nullptr, "page posts a listed message: " + name);
        CHECK(has(page, "all.filter(function(r){return r.dataset.url===url;}).forEach(function(row){row.parentNode.removeChild(row);});"),
              "remove takes away every row of the address");
    }

    // ---- no times, empty history, both builders ----
    {
        const std::string flat = hy::build_history_page_html({"https://a.example/", "https://b.example/", "https://a.example/"}, cfg);
        CHECK(!has(flat, "class=\"muted hist-t\"") && !has(flat, "data-day-head style"), "no time column and no headings without times");
        CHECK(count(flat, "<div class=\"row hist-row\" data-hist ") == 2 && has(flat, ">2 visits</span>") && has(flat, ">2 pages</span>"),
              "the undated builder goes through the same rows");
        CHECK(flat == hy::build_history_page_dated_html({{"https://a.example/", 0}, {"https://b.example/", 0}, {"https://a.example/", 0}}, cfg, 0, 0),
              "both builders draw the same page");
        const std::string none = hy::build_history_page_html({}, cfg);
        CHECK(has(none, "id=\"hist-exp\" hidden>") && has(none, "id=\"hist-exp-off\" disabled>Export</button>"), "empty history: Export is disabled");
        CHECK(has(none, "aria-controls=\"hist-ask\" disabled onclick="), "empty history: Clear history is disabled");
        const size_t del_hover = none.find(".btn-del:hover,"), del_off = none.find(".btn-del:disabled,.btn-danger:disabled{background:transparent;color:var(--fg)");
        CHECK(del_hover != std::string::npos && del_off != std::string::npos && del_off > del_hover, "a disabled danger button is not red, also under the pointer");
        CHECK(has(none, "Pages you visit show up here. Isolated and Tor tabs are never recorded.") && has(none, ">0 pages</span>"), "empty state text");
    }
    return 0;
}
