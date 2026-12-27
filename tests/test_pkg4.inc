// Tests for ideas package 4. Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/bookmarks.hpp"
#include "../src/platform.hpp"
#include "../src/privacy_manager.hpp"
#include "../src/sessions_store.hpp"
#include "../src/tools_pages.hpp"
#include "../src/ui_data.hpp"

static int run_pkg4_tests() {
    namespace pfs = std::filesystem;

    // B23 ranged history clearing.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_history");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        {
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            pm.record_history_at("https://old.test/", 1000);
            pm.record_history_at("https://mid.test/", 2000);
            pm.record_history_at("https://new.test/", 3000);
            pm.record_history_at("https://mid.test/", 3500);
            pm.record_history_at("https://newest.test/", 4000);
            CHECK(pm.history().size() == 5 && pm.history_time(2) == 3000, "B23: timestamps recorded");
            pm.persist_history();
            CHECK(pm.remove_history_entry("https://mid.test/"), "B23: remove_history_entry reports removal");
            CHECK(pm.history().size() == 3, "B23: remove_history_entry removes every entry of that URL");
            CHECK(!pm.remove_history_entry("https://mid.test/"), "B23: removing an absent URL returns false");
            CHECK(pm.history_time(1) == 3000 && pm.history_time(2) == 4000, "B23: times stay aligned after remove");
        }
        {
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            CHECK(pm.history().size() == 3, "B23: removal persisted across reload");
            CHECK(pm.history_time(0) == 1000 && pm.history_time(2) == 4000, "B23: times persisted across reload");
            CHECK(pm.clear_history_since(3000) == 2, "B23: clear_history_since removes entries at or after the cut-off");
            CHECK(pm.history().size() == 1 && pm.history()[0] == "https://old.test/", "B23: entries before the cut-off kept");
            CHECK(pm.clear_history_since(9999) == 0, "B23: nothing removed after a future cut-off");
        }
        {
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            CHECK(pm.history().size() == 1, "B23: ranged clear persisted");
            CHECK(pm.clear_history_since(0) == 1 && pm.history().empty(), "B23: since <= 0 clears everything");
        }
        // Old history file without timestamps: entries load with 0 and survive ranged clears.
        {
            pfs::create_directories(dir, ec);
            pfs::remove(dir / "history_times.txt", ec);
            std::ofstream(dir / "history.txt") << "https://legacy-a.test/\nhttps://legacy-b.test/\n";
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            CHECK(pm.history().size() == 2 && pm.history_time(0) == 0, "B23: old file loads with time 0");
            CHECK(pm.clear_history_since(1) == 0 && pm.history().size() == 2, "B23: untimed entries survive a ranged clear");
            CHECK(pm.clear_history_since(0) == 2, "B23: all-time clear removes untimed entries");
        }
        pfs::remove_all(dir, ec);
    }

    // A33 cookie grouping and JSON.
    {
        using horeyeus::CookieRow;
        std::vector<CookieRow> rows;
        auto add = [&](const char* d, const char* n, const char* p = "/") {
            CookieRow r; r.domain = d; r.name = n; r.path = p; rows.push_back(r);
        };
        add(".example.com", "zeta");
        add("www.example.com", "alpha");
        add("shop.example.com", "mid");
        add("a.shop.example.com", "deep");
        add("Other.org", "o1");
        add("cdn.lonely.net", "c1");
        add("www.lonely.net", "w1");   // www-stripped key "lonely.net" counts as the present parent of cdn.lonely.net
        add("a.solo.io", "s1");        // no parent present: keeps its own name
        add("bar.org", "b1");
        add(".bar.org", "a1");
        const auto groups = horeyeus::group_cookies_by_site(rows);
        CHECK(groups.size() == 5, "A33: five sites");
        CHECK(groups[0].first == "a.solo.io" && groups[1].first == "bar.org" &&
              groups[2].first == "example.com" && groups[3].first == "lonely.net" && groups[4].first == "other.org",
              "A33: sites sorted alphabetically, www/dot stripped, lower-cased");
        CHECK(groups[2].second.size() == 4 && groups[3].second.size() == 2, "A33: subdomains merge into present parent");
        CHECK(groups[2].second[0].name == "alpha" && groups[2].second[1].name == "deep" &&
              groups[2].second[2].name == "mid" && groups[2].second[3].name == "zeta", "A33: cookies sorted by name");
        CHECK(groups[1].second[0].name == "a1", "A33: .bar.org and bar.org share a site");

        std::vector<CookieRow> esc(1);
        esc[0].domain = ".x.test"; esc[0].name = "q\"u\\o\nte"; esc[0].path = "/<script>";
        esc[0].expires = 1700000000; esc[0].secure = true;
        const std::string js = horeyeus::cookies_to_json(esc);
        CHECK(js.find("\"name\":\"q\\\"u\\\\o\\nte\"") != std::string::npos, "A33: quotes, backslashes, newlines escaped");
        CHECK(js.find("<") == std::string::npos && js.find("\\u003c") != std::string::npos, "A33: < escaped for script embedding");
        CHECK(js.find("\"expires\":1700000000") != std::string::npos && js.find("\"secure\":true") != std::string::npos &&
              js.find("\"httpOnly\":false") != std::string::npos, "A33: scalar fields");
        CHECK(horeyeus::cookies_to_json({}) == "[]", "A33: empty list");
        CookieRow bad; bad.domain = "b.test"; bad.name = "x\xff\x01"; 
        CHECK(horeyeus::cookies_to_json({bad}).find("\\ufffd\\u0001") != std::string::npos, "A33: invalid UTF-8 and control chars escaped");
    }

    // A48 top blocked trackers.
    {
        horeyeus::PrivacyManager pm;
        CHECK(pm.top_blocked(5).empty(), "A48: empty at start");
        for (int i = 0; i < 3; ++i) pm.note_blocked("ads.zeta.com");
        for (int i = 0; i < 5; ++i) pm.note_blocked(".Tracker.Example.net");
        for (int i = 0; i < 3; ++i) pm.note_blocked("alpha.io");
        pm.note_blocked("single.org");
        pm.note_blocked("");
        const auto top = pm.top_blocked(3);
        CHECK(top.size() == 3, "A48: limited to n");
        CHECK(top[0].first == "tracker.example.net" && top[0].second == 5, "A48: highest first, normalised host");
        CHECK(top[1].first == "ads.zeta.com" && top[1].second == 3 && top[2].first == "alpha.io", "A48: ties alphabetical");
        CHECK(pm.top_blocked(10).size() == 4 && pm.top_blocked(0).empty(), "A48: all domains, n=0 empty");
    }

    // A24 bookmark folders.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_bookmarks");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        pfs::create_directories(dir, ec);
        // An old three-column file loads with folder "".
        std::ofstream(dir / "bookmarks.tsv") << "https://a.test/\tA\t2024-01-01 10:00\nhttps://b.test/\tB\t2024-01-02 10:00\n";
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(bm.page_bookmarks().size() == 2 && bm.page_bookmarks()[0].folder.empty(), "A24: old file loads with empty folder");
            CHECK(bm.folders().empty(), "A24: no folders yet");
            CHECK(bm.move_to_folder("https://a.test/", "  Work "), "A24: move to folder (trimmed)");
            CHECK(bm.move_to_folder("https://b.test/", "Archive"), "A24: move second");
            CHECK(!bm.move_to_folder("https://nope.test/", "Work"), "A24: unknown url rejected");
            CHECK(!bm.move_to_folder("https://a.test/", "bad\tname"), "A24: control character rejected");
            CHECK(!bm.move_to_folder("https://a.test/", std::string(81, 'x')), "A24: 81 bytes rejected");
            CHECK(bm.move_to_folder("https://a.test/", std::string(80, 'y')) && bm.page_bookmarks()[0].folder.size() == 80, "A24: 80 bytes accepted");
            CHECK(bm.move_to_folder("https://a.test/", "Work"), "A24: back to Work");
            bm.add_or_update_page("https://c.test/", "C");
            bm.move_to_folder("https://c.test/", "Work");
            const auto f = bm.folders();
            CHECK(f.size() == 2 && f[0] == "Archive" && f[1] == "Work", "A24: folders sorted and unique");
        }
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(bm.folders().size() == 2, "A24: folders persisted");
            CHECK(bm.move_to_folder("https://b.test/", ""), "A24: move to top level");
            CHECK(bm.folders().size() == 1 && bm.page_bookmarks()[1].folder.empty() == false, "A24: top-level move clears folder");
        }
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            bool b_top = false;
            for (const auto& p : bm.page_bookmarks()) if (p.url == "https://b.test/") b_top = p.folder.empty();
            CHECK(b_top, "A24: top-level move persisted");
        }
        pfs::remove_all(dir, ec);
    }

    // B24 edit a bookmark.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_bm_update");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            bm.add_or_update_page("https://one.test/", "One");
            bm.add_or_update_page("https://two.test/", "Two");
            bm.add_or_update_page("https://three.test/", "Three");  // order now: three, two, one
            bm.move_to_folder("https://two.test/", "F");
            const std::string added = bm.page_bookmarks()[1].added_at;
            CHECK(bm.update("https://two.test/", "Second", "https://two.test/"), "B24: rename");
            CHECK(bm.page_bookmarks()[1].title == "Second" && bm.page_bookmarks()[1].url == "https://two.test/", "B24: title changed in place");
            CHECK(bm.update("https://two.test/", "", "  https://2.test/x  "), "B24: url change, empty title keeps title");
            const auto& p = bm.page_bookmarks()[1];
            CHECK(p.url == "https://2.test/x" && p.title == "Second" && p.folder == "F" && p.added_at == added,
                  "B24: position, folder and date kept; url trimmed");
            CHECK(bm.is_bookmarked("https://2.test/x") && !bm.is_bookmarked("https://two.test/"), "B24: lookup follows url");
            CHECK(!bm.update("https://2.test/x", "X", "https://one.test/"), "B24: duplicate url rejected");
            CHECK(!bm.update("https://2.test/x", "X", "   "), "B24: empty url rejected");
            CHECK(!bm.update("https://unknown.test/", "X", "https://new.test/"), "B24: unknown old url rejected");
            CHECK(!bm.update("https://2.test/x", "X", "https://a.test/\nb"), "B24: control character in url rejected");
            CHECK(bm.page_bookmarks()[1].title == "Second", "B24: rejected edits change nothing");
        }
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(bm.page_bookmarks().size() == 3 && bm.page_bookmarks()[1].url == "https://2.test/x" &&
                  bm.page_bookmarks()[1].title == "Second" && bm.page_bookmarks()[1].folder == "F", "B24: persisted");
        }
        pfs::remove_all(dir, ec);
    }

    // A36 Netscape bookmark HTML import.
    {
        const std::string html =
            "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
            "<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks</H1>\n<DL><p>\n"
            "    <DT><A HREF=\"https://top.test/\" ADD_DATE=\"1700000000\">Top &amp; Level</A>\n"
            "    <DT><H3 ADD_DATE=\"1\">News</H3>\n    <DL><p>\n"
            "        <DT><a href='http://news.test/?a=1&amp;b=2' add_date=\"1700000001\">Daily &lt;News&gt; &#39;x&#39; &#x41;</a>\n"
            "        <DT><H3>Deep</H3>\n        <DL><p>\n"
            "            <DT><A HREF=\"file:///home/u/doc.html\">Local &quot;doc&quot;</A>\n"
            "        </DL><p>\n"
            "        <DT><A HREF=\"https://after-deep.test/\"><b>Bold</b> title</A>\n"
            "    </DL><p>\n"
            "    <DT><A HREF=\"javascript:alert(1)\">XSS</A>\n"
            "    <DT><A HREF=\"data:text/html,hi\">Data</A>\n"
            "    <DT><A HREF=\"JAVA&#115;cript:alert(1)\">Entity XSS</A>\n"
            "    <DT><A HREF=\"https://broken.test/ ADD_DATE=\"5>Broken\n"
            "    <DT><A HREF=\"https://ok-after-broken.test/\">OK after broken</A>\n"
            "    <DT><A HREF=\"https://notitle.test/\"></A>\n"
            "    <DT><A>No href</A>\n"
            "</DL><p>\n";
        const auto marks = horeyeus::parse_netscape_bookmarks(html);
        CHECK(marks.size() == 6, "A36: six importable links");
        CHECK(marks[0].url == "https://top.test/" && marks[0].title == "Top & Level" && marks[0].folder.empty(), "A36: top-level link and &amp;");
        CHECK(!marks[0].added_at.empty() && marks[0].added_at.size() == 16, "A36: ADD_DATE converted");
        CHECK(marks[1].url == "http://news.test/?a=1&b=2" && marks[1].folder == "News", "A36: lower-case tags, single quotes, URL entity, folder");
        CHECK(marks[1].title == "Daily <News> 'x' A", "A36: entities decoded in title");
        CHECK(marks[2].url == "file:///home/u/doc.html" && marks[2].folder == "Deep" && marks[2].title == "Local \"doc\"", "A36: innermost folder, file: allowed");
        CHECK(marks[3].url == "https://after-deep.test/" && marks[3].folder == "News" && marks[3].title == "Bold title", "A36: folder restored after nested DL, inner tags dropped");
        CHECK(marks[4].url == "https://ok-after-broken.test/" && marks[4].folder.empty(), "A36: broken tag skipped, parsing resumes");
        CHECK(marks[5].url == "https://notitle.test/" && marks[5].title == "https://notitle.test/", "A36: empty title falls back to url");
        for (const auto& m : marks) CHECK(m.url.find("javascript") == std::string::npos && m.url.rfind("data:", 0) != 0, "A36: no javascript: or data: bookmarks");
        CHECK(horeyeus::parse_netscape_bookmarks("").empty() && horeyeus::parse_netscape_bookmarks("<A HREF=\"https://x.test/").empty(), "A36: empty and truncated input");
        CHECK(horeyeus::parse_netscape_bookmarks("<<<>>><A HREF=\"https://x.test/\">x<").size() == 1, "A36: junk before and after survives");
    }

    // A49 forget this site.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_forget");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        {
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            pm.record_history_at("https://example.com/", 100);
            pm.record_history_at("https://www.Example.com/page?x=1", 200);
            pm.record_history_at("https://sub.example.com:8443/a", 300);
            pm.record_history_at("https://notexample.com/", 400);
            pm.record_history_at("https://example.com.evil.test/", 500);
            pm.record_history_at("https://other.org/example.com", 600);
            pm.record_history_at("file:///home/u/example.com", 700);
            pm.persist_history();  // on disk first: forgetting a site changes the file but never adds unsaved pages
            CHECK(pm.remove_history_for_host("WWW.example.com") == 3, "A49: host, www and subdomain removed");
            CHECK(pm.history().size() == 4, "A49: look-alikes and other schemes untouched");
            CHECK(pm.history()[0] == "https://notexample.com/" && pm.history_time(0) == 400, "A49: order and times kept");
            CHECK(pm.remove_history_for_host("example.com") == 0 && pm.remove_history_for_host("") == 0, "A49: nothing more to remove");
            CHECK(pm.remove_history_for_host("https://other.org/whatever") == 1, "A49: a full URL is accepted as host");
        }
        {
            horeyeus::PrivacyManager pm;
            pm.init_directories(dir.string());
            CHECK(pm.history().size() == 3, "A49: persisted");
        }
        pfs::remove_all(dir, ec);
    }

    // A57 export history.
    {
        horeyeus::PrivacyManager pm;
        pm.record_history_at("https://a.test/?q=1,2", 1700000000);
        pm.record_history_at("https://b.test/say \"hi\"", 0);
        pm.record_history_at("https://x.test/\"><script>alert(1)</script>&'", 1700000100);
        pm.record_history_at("javascript:alert(1)", 0);
        const std::string csv = pm.export_history_csv();
        CHECK(csv.rfind("url,visited_at\r\n", 0) == 0, "A57: CSV header");
        const size_t p_js = csv.find("javascript:alert(1),\r\n");
        const size_t p_x = csv.find("\"https://x.test/\"\"><script>alert(1)</script>&'\",2023-11-14T22:15:00Z\r\n");
        const size_t p_b = csv.find("\"https://b.test/say \"\"hi\"\"\",\r\n");
        const size_t p_a = csv.find("\"https://a.test/?q=1,2\",2023-11-14T22:13:20Z\r\n");
        CHECK(p_js != std::string::npos && p_x != std::string::npos && p_b != std::string::npos && p_a != std::string::npos,
              "A57: CSV quoting and ISO timestamps");
        CHECK(p_js < p_x && p_x < p_b && p_b < p_a, "A57: CSV newest first");
        const std::string html = pm.export_history_html();
        CHECK(html.find("<script>") == std::string::npos && html.find("alert(1)") != std::string::npos, "A57: hostile URL escaped in HTML");
        CHECK(html.find("&lt;script&gt;") != std::string::npos && html.find("&quot;&gt;") != std::string::npos && html.find("&#39;") != std::string::npos,
              "A57: entities used");
        CHECK(html.find("href=\"https://a.test/?q=1,2\"") != std::string::npos, "A57: http(s) URLs are links");
        CHECK(html.find("href=\"javascript") == std::string::npos && html.find("<li>javascript:alert(1)</li>") != std::string::npos,
              "A57: javascript: URL is plain text, not a link");
        CHECK(horeyeus::PrivacyManager().export_history_csv() == "url,visited_at\r\n", "A57: empty history CSV");
    }

    // B75 equivalent bookmark lookup.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_equiv");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        bm.add_or_update_page("https://www.example.com/docs/", "Docs");
        bm.add_or_update_page("https://example.com/search?q=a", "Search");
        bm.add_or_update_page("javascript:void(0)", "JS");
        bm.add_or_update_page("file:///tmp/a/", "File");
        const auto* d = bm.find_equivalent("http://example.com/docs#intro");
        CHECK(d && d->title == "Docs", "B75: http/https, www, trailing slash and fragment ignored");
        CHECK(bm.find_equivalent("https://EXAMPLE.com/docs") != nullptr, "B75: host case ignored");
        CHECK(bm.find_equivalent("https://www.example.com/docs/")->title == "Docs", "B75: exact match found");
        CHECK(bm.find_equivalent("https://example.com/search?q=a#top") != nullptr, "B75: fragment after query ignored");
        CHECK(bm.find_equivalent("https://example.com/search?q=b") == nullptr, "B75: different query is not equivalent");
        CHECK(bm.find_equivalent("https://example.com/search") == nullptr, "B75: missing query is not equivalent");
        CHECK(bm.find_equivalent("https://example.com/docs/x") == nullptr && bm.find_equivalent("https://other.com/docs") == nullptr, "B75: other path/host not equivalent");
        CHECK(bm.find_equivalent("file:///tmp/a") == nullptr && bm.find_equivalent("file:///tmp/a/") != nullptr, "B75: file URLs exact only");
        CHECK(!bm.is_bookmarked("http://example.com/docs"), "B75: is_bookmarked stays exact");
        CHECK(bm.find_equivalent("") == nullptr, "B75: empty url");
        pfs::remove_all(dir, ec);
    }

    // A58 duplicate bookmarks finder.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_dups");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        pfs::create_directories(dir, ec);
        // Written as a file so the saved order is exact (the manager inserts new bookmarks at the front).
        std::ofstream(dir / "bookmarks.tsv")
            << "https://a.test/\tA1\td\n"
            << "https://solo.test/\tSolo\td\n"
            << "http://www.b.test/x/\tB1\td\n"
            << "http://a.test\tA2\td\n"
            << "https://b.test/x#frag\tB2\td\n"
            << "https://a.test/?q=1\tQ1\td\n"
            << "https://a.test/#top\tA3\td\n"
            << "https://b.test/x?q=2\tB3\td\n";
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        const auto groups = horeyeus::find_duplicate_bookmarks(bm);
        CHECK(groups.size() == 2, "A58: two duplicate groups");
        CHECK(groups[0] == std::vector<std::string>({"https://a.test/", "http://a.test", "https://a.test/#top"}), "A58: first group in saved order");
        CHECK(groups[1] == std::vector<std::string>({"http://www.b.test/x/", "https://b.test/x#frag"}), "A58: second group, different query excluded");
        pfs::remove_all(dir, ec);
        horeyeus::BookmarkManager empty;
        empty.init((test_tmp_path("horeyeus_test_pkg4_dups_empty")).string());
        CHECK(horeyeus::find_duplicate_bookmarks(empty).empty(), "A58: no bookmarks, no groups");
        pfs::remove_all(test_tmp_path("horeyeus_test_pkg4_dups_empty"), ec);
    }

    // A97 bookmark keywords.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_keywords");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        pfs::create_directories(dir, ec);
        // Old format: three columns, then four (folder only).
        std::ofstream(dir / "bookmarks.tsv")
            << "https://en.wikipedia.org/wiki/Special:Search?search=%s\tWiki\t2024-01-01 10:00\n"
            << "https://home.test/\tHome\t2024-01-01 10:00\tWork\n";
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(bm.page_bookmarks().size() == 2 && bm.page_bookmarks()[0].keyword.empty() && bm.page_bookmarks()[1].keyword.empty() &&
                  bm.page_bookmarks()[1].folder == "Work", "A97: old 3 and 4 column files load with no keyword");
            CHECK(bm.set_keyword("https://en.wikipedia.org/wiki/Special:Search?search=%s", "Wiki"), "A97: set (lower-cased)");
            CHECK(bm.page_bookmarks()[0].keyword == "wiki", "A97: stored lower-case");
            CHECK(!bm.set_keyword("https://home.test/", "wiki"), "A97: keyword must be unique");
            CHECK(bm.set_keyword("https://en.wikipedia.org/wiki/Special:Search?search=%s", "wiki"), "A97: same keyword on same bookmark ok");
            CHECK(!bm.set_keyword("https://home.test/", "bad kw") && !bm.set_keyword("https://home.test/", "a_b") &&
                  !bm.set_keyword("https://home.test/", std::string(21, 'a')) && !bm.set_keyword("https://nope.test/", "x"),
                  "A97: invalid keyword, too long, unknown url rejected");
            CHECK(bm.set_keyword("https://home.test/", "h-1") && bm.set_keyword("https://home.test/", std::string(20, 'z')), "A97: hyphen, digit and 20 chars ok");
            CHECK(bm.set_keyword("https://home.test/", "home"), "A97: home keyword");
            const auto e = bm.expand_keyword("  wiki   rust lang & more ");
            CHECK(e && *e == "https://en.wikipedia.org/wiki/Special:Search?search=rust%20lang%20%26%20more", "A97: expansion percent-encodes the rest");
            CHECK(bm.expand_keyword("WIKI x") && !bm.expand_keyword("wiki") && !bm.expand_keyword("wiki   "), "A97: %s bookmark needs a query");
            CHECK(bm.expand_keyword("home") && *bm.expand_keyword("home") == "https://home.test/", "A97: no %s opens as is when typed alone");
            CHECK(!bm.expand_keyword("home extra") && !bm.expand_keyword("nothing x") && !bm.expand_keyword("") && !bm.expand_keyword("   "),
                  "A97: extra text, unknown keyword and empty input give nullopt");
        }
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(bm.page_bookmarks()[0].keyword == "wiki" && bm.page_bookmarks()[1].keyword == "home" && bm.page_bookmarks()[1].folder == "Work",
                  "A97: keywords and folders persisted");
            CHECK(bm.set_keyword("https://home.test/", ""), "A97: clear keyword");
            CHECK(!bm.expand_keyword("home"), "A97: cleared keyword no longer expands");
        }
        {
            // Folder empty, keyword set: the folder column is written empty so the keyword stays in column 5.
            std::ifstream in(dir / "bookmarks.tsv");
            std::string l1;
            std::getline(in, l1);
            CHECK(l1.find("\t2024-01-01 10:00\t\twiki") != std::string::npos, "A97: keyword written as 5th column after empty folder");
        }
        pfs::remove_all(dir, ec);
    }

    // B94 undo bookmark removal.
    {
        const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_undo");
        std::error_code ec;
        pfs::remove_all(dir, ec);
        pfs::create_directories(dir, ec);
        std::ofstream(dir / "bookmarks.tsv")
            << "https://a.test/\tA\t2024-01-01 10:00\n"
            << "https://b.test/\tB\t2024-02-02 11:00\tFolder\tbee\n"
            << "https://c.test/\tC\t2024-03-03 12:00\n";
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(!bm.can_restore() && !bm.restore_last_removed(), "B94: nothing to restore at first");
            CHECK(bm.remove_page("https://b.test/") && bm.can_restore() && bm.page_bookmarks().size() == 2, "B94: removed, can restore");
            CHECK(!bm.remove_page("https://unknown.test/") && bm.can_restore(), "B94: failed removal keeps the undo slot");
            CHECK(bm.restore_last_removed(), "B94: restore succeeds");
            CHECK(bm.page_bookmarks().size() == 3 && bm.page_bookmarks()[1].url == "https://b.test/", "B94: back at old position");
            const auto& b = bm.page_bookmarks()[1];
            CHECK(b.title == "B" && b.folder == "Folder" && b.keyword == "bee" && b.added_at == "2024-02-02 11:00", "B94: all fields kept");
            CHECK(!bm.can_restore() && !bm.restore_last_removed(), "B94: second restore is false");
            // Position clamps when the list got shorter; last removal wins.
            bm.remove_page("https://c.test/");
            bm.remove_page("https://b.test/");
            bm.remove_page("https://a.test/");
            CHECK(bm.page_bookmarks().empty() && bm.restore_last_removed() && bm.page_bookmarks().size() == 1 &&
                  bm.page_bookmarks()[0].url == "https://a.test/", "B94: restores the most recent removal at the end of a short list");
            // Re-added meanwhile: restore refuses and keeps the slot.
            bm.remove_page("https://a.test/");
            bm.add_or_update_page("https://a.test/", "Again");
            CHECK(!bm.restore_last_removed() && bm.page_bookmarks().size() == 1 && bm.page_bookmarks()[0].title == "Again", "B94: not restored over an existing URL");
            // Keyword taken meanwhile is dropped on restore.
            bm.remove_page("https://a.test/");
            bm.add_or_update_page("https://k1.test/", "K1");
            bm.add_or_update_page("https://k2.test/", "K2");
            bm.set_keyword("https://k1.test/", "dup");
            bm.set_keyword("https://k2.test/", "other");
            bm.remove_page("https://k2.test/");
            bm.set_keyword("https://k1.test/", "other");
            CHECK(bm.restore_last_removed(), "B94: restore with taken keyword");
            bool k2_clear = false;
            for (const auto& p : bm.page_bookmarks()) if (p.url == "https://k2.test/") k2_clear = p.keyword.empty();
            CHECK(k2_clear, "B94: taken keyword dropped on restore");
        }
        {
            horeyeus::BookmarkManager bm;
            bm.init(dir.string());
            CHECK(!bm.can_restore(), "B94: undo slot is memory only");
        }
        pfs::remove_all(dir, ec);
    }

    // [data] wiring helpers (src/ui_data.hpp).
    {
        namespace ud = horeyeus::ui_data;
        using horeyeus::UserConfig;
        // A59: autosave gate and tab filter.
        UserConfig cfg;
        cfg.restore_tabs = false;
        CHECK(!ud::autosave_wanted(cfg), "A59: no autosave while restore_tabs is off");
        cfg.restore_tabs = true;
        CHECK(ud::autosave_wanted(cfg), "A59: autosave while restore_tabs is on");
        CHECK(ud::autosave_tab_storable("https://a.test/", false, false), "A59: https tab stored");
        CHECK(ud::autosave_tab_storable("http://a.test/", false, false), "A59: http tab stored");
        CHECK(!ud::autosave_tab_storable("https://a.test/", true, false), "A59: isolated tab never stored");
        CHECK(!ud::autosave_tab_storable("https://a.test/", false, true), "A59: Tor tab never stored");
        CHECK(!ud::autosave_tab_storable("perow://passwords/", false, false), "A59: internal page never stored");
        CHECK(!ud::autosave_tab_storable("file:///etc/passwd", false, false), "A59: file address not stored");
        {
            const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_autosave");
            std::error_code ec;
            pfs::remove_all(dir, ec);
            std::vector<horeyeus::SessionTab> tabs{{"https://a.test/", "A", false}};
            CHECK(horeyeus::autosave_session(dir.string(), tabs), "A59: autosave written");
            CHECK(horeyeus::last_autosave(dir.string()).has_value(), "A59: autosave read back");
            CHECK(horeyeus::clear_autosaves(dir.string()) && !horeyeus::last_autosave(dir.string()).has_value(), "A59: clean exit removes autosaves");
            pfs::remove_all(dir, ec);
        }
        // A49: site matching, site prefs and closed tabs.
        CHECK(ud::site_host_matches("example.com", "example.com"), "A49: same host");
        CHECK(ud::site_host_matches("a.b.example.com", "example.com"), "A49: subdomain");
        CHECK(!ud::site_host_matches("notexample.com", "example.com"), "A49: notexample.com is another site");
        CHECK(!ud::site_host_matches("example.com.evil.test", "example.com"), "A49: suffix trick");
        CHECK(!ud::site_host_matches("", "example.com") && !ud::site_host_matches("example.com", ""), "A49: empty host");
        {
            horeyeus::SitePrefs sp;
            sp.set_zoom("example.com", 1.5);
            sp.set_zoom("m.example.com", 1.2);
            sp.set_zoom("other.org", 1.1);
            const auto hs = ud::site_prefs_hosts_for(sp, "example.com");
            CHECK(hs.size() == 2, "A49: site prefs of the host and its subdomain found");
            for (const auto& h : hs) sp.clear(h);
            CHECK(!sp.zoom("example.com") && !sp.zoom("m.example.com") && sp.zoom("other.org"), "A49: only that site's prefs dropped");
            horeyeus::ClosedTabsStore cs;
            cs.push({"https://other.org/1", "o1", false, 0, 10});
            cs.push({"https://www.example.com/x", "x", false, 1, 11});
            cs.push({"https://m.example.com/y", "y", true, 2, 12});
            cs.push({"https://notexample.com/z", "z", false, 3, 13});
            cs.push_window({{"https://example.com/w", "w", false, 0, 14}, {"https://keep.org/", "k", false, 1, 14}});
            cs.push_window({{"https://example.com/only", "o", false, 0, 15}});
            const horeyeus::ClosedTabsStore out = ud::closed_tabs_without_host(cs, "example.com");
            CHECK(out.items().size() == 2, "A49: closed tabs of the site and its subdomains dropped");
            CHECK(out.items()[0].url == "https://notexample.com/z" && out.items()[1].url == "https://other.org/1", "A49: order kept, newest first");
            CHECK(out.windows().size() == 1 && out.windows()[0].size() == 1 && out.windows()[0][0].url == "https://keep.org/",
                  "A49: window loses the tab, an empty window disappears");
        }
        // A61/A48: report json.
        {
            const std::string j = ud::privacy_report_json({{"ads.test", 3}, {"a\"b<.test", 1}}, 2, 7, 9);
            const std::string html = horeyeus::privacy_report_html(j, nullptr);
            CHECK(html.find("ads.test") != std::string::npos && html.find(">9<") != std::string::npos, "A61: report shows domains and the total");
            CHECK(html.find("a\"b<.test") == std::string::npos, "A61: domain escaped in the report");
            CHECK(horeyeus::privacy_report_html(ud::privacy_report_json({}, 0, 0), nullptr).find("Nothing has been blocked yet") != std::string::npos,
                  "A61: empty report");
            horeyeus::PrivacyManager pm;
            pm.note_blocked("Tracker.TEST");
            pm.note_blocked(".tracker.test");
            pm.note_blocked("other.test");
            const auto top = pm.top_blocked(10);
            CHECK(top.size() == 2 && top[0].first == "tracker.test" && top[0].second == 2, "A48: counts per domain");
        }
        // A47: word counting helpers.
        CHECK(ud::reading_words_clamped(0) == 0 && ud::reading_words_clamped(-5) == 0, "A47: no words -> 0");
        CHECK(ud::reading_words_clamped(231) == 231 && ud::reading_words_clamped(1e12) == ud::kMaxCountedWords, "A47: capped");
        CHECK(ud::reading_words_clamped(std::strtod("nan", nullptr)) == 0, "A47: NaN -> 0");
        CHECK(ud::word_count_js().find("5000000") != std::string::npos && ud::word_count_js().find("innerText") != std::string::npos, "A47: script has the size cap");
        {
            const pfs::path dir = test_tmp_path("horeyeus_test_pkg4_words");
            std::error_code ec;
            pfs::remove_all(dir, ec);
            horeyeus::ReadingList rl;
            rl.init(dir.string());
            rl.add("https://a.test/", "A");
            CHECK(rl.set_words("https://a.test/", 460) && horeyeus::reading_minutes_text(460) == "2 min read", "A47: words -> minutes text");
            pfs::remove_all(dir, ec);
        }
        // B59: onboarding browser names.
        {
            std::vector<horeyeus::data_import::SourceProfile> ps(4);
            ps[0].browser = "Firefox"; ps[0].has_bookmarks = true;
            ps[1].browser = "Firefox"; ps[1].has_history = true;
            ps[2].browser = "Google Chrome";
            ps[3].browser = "Brave"; ps[3].has_history = true;
            const auto names = ud::import_browser_names(ps);
            CHECK(names.size() == 2 && names[0] == "Firefox" && names[1] == "Brave", "B59: browsers with data, once each");
            CHECK(ud::import_browser_names({}).empty(), "B59: none found");
        }
        // B50: open all as tabs.
        {
            CHECK(ud::open_all_address_ok("https://a.test/") && ud::open_all_address_ok("http://a.test/") && ud::open_all_address_ok("file:///tmp/x.html"), "B50: web and file ok");
            CHECK(!ud::open_all_address_ok("javascript:alert(1)") && !ud::open_all_address_ok("perow://passwords/") && !ud::open_all_address_ok("data:text/html,x") && !ud::open_all_address_ok(""), "B50: other schemes refused");
            std::vector<std::string> many;
            for (int i = 0; i < 80; ++i) many.push_back("https://a.test/" + std::to_string(i % 70));
            many.insert(many.begin() + 3, "javascript:1");
            const auto f = ud::open_all_filter(many);
            CHECK(f.size() == 50, "B50: capped at 50, repeats dropped");
            ud::OpenAllBurst b;
            size_t allowed = 0;
            for (int i = 0; i < 60; ++i) if (b.allow(1000 + i)) ++allowed;
            CHECK(allowed == 50, "B50: burst limited to 50");
            CHECK(b.allow(1000 + 59 + ud::kOpenAllGapMs + 1), "B50: a new click starts a new burst");
            CHECK(ud::is_bookmarks_page_uri("perow://bookmarks/") && ud::is_bookmarks_page_uri("perow://bookmarks") && !ud::is_bookmarks_page_uri("perow://bookmarksx/") && !ud::is_bookmarks_page_uri("https://perow://bookmarks/"), "B50: opener check");
        }
        // A90: menu helpers.
        CHECK(ud::extension_site_menu_applies("https://a.test/") && !ud::extension_site_menu_applies("perow://home/") && !ud::extension_site_menu_applies("about:blank"), "A90: only web pages");
        CHECK(ud::extension_site_label("Dark", true).find("\xE2\x9C\x93") != std::string::npos && ud::extension_site_label("Dark", false).find("off here") != std::string::npos, "A90: labels");
    }

    return 0;
}
