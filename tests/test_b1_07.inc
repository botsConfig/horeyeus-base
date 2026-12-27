// Tests for "All open tabs" (src/tabs_page.hpp). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/tabs_page.hpp"

#include <string>
#include <vector>

static int run_b1_07_tests() {
    namespace tp = horeyeus::tabs_page;
    namespace pmsg = horeyeus::page_messages;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    const auto row = [](uint64_t id, const std::string& url, const std::string& title, tp::Kind kind = tp::Kind::Web) {
        tp::TabRow r;
        r.id = id;
        r.url = url;
        r.title = title;
        r.kind = kind;
        return r;
    };
    using Ids = std::vector<uint64_t>;

    // ---- duplicates ----
    {
        std::vector<tp::TabRow> rows{row(1, "https://a.example/p", "A"), row(2, "https://a.example/p#b", "A2"), row(3, "https://a.example/p#c", "A3"),
                                     row(4, "https://a.example/p?x=1", "Other")};
        CHECK(tp::duplicate_ids(rows) == (Ids{2, 3}), "b1 07: the first of a group is kept; #part is the same page, ?x=1 another");
        rows[1].current = true;
        CHECK(tp::duplicate_ids(rows) == (Ids{1, 3}), "b1 07: the current tab is kept before the first");
        rows[2].pinned = true;
        CHECK(tp::duplicate_ids(rows) == (Ids{1, 2}), "b1 07: the pinned tab is kept before the current one");
        rows[0].pinned = true;
        CHECK(tp::duplicate_ids(rows) == (Ids{2}), "b1 07: two pinned copies are both kept");
        const std::vector<tp::TabRow> secret{row(1, "https://a.example/", "A", tp::Kind::Tor), row(2, "https://a.example/", "A", tp::Kind::Isolated),
                                             row(3, "https://a.example/", "A")};
        CHECK(tp::duplicate_ids(secret).empty(), "b1 07: private tabs are left out of the duplicates");
    }

    // ---- message payloads ----
    {
        CHECK(tp::parse_ids("3,1,20") == (Ids{3, 1, 20}), "b1 07: ids keep their order");
        CHECK(tp::parse_ids("18446744073709551615") == (Ids{UINT64_MAX}), "b1 07: the largest 64-bit number is read");
        for (const char* bad : {"", "1,1", "1,a", "abc", "1,", ",1", "1,,2", "-1", " 1", "18446744073709551616", "99999999999999999999999"})
            CHECK(tp::parse_ids(bad).empty(), std::string("b1 07: rejected id list: ") + bad);
        std::string many = "1";
        for (int i = 2; i <= 500; ++i) many += "," + std::to_string(i);
        CHECK(tp::parse_ids(many).size() == 500, "b1 07: 500 ids are read");
        CHECK(tp::parse_ids(many + ",501").empty(), "b1 07: 501 ids are refused");
        CHECK(tp::parse_ids("1,2", 1).empty(), "b1 07: the given maximum holds");

        const tp::SavePayload ok = tp::parse_save_payload("{\"folder\":\" Tabs 25 Dec 2026 \",\"ids\":\"4,2\",\"extra\":\"x\"}");
        CHECK(ok.ok && ok.folder == "Tabs 25 Dec 2026" && ok.ids == (Ids{4, 2}), "b1 07: save payload read, unknown keys ignored");
        CHECK(!tp::parse_save_payload("{\"ids\":\"1\"}").ok && !tp::parse_save_payload("{\"folder\":\"  \",\"ids\":\"1\"}").ok,
              "b1 07: a save needs a folder name");
        CHECK(!tp::parse_save_payload("{\"folder\":\"a\\nb\",\"ids\":\"1\"}").ok && !tp::parse_save_payload("{\"folder\":\"a\\u0001\",\"ids\":\"1\"}").ok,
              "b1 07: a folder name with control characters is refused");
        CHECK(!tp::parse_save_payload("{\"folder\":\"a\",\"ids\":\"x\"}").ok && !tp::parse_save_payload("{\"folder\":\"a\"}").ok &&
                  !tp::parse_save_payload("not json").ok, "b1 07: a save needs ids and a JSON object");
        std::string wide;
        for (int i = 0; i < 80; ++i) wide += "\xC3\xA9";
        const tp::SavePayload cut = tp::parse_save_payload("{\"folder\":\"a" + wide + "\",\"ids\":\"1\"}");
        CHECK(cut.ok && cut.folder.size() == horeyeus::BookmarkManager::kMaxFolderBytes - 1, "b1 07: a long name is cut at a character boundary");

        CHECK(tp::saved_message(7, 2) == "Saved 7 bookmarks, 2 were already saved" && tp::saved_message(7, 0) == "Saved 7 bookmarks" &&
                  tp::saved_message(1, 0) == "Saved 1 bookmark" && tp::saved_message(0, 2) == "All 2 were already saved",
              "b1 07: the messages after saving");
    }

    // ---- kinds, private rows, copying ----
    {
        CHECK(tp::classify("https://a.example/", false, false, false) == tp::Kind::Web && tp::classify("perow://notes/", false, false, false) == tp::Kind::Page &&
                  tp::classify("https://a.example/", true, false, false) == tp::Kind::Isolated && tp::classify("https://a.example/", true, true, false) == tp::Kind::Tor &&
                  tp::classify("goudp://x", false, false, false) == tp::Kind::Driftline && tp::classify("perow://notes/", true, false, false) == tp::Kind::Isolated,
              "b1 07: what kind of tab it is");
        CHECK(tp::can_copy(row(1, "https://a.example/", "A")) && tp::can_copy(row(2, "file:///home/x/a.pdf", "F")) &&
                  !tp::can_copy(row(3, "perow://notes/", "Notes", tp::Kind::Page)) && !tp::can_copy(row(4, "https://a.example/", "A", tp::Kind::Isolated)) &&
                  !tp::can_copy(row(5, "https://a.example/", "A", tp::Kind::Tor)) && !tp::can_copy(row(6, "goudp://x", "A", tp::Kind::Driftline)) &&
                  !tp::can_copy(row(7, "about:blank", "")),
              "b1 07: only addresses that mean something elsewhere can be copied");
        CHECK(tp::page_name("perow://notes/") == "Notes" && tp::page_name("perow://settings/?tab=privacy") == "Settings" &&
                  tp::page_name("perow://nothing/") == "PEROW page",
              "b1 07: PEROW pages are listed by name");

        std::vector<tp::TabRow> rows;
        for (const tp::Kind k : {tp::Kind::Isolated, tp::Kind::Tor, tp::Kind::Driftline}) {
            const tp::TabRow r = row(rows.size() + 1, "https://secret.example/hidden", "Secret title", k);
            const tp::TabRow p = tp::private_row(r);
            CHECK(p.title.empty() && p.url.empty() && p.id == r.id, "b1 07: a private row has no title and no address");
            rows.push_back(r);
        }
        const std::string page = tp::tabs_page_html(rows);
        CHECK(!has(page, "Secret title") && !has(page, "secret.example"), "b1 07: the page holds no private title or address");
        CHECK(has(page, "Isolated tab") && has(page, "Tor tab") && has(page, "Driftline tab") && !has(page, "id=\"tb-dup\""),
              "b1 07: private tabs are listed by kind, without a duplicates button");
    }

    // ---- the page ----
    {
        std::vector<tp::TabRow> rows{row(11, "perow://notes/", "Notes", tp::Kind::Page), row(12, "https://example.com/a", "<script>alert(1)</script>"),
                                     row(13, "https://example.com/a#b", "")};
        rows[0].pinned = true;
        rows[1].current = rows[1].playing = rows[1].muted = true;
        rows[2].unloaded = true;
        const std::string page = tp::tabs_page_html(rows);
        CHECK(!has(page, "<script>alert(1)") && has(page, "&lt;script&gt;alert(1)&lt;/script&gt;"), "b1 07: titles are escaped");
        CHECK(has(page, "Open tabs (<span id=\"tb-n\">3</span>)") && has(page, "Close duplicates (1)") && has(page, "data-id=\"12\"") &&
                  has(page, ">Current</span>") && has(page, ">Pinned</span>") && has(page, ">Playing sound</span>") && has(page, ">Muted</span>") &&
                  has(page, ">Unloaded</span>") && has(page, "aria-label=\"Close tab: https://example.com/a#b\""),
              "b1 07: count, duplicates button, rows and marks");
        CHECK(has(page, "data-id=\"11\" data-kind=\"page\"") && has(page, "data-id=\"12\" data-kind=\"web\"") && has(page, "href=\"perow://recently-closed/\""),
              "b1 07: row kinds and the link to Recently closed");

        const std::string empty = tp::tabs_page_html({});
        CHECK(has(empty, "No other tabs are open") && has(empty, "id=\"tb-search\" hidden") && !has(empty, "id=\"tb-empty\" hidden") &&
                  !has(empty, "data-id=") && !has(empty, "id=\"tb-dup\""),
              "b1 07: the empty state");

        const std::string route = horeyeus::page_actions::route_script("tok");
        CHECK(has(route, "'tabs-'"), "b1 07: the three messages keep the real bridge");
        for (const char* name : {"tabs-select:", "tabs-close:", "tabs-bookmark:"}) {
            CHECK(pmsg::find(name) && (pmsg::find(name)->ports & pmsg::kLinux), std::string("b1 07: whitelisted: ") + name);
            CHECK(has(page, std::string("post('") + name), std::string("b1 07: the page posts ") + name);
        }
    }
    return 0;
}
