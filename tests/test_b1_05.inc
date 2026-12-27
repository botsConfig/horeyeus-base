// Tests for item 05, the privacy check-up card at the top of Settings > Privacy and security.
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under horeyeus::platform::temp_root_dir().
#include "../src/builtin_pages.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/privacy_checkup.hpp"
#include "../src/privacy_manager.hpp"
#include "../src/web_suggest.hpp"

#include <fstream>
#include <string>
#include <vector>

static bool b105_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static size_t b105_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

// The line with this id; an empty one (empty id) when the card has none.
static horeyeus::privacy_checkup::CheckItem b105_line(const horeyeus::UserConfig& cfg, const std::string& id) {
    for (const auto& it : horeyeus::privacy_checkup::items(cfg)) if (it.id == id) return it;
    return {};
}

static int run_b1_05_tests() {
    namespace pfs = std::filesystem;
    namespace pc = horeyeus::privacy_checkup;
    using pc::State;
    std::error_code ec;
    const pfs::path dir = test_tmp_path("horeyeus_test_b1_05");
    pfs::remove_all(dir, ec);
    pfs::create_directories(dir, ec);
    const std::string list_file = (dir / "easylist.txt").string();
    { std::ofstream(list_file) << "||ads.example^\n"; }

    const horeyeus::UserConfig fresh;

    // ---- the lines of a fresh profile ----
    {
        std::string ids;
        for (const auto& it : pc::items(fresh)) ids += it.id + " ";
#if defined(__linux__)
        CHECK(ids == "cookies links ads popups exit typing tabs logs ", "b1-05: the eight lines in their order: " + ids);
        CHECK(pc::summary(pc::items(fresh)) == "3 protections on. 5 things you can change.", "b1-05: summary of today's defaults");
#else
        CHECK(ids == "cookies links popups typing tabs logs ", "b1-05: lines without the filter list and cookies at exit: " + ids);
#endif
        for (const auto& it : pc::items(fresh)) {
            CHECK(it.state != State::Attention, "b1-05: nothing needs attention by default: " + it.id);
            CHECK(it.state == State::On ? (it.button.empty() && it.message.empty() && it.href.empty())
                                        : (!it.button.empty() && it.message.empty() != it.href.empty()),
                  "b1-05: a line that is On has no button, any other has one action: " + it.id);
        }
        CHECK(!fresh.strict_tracker_block_on_start && !fresh.strip_tracking_params, "b1-05: no default changes");
    }

    // ---- both values of each setting ----
    {
        horeyeus::UserConfig c;
        CHECK(b105_line(c, "cookies").state == State::Off && b105_line(c, "cookies").button == "Turn on", "b1-05: cookies off");
        c.strict_tracker_block_on_start = true;
        CHECK(b105_line(c, "cookies").state == State::On, "b1-05: cookies on");
        CHECK(b105_line(c, "links").state == State::Off && b105_line(c, "links").message == "cfg_cleantrack:1", "b1-05: links off");
        c.strip_tracking_params = true;
        CHECK(b105_line(c, "links").state == State::On, "b1-05: links on");
        CHECK(b105_line(c, "popups").state == State::Off && b105_line(c, "popups").button == "Open setting", "b1-05: pop-ups allowed");
        c.set_block_popups(true);
        CHECK(b105_line(c, "popups").state == State::On, "b1-05: pop-ups blocked");
        CHECK(b105_line(c, "tabs").state == State::On, "b1-05: tabs forgotten");
        c.restore_tabs = true;
        CHECK(b105_line(c, "tabs").state == State::Off && b105_line(c, "tabs").button == "Stop reopening tabs" &&
                  b105_line(c, "tabs").message == "cfg_restore_tabs:0" && b105_has(b105_line(c, "tabs").text, "reopens your last tabs"),
              "b1-05: tabs reopened");
        CHECK(b105_line(c, "logs").state == State::On, "b1-05: no debug logs");
        c.debug_logs_enabled = true;
        CHECK(b105_line(c, "logs").state == State::Attention && b105_line(c, "logs").button == "Turn off logs" &&
                  b105_line(c, "logs").message == "cfg_debuglogs:0",
              "b1-05: debug logs on need attention");
#if defined(__linux__)
        // Cookies are forgotten at closing anyway; only a saved session with cookies keeps them.
        const pfs::path saved = pfs::path(horeyeus::UserConfig::data_root_dir()) / "saved_data";
        pfs::remove(saved / "tabs.txt", ec);
        CHECK(b105_line(c, "exit").state == State::On, "b1-05: nothing saved, cookies forgotten at exit");
        pfs::create_directories(saved / "webkit_data", ec);
        std::ofstream(saved / "tabs.txt") << "";
        std::ofstream(saved / "webkit_data" / "cookies.sqlite") << "x";
        CHECK(b105_line(c, "exit").state == State::Off && b105_line(c, "exit").message == "cfg_clear_cookies_exit:1", "b1-05: cookies kept at exit");
        c.clear_cookies_on_exit = true;
        CHECK(b105_line(c, "exit").state == State::On, "b1-05: cookies deleted at exit");
        pfs::remove(saved / "tabs.txt", ec);
        pfs::remove_all(saved / "webkit_data", ec);
#endif
    }

    // ---- what is typed ----
    {
        horeyeus::UserConfig c;
        CHECK(b105_line(c, "typing").state == State::Off && b105_line(c, "typing").href == "[data-post=cfg_websug]", "b1-05: live suggestions on");
        horeyeus::UserConfig off = c;
        off.web_suggestions_enabled = false;
        horeyeus::UserConfig tor = c;
        tor.tor_whole_browser = true;
        horeyeus::UserConfig custom = c;
        custom.search_engine = "custom";
        custom.custom_search_url = "https://search.example/?q=%s";
        for (const auto* q : {&off, &tor, &custom}) {
            CHECK(b105_line(*q, "typing").state == State::On && b105_has(b105_line(*q, "typing").text, "until you press Enter"),
                  "b1-05: suggestions off, Tor and a custom address count as On");
            CHECK(!horeyeus::web_suggest_wanted(*q, "weather today"), "b1-05: and nothing is sent then");
        }
        horeyeus::UserConfig iso = c;
        iso.isolate_tabs = true;
        CHECK(b105_line(iso, "typing").state == State::Off, "b1-05: isolated tabs alone do not count");
    }

#if defined(__linux__)
    // ---- the filter list ----
    {
        horeyeus::UserConfig c;
        c.filter_list_path = list_file;
        CHECK(b105_line(c, "ads").state == State::Off && b105_line(c, "ads").button == "Choose a list", "b1-05: list switched off");
        c.adblock_enabled = true;
        CHECK(b105_line(c, "ads").state == State::On && b105_has(b105_line(c, "ads").text, "Uses your list file"), "b1-05: list on, file there");
        c.filter_list_path = (dir / "nowhere.txt").string();
        CHECK(b105_line(c, "ads").state == State::Attention && b105_line(c, "ads").href == "#cfg-filter-list" &&
                  b105_has(b105_line(c, "ads").text, "Nothing is blocked"),
              "b1-05: list on, file missing");
        c.filter_list_path.clear();
        CHECK(b105_line(c, "ads").state == State::Attention, "b1-05: list on without a path");
        c.adblock_enabled = false;
        CHECK(b105_line(c, "ads").state == State::Off, "b1-05: a missing file alone is not a warning");
    }
#endif

    // ---- the summary ----
    {
        auto make = [](int on, int off, int attention) {
            std::vector<pc::CheckItem> v;
            for (const auto& [n, s] : {std::pair<int, State>{on, State::On}, {off, State::Off}, {attention, State::Attention}})
                for (int i = 0; i < n; ++i) {
                    pc::CheckItem it;
                    it.state = s;
                    v.push_back(it);
                }
            return pc::summary(v);
        };
        CHECK(make(0, 0, 0).empty(), "b1-05: nothing to sum up");
        CHECK(make(1, 0, 0) == "1 protection on." && make(4, 0, 0) == "4 protections on.", "b1-05: protections, singular and plural");
        CHECK(make(0, 1, 0) == "1 thing you can change." && make(0, 3, 0) == "3 things you can change.", "b1-05: things, singular and plural");
        CHECK(make(0, 0, 1) == "1 needs attention." && make(0, 0, 2) == "2 need attention.", "b1-05: attention, singular and plural");
        CHECK(make(4, 3, 1) == "4 protections on. 3 things you can change. 1 needs attention.", "b1-05: all three parts");
        CHECK(make(2, 0, 2) == "2 protections on. 2 need attention.", "b1-05: a zero part is left out");
    }

    // ---- buttons and messages ----
    {
        horeyeus::UserConfig c;
        c.restore_tabs = true;
        c.debug_logs_enabled = true;
        const std::string card = pc::card_html(c);
        for (const auto& it : pc::items(c)) {
            if (it.message.empty()) continue;
            const std::string name = it.message.substr(0, it.message.find(':') + 1);
            CHECK(horeyeus::page_messages::find(name) != nullptr, "b1-05: the button message is on the whitelist: " + it.message);
            CHECK(b105_has(card, "post('" + it.message + "')"), "b1-05: the card posts " + it.message);
        }
        const std::string rs = horeyeus::page_actions::route_script("tok");
        for (const char* m : {"cfg_clear_cookies_exit:", "cfg_restore_tabs:", "cfg_debuglogs:"})
            CHECK(b105_has(rs, std::string("'") + m + "'"), std::string("b1-05: the page stays live for ") + m);
        CHECK(!b105_has(rs, "'cfg_strict_trk:'") && !b105_has(rs, "'cfg_cleantrack:'"), "b1-05: handlers that redraw Settings stay routed");
        CHECK(b105_has(card, "post('cfg_restore_tabs:0');setTimeout(()=>location.reload(),150)") &&
                  b105_has(card, "post('cfg_debuglogs:0');setTimeout(()=>location.reload(),150)"),
              "b1-05: a live message is followed by a reload");
        CHECK(b105_has(card, "reloadHint(true);chkKeep();post('cfg_cleantrack:1')"), "b1-05: the links button shows the reload hint first");
        CHECK(!b105_has(card, "post('cfg_popups") && !b105_has(card, "post('cfg_websug") && b105_has(card, "chkGoto('#cfg-block-popups')") &&
                  b105_has(card, "chkGoto('[data-post=cfg_websug]')"),
              "b1-05: pop-ups and suggestions jump and post nothing");
        CHECK(b105_has(card, "aria-label=\"Turn on: Block cookies from other sites\""), "b1-05: the button says what it is for");
        CHECK(b105_has(card, "<span class=\"pill danger\">Needs attention</span>") && b105_has(card, "btn btn-sm btn-primary") &&
                  b105_has(card, "<span class=\"pill\">Off</span>") && b105_has(pc::card_html(fresh), "<span class=\"pill ok\">On</span>"),
              "b1-05: state pills and the primary button");
        CHECK(!b105_has(card, "row-title"), "b1-05: the settings search finds the lines by their keywords only");
        CHECK(!b105_has(card, "is on for the whole browser") && !b105_has(card, "Every tab is isolated"), "b1-05: no mode line by default");
        horeyeus::UserConfig modes;
        modes.tor_whole_browser = true;
        CHECK(b105_has(pc::card_html(modes), "<p class=\"muted\">Tor is on for the whole browser.</p>"), "b1-05: Tor line");
        modes.isolate_tabs = true;
        CHECK(b105_has(pc::card_html(modes), "<p class=\"muted\">Tor is on for the whole browser. Every tab is isolated.</p>"), "b1-05: both modes");
    }

    // ---- on the Settings page ----
    {
        horeyeus::ExtensionsManager em;
        em.init((dir / "extensions").string());
        horeyeus::PrivacyManager pm;
        pm.init_directories((dir / "privacy").string());
        horeyeus::UserConfig c;
        c.adblock_enabled = true;
        c.filter_list_path = (dir / "<img src=x onerror=a()>\"").string();
        const std::string html = horeyeus::build_settings_page_html(c, em, "privacy", &pm);
        const size_t sec = html.find("<section id=\"sec-privacy\""), next = html.find("<section id=\"sec-browsing\"");
        const size_t hint = html.find("id=\"reload-hint\""), card = html.find("id=\"privacy-checkup\""), first = html.find("<span>Tracking protection</span>");
        CHECK(b105_count(html, "id=\"privacy-checkup\"") == 1 && sec != std::string::npos && sec < hint && hint < card && card < first && first < next,
              "b1-05: the card is in the privacy section, once, between the reload hint and Tracking protection");
        CHECK(!b105_has(html, "<img src=x onerror") && !b105_has(pc::card_html(c), "onerror"), "b1-05: nothing from the list path reaches the page as HTML");
        // every jump target exists on the page
        CHECK(b105_has(html, "id=\"cfg-filter-list\"") && b105_has(html, "id=\"cfg-block-popups\"") && b105_has(html, "data-post=\"cfg_websug\""),
              "b1-05: the rows the buttons jump to are there");
    }

    pfs::remove_all(dir, ec);
    return 0;
}
