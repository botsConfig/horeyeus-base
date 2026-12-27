// Tests for "links open beside their page, and closing a tab leads back" (tab_order.hpp, ui_life::link_open_mode, the
// settings tab_links_open and tab_after_close and their two rows). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/tab_order.hpp"

namespace b3_02 {

using horeyeus::tab_order::Ref;
using Strip = std::vector<Ref>;
using Ids = std::vector<uint64_t>;

static Ref tab(uint64_t id, uint64_t opener = 0, int64_t shown = 0, int group = 0) { return {id, opener, false, shown, group}; }
static Ref pin(uint64_t id, uint64_t opener = 0, int64_t shown = 0) { return {id, opener, true, shown, 0}; }

static Ids ids(const Strip& s) {
    Ids out;
    for (const Ref& r : s) out.push_back(r.id);
    return out;
}
// What the window does with a link: the new tab takes the slot and the group of its page.
static void open_link(Strip& s, uint64_t id, uint64_t from, const std::string& mode = "beside") {
    namespace to = horeyeus::tab_order;
    const Ref r = tab(id, from, 0, to::group_of(s, from));
    s.insert(s.begin() + static_cast<std::ptrdiff_t>(to::new_link_slot(s, from, mode)), r);
}
// The id shown after closing the shown tab `id`.
static uint64_t close(Strip s, uint64_t id, const std::string& mode = "opener") {
    namespace to = horeyeus::tab_order;
    const size_t at = to::index_of(s, id);
    const uint64_t opener = s[at].opener;
    s.erase(s.begin() + static_cast<std::ptrdiff_t>(at));
    return s.empty() ? 0 : s[to::after_close(s, at, opener, mode)].id;
}

}  // namespace b3_02

static int run_b3_02_tests() {
    namespace to = horeyeus::tab_order;
    namespace ul = horeyeus::ui_life;
    namespace fs = std::filesystem;
    using horeyeus::UserConfig;
    using b3_02::close;
    using b3_02::Ids;
    using b3_02::ids;
    using b3_02::open_link;
    using b3_02::pin;
    using b3_02::Strip;
    using b3_02::tab;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // ---- beside the page ----
    {
        Strip s = {tab(1), tab(9)};  // the page, then an empty new tab
        open_link(s, 2, 1);
        CHECK(ids(s) == (Ids{1, 2, 9}), "b3-02: one link stands right of its page");
        open_link(s, 3, 1);
        CHECK(ids(s) == (Ids{1, 2, 3, 9}), "b3-02: the second link follows the first");
        open_link(s, 4, 1);
        CHECK(ids(s) == (Ids{1, 2, 3, 4, 9}), "b3-02: the third follows the second");
        open_link(s, 5, 2);
        CHECK(ids(s) == (Ids{1, 2, 5, 3, 4, 9}), "b3-02: a link from a child stands beside the child");
        open_link(s, 6, 1);
        CHECK(ids(s) == (Ids{1, 2, 5, 3, 4, 6, 9}), "b3-02: the next link of the page goes behind the child's links too");
    }
    CHECK(to::link_slot({tab(1), tab(2, 1), tab(7), tab(3, 1)}, 1) == 2, "b3-02: a foreign tab in between ends the run");
    CHECK(to::link_slot({tab(7), tab(1)}, 1) == 2, "b3-02: from the last tab");
    CHECK(to::link_slot({tab(1), tab(2)}, 1) == 1, "b3-02: tabs without an opener are not part of the run");
    CHECK(to::link_slot({tab(1), tab(2)}, 5) == 2 && to::link_slot({tab(1), tab(2)}, 0) == 2, "b3-02: an unknown page gives the end");
    CHECK(to::link_slot({}, 1) == 0, "b3-02: an empty strip");
    {
        Strip s = {pin(1), pin(2), tab(8)};
        open_link(s, 3, 1);
        CHECK(ids(s) == (Ids{1, 2, 3, 8}), "b3-02: a link from a pinned tab opens behind the pinned tabs");
        open_link(s, 4, 1);
        CHECK(ids(s) == (Ids{1, 2, 3, 4, 8}), "b3-02: and after earlier links of that page");
    }
    CHECK(to::link_slot({pin(1)}, 1) == 1, "b3-02: a single pinned tab");

    // ---- tab groups ----
    {
        Strip s = {tab(7), tab(1, 0, 0, 3), tab(5, 0, 0, 3), tab(9)};
        open_link(s, 2, 1);
        CHECK(ids(s) == (Ids{7, 1, 2, 5, 9}) && to::group_of(s, 2) == 3, "b3-02: the new tab stands in the page's group");
        open_link(s, 3, 1);
        CHECK(ids(s) == (Ids{7, 1, 2, 3, 5, 9}), "b3-02: further links stay in order inside the group");
        open_link(s, 4, 1, "end");
        CHECK(ids(s) == (Ids{7, 1, 2, 3, 5, 4, 9}), "b3-02: 'at the end' of a grouped page is the end of its group");
    }
    CHECK(to::link_slot({tab(1, 0, 0, 3), tab(2, 1)}, 1) == 1, "b3-02: a child outside the group does not pull the new tab out of it");
    CHECK(to::link_slot({tab(1), tab(2, 1, 0, 4), tab(3, 0, 0, 4)}, 1) == 1, "b3-02: a group behind the page is not split");

    // ---- at the end ----
    {
        Strip s = {tab(1), tab(9)};
        open_link(s, 2, 1, "end");
        open_link(s, 3, 1, "end");
        CHECK(ids(s) == (Ids{1, 9, 2, 3}), "b3-02: at the end, in the order opened");
        CHECK(close(s, 3, "next") == 2 && close(s, 2, "next") == 3, "b3-02: 'the next tab' is the neighbour");
    }

    // ---- after closing: the page it came from ----
    {
        const Strip s = {tab(1), tab(2, 1), tab(3, 1), tab(9)};
        CHECK(close(s, 2) == 3, "b3-02: the next tab opened from the same page");
        CHECK(close(s, 3) == 1, "b3-02: the last of them leads back to the page, not to the new tab");
        CHECK(close({tab(1), tab(3, 1), tab(9)}, 3) == 1, "b3-02: then the page");
        CHECK(close(s, 1) == 2, "b3-02: closing the page itself shows its neighbour");
        CHECK(close(s, 9) == 3, "b3-02: the last tab without an opener shows the one left of it");
    }
    CHECK(close({tab(2, 1), tab(1)}, 2) == 1, "b3-02: first tab, the page stands right of it");
    CHECK(close({tab(1), tab(7), tab(2, 1), tab(8)}, 2) == 1, "b3-02: middle tab goes back over a foreign tab");
    CHECK(close({tab(1), tab(7), tab(2, 1)}, 2) == 1, "b3-02: last tab goes back to the page");
    CHECK(close({tab(2, 1), tab(3, 1), tab(4, 1)}, 2) == 3, "b3-02: the page was closed first: the sibling");
    CHECK(close({tab(2, 1), tab(7)}, 2) == 7, "b3-02: page closed and no sibling: the neighbour");
    CHECK(close({tab(7), tab(2, 1)}, 2) == 7, "b3-02: page closed, last tab: the neighbour");
    CHECK(close({pin(1), tab(7), tab(2, 1)}, 2) == 1, "b3-02: a pinned page is returned to");
    CHECK(close({tab(1)}, 1) == 0 && to::after_close({}, 0, 1, "opener") == 0, "b3-02: one tab left to close");
    CHECK(close({tab(1), tab(2, 1)}, 2) == 1 && close({tab(1), tab(2, 1)}, 1) == 2, "b3-02: two tabs");
    CHECK(close({tab(7), tab(8), tab(9)}, 8) == 9, "b3-02: a tab from the address bar or a bookmark: the neighbour, as before");

    // ---- after closing: used before, next ----
    {
        const Strip s = {tab(1, 0, 4), tab(2, 1, 9), tab(3, 1, 2), tab(4, 0, 7)};
        CHECK(close(s, 2, "recent") == 4, "b3-02: recent: middle tab");
        CHECK(close(s, 1, "recent") == 2, "b3-02: recent: first tab");
        CHECK(close(s, 4, "recent") == 2, "b3-02: recent: last tab");
        CHECK(close({tab(1), tab(2, 0, 5), tab(3)}, 2, "recent") == 3, "b3-02: recent without any other shown tab: the neighbour");
        CHECK(close({tab(1)}, 1, "recent") == 0, "b3-02: recent: one tab");
        CHECK(close(s, 1, "next") == 2 && close(s, 2, "next") == 3 && close(s, 4, "next") == 3, "b3-02: next: first, middle, last");
        CHECK(close({tab(1), tab(7), tab(2, 1), tab(8)}, 2, "next") == 8, "b3-02: next ignores the page");
        CHECK(close({pin(1), tab(2, 1), tab(3)}, 2, "next") == 3, "b3-02: next with a pinned page");
        CHECK(close({tab(1), tab(2, 1), tab(3)}, 2, "nonsense") == 1, "b3-02: an unknown mode is the default");
    }

    // ---- family and memory ----
    {
        const Strip s = {tab(1), tab(2, 1), tab(3, 1), tab(4), tab(5, 2)};
        CHECK(to::same_family(s[0], s[1]) && to::same_family(s[1], s[0]), "b3-02: page and child");
        CHECK(to::same_family(s[1], s[2]), "b3-02: two tabs from one page");
        CHECK(to::same_family(s[1], s[4]) && to::same_family(s[3], s[3]), "b3-02: child and its own child; a tab with itself");
        CHECK(!to::same_family(s[0], s[3]) && !to::same_family(s[3], s[1]), "b3-02: two unrelated tabs have no page in common");
        CHECK(!to::leaves_family(s, 1, 2) && !to::leaves_family(s, 3, 1) && to::leaves_family(s, 1, 4) && to::leaves_family(s, 4, 3),
              "b3-02: the memory ends on a tab that has nothing to do with the page");
        CHECK(!to::leaves_family(s, 0, 4) && !to::leaves_family(s, 77, 4) && !to::leaves_family(s, 1, 77),
              "b3-02: the first tab shown and a closed tab end nothing");
    }

    // ---- clicks and keys ----
    using LO = ul::LinkOpen;
    CHECK(ul::link_open_mode(true, true, 0, ul::kModCtrl) == LO::Background, "b3-02: Ctrl+Enter opens a tab behind");
    CHECK(ul::link_open_mode(true, true, 0, ul::kModCtrl | ul::kModShift) == LO::Foreground, "b3-02: Ctrl+Shift+Enter opens it in front");
    CHECK(ul::link_open_mode(true, true, 0, 0) == LO::Normal && ul::link_open_mode(true, true, 0, ul::kModShift) == LO::Normal,
          "b3-02: Enter without Ctrl is untouched");
    CHECK(ul::link_open_mode(true, false, 0, ul::kModCtrl) == LO::Normal &&
              ul::link_open_mode(true, false, 0, ul::kModCtrl | ul::kModShift) == LO::Normal,
          "b3-02: without a user gesture nothing changes");
    CHECK(ul::link_open_mode(true, true, 0, ul::kModCtrl | ul::kModAlt) == LO::Normal &&
              ul::link_open_mode(false, true, 0, ul::kModCtrl) == LO::Normal,
          "b3-02: Alt, or not a link, is untouched");

    // ---- the settings ----
    CHECK(to::valid_links("beside") && to::valid_links("end") && !to::valid_links("") && !to::valid_links("next"),
          "b3-02: values of Links open");
    CHECK(to::valid_after_close("opener") && to::valid_after_close("recent") && to::valid_after_close("next") &&
              !to::valid_after_close("end"),
          "b3-02: values of After closing a tab");
    {
        UserConfig a;
        CHECK(a.tab_links_open == "beside" && a.tab_after_close == "opener", "b3-02: the defaults");
        a.tab_links_open = "end";
        a.tab_after_close = "recent";
        UserConfig b;
        b.import_config_text(a.export_config_text());
        CHECK(b.tab_links_open == "end" && b.tab_after_close == "recent", "b3-02: both survive export and import");
        b.import_config_text("tab_links_open=beside\ntab_after_close=next\n");
        CHECK(b.tab_links_open == "beside" && b.tab_after_close == "next", "b3-02: and there and back");
        b.import_config_text("tab_links_open=sideways\ntab_after_close=\n");
        CHECK(b.tab_links_open == "beside" && b.tab_after_close == "opener", "b3-02: unknown values give the default");
    }
    {
        const std::string ini = test_tmp_path("b3-02-shared.ini").string();
        UserConfig start;
        start.save(ini);
        UserConfig one, two;
        one.load(ini);
        two.load(ini);
        one.tab_links_open = "end";
        one.save(ini);
        two.tab_after_close = "next";
        two.save(ini);
        UserConfig after;
        after.load(ini);
        CHECK(after.tab_links_open == "end" && after.tab_after_close == "next", "b3-02: two windows each keep the other's change");
    }
    {
        const fs::path dir = test_tmp_path("b3-02-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        UserConfig s;
        const auto apply = [&](const std::string& m) { return horeyeus::port::apply_setting(m, s, keys, rules, dir.string()); };
        CHECK(apply("cfg_tab_links:end").handled && s.tab_links_open == "end", "b3-02: Links open is set");
        CHECK(apply("cfg_tab_after_close:recent").handled && s.tab_after_close == "recent", "b3-02: After closing a tab is set");
        apply("cfg_tab_links:sideways");
        apply("cfg_tab_after_close:sideways");
        CHECK(s.tab_links_open == "end" && s.tab_after_close == "recent", "b3-02: an unknown value changes nothing");
        UserConfig loaded;
        loaded.load();
        CHECK(loaded.tab_links_open == "end" && loaded.tab_after_close == "recent", "b3-02: both are in config.ini");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);
    }

    // ---- messages and rows ----
    {
        const auto& live = horeyeus::page_actions::live_page_messages();
        for (const char* name : {"cfg_tab_links:", "cfg_tab_after_close:"}) {
            const auto* m = horeyeus::page_messages::find(name);
            CHECK(m && (m->ports & horeyeus::page_messages::kLinux), std::string("b3-02: whitelisted: ") + name);
            CHECK(std::find(live.begin(), live.end(), name) != live.end(), std::string("b3-02: the page is not loaded again: ") + name);
        }
        horeyeus::ExtensionsManager em;
        em.init(test_tmp_path("b3-02-extensions").string());
        const std::string page = horeyeus::build_settings_page_html(UserConfig(), em, "browsing");
#if defined(__linux__)
        const size_t ask = page.find("data-post=\"cfg_confirm_close\""), links = page.find("id=\"links-open\""),
                     closing = page.find("data-post=\"cfg_tab_after_close\""), dark = page.find("data-post=\"cfg_force_dark\"");
        CHECK(ask != std::string::npos && links != std::string::npos && closing != std::string::npos && dark != std::string::npos &&
                  ask < links && links < closing && closing < dark,
              "b3-02: the two rows stand after the question about closing a window");
        CHECK(has(page, "<select style=\"width:240px;max-width:100%\" class=\"ctl-mid\" data-post=\"cfg_tab_links\"") &&
                  has(page, "<select style=\"width:240px;max-width:100%\" class=\"ctl-mid\" data-post=\"cfg_tab_after_close\""),
              "b3-02: both lists are equally wide");
        CHECK(has(page, "<option value=\"beside\" selected>Beside the page</option><option value=\"end\">At the end</option>"),
              "b3-02: the choices of Links open");
        CHECK(has(page, "<option value=\"opener\" selected>The page it came from</option><option value=\"recent\">The tab I used before</option>"
                        "<option value=\"next\">The next tab</option>"),
              "b3-02: the choices of After closing a tab");
#else
        CHECK(!has(page, "cfg_tab_links") && !has(page, "cfg_tab_after_close"), "b3-02: no rows where the window does not do it");
#endif
    }
    return 0;
}
