// Tests for item 06: what is inside a saved session (session_edit.hpp and the page "Saved sessions").
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under horeyeus::platform::temp_root_dir()
// through test_tmp_path().
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/session_edit.hpp"
#include "../src/tools_pages.hpp"
#include "../src/ui_fix4.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <string>
#include <vector>

static int run_b2_06_tests() {
    namespace se = horeyeus::session_edit;
    using horeyeus::SessionTab;
    using horeyeus::load_named_session;
    using horeyeus::save_named_session;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    auto count = [](const std::string& hay, const std::string& needle) {
        size_t n = 0;
        for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
        return n;
    };
    auto tab = [](const std::string& url, const std::string& title = "", bool pinned = false) {
        return SessionTab{url, title, pinned};
    };
    std::error_code ec;

    // ==================== SUMMARY AND ADDRESSES ====================
    CHECK(se::summary({}).empty(), "b2-06: no tabs, no sites");
    CHECK(se::summary({tab("https://www.Example.org:8080/a")}) == "example.org", "b2-06: one site, lower case, no www and no port");
    CHECK(se::summary({tab("https://a.example/"), tab("http://b.example/"), tab("perow://home/")}) ==
          "a.example, b.example, PEROW pages", "b2-06: up to three sites have no 'and'");
    std::vector<SessionTab> eight;
    for (int i = 0; i < 8; ++i) eight.push_back(tab("https://s" + std::to_string(i) + ".example/"));
    CHECK(se::summary(eight) == "s0.example, s1.example, s2.example and 5 more", "b2-06: further sites are counted");
    CHECK(se::summary({tab("https://a.example/1"), tab("https://a.example/2"), tab("https://b.example/"), tab("javascript:alert(1)")}) ==
          "a.example, b.example", "b2-06: a site is named once, other addresses have none");
    CHECK(se::visible_url("https://user:secret@files.example/x") == "https://files.example/x" &&
          se::visible_url("https://u@h.example") == "https://h.example" &&
          se::visible_url("https://h.example/a@b?c=@d") == "https://h.example/a@b?c=@d" &&
          se::visible_url("https:\\\\user:secret@h.example\\x") == "https:\\\\h.example\\x" &&
          se::visible_url("mailto:a@b.example") == "mailto:a@b.example", "b2-06: user name and password are not shown");
    CHECK(se::visible_title(tab("https://u:p@h.example/", "https://u:p@h.example/")).empty() &&
          se::visible_title(tab("https://u:p@h.example/x", "Page u:p@h.example")) == "Page h.example",
          "b2-06: a title does not carry the password either");
    CHECK(se::replace_question("Work", 7) == "Replace the 7 tabs in Work with the tabs of this window?" &&
          se::replace_question("Work", 1) == "Replace the 1 tab in Work with the tabs of this window?" &&
          se::replace_question("Work", 0) == "Replace Work with the tabs of this window?", "b2-06: the replace question");

    // ==================== RENAME ====================
    const std::string dir = test_tmp_path("horeyeus_test_b2_06_rename").string();
    auto listed = [&](const std::string& name) {
        const std::vector<std::string> all = horeyeus::list_sessions(dir);
        return std::find(all.begin(), all.end(), name) != all.end();
    };
    CHECK(save_named_session(dir, "Work", {tab("https://a.example/")}) && save_named_session(dir, "Trip", {tab("https://b.example/")}),
          "b2-06: sessions written");
    const auto three_hours_ago = fs::file_time_type::clock::now() - std::chrono::hours(3);
    fs::last_write_time(se::file_of(dir, "Work"), three_hours_ago, ec);
    const auto written = fs::last_write_time(se::file_of(dir, "Work"), ec);
    CHECK(se::age_seconds(se::file_of(dir, "Work")) >= 3 * 3600 - 5 && se::age_seconds(se::file_of(dir, "Work")) < 4 * 3600,
          "b2-06: the age comes from the file time");
    CHECK(se::age_seconds(se::file_of(dir, "Nothing")) == -1, "b2-06: no file, no age");
    CHECK(se::rename(dir, "Work", "Office") == se::Rename::Renamed && listed("Office") && !listed("Work") &&
          load_named_session(dir, "Office").size() == 1, "b2-06: rename to a free name");
    CHECK(fs::last_write_time(se::file_of(dir, "Office"), ec) == written, "b2-06: rename keeps the file time");
    CHECK(se::rename(dir, "Office", "Trip") == se::Rename::Taken && se::rename(dir, "Office", "tRiP") == se::Rename::Taken,
          "b2-06: a taken name is refused, also in another letter case");
    CHECK(load_named_session(dir, "Trip").size() == 1 && load_named_session(dir, "Trip")[0].url == "https://b.example/" && listed("Office"),
          "b2-06: a refused rename changes nothing");
    CHECK(se::rename(dir, "Office", "Office") == se::Rename::Unchanged && se::rename(dir, "Office", " Office. ") == se::Rename::Unchanged,
          "b2-06: the same name");
    CHECK(se::rename(dir, "Office", "office") == se::Rename::Renamed && listed("office") && !listed("Office") &&
          load_named_session(dir, "office").size() == 1, "b2-06: another letter case of itself");
    CHECK(se::rename(dir, "office", "") == se::Rename::NoName && se::rename(dir, "office", " ../ ") == se::Rename::NoName && listed("office"),
          "b2-06: an empty name is refused");
    CHECK(se::rename(dir, "office", std::string(90, 'n')) == se::Rename::Renamed && listed(std::string(60, 'n')),
          "b2-06: a long name is cut as when saving");
    CHECK(se::rename(dir, "Gone", "Other") == se::Rename::Missing && !listed("Other"), "b2-06: a missing session");
    CHECK(se::fold_name("\xC5\xA0kola") == se::fold_name("\xC5\xA1KOLA") && se::fold_name("\xC3\x89") == "\xC3\xA9" &&
          se::fold_name("a") != se::fold_name("b"), "b2-06: names are compared without letter case");
    CHECK(se::message(se::Rename::Taken, "x") == "There is already a session with this name" &&
          se::message(se::Rename::Renamed, "Trip") == "Renamed to Trip" &&
          se::message(se::Rename::Missing, "x") == "This session no longer exists", "b2-06: rename messages");

    // ==================== REMOVE ONE TAB ====================
    CHECK(save_named_session(dir, "Work", {tab("https://a.example/", "A", true), tab("https://u:p@b.example/", "B"), tab("https://c.example/")}),
          "b2-06: session written");
    std::string gone;
    CHECK(se::drop_tab(dir, "Work", 1, "https://wrong.example/") == se::Drop::Changed &&
          se::drop_tab(dir, "Work", 3, "https://a.example/") == se::Drop::Changed && load_named_session(dir, "Work").size() == 3,
          "b2-06: a wrong address or position removes nothing");
    CHECK(se::drop_tab(dir, "Work", 0, "https://a.example/", &gone) == se::Drop::Removed && gone == "A", "b2-06: the matching tab is removed");
    CHECK(se::drop_tab(dir, "Work", 1, "https://u:p@b.example/") == se::Drop::Changed && load_named_session(dir, "Work").size() == 2,
          "b2-06: the second window, with the old positions, removes nothing");
    CHECK(load_named_session(dir, "Work")[0].url == "https://u:p@b.example/", "b2-06: the saved addresses keep their password");
    CHECK(se::drop_tab(dir, "Work", 0, "https://b.example/", &gone) == se::Drop::Removed && gone == "B" &&
          load_named_session(dir, "Work").size() == 1, "b2-06: the address as shown is enough");
    CHECK(se::drop_tab(dir, "Work", 0, "https://c.example/") == se::Drop::LastTab && load_named_session(dir, "Work").size() == 1,
          "b2-06: the last tab stays");
    CHECK(se::drop_tab(dir, "Gone", 0, "https://c.example/") == se::Drop::Missing, "b2-06: a session deleted elsewhere");
    { std::ofstream(se::file_of(dir, "Broken"), std::ios::binary) << "hello"; }
    CHECK(se::drop_tab(dir, "Broken", 0, "x") == se::Drop::Unreadable, "b2-06: an unreadable session");
    CHECK(se::message(se::Drop::Removed, "Work", "News today") == "Removed News today from Work" &&
          se::message(se::Drop::Changed, "Work", "") == "This session has changed. The list was updated.", "b2-06: remove messages");

    // ==================== MESSAGES THROUGH THE SHARED SETTINGS CODE ====================
    const std::string data_root = test_tmp_path("horeyeus_test_b2_06_root").string();
    const std::string sdir = (fs::path(data_root) / "sessions").string();
    CHECK(save_named_session(sdir, "Work", {tab("https://a.example/", "A"), tab("https://b.example/", "B")}), "b2-06: session written");
    horeyeus::UserConfig cfg;
    horeyeus::keybinds::Keymap keys;
    horeyeus::site_modes::Rules rules;
    auto send = [&](const std::string& m) { return horeyeus::port::apply_setting(m, cfg, keys, rules, data_root); };
    CHECK(send("session-drop-tab:{\"name\":\"Work\",\"index\":0.5,\"url\":\"https://a.example/\"}").toast.empty() &&
          send("session-drop-tab:{\"name\":\"Work\",\"index\":\"0\",\"url\":\"https://a.example/\"}").toast.empty() &&
          send("session-drop-tab:{\"name\":\"Work\",\"index\":0,\"url\":\"https://a.example/\",\"x\":1}").toast.empty() &&
          send("session-rename:{\"name\":\"Work\",\"to\":\"Trip\",\"x\":1}").toast.empty() &&
          send("session-rename:[\"Work\",\"Trip\"]").toast.empty() &&
          send("session-rename:{\"name\":\"Work\",\"to\":\"" + std::string(9000, 'a') + "\"}").toast.empty() &&
          load_named_session(sdir, "Work").size() == 2, "b2-06: only the exact form is accepted");
    const auto dropped = send("session-drop-tab:{\"name\":\"Work\",\"index\":1,\"url\":\"https://b.example/\"}");
    CHECK(dropped.handled && dropped.toast == "Removed B from Work" && load_named_session(sdir, "Work").size() == 1,
          "b2-06: session-drop-tab removes the tab");
    const auto renamed = send("session-rename:{\"name\":\"Work\",\"to\":\"Trip\"}");
    CHECK(renamed.handled && renamed.toast == "Renamed to Trip" && load_named_session(sdir, "Trip").size() == 1 &&
          load_named_session(sdir, "Work").empty(), "b2-06: session-rename renames");

    // ==================== THE PAGE ====================
    const std::string pdir = test_tmp_path("horeyeus_test_b2_06_page").string();
    std::vector<SessionTab> many;
    for (int i = 0; i < 201; ++i) many.push_back(tab("https://m.example/" + std::to_string(i), "T" + std::to_string(i)));
    CHECK(save_named_session(pdir, "Work", {tab("https://mail.example.org/", "Mail", true), tab("https://news.example/today", "<script>x</script>"),
                                            tab("https://user:secret@files.example/x", "Files"), tab("https://example.com/"),
                                            tab("javascript:alert(1)", "Bad"), tab("perow://home/", "Start")}) &&
          save_named_session(pdir, "One", {tab("https://one.example/", "Only")}) && save_named_session(pdir, "Many", many),
          "b2-06: sessions written");
    { std::ofstream(se::file_of(pdir, "Broken"), std::ios::binary) << "hello"; }
    const std::string work = horeyeus::sessions_html({"Work"}, nullptr, pdir);
    CHECK(has(work, "6 tabs, saved just now") && has(work, "mail.example.org, news.example, files.example and 2 more"),
          "b2-06: number, age and sites");
    CHECK(count(work, "data-tab data-i=") == 6 && count(work, "<span class=\"badge\">Pinned</span>") == 1, "b2-06: one row per tab");
    CHECK(!has(work, "<script>x") && has(work, "&lt;script&gt;x&lt;/script&gt;"), "b2-06: titles are escaped");
    CHECK(!has(work, "secret") && has(work, "href=\"https://files.example/x\""), "b2-06: no user name and password in the page");
    CHECK(!has(work, "href=\"javascript:") && has(work, "<span class=\"row-title\">Bad</span>"), "b2-06: a javascript address is no link");
    CHECK(has(work, "rel=\"noopener\" href=\"perow://home/\">Start</a>") &&
          has(work, "href=\"https://example.com/\">https://example.com/</a></div>"), "b2-06: internal pages link, no title shows the address");
    CHECK(has(work, "Replace the 6 tabs in Work with the tabs of this window?") && has(work, "Isolated, Tor and Driftline tabs are never saved."),
          "b2-06: the question and the note");
    CHECK(has(work, "post('session-rename:'+JSON.stringify({name:") && has(work, "post('session-drop-tab:'+JSON.stringify({name:") &&
          has(work, "get('show')"), "b2-06: the page sends both messages and reads ?show");
    CHECK(!has(work, "disabled title=\"Delete the session instead\""), "b2-06: tabs can be removed while there are several");
    const std::string one = horeyeus::sessions_html({"One"}, nullptr, pdir);
    CHECK(has(one, "1 tab, saved just now") && has(one, "disabled title=\"Delete the session instead\"") &&
          has(one, "Delete the session instead of removing its last tab."), "b2-06: the only tab cannot be removed");
    const std::string lots = horeyeus::sessions_html({"Many"}, nullptr, pdir);
    CHECK(count(lots, "data-tab data-i=") == 200 && has(lots, "<p class=\"muted\">and 1 more</p>"), "b2-06: at most 200 rows");
    const std::string broken = horeyeus::sessions_html({"Broken"}, nullptr, pdir);
    CHECK(has(broken, "This session cannot be read") && count(broken, ">Open</button>") == 0 && count(broken, ">Rename</button>") == 0 &&
          count(broken, ">Delete</button>") == 1, "b2-06: an unreadable session offers only Delete");

    // ==================== BEFORE THE ANSWER, WHITELIST ====================
    using horeyeus::ui_fix4::act_applies_before_answer;
    CHECK(act_applies_before_answer({"session-rename:{}"}) && act_applies_before_answer({"session-drop-tab:{}"}) &&
          act_applies_before_answer({"session-save:{}"}) && act_applies_before_answer({"session-delete:{}"}),
          "b2-06: session changes are applied before the page comes back");
    CHECK(!act_applies_before_answer({"session-open:{}"}) && !act_applies_before_answer({"session-save:{}", "session-open:{}"}) &&
          !act_applies_before_answer({"session-rename:" + std::string(8192, 'a')}), "b2-06: opening tabs and oversized messages wait");
    CHECK(horeyeus::page_messages::find("session-rename:") && horeyeus::page_messages::find("session-drop-tab:"),
          "b2-06: both new messages are whitelisted");
    return 0;
}
