// Tests for item 03, Find what I selected, and F3 for the next match (find_seed.hpp and the two keybind actions). Included
// by tests/test_suite.cpp after the CHECK macro. Pure logic, no files.
#include "../src/find_seed.hpp"
#include "../src/keybinds.hpp"

static int b2_03_seed_tests() {
    namespace fsd = horeyeus::find_seed;
    CHECK(fsd::seed_from_selection("word") == "word", "b2-03: one word");
    CHECK(fsd::seed_from_selection("two words") == "two words", "b2-03: spaces inside stay");
    CHECK(fsd::seed_from_selection("  word \t") == "word", "b2-03: spaces at both ends are cut");
    CHECK(fsd::seed_from_selection("word\r\n") == "word", "b2-03: the line end of a whole-line selection is cut");
    CHECK(fsd::seed_from_selection("\xC2\xA0word\xC2\xA0") == "word", "b2-03: no-break spaces at the ends are cut");
    CHECK(fsd::seed_from_selection("\xE2\x80\x8F" "word" "\xE2\x80\x8E") == "word", "b2-03: direction marks at the ends are cut");
    CHECK(fsd::seed_from_selection("a\xC2\xA0" "b") == "a\xC2\xA0" "b", "b2-03: a no-break space inside stays");
    CHECK(fsd::seed_from_selection(std::string(100, 'x')) == std::string(100, 'x'), "b2-03: 100 characters are used");
    CHECK(fsd::seed_from_selection(std::string(101, 'x')).empty(), "b2-03: 101 characters are not");
    CHECK(fsd::seed_from_selection("  " + std::string(100, 'x') + "  ") == std::string(100, 'x'), "b2-03: the cut ends do not count");
    std::string euros;
    for (int i = 0; i < 100; ++i) euros += "\xE2\x82\xAC";
    CHECK(fsd::seed_from_selection(euros) == euros, "b2-03: 100 characters of three bytes each");
    CHECK(fsd::seed_from_selection(euros + "\xE2\x82\xAC").empty(), "b2-03: 101 characters of three bytes are not");
    CHECK(fsd::seed_from_selection("one\ntwo").empty(), "b2-03: a line break in the middle");
    CHECK(fsd::seed_from_selection("one\xE2\x80\xA8two").empty(), "b2-03: a Unicode line separator in the middle");
    CHECK(fsd::seed_from_selection(std::string("a\0b", 3)).empty(), "b2-03: a control character");
    CHECK(fsd::seed_from_selection("   ").empty(), "b2-03: only spaces");
    CHECK(fsd::seed_from_selection("").empty(), "b2-03: empty text");
    CHECK(fsd::seed_from_selection("ab\xC3").empty(), "b2-03: broken UTF-8, cut off");
    CHECK(fsd::seed_from_selection("a\x80" "b").empty(), "b2-03: broken UTF-8, stray byte");
    CHECK(fsd::seed_from_selection("\xC0\xAF").empty(), "b2-03: broken UTF-8, overlong");
    CHECK(fsd::seed_from_selection("\xED\xA0\x80").empty(), "b2-03: broken UTF-8, surrogate");

    CHECK(fsd::same_search("Word", "word", false), "b2-03: the same search without match case");
    CHECK(!fsd::same_search("Word", "word", true), "b2-03: another search with match case");
    CHECK(!fsd::same_search("word", "words", false), "b2-03: a longer text is another search");

    CHECK(fsd::count_only_text(false, 5).empty(), "b2-03: not counted");
    CHECK(fsd::count_only_text(true, 0) == "No matches", "b2-03: nothing found");
    CHECK(fsd::count_only_text(true, 1) == "1 match", "b2-03: one match");
    CHECK(fsd::count_only_text(true, 12) == "12 matches", "b2-03: twelve matches");

    CHECK(fsd::step_for("find_next", true) == fsd::Step::Next, "b2-03: next with text");
    CHECK(fsd::step_for("find_prev", true) == fsd::Step::Previous, "b2-03: previous with text");
    CHECK(fsd::step_for("find_next", false) == fsd::Step::OpenBar, "b2-03: next without text opens the bar");
    CHECK(fsd::step_for("find_prev", false) == fsd::Step::OpenBar, "b2-03: previous without text opens the bar");
    return 0;
}

#if defined(__linux__)  // only the Linux port has the two actions
static int b2_03_key_tests() {
    namespace kb = horeyeus::keybinds;
    const std::vector<std::pair<std::string, std::string>> keys = {
        {"f3", "find_next"}, {"ctrl+g", "find_next"}, {"shift+f3", "find_prev"}, {"ctrl+shift+g", "find_prev"}};
    kb::Keymap km, fx;
    CHECK(kb::apply_preset(fx, "firefox"), "b2-03: the firefox preset applies");
    for (const auto& [combo, action] : keys) {
        CHECK(km.action_for(combo) == action, "b2-03: default shortcut leads to " + action + ": " + combo);
        CHECK(fx.action_for(combo) == action, "b2-03: the firefox preset keeps " + combo);
        int uses = 0;
        for (const auto& a : kb::actions())
            for (const auto& c : a.defaults) if (c == combo) ++uses;
        CHECK(uses == 1, "b2-03: no other action has " + combo);
    }
    CHECK(km.match(false, false, false, false, "F3") == "find_next", "b2-03: the F3 key press");
    CHECK(km.match(false, false, true, false, "F3") == "find_prev", "b2-03: the Shift+F3 key press");
    CHECK(km.match(true, false, true, false, "G") == "find_prev", "b2-03: the Ctrl+Shift+G key press");
    const kb::Action* next = kb::find_action("find_next");
    const kb::Action* prev = kb::find_action("find_prev");
    CHECK(next && std::string(next->label) == "Find next", "b2-03: name of find_next");
    CHECK(prev && std::string(prev->label) == "Find previous", "b2-03: name of find_prev");
    CHECK(km.add("reload", "f3"), "b2-03: F3 can be given to another action");
    CHECK(km.match(false, false, false, false, "F3") == "reload", "b2-03: the user's own shortcut wins");
    CHECK(km.combos("find_next") == std::vector<std::string>{"ctrl+g"}, "b2-03: find next keeps its other shortcut");
    return 0;
}
#endif

static int run_b2_03_tests() {
    if (b2_03_seed_tests() != 0) return 1;
#if defined(__linux__)
    if (b2_03_key_tests() != 0) return 1;
#endif
    return 0;
}
