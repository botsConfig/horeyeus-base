// Tests for release 2.6.4-3 item 13 "Reading list: open, read, done". Included by tests/test_suite.cpp after the CHECK
// macro.
#include "../src/builtin_extra_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"

static int run_b3_13_tests() {
    namespace rp = horeyeus::reading_page;
    namespace kb = horeyeus::keybinds;
    using horeyeus::ReadingList;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) ++n;
        return n;
    };
    horeyeus::UserConfig cfg;
    cfg.bridge_token = "b313token";
    std::error_code ec;
    auto fresh = [&](const char* name) {
        const auto dir = test_tmp_path(name);
        std::filesystem::remove_all(dir, ec);
        return dir.string();
    };
    auto page = [&](const ReadingList& rl) { return horeyeus::build_reading_page_html(rl, cfg, 100000); };

    // ---- the head line ----
    CHECK(rp::summary_text(0, 0) == "Nothing left to read" && rp::summary_text(0, 5000) == "Nothing left to read", "b3-13: nothing to read");
    CHECK(rp::summary_text(1, 100) == "1 page to read, about 1 minute", "b3-13: one page, one minute");
    CHECK(rp::summary_text(3, 0) == "3 pages to read", "b3-13: no length known");
    CHECK(rp::summary_text(3, 5750) == "3 pages to read, about 25 minutes", "b3-13: pages and minutes");
    CHECK(rp::summary_text(500, 5000000000LL).rfind("500 pages to read, about ", 0) == 0, "b3-13: a very large sum stays a number");

    // ---- 0, 1 and 3 pages; time with none, one and all lengths known ----
    {
        ReadingList rl;
        rl.init(fresh("horeyeus_test_b3_13_count"));
        const std::string none = page(rl);
        CHECK(has(none, "<p id=\"reading-sum\">Pages you saved to read later</p>") && has(none, "Nothing saved yet") && !has(none, "data-view=\"read\"") &&
                  !has(none, "id=\"reading-toast\"") && !has(none, "data-reading data-read"),
              "b3-13: the empty list has no views, rows or message");
        rl.add("https://one.example/", "One", 10);
        const std::string one = page(rl);
        CHECK(has(one, "<p id=\"reading-sum\">1 page to read</p>") && has(one, ">To read (1)</button>") && has(one, ">Read (0)</button>"), "b3-13: one page");
        CHECK(has(one, "data-sum=\"Nothing left to read\""), "b3-13: the head line without the only page");
        rl.add("https://two.example/", "Two", 20);
        rl.add("https://three.example/", "Three", 30);
        CHECK(has(page(rl), "<p id=\"reading-sum\">3 pages to read</p>"), "b3-13: three pages, no length known");
        rl.set_words("https://one.example/", 100);
        CHECK(has(page(rl), "<p id=\"reading-sum\">3 pages to read, about 1 minute</p>"), "b3-13: one length known");
        rl.set_words("https://two.example/", 100);
        rl.set_words("https://three.example/", 100);
        CHECK(has(page(rl), "<p id=\"reading-sum\">3 pages to read, about 2 minutes</p>"), "b3-13: the words are added first and rounded once");

        // ---- the two views hold each page once, newest first ----
        rl.set_read("https://two.example/", true);
        const auto unread = rp::rows(rl, false), read = rp::rows(rl, true);
        CHECK(unread.size() == 2 && unread[0]->url == "https://three.example/" && unread[1]->url == "https://one.example/" && read.size() == 1 &&
                  read[0]->url == "https://two.example/",
              "b3-13: each page in one view, in the order of the list");
        const std::string pg = page(rl);
        CHECK(count(pg, "data-reading data-read=\"0\"") == 2 && count(pg, "data-reading data-read=\"1\"") == 1 &&
                  count(pg, "data-url=\"https://two.example/\"") == 1 && pg.find(">Three</a>") < pg.find(">One</a>"),
              "b3-13: each row once");
        CHECK(has(pg, "data-url=\"https://two.example/\" data-added=\"20\" hidden>"), "b3-13: a read page is not shown at first");
        CHECK(has(pg, "id=\"rd-allread\" hidden>"), "b3-13: All read only when nothing is left");
        rl.set_read("https://one.example/", true);
        rl.set_read("https://three.example/", true);
        const std::string done = page(rl);
        CHECK(has(done, "id=\"rd-allread\"><p class=\"empty-title\">All read</p>") && has(done, ">Show the 3 pages you have read</button>") &&
                  has(done, "<p id=\"reading-sum\">Nothing left to read</p>"),
              "b3-13: nothing left to read leads to Read");
        CHECK(rp::show_read_text(1) == "Show the page you have read", "b3-13: one read page");
    }

    // ---- one button per row, the rest under More ----
    {
        ReadingList rl;
        rl.init(fresh("horeyeus_test_b3_13_row"));
        rl.add("https://row.example/a", "Row", 10);
        const std::string row = rp::row_html(rl.items()[0], 10 + 3 * 86400);
        CHECK(row == "<article class=\"card item\" data-reading data-read=\"0\" data-url=\"https://row.example/a\" data-added=\"10\">"
                     "<span class=\"tile-icon\" aria-hidden=\"true\">R</span><div class=\"copy\"><a class=\"link\" href=\"https://row.example/a\">Row</a>"
                     "<div class=\"meta\"><span>row.example</span><span>&middot;</span><span>added 3 days ago</span></div></div>"
                     "<div class=\"row-btns\"><button type=\"button\" class=\"btn btn-sm\" data-act=\"toggle\" aria-label=\"Done: Row\">Done</button>"
                     "<details class=\"rd-more\"><summary class=\"btn btn-sm\" aria-label=\"More for Row\">More</summary><div class=\"rd-acts\">"
                     "<button type=\"button\" class=\"btn btn-sm btn-del\" data-act=\"remove\" aria-label=\"Remove: Row\">Remove</button>"
                     "</div></details></div></article>",
              "b3-13: the row");
    }

    // ---- titles and addresses are untrusted text ----
    {
        ReadingList rl;
        rl.init(fresh("horeyeus_test_b3_13_text"));
        rl.add("https://markup.example/?q=\"><img>&x=1", "<img src=x onerror=1> \"t\"", 10);
        rl.add("https://user:secret@auth.example/p@th", "", 20);
        const std::string pg = page(rl);
        CHECK(!has(pg, "<img src=x onerror") && !has(pg, "\"><img>") && has(pg, "&lt;img src=x onerror=1&gt; &quot;t&quot;</a>"), "b3-13: markup is escaped");
        CHECK(has(pg, "href=\"https://user:secret@auth.example/p@th\""), "b3-13: the link keeps the full address");
        CHECK(has(pg, ">https://auth.example/p@th</a>") && has(pg, "Done: https://auth.example/p@th\"") && has(pg, "<span>auth.example</span>") &&
                  count(pg, "secret") == 2,
              "b3-13: user name and password are not shown (only the link and the row's address hold them)");
        CHECK(rp::strip_userinfo("HTTP://a@b.example") == "HTTP://b.example" && rp::strip_userinfo("https://b.example/?m=a@c") == "https://b.example/?m=a@c" &&
                  rp::strip_userinfo("mail a@b") == "mail a@b" && rp::strip_userinfo("") == "",
              "b3-13: only the part before the host is taken away");
    }

    // ---- the messages ----
    {
        ReadingList rl;
        rl.init(fresh("horeyeus_test_b3_13_msg"));
        rl.add("https://msg.example/", "M", 10);
        const std::string pg = page(rl);
        for (const char* m : {"post('reading_open:'+", "post('reading_toggle:'+", "post('reading_remove:'+", "post('reading-open-offline:'+"})
            CHECK(has(pg, m), std::string("b3-13: the page sends ") + m);
        bool live = false;
        for (const std::string& p : horeyeus::page_actions::live_page_messages()) live = live || p == "reading_";
        CHECK(live && has(horeyeus::page_actions::route_script("t"), "'reading_'"), "b3-13: a click on a title does not load the page again");
        for (const char* n : {"reading_open:", "reading_toggle:", "reading_remove:", "reading-open-offline:"})
            CHECK(horeyeus::page_messages::find(n) != nullptr, std::string("b3-13: listed message ") + n);
#if defined(__linux__)
        CHECK(rp::leave_url("ab12\"'<") == "perow://act/?t=ab12&back=perow%3A%2F%2Freading%2F", "b3-13: where a removal goes while leaving");
        const auto act = horeyeus::page_actions::parse_act(rp::leave_url("b313token") + "&m=reading_remove%3Ahttps%3A%2F%2Fmsg.example%2F&n=1", "b313token");
        CHECK(act.ok && act.back == "perow://reading/" && act.messages.size() == 1 && act.messages[0] == "reading_remove:https://msg.example/",
              "b3-13: the browser reads it as a message of the reading list");
#endif
        CHECK(rp::leave_url("").empty(), "b3-13: no token, no address");
    }

    // ---- the empty text: the shortcut the browser really has ----
    {
        kb::Keymap keys;
        CHECK(rp::empty_text(rp::read_later_combo(keys)) == "Press " + horeyeus::shortcut_kbd("Ctrl+Shift+D") + " on a page to save it here.",
              "b3-13: the default shortcut");
        keys.overrides["read_later"] = {"ctrl+alt+l"};
        CHECK(rp::empty_text(rp::read_later_combo(keys)) == "Press " + horeyeus::shortcut_kbd("Ctrl+Alt+L") + " on a page to save it here.",
              "b3-13: a changed shortcut");
        keys.overrides["read_later"] = {};
        CHECK(rp::empty_text(rp::read_later_combo(keys)) == "Open the menu on a page and choose Save to reading list, under Page.",
              "b3-13: no shortcut");

        // The page reads the saved shortcuts (the profile of this test run is a throwaway one).
        const std::string root = horeyeus::UserConfig::data_root_dir();
        kb::Keymap before;
        before.load(root);
        kb::Keymap changed = before;
        changed.overrides["read_later"] = {"ctrl+alt+l"};
        CHECK(changed.save(root), "b3-13: shortcuts saved");
        ReadingList empty;
        const bool shown = has(horeyeus::build_reading_page_html(empty, cfg, 1000), "Press " + horeyeus::shortcut_kbd("Ctrl+Alt+L") + " on a page");
        changed.overrides = before.overrides;
        changed.save(root);
        CHECK(shown, "b3-13: the empty page names the saved shortcut");
    }

    // ---- two windows on one list: Done in one, a new page in the other, in either order ----
    for (const bool mark_first : {true, false}) {
        const std::string dir = fresh(mark_first ? "horeyeus_test_b3_13_two_a" : "horeyeus_test_b3_13_two_b");
        ReadingList a, b;
        a.init(dir);
        a.add("https://old.example/", "Old", 10);
        a.add("https://gone.example/", "Gone", 20);
        b.init(dir);
        a.init(dir);
        if (mark_first) {
            CHECK(a.toggle_read("https://old.example/"), "b3-13: A marks read");
            CHECK(b.add("https://new.example/", "New", 30) == ReadingList::AddResult::Added, "b3-13: B adds");
        } else {
            CHECK(b.add("https://new.example/", "New", 30) == ReadingList::AddResult::Added, "b3-13: B adds first");
            CHECK(a.toggle_read("https://old.example/"), "b3-13: A marks read after");
        }
        ReadingList c;
        c.init(dir);
        CHECK(c.items().size() == 3 && c.contains("https://new.example/") && rp::rows(c, true).size() == 1 &&
                  rp::rows(c, true)[0]->url == "https://old.example/",
              "b3-13: both changes are kept");
        // Undo is the same message again.
        CHECK(a.toggle_read("https://old.example/"), "b3-13: Undo");
        c.init(dir);
        CHECK(rp::rows(c, true).empty() && c.items().size() == 3, "b3-13: Undo brings the page back and keeps the other window's page");
        // A page removed in one window stays removed when the other one still shows it and marks it.
        std::string offline;
        CHECK(a.remove("https://gone.example/", offline), "b3-13: A removes");
        b.toggle_read("https://gone.example/");
        c.init(dir);
        CHECK(!c.contains("https://gone.example/") && c.items().size() == 2, "b3-13: it stays removed");
    }
    return 0;
}
