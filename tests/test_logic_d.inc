// Tests for ideas unit "logic_d". Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/navigation.hpp"
#include "../src/history_suggest.hpp"
#include "../src/port_common.hpp"
#include "../src/reading_list.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/ui_save.hpp"
#include "../src/ui_fix4.hpp"
#include "../src/page_messages.hpp"
#include "../src/keybinds.hpp"

static int run_logic_d_tests() {
    // ==================== B14: engine names ====================
    {
        for (const char* n : {"ddg", "DDG", "Wikipedia", "wiki", "Scholar", "BRAVE", "startpage", "Custom"})
            CHECK(horeyeus::is_known_engine(n), std::string("known engine: ") + n);
        for (const char* n : {"", "google", "bing", "ddg ", "duckduckgo", "brav"})
            CHECK(!horeyeus::is_known_engine(n), std::string("unknown engine: ") + n);
        CHECK(horeyeus::known_engines_hint() == "ddg, wikipedia, scholar, brave, startpage, custom", "engine hint text");
    }

    // ==================== B15 + B44: address bar fixups and scheme typos ====================
    {
        horeyeus::UserConfig cfg;
        const auto search = [&](const std::string& q) { return cfg.search_url_for(horeyeus::url_encode(q)); };
        const std::vector<std::pair<std::string, std::string>> table = {
            // B15: local and private addresses open as pages
            {"localhost", "http://localhost"},
            {"localhost:3000", "http://localhost:3000"},
            {"localhost/admin", "http://localhost/admin"},
            {"192.168.1.1", "http://192.168.1.1"},
            {"192.168.1.1:8080", "http://192.168.1.1:8080"},
            {"10.0.0.5/status?x=1", "http://10.0.0.5/status?x=1"},
            {"[::1]:8080", "http://[::1]:8080"},
            {"printer.local", "http://printer.local"},
            {"nas.local:5000/files", "http://nas.local:5000/files"},
            {"router.lan", "http://router.lan"},
            {"intranet/", "http://intranet/"},
            {"wiki-team/", "http://wiki-team/"},
            {"/home/u/a.html", "file:///home/u/a.html"},
            {"/srv/www/index.htm", "file:///srv/www/index.htm"},
            // B15: a leading ? forces a search of what follows
            {"? localhost", search("localhost")},
            {"?  intranet/", search("intranet/")},
            {"?example.org", search("example.org")},
            // B15: ordinary text stays a search
            {"intranet", search("intranet")},
            {"hello world", search("hello world")},
            {"and/or", search("and/or")},
            {"word word/", search("word word/")},
            {"3.14", search("3.14")},
            {"300.1.1.1", search("300.1.1.1")},
            {"/not-a-file", search("/not-a-file")},
            {"//cdn.example.org/x.js", search("//cdn.example.org/x.js")},
            {"?unknown", search("?unknown")},
            // already working before
            {"example.org", "https://example.org"},
            {"example.org/path?q=1", "https://example.org/path?q=1"},
            // B44: scheme typos
            {"htp://x.org", "http://x.org"},
            {"htps://x.org", "https://x.org"},
            {"hhtp://x.org/a", "http://x.org/a"},
            {"hhtps://x.org/a?b=1", "https://x.org/a?b=1"},
            {"http//x.org", "http://x.org"},
            {"https//x.org/p", "https://x.org/p"},
            {"http:/x.org", "http://x.org"},
            {"https:/x.org/p", "https://x.org/p"},
            {"http:x.org", "http://x.org"},
            {"https:x.org", "https://x.org"},
            {"HTPS://X.org", "https://X.org"},
            {"https:localhost:3000/a", "https://localhost:3000/a"},
            // B44: searches that merely mention http are untouched
            {"http protocol explained", search("http protocol explained")},
            {"http: the protocol", search("http: the protocol")},
            {"https vs http", search("https vs http")},
            {"htps", search("htps")},
            {"http:foo", search("http:foo")},
            {"http//", search("http//")},
            {"what is http//x", search("what is http//x")},
        };
        for (const auto& [input, expected] : table)
            CHECK(horeyeus::normalize_browser_input(input, cfg) == expected, "address bar: " + input + " gave " +
                  horeyeus::normalize_browser_input(input, cfg));
        CHECK(horeyeus::file_url_for_path("/home/u/My Docs/a#1.html") == "file:///home/u/My%20Docs/a%231.html", "file url escapes");
        CHECK(horeyeus::fix_scheme_typo("https://x.org").empty(), "a correct address needs no typo fix");
        CHECK(horeyeus::is_ipv4_literal("1.2.3.4") && !horeyeus::is_ipv4_literal("1.2.3") && !horeyeus::is_ipv4_literal("1.2.3.256"),
              "ipv4 literal check");
    }

    // ==================== A35: paste and go ====================
    {
        using horeyeus::clean_pasted_input;
        CHECK(clean_pasted_input("  https://example.org/a  \n") == "https://example.org/a", "paste: trims");
        CHECK(clean_pasted_input("") == "" && clean_pasted_input(" \n\t ") == "", "paste: empty");
        CHECK(clean_pasted_input("https://example.org/some/long/path/that/was/broken/\r\nacross/two/lines.html") ==
                  "https://example.org/some/long/path/that/was/broken/across/two/lines.html",
              "paste: joins a URL broken across lines");
        CHECK(clean_pasted_input("https://example.org/aaaaaaaaaaaaaaaaaaaaaaaaaaa\n  bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\ncc") ==
                  "https://example.org/aaaaaaaaaaaaaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbcc",
              "paste: joins three lines");
        CHECK(clean_pasted_input("Have a look at https://example.org/a?b=1, it is good.") == "https://example.org/a?b=1",
              "paste: first URL in a text");
        CHECK(clean_pasted_input("see (https://example.org/x_(y)) now\nand http://other.org") == "https://example.org/x_(y)",
              "paste: balanced bracket kept, outer one dropped");
        CHECK(clean_pasted_input("https://example.org\nhello") == "https://example.org", "paste: URL then a word is not joined");
        CHECK(clean_pasted_input("https://a.org/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nhttps://b.org/x") ==
                  "https://a.org/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "paste: two URLs give the first");
        CHECK(clean_pasted_input("hello\nbig   world\r\n  again") == "hello big   world again", "paste: newlines become spaces");
        CHECK(clean_pasted_input("just some words") == "just some words", "paste: plain words");
        CHECK(clean_pasted_input("example.org") == "example.org", "paste: bare address");
        CHECK(clean_pasted_input("xhttps://") == "xhttps://", "paste: scheme without address");
    }

    // ==================== B25: history suggestions without near-duplicates ====================
    {
        using namespace horeyeus;
        const std::vector<std::string> h = {
            "http://example.org/docs", "https://www.example.org/docs/", "https://example.org/docs",
            "https://example.org/docs", "https://other.net/page", "https://www.other.net/page"};
        auto r = suggest_from_history(h, "example");
        CHECK(r.size() == 1 && r[0] == "https://example.org/docs", "dedupe: variants collapse to the most visited spelling");
        r = suggest_from_history(h, "other");
        CHECK(r.size() == 1 && r[0] == "https://www.other.net/page", "dedupe: equal visits keep the newest spelling");
        CHECK(suggest_from_history({"https://a.org", "https://a.org/"}, "a.org").size() == 1, "dedupe: trailing slash");
        CHECK(suggest_from_history({"https://a.org/x", "https://a.org/y"}, "a.org").size() == 2, "dedupe: different paths stay apart");
        CHECK(suggest_from_history({"https://a.org/x?q=1", "https://a.org/x"}, "a.org").size() == 2, "dedupe: queries stay apart");
        auto c = suggest_combined(h, {}, "example");
        size_t pages = 0;
        for (const auto& x : c) if (x.kind == SuggestKind::Page) { ++pages; CHECK(x.value == "https://example.org/docs", "dedupe: combined shows the best spelling"); }
        CHECK(pages == 1, "dedupe: combined list shows the page once");
        auto bm = suggest_combined({"http://www.crates.io/"}, {{"https://crates.io", "Crates"}}, "crates");
        size_t crates = 0;
        for (const auto& x : bm) if (x.value.find("crates.io") != std::string::npos) ++crates;
        CHECK(crates == 1, "dedupe: a bookmarked page is not repeated from history");
        auto af = suggest_for_address_bar(h, "example", 8);
        CHECK(af.size() == 1, "dedupe: address bar list");
    }

    // ==================== A46: fuzzy matcher ====================
    {
        using namespace horeyeus;
        CHECK(fuzzy_score("", "anything") == 0 && fuzzy_score("  ", "x") == 0, "fuzzy: empty query scores 0");
        CHECK(fuzzy_score("xyz", "github") == -1, "fuzzy: missing letters do not match");
        CHECK(fuzzy_score("hg", "github") == -1, "fuzzy: order is respected");
        CHECK(fuzzy_score("gb", "github") >= 0 && fuzzy_score("bg", "github") == -1, "fuzzy: letters must come in order");
        CHECK(fuzzy_score("GITHUB", "GitHub") == fuzzy_score("github", "github") && fuzzy_score("github", "github") > 0, "fuzzy: case-insensitive");
        CHECK(fuzzy_score("gh", "GitHub - Home") > fuzzy_score("gh", "foo graph xyz"), "fuzzy: word starts beat inner letters");
        CHECK(fuzzy_score("git", "github") > fuzzy_score("git", "gxixt"), "fuzzy: consecutive letters beat scattered ones");
        CHECK(fuzzy_score("a b", "a x b") >= 0, "fuzzy: spaces in the query are ignored");
        CHECK(fuzzy_score("abc", "ab") == -1, "fuzzy: text shorter than query");
    }

    // ==================== B35: download text ====================
    {
        using namespace horeyeus::port;
        const std::string wk = "webkit-download-error-quark", gio = "g-io-error-quark";
        CHECK(download_failure_reason(wk, 499, "x") == "Network problem", "failure: webkit network");
        CHECK(download_failure_reason(wk, 400, "x") == "Cancelled", "failure: webkit cancelled");
        CHECK(download_failure_reason(wk, 401, "Could not write") == "Disk full or no permission to write", "failure: destination");
        CHECK(download_failure_reason(wk, 401, "No such file or directory") == "The download folder is missing", "failure: destination missing");
        CHECK(download_failure_reason(gio, 19, "") == "Cancelled", "failure: gio cancelled");
        CHECK(download_failure_reason(gio, 12, "") == "Disk full or no permission to write" &&
              download_failure_reason(gio, 14, "") == "Disk full or no permission to write" &&
              download_failure_reason(gio, 21, "") == "Disk full or no permission to write", "failure: gio disk");
        CHECK(download_failure_reason(gio, 1, "") == "The download folder is missing" &&
              download_failure_reason(gio, 4, "") == "The download folder is missing", "failure: gio folder");
        CHECK(download_failure_reason(gio, 24, "") == "Network problem" && download_failure_reason(gio, 39, "") == "Network problem",
              "failure: gio network");
        CHECK(download_failure_reason("", 0, "Connection reset by peer") == "Network problem", "failure: network by message");
        CHECK(download_failure_reason("", 0, "No space left on device") == "Disk full or no permission to write", "failure: disk by message");
        CHECK(download_failure_reason("other", 7, "boom") == "Download failed" && download_failure_reason("", 0, "") == "Download failed",
              "failure: fallback");
    }

    // ==================== A47: reading time ====================
    {
        using namespace horeyeus;
        CHECK(reading_minutes(0) == 0 && reading_minutes(-5) == 0, "reading: no words, no minutes");
        CHECK(reading_minutes(1) == 1 && reading_minutes(230) == 1 && reading_minutes(231) == 2 && reading_minutes(460) == 2 &&
              reading_minutes(461) == 3 && reading_minutes(23000) == 100, "reading: 230 words a minute, rounded up");
        CHECK(reading_minutes_text(0).empty() && reading_minutes_text(500) == "3 min read", "reading: text");
        namespace fs = std::filesystem;
        const fs::path dir = test_tmp_path("logic_d_reading");
        std::error_code ec;
        fs::remove_all(dir, ec);
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.add("https://a.org/x", "A", 100) == ReadingList::AddResult::Added, "reading: add");
            CHECK(rl.add("https://b.org/y", "B", 101) == ReadingList::AddResult::Added, "reading: add 2");
            CHECK(rl.items()[0].words == 0 && rl.words_of("https://a.org/x") == 0, "reading: new items have no word count");
            CHECK(rl.set_words("https://a.org/x", 690) && !rl.set_words("https://none.org/", 5), "reading: set words");
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 2 && rl.words_of("https://a.org/x") == 690 && rl.words_of("https://b.org/y") == 0,
                  "reading: word counts survive a restart");
            CHECK(reading_minutes(rl.words_of("https://a.org/x")) == 3, "reading: minutes from the saved count");
            rl.remove("https://a.org/x");
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 1 && rl.words_of("https://a.org/x") == 0, "reading: removed item drops its count");
        }
        // Old saved files (no word counts) load with 0, and the list file keeps the old four-column layout.
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        {
            std::ofstream out(dir / "reading_list.tsv");
            out << "https://old.org/a\tOld one\t1700000000\t0\nhttps://old.org/b\tOld two\t1700000001\t1\n";
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 2 && rl.items()[0].words == 0 && rl.items()[1].read, "reading: old format loads with 0 words");
            rl.set_words("https://old.org/a", 1000);
            std::ifstream in(dir / "reading_list.tsv");
            std::string l1;
            std::getline(in, l1);
            size_t tabs = static_cast<size_t>(std::count(l1.begin(), l1.end(), '\t'));
            CHECK(tabs == 3 && l1 == "https://old.org/a\tOld one\t1700000000\t0", "reading: list file layout is unchanged");
        }
        {
            std::ofstream out(dir / "reading_words.tsv");
            out << "garbage line\nhttps://old.org/a\tabc\nhttps://old.org/a\t-4\n";
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 2 && rl.words_of("https://old.org/a") == 0, "reading: damaged word file is ignored");
        }
        fs::remove_all(dir, ec);
    }

    // ==================== B43: extension install messages ====================
    {
        using namespace horeyeus;
        const std::string good = "id=demo\nname=Demo\nversion=1.0.0\nsite_pattern=*\nglobal=1\n\n---CODE---\nconsole.log(1);\n\n---CSS---\nbody{}\n";
        CHECK(validate_pext("demo.pext", good).empty(), "pext: valid file");
        CHECK(validate_pext("", good).empty() && validate_pext("DEMO.PEXT", good).empty() && validate_pext("demo.json", good).empty(),
              "pext: file name may be unknown or in capitals");
        CHECK(validate_pext("demo.pext", "id=demo\nname=Demo\n\n---CODE---\nx();\n").empty(), "pext: script only is fine");
        CHECK(validate_pext("demo.pext", "id=demo\nname=Demo\n\n---CODE---\n\n---CSS---\nbody{}\n").empty(), "pext: style only is fine");
        const std::string json = R"j({"id":"d","name":"Demo","site_pattern":"example.com","js_code":"x()","css_code":""})j";
        CHECK(validate_pext("d.json", json).empty(), "pext: valid JSON payload");
        CHECK(validate_pext("demo.png", good).find("not a .pext file") != std::string::npos, "pext: wrong file type");
        CHECK(validate_pext("demo.pext", "just a text file\nwith lines\n").find("not a .pext file") != std::string::npos, "pext: random text");
        CHECK(validate_pext("demo.pext", "  \n").find("empty") != std::string::npos, "pext: empty file");
        const std::string big = good + std::string(kMaxPextBytes, 'x');
        const std::string big_msg = validate_pext("demo.pext", big);
        CHECK(big_msg.find("too large") != std::string::npos && big_msg.find("512 KB") != std::string::npos, "pext: too large states the limit: " + big_msg);
        CHECK(validate_pext("demo.pext", "id=\nname=\n\n---CODE---\nx();\n").find("no name") != std::string::npos, "pext: missing name");
        CHECK(validate_pext("demo.pext", "id=only-id\n\n---CODE---\nx();\n").empty(), "pext: an id alone names the extension");
        CHECK(validate_pext("demo.pext", "name=Demo\nglobal=0\nsite_pattern=example..com\n\n---CODE---\nx();\n").find("\"example..com\" is not valid") != std::string::npos,
              "pext: site pattern is named in the message");
        CHECK(validate_pext("demo.pext", "name=Demo\nglobal=0\nsite_pattern=*.example.com, https://a.org/p, localhost\n\n---CODE---\nx();\n").empty(),
              "pext: good site patterns");
        CHECK(validate_pext("demo.pext", "name=Demo\nsite_pattern=nonsense here\n\n---CODE---\nx();\n").empty(), "pext: global extensions ignore the pattern");
        CHECK(validate_pext("demo.pext", "name=Demo\n\n---CODE---\n  \n\n---CSS---\n \n").find("no script and no style") != std::string::npos, "pext: empty script and style");
        CHECK(validate_pext("demo.pext", "name=Demo\n").find("no script and no style") != std::string::npos, "pext: header only");
        CHECK(validate_pext("d.json", R"j({"name":"","js_code":"x"})j").find("no name") != std::string::npos, "pext: JSON without a name");
        HoreyeusExtension e;
        e.name = "X"; e.js_code = "1";
        CHECK(validate_pext(e).empty(), "pext: struct form valid");
        // Nothing about what is stored changed: a file loads as before.
        ExtensionsManager mgr;
        const std::filesystem::path d = test_tmp_path("logic_d_ext");
        std::error_code ec;
        std::filesystem::remove_all(d, ec);
        std::filesystem::create_directories(d, ec);
        { std::ofstream out(d / "demo.pext", std::ios::binary); out << good; }
        mgr.init(d.string());
        CHECK(mgr.all().size() == 1 && mgr.all()[0].name == "Demo" && mgr.all()[0].js_code.find("console.log(1);") == 0 &&
              mgr.all()[0].css_code == "body{}\n", "pext: loading a file still works");
        std::filesystem::remove_all(d, ec);
    }

    // ==================== B54: safe file names ====================
    {
        using horeyeus::port::sanitize_filename;
        const std::vector<std::pair<std::string, std::string>> table = {
            {"report.pdf", "report.pdf"},
            {"my file (1).txt", "my file (1).txt"},
            {"../../etc/passwd", "passwd"},
            {"C:\\Users\\me\\a.txt", "a.txt"},
            {"dir/", "download"},
            {"a<b>c:d\"e|f?g*h.txt", "a_b_c_d_e_f_g_h.txt"},
            {std::string("a\x01" "b\nc\x7f.txt"), "abc.txt"},
            {std::string("nul\0byte.txt", 12), "nulbyte.txt"},
            {".hidden", "hidden"},
            {"...", "download"},
            {"  . spaced.txt", "spaced.txt"},
            {"name.txt. . ", "name.txt"},
            {"trailing.", "trailing"},
            {"", "download"},
            {"/", "download"},
            {"CON", "_CON"},
            {"con.txt", "_con.txt"},
            {"Nul.tar.gz", "_Nul.tar.gz"},
            {"COM1", "_COM1"},
            {"lpt9.log", "_lpt9.log"},
            {"COM0", "COM0"},
            {"COM10", "COM10"},
            {"console.txt", "console.txt"},
            {"caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC.txt", "caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC.txt"},
        };
        for (const auto& [in, want] : table)
            CHECK(sanitize_filename(in) == want, "safe name of '" + in + "' gave '" + sanitize_filename(in) + "'");
        const std::string longname = std::string(300, 'a') + ".pdf";
        const std::string cut = sanitize_filename(longname);
        CHECK(cut.size() == 200 && cut.substr(196) == ".pdf" && cut[0] == 'a', "safe name: long name keeps its extension");
        const std::string utf = std::string(197, 'a') + "\xE6\x97\xA5\xE6\x97\xA5\xE6\x97\xA5.txt";  // multi-byte letters crossing the cap
        const std::string cut2 = sanitize_filename(utf);
        CHECK(cut2.size() <= 200 && cut2.substr(cut2.size() - 4) == ".txt", "safe name: cut keeps extension");
        bool valid = true;
        for (size_t i = 0; i + 4 < cut2.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(cut2[i]);
            if (c >= 0xE0 && c < 0xF0) { valid = i + 2 < cut2.size() && (static_cast<unsigned char>(cut2[i + 1]) & 0xC0) == 0x80 && (static_cast<unsigned char>(cut2[i + 2]) & 0xC0) == 0x80; i += 2; }
            if (!valid) break;
        }
        CHECK(valid, "safe name: UTF-8 is never cut in the middle");
        CHECK(sanitize_filename(std::string(500, 'b')).size() == 200, "safe name: no extension, capped");
        CHECK(sanitize_filename(std::string(250, 'a') + "." + std::string(30, 'x')).size() == 200, "safe name: very long extension is cut as text");
        CHECK(sanitize_filename(std::string(199, 'a') + " .txt") == std::string(196, 'a') + ".txt",
              "safe name: a space before the extension is cut with the name part");
    }

    // ==================== A79: memory saver ====================
    {
        using horeyeus::port::TabActivity;
        using horeyeus::port::tabs_to_unload;
        const int64_t now = 100000;
        auto tab = [&](uint64_t id, int64_t idle_s) { TabActivity t; t.id = id; t.last_active = now - idle_s; return t; };
        std::vector<TabActivity> tabs = {tab(1, 3600), tab(2, 7200), tab(3, 1800), tab(4, 10)};
        auto r = tabs_to_unload(tabs, now, 30);
        CHECK(r.size() == 3 && r[0] == 2 && r[1] == 1 && r[2] == 3, "memory saver: idle tabs, oldest first");
        CHECK(tabs_to_unload(tabs, now, 31).size() == 2, "memory saver: threshold in minutes");
        CHECK(tabs_to_unload(tabs, now, 0).empty() && tabs_to_unload(tabs, now, -5).empty(), "memory saver: off when minutes <= 0");
        tabs[1].pinned = true;
        tabs[0].playing_audio = true;
        tabs[2].is_current = true;
        CHECK(tabs_to_unload(tabs, now, 1).empty(), "memory saver: pinned, playing and current tabs stay");
        tabs[2].is_current = false;
        tabs[2].loaded = false;
        CHECK(tabs_to_unload(tabs, now, 1).empty(), "memory saver: already unloaded tabs are not listed again");
        CHECK(tabs_to_unload({}, now, 10).empty(), "memory saver: no tabs");
        std::vector<TabActivity> exact = {tab(7, 600)};
        CHECK(tabs_to_unload(exact, now, 10).size() == 1 && tabs_to_unload(exact, now, 11).empty(), "memory saver: exactly at the limit counts");
        std::vector<TabActivity> same = {tab(8, 900), tab(9, 900)};
        auto tie = tabs_to_unload(same, now, 10);
        CHECK(tie.size() == 2 && tie[0] == 8 && tie[1] == 9, "memory saver: equal idle keeps order");
    }

    // ==================== B53: https first and the http fallback ====================
    {
        using namespace horeyeus;
        const std::vector<std::pair<std::string, std::string>> first = {
            {"example.org", "https://example.org"},
            {"example.org/a?b=1", "https://example.org/a?b=1"},
            {"  example.org:8443/x ", "https://example.org:8443/x"},
            {"http://example.org", "http://example.org"},
            {"https://example.org", "https://example.org"},
            {"HTTP://Example.org/A", "HTTP://Example.org/A"},
            {"localhost:3000", "http://localhost:3000"},
            {"192.168.0.2", "http://192.168.0.2"},
            {"[::1]:8080", "http://[::1]:8080"},
            {"printer.local", "http://printer.local"},
            {"intranet/", "http://intranet/"},
            {"hello world", "hello world"},
            {"intranet", "intranet"},
            {"3.14", "3.14"},
            {"file:///tmp/a.html", "file:///tmp/a.html"},
            {"about:blank", "about:blank"},
            {"perow://settings", "perow://settings"},
            {"javascript:alert(1)", "javascript:alert(1)"},
            {"", ""},
            {"?example.org", "?example.org"},
        };
        for (const auto& [in, want] : first)
            CHECK(https_first(in) == want, "https_first('" + in + "') gave '" + https_first(in) + "'");
        // normalize_browser_input agrees for scheme-less web addresses: nothing changes for them.
        UserConfig cfg;
        for (const char* in : {"example.org", "example.org:8443/x", "localhost", "10.0.0.1:80", "nas.local"})
            CHECK(https_first(in) == normalize_browser_input(in, cfg), std::string("https_first matches the address bar for ") + in);

        const std::string gio = "g-io-error-quark";
        CHECK(http_fallback_for("https://example.org/a?b=1#f", gio, 39, false) == std::optional<std::string>("http://example.org/a?b=1#f"), "fallback: refused");
        CHECK(http_fallback_for("https://example.org", gio, 24, false) == std::optional<std::string>("http://example.org"), "fallback: timed out");
        CHECK(http_fallback_for("https://example.org/", gio, 37, false).has_value() && http_fallback_for("https://example.org/", gio, 38, false).has_value(),
              "fallback: host and network unreachable");
        CHECK(!http_fallback_for("https://example.org/", gio, 39, true).has_value(), "fallback: never after a TLS error");
        CHECK(!http_fallback_for("https://example.org/", "other", 0, true, "Connection refused").has_value(), "fallback: tls_error wins over a refused message");
        CHECK(!http_fallback_for("https://example.org/", gio, 28, false).has_value(), "fallback: host not found is not connection-level");
        CHECK(!http_fallback_for("https://example.org/", gio, 0, false).has_value() && !http_fallback_for("https://example.org/", gio, 19, false).has_value(),
              "fallback: other errors");
        CHECK(!http_fallback_for("https://example.org:8443/", gio, 39, false).has_value(), "fallback: never for another port");
        CHECK(http_fallback_for("https://example.org:443/x", gio, 39, false) == std::optional<std::string>("http://example.org/x"), "fallback: port 443 is dropped");
        CHECK(!http_fallback_for("http://example.org/", gio, 39, false).has_value(), "fallback: never twice (http input)");
        CHECK(!http_fallback_for("ftp://example.org/", gio, 39, false).has_value() && !http_fallback_for("https://", gio, 39, false).has_value() &&
              !http_fallback_for("https://exa mple.org/", gio, 39, false).has_value(), "fallback: only web addresses");
        CHECK(http_fallback_for("https://example.org/", "webkit-network-error-quark", 399, false, "Could not connect to host: Connection refused").has_value(),
              "fallback: message says refused");
        CHECK(!http_fallback_for("https://example.org/", "webkit-network-error-quark", 399, false, "TLS handshake failed: connection refused").has_value(),
              "fallback: message mentions TLS");
        CHECK(!http_fallback_for("https://example.org/", "webkit-network-error-quark", 399, false, "The certificate is not trusted").has_value() &&
              !http_fallback_for("https://example.org/", "webkit-network-error-quark", 399, false).has_value(), "fallback: unknown failure");
    }

    // ==================== B83: intranet candidate ====================
    {
        using horeyeus::intranet_candidate;
        const std::vector<std::pair<std::string, std::optional<std::string>>> table = {
            {"router", "http://router/"}, {"nas-2", "http://nas-2/"}, {"a1", "http://a1/"}, {"  intranet ", "http://intranet/"},
            {std::string(63, 'a'), "http://" + std::string(63, 'a') + "/"},
            {std::string(64, 'a'), std::nullopt}, {"a", std::nullopt}, {"", std::nullopt}, {"   ", std::nullopt},
            {"Router", std::nullopt}, {"1router", std::nullopt}, {"-router", std::nullopt}, {"router-", std::nullopt},
            {"my.router", std::nullopt}, {"two words", std::nullopt}, {"router/", std::nullopt}, {"router:80", std::nullopt},
            {"r\xC3\xA9seau", std::nullopt}, {"under_score", std::nullopt}, {"http://x", std::nullopt},
        };
        for (const auto& [in, want] : table) CHECK(intranet_candidate(in) == want, "intranet candidate for '" + in + "'");
        // It only suggests: the address bar still searches for the word.
        horeyeus::UserConfig cfg;
        CHECK(horeyeus::normalize_browser_input("router", cfg) == cfg.search_url_for("router"), "intranet candidate does not change the route");
    }

    // ==================== B74: what goes into the history ====================
    {
        using horeyeus::should_record_history;
        for (const char* u : {"http://example.org/", "https://example.org/a?b#c", "file:///home/u/a.html", "HTTPS://Example.org", "http://localhost:3000/"})
            CHECK(should_record_history(u, false), std::string("recorded: ") + u);
        for (const char* u : {"", "perow://settings/", "horeyeus://settings/", "prowseir://settings/", "goudp://127.0.0.1:1/x", "go://example.org/app.wasm", "about:blank",
                              "data:text/html,hi", "blob:https://example.org/uuid", "javascript:alert(1)", "view-source:https://example.org/",
                              "ftp://example.org/", "example.org", "mailto:a@b.c"})
            CHECK(!should_record_history(u, false), std::string("not recorded: ") + u);
        CHECK(!should_record_history("https://example.org/", true) && !should_record_history("file:///a", true), "isolated and Tor tabs record nothing");
    }

    // ==================== A98: history search operators ====================
    {
        using namespace horeyeus;
        // 2024-03-05 00:00 UTC = 1709596800
        CHECK(history_day_start("2024-03-05") == 1709596800 && history_day_start("1970-01-02") == 86400, "history query: day start");
        CHECK(history_day_start("2024-03-05", 3600) == 1709596800 - 3600 && history_day_start("2024-03-05", -7200) == 1709596800 + 7200,
              "history query: day start with a UTC offset");
        for (const char* bad : {"2024-02-30", "2023-02-29", "2024-13-01", "2024-00-10", "2024-01-00", "2024-1-5", "20240105", "1969-12-31", "abcd-ef-gh", ""})
            CHECK(history_day_start(bad) == 0, std::string("history query: invalid date ") + bad);
        CHECK(history_day_start("2024-02-29") > 0, "history query: leap day");
        auto q = parse_history_query("rust site:Example.com before:2024-03-05 after:2024-01-01 book");
        CHECK(q.text == "rust book" && q.site == "example.com" && q.before == 1709596800 && q.after == history_day_start("2024-01-01"), "history query: all operators");
        q = parse_history_query("  just   some words ");
        CHECK(q.text == "just some words" && q.site.empty() && q.before == 0 && q.after == 0, "history query: plain text");
        q = parse_history_query("before:2024-02-30 site: after:soon site:www.a.org/path x");
        CHECK(q.text == "before:2024-02-30 site: after:soon x" && q.site == "a.org" && q.before == 0 && q.after == 0, "history query: bad operators stay in the text");
        q = parse_history_query("BEFORE:2024-03-05", 3600);
        CHECK(q.before == 1709596800 - 3600 && q.text.empty(), "history query: operator names ignore case, offset applies");
        q = parse_history_query("");
        CHECK(q.text.empty() && q.site.empty(), "history query: empty");

        const int64_t mar5 = 1709596800;
        CHECK(history_query_matches(parse_history_query("rust"), "https://doc.rust-lang.org/book/", "The Book", 0), "history match: text in url, no time filters");
        CHECK(history_query_matches(parse_history_query("PROGRAMMING"), "https://doc.rust-lang.org/book/", "The Rust Programming Language", 5), "history match: text in title, any case");
        CHECK(history_query_matches(parse_history_query("rust book"), "https://a.org/x", "Book about Rust", 5), "history match: every word must occur");
        CHECK(!history_query_matches(parse_history_query("rust cook"), "https://a.org/x", "Book about Rust", 5), "history match: a missing word fails");
        CHECK(history_query_matches(parse_history_query("site:example.com"), "https://example.com/a", "", 1), "history match: site");
        CHECK(history_query_matches(parse_history_query("site:example.com"), "https://www.example.com:8080/a?x=example.net", "", 1), "history match: subdomain and port");
        CHECK(history_query_matches(parse_history_query("site:example.com"), "https://a.b.example.com/", "", 1), "history match: deep subdomain");
        CHECK(!history_query_matches(parse_history_query("site:example.com"), "https://notexample.com/", "", 1), "history match: not a suffix of a word");
        CHECK(!history_query_matches(parse_history_query("site:example.com"), "https://other.org/example.com", "example.com", 1), "history match: site is the host only");
        CHECK(!history_query_matches(parse_history_query("site:example.com"), "https://example.com.evil.org/", "", 1), "history match: host must end with the site");
        CHECK(history_query_matches(parse_history_query("before:2024-03-05"), "https://a.org", "", mar5 - 1) &&
              !history_query_matches(parse_history_query("before:2024-03-05"), "https://a.org", "", mar5), "history match: before");
        CHECK(history_query_matches(parse_history_query("after:2024-03-05"), "https://a.org", "", mar5) &&
              !history_query_matches(parse_history_query("after:2024-03-05"), "https://a.org", "", mar5 - 1), "history match: after");
        CHECK(!history_query_matches(parse_history_query("before:2030-01-01"), "https://a.org", "", 0) &&
              !history_query_matches(parse_history_query("after:2000-01-01"), "https://a.org", "", 0), "history match: visited_at 0 fails the date filters");
        CHECK(history_query_matches(parse_history_query(""), "https://a.org", "", 0), "history match: empty query matches everything");
        q = parse_history_query("title:Rust site:a.org TITLE:book x title: title:");
        CHECK(q.title == "Rust book" && q.site == "a.org" && q.text == "x title: title:", "history query: title terms are collected, an empty title: stays text");
        CHECK(history_query_matches(parse_history_query("title:programming"), "https://a.org/x", "The Rust Programming Language", 5), "history match: title: finds a word of the title, any case");
        CHECK(!history_query_matches(parse_history_query("title:programming"), "https://a.org/programming", "The Book", 5), "history match: title: does not look at the address");
        CHECK(history_query_matches(parse_history_query("title:rust title:book"), "https://a.org/x", "Book about Rust", 5) &&
              !history_query_matches(parse_history_query("title:rust title:cook"), "https://a.org/x", "Book about Rust", 5), "history match: every title: word must occur");
        CHECK(!history_query_matches(parse_history_query("title:rust"), "https://rust.org/x", "", 5), "history match: title: needs a known title");
        CHECK(history_query_matches(parse_history_query("title:rust site:a.org after:2024-03-05 book"), "https://a.org/book", "Rust", mar5), "history match: title: combines with the other operators");
        CHECK(history_query_matches(parse_history_query("site:a.org after:2024-01-01 before:2025-01-01 guide"), "https://a.org/g", "User guide", mar5), "history match: combined");
    }

    // ==================== B93: inline completion ====================
    {
        using horeyeus::inline_completion;
        const std::vector<std::pair<std::string, int>> v = {
            {"https://www.github.com/a", 5}, {"https://github.com/b", 4}, {"https://gitlab.com/", 6}, {"http://git.local/x", 1},
            {"https://news.ycombinator.com/item?id=1", 3}, {"perow://settings/", 99}, {"https://example.org/", 2}, {"https://Example.net/", 2}};
        CHECK(inline_completion("git", v) == std::optional<std::string>("github.com/"), "inline: most visited host (pages add up)");
        CHECK(inline_completion("GIT", v) == std::optional<std::string>("github.com/"), "inline: case-insensitive");
        CHECK(inline_completion("gitl", v) == std::optional<std::string>("gitlab.com/"), "inline: longer prefix");
        CHECK(inline_completion("www.git", v) == std::optional<std::string>("www.github.com/"), "inline: typed www. is kept");
        CHECK(inline_completion("github.com", v) == std::optional<std::string>("github.com/"), "inline: full host adds the slash");
        CHECK(inline_completion("ex", v) == std::optional<std::string>("example.org/"), "inline: tie goes to the first listed");
        CHECK(inline_completion("new", v) == std::optional<std::string>("news.ycombinator.com/"), "inline: other host");
        CHECK(!inline_completion("g", v) && !inline_completion("", v), "inline: shorter than 2 characters");
        CHECK(!inline_completion("git hub", v) && !inline_completion("git ", v), "inline: space");
        CHECK(!inline_completion("https://git", v) && !inline_completion("http://", v), "inline: scheme");
        CHECK(!inline_completion("github.com/", v) && !inline_completion("git/a", v), "inline: slash");
        CHECK(!inline_completion("zz", v) && !inline_completion("hub", v), "inline: nothing starts with it");
        CHECK(!inline_completion("hor", v) && !inline_completion("sett", v), "inline: internal pages are not completed");
        CHECK(!inline_completion("www.", v), "inline: only www.");
        CHECK(!inline_completion("gi", {}), "inline: no history");
    }

    // ==================== B63: switch-to-tab marks ====================
    {
        using horeyeus::mark_open_tabs;
        const std::vector<std::string> open = {"https://www.example.org/docs/#intro", "http://a.org/", "perow://settings/"};
        const std::vector<std::string> sug = {"https://example.org/docs", "https://EXAMPLE.org/Docs/", "https://example.org/docs/x", "https://a.org",
                                              "https://b.org/", "perow://settings/", "https://example.org/docs#other"};
        const std::vector<bool> want = {true, true, false, true, false, true, true};
        CHECK(mark_open_tabs(sug, open) == want, "open tabs: normalised matches");
        CHECK(mark_open_tabs({}, open).empty() && mark_open_tabs(sug, {}) == std::vector<bool>(sug.size(), false), "open tabs: empty inputs");
    }

    // ==================== A88: offline copies in the reading list ====================
    {
        using namespace horeyeus;
        namespace fs = std::filesystem;
        const fs::path dir = test_tmp_path("logic_d_offline");
        std::error_code ec;
        fs::remove_all(dir, ec);
        const fs::path store = dir / "copies";
        const std::string u1 = "https://example.org/articles/rust-book?id=1&x=2#top", u2 = "https://example.org/articles/rust-book?id=1&x=3";
        const fs::path f1 = offline_file_for(store, u1), f2 = offline_file_for(store, u2);
        CHECK(f1.parent_path() == store && f1.extension() == ".mhtml", "offline: file lies in the folder and ends in .mhtml");
        CHECK(f1 != f2 && f1 == offline_file_for(store, u1), "offline: unique per address, stable for one address");
        CHECK(f1.filename().string().find("example.org-articles-rust-book") == 0, "offline: readable start (" + f1.filename().string() + ")");
        for (const std::string& bad : std::vector<std::string>{"https://../../../../etc/passwd", "https://a.org/..\\..\\windows\\x", "https://a.org/%2e%2e/%2e%2e/x", "https://a.org/\nx\t",
                                      "https://" + std::string(500, 'z') + ".org/", "http://CON/", "https:///", ""}) {
            const fs::path f = offline_file_for(store, bad);
            const std::string n = f.filename().string();
            CHECK(f.parent_path() == store && n.find('/') == std::string::npos && n.find('\\') == std::string::npos && n.size() <= 215 &&
                  n.size() > 6 && n.substr(n.size() - 6) == ".mhtml" && n.find("..") == std::string::npos,
                  "offline: stays inside the folder for '" + bad.substr(0, 40) + "': " + n);
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            rl.add(u1, "Rust book", 100);
            rl.add("https://b.org/", "B", 101);
            CHECK(rl.offline_path_of(u1).empty() && !rl.set_offline_path("https://none.org/", "x"), "offline: none yet, unknown item refused");
            CHECK(!rl.set_offline_path(u1, "bad\tpath") && !rl.set_offline_path(u1, "bad\npath"), "offline: tab and newline refused");
            CHECK(rl.set_offline_path(u1, f1.string()) && rl.offline_path_of(u1) == f1.string(), "offline: path set");
            CHECK(fs::exists(dir / "reading_list.tsv"), "offline: list file exists");
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 2 && rl.offline_path_of(u1) == f1.string() && rl.offline_path_of("https://b.org/").empty(), "offline: round trip");
            std::string gone = "keep";
            CHECK(rl.remove("https://b.org/", gone) && gone.empty(), "offline: removing an item without a copy reports nothing");
            CHECK(rl.remove(u1, gone) && gone == f1.string(), "offline: removing reports the copy to delete");
            CHECK(!rl.remove(u1, gone) && gone.empty(), "offline: removing twice");
        }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().empty() && !fs::exists(dir / "reading_offline.tsv"), "offline: the side file goes with the last copy");
            rl.add(u1, "Rust book", 100);
            rl.set_offline_path(u1, "/some dir/with spaces/a.mhtml");
            rl.set_offline_path(u1, "");
            CHECK(rl.offline_path_of(u1).empty(), "offline: empty path clears");
        }
        // Old lists load with no offline copies; the main file keeps its old layout.
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        { std::ofstream out(dir / "reading_list.tsv"); out << "https://old.org/a\tOld\t1700000000\t0\n"; }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 1 && rl.items()[0].offline_path.empty(), "offline: old files load empty");
            rl.set_offline_path("https://old.org/a", "/x/y.mhtml");
            std::ifstream in(dir / "reading_list.tsv");
            std::string l;
            std::getline(in, l);
            CHECK(l == "https://old.org/a\tOld\t1700000000\t0", "offline: list file layout unchanged");
        }
        { std::ofstream out(dir / "reading_offline.tsv"); out << "no tab here\nhttps://old.org/a\t\nhttps://other.org/\t/p\n"; }
        {
            ReadingList rl;
            rl.init(dir.string());
            CHECK(rl.items().size() == 1 && rl.items()[0].offline_path.empty(), "offline: damaged side file is ignored");
        }
        // A full list that drops a read item hands back that item's copy.
        fs::remove_all(dir, ec);
        {
            ReadingList rl;
            rl.init(dir.string());
            for (size_t i = 0; i < ReadingList::kMaxItems; ++i) rl.add("https://full.org/" + std::to_string(i), "t", 100 + static_cast<long long>(i));
            rl.set_offline_path("https://full.org/0", "/copies/zero.mhtml");
            rl.set_read("https://full.org/0", true);
            CHECK(rl.add("https://full.org/new", "n", 1) == ReadingList::AddResult::Added, "offline: full list makes room");
            const auto ev = rl.take_evicted_offline_paths();
            CHECK(ev.size() == 1 && ev[0] == "/copies/zero.mhtml" && rl.take_evicted_offline_paths().empty(), "offline: evicted copy is reported once");
        }
        fs::remove_all(dir, ec);
    }

    // ==================== A90: extensions off per site ====================
    {
        using namespace horeyeus;
        namespace fs = std::filesystem;
        const fs::path d = test_tmp_path("logic_d_ext_exclude");
        std::error_code ec;
        fs::remove_all(d, ec);
        fs::create_directories(d, ec);
        { std::ofstream out(d / "old.pext", std::ios::binary); out << "id=old\nname=Old\nversion=1.0.0\nsite_pattern=*\nglobal=1\nenabled=1\n---CODE---\nx();\n---CSS---\n"; }
        {
            ExtensionsManager m;
            m.init(d.string());
            CHECK(m.all().size() == 1 && m.excluded_hosts("old").empty(), "exclude: old files load with none");
            CHECK(m.is_extension_allowed("old", "https://example.org/a") && m.is_extension_allowed("old", "example.org"), "exclude: allowed everywhere by default");
            CHECK(!m.is_extension_allowed("missing", "example.org"), "exclude: unknown extension is not allowed");
            CHECK(!m.set_extension_excluded("missing", "example.org", true), "exclude: unknown extension refused");
            CHECK(!m.set_extension_excluded("old", "", true) && !m.set_extension_excluded("old", "bad host!", true) && !m.set_extension_excluded("old", "a..b", true),
                  "exclude: invalid hosts refused");
            const std::string plain = ExtensionsManager::build_live_apply_script(*m.find("old"));
            CHECK(plain.find("excluded") == std::string::npos, "exclude: scripts are unchanged without exclusions");
            CHECK(m.set_extension_excluded("old", "Example.org", true), "exclude: add a host");
            CHECK(m.set_extension_excluded("old", "https://Example.org/path", true) && m.excluded_hosts("old").size() == 1, "exclude: adding twice keeps one entry");
            CHECK(m.set_extension_excluded("old", "bank.example.net:8443", true) && m.excluded_hosts("old").size() == 2, "exclude: second host (port dropped)");
            CHECK(!m.is_extension_allowed("old", "https://example.org/a") && !m.is_extension_allowed("old", "example.org") && !m.is_extension_allowed("old", "EXAMPLE.ORG."),
                  "exclude: excluded host");
            CHECK(!m.is_extension_allowed("old", "https://www.example.org/") && !m.is_extension_allowed("old", "https://a.b.example.org:99/x"), "exclude: subdomains follow");
            CHECK(m.is_extension_allowed("old", "https://notexample.org/") && m.is_extension_allowed("old", "https://example.org.evil.com/") &&
                  m.is_extension_allowed("old", "https://org/") && m.is_extension_allowed("old", "https://other.net/"), "exclude: other hosts stay allowed");
            CHECK(!m.is_extension_allowed("old", "https://bank.example.net/") && m.is_extension_allowed("old", "https://example.net/"), "exclude: a parent is not excluded by its child");
            const std::string with = ExtensionsManager::build_live_apply_script(*m.find("old"));
            CHECK(with.find("var excluded = [\"example.org\",\"bank.example.net\"];") != std::string::npos, "exclude: the page script skips excluded hosts");
            CHECK(ExtensionsManager::matches_url(*m.find("old"), "https://example.org/a"), "exclude: site_pattern matching is untouched");
        }
        {
            ExtensionsManager m;
            m.init(d.string());
            const auto h = m.excluded_hosts("old");
            CHECK(h.size() == 2 && h[0] == "example.org" && h[1] == "bank.example.net", "exclude: round trip through the file");
            HoreyeusExtension edited = *m.find("old");
            edited.excluded_hosts.clear();
            edited.name = "Old renamed";
            CHECK(!m.install_or_update(edited).id.empty() && m.excluded_hosts("old").size() == 2, "exclude: editing an extension keeps its exclusions");
            CHECK(m.set_extension_excluded("old", "example.org", false) && m.excluded_hosts("old").size() == 1 && m.is_extension_allowed("old", "https://example.org/"),
                  "exclude: turned back on");
            CHECK(m.set_extension_excluded("old", "never-listed.org", false), "exclude: removing an unlisted host is fine");
        }
        {
            ExtensionsManager m;
            m.init(d.string());
            CHECK(m.excluded_hosts("old").size() == 1 && m.excluded_hosts("old")[0] == "bank.example.net" && m.find("old")->name == "Old renamed", "exclude: removal is saved");
            m.set_extension_excluded("old", "bank.example.net", false);
        }
        {
            std::ifstream in(d / "old.pext");
            std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            CHECK(all.find("excluded_hosts") == std::string::npos, "exclude: no empty line is written (old layout)");
        }
        { std::ofstream out(d / "bad.pext", std::ios::binary); out << "id=bad\nname=Bad\nexcluded_hosts=ok.org,,bad host,Ok.org,x..y,UP.example.com\n---CODE---\nx();\n"; }
        {
            ExtensionsManager m;
            m.init(d.string());
            const auto h = m.excluded_hosts("bad");
            CHECK(h.size() == 2 && h[0] == "ok.org" && h[1] == "up.example.com", "exclude: damaged list is cleaned on load");
        }
        fs::remove_all(d, ec);
    }
    // ==================== [save] download hand-off is not a load failure ====================
    {
        using horeyeus::is_download_handoff_failure;
        CHECK(is_download_handoff_failure("webkit-policy-error-quark", 102), "handoff: policy 102 (Frame load interrupted)");
        CHECK(is_download_handoff_failure("WebKitPolicyError", 102), "handoff: policy 102, class name");
        CHECK(is_download_handoff_failure("webkit-network-error-quark", 302), "handoff: network cancelled 302");
        CHECK(!is_download_handoff_failure("webkit-policy-error-quark", 101), "handoff: policy 101 (cannot show MIME type) is a real failure");
        CHECK(!is_download_handoff_failure("webkit-policy-error-quark", 100), "handoff: policy 100 is a real failure");
        CHECK(!is_download_handoff_failure("webkit-network-error-quark", 399), "handoff: network 399 (transport) is a real failure");
        CHECK(!is_download_handoff_failure("webkit-network-error-quark", 102), "handoff: code 102 in the network domain is not a hand-off");
        CHECK(!is_download_handoff_failure("g-io-error-quark", 102), "handoff: other domain");
        CHECK(!is_download_handoff_failure("", 302), "handoff: empty domain");
    }

    // ==================== [save] A56/A65: suggested file names ====================
    {
        using horeyeus::page_save_name;
        CHECK(page_save_name("My Page", "https://a.example/x", ".mhtml") == "My Page.mhtml", "save name: title");
        CHECK(page_save_name("a/b\\c", "https://a.example/x", ".pdf") == "a_b_c.pdf", "save name: separators become underscores");
        CHECK(page_save_name("", "https://www.example.org:8080/x?y", ".pdf") == "www.example.org.pdf", "save name: host when the title is empty");
        CHECK(page_save_name("   ", "about:blank", ".mhtml") == "page.mhtml", "save name: fallback");
        CHECK(page_save_name("Q: why? <b>*</b>", "https://a/", ".mhtml") == "Q_ why_ _b____b_.mhtml", "save name: reserved characters");
        CHECK(page_save_name("CON", "https://a/", ".pdf") == "CON.pdf" || page_save_name("CON", "https://a/", ".pdf") == "_CON.pdf", "save name: reserved device name stays safe");
        const std::string longname = page_save_name(std::string(500, 'x'), "https://a/", ".mhtml");
        CHECK(longname.size() <= 200 && longname.size() > 190 && longname.substr(longname.size() - 6) == ".mhtml", "save name: capped at 200 bytes, extension kept");
        const std::string utf = page_save_name(std::string(300, 'x') + "\xC3\xA9\xC3\xA9", "https://a/", ".pdf");
        CHECK(utf.size() <= 200 && utf.substr(utf.size() - 4) == ".pdf", "save name: extension kept with UTF-8 title");
        const std::string ctl = page_save_name(std::string("a\x01\x7f") + "b\n", "https://a/", ".pdf");
        CHECK(ctl.find('\x01') == std::string::npos && ctl.find('\n') == std::string::npos, "save name: control characters dropped");
        // Ctrl+S is a new default: it clashes with no other default combination.
        int owners = 0;
        for (const auto& a : horeyeus::keybinds::actions())
            for (const auto& c : a.defaults) if (c == "ctrl+s") ++owners;
        CHECK(owners == 1, "keybind: ctrl+s is used by exactly one action");
    }

    // ==================== [save] A66: untrusted notification text ====================
    {
        using horeyeus::clean_notification_text;
        using horeyeus::notification_line;
        CHECK(clean_notification_text("  Hello\n\t world  ", 80) == "Hello world", "notice: controls and runs of spaces collapse");
        CHECK(clean_notification_text("<b>x</b>", 80) == "<b>x</b>", "notice: markup is kept as plain text, never interpreted");
        CHECK(clean_notification_text(std::string(500, 'a'), 80).size() == 80, "notice: title capped at 80");
        CHECK(clean_notification_text(std::string(500, 'a'), 200).size() == 200, "notice: body capped at 200");
        std::string e;
        for (int i = 0; i < 100; ++i) e += "\xC3\xA9";
        CHECK(clean_notification_text(e, 80).size() == 160, "notice: cap counts characters, not bytes, and never cuts one");
        CHECK(clean_notification_text("a\xFF" "b\xC3", 80) == "ab", "notice: invalid UTF-8 is dropped");
        CHECK(clean_notification_text(std::string("a\xC2\x85") + "b", 80) == "a b", "notice: C1 control becomes a space");
        CHECK(clean_notification_text("", 80).empty() && clean_notification_text("\n\n", 80).empty(), "notice: empty stays empty");
        CHECK(notification_line("a.example", "Hi", "") == "a.example: Hi", "notice: no body");
        CHECK(notification_line("a.example", "Hi", "There") == "a.example: Hi - There", "notice: title and body");
        CHECK(notification_line("a.example", std::string(300, 't'), std::string(300, 'b')).size() == 11 + 80 + 3 + 200, "notice: both parts capped");
    }

    // ==================== [save] A66/B91: desktop notification texts ====================
    {
        using horeyeus::escape_notification_body;
        using horeyeus::web_notice_text;
        using horeyeus::download_notice_text;
        CHECK(escape_notification_body("a & <b>c</b>") == "a &amp; &lt;b&gt;c&lt;/b&gt;", "notify body: markup characters escaped");
        CHECK(escape_notification_body("&amp;") == "&amp;amp;", "notify body: an entity is not decoded twice");
        const auto n = web_notice_text("shop.example", "Sale <now>", "Up to 50% & more\nlines");
        CHECK(n.summary == "Sale <now>", "notify: the summary is the plain title");
        CHECK(n.body == "Up to 50% &amp; more lines\nshop.example", "notify: body escaped, host on the last line");
        CHECK(web_notice_text("a.example", "", "").summary == "a.example" && web_notice_text("a.example", "", "").body == "a.example", "notify: empty title and body show the host");
        const auto big = web_notice_text("a.example", std::string(300, 't'), std::string(300, '<'));
        CHECK(big.summary.size() == 80, "notify: summary capped at 80");
        CHECK(big.body.size() == 200 * 4 + 1 + 9, "notify: body capped at 200 characters before escaping, then the host");
        CHECK(web_notice_text("a.example", "t\x01\x1b[31m", "b\x07").summary == "t [31m" && web_notice_text("a.example", "t", "b\x07x").body == "b x\na.example", "notify: control characters stripped");
        const auto d = download_notice_text("/home/u/Downloads/a & b.zip");
        CHECK(d.summary == "Download finished" && d.body == "a &amp; b.zip", "notify: download shows the file name only");
        CHECK(download_notice_text("x.zip").body == "x.zip", "notify: plain file name");
    }

    // ==================== [save] whitelist entries for the handlers wired here ====================
    {
        namespace pm = horeyeus::page_messages;
        for (const char* n : {"reading-open-offline:", "cfg_gestures:", "clear-data:", "clear-site-data:"}) {
            const auto* m = pm::find(n);
            CHECK(m && (m->ports & pm::kLinux), std::string("whitelist: Linux handles ") + n);
        }
        for (const char* n : {"gesture", "gesture:menu", "gesture:menu:", "clear-data", "clear-site-data"})
            CHECK(!pm::find(n), std::string("whitelist: no entry that no page posts: ") + n);
    }
    // ==================== [fix4] context menu: search entry without a nested main loop ====================
    {
        CHECK(horeyeus::ui_fix4::search_selection_generic_label("ddg") == "Search DuckDuckGo for selection", "fix4: generic label, default engine");
        CHECK(horeyeus::ui_fix4::search_selection_generic_label("brave") == "Search Brave for selection", "fix4: generic label names the engine");
        CHECK(horeyeus::ui_fix4::search_selection_generic_label("custom").find('_') == std::string::npos, "fix4: label has no mnemonic underscore");
        for (const auto& p : horeyeus::search_presets::all())
            CHECK(horeyeus::ui_fix4::search_selection_generic_label("custom", p.url) == "Search " + p.name + " for selection", "fix4: generic label names the preset");
        CHECK(horeyeus::ui_fix4::search_selection_generic_label("custom", "https://search.example.com/?q=%s") == "Search your search engine for selection" &&
                  horeyeus::ui_fix4::search_selection_generic_label("ddg", "https://www.bing.com/search?q=%s") == "Search DuckDuckGo for selection",
              "fix4: an own address is not named, and an unused one is ignored");
        using horeyeus::ui_fix4::pick_search_phrase;
        CHECK(pick_search_phrase(true, "  hello \n  world\t", "") == "hello world", "fix4: fetched text trimmed, white space collapsed");
        CHECK(pick_search_phrase(true, "   \n", "kept") == "kept", "fix4: empty answer falls back to the prefetched text");
        CHECK(pick_search_phrase(false, "", "") == "", "fix4: nothing selected gives no phrase");
        CHECK(pick_search_phrase(true, std::string(500, 'a'), "").size() == 200, "fix4: phrase capped at 200 characters");
        CHECK(pick_search_phrase(true, "a\x01\x1b" "b", "") == "ab", "fix4: control characters dropped");
        CHECK(std::string(horeyeus::ui_fix4::selection_js()).find("slice(0,2000)") != std::string::npos, "fix4: selection script is capped in the page");
    }
    // ==================== [fix4] start page: switches are applied before the page is sent back ====================
    {
        using horeyeus::ui_fix4::act_applies_before_answer;
        CHECK(act_applies_before_answer({"cfg_home_show:tips:0"}), "fix4: hide tips is applied before the answer");
        CHECK(act_applies_before_answer({"cfg_home_show:card-news:0", "cfg_home_show:driftline:0"}), "fix4: several start-page switches qualify");
        CHECK(!act_applies_before_answer({}), "fix4: no messages, nothing to apply");
        CHECK(!act_applies_before_answer({"cfg_home_show:tips:0", "cfg_engine:ddg"}), "fix4: one other message keeps the old order");
        CHECK(!act_applies_before_answer({"clear-data:all"}) && !act_applies_before_answer({"cfg_beta:x=1"}), "fix4: other messages keep the old order");
        CHECK(!act_applies_before_answer({"cfg_home_show:" + std::string(100, 'a')}), "fix4: an over-long message does not qualify");
    }
    // ==================== [fix4] history page titles: memory only, bounded ====================
    {
        horeyeus::ui_fix4::HistoryTitles ht;
        ht.set("https://a.example/", "  Hello \n World\t");
        CHECK(ht.get("https://a.example/") == "Hello World", "fix4: title trimmed, white space collapsed");
        CHECK(ht.get("https://b.example/").empty(), "fix4: unknown address has no title");
        ht.set("https://a.example/", "Second");
        CHECK(ht.get("https://a.example/") == "Second" && ht.size() == 1, "fix4: a newer title replaces the old one");
        ht.set("https://a.example/", "   ");
        CHECK(ht.get("https://a.example/").empty() && ht.size() == 0, "fix4: an empty title removes the entry");
        ht.set("https://l.example/", std::string(500, 'x'));
        CHECK(ht.get("https://l.example/").size() == 200, "fix4: title capped at 200 characters");
        ht.set("", "t");
        ht.set(std::string(5000, 'u'), "t");
        CHECK(ht.size() == 1, "fix4: empty or over-long address is ignored");
        horeyeus::ui_fix4::HistoryTitles big;
        for (int i = 0; i < 5100; ++i) big.set("https://h.example/" + std::to_string(i), "t" + std::to_string(i));
        CHECK(big.size() == 5000, "fix4: at most 5000 titles");
        CHECK(big.get("https://h.example/0").empty() && big.get("https://h.example/99").empty() && big.get("https://h.example/100") == "t100" &&
              big.get("https://h.example/5099") == "t5099", "fix4: the oldest titles are dropped first");
        big.keep_only({"https://h.example/200", "https://h.example/300", "https://other.example/"});
        CHECK(big.size() == 2 && big.get("https://h.example/200") == "t200" && big.get("https://h.example/4000").empty(), "fix4: keep_only drops titles of removed history entries");
        big.keep_only({});
        CHECK(big.size() == 0, "fix4: clearing the history clears the titles");
        big.set("https://z.example/", "z");
        big.erase("https://z.example/");
        CHECK(big.size() == 0, "fix4: erase removes one title");
        horeyeus::HistoryEntry he{"https://a.example/", 5, "T"};
        CHECK(he.title == "T" && he.ts == 5, "fix4: HistoryEntry has a trailing title");
    }
    return 0;
}
