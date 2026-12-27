// Tests for the downloads page (download_rows.hpp and the download functions of builtin_extra_pages.hpp): two lines per row,
// one button plus "More", running downloads on top. Included by tests/test_suite.cpp after the CHECK macro. Pure strings only.
#include "../src/builtin_extra_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"

static size_t b2_11_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int run_b2_11_tests() {
    namespace hy = horeyeus;
    namespace dr = horeyeus::download_rows;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto item = [](uint64_t id, const std::string& name, const std::string& url, const std::string& path, const std::string& status,
                   double progress, uint64_t bytes) {
        return hy::DownloadItemInfo{id, name, url, path, status, progress, bytes};
    };
    hy::UserConfig cfg;
    cfg.bridge_token = "tokb211";

    // ---- the site and the address without a user name ----
    {
        CHECK(dr::site_of("https://www.example.org/a/b?c=1") == "example.org", "b2-11: www. is left out");
        CHECK(dr::site_of("http://files.example.org:8080/x") == "files.example.org", "b2-11: the port is left out");
        CHECK(dr::site_of("https://bob:s3cret@www.example.org/x") == "example.org", "b2-11: user name and password are left out");
        CHECK(dr::site_of("blob:https://www.example.org/1234-5678") == "example.org", "b2-11: a blob address names its page's site");
        CHECK(dr::site_of("blob:null/1234").empty() && dr::site_of("").empty() && dr::site_of("data:text/plain,hi").empty(),
              "b2-11: no site, empty text");
        CHECK(dr::without_user("https://bob:s3cret@example.org/x?y=1") == "https://example.org/x?y=1", "b2-11: address without user");
        CHECK(dr::without_user("https://example.org/a@b?c=@d") == "https://example.org/a@b?c=@d", "b2-11: an @ in path or query stays");
        CHECK(dr::without_user("").empty() && dr::without_user("data:text/plain,a@b") == "data:text/plain,a@b", "b2-11: other addresses stay");
    }

    // ---- what a file may do ----
    {
        for (const char* e : {"desktop", "sh", "run", "bin", "appimage", "jar", "exe", "bat", "cmd", "com", "scr", "ps1", "command"}) {
            CHECK(dr::open_kind(std::string("a.") + e) == dr::OpenKind::Refused, std::string("b2-11: the browser refuses .") + e);
        }
        for (const char* n : {"SETUP.EXE", "x.AppImage", "a.tar.sh", "A.Command"})
            CHECK(dr::open_kind(n) == dr::OpenKind::Refused, std::string("b2-11: refused: ") + n);
        for (const char* n : {"p.deb", "p.rpm", "s.py", "S.PY", "P.Deb"}) CHECK(dr::open_kind(n) == dr::OpenKind::Ask, std::string("b2-11: asks first: ") + n);
        for (const char* n : {"a.zip", "a.sh.txt", "photo.png", "README", "sh", "a.", "", "my.shx"})
            CHECK(dr::open_kind(n) == dr::OpenKind::Link, std::string("b2-11: opens from the name: '") + n + "'");
        CHECK(dr::open_kind(item(1, "download", "", "/d/real.sh", "completed", 1.0, 1)) == dr::OpenKind::Refused,
              "b2-11: the file on disk counts too");
        CHECK(dr::open_kind(item(1, "tool.deb", "", "", "completed", 1.0, 1)) == dr::OpenKind::Ask, "b2-11: without a path the name counts");
    }

    // ---- the second line ----
    {
        CHECK(dr::state_text(hy::download_state("failed: network down")) == "Failed: network down" &&
                  dr::state_text(hy::download_state("failed")) == "Failed" && dr::state_text(hy::download_state("canceled")) == "Cancelled" &&
                  dr::state_text(hy::download_state("completed")).empty() && dr::state_text(hy::download_state("downloading")).empty(),
              "b2-11: state words");
        const std::string url = "https://www.example.org/f";
        hy::DownloadLive live;
        live.total = 18874368;
        live.speed = 1205000;
        auto run = item(1, "a.zip", url, "/d/a.zip", "downloading", 0.23, 4404019);
        CHECK(dr::second_line(run, &live) == "4.2 MB of 18 MB, 1.1 MB/s, about 12 s left", "b2-11: running with numbers");
        CHECK(dr::second_line(run) == "4.2 MB, from example.org", "b2-11: running without numbers");
        hy::DownloadLive nothing;
        CHECK(dr::second_line(run, &nothing) == "4.2 MB, from example.org", "b2-11: running, numbers empty");
        run.bytes = 0;
        CHECK(dr::second_line(run) == "Starting, from example.org" && dr::second_line(run, &live) == "Starting, from example.org",
              "b2-11: nothing received yet");
        run.url.clear();
        CHECK(dr::second_line(run) == "Starting", "b2-11: no site, no 'from'");
        CHECK(dr::second_line(item(2, "a.zip", "https://files.example.org/a/holiday.zip", "/d/a.zip", "completed", 1.0, 18874368), &live) ==
                  "18 MB, from files.example.org",
              "b2-11: a finished file");
        CHECK(dr::second_line(item(3, "p.deb", url, "/d/p.deb", "completed", 1.0, 3145728)) ==
                  "3 MB, from example.org. This file can run programs on your computer. Open only if you trust the site.",
              "b2-11: a file that can run programs");
        CHECK(dr::second_line(item(4, "s.sh", "https://example.net/s.sh", "/d/s.sh", "completed", 1.0, 2048)) ==
                  "2 KB, from example.net. A program. Open it from the folder if you trust the site.",
              "b2-11: a program the browser does not open");
        CHECK(dr::second_line(item(5, "r.pdf", url, "/d/r.pdf", "failed: network down", 0.1, 10), &live) == "From example.org", "b2-11: failed");
        CHECK(dr::second_line(item(6, "b.iso", url, "", "canceled", 0.0, 0)) == "From example.org", "b2-11: cancelled");
        CHECK(dr::second_line(item(7, "b.iso", "", "", "canceled", 0.0, 0)).empty(), "b2-11: cancelled without a site");
    }

    // ---- rows ----
    const std::vector<hy::DownloadItemInfo> all = {
        item(1, "holiday photos.zip", "https://files.example.org/a/b/c/holiday.zip?token=abc", "/srv/files/holiday photos.zip", "completed", 1.0, 18874368),
        item(2, "report.pdf", "https://www.example.com/report.pdf", "/srv/files/report.pdf", "failed: network down", 0.5, 1024),
        item(3, "big.iso", "https://example.net/big.iso", "", "canceled", 0.0, 0),
        item(4, "setup.sh", "https://example.net/setup.sh", "/srv/files/setup.sh", "completed", 1.0, 2048),
        item(5, "tool.deb", "https://example.net/tool.deb", "/srv/files/tool.deb", "completed", 1.0, 2048),
        item(6, "movie.mkv", "https://example.net/movie.mkv", "/srv/files/movie.mkv", "downloading", 0.23, 4404019),
    };
    {
        for (const auto& d : all) {
            const std::string r = hy::build_download_row_html(d);
            const bool running = d.status == "downloading", cancelled = d.status == "canceled";
            const std::string before_more = r.substr(0, r.find("<details"));
            CHECK(b2_11_count(before_more, "<button") == (cancelled ? 0u : 1u), "b2-11: at most one button besides More: " + d.filename);
            CHECK(has(r, "<details class=\"dl-more\">") == !running, "b2-11: only a running row has no More: " + d.filename);
            CHECK(has(r, "class=\"pbar\"") == running && has(r, "role=\"progressbar\"") == running, "b2-11: only a running row has a bar: " + d.filename);
            CHECK(has(r, "class=\"row dl-row\" data-dl ") && has(r, "data-js=\"1\"") && !has(r, "Path:"), "b2-11: row markup: " + d.filename);
            CHECK(!has(r, ">" + d.url + "<") && (d.dest_path.empty() || !has(r, "<code>")), "b2-11: no address or path in the row: " + d.filename);
        }
        const std::string zip = hy::build_download_row_html(all[0]);
        CHECK(has(zip, "<a class=\"dl-name\" href=\"#\" data-act=\"open\" data-id=\"1\" aria-label=\"Open holiday photos.zip\" title=\"holiday photos.zip\">holiday photos.zip</a>"),
              "b2-11: the name of a finished file is a link");
        CHECK(has(zip, ">18 MB, from files.example.org</div>") && has(zip, "data-act=\"show\"") && has(zip, "aria-label=\"More for holiday photos.zip\">More</summary>"),
              "b2-11: the second line, Show in folder and More");
        CHECK(has(zip, ">Open</button>") && has(zip, ">Copy link</button>") && has(zip, "data-path=\"/srv/files/holiday photos.zip\">Copy path</button>"),
              "b2-11: Open, Copy link and Copy path are under More");
        CHECK(has(zip, "data-q=\"holiday photos.zip\nfiles.example.org\nhttps://files.example.org/a/b/c/holiday.zip?token=abc\n/srv/files/holiday photos.zip\""),
              "b2-11: the search covers name, site, address and path");

        const std::string bad = hy::build_download_row_html(all[1]);
        CHECK(has(bad, "<span class=\"dl-bad\">Failed: network down</span> <span class=\"dl-from\">From example.com</span>") &&
                  has(bad, "class=\"btn btn-sm\" data-act=\"retry\" data-id=\"2\">Try again</button>") && has(bad, ">Copy link</button>") &&
                  !has(bad, "Copy path") && !has(bad, ">Open</button>") && !has(bad, "<a "),
              "b2-11: a failed row");
        const std::string can = hy::build_download_row_html(all[2]);
        CHECK(has(can, "<span>Cancelled</span> <span class=\"dl-from\">From example.net</span>") && has(can, ">Copy link</button>") && !has(can, "Try again") &&
                  !has(can, "Copy path"),
              "b2-11: a cancelled row");
        const std::string sh = hy::build_download_row_html(all[3]);
        CHECK(!has(sh, "data-act=\"open\"") && !has(sh, "data-act=\"open-check\"") && !has(sh, "<a ") && has(sh, "A program. Open it from the folder") &&
                  has(sh, "Show in folder") && has(sh, ">Copy link</button>") && has(sh, ">Copy path</button>"),
              "b2-11: a program the browser refuses has no Open and no link");
        const std::string deb = hy::build_download_row_html(all[4]);
        CHECK(!has(deb, "<a ") && has(deb, "data-act=\"open-check\" data-id=\"5\">Open</button>") && has(deb, ">Open anyway</button>") &&
                  deb.find("data-act=\"open-check\"") > deb.find("<details"),
              "b2-11: a file that can run programs keeps the two steps under More");
        const std::string mkv = hy::build_download_row_html(all[5]);
        CHECK(has(mkv, "class=\"btn btn-sm btn-del\" data-act=\"cancel\" data-id=\"6\">Cancel</button>") && has(mkv, "aria-valuenow=\"23\"") &&
                  has(mkv, "aria-label=\"Progress of movie.mkv\"") && has(mkv, "width:23%") && !has(mkv, "<a "),
              "b2-11: a running row");
        const std::string unknown = hy::build_download_row_html(item(9, "x.bin", "https://example.net/x", "/d/x.bin", "downloading", 0.0, 500));
        CHECK(!has(unknown, "aria-valuenow") && has(unknown, "width:0%") && has(unknown, "role=\"progressbar\""), "b2-11: total not known");
    }

    // ---- the page: groups and header ----
    {
        const std::string page = hy::build_downloads_page_html(all, cfg, "/srv/files");
        const size_t run_head = page.find(">Downloading</h3>"), done_head = page.find(">Finished</h3>");
        CHECK(run_head != std::string::npos && done_head != std::string::npos && run_head < page.find("data-id=\"6\"") && page.find("data-id=\"6\"") < done_head &&
                  done_head < page.find("data-id=\"5\"") && page.find("data-id=\"5\"") < page.find("data-id=\"1\""),
              "b2-11: running on top, then the others, newest first");
        CHECK(has(page, "<div data-dl-group=\"running\"><h3") && has(page, "<div data-dl-group=\"finished\"><h3"), "b2-11: both groups are shown");
        CHECK(has(page, "id=\"dl-clear\" title=\"Your files stay on the computer.\" onclick=\"dlClear()\">Clear list</button>") && !has(page, "Clear finished"),
              "b2-11: Clear list with its hint");
        CHECK(has(page, "href=\"perow://settings/?tab=general#downloads\""), "b2-11: Settings leads to the downloads card");
        CHECK(has(page, "<div class=\"toast\" id=\"dl-toast\" role=\"status\" aria-live=\"polite\" hidden></div>") &&
                  has(page, "List cleared. Your files stay on the computer.") && has(page, "post('dl_clear_done:')"),
              "b2-11: the message after clearing");
        const auto& live = hy::page_actions::live_page_messages();
        CHECK(std::find(live.begin(), live.end(), "dl_clear_done:") != live.end(), "b2-11: clearing does not reload the page");

        const std::vector<hy::DownloadItemInfo> only_done{all[0]}, only_run{all[5]};
        const std::string done = hy::build_downloads_page_html(only_done, cfg), run = hy::build_downloads_page_html(only_run, cfg),
                          none = hy::build_downloads_page_html({}, cfg);
        CHECK(has(done, "data-dl-group=\"running\" hidden>") && has(done, "data-dl-group=\"finished\"><h3") && has(done, "onclick=\"dlClear()\">Clear list"),
              "b2-11: only finished downloads");
        CHECK(has(run, "data-dl-group=\"running\"><h3") && has(run, "data-dl-group=\"finished\" hidden>") && has(run, "onclick=\"dlClear()\" disabled>Clear list"),
              "b2-11: only running downloads, nothing to clear");
        CHECK(has(none, "data-dl-group=\"running\" hidden>") && has(none, "data-dl-group=\"finished\" hidden>") && has(none, "disabled>Clear list") &&
                  has(none, "No downloads yet"),
              "b2-11: an empty list");
    }

    // ---- no user name or password anywhere; hostile names ----
    {
        const std::vector<hy::DownloadItemInfo> hostile = {
            item(1, "<b>.zip", "https://bob:s3cret@files.example.org/x.zip", "/d/<b>.zip", "completed", 1.0, 10),
            item(2, "<b>.iso", "blob:https://bob:s3cret@files.example.org/uuid", "", "downloading", 0.5, 10),
            item(3, "<b>.pdf", "https://bob:s3cret@files.example.org/x.pdf", "", "failed: <b>", 0.5, 10),
        };
        const std::string page = hy::build_downloads_page_html(hostile, cfg), json = hy::build_downloads_rows_json(hostile),
                          js = hy::build_downloads_update_js(hostile);
        for (const std::string* text : {&page, &json, &js}) CHECK(!has(*text, "s3cret") && !has(*text, "bob:"), "b2-11: no user name or password");
        CHECK(!has(page, "<b>") && has(page, "title=\"&lt;b&gt;.zip\"") && has(page, "aria-label=\"Open &lt;b&gt;.zip\"") &&
                  has(page, "Failed: &lt;b&gt;"),
              "b2-11: names and reasons are escaped in the page");
        CHECK(!has(json, "<b>") && has(json, "\"name\":\"\\u003cb\\u003e.zip\""), "b2-11: and in the script data");
    }

    // ---- the data for the script ----
    {
        hy::DownloadLiveMap live;
        live[6].total = 18874368;
        live[6].speed = 1205000;
        const std::string json = hy::build_downloads_rows_json(all, &live);
        for (const char* key : {"id", "name", "url", "path", "status", "reason", "pct", "bytes", "runnable", "total", "speed", "site", "open", "lead", "line2", "q"})
            CHECK(has(json, std::string("\"") + key + "\":"), std::string("b2-11: json key ") + key);
        CHECK(has(json, "\"open\":\"link\"") && has(json, "\"open\":\"ask\"") && has(json, "\"open\":\"refused\""), "b2-11: what may be opened");
        CHECK(has(json, "\"line2\":\"4.2 MB of 18 MB, 1.1 MB/s, about 12 s left\"") && has(json, "\"lead\":\"Failed: network down\",\"line2\":\"From example.com\""),
              "b2-11: the texts come with the data");
    }

    // ---- script and C++ rows say the same ----
    {
        const std::string page = hy::build_downloads_page_html(all, cfg);
        const size_t from = page.find("var DL_ROWS");
        const std::string script = page.substr(from, page.find("</script>", from) - from);
        std::string rows;
        for (const auto& d : all) rows += hy::build_download_row_html(d);
        for (const char* t : {"Cancel", "Show in folder", "Try again", "Open", "Open anyway", "Copy link", "Copy path", "More"}) {
            CHECK(has(rows, std::string(">") + t + "</") && has(script, std::string("'") + t + "'"), std::string("b2-11: same label: ") + t);
        }
        for (const char* t : {"More for ", "Open ", "Progress of ", "row dl-row", "dl-name", "dl-line", "dl-bad", "dl-from", "dl-more", "dl-acts", "pbar", "pfill",
                              "progressbar", "aria-valuenow"})
            CHECK(has(rows + hy::build_download_row_html(all[0]), t) && has(script, t), std::string("b2-11: same markup: ") + t);
        for (const char* cls : {"btn-sm btn-del", "open-check", "retry", "show", "link", "path", "cancel"})
            CHECK(has(rows, cls) && has(script, std::string("'") + cls + "'"), std::string("b2-11: same action: ") + cls);
        CHECK(has(script, "ev.key!=='Escape'") && has(script, "el.dataset.q") && !has(script, "el.textContent.toLowerCase"),
              "b2-11: Esc closes More, the search reads data-q");
        CHECK(has(script, "if(box.children[i]!==r)box.insertBefore(") && !has(script, "list.appendChild(r)"), "b2-11: a row only moves when its place changes");
        const auto posted = hy::page_messages::posted_by(page);
        CHECK(!posted.empty(), "b2-11: the page posts messages");
        for (const auto& name : posted) CHECK(hy::page_messages::find(name) != nullptr, "b2-11: posted name is on the whitelist: " + name);
    }
    return 0;
}
