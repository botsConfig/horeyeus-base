// Tests for item 04: "Did you mean" on the load error page and the list of built-in pages (perow://pages/).
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_extra_pages.hpp"
#include "../src/did_you_mean.hpp"

#include <set>
#include <string>
#include <vector>

static int run_b1_04_tests() {
    namespace hy = horeyeus;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    hy::UserConfig cfg;
    const std::string nf = "Error resolving 'x': Name or service not known";
    const std::string missing = "not known: there is no such PEROW page";
    // The offer paragraph of a page, "" without one.
    const auto offer = [](const std::string& page) {
        const size_t a = page.find("<p id=\"err-guess\"");
        if (a == std::string::npos) return std::string();
        return page.substr(a, page.find("</p>", a) + 4 - a);
    };
    const auto page_for = [&](const std::string& url, const std::string& reason) { return hy::build_load_error_page_html(cfg, url, reason); };

    // ---- distance ----
    {
        CHECK(hy::edit_distance("github", "github", 2) == 0, "b1-04: distance 0");
        CHECK(hy::edit_distance("gogle", "google", 2) == 1 && hy::edit_distance("gooogle", "google", 2) == 1 &&
                  hy::edit_distance("goagle", "google", 2) == 1,
              "b1-04: missing, extra and wrong letter count one");
        CHECK(hy::edit_distance("googel", "google", 2) == 1, "b1-04: swapped neighbours count one");
        CHECK(hy::edit_distance("ggle", "google", 2) == 2, "b1-04: distance 2");
        CHECK(hy::edit_distance("gle", "google", 3) == 3, "b1-04: distance 3");
        CHECK(hy::edit_distance("gle", "google", 2) == 3 && hy::edit_distance("zzzzzz", "google", 1) == 2 &&
                  hy::edit_distance("", "abcdef", 2) == 3 && hy::edit_distance("", "", 2) == 0,
              "b1-04: above the limit is limit + 1");
    }

    // ---- websites ----
    {
        const struct { const char* url; const char* want; } yes[] = {
            {"https://github.con/a?token=1", "https://github.com/"},
            {"https://gogle.com/", "https://google.com/"},
            {"https://googel.com", "https://google.com/"},
            {"https://wikipedia.ogr/wiki/X", "https://wikipedia.org/"},
            {"https://wwwgithub.com/", "https://github.com/"},
            {"https://ww.google.com/", "https://google.com/"},
            {"https://wwww.google.com/", "https://google.com/"},
            {"https://GitHub.CON/", "https://github.com/"},
            {"http://www.youtub.com/", "https://youtube.com/"},
            {"https://google.co/", "https://google.com/"},
            {"https://shop.example.nte/x", "https://shop.example.net/"},
            {"https://ww.mysite.org/", "https://www.mysite.org/"},
            {"https://wwwmysite.org/", "https://www.mysite.org/"},
            {"https://www.mysite.con/", "https://www.mysite.com/"},
            {"https://example.co/", "https://example.com/"},  // only ever shown when example.co could not be found
        };
        for (const auto& c : yes)
            CHECK(hy::suggest_website(c.url) == c.want,
                  std::string("b1-04: ") + c.url + " offers " + c.want + ", got " + hy::suggest_website(c.url));
        for (const char* u : {"https://example.org/", "https://192.168.0.1/", "https://10.0.0.300/", "https://[::1]/", "http://localhost/",
                              "https://github.con:8080/", "https://user@github.con/", "http://printer.local/", "http://nas.lan/",
                              "https://github.com/", "https://www.github.com/x", "https://example.com/", "https://www.com/",
                              "https://ww.com/", "file:///home/x.con", "perow://github.con/", "javascript:alert(1)", "https://", "",
                              "https://<b>.con/", "https://a b.con/"})
            CHECK(hy::suggest_website(u).empty(), std::string("b1-04: no website offer for ") + u + ", got " + hy::suggest_website(u));

        const std::string page = page_for("https://github.con/a?token=1", nf);
        CHECK(offer(page) == "<p id=\"err-guess\" style=\"font-size:var(--t-lead)\">Did you mean <a href=\"https://github.com/\">github.com</a>?</p>",
              "b1-04: website offer, host only, no path or query: " + offer(page));
        CHECK(page.find("class=\"hint\"") < page.find("id=\"err-guess\"") && page.find("id=\"err-guess\"") < page.find("class=\"url\""),
              "b1-04: the offer sits between the hint and the address");
        CHECK(!has(page, "err-pages"), "b1-04: website errors get no pages button");
        const std::string search = hy::build_load_error_page_html(cfg, "https://github.con/", nf, "github.con", "E", "https://s.example/?q=github.con");
        CHECK(search.find("id=\"err-guess\"") < search.find("id=\"err-search\""), "b1-04: the offer comes before the search link");
        for (const char* r : {"Connection refused", "Operation timed out", "TLS error: certificate has expired", "Network is unreachable", "weird"})
            CHECK(!has(page_for("https://github.con/", r), "err-guess"), std::string("b1-04: no offer for ") + r);
        CHECK(!has(page_for("https://example.org/", nf), "err-guess") && !has(page_for("https://example.org/", nf), "Did you mean"),
              "b1-04: no offer, no empty paragraph");
        CHECK(has(page_for("https://example.org/", nf), "<p class=\"hint\">Check the address for typing mistakes.</p><p class=\"url\">https://example.org/</p>") &&
                  has(page_for("https://example.org/", nf), ">Start page</a></div>"),
              "b1-04: the page without an offer is as before");
    }

    // ---- PEROW pages ----
    {
        const auto names = [](const std::string& url) {
            std::string s;
            for (const auto* p : hy::suggest_internal(url)) s += std::string(p->host) + " ";
            return s;
        };
        CHECK(names("perow://histroy/") == "history ", "b1-04: histroy is history, got " + names("perow://histroy/"));
        CHECK(!names("perow://setings/?tab=privacy").empty() && hy::suggest_internal("perow://setings/?tab=privacy")[0]->host == std::string("settings"),
              "b1-04: setings is settings, query ignored");
        CHECK(names("PEROW://HISTORY/") == "history " && names("perow://Histroy") == "history ", "b1-04: upper case");
        CHECK(names("perow://").empty() && names("perow:///x").empty() && names("perow://zzzzzz/").empty() && names("perow://zz/").empty() &&
                  names("https://histroy/").empty(),
              "b1-04: empty host, nothing close, not a PEROW address");
        for (const char* u : {"perow://ho/", "perow://forun/", "perow://nots/", "perow://market/x"}) {
            const auto got = hy::suggest_internal(u);
            CHECK(got.size() <= 3, std::string("b1-04: at most three offers for ") + u);
        }

        // other names of a page: offered when this build has the page, never otherwise
        const struct { const char* name; const char* host; } other[] = {
            {"reading-list", "reading"},  {"readinglist", "reading"},  {"read-later", "reading"},
            {"preferences", "settings"},  {"options", "settings"},     {"addons", "extensions"},
            {"add-ons", "extensions"},    {"plugins", "extensions"},   {"bookmark", "bookmarks"},
            {"favorites", "bookmarks"},   {"closed-tabs", "recently-closed"},
        };
        for (const auto& c : other) {
            bool there = false;
            for (const auto& p : hy::internal_pages()) there = there || std::string(p.host) == c.host;
            const std::string url = std::string("perow://") + c.name + "/";
            const auto got = hy::suggest_internal(url);
            CHECK(there ? !got.empty() && std::string(got[0]->host) == c.host : got.empty(),
                  "b1-04: other name " + url + " gives " + c.host + ", got " + names(url));
        }
        CHECK(names("PEROW://Preferences?x=1") == "settings ", "b1-04: other name, upper case and query");
        CHECK(names("perow://wallet-list/").empty(), "b1-04: an unknown name still offers nothing");

        const std::string page = page_for("perow://histroy/", missing);
        CHECK(has(page, "There is no such page") && offer(page) == "<p id=\"err-guess\" style=\"font-size:var(--t-lead)\">Did you mean <a href=\"perow://history/\">History</a>?</p>",
              "b1-04: missing page offer: " + offer(page));
        CHECK(has(page, "<a class=\"btn btn-primary\" href=\"perow://home/\">Start page</a><a class=\"btn\" id=\"err-pages\" href=\"perow://pages/\">All PEROW pages</a></div>"),
              "b1-04: both buttons on the missing page");
        CHECK(!has(page, "Try again"), "b1-04: still no retry");
        const std::string none = page_for("perow://zzzzzz/", missing);
        CHECK(!has(none, "err-guess") && has(none, "id=\"err-pages\""), "b1-04: no offer, the button stays");
        const std::string evil = page_for("perow://<b>x/", missing);
        CHECK(!has(evil, "<b>") && has(evil, "perow://&lt;b&gt;x/"), "b1-04: the address is escaped");

        for (const char* u : {"perow://histroy/", "perow://setings/", "perow://cokies/", "perow://nots/", "perow://ho/"}) {
            const std::string o = offer(page_for(u, missing));
            const size_t n = hy::suggest_internal(u).size();
            size_t links = 0;
            for (size_t at = o.find("<a href="); at != std::string::npos; at = o.find("<a href=", at + 1)) ++links;
            CHECK(links == n, std::string("b1-04: every offered name is its own link for ") + u);
            if (n == 2) CHECK(has(o, "</a> or <a "), "b1-04: two names are joined with or: " + o);
            if (n == 3) CHECK(has(o, "</a>, <a ") && has(o, "</a> or <a "), "b1-04: three names: " + o);
        }
    }

    // ---- the list ----
    {
        std::set<std::string> hosts;
        for (const auto& p : hy::internal_pages()) {
            CHECK(hosts.insert(p.host).second, std::string("b1-04: unique host ") + p.host);
            CHECK(p.title && *p.title && p.text && *p.text, std::string("b1-04: title and sentence for ") + p.host);
        }
        for (const char* h : {"act", "qr", "source", "page-info", "tor-blocked", "logo", "favicon", "creator", "pages"})
            CHECK(hosts.count(h) == 0, std::string("b1-04: not listed: ") + h);
        for (const char* h : {"home", "bookmarks", "history", "downloads", "settings", "extensions", "notes", "account"})
            CHECK(hosts.count(h) == 1, std::string("b1-04: listed everywhere: ") + h);
#if defined(__linux__)
        CHECK(hosts.count("cookies") == 1 && hosts.count("site-settings") == 1 && hosts.count("clear-data") == 1, "b1-04: Linux pages listed");
        CHECK(hosts.count("tabs") == 1 && hosts.count("about") == 1, "b1-04: the open tabs and About pages are listed");
        CHECK(hosts.count("ai") == (hy::kAiCompanionAvailable ? 1u : 0u), "b1-04: ai only with the companion");
#endif

        CHECK(hy::is_pages_request("perow://pages/") && hy::is_pages_request("perow://pages") && hy::is_pages_request("perow://pages/?q=1") &&
                  hy::is_pages_request("PEROW://PAGES/") && !hy::is_pages_request("perow://pagesx/") && !hy::is_pages_request("https://pages/") &&
                  !hy::is_pages_request("perow://page/") && !hy::is_pages_request(""),
              "b1-04: which address is the list");
        const std::string list = page_for("perow://pages/", missing);
        CHECK(list == hy::pages_html(cfg), "b1-04: the error builder serves the list");
        CHECK(has(list, "<title>All PEROW pages // PEROW</title>") && has(list, "<h1>All PEROW pages</h1>") && has(list, "id=\"pg-q\"") &&
                  has(list, ">" + std::to_string(hy::internal_pages().size()) + " pages</span>") && has(list, "id=\"pg-none\" hidden"),
              "b1-04: heading, search field and count");
        CHECK(has(list, "<a class=\"row pg-row\" href=\"perow://history/\" data-page><div><span class=\"row-title\">History</span>"
                        "<span class=\"row-desc\">Pages you visited, day by day.</span></div><code class=\"muted\">perow://history/</code></a>"),
              "b1-04: one row per page");
        CHECK(!has(list, "autofocus") && !has(list, "perow://act/") && !has(list, "perow://tor-blocked/"), "b1-04: no focus on load, no left-out page");
    }
    return 0;
}
