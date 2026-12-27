// Tests for item 12: keyboard shortcuts in groups, the rows of the Settings card and the page to read and print.
// Included by tests/test_suite.cpp after the CHECK macro. Shortcuts are spelled with shortcut_text / shortcut_kbd,
// so the same expectations hold on every system.
#include "../src/shortcut_groups.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

static size_t b2_12_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int b2_12_test_groups() {
    namespace sg = horeyeus::shortcut_groups;
    namespace kb = horeyeus::keybinds;
    const auto sorted = sg::sorted_actions();
    std::set<std::string> ids;
    for (const kb::Action* a : sorted) ids.insert(a->id);
    CHECK(sorted.size() == kb::actions().size() && ids.size() == kb::actions().size(), "b2-12: every action stands once in the sorted list");
    for (const auto& a : kb::actions()) {
        CHECK(ids.count(a.id) == 1, std::string("b2-12: listed: ") + a.id);
        CHECK(sg::action_by_label(a.label) == &a, std::string("b2-12: found by its name: ") + a.id);
        for (const char* other : {"edit", "sets", "q", "cnt", "none", "ask", "ask-q", "ask-yes", "ask-no", "set", "set-say"})
            CHECK(std::string(a.id) != other, std::string("b2-12: the row id is not used by the card: ") + a.id);
    }
    CHECK(sg::action_by_label("No such action") == nullptr, "b2-12: an unknown name is not an action");
    CHECK(std::string(sg::group_of("mute")) == "Tabs" && std::string(sg::group_of("fullscreen")) == "Windows" &&
          std::string(sg::group_of("reload")) == "Moving around" && std::string(sg::group_of("find")) == "On the page" &&
          std::string(sg::group_of("find_next")) == "On the page" && std::string(sg::group_of("find_prev")) == "On the page" &&
          std::string(sg::group_of("downloads")) == "Library" && std::string(sg::group_of("devtools")) == "PEROW",
          "b2-12: the groups");
    CHECK(std::string(sg::group_of("no_such_action")) == "Other", "b2-12: an unknown action is in Other");
    const std::vector<kb::Action> mine = {{"later_action", "Later action", {}}, {"new_tab", "New tab", {"ctrl+t"}}};
    const auto two = sg::sorted_actions(mine);
    CHECK(two.size() == 2 && std::string(two[0]->id) == "new_tab" && std::string(two[1]->id) == "later_action",
          "b2-12: an action the table does not know still appears, at the end");
    return 0;
}

static int b2_12_test_changes() {
    namespace sg = horeyeus::shortcut_groups;
    namespace kb = horeyeus::keybinds;
    using horeyeus::shortcut_text;
    kb::Keymap km;
    CHECK(sg::changed_count(km) == 0 && sg::set_state(km).nearest == "default", "b2-12: nothing changed");
    CHECK(km.add("save_pdf", "ctrl+alt+u") && sg::changed_count(km) == 1, "b2-12: one change");
    km.reset_all();
    km.parse("copy_markdown=\n");
    CHECK(sg::changed_count(km) == 1, "b2-12: an emptied action counts");
    km.parse("mute=ctrl+m\n");
    CHECK(sg::changed_count(km) == 0, "b2-12: the default stored as an own entry is no change");
    CHECK(kb::apply_preset(km, "firefox") && sg::changed_count(km) == 0 && sg::set_state(km).nearest == "firefox",
          "b2-12: the Firefox set alone is not an own change");
    CHECK(km.add("save_pdf", "ctrl+alt+u") && sg::changed_count(km) == 1, "b2-12: one change on top of the Firefox set");
    CHECK(sg::default_text("save_pdf") == "no shortcut" && sg::default_text("no_such_action") == "no shortcut", "b2-12: no default");
    CHECK(sg::default_text("mute") == shortcut_text("Ctrl+M"), "b2-12: the default in words");
    CHECK(sg::default_text("next_tab") == shortcut_text("Ctrl+Tab") + ", " + shortcut_text("Ctrl+PgDn"), "b2-12: two defaults");
    return 0;
}

static int b2_12_test_card() {
    namespace sg = horeyeus::shortcut_groups;
    namespace kb = horeyeus::keybinds;
    using horeyeus::shortcut_kbd;
    using horeyeus::shortcut_text;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    kb::Keymap km;
    km.parse("mute=ctrl+alt+m\ncopy_markdown=\n");
    const std::string body = sg::card_body_html(km);
    for (const auto& a : kb::actions())
        CHECK(b2_12_count(body, std::string("id=\"kb-") + a.id + "\"") == 1, std::string("b2-12: one row: ") + a.id);
    const size_t at = body.find("id=\"kb-mute\"");
    const std::string mute = body.substr(at, body.find("</p></div>", at) - at);
    CHECK(has(mute, "<span class=\"row-title\">Mute tab</span>") && has(mute, shortcut_kbd("Ctrl+Alt+M")) &&
          has(mute, "Default: " + shortcut_text("Ctrl+M") + "</span>") && has(mute, ">Use default</button>") && has(mute, ">Add</button>") &&
          has(mute, "aria-label=\"Remove " + shortcut_text("Ctrl+Alt+M") + " from Mute tab\"") &&
          has(mute, "data-keywords=\"shortcut keyboard Mute tab ctrl+alt+m ctrl alt m\""), "b2-12: a changed row");
    const size_t fat = body.find("id=\"kb-find\"");
    const std::string find = body.substr(fat, body.find("</p></div>", fat) - fat);
    CHECK(!has(find, "Default:") && !has(find, "Use default") && has(find, ">Add</button>"), "b2-12: an unchanged row");
    CHECK(has(body, ">No shortcut</span>") && has(body, "id=\"kb-q\"") && has(body, "No shortcut matches") && has(body, ">Clear search</a>") &&
          has(body, std::to_string(kb::actions().size()) + " shortcuts</span>") && !has(body, "+ Add"), "b2-12: the card");
    CHECK(has(body, shortcut_text("Ctrl+1") + " to " + shortcut_text("Ctrl+9") + " jump to a tab. These cannot be changed."),
          "b2-12: the note about tab numbers");

    // With own changes: the question is there but hidden, and neither set is shown as in use.
    CHECK(sg::changed_count(km) == 2 && has(sg::set_description(km), "You changed 2 shortcuts. "), "b2-12: the count is named");
    const std::string ask = sg::set_question_html(km), buttons = sg::set_control_html(km);
    CHECK(has(ask, "aria-labelledby=\"kb-ask-q\" hidden>") && has(ask, "This replaces the 2 shortcuts you changed.") &&
          has(ask, ">Replace them</button>") && has(ask, ">Cancel</button>"), "b2-12: the question is hidden at first");
    CHECK(!has(buttons, "post(") && !has(buttons, "onclick") && has(buttons, "data-changed=\"2\"") && !has(buttons, "aria-pressed=\"true\""),
          "b2-12: the set buttons post nothing themselves");
    const std::string js = sg::card_script();
    const size_t guard = js.find("if(Number(byId('kb-set').dataset.changed)>0&&ask){asked=b;ask.hidden=false;byId('kb-ask-no').focus();return;}");
    CHECK(guard != std::string::npos && js.find("useSet(b.dataset.set)") > guard && b2_12_count(js, "useSet(b.dataset.set)") == 1,
          "b2-12: with own changes a set is only used after the question");
    CHECK(b2_12_count(js, "post('kb_preset:") == 2, "b2-12: the sets are posted from one place");

    kb::Keymap one;
    one.parse("copy_markdown=\n");
    CHECK(has(sg::set_description(one), "You changed 1 shortcut. ") && has(sg::set_question_html(one), "This replaces the 1 shortcut you changed.") &&
          has(sg::set_question_html(one), ">Replace it</button>"), "b2-12: one change");
    const kb::Keymap plain;
    CHECK(!has(sg::set_question_html(plain), "kb-ask") && !has(sg::set_description(plain), "You changed") &&
          has(sg::set_control_html(plain), "data-set=\"default\" class=\"on\" aria-pressed=\"true\""), "b2-12: no question without changes");

    const auto& live = horeyeus::page_actions::live_page_messages();
    CHECK(std::find(live.begin(), live.end(), "kb_record:") != live.end(), "b2-12: recording does not load the page again");
    const std::vector<std::string> posted = horeyeus::page_messages::posted_by(js);
    CHECK(posted.size() == 5, "b2-12: the script posts record, remove, default and both sets");
    for (const auto& name : posted)
        CHECK(horeyeus::page_messages::find(name) != nullptr, "b2-12: posted name is on the whitelist: " + name);
    return 0;
}

static int b2_12_test_read_page() {
    namespace sg = horeyeus::shortcut_groups;
    namespace kb = horeyeus::keybinds;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    std::string rows = "[";
    for (const auto& a : kb::actions()) rows += std::string("{\"action\":\"") + a.label + "\",\"keys\":[]},";
    rows += "{\"action\":\"Something new\",\"keys\":[\"Ctrl+Y\"]}]";
    const std::string page = horeyeus::shortcuts_help_html(rows);
    const std::string card = sg::card_body_html(kb::Keymap{});

    size_t last_page = 0, last_card = 0;
    for (const kb::Action* a : sg::sorted_actions()) {
        const size_t p = page.find(std::string("?tab=shortcuts#kb-") + a->id + "\"");
        const size_t c = card.find(std::string("id=\"kb-") + a->id + "\"");
        CHECK(p != std::string::npos && c != std::string::npos && p > last_page && c > last_card, std::string("b2-12: same order on both pages: ") + a->id);
        last_page = p;
        last_card = c;
    }
    CHECK(has(page, "<h2 class=\"sc-h\">Tabs</h2>") && has(page, "<h2 class=\"sc-h\">Other</h2>") && has(page, "<td>Something new</td>") &&
          b2_12_count(page, ">Change</a>") == kb::actions().size(), "b2-12: an unknown name stands under Other without Change");
    CHECK(has(page, "data-find=\"ctrl y\"") && has(page, "aria-label=\"Change the shortcut of Mute tab\"") && has(page, ">Clear search</a>"),
          "b2-12: search data, link names and Clear search");
    // ?q= is read by the script and only ever becomes the value of the field, so "<script>" stays text.
    CHECK(has(page, "new URLSearchParams(location.search||window.__pageQuery||'').get('q')") &&
          has(page, "document.getElementById('sc-q').value=q;") && !has(page, "innerHTML") && !has(page, "document.write"),
          "b2-12: the search from the address is only text");
    CHECK(horeyeus::page_messages::posted_by(page).empty(), "b2-12: the page to read posts nothing");
    return 0;
}

static int run_b2_12_tests() {
    if (int r = b2_12_test_groups()) return r;
    if (int r = b2_12_test_changes()) return r;
    if (int r = b2_12_test_card()) return r;
    if (int r = b2_12_test_read_page()) return r;
    return 0;
}
