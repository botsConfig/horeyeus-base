// Tests for a bookmark list that another window changes between a lookup and its use, for the session name check and
// for the texts of the bookmarks page. Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/bookmark_edit.hpp"
#include "../src/bookmarks_bulk.hpp"
#include "../src/session_edit.hpp"
#include "../src/whats_new.hpp"

static int run_f05_tests() {
    namespace fs = std::filesystem;
    namespace be = horeyeus::bookmark_edit;
    namespace bb = horeyeus::bookmarks_bulk;
    std::error_code ec;

    // ---- another window adds many bookmarks between the lookup and the change ----
    {
        const fs::path dir = test_tmp_path("f05-bookmarks");
        fs::remove_all(dir, ec);
        horeyeus::BookmarkManager here, there;
        here.init(dir.string());
        CHECK(here.add_or_update_page("https://one.example/", "One") && here.add_or_update_page("https://two.example/", "Two"), "f05: saved");
        there.init(dir.string());
        const auto other_window_adds = [&there](const std::string& tag) {
            for (int i = 0; i < 40; ++i) there.add_or_update_page("https://" + tag + std::to_string(i) + ".example/", tag + std::to_string(i));
        };

        // Name and folder at once: the first change merges and moves the list, the second one still finds its bookmark.
        const horeyeus::PageBookmark* found = here.find_equivalent("http://www.one.example");
        CHECK(found != nullptr, "f05: found");
        const horeyeus::PageBookmark saved = *found;  // as toggle_bookmark_current_page does
        other_window_adds("a");
        CHECK(be::apply(here, {saved.url, "First", "Work"}) == be::Result::Saved, "f05: edited");
        const horeyeus::PageBookmark* now = here.find_equivalent(saved.url);
        CHECK(now && now->title == "First" && now->folder == "Work" && here.page_bookmarks().size() == 42, "f05: both changes and the other window's");
        CHECK(saved.title == "One" && saved.url == "https://one.example/", "f05: the copy is untouched");

        // A refused folder name on closing: looked up twice, with a change from outside in between.
        other_window_adds("b");
        CHECK(be::apply_closing(here, {saved.url, "Again", std::string(200, 'x')}) == be::Result::Saved, "f05: closing keeps the name");
        now = here.find_equivalent(saved.url);
        CHECK(now && now->title == "Again" && now->folder == "Work" && here.page_bookmarks().size() == 82, "f05: in its folder");

        // Bulk actions collect addresses first.
        other_window_adds("c");
        bb::Request del;
        del.op = bb::Request::Op::RemoveFolder;
        del.folder = "Work";
        del.delete_bookmarks = true;
        const bb::Outcome done = bb::apply(here, del);
        CHECK(done.removed.size() == 1 && done.removed[0] == "https://one.example/" && !here.find_equivalent(saved.url), "f05: the folder is gone");
        CHECK(here.page_bookmarks().size() == 121, "f05: nothing else is");

        // The other window removes the bookmark before it is edited here.
        CHECK(there.remove_page("https://two.example/"), "f05: removed there");
        be::apply(here, {"https://two.example/", "", ""});
        CHECK(here.add_or_update_page("https://three.example/", "Three") && !here.is_bookmarked("https://two.example/"), "f05: it stays removed");
        CHECK(be::apply(here, {"https://two.example/", "Two again", "X"}) == be::Result::Gone, "f05: and an edit says so");
        fs::remove_all(dir, ec);
    }

    // ---- a session another window saved after the page was loaded ----
    {
        const fs::path dir = test_tmp_path("f05-sessions");
        fs::remove_all(dir, ec);
        CHECK(!horeyeus::session_edit::stored(dir.string(), "Work") && !horeyeus::session_edit::stored("", "Work"), "f05: no session yet");
        CHECK(horeyeus::save_named_session(dir.string(), "Work", {{"https://a.example/", "A", false}}), "f05: saved by another window");
        CHECK(horeyeus::session_edit::stored(dir.string(), "Work") && horeyeus::session_edit::stored(dir.string(), " .Work ") &&
              !horeyeus::session_edit::stored(dir.string(), "Trip") && !horeyeus::session_edit::stored(dir.string(), ""), "f05: found by its cleaned name");
        const std::string page = horeyeus::sessions_html({"Work"}, nullptr, dir.string());
        size_t asked = 0;
        for (size_t at = page.find("replace:'1'"); at != std::string::npos; at = page.find("replace:'1'", at + 1)) ++asked;
        CHECK(asked == 2, "f05: both answered questions say so in the message");
        fs::remove_all(dir, ec);
    }

    // ---- texts ----
    {
        horeyeus::UserConfig cfg;
        const auto page = [&cfg](size_t n) {
            std::vector<horeyeus::BookmarkPageRow> rows;
            for (size_t i = 0; i < n; ++i) rows.push_back({"https://" + std::to_string(i) + ".example/", "Site", "", "2026-12-20 10:00", ""});
            return horeyeus::build_bookmarks_page_html(rows, cfg);
        };
        CHECK(page(1).find(">1 bookmark</p>") != std::string::npos && page(2).find(">2 bookmarks</p>") != std::string::npos &&
              page(0).find(">0 bookmarks</p>") != std::string::npos, "f05: one bookmark is singular");
        const std::string card = horeyeus::whats_new::about_card_for("9.9.9-9", "New\n- One: first.\n- Two: second.\n");
        CHECK(card.find("grid-template-columns:repeat(2,minmax(0,1fr))") != std::string::npos, "f05: the notes stand in two columns");
    }
    return 0;
}
