// Tests for "bookmarks that cannot get lost": merging what several windows save, the daily backups, restoring one and
// the "Backups" section of the bookmarks page. Two BookmarkManager objects on one folder stand for two windows.
// Included by tests/test_suite.cpp after the CHECK macro; every path comes from test_tmp_path().
#include "../src/bookmark_backups.hpp"
#include "../src/bookmark_merge.hpp"

namespace b2_09 {

namespace kept = horeyeus::bookmark_backups;

static std::string url(int i) { return "https://k" + std::to_string(i) + ".example/"; }

// Three bookmarks as the file holds them: two at the top level, one in "News" with a keyword.
static std::string three() {
    return url(0) + "\tZero\t2026-12-20 10:00\n" + url(1) + "\tOne\t2026-12-21 11:00\n" + url(2) +
           "\tTwo\t2026-12-22 12:00\tNews\ttwo\n";
}

static void put(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

static std::string get(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

static void seed(const fs::path& dir) {
    fs::remove_all(dir);
    put(dir / "bookmarks.tsv", three());
}

static std::string state(const horeyeus::BookmarkManager& bm) {
    std::string out;
    for (const auto& b : bm.page_bookmarks()) out += b.url + "|" + b.title + "|" + b.added_at + "|" + b.folder + "|" + b.keyword + "\n";
    return out;
}

static std::string reloaded(const fs::path& dir) {
    horeyeus::BookmarkManager again;
    again.init(dir.string());
    return state(again);
}

static const horeyeus::PageBookmark* find(const horeyeus::BookmarkManager& bm, const std::string& address) {
    for (const auto& b : bm.page_bookmarks())
        if (b.url == address) return &b;
    return nullptr;
}

static std::vector<std::string> backups(const fs::path& dir) { return kept::names(kept::folder(dir.string())); }

static size_t count(const std::string& text, const std::string& needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) ++n;
    return n;
}

static horeyeus::PageBookmark mark(const std::string& address, const std::string& title) {
    horeyeus::PageBookmark b;
    b.url = address;
    b.title = title;
    b.added_at = "2026-12-20 10:00";
    return b;
}

// Two windows that both read the three bookmarks.
struct Windows {
    horeyeus::BookmarkManager a, b;
    explicit Windows(const fs::path& dir) {
        seed(dir);
        a.init(dir.string());
        b.init(dir.string());
    }
};

}  // namespace b2_09

static int run_b2_09_tests() {
    namespace kept = horeyeus::bookmark_backups;
    namespace bulk = horeyeus::bookmarks_bulk;
    namespace merging = horeyeus::bookmark_merge;
    using b2_09::find;
    using b2_09::get;
    using b2_09::put;
    using b2_09::state;
    using b2_09::url;
    const fs::path dir = test_tmp_path("b2-09");
    const fs::path file = dir / "bookmarks.tsv";
    const fs::path store = dir / "bookmark-backups";

    // ---- what each window adds stays ----
    {
        b2_09::Windows w(dir);
        w.a.add_or_update_page("https://a.example/", "From A");
        w.b.add_or_update_page("https://b.example/", "From B");
        CHECK(find(w.b, "https://a.example/") && find(w.b, "https://b.example/") && w.b.page_bookmarks().size() == 5,
              "b2-09: what A added survives B's save, and B knows it");
        CHECK(b2_09::reloaded(dir) == state(w.b), "b2-09: the file is what the window that saved last shows");
        w.a.add_or_update_page("https://c.example/", "Also A");
        CHECK(w.a.page_bookmarks().size() == 6 && b2_09::reloaded(dir) == state(w.a), "b2-09: A learns B's bookmark with its next change");
    }

    // ---- removed stays removed ----
    {
        b2_09::Windows w(dir);
        CHECK(w.a.remove_page(url(1)), "b2-09: A removes one");
        w.b.add_or_update_page("https://b.example/", "From B");
        CHECK(!find(w.b, url(1)) && find(w.b, "https://b.example/") && b2_09::reloaded(dir) == state(w.b),
              "b2-09: deleted in A, added in B: the deleted one stays deleted");
    }

    // ---- different bookmarks ----
    {
        b2_09::Windows w(dir);
        CHECK(w.a.move_to_folder(url(0), "Work"), "b2-09: A moves one");
        CHECK(w.b.update(url(1), "Renamed", url(1)), "b2-09: B renames another");
        CHECK(find(w.b, url(0))->folder == "Work" && find(w.b, url(1))->title == "Renamed" && b2_09::reloaded(dir) == state(w.b),
              "b2-09: a move in A and a rename in B both stay");
    }

    // ---- the same bookmark ----
    {
        b2_09::Windows w(dir);
        w.a.update(url(1), "From A", url(1));
        w.b.update(url(1), "From B", url(1));
        CHECK(find(w.b, url(1))->title == "From B" && b2_09::reloaded(dir) == state(w.b), "b2-09: changed in both, the later change wins");
    }
    {
        b2_09::Windows w(dir);
        w.a.update(url(1), "Changed", url(1));
        w.b.remove_page(url(1));
        CHECK(find(w.b, url(1)) && find(w.b, url(1))->title == "Changed" && b2_09::reloaded(dir) == state(w.b),
              "b2-09: changed in A, then deleted in B: the changed one stays");
        b2_09::Windows v(dir);
        v.b.remove_page(url(1));
        v.a.update(url(1), "Changed", url(1));
        CHECK(find(v.a, url(1)) && find(v.a, url(1))->title == "Changed" && b2_09::reloaded(dir) == state(v.a),
              "b2-09: deleted in B, then changed in A: the changed one stays");
    }

    // ---- a keyword given in both ----
    {
        b2_09::Windows w(dir);
        CHECK(w.a.set_keyword(url(1), "w"), "b2-09: A takes the keyword");
        CHECK(w.b.set_keyword(url(0), "w"), "b2-09: B gives it to an earlier bookmark");
        CHECK(find(w.b, url(0))->keyword == "w" && find(w.b, url(1))->keyword.empty() && b2_09::reloaded(dir) == state(w.b),
              "b2-09: the keyword stays with the earlier bookmark");
        b2_09::Windows v(dir);
        v.a.set_keyword(url(0), "w");
        CHECK(!v.b.set_keyword(url(1), "w"), "b2-09: a later bookmark is told it did not get the keyword");
        CHECK(find(v.b, url(0))->keyword == "w" && find(v.b, url(1))->keyword.empty(), "b2-09: the earlier one keeps it");
    }

    // ---- bulk delete while another window adds ----
    {
        b2_09::Windows w(dir);
        w.b.add_or_update_page("https://b.example/", "From B");
        const bulk::Outcome done = bulk::apply(w.a, *bulk::parse("{\"op\":\"delete\",\"urls\":[\"" + url(0) + "\",\"" + url(1) + "\"]}"));
        CHECK(done.removed.size() == 2 && !find(w.a, url(0)) && !find(w.a, url(1)) && find(w.a, "https://b.example/") &&
                  b2_09::reloaded(dir) == state(w.a),
              "b2-09: a bulk delete in A keeps what B added");
        b2_09::Windows v(dir);
        v.b.update(url(0), "Changed", url(0));
        const bulk::Outcome partly = bulk::apply(v.a, *bulk::parse("{\"op\":\"delete\",\"urls\":[\"" + url(0) + "\",\"" + url(1) + "\"]}"));
        CHECK(partly.removed == std::vector<std::string>{url(1)} && find(v.a, url(0)), "b2-09: a kept bookmark is not reported as gone");
    }

    // ---- merge alone ----
    {
        const std::vector<horeyeus::PageBookmark> none;
        const std::vector<horeyeus::PageBookmark> one = {b2_09::mark("https://x.example/", "X")};
        CHECK(merging::merge(none, none, none).empty() && merging::merge(one, none, one).empty() && merging::merge(one, one, none).empty(),
              "b2-09: merge of empty lists and of removals");
        CHECK(merging::same_list(merging::merge(none, one, none), one) && merging::same_list(merging::merge(none, none, one), one),
              "b2-09: merge of additions");
        const std::vector<horeyeus::PageBookmark> twice = {b2_09::mark("https://x.example/", "First"), b2_09::mark("https://x.example/", "Second")};
        CHECK(merging::same_list(merging::merge(twice, twice, twice), twice) && merging::same_list(merging::merge(none, twice, twice), twice) &&
                  merging::merge(twice, none, twice).empty(),
              "b2-09: an address that is twice in the file");
        fs::remove_all(dir);
        put(file, url(0) + "\tFirst\t2026-12-20 10:00\n" + url(0) + "\tSecond\t2026-12-20 10:00\n");
        horeyeus::BookmarkManager a, b;
        a.init(dir.string());
        b.init(dir.string());
        a.add_or_update_page("https://a.example/", "A");
        b.add_or_update_page("https://b.example/", "B");
        CHECK(b.page_bookmarks().size() == 4, "b2-09: both rows of a double address survive a merge");
    }

    // ---- a file that cannot be read, or only half ----
    {
        fs::remove_all(dir);
        fs::create_directories(file);  // a folder where the file belongs: it cannot be read
        horeyeus::BookmarkManager late;
        late.init(dir.string());
        CHECK(late.add_or_update_page("https://late.example/", "Late") && fs::is_directory(file), "b2-09: an unreadable file is not replaced");
        fs::remove_all(file);
        put(file, b2_09::three());
        late.add_or_update_page("https://later.example/", "Later");
        CHECK(late.page_bookmarks().size() == 5 && find(late, url(2)) && find(late, "https://late.example/") && b2_09::reloaded(dir) == state(late),
              "b2-09: a window that could not read the list does not count as one with no bookmarks");
    }
    {
        b2_09::Windows w(dir);
        put(file, url(0) + "\tZero\t2026-12-20 10:00\n" + url(1) + "\tOn");
        w.a.add_or_update_page("https://a.example/", "From A");
        CHECK(w.a.page_bookmarks().size() == 4 && find(w.a, url(1))->title == "One" && find(w.a, url(2)) && b2_09::reloaded(dir) == state(w.a),
              "b2-09: a half file removes nothing");
        CHECK(fs::exists(dir / "bookmarks.tsv.damaged"), "b2-09: a copy of the damaged file is kept");
        for (const auto& name : b2_09::backups(dir))
            CHECK(kept::count_bookmarks(get(store / name)) == 3, "b2-09: a backup never holds the half list");
    }

    // ---- the first change of a day ----
    {
        b2_09::seed(dir);
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        CHECK(b2_09::backups(dir).empty(), "b2-09: reading makes no backup");
        bm.add_or_update_page(url(0), "Zero");
        CHECK(b2_09::backups(dir).empty() && get(file) == b2_09::three(), "b2-09: no change, no backup and no write");
        bm.add_or_update_page("https://a.example/", "A");
        const std::vector<std::string> first = b2_09::backups(dir);
        CHECK(first.size() == (kept::kAutomatic ? 1u : 0u), "b2-09: the first change of a day makes one backup");
        if (kept::kAutomatic) CHECK(get(store / first[0]) == b2_09::three(), "b2-09: the backup is the list as it was");
        bm.add_or_update_page("https://b.example/", "B");
        CHECK(b2_09::backups(dir) == first, "b2-09: the second change makes none");

        fs::remove_all(dir);
        horeyeus::BookmarkManager fresh;
        fresh.init(dir.string());
        fresh.add_or_update_page("https://a.example/", "A");
        CHECK(b2_09::backups(dir).empty(), "b2-09: an empty list is never backed up");
#ifndef _WIN32
        b2_09::seed(dir);
        horeyeus::BookmarkManager modes;
        modes.init(dir.string());
        modes.add_or_update_page("https://a.example/", "A");
        const std::string made = kept::keep(store, b2_09::three(), 1800000000);
        const auto open_to_others = fs::perms::group_all | fs::perms::others_all;
        CHECK((fs::status(file).permissions() & open_to_others) == fs::perms::none &&
                  (fs::status(store / made).permissions() & open_to_others) == fs::perms::none &&
                  (fs::status(store).permissions() & open_to_others) == fs::perms::none,
              "b2-09: the file, the backups and their folder are owner-only");
#endif
    }

    // ---- the newest ten ----
    {
        fs::remove_all(dir);
        for (int d = 10; d <= 20; ++d) put(store / ("bookmarks-202612" + std::to_string(d) + "-090000.tsv"), b2_09::three());
        kept::prune(store, 10);
        CHECK(b2_09::backups(dir).size() == 10 && !fs::exists(store / "bookmarks-20261210-090000.tsv"), "b2-09: eleven backups become ten");
        put(store / "bookmarks-20261221-090000.tsv", "not a bookmark\n");
        kept::prune(store, 10);
        CHECK(b2_09::backups(dir).size() == 11 && fs::exists(store / "bookmarks-20261211-090000.tsv"),
              "b2-09: a damaged backup does not push out a good one");
        const std::string old = kept::keep(store, b2_09::three(), 1500000000);
        kept::prune(store, 10, old);
        CHECK(!old.empty() && fs::exists(store / old), "b2-09: the backup just made stays whatever the clock says");

        const std::string now = kept::keep(store, b2_09::three(), 1800000000);
        const std::string other = kept::keep(store, url(0) + "\tOther\t2026-12-20 10:00\n", 1800000000);
        CHECK(!now.empty() && !other.empty() && now != other && get(store / now) == b2_09::three(),
              "b2-09: two backups of one second never share a file");
        CHECK(kept::before_change(store, b2_09::three(), 1800000000).empty() && kept::before_change(store, "", 1900000000).empty() &&
                  kept::before_change(store, "garbage\n", 1900000000).empty() && !kept::before_change(store, b2_09::three(), 1900000000).empty(),
              "b2-09: one backup a day, none of an empty or broken list");
    }

    // ---- names ----
    {
        CHECK(kept::valid_name("bookmarks-20261224-090000.tsv"), "b2-09: the form of a backup name");
        for (const char* bad : {"../x", "bookmarks-2026122-090000.tsv", "bookmarks-2026122a-090000.tsv", "bookmarks-YYYYMMDD-HHMMSS.tsv",
                                "../bookmarks-20261224-090000.tsv", "/etc/bookmarks-20261224-090000.tsv", "bookmarks-20261224-090000.tsv.tmp",
                                "bookmarks-20261224_090000.tsv", ""})
            CHECK(!kept::valid_name(bad), std::string("b2-09: not a backup name: ") + bad);
        CHECK(kept::when_text("bookmarks-20261224-090000.tsv") == "24 December 2026, 09:00" &&
                  kept::when_text("bookmarks-20270105-181500.tsv") == "5 January 2027, 18:15",
              "b2-09: date and time in words");
    }

    // ---- restore ----
    {
        b2_09::seed(dir);
        put(store / "bookmarks-20261224-090000.tsv", b2_09::three());
        horeyeus::BookmarkManager a, b;
        a.init(dir.string());
        const std::string then = state(a);
        a.move_to_folder(url(0), "Work");
        a.set_keyword(url(2), "");
        a.remove_page(url(1));
        a.add_or_update_page("https://a.example/", "A");
        b.init(dir.string());
        const std::string before_restore = get(file);
        const std::vector<std::string> had = b2_09::backups(dir);
        const auto done = a.restore_backup("bookmarks-20261224-090000.tsv");
        CHECK(done.status == horeyeus::BookmarkManager::RestoreStatus::Done && done.count == 3 &&
                  done.removed == std::vector<std::string>{"https://a.example/"},
              "b2-09: restore reports the count and what is gone");
        CHECK(state(a) == then && get(file) == b2_09::three() && !a.can_restore(),
              "b2-09: folders, order, dates and keywords are as they were, and Undo is forgotten");
        bool found = false;
        for (const auto& name : b2_09::backups(dir))
            if (std::find(had.begin(), had.end(), name) == had.end()) found = get(store / name) == before_restore;
        CHECK(found, "b2-09: the list from before the restore is backed up");
        b.add_or_update_page("https://b.example/", "B");
        CHECK(!find(b, "https://a.example/") && find(b, url(1)) && find(b, url(2))->keyword == "two" && find(b, url(0))->folder.empty(),
              "b2-09: a window that was open during the restore does not undo it");

        const std::string now = get(file);
        put(store / "bookmarks-20261220-090000.tsv", "\x01\x02 nothing here\n");
        CHECK(a.restore_backup("bookmarks-20261220-090000.tsv").status == horeyeus::BookmarkManager::RestoreStatus::Unreadable &&
                  a.restore_backup("bookmarks-20261101-090000.tsv").status == horeyeus::BookmarkManager::RestoreStatus::Missing &&
                  a.restore_backup("../bookmarks.tsv").status == horeyeus::BookmarkManager::RestoreStatus::Missing && get(file) == now,
              "b2-09: a damaged, missing or wrongly named backup changes nothing");

        const auto request = bulk::parse("{\"op\":\"restore\",\"backup\":\"bookmarks-20261224-090000.tsv\"}");
        CHECK(request && bulk::apply(a, *request).message == "Restored 3 bookmarks", "b2-09: the restore message");
        CHECK(bulk::apply(a, *bulk::parse("{\"op\":\"restore\",\"backup\":\"bookmarks-20261220-090000.tsv\"}")).message ==
                      "This backup cannot be read. Nothing was changed." &&
                  bulk::apply(a, *bulk::parse("{\"op\":\"restore\",\"backup\":\"bookmarks-20261101-090000.tsv\"}")).message ==
                      "This backup no longer exists.",
              "b2-09: the messages for a damaged and a missing backup");
    }

    // ---- delete all backups, and refused messages ----
    {
        b2_09::seed(dir);
        put(store / "bookmarks-20261224-090000.tsv", b2_09::three());
        put(store / "bookmarks-20261225-181500.tsv", b2_09::three());
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        const auto request = bulk::parse("{\"op\":\"delete-backups\"}");
        CHECK(request && bulk::apply(bm, *request).message == "Deleted 2 backups" && b2_09::backups(dir).empty() &&
                  get(file) == b2_09::three(),
              "b2-09: delete all backups leaves the bookmarks");
        for (const char* bad : {"{\"op\":\"drop-backups\"}", "{\"op\":\"delete-backups\",\"urls\":[\"a\"]}", "{\"op\":\"restore\"}",
                                "{\"op\":\"restore\",\"backup\":\"../x\"}", "{\"op\":\"restore\",\"backup\":1}",
                                "{\"op\":\"restore\",\"backup\":\"bookmarks-20261224-090000.tsv\",\"x\":1}"})
            CHECK(!bulk::parse(bad), std::string("b2-09: refused: ") + bad);
    }

    // ---- the section of the page ----
    {
        b2_09::seed(dir);
        const horeyeus::UserConfig cfg;
        const std::string none = kept::section_html(store, 3);
        CHECK(none.find("The first backup is made with your next change.") != std::string::npos &&
                  none.find("<summary>Backups</summary>") != std::string::npos && none.find("id=\"bk-all\"") == std::string::npos,
              "b2-09: the section without a backup");
        put(store / "bookmarks-20261224-090000.tsv", url(0) + "\t<script>alert(1)</script>\t2026-12-20 10:00\n");
        put(store / "bookmarks-20261225-181500.tsv", b2_09::three());
        put(store / "bookmarks-20261223-090000.tsv", "broken\n");
        const std::string two = kept::section_html(store, 3);
        CHECK(two.find("<summary>Backups (3)</summary>") != std::string::npos &&
                  two.find("25 December 2026, 18:15") < two.find("24 December 2026, 09:00") &&
                  two.find("3 bookmarks</span>") != std::string::npos && two.find("1 bookmark</span>") != std::string::npos &&
                  two.find("Delete all backups") != std::string::npos,
              "b2-09: backups newest first with their numbers");
        CHECK(two.find("Cannot be read") != std::string::npos && b2_09::count(two, "aria-label=\"Restore the backup from") == 2,
              "b2-09: a backup that cannot be read has no Restore button");
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        const std::string page = horeyeus::build_bookmarks_page_html(bm, cfg);
        const size_t section = page.find("<details class=\"card\" id=\"bm-backups\"");
        CHECK((section != std::string::npos) == kept::kAutomatic, "b2-09: the section is drawn on Linux only");
        if (kept::kAutomatic) CHECK(section < page.find("<footer>"), "b2-09: the section stands before the footer");
        bm.restore_backup("bookmarks-20261224-090000.tsv");
        const std::string safe = horeyeus::build_bookmarks_page_html(bm, cfg);
        CHECK(safe.find("<script>alert(1)") == std::string::npos && safe.find("&lt;script&gt;alert(1)") != std::string::npos,
              "b2-09: titles from a backup are escaped");
    }

    fs::remove_all(dir);
    return 0;
}
