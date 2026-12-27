// Tests for "All open tabs, sorted by site" (src/tabs_by_site.hpp). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/tabs_page.hpp"

#include <string>
#include <vector>

static int run_b3_10_tests() {
    namespace tp = horeyeus::tabs_page;
    namespace ts = horeyeus::tabs_by_site;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    const auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + needle.size())) ++n;
        return n;
    };
    const auto row = [](uint64_t id, const std::string& url, tp::Kind kind = tp::Kind::Web, bool pinned = false) {
        tp::TabRow r;
        r.id = id;
        r.url = url;
        r.title = "Tab " + std::to_string(id);
        r.kind = kind;
        r.pinned = pinned;
        return r;
    };
    const auto key = [&](const std::string& url) { return ts::site_key(row(1, url)); };
    const auto titles = [](const std::vector<ts::Group>& groups) {
        std::string out;
        for (const ts::Group& g : groups) out += g.title + " " + std::to_string(g.rows.size()) + "; ";
        return out;
    };

    // ---- the group of a row ----
    {
        CHECK(key("https://example.org/") == "example.org" && key("https://docs.example.org/a") == "example.org" &&
                  key("http://a.b.example.org:8080/x?y#z") == "example.org",
              "b3 10: subdomains and ports belong to their site");
        CHECK(key("HTTPS://WWW.Example.ORG/") == "example.org" && key("https://www.docs.example.org./") == "example.org",
              "b3 10: case, www and a closing dot do not matter");
        CHECK(key("https://shop.bbc.co.uk/") == "bbc.co.uk" && key("https://bbc.co.uk/") == "bbc.co.uk", "b3 10: a country's second level is kept");
        CHECK(key("https://user:secret@login.example.org/") == "example.org", "b3 10: no user name or password in a site name");
        CHECK(key("http://127.0.0.1:8765/a") == "127.0.0.1" && key("http://localhost:8765/d") == "localhost" && key("http://[::1]:80/") == "[::1]",
              "b3 10: IP addresses and localhost stay as they are");
        CHECK(ts::site_key(row(1, "perow://notes/", tp::Kind::Page)) == ts::kPagesKey && key("about:blank") == ts::kPagesKey &&
                  key("") == ts::kPagesKey && key("file:///x/a.pdf") == ts::kFilesKey && key("data:text/plain,a") == ts::kOtherKey,
              "b3 10: the browser's pages, files and the rest have their own heads");
        for (const tp::Kind k : {tp::Kind::Isolated, tp::Kind::Tor, tp::Kind::Driftline})
            CHECK(ts::site_key(row(1, "https://secret.example/", k)) == "private", "b3 10: a private tab has no site");
        CHECK(key("http://private/") != "private", "b3 10: a host called private is not the group of the private tabs");
    }

    // ---- groups ----
    {
        std::vector<tp::TabRow> rows{row(1, "file:///x/a.pdf"),
                                     row(2, "https://zeta.example/"),
                                     row(3, "https://big.example/", tp::Kind::Web, true),
                                     row(4, "perow://notes/", tp::Kind::Page),
                                     row(5, "https://alpha.example/"),
                                     row(6, "https://a.big.example/"),
                                     row(7, "https://secret.example/", tp::Kind::Tor),
                                     row(8, "https://www.big.example/")};
        const std::vector<ts::Group> g = ts::group(rows);
        CHECK(titles(g) == "big.example 3; alpha.example 1; zeta.example 1; PEROW pages 1; Files 1; Private tabs 1; ",
              "b3 10: largest site first, then the alphabet, then pages, files and private tabs: " + titles(g));
        CHECK(g[0].rows == (std::vector<size_t>{2, 5, 7}) && g[0].closable == 2 && g[1].closable == 1,
              "b3 10: the order of the window inside a group; a pinned tab is not closable");
        const std::vector<tp::TabRow> turned(rows.rbegin(), rows.rend());
        CHECK(titles(ts::group(turned)) == titles(g), "b3 10: the groups do not depend on the order of the list");
        CHECK(ts::group({}).empty(), "b3 10: no tab, no group");
        const std::vector<ts::Group> one = ts::group({row(1, "https://example.org/")});
        CHECK(one.size() == 1 && one[0].title == "example.org" && one[0].closable == 1, "b3 10: one tab, one group");
        const std::vector<ts::Group> secret = ts::group({row(1, "https://a.example/", tp::Kind::Tor), row(2, "https://b.example/", tp::Kind::Isolated),
                                                         row(3, "goudp://c", tp::Kind::Driftline)});
        CHECK(titles(secret) == "Private tabs 3; ", "b3 10: only private tabs make one group");
    }

    // ---- the heads ----
    {
        const auto head = [&](std::vector<tp::TabRow> rows) { return ts::group_head_html(ts::group(rows).front()); };
        const std::string all = head({row(1, "https://example.org/"), row(2, "https://docs.example.org/")});
        CHECK(has(all, "<h3>example.org</h3><span class=\"muted\">2 tabs</span>") && has(all, "aria-label=\"Select all tabs of example.org\"") &&
                  has(all, "aria-label=\"Close all tabs of example.org\">Close all</button>") && !has(all, "hidden") && has(all, "data-web=\"1\""),
              "b3 10: the head of a site");
        const std::string some = head({row(1, "https://example.org/", tp::Kind::Web, true), row(2, "https://example.org/2"), row(3, "https://example.org/3")});
        CHECK(has(some, "aria-label=\"Close 2 tabs of example.org\">Close 2</button>"), "b3 10: with pinned tabs the button says how many it closes");
        const std::string last = head({row(1, "https://example.org/", tp::Kind::Web, true), row(2, "https://example.org/2")});
        CHECK(has(last, "aria-label=\"Close 1 tab of example.org\">Close 1</button>"), "b3 10: one tab is counted as one");
        const std::string pinned = head({row(1, "https://example.org/", tp::Kind::Web, true), row(2, "https://example.org/2", tp::Kind::Web, true)});
        CHECK(has(pinned, "aria-label=\"All tabs of example.org are pinned\" disabled></label>") && has(pinned, " hidden>Close all</button>"),
              "b3 10: a group of pinned tabs has no button and its tick box is off");
        const std::string single = head({row(1, "https://example.org/")});
        CHECK(has(single, "<span class=\"muted\">1 tab</span>") && has(single, "\" hidden></label>") && has(single, "\" hidden>Close all</button>"),
              "b3 10: one tab: name and number only");
        const std::string pages = head({row(1, "perow://notes/", tp::Kind::Page), row(2, "perow://about/", tp::Kind::Page)});
        CHECK(has(pages, "<h3>PEROW pages</h3>") && has(pages, "aria-label=\"Select all PEROW pages\"") &&
                  has(pages, "aria-label=\"Close all PEROW pages\"") && !has(pages, "data-web"),
              "b3 10: the sentences of the browser's pages");
    }

    // ---- the page ----
    {
        std::vector<tp::TabRow> rows{row(41, "perow://notes/", tp::Kind::Page), row(42, "https://docs.example.org/a"),
                                     row(43, "https://user:hunter2@example.org/b"), row(44, "https://private-bank.example/x", tp::Kind::Tor),
                                     row(45, "https://<img>x/")};
        rows[1].title = "<b>bold</b>";
        rows[3].title = "Secret account";
        const std::string page = tp::tabs_page_html(rows);
        CHECK(!has(page, "private-bank") && !has(page, "Secret account") && has(page, "data-kind=\"private\" data-site=\"private\""),
              "b3 10: no site of a private tab anywhere in the page");
        CHECK(!has(page, "<img>") && !has(page, "<b>bold") && has(page, "<h3>&lt;img&gt;x</h3>"), "b3 10: titles and site names are escaped");
        const size_t heads = page.find("<div id=\"tb-heads\""), end = page.find("id=\"tb-empty\"");
        CHECK(heads < end && end != std::string::npos && !has(page.substr(heads, end - heads), "hunter2"),
              "b3 10: no user name or password in a head");
        CHECK(count(page, "<div class=\"row pick-row\"") == rows.size(), "b3 10: every row once");
        size_t at = 0;
        bool in_order = true;
        for (size_t i = 0; i < rows.size(); ++i) {
            const size_t next = page.find("data-id=\"" + std::to_string(rows[i].id) + "\"", at);
            in_order = in_order && next != std::string::npos && has(page.substr(next, 120), "data-n=\"" + std::to_string(i) + "\"");
            at = next == std::string::npos ? at : next;
        }
        CHECK(in_order, "b3 10: the page holds the rows in the order of the window, each with its number");
        CHECK(count(page, "<div class=\"tb-gh\"") == 4 && has(page, "<div id=\"tb-heads\" hidden><div class=\"tb-gh\" data-key=\"example.org\""),
              "b3 10: the heads wait outside the list, the largest first");
        CHECK(has(page, "data-by=\"window\" aria-pressed=\"true\">Window order</button>") &&
                  has(page, "data-by=\"site\" aria-pressed=\"false\">By site</button>") && has(page, ">The tabs of this window</div>") &&
                  !has(page, "in their order"),
              "b3 10: the choice and the subtitle");
        CHECK(has(page, "get('by')") && has(page, "window.__pageQuery") && has(page, "hy_tabs_by") && has(page, "perow://tabs/?by=site") &&
                  has(page, "tbBySite();sync();"),
              "b3 10: the address and the tab keep the choice");
        CHECK(has(tp::tabs_page_html({}), "id=\"tb-heads\" hidden></div>"), "b3 10: no tabs, no heads");
    }
    return 0;
}
