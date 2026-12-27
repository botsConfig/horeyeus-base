// Tests for item 04, name and folder right when a page is bookmarked (bookmark_edit.hpp). Included by
// tests/test_suite.cpp after the CHECK macro. The window itself (gtk_bookmark_pop.hpp) is GTK and not tested here.
#include "../src/bookmark_edit.hpp"

#include <chrono>

static int b2_04_test_choices() {
    namespace be = horeyeus::bookmark_edit;
    const auto none = be::folder_choices({});
    CHECK(none.size() == 2 && none[0].label == "No folder" && none[0].folder.empty() && !none[0].is_new &&
              none[1].label == "New folder..." && none[1].is_new,
          "b2-04: without folders the list has the two fixed entries");
    const std::string greek = "\xCE\x92\xCE\xB9\xCE\xB2\xCE\xBB\xCE\xAF\xCE\xB1", accent = "\xC3\x89t\xC3\xA9";
    const auto many = be::folder_choices({greek, "Work", accent, "New folder...", "Work", ""});
    CHECK(many.size() == 6 && many[1].folder == "New folder..." && !many[1].is_new && many[2].folder == "Work" &&
              many[3].folder == accent && many[4].folder == greek && many[5].is_new,
          "b2-04: folders in name order, other alphabets included, a folder called New folder... stays an ordinary entry");
    const std::string long_name = std::string(39, 'a') + "\xC3\xA9xyz";
    const auto cut = be::folder_choices({long_name});
    CHECK(cut[1].folder == long_name && cut[1].label == std::string(39, 'a') + "\xC3\xA9\xE2\x80\xA6",
          "b2-04: a long folder name is shortened in the list only, never inside a character");

    CHECK(be::start_index(many, "", "", true) == 0, "b2-04: a new bookmark starts without a folder");
    CHECK(be::start_index(many, "", "Work", true) == 2, "b2-04: a new bookmark starts in the last chosen folder");
    CHECK(be::start_index(many, "", "Gone", true) == 0, "b2-04: a last folder that no longer exists is No folder");
    CHECK(be::start_index(many, "Work", greek, false) == 2, "b2-04: a saved bookmark shows its own folder");
    CHECK(be::start_index(many, "", "Work", false) == 0, "b2-04: a saved bookmark without folder ignores the last one");
    CHECK(be::start_index(many, "New folder...", "", false) == 1, "b2-04: the folder called New folder... is selected, not the command");

    CHECK(be::picked_folder(many[2], "ignored", "Old") == "Work", "b2-04: a listed folder is taken as it is");
    CHECK(be::picked_folder(many[0], "", "Old").empty(), "b2-04: No folder takes the folder away");
    CHECK(be::picked_folder(many[5], "  Travel  ", "Old") == "Travel", "b2-04: a new folder name is trimmed");
    CHECK(be::picked_folder(many[5], "   ", "Old") == "Old", "b2-04: an empty new name keeps the folder");
    CHECK(be::picked_folder(many[5], std::string(81, 'x'), "Old") == std::string(81, 'x'), "b2-04: a refused name reaches apply");

    CHECK(be::message_name("My page", "https://www.example.org/a") == "My page", "b2-04: the message names the title");
    CHECK(be::message_name("", "https://www.example.org/a") == be::message_name("https://www.example.org/a", "https://www.example.org/a"),
          "b2-04: a title that is only the address counts as none");
    CHECK(be::message_name("", "https://example.org/secret") == "example.org", "b2-04: without a title the website name");
    CHECK(be::message_name(std::string(59, 'a') + "\xC3\xA9 tail", "https://example.org/") == std::string(59, 'a') + "\xC3\xA9",
          "b2-04: the name in a message is cut to 60 characters");
    return 0;
}

static int b2_04_test_apply() {
    namespace be = horeyeus::bookmark_edit;
    namespace fs = std::filesystem;
    const fs::path dir = test_tmp_path("b2-04-bookmarks");
    std::error_code ec;
    fs::remove_all(dir, ec);
    horeyeus::BookmarkManager bm;
    bm.init(dir.string());
    bm.add_or_update_page("https://second.example/", "Second");
    bm.add_or_update_page("https://example.org/", "Example");
    bm.add_or_update_page("https://first.example/", "First");
    CHECK(bm.set_keyword("https://example.org/", "ex"), "b2-04: fixture keyword");
    const std::string added = bm.page_bookmarks()[1].added_at;
    const auto at = [&bm]() -> const horeyeus::PageBookmark& { return bm.page_bookmarks()[1]; };
    const fs::path file = dir / "bookmarks.tsv";
    const auto old_time = fs::last_write_time(file) - std::chrono::hours(24);
    fs::last_write_time(file, old_time);
    const auto untouched = fs::last_write_time(file);

    CHECK(be::apply(bm, {"https://example.org/", "Example", ""}) == be::Result::Unchanged, "b2-04: nothing changed");
    CHECK(be::apply(bm, {"https://example.org/", "", ""}) == be::Result::Unchanged && at().title == "Example",
          "b2-04: an empty name keeps the old one");
    CHECK(be::apply(bm, {"https://example.org/", "  ", ""}) == be::Result::Unchanged && at().title == "Example",
          "b2-04: a blank name keeps the old one");
    CHECK(be::apply(bm, {"https://example.org/", "Other", std::string(81, 'x')}) == be::Result::BadFolder,
          "b2-04: a folder name of 81 bytes is refused");
    CHECK(be::apply(bm, {"https://example.org/", "Other", "a\x01z"}) == be::Result::BadFolder, "b2-04: a control character is refused");
    CHECK(at().title == "Example" && at().folder.empty(), "b2-04: a refused folder changes nothing");
    CHECK(be::apply(bm, {"https://gone.example/", "X", "Work"}) == be::Result::Gone, "b2-04: a bookmark that is gone stays gone");
    CHECK(bm.page_bookmarks().size() == 3, "b2-04: nothing was added for it");
    CHECK(fs::last_write_time(file) == untouched, "b2-04: the file is not written when nothing changes");

    CHECK(be::apply(bm, {"https://example.org/", "Renamed", ""}) == be::Result::Saved && at().title == "Renamed" && at().folder.empty(),
          "b2-04: name only");
    CHECK(be::apply(bm, {"https://example.org/", "", "Work"}) == be::Result::Saved && at().title == "Renamed" && at().folder == "Work",
          "b2-04: folder only");
    CHECK(be::apply(bm, {"https://example.org/", "Both", " Home "}) == be::Result::Saved && at().title == "Both" && at().folder == "Home",
          "b2-04: name and folder");
    CHECK(be::apply(bm, {"http://www.example.org", "Equivalent", "Home"}) == be::Result::Saved && at().title == "Equivalent" &&
              at().url == "https://example.org/" && bm.page_bookmarks().size() == 3,
          "b2-04: an equivalent address edits the saved bookmark");
    CHECK(at().keyword == "ex" && at().added_at == added && bm.page_bookmarks()[0].title == "First" &&
              bm.page_bookmarks()[2].title == "Second",
          "b2-04: keyword, date and position stay");

    CHECK(be::apply_closing(bm, {"https://example.org/", "Closed", std::string(81, 'x')}) == be::Result::Saved &&
              at().title == "Closed" && at().folder == "Home",
          "b2-04: closed with a refused folder name, the bookmark stays in its folder");
    CHECK(be::apply_closing(bm, {"https://gone.example/", "X", std::string(81, 'x')}) != be::Result::Saved && bm.page_bookmarks().size() == 3,
          "b2-04: closing for a gone bookmark does nothing");

    horeyeus::BookmarkManager again;
    again.init(dir.string());
    CHECK(again.page_bookmarks().size() == 3 && again.page_bookmarks()[1].title == "Closed" && again.page_bookmarks()[1].folder == "Home",
          "b2-04: the edit is in the file");
    return 0;
}

static int run_b2_04_tests() {
    if (b2_04_test_choices() != 0) return 1;
    return b2_04_test_apply();
}
