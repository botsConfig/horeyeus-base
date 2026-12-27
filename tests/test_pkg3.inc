// Tests for ideas package 3 (downloads, history, error page, local-AI memory text, page message whitelist).
// Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/ai_core.hpp"
#include "../src/ai_tiers.hpp"
#include "../src/builtin_extra_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/vault.hpp"

static int run_pkg3_tests() {
    namespace hy = horeyeus;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    hy::UserConfig cfg;
    cfg.bridge_token = "tokpkg3";
    // Every message a page posts is on the whitelist, or one of the names that wait for the wiring coder (listed here).
    auto pm_all_posted_ok = [](const std::string& page) {
        static const char* const pending_names[] = {"totp-set:"};
        for (const auto& n : hy::page_messages::posted_by(page)) {
            if (hy::page_messages::find(n)) continue;
            bool known = false;
            for (const char* p : pending_names) known = known || n == p;
            if (!known) return false;
        }
        return true;
    };

    // ---- page message whitelist ----
    {
        namespace pm = hy::page_messages;
        const char* wanted[] = {"reopen-closed", "site-pref-set", "site-pref-clear", "clear-data", "clear-site-data", "scroll-pos",
                                "top-site-hide", "bookmark-edit", "bookmark-move", "session-save", "session-open", "session-delete",
                                "download-open", "download-show", "download-copy-link", "cookie-delete", "password-generate",
                                "history-remove", "autofill-save", "autofill-delete", "cfg_confirm_close", "cfg_force_dark", "cfg_search_keywords",
                                "cfg_reset_defaults", "totp-refresh", "history-export", "download-retry", "hide-element", "gesture", "vault-export",
                                "import-bookmarks-html", "set-default-browser"};
        for (const char* n : wanted)
            CHECK(pm::find(n) != nullptr || pm::find(std::string(n) + ":") != nullptr, std::string("whitelist accepts ") + n);
        CHECK(pm::find("top-site-hide:") && pm::find("cfg_confirm_close:") && pm::find("cfg_force_dark:") && pm::find("cfg_search_keywords:") &&
                  pm::find("history-export:") && pm::find("download-retry:"),
              "payload messages are listed with ':'");
        CHECK(pm::find("history-remove:") && pm::find("download-open:") && pm::find("download-show:") && pm::find("download-copy-link:"),
              "messages the downloads and history pages post carry a payload");
        CHECK(!pm::find("not-a-real-message") && !pm::find("history-remove-all:") && !pm::find("download-open") && !pm::find(""),
              "unknown names are still rejected");
        const auto posted = pm::posted_by("<script>post('history-remove:'+x);post('download-copy-link:'+y)</script>");
        CHECK(posted.size() == 2 && posted[0] == "history-remove:" && posted[1] == "download-copy-link:", "names with a dash are scanned whole");
        size_t seen_unique = 0;
        for (const auto& m : pm::all()) {
            int same = 0;
            for (const auto& o : pm::all()) same += std::string(o.name) == m.name;
            seen_unique += same == 1;
        }
        CHECK(seen_unique == pm::all().size(), "no message is listed twice");
        // Every message the new pages post is on the list.
        const std::vector<hy::DownloadItemInfo> dls = {{1, "a.zip", "https://e.org/a.zip", "/d/a.zip", "completed", 1.0, 2048}};
        const std::vector<hy::HistoryEntry> hist = {{"https://e.org/", 100}};
        for (const std::string& page : {hy::build_downloads_page_html(dls, cfg), hy::build_history_page_dated_html(hist, cfg, 200, 0)})
            for (const auto& name : pm::posted_by(page)) CHECK(pm::find(name) != nullptr, "page posts '" + name + "' which is not on the whitelist");
    }

    // ---- B37 honest heading, folder note ----
    {
        const std::string page = hy::build_downloads_page_html({}, cfg, "/home/u/My <Files>");
        CHECK(has(page, "This list clears when PEROW closes. Your files stay in /home/u/My &lt;Files&gt;."), "downloads note names the folder, escaped");
        CHECK(!has(page, "Session downloads") && has(page, "<h2>Downloads ("), "downloads heading no longer says Session");
        CHECK(has(hy::build_downloads_page_html({}, cfg), "Your files stay in your Downloads folder."), "downloads note without a folder");
    }

    // ---- B2 empty and no-result states ----
    {
        const std::string d = hy::build_downloads_page_html({}, cfg);
        CHECK(has(d, "No downloads yet") && has(d, "Files you download appear here (" + hy::shortcut_text("Ctrl+J") + ")"), "empty downloads text");
        CHECK(has(d, "No matches for \\u201c") && has(d, "Clear search") && has(d, "id=\"dl-nomatch\" hidden"), "downloads no-match text and Clear search link");
        const std::string h = hy::build_history_page_html({}, cfg);
        CHECK(has(h, "No history yet") && !has(h, "id=\"hist-empty\" hidden"), "empty history text is visible");
        CHECK(has(h, "No matches for \\u201c") && has(h, "Clear search") && has(h, "id=\"hist-nomatch\" hidden"), "history no-match text and Clear search link");
        const std::string h2 = hy::build_history_page_html({"https://a.example/"}, cfg);
        CHECK(has(h2, "id=\"hist-empty\" hidden"), "empty history text is hidden while there are entries");
    }

    // ---- B1 history grouped by day ----
    {
        using hy::history_day_label;
        const long long day = hy::history_days_from_civil(2026, 12, 25) * 86400;  // Friday 25 Dec 2026, 00:00 UTC
        const long long now = day + 12 * 3600;
        CHECK(history_day_label(now - 3600, now, 0) == "Today", "an hour ago is Today");
        CHECK(history_day_label(day + 1, now, 0) == "Today", "start of today is Today");
        CHECK(history_day_label(day - 1, now, 0) == "Yesterday", "last second of yesterday");
        CHECK(history_day_label(day - 5 * 3600, now, 0) == "Yesterday", "yesterday evening");
        CHECK(history_day_label(day - 2 * 86400 + 100, now, 0) == "Wednesday", "two days ago is a weekday name");
        CHECK(history_day_label(day - 3 * 86400 + 100, now, 0) == "Tuesday", "three days ago");
        CHECK(history_day_label(day - 6 * 86400 + 100, now, 0) == "Saturday", "six days ago is still a weekday name");
        CHECK(history_day_label(day - 7 * 86400 + 100, now, 0) == "18 Dec 2026", "seven days ago is a date");
        CHECK(history_day_label(hy::history_days_from_civil(2025, 1, 5) * 86400 + 5, now, 0) == "5 Jan 2025", "a year ago is a date");
        CHECK(history_day_label(0, now, 0) == "Earlier" && history_day_label(-5, now, 0) == "Earlier", "unknown time is Earlier");
        CHECK(history_day_label(now + 7200, now, 0) == "Today", "a time slightly in the future is Today");
        // The viewer's calendar day decides: 23:00 UTC on the 24th is already the 25th two hours east.
        const long long early = day + 1800;
        CHECK(history_day_label(day - 3600, early, 0) == "Yesterday" && history_day_label(day - 3600, early, 2 * 3600) == "Today",
              "the day boundary follows the time zone offset");
        CHECK(history_day_label(day - 3600, early, -5 * 3600) == "Today" && history_day_label(day - 20 * 3600, early, -5 * 3600) == "Yesterday",
              "a negative offset moves the boundary the other way");
        int off = hy::history_local_utc_offset_sec(now);
        CHECK(off > -15 * 3600 && off < 15 * 3600, "local offset is plausible");

        const std::vector<hy::HistoryEntry> entries = {{"https://old.example/", day - 20 * 86400}, {"https://wed.example/", day - 2 * 86400 + 5},
                                                         {"https://yest.example/", day - 100}, {"https://today.example/", now - 60}};
        const std::string page = hy::build_history_page_dated_html(entries, cfg, now, 0);
        const size_t p_today = page.find(">Today</h3>"), p_yest = page.find(">Yesterday</h3>"), p_wed = page.find(">Wednesday</h3>"), p_old = page.find(">5 Dec 2026</h3>");
        CHECK(p_today != std::string::npos && p_yest != std::string::npos && p_wed != std::string::npos && p_old != std::string::npos, "all four headings are present");
        CHECK(p_today < p_yest && p_yest < p_wed && p_wed < p_old, "headings are newest first");
        const size_t u_today = page.find("data-url=\"https://today.example/\""), u_yest = page.find("data-url=\"https://yest.example/\""),
                     u_wed = page.find("data-url=\"https://wed.example/\""), u_old = page.find("data-url=\"https://old.example/\"");
        CHECK(p_today < u_today && u_today < p_yest && p_yest < u_yest && u_yest < p_wed && p_wed < u_wed && u_wed < p_old && p_old < u_old,
              "each entry sits under its own heading");
        // Two visits on one day share one heading.
        const std::string two = hy::build_history_page_dated_html({{"https://a.example/", now - 100}, {"https://b.example/", now - 50}}, cfg, now, 0);
        CHECK(two.find(">Today</h3>") != std::string::npos && two.find(">Today</h3>", two.find(">Today</h3>") + 1) == std::string::npos, "one heading per day");
        // Without times the list stays flat.
        CHECK(!has(hy::build_history_page_html({"https://a.example/"}, cfg), "data-day-head style"), "no headings without times");
    }

    // ---- B36 remove a single history entry ----
    {
        const std::string page = hy::build_history_page_dated_html({{"https://a.example/?q=\"1\"", 50}}, cfg, 100, 0);
        CHECK(has(page, "aria-label=\"Remove from history\"") && has(page, "onclick=\"histRemove(this)\"") && has(page, "&times;"), "history row has the remove control");
        CHECK(has(page, "post('history-remove:'+JSON.stringify({url:row.dataset.url}))") && has(page, "row.parentNode.removeChild(row)"), "remove posts the url and drops the row at once");
        CHECK(has(page, "data-url=\"https://a.example/?q=&quot;1&quot;\""), "row url is escaped");
    }

    // ---- B26 more from this site ----
    {
        const std::string page = hy::build_history_page_dated_html({{"https://www.example.org/a?b=1", 50}, {"perow://home/", 40}}, cfg, 100, 0);
        CHECK(has(page, "data-host=\"") && has(page, "onclick=\"histSite(this);return false\"") && has(page, "title=\"More from this site\""), "history row has the site filter link");
        CHECK(has(page, "function histSite(a){var i=document.getElementById('hist-q');i.value='site:'+a.dataset.host;filterHist();"), "the link fills the search box with site:<host> and applies the filter");
        const std::string host = hy::site_modes::host_of_url("https://www.example.org/a?b=1");
        CHECK(!host.empty() && has(page, "data-host=\"" + host + "\""), "the link carries the row's host");
    }

    // ---- A98 history search operators (the JS logic itself is run under node by a harness outside the repo) ----
    {
        const std::string page = hy::build_history_page_dated_html({{"https://a.example/x", 1700000000}, {"https://b.example/\"><i>", 1700086400}, {"https://c.example/", 0}}, cfg, 1700100000, 0);
        CHECK(has(page, "data-url=\"https://a.example/x\" data-ts=\"1700000000\">") && has(page, "data-ts=\"1700086400\">"), "dated rows carry their visit time in data-ts");
        CHECK(has(page, "data-url=\"https://c.example/\">") && !has(page, "data-url=\"https://c.example/\" data-ts"), "a row without a time gets no data-ts");
        CHECK(has(page, "data-url=\"https://b.example/&quot;&gt;&lt;i&gt;\" data-ts=") && !has(page, "<i>\""), "row urls stay escaped next to data-ts");
        const std::string flat = hy::build_history_page_html({"https://a.example/", "https://b.example/"}, cfg);
        CHECK(!has(flat, "data-ts"), "the undated builder gives no data-ts");
        CHECK(has(page, "function histParse(typed)") && has(page, "function histMatch(q,url,title,ts)") && has(page, "function histDayStart(s)"), "the script has the operator functions");
        CHECK(has(page, "key==='site'") && has(page, "key==='before'||key==='after'") && has(page, "histMatch(q,el.dataset.url||'',el.dataset.title||'',parseInt(el.dataset.ts||'0',10)||0)"), "the filter uses site, before and after and the row's time");
        CHECK(has(page, "id=\"hist-hint\"") && has(page, "site:example.com, title:word, after:2026-01-31 and before:2026-12-31"), "a hint lists the operators");
        // Free words match the address and the title; title:word matches the title only; the row carries the title.
        CHECK(has(page, "key==='title'") && has(page, "tws=q.title.split(' ')") && has(page, "u.indexOf(w)<0&&t.indexOf(w)<0") && has(page, "x&&t.indexOf(x)<0"),
              "the script matches free words in address and title and title: words in the title");
        CHECK(has(page, "active=!!(q.text||q.site||q.title||q.before||q.after)"), "a title: term alone counts as an active search");
        const std::string titled = hy::build_history_page_dated_html({{"https://a.example/x", 1700000000, "Rust \"Book\" <b>"}, {"https://b.example/", 1700000001}}, cfg, 1700100000, 0);
        CHECK(has(titled, "data-url=\"https://a.example/x\" data-ts=\"1700000000\" data-title=\"Rust &quot;Book&quot; &lt;b&gt;\">"), "a row with a known title carries it escaped in data-title");
        CHECK(has(titled, "data-url=\"https://b.example/\" data-ts=\"1700000001\">") && !has(titled, "data-title=\"\""), "a row without a title gets no data-title");
        CHECK(has(page, "class=\"muted\" id=\"hist-hint\""), "the hint is muted text like the other hints");
    }

    // ---- B28 downloads row actions per state ----
    {
        hy::DownloadItemInfo done{7, "a.zip", "https://e.org/a.zip", "/d/a.zip", "completed", 1.0, 2048};
        const std::string r = hy::build_download_row_html(done);
        CHECK(has(r, ">Open</button>") && has(r, ">Show in folder</button>") && has(r, ">Copy link</button>") && !has(r, ">Cancel</button>") && !has(r, "Failed"),
              "completed row has Open, Show in folder and Copy link");
        CHECK(has(r, "data-act=\"open\" data-id=\"7\"") && has(r, "data-act=\"show\" data-id=\"7\"") && has(r, "data-act=\"link\" data-id=\"7\""), "buttons carry the row id");
        hy::DownloadItemInfo run{8, "b.iso", "https://e.org/b.iso", "/d/b.iso", "downloading", 0.5, 1024};
        const std::string rr = hy::build_download_row_html(run);
        CHECK(has(rr, ">Cancel</button>") && !has(rr, ">Open</button>") && !has(rr, "Copy link") && has(rr, "width:50%"), "running row has Cancel and progress");
        hy::DownloadItemInfo bad{9, "c.bin", "https://e.org/c.bin", "/d/c.bin", "failed: disk <full>", 0.2, 10};
        const std::string rb = hy::build_download_row_html(bad);
        CHECK(has(rb, "<span class=\"dl-bad\">Failed: disk &lt;full&gt;</span>") && !has(rb, ">Open</button>") && !has(rb, ">Cancel</button>"), "failed row says Failed and the reason");
        hy::DownloadItemInfo bare{10, "d.bin", "https://e.org/d", "", "failed", 0.0, 0};
        const std::string rn = hy::build_download_row_html(bare);
        CHECK(has(rn, ">Failed</span>") && !has(rn, "Failed:"), "failed row without a reason shows only Failed");
        hy::DownloadItemInfo can{11, "e.bin", "https://e.org/e", "/d/e.bin", "canceled", 0.1, 5};
        CHECK(has(hy::build_download_row_html(can), ">Cancelled</span>"), "canceled row says Cancelled");
        // The page posts the right messages for the buttons.
        const std::string page = hy::build_downloads_page_html({done, run, bad}, cfg);
        CHECK(has(page, "post('download-open:'+id)") && has(page, "post('download-show:'+id)") && has(page, "post('download-copy-link:'+id)") && has(page, "post('dl_cancel:'+id)"),
              "the downloads page script posts open, show, copy link and cancel");
        CHECK(page.find("id=\"dl-list\"") < page.find("data-id=\"8\"") && page.find("data-id=\"8\"") < page.find("data-id=\"9\"") && page.find("data-id=\"9\"") < page.find("data-id=\"7\""),
              "running downloads are on top, then the others, newest first");
        CHECK(has(page, "Downloads (<span id=\"dl-count\">3</span>)"), "download count");
    }

    // ---- B45 live download details ----
    {
        CHECK(hy::download_progress_text(4404019, 18874368, 1205000) == "4.2 MB of 18 MB, 1.1 MB/s, about 12 s left", "progress text: " + hy::download_progress_text(4404019, 18874368, 1205000));
        CHECK(hy::download_progress_text(4404019, 18874368, 0) == "4.2 MB of 18 MB", "no speed: size of total only");
        CHECK(hy::download_progress_text(4404019, 0, 1205000) == "4.2 MB, 1.1 MB/s", "no total: size and speed, no time left");
        CHECK(hy::download_progress_text(4404019, 0, 0).empty(), "nothing known: empty (the plain size is shown)");
        CHECK(hy::download_progress_text(1000, 10000000, 100).find("about 28 h left") != std::string::npos, "hours: " + hy::download_progress_text(1000, 10000000, 100));
        CHECK(hy::download_time_text(0.2) == "1 s" && hy::download_time_text(90) == "2 min" && hy::download_time_text(7200) == "2 h", "time left rounding");
        CHECK(hy::download_human_bytes(512) == "512 B" && hy::download_human_bytes(1536) == "1.5 KB" && hy::download_human_bytes(10240) == "10 KB" && hy::download_human_bytes(2048) == "2 KB",
              "human bytes");
        hy::DownloadItemInfo d{5, "big.iso", "https://e.org/big.iso", "/d/big.iso", "downloading", 0.23, 4404019};
        hy::DownloadLiveMap live;
        live[5] = {18874368, 1205000};
        const std::string row = hy::build_download_row_html(d, &live[5]);
        CHECK(has(row, ">4.2 MB of 18 MB, 1.1 MB/s, about 12 s left</div>"), "row shows the live details");
        CHECK(has(hy::build_download_row_html(d), ">4.2 MB, from e.org</div>"), "without live data the row shows the plain size and the site");
        const std::string json = hy::build_downloads_rows_json({d}, &live);
        CHECK(has(json, "\"total\":18874368,\"speed\":1205000"), "row json carries total and speed");
        CHECK(!has(hy::build_downloads_rows_json({d}), "\"total\"") && !has(hy::build_downloads_rows_json({d}), "\"speed\""), "row json omits them when unknown");
        const std::string page = hy::build_downloads_page_html({d}, cfg, "", &live);
        CHECK(has(page, "of 18 MB, 1.1 MB/s, about 12 s left") && has(page, "l.textContent=d.line2") && !has(page, "function dlProgress(d)"),
              "page shows the details and its script puts in the text it is given");
        CHECK(has(hy::build_downloads_update_js({d}, &live), "\"speed\":1205000"), "update script passes live data");
    }

    // ---- B77 runnable downloads ----
    {
        for (const char* n : {"a.sh", "A.RUN", "x.AppImage", "app.desktop", "p.deb", "p.rpm", "setup.EXE", "firmware.bin", "t.jar", "s.py", "archive.tar.sh"})
            CHECK(hy::is_runnable_download(n), std::string(n) + " is runnable");
        for (const char* n : {"a.txt", "script.sh.txt", "sh", "noext", "a.", "photo.png", "a.zip", "", ".sh.bak", "binary", "my.shx"})
            CHECK(!hy::is_runnable_download(n), std::string("'") + n + "' is not runnable");
        CHECK(hy::is_runnable_download(".sh"), "a dotfile named .sh has the extension sh");
        hy::DownloadItemInfo run{1, "setup.deb", "https://e.org/setup.deb", "/d/setup.deb", "completed", 1.0, 10};
        const std::string r = hy::build_download_row_html(run);
        CHECK(has(r, "This file can run programs on your computer. Open only if you trust the site."), "runnable row has the warning");
        CHECK(has(r, "data-act=\"open-check\" data-id=\"1\">Open</button>") && has(r, ">Open anyway</button>") && has(r, "data-act=\"open\" data-id=\"1\" style=\"display:none\""),
              "Open only reveals Open anyway, which posts the open");
        CHECK(!has(hy::build_download_row_html({2, "pic.png", "https://e.org/p", "/d/pic.png", "completed", 1.0, 10}), "can run programs") &&
                  !has(hy::build_download_row_html({2, "pic.png", "https://e.org/p", "/d/pic.png", "completed", 1.0, 10}), "Open anyway"),
              "safe file has no warning and opens at once");
        CHECK(!has(hy::build_download_row_html({3, "setup.sh", "https://e.org/p", "/d/setup.sh", "downloading", 0.5, 10}), "can run programs"), "no warning while it is still downloading");
        const std::string page = hy::build_downloads_page_html({run}, cfg);
        CHECK(has(page, "a==='open-check'") && has(page, "oa.style.display=''") && !has(page, "confirm("), "the page script reveals the button without a dialog");
        const std::vector<hy::DownloadItemInfo> run_rows{run};
        const std::vector<hy::DownloadItemInfo> zip_rows{{4, "a.zip", "u", "/d/a.zip", "completed", 1.0, 1}};
        CHECK(has(hy::build_downloads_rows_json(run_rows), "\"runnable\":true") && has(hy::build_downloads_rows_json(zip_rows), "\"runnable\":false"),
              "row json says whether a file is runnable");
        CHECK(has(page, "done&&d.open==='ask'") && has(hy::build_downloads_rows_json(run_rows), "Open only if you trust the site."), "live rows show the warning too");
    }

    // ---- A73 retry failed downloads ----
    {
        const std::string r = hy::build_download_row_html({6, "c.bin", "https://e.org/c", "/d/c.bin", "failed: network down", 0.2, 10});
        CHECK(has(r, "data-act=\"retry\" data-id=\"6\">Try again</button>"), "failed row has Try again");
        CHECK(!has(hy::build_download_row_html({6, "c.zip", "https://e.org/c", "/d/c.zip", "completed", 1.0, 10}), "Try again") &&
                  !has(hy::build_download_row_html({6, "c.zip", "https://e.org/c", "/d/c.zip", "downloading", 0.1, 10}), "Try again"),
              "only failed rows have Try again");
        const std::string page = hy::build_downloads_page_html({}, cfg);
        CHECK(has(page, "post('download-retry:'+id)") && has(page, "dlBtn('Try again','retry',id,'btn-sm')"), "Try again posts download-retry with the id");
    }

    // ---- FIX-4 the downloads page updates itself ----
    {
        const std::string page = hy::build_downloads_page_html({}, cfg);
        CHECK(has(page, "window.__dlUpdate=function(rows)") && has(page, "function dlRender()"), "the page defines window.__dlUpdate");
        CHECK(has(page, "r.dataset.status!==d.status") && has(page, "dlPatch(r,d)"), "rows are updated in place, not the whole page");
        // The update script only: the "Remember downloads" switch in the header reloads the page on purpose.
        CHECK(!has(page.substr(0, page.find("</script>")), "location.reload"), "an update never reloads the page");
        std::vector<hy::DownloadItemInfo> dls = {{3, "ev\"il</script>.zip", "https://e.org/x?a=1&b=2", "/d/x\\y.zip", "failed: no <space>\n", 0.25, 99},
                                                  {4, "ok.zip", "https://e.org/ok", "/d/ok.zip", "downloading", 1.5, 5}};
        const std::string json = hy::build_downloads_rows_json(dls);
        CHECK(json.front() == '[' && json.back() == ']' && !has(json, "</script>") && !has(json, "<") && has(json, "\"id\":3,\"name\":\"ev\\\"il\\u003c/script\\u003e.zip\""),
              "rows json is escaped for use inside a script");
        CHECK(has(json, "\"status\":\"failed\",\"reason\":\"no \\u003cspace\\u003e\\u000a\"") && has(json, "\"pct\":25,\"bytes\":99") && has(json, "\"pct\":100"),
              "rows json carries status, reason and progress");
        CHECK(has(json, "\"path\":\"/d/x\\\\y.zip\"") && has(json, "\"url\":\"https://e.org/x?a=1\\u0026b=2\""), "rows json escapes backslashes and ampersands");
        CHECK(hy::build_downloads_rows_json({}) == "[]", "no downloads is an empty array");
        const std::string js = hy::build_downloads_update_js(dls);
        CHECK(js.rfind("if(window.__dlUpdate)window.__dlUpdate([", 0) == 0 && js.back() == ';', "update script calls the page hook");
        CHECK(hy::extra_json_string(std::string("a\xff") + "b\xe2\x80\xa8") == "\"a\\ufffdb\\u2028\"", "invalid UTF-8 and line separators are escaped");
        CHECK(hy::extra_json_string("caf\xc3\xa9") == "\"caf\xc3\xa9\"", "valid UTF-8 passes through");
    }

    // ---- B27 error page causes ----
    {
        struct Case { const char* reason; const char* cause; const char* heading; const char* hint; };
        const Case cases[] = {
            {"Error resolving 'x.example': Name or service not known", "not-found", "This site could not be found", "Check the address for typing mistakes."},
            {"Network is unreachable", "offline", "You appear to be offline", "Check your internet connection or Wi-Fi, then try again."},
            {"Could not connect to server: Connection refused", "refused", "The site refused the connection", "Try again later."},
            {"TLS error: certificate has expired", "certificate", "This connection is not secure", "Go back."},
            {"Operation timed out", "timeout", "The site took too long to answer", "Try again in a moment."},
            {"Something strange happened", "other", "This page did not load", "Try again in a moment."},
        };
        for (const auto& c : cases) {
            const auto info = hy::classify_load_error(c.reason);
            CHECK(info.cause == c.cause, std::string("cause of '") + c.reason + "' is " + c.cause + ", got " + info.cause);
            const std::string page = hy::build_load_error_page_html(cfg, "https://a.example/", c.reason);
            CHECK(has(page, std::string("<h1>") + c.heading + "</h1>") && has(page, c.hint) && has(page, std::string("data-cause=\"") + c.cause + "\""),
                  std::string("error page heading and hint for ") + c.cause);
            CHECK(has(page, ">Try again</a>") && has(page, "Technical details"), std::string("error page keeps Try again and details for ") + c.cause);
            if (std::string(c.cause) == "certificate") {
                CHECK(page.find(">Go back</button>") < page.find(">Try again</a>"), "certificate errors put Go back first");
            } else {
                CHECK(!has(page, ">Go back</button>"), std::string("only certificate errors offer Go back (") + c.cause + ")");
            }
        }
        const std::string missing = hy::build_load_error_page_html(cfg, "https://a.example/m", "no such perow page");
        CHECK(has(missing, "There is no such page") && !has(missing, "Try again") && has(missing, "data-cause=\"missing-page\""), "missing PEROW page keeps no retry");
    }

    // ---- A71 history export ----
    {
        const std::string page = hy::build_history_page_html({"https://a.example/"}, cfg);
        CHECK(has(page, "onclick=\"post('history-export:csv')\">Export as CSV</button>") && has(page, "onclick=\"post('history-export:html')\">Export as HTML</button>"),
              "history page has both export buttons");
        CHECK(hy::page_messages::find("history-export:") != nullptr, "history-export is whitelisted");
    }

    // ---- B86 search from the error page ----
    {
        const std::string nf = "Error resolving 'x': Name or service not known";
        const std::string page = hy::build_load_error_page_html(cfg, "https://exmple.com/", nf, "exmple <b>\"com\"", "Duck & Co", "https://s.example/?q=exmple%20com&x=1");
        CHECK(has(page, "<a id=\"err-search\" href=\"https://s.example/?q=exmple%20com&amp;x=1\">Search for exmple &lt;b&gt;&quot;com&quot; with Duck &amp; Co</a>"),
              "search link names the text and engine, escaped");
        CHECK(has(page, "with Duck &amp; Co</a>") && !has(page, "<b>") && !has(page, "Duck & Co"), "engine name escaped");
        CHECK(!has(hy::build_load_error_page_html(cfg, "https://exmple.com/", nf), "err-search"), "no link without typed text");
        CHECK(!has(hy::build_load_error_page_html(cfg, "https://exmple.com/", nf, "x", "E", ""), "err-search") &&
                  !has(hy::build_load_error_page_html(cfg, "https://exmple.com/", nf, "x", "E", "javascript:alert(1)"), "err-search"),
              "no link without an http(s) search address");
        CHECK(!has(hy::build_load_error_page_html(cfg, "https://a.example/", "Connection refused", "x", "E", "https://s.example/?q=x"), "err-search"),
              "the link is only for the address-not-found cause");
        CHECK(has(hy::build_load_error_page_html(cfg, "https://exmple.com/", nf, "x", "", "https://s.example/?q=x"), ">Search for x</a>"), "without an engine name it says just Search for");
    }

    // ---- B95 auto-retry when back online (rules: retry_page.hpp, more in test_b3_09.inc) ----
    {
        const std::string off = hy::build_load_error_page_html(cfg, "https://a.example/p?q=</script>", "Network is unreachable");
        CHECK(has(off, "PEROW tries again by itself.") && has(off, "addEventListener('online'") && has(off, "location.assign(url)"),
              "offline page waits and tries again");
        CHECK(has(off, "var url=\"https://a.example/p?q=\\u003c/script\\u003e\""), "the address in the script is escaped");
        for (const char* r : {"Error resolving 'x': Name or service not known", "Connection refused", "TLS error: certificate", "Operation timed out", "weird"}) {
            const std::string p = hy::build_load_error_page_html(cfg, "https://a.example/", r);
            const bool timed = std::string(r) == "Connection refused";
            CHECK(has(p, "addEventListener('online'") && has(p, timed ? ",timed=true," : ",timed=false,"), std::string("only offline and refused try by themselves: ") + r);
        }
        CHECK(!has(hy::build_load_error_page_html(cfg, "javascript:alert(1)", "Network is unreachable"), "addEventListener('online'"), "never for an address that gets no retry");
    }

    // ---- B55 / B65 / B96 empty states ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        const std::string pw0 = hy::build_passwords_page_html(true, true, {}, on, "");
        CHECK(has(pw0, "No saved passwords yet") && has(pw0, ">Import from a CSV file</a>") && has(pw0, ">Import from another browser</a>") && has(pw0, "href=\"perow://import/#csv-import\"") &&
                  has(pw0, "href=\"perow://import/\""),
              "empty passwords page text and import buttons");
        const std::string pw1 = hy::build_passwords_page_html(true, true, {hy::VaultEntry{}}, on, "");
        CHECK(!has(pw1, "No saved passwords yet") && !has(pw1, "Import from a CSV file"), "no empty text when passwords exist");
        CHECK(has(hy::build_import_page_html({}, on, true, true), "id=\"csv-import\""), "the import page has the CSV section the button points at");
        const std::string pk0 = hy::build_passkeys_page_html({}, cfg, "");
        CHECK(has(pk0, "No passkeys yet") && has(pk0, "Sites that support passkeys will offer to create one when you sign in."), "empty passkeys text");
        const std::string pk1 = hy::build_passkeys_page_html({hy::passkeys::PasskeyEntry{}}, cfg, "");
        CHECK(!has(pk1, "No passkeys yet") && !has(pk1, "Sites that support passkeys will offer"), "no empty text when passkeys exist");
        hy::ReadingList rl;
        const auto rl_dir = test_tmp_path("horeyeus_test_pkg3_reading");
        std::error_code rl_ec;
        std::filesystem::remove_all(rl_dir, rl_ec);
        rl.init(rl_dir.string());
        const std::string rd0 = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(has(rd0, "<p class=\"muted\">Press " + hy::shortcut_kbd("Ctrl+Shift+D") + " on a page to save it here.</p>"), "empty reading list text");
        rl.add("https://pkg3.example/", "A", 10);
        const std::string rd1 = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(!has(rd1, "on a page to save it here") && !has(rd1, "Nothing saved"), "no empty text when the reading list has items");

    // ---- A60 reading list: minutes, the two views, read marks ----
    {
        hy::ReadingList rl;
        const auto rl_dir = test_tmp_path("horeyeus_test_pkg3_reading_a60");
        std::error_code rl_ec;
        std::filesystem::remove_all(rl_dir, rl_ec);
        rl.init(rl_dir.string());
        rl.add("https://a60.example/long", "Long <b>read</b>", 10);
        rl.add("https://a60.example/unknown", "Unknown length", 20);
        rl.set_words("https://a60.example/long", 1150);
        const std::string pg = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(has(pg, "<span>5 min read</span>"), "a known length shows as N min read");
        CHECK(pg.find("min read") == pg.rfind("min read"), "an unknown length shows no minutes");
        CHECK(has(pg, "data-view=\"unread\" aria-pressed=\"true\">To read (2)</button>") && has(pg, "data-view=\"read\" aria-pressed=\"false\">Read (0)</button>"),
              "To read / Read views with their numbers, To read at first");
        CHECK(has(pg, "r.hidden=gone||k!==v||!m;"), "a view hides the rows of the other one");
        CHECK(has(pg, "data-act=\"toggle\"") && has(pg, ">Done</button>"), "rows can be marked done");
        CHECK(!has(pg, "Long <b>read</b>") && has(pg, "Long &lt;b&gt;read&lt;/b&gt;"), "titles stay escaped");
        rl.toggle_read("https://a60.example/long");
        const std::string pg2 = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(has(pg2, ">Read again</button>") && has(pg2, "data-read=\"1\""), "a read item shows Read again");
        CHECK(!has(hy::build_reading_page_html(hy::ReadingList{}, cfg, 1000), "data-view=\"unread\""), "no filter on an empty list");
    }

    // ---- A88 reading list: offline copies ----
    {
        hy::ReadingList rl;
        const auto rl_dir = test_tmp_path("horeyeus_test_pkg3_reading_a88");
        std::error_code rl_ec;
        std::filesystem::remove_all(rl_dir, rl_ec);
        rl.init(rl_dir.string());
        rl.add("https://a88.example/saved", "Saved page", 10);
        rl.add("https://a88.example/plain", "Plain page", 20);
        const std::string before = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(!has(before, ">Offline copy</span>") && !has(before, ">Open offline copy</button>") && !has(before, "data-act=\"offline\""),
              "no offline mark or action when no item has a copy");
        const std::string file = (rl_dir / "reading_offline" / "a88.mhtml").string();
        CHECK(rl.set_offline_path("https://a88.example/saved", file), "an offline path can be recorded");
        const std::string pg = hy::build_reading_page_html(rl, cfg, 1000);
        CHECK(pg.find(">Offline copy</span>") != std::string::npos && pg.find(">Offline copy</span>") == pg.rfind(">Offline copy</span>"), "only the item with a copy is marked Offline copy");
        CHECK(pg.find(">Open offline copy</button>") != std::string::npos && pg.find(">Open offline copy</button>") == pg.rfind(">Open offline copy</button>"),
              "only the item with a copy has the Open offline copy action");
        CHECK(has(pg, "post('reading-open-offline:'+JSON.stringify({url:u}))") && has(pg, "var u=rowUrl(btn);"), "the action posts reading-open-offline with the url as JSON");
        CHECK(pg.find("file://") == std::string::npos && pg.find("a88.mhtml") == std::string::npos && pg.find(rl_dir.string()) == std::string::npos,
              "the page never contains the file path or a file:// address");
        rl.set_offline_path("https://a88.example/saved", "");
        CHECK(!has(hy::build_reading_page_html(rl, cfg, 1000), ">Offline copy</span>"), "clearing the copy removes the mark");
        std::filesystem::remove_all(rl_dir, rl_ec);
    }
    }

    // ---- A38 password health ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        hy::VaultEntry a, b, c;
        a.id = "id-a"; a.host = "a.example"; b.id = "id-b"; b.host = "b.example"; c.id = "id-c"; c.host = "c.example";
        a.username = "ann"; b.username = "bob"; c.username = "cy"; a.password = "TOPSECRET"; b.password = "TOPSECRET";
        hy::PasswordHealth health;
        health.reused = {"id-a", "id-b"};
        health.weak = {"id-b"};
        const std::string page = hy::build_passwords_page_html(true, true, {a, b, c}, on, "", &health);
        CHECK(has(page, "<span>Needs attention (2)</span>") && has(page, "id=\"pw-attn\""), "attention filter counts entries needing a look once");
        const size_t ra = page.find("<strong>a.example</strong>"), rb = page.find("<strong>b.example</strong>"), rc = page.find("<strong>c.example</strong>");
        CHECK(ra != std::string::npos && rb > ra && rc > rb, "rows in order");
        const std::string row_a = page.substr(ra, rb - ra), row_b = page.substr(rb, rc - rb), row_c = page.substr(rc, 400);
        CHECK(has(row_a, ">Reused</span>") && !has(row_a, ">Weak</span>"), "reused row");
        CHECK(has(row_b, ">Reused</span>") && has(row_b, ">Weak</span>"), "reused and weak row");
        CHECK(!has(row_c, ">Reused</span>") && !has(row_c, ">Weak</span>"), "healthy row has no badge");
        CHECK(has(page.substr(page.rfind("data-pw", ra)), "data-pw data-attn") && !has(page.substr(page.rfind("data-pw", rc), 30), "data-attn"), "rows needing attention are marked");
        CHECK(has(page, "r.hasAttribute('data-attn')"), "the filter script uses the marker");
        const std::string plain = hy::build_passwords_page_html(true, true, {a, b, c}, on, "");
        CHECK(!has(plain, "Needs attention") && !has(plain, ">Reused</span>"), "without health input there are no badges and no filter");
        CHECK(!has(page, "TOPSECRET"), "no password is rendered");
    }

    // ---- A39 password generator ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        hy::VaultEntry a;
        a.id = "id-a"; a.host = "a.example";
        const std::string page = hy::build_passwords_page_html(true, true, {a}, on, "");
        size_t n = 0;
        for (size_t at = page.find(">Generate</button>"); at != std::string::npos; at = page.find(">Generate</button>", at + 1)) ++n;
        CHECK(n == 2, "Generate in the add form and in the edit form (found " + std::to_string(n) + ")");
        CHECK(has(page, "name=\"pwlen\" min=\"8\" max=\"64\" value=\"20\"") && has(page, "name=\"pwsym\" checked> Symbols") && has(page, "class=\"muted pw-strength\""),
              "length, symbols and strength controls");
        CHECK(has(page, "post('password-generate:'+JSON.stringify({length:n,symbols:!!f.pwsym.checked}))") && has(page, "if(n>64)n=64"), "Generate posts the length (8..64) and the symbols flag");
        CHECK(has(page, "window.__pwGenerated=function(pw){") && has(page, "f.pass.value=pw"), "the browser fills the field through window.__pwGenerated(pw)");
        CHECK(has(page, "'Weak'") && has(page, "'Very strong'") && has(page, "Strength: "), "strength label");
        CHECK(!has(hy::build_passwords_page_html(true, false, {}, on, ""), ">Generate</button>"), "no generator while the vault is locked");
    }

    // ---- A51 addresses editor ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        const std::string hostile = "{\"name\":\"</script><img src=x onerror=alert(1)>\\\"\",\"city\":\"A&B\"}";
        const std::string page = hy::build_passwords_page_html(true, true, {}, on, "", nullptr, hostile);
        CHECK(has(page, "<h2>Addresses</h2>") && has(page, "onclick=\"addrSave()\">Save</button>") && has(page, "onclick=\"addrDelete()\">Delete</button>"), "Addresses section with Save and Delete");
        for (const char* k : {"name", "email", "phone", "street", "city", "postcode", "country"})
            CHECK(has(page, std::string("id=\"addr-") + k + "\""), std::string("address field ") + k);
        CHECK(has(page, "post('autofill-save:'+JSON.stringify(o))") && has(page, "post('autofill-delete')"), "posts autofill-save with json and autofill-delete");
        CHECK(!has(page, "<img src=x") && !has(page, "</script><img") && has(page, "\\u003c/script\\u003e\\u003cimg src=x onerror=alert(1)\\u003e"), "hostile profile is escaped");
        CHECK(has(hy::build_passwords_page_html(true, true, {}, on, ""), "addrFill(\"\")"), "no profile: empty literal");
    }

    // ---- A99 import bookmarks from an HTML file ----
    {
        for (bool vault : {false, true}) {
            const std::string page = hy::build_import_page_html({}, cfg, vault, vault);
            CHECK(has(page, "onclick=\"post('import-bookmarks-html')\">Import bookmarks from an HTML file&hellip;</button>"), "import page has the HTML bookmarks button");
            CHECK(has(page, "window.__importDone=function(t){") && has(page, "id=\"import-done\" role=\"status\"") && has(page, "e.textContent=String(t==null?'':t)"),
                  "the browser reports the result through window.__importDone, shown as text");
            CHECK(hy::page_messages::posted_by(page).size() > 0 && [&] { for (const auto& n : hy::page_messages::posted_by(page)) if (!hy::page_messages::find(n)) return false; return true; }(),
                  "every message the import page posts is whitelisted");
        }
    }

    // ---- B76 HTTP fallback page ----
    {
        const std::string pg = hy::build_http_fallback_page_html(cfg, "https://old.example/", "http://old.example/");
        CHECK(has(pg, "<h1>This site doesn't offer a secure connection</h1>"), "heading");
        CHECK(has(pg, ">Continue to the insecure site</a>") && has(pg, "href=\"http://old.example/\"") && has(pg, "id=\"err-back\"") && has(pg, ">Go back</button>"),
              "Continue and Go back");
        CHECK(has(pg, "btn btn-primary\" id=\"err-back\"") && !has(pg, "btn btn-primary\" id=\"err-insecure\""), "Go back is the highlighted way out");
        CHECK(has(pg, "data-cause=\"insecure\"") && has(pg, "https://old.example/"), "shows the address that was tried");
        const std::string bad = hy::build_http_fallback_page_html(cfg, "https://x.example/\"><script>1</script>", "javascript:alert(1)");
        CHECK(!has(bad, "Continue to the insecure site") && !has(bad, "<script>1") && !has(bad, "javascript:alert"), "only an http:// address is offered; text is escaped");
        const std::string evil = hy::build_http_fallback_page_html(cfg, "https://e.example/", "http://e.example/\"onmouseover=\"x");
        CHECK(!has(evil, "\"onmouseover=") && has(evil, "&quot;onmouseover=&quot;x"), "the offered address is escaped in the attribute");
        CHECK(hy::page_messages::posted_by(pg).empty(), "the page posts nothing; both choices are plain navigation");
        // The shared error page keeps its layout rules.
        CHECK(has(hy::build_load_error_page_html(cfg, "https://a.example/", "Could not connect"), ".err{min-height:100vh;") && has(pg, ".err{min-height:100vh;"), "both pages use the same layout rules");
    }

    // ---- A91 export passwords ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        hy::VaultEntry e;
        e.id = "id-e"; e.host = "e.example"; e.username = "u"; e.password = "SECRETPW";
        const std::string pg = hy::build_passwords_page_html(true, true, {e}, on, "");
        CHECK(has(pg, "id=\"pw-export\" onclick=\"pwExportAsk()\">Export to CSV&hellip;</button>"), "the export button is on the page");
        CHECK(has(pg, "<div id=\"pw-export-warn\" role=\"alert\" hidden><p>This file will contain your passwords in plain text.</p>"), "the warning exists and starts hidden");
        CHECK(has(pg, "function pwExportGo(){pwExportCancel();post('vault-export');}") && has(pg, "onclick=\"pwExportGo()\">Export anyway</button>"),
              "vault-export is posted only from Export anyway");
        CHECK(pg.find("post('vault-export')") == pg.rfind("post('vault-export')"), "vault-export is posted from one place only");
        CHECK(has(pg, "e.key==='Escape'&&w&&!w.hidden"), "Esc closes the warning");
        const auto posted_exp = hy::page_messages::posted_by(pg);
        CHECK(std::find(posted_exp.begin(), posted_exp.end(), "vault-export") != posted_exp.end(), "the message scan sees vault-export");
        CHECK(hy::page_messages::find("vault-export") != nullptr, "vault-export is on the whitelist");
        CHECK(!has(pg, "SECRETPW"), "no password in the page");
        CHECK(!has(hy::build_passwords_page_html(true, true, {}, on, ""), "id=\"pw-export\" onclick") && !has(hy::build_passwords_page_html(true, false, {e}, on, ""), "id=\"pw-export\" onclick") &&
                  !has(hy::build_passwords_page_html(true, true, {e}, on, "read error"), "id=\"pw-export\" onclick"),
              "no export for an empty, locked or unreadable vault");
    }

    // ---- A70 two-factor codes on the passwords page ----
    {
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        hy::VaultEntry with, without;
        with.id = "id-2fa"; with.host = "with.example"; with.username = "ann"; with.password = "pw1"; with.totp = "JBSWY3DPEHPK3PXP";
        without.id = "id-plain"; without.host = "plain.example"; without.username = "bob"; without.password = "pw2";
        const std::vector<hy::VaultEntry> entries{with, without};
        const std::string page = hy::build_passwords_page_html(true, true, entries, on, "");
        CHECK(!has(page, "JBSWY3DPEHPK3PXP") && !has(page, "pw1") && !has(page, "pw2"), "no secret and no password is in the page");
        CHECK(has(page, "<div class=\"muted\" data-totp-id=\"id-2fa\">") && !has(page, "data-totp-id=\"id-plain\""), "only the entry with a secret has a code block");
        CHECK(has(page, "onclick=\"totpCopy(this)\" disabled>Copy</button>"), "the code has a Copy button, off until a code arrives");
        CHECK(has(page, "post('totp-refresh:'+JSON.stringify({id:el.dataset.totpId}))") && has(page, "window.__totpCode=function(id,code,left)") &&
                  has(page, "/^[0-9]{6}$/.test(code)"),
              "the page asks for codes by id and only accepts six digits");
        CHECK(has(page, "post('totp-set:'+JSON.stringify({id:f.dataset.id,secret:v}))") && has(page, "secret:''"), "add and remove post totp-set with json");
        CHECK(has(page, "placeholder=\"Replace the 2FA secret\"") && has(page, "placeholder=\"Add 2FA secret or otpauth:// link\"") &&
                  has(page, ">Replace 2FA</button>") && has(page, ">Add 2FA</button>") && has(page, "onclick=\"totpRemove(this)\">Remove 2FA</button>"),
              "edit forms offer Add, Replace and Remove");
        CHECK(pm_all_posted_ok(page), "every message the passwords page posts is whitelisted or a known new name");
        {
            const auto posted = hy::page_messages::posted_by(page);
            CHECK(std::find(posted.begin(), posted.end(), "totp-set:") != posted.end() && std::find(posted.begin(), posted.end(), "totp-refresh:") != posted.end(),
                  "the scan sees the two new totp messages");
        }
        hy::VaultEntry evil = with;
        evil.id = "x\"><img src=x>"; evil.host = "<b>h</b>";
        const std::string ep = hy::build_passwords_page_html(true, true, {evil}, on, "");
        CHECK(!has(ep, "<img src=x>") && has(ep, "data-totp-id=\"x&quot;&gt;&lt;img src=x&gt;\""), "a hostile id is escaped in the attribute");
        CHECK(hy::build_totp_code_js("id-2fa", "123456", 17) == "if(window.__totpCode)window.__totpCode(\"id-2fa\",\"123456\",17);", "totp push script");
        CHECK(hy::build_totp_code_js("a\"</script>", "000123", 99).find("</script>") == std::string::npos && has(hy::build_totp_code_js("i", "000123", 99), ",30);") &&
                  has(hy::build_totp_code_js("i", "000123", 0), ",1);"),
              "the id is escaped and seconds are clamped to 1..30");
        CHECK(hy::build_totp_code_js("i", "12345", 5).empty() && hy::build_totp_code_js("i", "12345a", 5).empty() && hy::build_totp_code_js("i", "1234567", 5).empty() &&
                  hy::build_totp_code_js("i", "", 5).empty(),
              "anything but six digits is never pushed");
        // The browser must keep the real bridge for messages answered into the live page.
        const std::string rs = hy::page_actions::route_script("tok");
        for (const char* m : {"websug:", "password-generate:", "totp-refresh:", "import-bookmarks-html", "history-remove:", "download-copy-link:", "download-retry:"})
            CHECK(has(rs, std::string("'") + m + "'"), std::string("route_script keeps the real bridge for ") + m);
        CHECK(!has(rs, "'totp-set:'") && !has(rs, "'vault_add:'") && has(rs, "m.length>"), "other messages are still routed, size cap kept");
    }

    // ---- B56 import page says what was found and what the button brings in ----
    {
        hy::data_import::SourceProfile ff;
        ff.family = hy::data_import::Family::Firefox;
        ff.browser = "Firefox"; ff.profile_label = "abc.default-<x>"; ff.has_bookmarks = true; ff.has_history = true; ff.has_passwords = true;
        hy::data_import::SourceProfile ch;
        ch.browser = "Brave"; ch.profile_label = "Default"; ch.has_bookmarks = true;
        const std::vector<hy::data_import::SourceProfile> found{ff, ch};
        const std::string page = hy::build_import_page_html(found, cfg, true, true);
        CHECK(has(page, "Found profile: abc.default-&lt;x&gt;") && !has(page, "abc.default-<x>"), "a found browser says Found profile with the escaped name");
        CHECK(has(page, "<strong>Brave</strong> <span class=\"muted\">&middot; Found profile: Default</span>"), "second browser found");
        CHECK(has(page, "<strong>Opera</strong> <span class=\"muted\">&middot; Not installed</span>") &&
                  has(page, "<strong>Zen</strong> <span class=\"muted\">&middot; Not installed</span>") &&
                  !has(page, "<strong>Firefox</strong> <span class=\"muted\">&middot; Not installed"),
              "browsers without a profile say Not installed, found ones do not");
        CHECK(has(page, "id=\"import-btn\" class=\"btn btn-primary\" onclick=\"runImport()\">Import bookmarks and history from Firefox</button>"),
              "the button says what the first profile brings in");
        CHECK(has(page, "data-has=\"bhp\" data-browser=\"Firefox\"") && has(page, "data-has=\"b\" data-browser=\"Brave\""), "each profile lists what it has");
        CHECK(has(page, "function updImportBtn()") && has(page, "onchange=\"updImportBtn()\"") && has(page, "b.textContent='Import '+"), "the button text follows the choices");
        const std::string none = hy::build_import_page_html({}, cfg, true, true);
        CHECK(has(none, "<strong>Firefox</strong> <span class=\"muted\">&middot; Not installed</span>") && !has(none, "Found profile") && !has(none, "id=\"import-btn\" class"),
              "nothing found: every browser is Not installed, no import button");
        CHECK(hy::import_what_text(true, true, true) == "bookmarks, history and passwords" && hy::import_what_text(true, false, false) == "bookmarks" &&
                  hy::import_what_text(false, true, true) == "history and passwords" && hy::import_what_text(false, false, false).empty(),
              "import_what_text joins the kinds");
        // every browser data_import can detect is in the known list
        for (const char* n : {"Google Chrome", "Chromium", "Brave", "Microsoft Edge", "Vivaldi", "Opera", "Firefox", "LibreWolf", "Floorp", "Zen"}) {
            bool in = false;
            for (const auto& k : hy::import_known_browsers()) in = in || k == n;
            CHECK(in, std::string("known browser ") + n);
        }
        hy::data_import::SourceProfile hostile = ch;
        hostile.browser = "<img src=x onerror=1>\"";
        const std::string hp = hy::build_import_page_html({hostile}, cfg, false, false);
        CHECK(!has(hp, "<img src=x onerror=1>") && has(hp, "data-browser=\"&lt;img src=x onerror=1&gt;&quot;\""), "a hostile browser name is escaped in text and attribute");
    }

    // ---- B46 slash focuses search ----
    {
        const std::vector<hy::VaultEntry> vault = {hy::VaultEntry{}};
        hy::UserConfig on = cfg;
        on.password_manager_enabled = true;
        struct P { std::string html; const char* id; };
        hy::ReadingList rl;
        const P pages[] = {{hy::build_downloads_page_html({}, cfg), "dl-q"}, {hy::build_history_page_html({"https://a.example/"}, cfg), "hist-q"},
                           {hy::build_passwords_page_html(true, true, vault, on, ""), "pw-q"}, {hy::build_reading_page_html(rl, cfg, 1000), "reading-search"}};
        for (const auto& p : pages) {
            CHECK(has(p.html, std::string("document.getElementById('") + p.id + "')") && has(p.html, "e.key!=='/'") && has(p.html, "e.key!=='Escape'") &&
                      has(p.html, "n==='INPUT'||n==='TEXTAREA'"),
                  std::string("slash and Esc script present for ") + p.id);
        }
        CHECK(has(pages[0].html, "id=\"dl-q\"") && has(pages[1].html, "id=\"hist-q\"") && has(pages[2].html, "id=\"pw-q\""), "the search boxes exist");
        CHECK(has(pages[2].html, "Clear search") && has(pages[2].html, "data-pw"), "passwords page filters its rows and has a no-match state");
        // Esc clears the box and tells the page so the list is shown again.
        CHECK(has(hy::slash_focus_script("x"), "q.value='';q.dispatchEvent(new Event('input'))"), "Esc clears and refreshes the list");
    }

    // ---- FIX-5b local-AI memory text comes from one place ----
    {
        namespace ai = hy::ai;
        const ai::Tier& smallest = ai::tiers().front();
        const std::string need = ai::free_ram_needed_text(smallest);  // e.g. "4.0 GB"
        // The refusal reason names the same figure the page states.
        ai::Hardware hw;
        hw.disk_free_mb = 50000;
        hw.ram_free_mb = 3584;  // exactly 3.5 GB
        const ai::TierChoice no = ai::pick_tier(hw);
        CHECK(!no.ok && has(no.reason, "needs about " + need + " free RAM, you have 3.5 GB"), "refusal reason: " + no.reason);
        const std::string page = hy::build_ai_page_html(cfg);
        CHECK(has(page, hy::extra_html_escape(ai::local_ram_note())) && has(ai::local_ram_note(), need), "AI page note states the same requirement as the refusal");
        // The need always reads higher than what the refused user has, whatever the free memory.
        for (std::uint64_t free_mb = 0; free_mb < ai::free_ram_needed_mb(smallest); free_mb += 37) {
            hw.ram_free_mb = free_mb;
            const ai::TierChoice c = ai::pick_tier(hw);
            const std::string have = ai::gb_text_down(free_mb);
            CHECK(!c.ok && c.reason == "needs about " + need + " free RAM, you have " + have + " GB", "reason at " + std::to_string(free_mb) + " MB: " + c.reason);
            CHECK(std::stod(have) < std::stod(need), "the amount the user has reads lower than the need (" + have + " vs " + need + ")");
        }
        hw.ram_free_mb = ai::free_ram_needed_mb(smallest);
        CHECK(ai::pick_tier(hw).ok && ai::pick_tier(hw).tier.name == smallest.name, "exactly the stated amount of free RAM picks the smallest model");
        hw.ram_free_mb = ai::free_ram_needed_mb(smallest) - 1;
        CHECK(!ai::pick_tier(hw).ok, "one MB less does not");
        // Every model in the list shows its own requirement, from the same table.
        for (const auto& t : ai::tiers()) {
            CHECK(has(page, "value=\"" + t.model + "\">" + ai::tier_model_label(t) + "</option>"), "model list entry for " + t.model);
            CHECK(has(ai::tier_model_label(t), "needs about " + ai::free_ram_needed_text(t) + " free RAM"), "label states the free RAM for " + t.model);
        }
        CHECK(ai::tier_model_label(smallest).rfind("Tiny: qwen2.5 1.5B", 0) == 0, "model labels keep their names");
        // Units: one GB is 1024 MB, a need rounds up and an amount you have rounds down.
        CHECK(ai::gb_text_up(1024) == "1.0" && ai::gb_text_up(1025) == "1.1" && ai::gb_text_down(1025) == "1.0" && ai::gb_text_near(1536) == "1.5", "GB text rounding");
        CHECK(ai::free_ram_needed_mb(smallest) == smallest.need_mb * ai::kFreeRamHeadroomFactor, "the free RAM needed is the model need times the headroom factor");
        // The page script shows the figures the status gives (the same texts), not its own arithmetic.
        CHECK(has(page, "hw.need_text") && has(page, "hw.free_text") && has(page, "hw.total_text") && has(page, "hw.size_text") && !has(page, "/102.4") && !has(page, "size_mb/100"),
              "the AI page shows the status texts, with no second calculation");
    }

    return 0;
}
