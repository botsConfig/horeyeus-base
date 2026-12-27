// Tests for "editing a bookmark: one form with names on the fields" (bookmark_form.hpp and the bookmarks page).
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/bookmark_form.hpp"
#include "../src/page_messages.hpp"

namespace b2_13 {

static size_t count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

}  // namespace b2_13

static int run_b2_13_tests() {
    namespace bf = horeyeus::bookmark_form;
    using b2_13::count;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    const std::vector<horeyeus::PageBookmark> saved = {
        {"https://wiki.example/?q=%s", "Wiki", "2026-12-20 10:00", "Work", "wiki"},
        {"https://example.org/", "Example", "2026-12-21 10:00", "", ""},
        {"ftp://old.example/file", "", "2026-12-22 10:00", "", "old"}};
    const std::string wiki = saved[0].url, ftp = saved[2].url;

    // ---- the address ----
    {
        CHECK(bf::address_problem("", wiki, saved) == "Enter an address." && bf::address_problem("   ", wiki, saved) == "Enter an address.",
              "b2-13: an empty address");
        CHECK(bf::address_problem("example.org", wiki, saved) == "The address needs https:// in front." &&
                  bf::address_problem("localhost:8080/a", wiki, saved) == "The address needs https:// in front.",
              "b2-13: an address without a scheme, also with a port");
        CHECK(bf::address_problem("https://exa mple.org/", wiki, saved) == "An address cannot contain spaces." &&
                  bf::address_problem("https://a\x01.example/", wiki, saved) == "An address cannot contain spaces.",
              "b2-13: spaces and control characters");
        CHECK(bf::address_problem("javascript:alert(1)", wiki, saved) == "Only web and file addresses can be saved." &&
                  bf::address_problem("data:text/html,x", wiki, saved) == "Only web and file addresses can be saved.",
              "b2-13: other schemes");
        CHECK(bf::address_problem("https://example.org/", wiki, saved) == "You already saved this address." &&
                  bf::address_problem("  https://example.org/  ", wiki, saved) == "You already saved this address.",
              "b2-13: the address of another bookmark");
        CHECK(bf::address_problem("https://example.org", wiki, saved).empty(), "b2-13: already saved compares the exact address");
        CHECK(bf::address_problem(wiki, wiki, saved).empty() && bf::address_problem("http://new.example/", wiki, saved).empty() &&
                  bf::address_problem("file:///notes.txt", wiki, saved).empty(),
              "b2-13: the own address, a web address and a file address");
        CHECK(bf::address_problem(ftp, ftp, saved).empty() && bf::address_problem("ftp://old.example/other", ftp, saved) == "Only web and file addresses can be saved.",
              "b2-13: an old address of another scheme stays only as long as it is unchanged");
        CHECK(bf::address_problem("https://x.example/" + std::string(5000, 'a'), wiki, saved) == "This address is too long.",
              "b2-13: longer than the browser accepts");
    }

    // ---- the keyword ----
    {
        const std::string rule = "Use letters, digits and hyphens, up to 20 characters.";
        CHECK(bf::keyword_problem("wiki", saved[1].url, saved) == "This keyword belongs to Wiki.", "b2-13: a taken keyword names its bookmark");
        CHECK(bf::keyword_problem("old", wiki, saved) == "This keyword belongs to ftp://old.example/file.", "b2-13: without a name, the address");
        CHECK(bf::keyword_problem("wiki", wiki, saved).empty(), "b2-13: the own keyword is fine");
        CHECK(bf::keyword_problem("WIKI", saved[1].url, saved) == "This keyword belongs to Wiki." && bf::keyword_problem("News-2", wiki, saved).empty(),
              "b2-13: capitals count as small letters");
        CHECK(bf::keyword_problem(std::string(20, 'a'), wiki, saved).empty() && bf::keyword_problem(std::string(21, 'a'), wiki, saved) == rule,
              "b2-13: 20 characters, not 21");
        CHECK(bf::keyword_problem("two words", wiki, saved) == rule && bf::keyword_problem("a_b", wiki, saved) == rule, "b2-13: no spaces or signs");
        CHECK(bf::keyword_problem("", wiki, saved).empty(), "b2-13: empty clears the keyword");
    }

    // ---- the new folder name ----
    {
        std::string three;  // one letter of three bytes
        for (int i = 0; i < 26; ++i) three += "\xe2\x82\xac";
        CHECK(bf::folder_problem(three + "ab").empty(), "b2-13: 80 bytes fit");
        CHECK(bf::folder_problem(three + "abc") == "This folder name is too long.", "b2-13: 81 bytes do not");
        CHECK(bf::folder_problem("") == "Enter a folder name." && bf::folder_problem(" \t ") == "Enter a folder name.", "b2-13: an empty folder name");
    }

    // ---- the page ----
    {
        horeyeus::UserConfig cfg;
        std::vector<horeyeus::BookmarkPageRow> rows;
        for (int i = 0; i < 100; ++i)
            rows.push_back({"https://s" + std::to_string(i) + ".example/", "Site " + std::to_string(i), i % 2 ? "Work" : "", "2026-12-20"});
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        const size_t lists = horeyeus::bookmarks_bulk::kDrawn ? 2u : 1u;
        CHECK(count(html, "value=\"f:Work\"") == lists, "b2-13: the folder list is in the form and the selection bar, not in the rows");
        CHECK(count(html, "<template id=\"bm-form-t\">") == 1 && count(html, "id=\"bm-url\"") == 1 && count(html, "<div class=\"acts\">") == 100 &&
                  count(html, "data-edit aria-label=\"Edit bookmark: Site ") == (horeyeus::bookmarks_bulk::kDrawn ? 100u : 0u) && count(html, "aria-label=\"Remove bookmark: Site ") == 100,
              "b2-13: one form for the page, Edit and Remove per row");
        CHECK(!has(html, "class=\"newfolder\"") && !has(html, "class=\"editor\"") && !has(html, "bmMove(") && !has(html, ".editor"),
              "b2-13: the old row controls are gone");
        for (const char* label : {">Name</label>", ">Address</label>", ">Folder</label>", ">Keyword (optional)</label>", ">New folder name</label>",
                                  "<summary class=\"muted\">Use it for searches</summary>", ">Save your changes?</span>", ">Keep editing</button>"})
            CHECK(has(html, label), std::string("b2-13: on the page: ") + label);
        const std::string script = bf::script_html();
        for (const char* text : {"This name is too long.", "Enter an address.", "The address needs https:// in front.", "Add https://",
                                 "An address cannot contain spaces.", "Only web and file addresses can be saved.", "This address is too long.",
                                 "You already saved this address.", "Show it", "Enter a folder name.", "This folder name is too long.",
                                 "Use letters, digits and hyphens, up to 20 characters.", "This keyword belongs to "})
            CHECK(has(script, std::string("'") + text), std::string("b2-13: the script says: ") + text);
        CHECK(has(script, "MAX_NAME=300,MAX_URL=4095,MAX_FOLDER=80") && bf::kMaxNameBytes == 300 && bf::kMaxAddressBytes == 4095 &&
                  horeyeus::BookmarkManager::kMaxFolderBytes == 80,
              "b2-13: the script and the store use the same limits");

        // Order and "only what changed".
        const size_t edit = script.find("if(newName||newUrl)post(BM_EDIT_MSG+':'");
        const size_t keyword = script.find("if(newKw)post(BM_KEYWORD_MSG+':'+JSON.stringify({url:at,");
        const size_t move = script.find("if(newFolder)post(BM_MOVE_MSG+':'+JSON.stringify({url:at,");
        CHECK(edit != std::string::npos && keyword != std::string::npos && move != std::string::npos && edit < keyword && keyword < move,
              "b2-13: edit, keyword, move, each only when changed, the last two with the new address");
        CHECK(count(script, "post(BM_") == 3 && has(script, "if(!newName&&!newUrl&&!newKw&&!newFolder){close(!next);"),
              "b2-13: nothing changed, nothing sent");
        CHECK(script.find("sessionStorage.setItem(SAVED_KEY,at)") < edit && script.find("forgetEdit();\n") < edit,
              "b2-13: the new address is remembered and ?edit= is dropped before posting");
        CHECK(has(script, "get('edit')") && has(script, "location.search||window.__pageQuery"), "b2-13: ?edit= opens a form, also on Windows");
        for (const char* name : {"bookmark-edit:", "bookmark-keyword:", "bookmark-move:"})
            CHECK(horeyeus::page_messages::find(name) != nullptr, std::string("b2-13: posted and whitelisted: ") + name);
        for (const auto& name : horeyeus::page_messages::posted_by(html))
            CHECK(horeyeus::page_messages::find(name) != nullptr, "b2-13: every posted name is whitelisted: " + name);
    }

    // ---- hostile text ----
    {
        horeyeus::UserConfig cfg;
        const std::vector<horeyeus::BookmarkPageRow> rows = {
            {"https://h.example/?a=\"b\"", "</template><script>alert(1)</script> \"q\"", "</template>\"<i>", "2026-12-20"}};
        const std::string html = horeyeus::build_bookmarks_page_html(rows, cfg);
        CHECK(count(html, "</template>") == 1 && !has(html, "<script>alert(1)") && !has(html, "<i>"),
              "b2-13: titles and folder names cannot close the template or start a script");
        CHECK(has(html, "data-title=\"&lt;/template&gt;&lt;script&gt;alert(1)&lt;/script&gt; &quot;q&quot;\"") &&
                  has(html, "<option value=\"f:&lt;/template&gt;&quot;&lt;i&gt;\">&lt;/template&gt;&quot;&lt;i&gt;</option>"),
              "b2-13: they are shown as text");
        const std::string script = bf::script_html();
        CHECK(!has(script, "innerHTML") && !has(script, "insertAdjacentHTML"), "b2-13: the script writes text only, also for ?edit=<script>");
    }

    // ---- what the three messages do to the store ----
    {
        const fs::path dir = test_tmp_path("b2-13-bm");
        fs::remove_all(dir);
        horeyeus::BookmarkManager bm;
        bm.init(dir.string());
        bm.add_or_update_page("https://one.example/", "One");
        bm.add_or_update_page("https://two.example/", "Two");
        CHECK(bm.update("https://one.example/", "", "https://uno.example/") && bm.set_keyword("https://uno.example/", "UNO") &&
                  bm.move_to_folder("https://uno.example/", "Reading"),
              "b2-13: edit, then keyword and folder with the new address");
        bool kept = false;
        for (const auto& b : bm.page_bookmarks())
            kept = kept || (b.url == "https://uno.example/" && b.title == "One" && b.keyword == "uno" && b.folder == "Reading");
        CHECK(kept, "b2-13: an empty title keeps the old name");
        CHECK(!bm.update("https://uno.example/", "X", "https://two.example/"), "b2-13: the store refuses a saved address, which the form says first");
        fs::remove_all(dir);
    }
    return 0;
}
