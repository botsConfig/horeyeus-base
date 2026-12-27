// Tests for item 04, the shortcuts people know and every everyday command in Quick find (keybinds.hpp,
// shortcut_groups.hpp, open_file.hpp, copy_address.hpp). Included by tests/test_suite.cpp after the CHECK macro.
// Pure logic, no files.
#include "../src/copy_address.hpp"
#include "../src/keybinds.hpp"
#include "../src/open_file.hpp"
#include "../src/shortcut_groups.hpp"

// An own shortcut wins over a default: holds for every port, so it is checked with an action all of them have.
static int b3_04_own_keys_tests() {
    namespace kb = horeyeus::keybinds;
    kb::Keymap km;
    km.parse("devtools=ctrl+t\n");
    CHECK(km.action_for("ctrl+t") == "devtools" && km.combos("new_tab").empty(), "b3-04: a default an own entry uses steps back");
    CHECK(km.remove("devtools", "ctrl+t") && km.action_for("ctrl+t") == "new_tab", "b3-04: and returns when the key is free again");
    km.parse("devtools=ctrl+page_down\n");
    CHECK(km.combos("next_tab") == std::vector<std::string>{"ctrl+tab"}, "b3-04: only the used key steps back");
    km.parse("new_tab=ctrl+t\n");
    CHECK(km.combos("new_tab") == std::vector<std::string>{"ctrl+t"}, "b3-04: the own entry itself keeps its key");
    return 0;
}

#if defined(__linux__)
static int b3_04_new_keys_tests() {
    namespace kb = horeyeus::keybinds;
    struct Key { const char* action; const char* combo; const char* press; bool ctrl, alt, shift; };
    const Key keys[] = {{"home", "alt+home", "Home", false, true, false},
                        {"open_file", "ctrl+o", "o", true, false, false},
                        {"bookmarks_page", "ctrl+shift+o", "O", true, false, true},
                        {"reader", "ctrl+alt+r", "r", true, true, false}};
    for (const std::string& preset : kb::preset_names()) {
        kb::Keymap km;
        CHECK(kb::apply_preset(km, preset), "b3-04: the preset exists: " + preset);
        for (const Key& k : keys) {
            CHECK(km.action_for(k.combo) == k.action, "b3-04: " + preset + ": " + k.combo + " leads to " + k.action);
            CHECK(km.match(k.ctrl, k.alt, k.shift, false, k.press) == k.action, "b3-04: " + preset + ": pressing " + k.combo);
            int uses = 0;
            for (const auto& a : kb::actions())
                for (const auto& c : km.combos(a.id))
                    if (c == k.combo) ++uses;
            CHECK(uses == 1, "b3-04: " + preset + ": no other action has " + k.combo);
        }
    }
    // The user had the key for something else before: it stays there, the new action has none.
    for (const Key& k : keys) {
        kb::Keymap km;
        km.parse(std::string("devtools=") + k.combo + "\n");
        CHECK(km.action_for(k.combo) == "devtools" && km.combos(k.action).empty(), std::string("b3-04: own shortcut wins: ") + k.combo);
    }
    kb::Keymap added;
    CHECK(added.add("save_pdf", "ctrl+o") && added.action_for("ctrl+o") == "save_pdf" && added.combos("open_file").empty(),
          "b3-04: a shortcut added now is taken from Open file");
    for (const char* id : {"page_info", "duplicate_tab", "close_other_tabs", "close_tabs_right", "copy_address", "copy_clean_address",
                           "reading_list", "notes", "tabs_page", "recently_closed"}) {
        const kb::Action* a = kb::find_action(id);
        CHECK(a && a->defaults.empty(), std::string("b3-04: listed without a key: ") + id);
    }
    return 0;
}

static int b3_04_lists_tests() {
    namespace kb = horeyeus::keybinds;
    namespace sg = horeyeus::shortcut_groups;
    using horeyeus::shortcut_text;
    struct Row { const char* id; const char* label; const char* group; const char* after; };
    const Row rows[] = {{"home", "Home page", "Moving around", "forward"},
                        {"open_file", "Open file", "Moving around", "hard_reload"},
                        {"duplicate_tab", "Duplicate tab", "Tabs", "reopen_tab"},
                        {"close_other_tabs", "Close other tabs", "Tabs", "duplicate_tab"},
                        {"close_tabs_right", "Close tabs to the right", "Tabs", "close_other_tabs"},
                        {"tabs_page", "All open tabs", "Tabs", "tab_search"},
                        {"recently_closed", "Recently closed tabs", "Tabs", "tabs_page"},
                        {"reader", "Reader mode", "On the page", "find_prev"},
                        {"page_info", "Page info", "On the page", "reader"},
                        {"copy_address", "Copy page address", "On the page", "copy_text_link"},
                        {"copy_clean_address", "Copy page address without tracking tags", "On the page", "copy_address"},
                        {"bookmarks_page", "Bookmarks page", "Library", "bookmarks_bar"},
                        {"reading_list", "Reading list", "Library", "read_later"},
                        {"notes", "Notes", "Library", "downloads"}};
    for (const Row& r : rows) {
        const kb::Action* a = kb::find_action(r.id);
        CHECK(a && std::string(a->label) == r.label, std::string("b3-04: the name of ") + r.id);
        CHECK(std::string(sg::group_of(r.id)) == r.group, std::string("b3-04: the group of ") + r.id);
        std::string before;
        for (const auto& g : sg::groups())
            for (size_t i = 1; i < g.actions.size(); ++i)
                if (std::string(g.actions[i]) == r.id) before = g.actions[i - 1];
        CHECK(before == r.after, std::string("b3-04: the place of ") + r.id);
    }
    // The row of an action whose default key the user took: no shortcut, and the default in words.
    kb::Keymap km;
    km.parse("devtools=ctrl+o\n");
    const std::string row = sg::row_html(*kb::find_action("open_file"), km);
    CHECK(row.find(">No shortcut</span>") != std::string::npos &&
          row.find("Default: " + shortcut_text("Ctrl+O")) != std::string::npos, "b3-04: the row without its key");
    return 0;
}
#endif

static int b3_04_open_file_tests() {
    namespace of = horeyeus::open_file;
    for (const char* e : {"html", "htm", "xhtml", "mhtml", "mht", "svg", "png", "jpg", "jpeg", "gif", "webp", "avif", "bmp", "ico",
                          "pdf", "txt", "log", "json", "xml", "css", "js", "mp4", "webm", "mp3", "ogg", "oga", "wav", "flac"}) {
        CHECK(of::showable(std::string("folder/file.") + e), std::string("b3-04: shown: ") + e);
    }
    CHECK(of::patterns().size() == 28, "b3-04: no further endings");
    CHECK(of::showable("folder/REPORT.PDF") && of::showable("photo.JpEg"), "b3-04: any letter case");
    CHECK(of::showable("archive.tar.pdf") && !of::showable("report.pdf.exe"), "b3-04: the last ending decides");
    CHECK(!of::showable("README") && !of::showable("") && !of::showable("file."), "b3-04: no ending");
    CHECK(!of::showable("folder.pdf/README") && !of::showable("folder.pdf\\README"), "b3-04: the folder's ending does not count");
    CHECK(!of::showable("program.desktop") && !of::showable("install.sh"), "b3-04: programs are refused");
    CHECK(of::glob("pdf") == "*.[pP][dD][fF]" && of::glob("mp3") == "*.[mM][pP]3", "b3-04: the chooser pattern");
    return 0;
}

static int b3_04_copy_address_tests() {
    namespace ca = horeyeus::copy_address;
    const std::string copied = "Address copied", removed = "Address copied without tracking tags",
                      none = "Address copied. It had no tracking tags.", empty = "This tab has no address to copy.";

    ca::Copy c = ca::plain("https://ann:secret@example.com/a?utm_source=x");
    CHECK(c.text == "https://example.com/a?utm_source=x" && c.message == copied, "b3-04: plain drops user and password, keeps tags");
    c = ca::clean("https://ann:secret@example.com/a?utm_source=x");
    CHECK(c.text == "https://example.com/a" && c.message == removed, "b3-04: clean drops user, password and tags");

    c = ca::clean("https://example.com/a?utm_source=x&fbclid=1");
    CHECK(c.text == "https://example.com/a" && c.message == removed, "b3-04: only tracking tags");
    c = ca::clean("https://example.com/a?id=7&utm_medium=mail&page=2#part");
    CHECK(c.text == "https://example.com/a?id=7&page=2#part" && c.message == removed, "b3-04: tags between others");
    c = ca::clean("https://example.com/a?id=7&page=2#part");
    CHECK(c.text == "https://example.com/a?id=7&page=2#part" && c.message == none, "b3-04: no tags");
    c = ca::clean("https://example.com/a?&&id=7&");
    CHECK(c.text == "https://example.com/a?&&id=7&" && c.message == none, "b3-04: without tags nothing is tidied away");

    c = ca::plain("perow://settings/?tab=shortcuts");
    CHECK(c.text == "perow://settings/?tab=shortcuts" && c.message == copied, "b3-04: a built-in page is copied");
    c = ca::clean("perow://settings/?tab=shortcuts");
    CHECK(c.text == "perow://settings/?tab=shortcuts" && c.message == none, "b3-04: a built-in page, clean");

    for (const char* nothing : {"", "about:blank"}) {
        CHECK(ca::plain(nothing).text.empty() && ca::plain(nothing).message == empty, "b3-04: an empty tab, plain");
        CHECK(ca::clean(nothing).text.empty() && ca::clean(nothing).message == empty, "b3-04: an empty tab, clean");
    }
    return 0;
}

static int run_b3_04_tests() {
    if (b3_04_own_keys_tests() != 0) return 1;
#if defined(__linux__)
    if (b3_04_new_keys_tests() != 0) return 1;
    if (b3_04_lists_tests() != 0) return 1;
#endif
    if (b3_04_open_file_tests() != 0) return 1;
    if (b3_04_copy_address_tests() != 0) return 1;
    return 0;
}
