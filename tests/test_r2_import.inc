// Tests for round 2, unit "import" (Linux coder A): browser data import correctness, more browsers and profile
// names, the shared bookmarks-HTML helper, and the window-state logic. Included by tests/test_suite.cpp after the
// CHECK macro. Every path lives under horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/data_import.hpp"
#include "../src/window_state.hpp"
#include "../src/builtin_extra_pages.hpp"

namespace r2imp {

namespace di = horeyeus::data_import;

// Builds a SQLite file from a script. False when the runtime SQLite library is missing (the tests then skip).
static bool make_db(const fs::path& file, const std::string& sql) {
    const di::Sqlite& sq = di::Sqlite::api();
    if (!sq.ok() || !sq.exec) return false;
    di::Sqlite::sqlite3* conn = nullptr;
    if (sq.open_v2(file.string().c_str(), &conn, 0x2 | 0x4, nullptr) != di::Sqlite::kOk || !conn) return false;
    const int rc = sq.exec(conn, sql.c_str(), nullptr, nullptr, nullptr);
    sq.close(conn);
    return rc == di::Sqlite::kOk;
}

static void write_text(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

static std::string chromium_bookmarks_json() {
    return R"J({"roots":{"bookmark_bar":{"type":"folder","children":[
      {"type":"url","name":"Example","url":"https://example.com/a"},
      {"type":"url","name":"Same page again","url":"http://www.example.com/a/"},
      {"type":"url","name":"Script","url":"javascript:alert(1)"},
      {"type":"url","name":"Settings","url":"chrome://settings"},
      {"type":"url","name":"Files","url":"ftp://files.example.org/pub"},
      {"type":"folder","name":"Sub","children":[{"type":"url","name":"Deep","url":"https://deep.example.net/x"}]}]},
      "other":{"type":"folder","children":[]}}})J";
}

}  // namespace r2imp

static int r2_import_tests() {
    namespace di = horeyeus::data_import;
    using r2imp::make_db;
    using r2imp::write_text;
    const fs::path root = test_tmp_path("r2-import");
    fs::remove_all(root);
    fs::create_directories(root);
    const bool have_sqlite = di::Sqlite::api().ok() && di::Sqlite::api().exec != nullptr;

    // ---- link filter ----
    CHECK(di::is_importable_link("https://a.example/") && di::is_importable_link("HTTP://A.example/") &&
              di::is_importable_link("ftp://f.example/x") && di::is_importable_link("file:///home/u/a.html"),
          "import: http, https, ftp and file links are kept");
    for (const char* bad : {"javascript:alert(1)", "chrome://settings", "about:blank", "data:text/html,x", "place:sort=8", "https://", "",
                            "https://a.example/\nb", "vbscript:x", "chrome-extension://abc/x.html"})
        CHECK(!di::is_importable_link(bad), std::string("import: link rejected: ") + bad);
    CHECK(!di::is_importable_link("https://a.example/" + std::string(2100, 'a')), "import: an over-long link is rejected");
    CHECK(di::is_http_url("https://a.example") && di::is_http_url("HTTP://a.example") && !di::is_http_url("ftp://a.example") &&
              !di::is_http_url("chrome://x") && !di::is_http_url("http"),
          "import: history keeps http and https only");

    // ---- CSV headers: spaces, case, "website" and "user name" ----
    {
        const std::string csv = " Website , User Name ,PASSWORD \r\nhttps://a.example,alice,pw1\r\nhttps://b.example,bob,pw2\r\n";
        const auto rows = di::parse_passwords_csv(csv);
        CHECK(rows.size() == 2 && rows[0].host == "https://a.example" && rows[0].username == "alice" && rows[0].password == "pw1" &&
                  rows[1].username == "bob",
              "import csv: website / user name headers with spaces are understood");
        const auto b = di::parse_passwords_csv("\xEF\xBB\xBFname,url,username,password\nx,https://c.example,carol,pw3\n");
        CHECK(b.size() == 1 && b[0].host == "https://c.example", "import csv: BOM and plain headers still work");
        CHECK(di::parse_passwords_csv("title,note\nx,y\n").empty(), "import csv: no password column, nothing imported");
    }

    // ---- profile detection: names, flat Opera profile, snap Firefox, XDG, more browsers ----
#if defined(__linux__)
    {
        const fs::path home = root / "home";
        const fs::path xdg = root / "xdgcfg";
        // Chrome in an XDG config dir, with display names in Local State and a non-ANSI profile folder name.
        write_text(xdg / "google-chrome" / "Default" / "Bookmarks", "{}");
        write_text(xdg / "google-chrome" / "Profile 2" / "History", "x");
        write_text(xdg / "google-chrome" / "Local State",
                   R"({"profile":{"info_cache":{"Default":{"name":"Personal"},"Profile 2":{"name":"  Work\u0001  "}}}})");
        // Opera: the profile is the data directory itself.
        write_text(home / ".config" / "opera" / "Bookmarks", "{}");
        // More Chromium browsers.
        write_text(home / ".config" / "google-chrome-beta" / "Default" / "Bookmarks", "{}");
        write_text(home / ".config" / "thorium" / "Default" / "Bookmarks", "{}");
        write_text(home / "snap" / "chromium" / "common" / "chromium" / "Default" / "Bookmarks", "{}");
        // Chromium without Local State falls back to the folder name.
        write_text(home / ".config" / "chromium" / "Profile 7" / "Bookmarks", "{}");
        // Firefox in snap with a profiles.ini name, and one without.
        const fs::path ffroot = home / "snap" / "firefox" / "common" / ".mozilla" / "firefox";
        write_text(ffroot / "abcd1234.default-release" / "places.sqlite", "not a db");
        write_text(ffroot / "zzzz9999.old" / "places.sqlite", "not a db");
        write_text(ffroot / "profiles.ini",
                   "[Profile1]\nName=main\nIsRelative=1\nPath=abcd1234.default-release\n\n[General]\nStartWithLastProfile=1\n");
        // A folder with a non-ANSI name is read without throwing.
        const fs::path utf("Profile 9\xC3\xA9");
        write_text(home / ".config" / "vivaldi" / utf / "Bookmarks", "{}");
        write_text(home / ".config" / "vivaldi" / "Default" / "Bookmarks", "{}");

        di::SearchRoots sr;
        sr.homes = {home};
        sr.xdg_config = xdg;
        const auto ps = di::detect_profiles(sr);
        auto find = [&](const std::string& browser, const std::string& label) -> const di::SourceProfile* {
            for (const auto& p : ps)
                if (p.browser == browser && p.profile_label == label) return &p;
            return nullptr;
        };
        CHECK(find("Google Chrome", "Personal") && find("Google Chrome", "Personal")->has_bookmarks,
              "import detect: XDG_CONFIG_HOME Chrome profile shows its Local State name");
        const auto* work = find("Google Chrome", "Work");
        CHECK(work && work->has_history && !work->has_bookmarks, "import detect: a Local State name is trimmed and stripped of control characters");
        CHECK(find("Opera", "Default") && find("Opera", "Default")->dir == home / ".config" / "opera", "import detect: Opera's flat profile directory is found");
        CHECK(find("Google Chrome Beta", "Default") && find("Thorium", "Default"), "import detect: Chrome Beta and Thorium are found");
        CHECK(find("Chromium", "Default") && find("Chromium", "Profile 7"), "import detect: snap Chromium found, folder name is the fallback label");
        CHECK(find("Firefox", "main") && find("Firefox", "old") && !find("Firefox", "zzzz9999.old"),
              "import detect: snap Firefox found, profiles.ini names used, unnamed folder shown without its salt");
        CHECK(find("Vivaldi", "Default") && find("Vivaldi", "Profile 9\xC3\xA9"), "import detect: a non-ASCII profile folder name survives as UTF-8");
        size_t chrome_count = 0;
        for (const auto& p : ps) chrome_count += p.browser == "Google Chrome";
        CHECK(chrome_count == 2, "import detect: the same directory is not listed twice");
    }
#endif
    {
        // Firefox profile names: profiles.ini with relative and absolute Path, a folder with no entry, salt stripping,
        // and the "Profile Groups" database of newer Firefox (names for the "Profile N" folders).
        CHECK(di::strip_firefox_salt("2zwoKjc3.Profile 3") == "Profile 3" && di::strip_firefox_salt("abcd1234.default-release") == "default-release" &&
                  di::strip_firefox_salt("default") == "default" && di::strip_firefox_salt("short.name") == "short.name" &&
                  di::strip_firefox_salt("ab-d1234.x") == "ab-d1234.x" && di::strip_firefox_salt("abcd1234.") == "abcd1234.",
              "import firefox names: the random salt prefix is stripped, other names are untouched");
        CHECK(di::firefox_path_leaf("Profiles/abcd1234.main") == "abcd1234.main" && di::firefox_path_leaf("/opt/ff/zzzz9999.abs") == "zzzz9999.abs" &&
                  di::firefox_path_leaf("C:\\Users\\u\\ff\\wxyz5678.win\\") == "wxyz5678.win" && di::firefox_path_leaf("plain") == "plain",
              "import firefox names: relative, absolute and Windows paths reduce to the folder name");

#if defined(__linux__)
        const fs::path ffroot = root / "ffnames" / "firefox";
        for (const char* d : {"abcd1234.main", "zzzz9999.abs", "qqqq0000.Profile 2", "nnnn1111.noentry", "gggg2222.grp"})
            write_text(ffroot / d / "places.sqlite", "not a db");
        write_text(ffroot / "profiles.ini",
                   "[General]\nVersion=2\n\n[Profile0]\nName=Main one\nIsRelative=1\nPath=abcd1234.main\n\n"
                   "[Profile1]\r\nName=Absolute one\r\nIsRelative=0\r\nPath=" + (ffroot / "zzzz9999.abs").string() + "\r\n\n"
                   "[Install1234]\nDefault=abcd1234.main\nLocked=1\n");
        di::SearchRoots sr;
        sr.homes = {};
        sr.xdg_config = root / "ffnames";  // <xdg>/mozilla/firefox is the scanned folder, so mirror that layout
        fs::create_directories(root / "ffnames" / "mozilla");
        std::error_code mec;
        fs::remove_all(root / "ffnames" / "mozilla" / "firefox", mec);
        fs::copy(ffroot, root / "ffnames" / "mozilla" / "firefox", fs::copy_options::recursive, mec);
        const bool grouped = have_sqlite && make_db(root / "ffnames" / "mozilla" / "firefox" / "Profile Groups" / "0abc.sqlite",
                                                     "CREATE TABLE Profiles (id INTEGER NOT NULL, path TEXT NOT NULL UNIQUE, name TEXT NOT NULL, avatar TEXT, themeId TEXT);"
                                                     "INSERT INTO Profiles (id, path, name) VALUES (1, 'gggg2222.grp', 'Grouped name'), (2, 'qqqq0000.Profile 2', 'Work');");
        const auto ps = di::detect_profiles(sr);
        auto has = [&](const std::string& label) {
            for (const auto& p : ps)
                if (p.browser == "Firefox" && p.profile_label == label) return true;
            return false;
        };
        CHECK(has("Main one") && has("Absolute one"), "import firefox names: profiles.ini names with relative and absolute Path are used");
        CHECK(has("noentry"), "import firefox names: a folder without an ini entry shows its name without the salt");
        if (grouped) CHECK(has("Grouped name") && has("Work") && !has("Profile 2"), "import firefox names: the Profile Groups database supplies names");
        else CHECK(has("grp") && has("Profile 2"), "import firefox names: without a group database the salt-free folder name is used");
#endif
    }
    {
        // Every browser detect can return is in the known list the import page shows.
        for (const char* n : {"Google Chrome Beta", "Opera GX", "Thorium", "Arc"}) {
            bool in = false;
            for (const auto& k : horeyeus::import_known_browsers()) in = in || k == n;
            CHECK(in, std::string("import page: known browser ") + n);
        }
    }

    // ---- window state ----
    {
        namespace ws = horeyeus::window_state;
        const ws::WindowState a{120, 80, 1280, 800, false};
        const auto back = ws::parse(ws::serialize(a));
        CHECK(back && *back == a, "window state: serialize and parse round-trip");
        const ws::WindowState neg{-50, -20, 900, 700, true};
        CHECK(ws::parse(ws::serialize(neg)) && *ws::parse(ws::serialize(neg)) == neg, "window state: negative positions and maximized survive");
        CHECK(!ws::parse("x=0\ny=0\nw=399\nh=300\n") && !ws::parse("x=0\ny=0\nw=400\nh=299\n") && ws::parse("w=400\nh=300\n"),
              "window state: sizes below 400x300 are rejected, the minimum is accepted, x and y may be missing");
        for (const char* bad : {"", "garbage", "w=abc\nh=500\n", "w=800\n", "h=600\n", "w=800\nh=600\nx=zz\n", "w=99999999\nh=600\n", "w=-800\nh=600\n", "w=800\nh=600\ny=\n"})
            CHECK(!ws::parse(bad), std::string("window state: rejected: ") + bad);
        CHECK(!ws::parse(std::string(5000, 'a')), "window state: an oversized file is rejected");
        const auto crlf = ws::parse("x=1\r\ny=2\r\nw=800\r\nh=600\r\nmaximized=1\r\nfuture=7\r\n");
        CHECK(crlf && crlf->x == 1 && crlf->y == 2 && crlf->maximized, "window state: CRLF and unknown keys are fine");
        const ws::Rect mon{0, 0, 1920, 1080};
        CHECK(ws::clamp_to_monitor({100, 100, 800, 600, false}, mon) == ws::WindowState({100, 100, 800, 600, false}), "window state: a window that fits stays");
        const auto off = ws::clamp_to_monitor({5000, 4000, 800, 600, false}, mon);
        CHECK(off.x == 1120 && off.y == 480, "window state: a window off to the bottom right is pulled back inside");
        const auto neg2 = ws::clamp_to_monitor({-900, -700, 800, 600, false}, mon);
        CHECK(neg2.x == 0 && neg2.y == 0, "window state: a window off to the top left is pulled back inside");
        const auto big = ws::clamp_to_monitor({0, 0, 4000, 3000, true}, mon);
        CHECK(big.w == 1920 && big.h == 1080 && big.maximized, "window state: a window larger than the monitor is cut to it");
        const ws::Rect second{1920, 0, 1280, 720};
        const auto on2 = ws::clamp_to_monitor({1800, 10, 800, 600, false}, second);
        CHECK(on2.x == 1920 && on2.y == 10, "window state: clamping respects a monitor that does not start at 0,0");
        const auto tiny = ws::clamp_to_monitor({0, 0, 800, 600, false}, {10, 10, 300, 200});
        CHECK(tiny.w == 400 && tiny.h == 300 && tiny.x == 10 && tiny.y == 10, "window state: a monitor below the minimum keeps the minimum size at its corner");
        CHECK(ws::clamp_to_monitor({7, 7, 800, 600, false}, {0, 0, 0, 0}) == ws::WindowState({7, 7, 800, 600, false}), "window state: an unknown monitor changes nothing");
        // The file: written 0600 into the data root, read back, small sizes never written.
        const fs::path dir = root / "wsroot";
        CHECK(!ws::load(dir.string()), "window state: no file, no state");
        CHECK(ws::save(dir.string(), a) && fs::exists(dir / "window-state.ini"), "window state: saved into the data root");
        const auto loaded = ws::load(dir.string());
        CHECK(loaded && *loaded == a, "window state: loaded back");
#if !defined(_WIN32)
        CHECK((fs::status(dir / "window-state.ini").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "window state: the file is private (0600)");
#endif
        CHECK(!ws::save(dir.string(), {0, 0, 100, 100, false}), "window state: a size below the minimum is not saved");
        const auto still = ws::load(dir.string());
        CHECK(still && *still == a, "window state: the earlier file is untouched");
        write_text(dir / "window-state.ini", "w=10\nh=10\n");
        CHECK(!ws::load(dir.string()), "window state: a corrupt file loads as nothing");
    }

    // ---- readers on real SQLite fixtures ----
    if (have_sqlite) {
        // Firefox: a bookmark that was never visited must not become history.
        const fs::path ffdir = root / "ff";
        fs::create_directories(ffdir);
        CHECK(make_db(ffdir / "places.sqlite",
                      "CREATE TABLE moz_places(id INTEGER PRIMARY KEY, url TEXT, title TEXT, hidden INTEGER DEFAULT 0, last_visit_date INTEGER);"
                      "CREATE TABLE moz_bookmarks(id INTEGER PRIMARY KEY, type INTEGER, fk INTEGER, title TEXT, parent INTEGER, guid TEXT);"
                      "INSERT INTO moz_places VALUES(1,'https://old.example/',NULL,0,1000);"
                      "INSERT INTO moz_places VALUES(2,'https://new.example/',NULL,0,3000);"
                      "INSERT INTO moz_places VALUES(3,'https://never.example/',NULL,0,NULL);"
                      "INSERT INTO moz_places VALUES(4,'https://hidden.example/',NULL,1,2000);"
                      "INSERT INTO moz_places VALUES(5,'place:sort=8',NULL,0,2500);"
                      "INSERT INTO moz_places VALUES(6,'ftp://ftp.example/',NULL,0,2600);"
                      "INSERT INTO moz_places VALUES(7,'about:reader?url=x',NULL,0,2700);"
                      "INSERT INTO moz_places VALUES(8,'http://mid.example/',NULL,0,2000);"
                      "INSERT INTO moz_places VALUES(9,'javascript:void(0)',NULL,0,2800);"
                      "INSERT INTO moz_bookmarks VALUES(1,1,3,'Never visited',20,'g1');"
                      "INSERT INTO moz_bookmarks VALUES(2,1,2,'New',20,'g2');"
                      "INSERT INTO moz_bookmarks VALUES(3,1,5,'Query',20,'g3');"
                      "INSERT INTO moz_bookmarks VALUES(4,2,NULL,'a folder',20,'g4');"
                      // Firefox keeps every tag as a folder under the tags root; a tagged page has one entry per tag there.
                      "INSERT INTO moz_bookmarks VALUES(10,2,NULL,'',1,'tags________');"
                      "INSERT INTO moz_bookmarks VALUES(11,2,NULL,'news',10,'t1');"
                      "INSERT INTO moz_bookmarks VALUES(12,1,2,NULL,11,'t2');"),
              "import fixture: firefox db built");
        std::string err;
        const auto fh = di::read_firefox_history(ffdir, &err);
        CHECK(err.empty() && fh.size() == 3 && fh[0] == "https://old.example/" && fh[1] == "http://mid.example/" && fh[2] == "https://new.example/",
              "import firefox history: visited http(s) only, oldest first, never-visited bookmark excluded");
        const auto fb = di::read_firefox_bookmarks(ffdir, &err);
        CHECK(err.empty() && fb.size() == 2, "import firefox bookmarks: place: queries, folders and tag entries are not bookmarks");

        // Chromium: hidden rows, other schemes, never visited, and the cap.
        const fs::path crdir = root / "cr";
        fs::create_directories(crdir);
        CHECK(make_db(crdir / "History",
                      "CREATE TABLE urls(id INTEGER PRIMARY KEY, url TEXT, title TEXT, last_visit_time INTEGER, hidden INTEGER DEFAULT 0);"
                      "INSERT INTO urls VALUES(1,'https://b.example/','',200,0);"
                      "INSERT INTO urls VALUES(2,'https://a.example/','',100,0);"
                      "INSERT INTO urls VALUES(3,'https://frame.example/','',150,1);"
                      "INSERT INTO urls VALUES(4,'chrome://settings/','',300,0);"
                      "INSERT INTO urls VALUES(5,'file:///home/u/x.html','',310,0);"
                      "INSERT INTO urls VALUES(6,'ftp://f.example/','',320,0);"
                      "INSERT INTO urls VALUES(7,'https://zero.example/','',0,0);"
                      "INSERT INTO urls VALUES(8,'javascript:alert(1)','',330,0);"
                      "INSERT INTO urls VALUES(9,'http://c.example/','',400,0);"),
              "import fixture: chromium history db built");
        const auto ch = di::read_chromium_history(crdir, &err);
        CHECK(err.empty() && ch.size() == 3 && ch[0] == "https://a.example/" && ch[1] == "https://b.example/" && ch[2] == "http://c.example/",
              "import chromium history: http(s) only, no hidden or never-visited rows, oldest first");

        const fs::path bigdir = root / "big";
        fs::create_directories(bigdir);
        CHECK(make_db(bigdir / "History",
                      "CREATE TABLE urls(id INTEGER PRIMARY KEY, url TEXT, title TEXT, last_visit_time INTEGER, hidden INTEGER DEFAULT 0);"
                      "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<50010) "
                      "INSERT INTO urls SELECT i, 'https://h' || i || '.example/', '', i, 0 FROM n;"),
              "import fixture: big history db built");
        const auto big = di::read_chromium_history(bigdir, &err);
        CHECK(err.empty() && big.size() == di::kMaxImportedHistory && big.front() == "https://h11.example/" && big.back() == "https://h50010.example/",
              "import chromium history: capped to the newest 50,000, oldest of those first");

        // Failures are reported, not swallowed.
        std::string e1;
        CHECK(!di::with_query(root / "missing.sqlite", "SELECT 1", [](di::Sqlite::sqlite3_stmt*) {}, &e1) && !e1.empty(), "import: a missing database reports why");
        write_text(root / "junk" / "places.sqlite", "this is not a sqlite file at all, just text padding.....................................");
        std::string e2;
        const auto jh = di::read_firefox_history(root / "junk", &e2);
        CHECK(jh.empty() && !e2.empty(), "import: a corrupt database reports an error and returns nothing");
        std::string e3;
        di::with_query(ffdir / "places.sqlite", "SELECT nope FROM nowhere", [](di::Sqlite::sqlite3_stmt*) {}, &e3);
        CHECK(!e3.empty(), "import: a query that does not fit the schema reports an error");

        // apply_import end to end: a Firefox profile with a corrupt DB says so instead of "Imported 0".
        horeyeus::BookmarkManager bm;
        bm.init((root / "bm-junk").string());
        horeyeus::PrivacyManager pm;
        pm.init_directories((root / "priv-junk").string());
        di::SourceProfile bad;
        bad.family = di::Family::Firefox;
        bad.browser = "Firefox";
        bad.profile_label = "junk";
        bad.dir = root / "junk";
        bad.has_bookmarks = bad.has_history = true;
        const di::ImportResult rbad = di::apply_import(bad, true, true, false, bm, pm, nullptr);
        CHECK(!rbad.error.empty() && rbad.error.find("could not be read") != std::string::npos && rbad.bookmarks == 0 && rbad.history == 0,
              "import apply: unreadable databases give a real error text");
        CHECK(di::summarize(rbad) == rbad.error, "import apply: summarize shows the error");
    } else {
        std::cerr << "[skip] import tests that need libsqlite3\n";
    }

    // ---- Chromium bookmarks: scheme filter, folder, duplicates, unreadable file ----
    {
        const fs::path prof = root / "chromeprof";
        write_text(prof / "Bookmarks", r2imp::chromium_bookmarks_json());
        horeyeus::BookmarkManager bm;
        bm.init((root / "bm-a").string());
        horeyeus::PrivacyManager pm;
        pm.init_directories((root / "priv-a").string());
        di::SourceProfile sp;
        sp.family = di::Family::Chromium;
        sp.browser = "Google Chrome";
        sp.profile_label = "Default";
        sp.dir = prof;
        sp.has_bookmarks = true;
        const di::ImportResult r1 = di::apply_import(sp, true, false, false, bm, pm, nullptr);
        CHECK(r1.error.empty() && r1.bookmarks == 3 && r1.bookmarks_duplicates == 1 && r1.bookmarks_skipped == 2,
              "import chromium: only http/https/ftp/file links, an equivalent link counts as a duplicate, not an import");
        CHECK(r1.folder == "Imported from Google Chrome" && bm.page_bookmarks().size() == 3, "import chromium: result carries the folder");
        for (const auto& b : bm.page_bookmarks())
            CHECK(b.folder == "Imported from Google Chrome" && b.url.rfind("javascript:", 0) != 0 && b.url.rfind("chrome:", 0) != 0,
                  "import chromium: every imported bookmark is in the browser's folder");
        const di::ImportResult r2 = di::apply_import(sp, true, false, false, bm, pm, nullptr);
        CHECK(r2.error.empty() && r2.bookmarks == 0 && r2.bookmarks_duplicates == 4 && bm.page_bookmarks().size() == 3,
              "import chromium: importing again adds nothing and counts the duplicates");
        CHECK(di::summarize(r1).find("3 bookmarks") != std::string::npos && di::summarize(r1).find("Imported from Google Chrome") != std::string::npos &&
                  di::summarize(r1).find("1 already saved") != std::string::npos,
              "import summary mentions folder and duplicates");

        // An existing bookmark keeps its title and folder (updates are not imports).
        horeyeus::BookmarkManager bm2;
        bm2.init((root / "bm-b").string());
        bm2.add_or_update_page("https://example.com/a", "My own title");
        const di::ImportResult r3 = di::apply_import(sp, true, false, false, bm2, pm, nullptr);
        CHECK(r3.bookmarks == 2 && r3.bookmarks_duplicates == 2, "import chromium: a known link is a duplicate");
        bool kept = false;
        for (const auto& b : bm2.page_bookmarks())
            if (b.url == "https://example.com/a") kept = b.title == "My own title" && b.folder.empty();
        CHECK(kept, "import chromium: an existing bookmark keeps its title and folder");

        // A Bookmarks file that is not valid JSON, or cannot be read, is an error.
        const fs::path badprof = root / "badprof";
        write_text(badprof / "Bookmarks", "{ this is not json");
        di::SourceProfile sb = sp;
        sb.dir = badprof;
        horeyeus::BookmarkManager bm3;
        bm3.init((root / "bm-c").string());
        const di::ImportResult rb = di::apply_import(sb, true, false, false, bm3, pm, nullptr);
        CHECK(!rb.error.empty() && rb.error.find("Bookmarks") != std::string::npos && rb.bookmarks == 0, "import chromium: a broken Bookmarks file reports an error");
        // A directory named Bookmarks cannot be read either.
        const fs::path dirprof = root / "dirprof";
        fs::create_directories(dirprof / "Bookmarks");
        sb.dir = dirprof;
        std::string derr;
        di::read_chromium_bookmarks(dirprof, &derr);
        CHECK(!derr.empty(), "import chromium: an unreadable Bookmarks entry reports an error");
    }

    // ---- shared bookmarks HTML helper ----
    {
        horeyeus::BookmarkManager bm;
        bm.init((root / "bm-html").string());
        const std::string html =
            "<!DOCTYPE NETSCAPE-Bookmark-file-1><DL><p>"
            "<DT><A HREF=\"https://one.example/\">One</A>"
            "<DT><A HREF=\"https://two.example/\">Two</A>"
            "<DT><A HREF=\"javascript:alert(1)\">Bad</A>"
            "<DT><A HREF=\"http://www.one.example\">One again</A></DL>";
        const std::string t1 = di::apply_bookmarks_html(html, bm);
        CHECK(t1 == "Imported 2 bookmarks, 1 duplicate skipped", "import html: result line is \"" + t1 + "\"");
        CHECK(bm.page_bookmarks().size() == 2 && bm.page_bookmarks()[0].folder == "Imported", "import html: links land in the folder Imported");
        const std::string t2 = di::apply_bookmarks_html(html, bm);
        CHECK(t2 == "Imported 0 bookmarks, 3 duplicates skipped", "import html: a second run is all duplicates: " + t2);
        CHECK(di::apply_bookmarks_html("nothing here", bm).find("No bookmarks found") == 0, "import html: no links gives an error text");
        CHECK(di::apply_bookmarks_html(std::string(9 * 1024 * 1024, 'x'), bm).find("8 MB") != std::string::npos, "import html: an over-large file is refused");
    }

    // ---- import page ----
    {
        horeyeus::UserConfig cfg;
        cfg.bridge_token = "tok";
        const std::string with = horeyeus::build_import_page_html({}, cfg, true, true);
        const std::string without = horeyeus::build_import_page_html({}, cfg, false, false);
        CHECK(with.find("alert(") == std::string::npos && without.find("alert(") == std::string::npos, "import page: no alert() dialogs");
        CHECK(with.find("window.__importDone=function(t){") != std::string::npos && with.find("Importing") != std::string::npos,
              "import page: shows a pending state and exposes __importDone");
        // The shared stylesheet has a selector for password inputs; the page text and script are what matter.
        const std::string wbody = with.substr(with.find("</style>")), nbody = without.substr(without.find("</style>"));
        CHECK(wbody.find("assword") != std::string::npos && nbody.find("assword") == std::string::npos && nbody.find("CSV") == std::string::npos,
              "import page: no password wording when there is no vault");
        CHECK(with.find("from=setup") != std::string::npos && with.find("perow://onboarding/?step=look") != std::string::npos,
              "import page: a Continue setup link for ?from=setup");
        const std::string st = horeyeus::build_import_page_html({}, cfg, true, true, "Imported 3 <b>bookmarks</b>");
        CHECK(st.find("Imported 3 &lt;b&gt;bookmarks&lt;/b&gt;") != std::string::npos && st.find("Imported 3 <b>") == std::string::npos,
              "import page: the status text is shown escaped");
    }

    // ---- a query string on the import and setup pages (Linux routing: the scheme handler cuts at ? and #, the
    // source check is a prefix check, and perow://act/ gives the page back its full URL) ----
    {
        const auto act = horeyeus::page_actions::parse_act(
            "perow://act/?t=tok&m=import_run%3A0%26bh&n=x&back=perow%3A%2F%2Fimport%2F%3Ffrom%3Dsetup", "tok");
        CHECK(act.ok && act.back == "perow://import/?from=setup" && act.back.rfind("perow://import", 0) == 0,
              "import act: the page URL with ?from=setup comes back whole and still passes the import source check");
        const auto act2 = horeyeus::page_actions::parse_act("perow://act/?t=tok&m=x&back=perow%3A%2F%2Fonboarding%2F%3Fstep%3Dlook", "tok");
        CHECK(act2.ok && act2.back == "perow://onboarding/?step=look", "onboarding act: ?step=look is kept");
        horeyeus::UserConfig cfg;
        const std::string imp = horeyeus::build_import_page_html({}, cfg, true, true);
        CHECK(imp.find("new URLSearchParams") == std::string::npos && imp.find("location.search") != std::string::npos,
              "import page reads ?from=setup from location.search");
        CHECK(imp.find("location.search||window.__pageQuery||''") != std::string::npos && imp.find("test(pageQuery())") != std::string::npos,
              "import page: falls back to window.__pageQuery where location.search is empty (Windows loads pages from a string)");
    }
    return 0;
}
