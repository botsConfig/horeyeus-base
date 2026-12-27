// Tests for "manage many bookmarks at once": the bulk methods of BookmarkManager, the bookmarks-bulk: message and the
// selecting controls of the bookmarks page. Included by tests/test_suite.cpp after the CHECK macro. Every path lives
// under horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/bookmarks_bulk.hpp"

namespace b1_10 {

// Six bookmarks, saved order b0..b5: two at the top level, three in "News", one in "Work"; b2 has a keyword.
static void seed(horeyeus::BookmarkManager& bm, const fs::path& dir) {
    fs::remove_all(dir);
    bm.init(dir.string());
    for (int i = 5; i >= 0; --i) bm.add_or_update_page("https://b" + std::to_string(i) + ".example/", "Title " + std::to_string(i));
    for (int i : {2, 3, 4}) bm.move_to_folder("https://b" + std::to_string(i) + ".example/", "News");
    bm.move_to_folder("https://b5.example/", "Work");
    bm.set_keyword("https://b2.example/", "two");
}

static std::string url(int i) { return "https://b" + std::to_string(i) + ".example/"; }

// One line per bookmark, every field.
static std::string state(const horeyeus::BookmarkManager& bm) {
    std::string out;
    for (const auto& b : bm.page_bookmarks()) out += b.url + "|" + b.title + "|" + b.added_at + "|" + b.folder + "|" + b.keyword + "\n";
    return out;
}

static std::string folders_of(const horeyeus::BookmarkManager& bm) {
    std::string out;
    for (const auto& b : bm.page_bookmarks()) out += (b.folder.empty() ? std::string("-") : b.folder) + " ";
    return out;
}

// What a manager started on the same folder sees.
static std::string reloaded(const fs::path& dir) {
    horeyeus::BookmarkManager again;
    again.init(dir.string());
    return state(again);
}

static size_t count(const std::string& text, const std::string& needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) ++n;
    return n;
}

}  // namespace b1_10

static int run_b1_10_tests() {
    namespace bulk = horeyeus::bookmarks_bulk;
    using b1_10::seed;
    using b1_10::state;
    using b1_10::url;
    const fs::path dir = test_tmp_path("b1-10");

    // ---- move_many ----
    {
        horeyeus::BookmarkManager bm;
        seed(bm, dir);
        CHECK(b1_10::folders_of(bm) == "- - News News News Work ", "b1-10: the seeded folders");
        std::string before = state(bm);
        CHECK(bm.move_many({url(0), url(2), url(2), "https://unknown.example/"}, "Later") == 2, "b1-10: move_many counts known addresses once");
        CHECK(b1_10::folders_of(bm) == "Later - Later News News Work ", "b1-10: move_many to a new folder");
        CHECK(bm.page_bookmarks()[2].keyword == "two" && bm.page_bookmarks()[2].title == "Title 2" && bm.page_bookmarks()[0].url == url(0) &&
                  b1_10::reloaded(dir) == state(bm),
              "b1-10: order, title and keyword survive a move, also on disk");
        CHECK(bm.move_many({url(0), url(2)}, "") == 2 && b1_10::folders_of(bm) == "- - - News News Work ", "b1-10: move_many to the top level");
        CHECK(bm.move_many({url(3)}, "News") == 1, "b1-10: a bookmark already there still counts");
        before = state(bm);
        CHECK(bm.move_many({"https://unknown.example/"}, "News") == 0 && bm.move_many({}, "News") == 0 &&
                  bm.move_many({url(0)}, "a\nb") == 0 && bm.move_many({url(0)}, std::string(81, 'x')) == 0 && state(bm) == before,
              "b1-10: unknown addresses and invalid names change nothing");
#ifndef _WIN32
        CHECK((fs::status(dir / "bookmarks.tsv").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none,
              "b1-10: the bookmark file stays owner-only");
#endif
    }

    // ---- remove_many ----
    {
        horeyeus::BookmarkManager bm;
        seed(bm, dir);
        CHECK(bm.remove_page(url(1)) && bm.can_restore(), "b1-10: a single removal can be undone");
        CHECK(bm.remove_many({"https://unknown.example/"}) == 0 && bm.can_restore(), "b1-10: removing nothing keeps the undo");
        CHECK(bm.remove_many({url(0), url(2), url(2), "https://unknown.example/"}) == 2 && bm.page_bookmarks().size() == 3,
              "b1-10: remove_many removes the known addresses");
        CHECK(!bm.can_restore() && !bm.restore_last_removed() && bm.page_bookmarks().size() == 3, "b1-10: the old undo is gone afterwards");
        CHECK(b1_10::reloaded(dir) == state(bm), "b1-10: remove_many is saved");
    }

    // ---- rename_folder ----
    {
        horeyeus::BookmarkManager bm;
        seed(bm, dir);
        CHECK(bm.rename_folder("News", "Daily") == 3 && b1_10::folders_of(bm) == "- - Daily Daily Daily Work ", "b1-10: rename to a new name");
        CHECK(bm.rename_folder("Daily", "Work") == 3 && b1_10::folders_of(bm) == "- - Work Work Work Work " &&
                  bm.page_bookmarks()[2].keyword == "two" && b1_10::reloaded(dir) == state(bm),
              "b1-10: rename to an existing name merges and is saved");
        const std::string before = state(bm);
        CHECK(bm.rename_folder("Work", "Work") == 0 && bm.rename_folder("Work", "  Work ") == 0 && bm.rename_folder("Gone", "New") == 0 &&
                  bm.rename_folder("", "New") == 0 && bm.rename_folder("Work", "a\tb") == 0 &&
                  bm.rename_folder("Work", std::string(81, 'x')) == 0 && state(bm) == before,
              "b1-10: itself, unknown, top level as source and invalid names change nothing");
        CHECK(bm.rename_folder("Work", "") == 4 && b1_10::folders_of(bm) == "- - - - - - ", "b1-10: an empty name means the top level");
    }

    // ---- the message ----
    {
        using Op = bulk::Request::Op;
        const auto move = bulk::parse(R"({"op":"move","urls":["https://a.example/"],"folder":"News"})");
        CHECK(move && move->op == Op::Move && move->urls.size() == 1 && move->urls[0] == "https://a.example/" && move->folder == "News",
              "b1-10: the move form");
        const auto top = bulk::parse(R"({"op":"move","urls":["https://a.example/"],"folder":""})");
        CHECK(top && top->folder.empty(), "b1-10: move to the top level");
        const auto del = bulk::parse(R"({"op":"delete","urls":["a","b"]})");
        CHECK(del && del->op == Op::Delete && del->urls.size() == 2, "b1-10: the delete form");
        const auto ren = bulk::parse(R"({"op":"rename-folder","folder":"Old","to":" New "})");
        CHECK(ren && ren->op == Op::RenameFolder && ren->folder == "Old" && ren->to == "New", "b1-10: the rename form trims the name");
        const auto keep = bulk::parse(R"({"op":"remove-folder","folder":"Old","delete":false})");
        const auto wipe = bulk::parse(R"({"op":"remove-folder","folder":"Old","delete":true})");
        CHECK(keep && keep->op == Op::RemoveFolder && !keep->delete_bookmarks && wipe && wipe->delete_bookmarks, "b1-10: the remove form");

        const char* bad[] = {
            // missing key
            R"({"op":"move","urls":["a"]})", R"({"op":"move","folder":"N"})", R"({"urls":["a"],"folder":"N"})", R"({"op":"delete"})",
            R"({"op":"rename-folder","folder":"Old"})", R"({"op":"rename-folder","to":"New"})", R"({"op":"remove-folder","folder":"Old"})",
            R"({"op":"remove-folder","delete":true})",
            // unknown or extra key
            R"({"op":"move","urls":["a"],"folder":"N","x":1})", R"({"op":"delete","urls":["a"],"folder":"N"})",
            R"({"op":"rename-folder","folder":"Old","to":"New","x":1})", R"({"op":"remove-folder","folder":"Old","delete":true,"x":1})",
            R"({"op":"move","urls":["a"],"to":"N"})", R"({"op":"open","urls":["a"]})",
            // wrong type
            R"({"op":"move","urls":"a","folder":"N"})", R"({"op":"move","urls":[1],"folder":"N"})", R"({"op":"move","urls":["a"],"folder":null})",
            R"({"op":"delete","urls":{"a":1}})", R"({"op":"delete","urls":[["a"]]})", R"({"op":"rename-folder","folder":1,"to":"N"})",
            R"({"op":"rename-folder","folder":"O","to":[]})", R"({"op":"remove-folder","folder":"Old","delete":"true"})",
            R"({"op":"remove-folder","folder":"Old","delete":1})", R"({"op":1,"urls":["a"]})",
            // empty list, empty address, invalid folder names
            R"({"op":"delete","urls":[]})", R"({"op":"move","urls":[],"folder":"N"})", R"({"op":"delete","urls":[""]})",
            R"({"op":"move","urls":["a"],"folder":"a\nb"})", R"({"op":"rename-folder","folder":"","to":"N"})",
            R"({"op":"rename-folder","folder":"O","to":"  "})", R"({"op":"remove-folder","folder":"","delete":false})",
            // not this kind of JSON
            "", "[]", "\"delete\"", "{", R"({"op":"delete","urls":["a"]}x)"};
        for (const char* text : bad) CHECK(!bulk::parse(text), std::string("b1-10: refused: ") + text);
        CHECK(!bulk::parse("{\"op\":\"rename-folder\",\"folder\":\"O\",\"to\":\"" + std::string(81, 'x') + "\"}"), "b1-10: a name over 80 bytes");

        auto list = [](size_t n) {
            std::string s = "[";
            for (size_t i = 0; i < n; ++i) s += std::string(i ? "," : "") + "\"u" + std::to_string(i) + "\"";
            return s + "]";
        };
        CHECK(bulk::parse("{\"op\":\"delete\",\"urls\":" + list(500) + "}") && !bulk::parse("{\"op\":\"delete\",\"urls\":" + list(501) + "}") &&
                  !bulk::parse("{\"op\":\"move\",\"urls\":" + list(501) + ",\"folder\":\"N\"}"),
              "b1-10: 500 addresses at most");
    }

    // ---- what happens and what is said ----
    {
        using Op = bulk::Request::Op;
        const std::string gone = "These bookmarks no longer exist";
        const std::string unknown = "https://unknown.example/";
        horeyeus::BookmarkManager bm;
        auto run = [&](Op op, std::vector<std::string> urls, const std::string& folder, const std::string& to = std::string(), bool wipe = false) {
            bulk::Request r;
            r.op = op;
            r.urls = std::move(urls);
            r.folder = folder;
            r.to = to;
            r.delete_bookmarks = wipe;
            return bulk::apply(bm, r);
        };

        seed(bm, dir);
        CHECK(run(Op::Move, {unknown}, "News").message == gone, "b1-10: move, none left");
        CHECK(run(Op::Move, {url(0), unknown}, "News").message == "Moved 1 bookmark to News", "b1-10: move, one, the true number");
        CHECK(run(Op::Move, {url(0), url(1)}, "News").message == "Moved 2 bookmarks to News", "b1-10: move, several");
        CHECK(run(Op::Move, {url(0), url(1)}, "").message == "Moved 2 bookmarks to the top level", "b1-10: move to the top level");

        CHECK(run(Op::Delete, {unknown}, "").message == gone, "b1-10: delete, none left");
        const auto one = run(Op::Delete, {url(0), unknown}, "");
        CHECK(one.message == "Deleted 1 bookmark" && one.removed == std::vector<std::string>{url(0)}, "b1-10: delete, one");
        const auto two = run(Op::Delete, {url(1), url(5)}, "");
        CHECK(two.message == "Deleted 2 bookmarks" && two.removed.size() == 2 && bm.page_bookmarks().size() == 3, "b1-10: delete, several");

        seed(bm, dir);
        CHECK(run(Op::RenameFolder, {}, "Gone", "New").message == gone, "b1-10: rename, none left");
        CHECK(run(Op::RenameFolder, {}, "News", "News").message.empty(), "b1-10: an unchanged name says nothing");
        CHECK(run(Op::RenameFolder, {}, "News", "Daily").message == "Renamed folder to Daily", "b1-10: rename");
        CHECK(run(Op::RenameFolder, {}, "Work", "Daily").message == "Put 1 bookmark into Daily", "b1-10: merge one");
        seed(bm, dir);
        CHECK(run(Op::RenameFolder, {}, "News", "Work").message == "Put 3 bookmarks into Work", "b1-10: merge several");

        seed(bm, dir);
        CHECK(run(Op::RemoveFolder, {}, "Gone").message == gone && run(Op::RemoveFolder, {}, "Gone", "", true).message == gone,
              "b1-10: remove folder, none left");
        CHECK(run(Op::RemoveFolder, {}, "Work").message == "Removed the folder Work. 1 bookmark moved to the top level",
              "b1-10: keep one bookmark");
        const auto kept = run(Op::RemoveFolder, {}, "News");
        CHECK(kept.message == "Removed the folder News. 3 bookmarks moved to the top level" && kept.removed.empty() &&
                  bm.page_bookmarks().size() == 6 && bm.folders().empty(),
              "b1-10: keep several bookmarks");
        seed(bm, dir);
        CHECK(run(Op::RemoveFolder, {}, "Work", "", true).message == "Removed the folder Work and 1 bookmark", "b1-10: delete one with its folder");
        const auto wiped = run(Op::RemoveFolder, {}, "News", "", true);
        CHECK(wiped.message == "Removed the folder News and 3 bookmarks" && wiped.removed.size() == 3 && bm.page_bookmarks().size() == 2 &&
                  b1_10::reloaded(dir) == state(bm),
              "b1-10: delete a folder with several bookmarks");
    }

    // ---- the page ----
    {
        horeyeus::UserConfig cfg;
        horeyeus::BookmarkManager bm;
        seed(bm, dir);
        const std::string html = horeyeus::build_bookmarks_page_html(bm, cfg);
        const auto* message = horeyeus::page_messages::find("bookmarks-bulk:");
        CHECK(message && message->ports == horeyeus::page_messages::kLinux, "b1-10: the message is listed for Linux");
        const std::string none = horeyeus::build_bookmarks_page_html(std::vector<horeyeus::BookmarkPageRow>{}, cfg);
#if defined(__linux__) && !defined(__APPLE__)
        CHECK(html.find("id=\"bm-pick\" aria-pressed=\"false\" onclick=\"bmPick(true)\">Select</button>") != std::string::npos &&
                  none.find("onclick=\"bmPick(true)\" disabled>Select</button>") != std::string::npos,
              "b1-10: the Select button, disabled without bookmarks");
        CHECK(b1_10::count(html, "<input type=\"checkbox\" data-pick ") == 6 && b1_10::count(html, "<details class=\"fold-menu\">") == 2 &&
                  html.find("setAttribute('data-pick-folder','')") != std::string::npos && html.find("<summary>News (3)</summary>") != std::string::npos,
              "b1-10: a tick per bookmark, a menu per folder, folder ticks added by the script");
        CHECK(html.find("aria-label=\"Folder menu: News\" title=\"Folder menu\"><svg") != std::string::npos &&
                  html.find("id=\"bm-bar\" role=\"group\" aria-label=\"Selected bookmarks\" hidden>") != std::string::npos &&
                  html.find(">0 selected</span>") != std::string::npos,
              "b1-10: the named folder menu and the hidden bar");
        CHECK(html.find("const BM_BULK_MSG='bookmarks-bulk'") != std::string::npos && html.find(".sel-bar{position:sticky") != std::string::npos,
              "b1-10: the script and the style are on the page");
        CHECK(html.find(".folder .pick-f{display:none;margin:0 var(--s4) 0 var(--s2)") != std::string::npos,
              "b1-10: the folder tick's gap outranks the page's input[type=checkbox] margin");
        CHECK(b1_10::count(html, "data-open-all onclick") == 2, "b1-10: Open all in tabs is unchanged");

        const std::vector<horeyeus::BookmarkPageRow> odd = {{"https://q.example/?a=\"x\"", "A \"q\" <b>", "F \"q\" <b>", "2026-12-25"}};
        const std::string safe = horeyeus::build_bookmarks_page_html(odd, cfg);
        CHECK(safe.find("\"q\" <b>") == std::string::npos && safe.find("<summary>F &quot;q&quot; &lt;b&gt; (1)</summary>") != std::string::npos &&
                  safe.find("aria-label=\"Folder menu: F &quot;q&quot; &lt;b&gt;\"") != std::string::npos &&
                  safe.find("aria-label=\"Select A &quot;q&quot; &lt;b&gt;\"") != std::string::npos,
              "b1-10: titles and folder names are escaped");
#else
        CHECK(html.find("bm-pick") == std::string::npos && html.find("data-pick") == std::string::npos,
              "b1-10: no selecting controls where the message is not handled");
#endif
    }
    fs::remove_all(dir);
    return 0;
}
