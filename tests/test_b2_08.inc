// Tests for "What is new": release_info.hpp, whats_new.hpp, the About page, the start page card and release_seen.
// Included by tests/test_suite.cpp after the CHECK macro. Files only below the temporary folder.
#include "../src/about_page.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/whats_new.hpp"

#include <fstream>
#include <string>
#include <vector>

static size_t b2_08_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int run_b2_08_tests() {
    namespace wn = horeyeus::whats_new;
    const std::string id = horeyeus::kBetaRelease;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // The header and the top block of docs/BETA_RELEASES.md must agree. The document is found from this file's path and
    // is not there in a packaged test run.
    {
        std::ifstream doc(fs::path(__FILE__).parent_path().parent_path() / "docs" / "BETA_RELEASES.md");
        if (doc && !id.empty()) {
            std::string heading, block;
            for (std::string line; std::getline(doc, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("## ", 0) == 0) {
                    if (!heading.empty()) break;
                    heading = line;
                } else if (!heading.empty()) {
                    block += line + "\n";
                }
            }
            CHECK(heading == "## beta-" + id + " (" + horeyeus::kBetaDate + ")",
                  "b2-08: release id and date are those of the top block of docs/BETA_RELEASES.md: " + heading);
            const auto written = wn::parse_notes(block);
            const auto built = wn::parse_notes(horeyeus::kReleaseNotes);
            CHECK(written.size() == built.size(), "b2-08: the same groups as in the document");
            for (size_t g = 0; g < built.size(); ++g) {
                CHECK(written[g].name == built[g].name && written[g].entries.size() == built[g].entries.size(),
                      "b2-08: group " + built[g].name + " has as many entries as in the document");
                for (size_t i = 0; i < built[g].entries.size(); ++i)
                    CHECK(written[g].entries[i].title == built[g].entries[i].title,
                          "b2-08: the titles are those of the document, in its order: " + built[g].entries[i].title);
            }
        }
        CHECK(horeyeus::valid_release_id(id), "b2-08: the release id can be kept in config.ini");
        CHECK(id.empty() || !wn::date_text(horeyeus::kBetaDate).empty(), "b2-08: the release date is a date");
    }

    {
        const auto groups = wn::parse_notes(
            "New\r\n- First: one `code` thing.\r\n- Only a title\r\n- Pages at perow://pages/: all of them: listed.\r\n\r\n"
            "Easier to use\r\n- <b> & co: <i>.\r\nEmpty group\r\n");
        CHECK(groups.size() == 2 && groups[0].name == "New" && groups[1].name == "Easier to use",
              "b2-08: two groups, a group without entries is left out");
        CHECK(groups[0].entries.size() == 3 && groups[0].entries[0].title == "First" && groups[0].entries[0].sentence == "one code thing.",
              "b2-08: title and sentence, backquotes removed");
        CHECK(groups[0].entries[1].title == "Only a title" && groups[0].entries[1].sentence.empty(), "b2-08: a line without a colon is all title");
        CHECK(groups[0].entries[2].title == "Pages at perow://pages/" && groups[0].entries[2].sentence == "all of them: listed.",
              "b2-08: the first colon followed by a space separates");
        CHECK(groups[1].entries.size() == 1 && groups[1].entries[0].title == "<b> & co" && groups[1].entries[0].sentence == "<i>.",
              "b2-08: markup stays text");
        CHECK(wn::parse_notes("").empty() && wn::parse_notes("New\n\nEasier to use\n").empty(), "b2-08: an empty text has no groups");
        const std::string card = wn::about_card_for("9.9.9-1", "New\n- <b>: <script>.\n");
        CHECK(has(card, "&lt;b&gt;") && has(card, "&lt;script&gt;.") && !has(card, "<b>") && !has(card, "<script>"),
              "b2-08: the About card escapes the notes");
        CHECK(!has(card, "Easier to use") && !has(card, "wn-all"), "b2-08: no empty group and no button for a short list");
        CHECK(wn::about_card_for("", "New\n- A: b.\n").empty() && wn::home_card_for("", "New\n- A: b.\n").empty(),
              "b2-08: no cards without a release id");
    }

    {
        std::string notes = "New\n";
        for (int i = 1; i <= 14; ++i) notes += "- Entry " + std::to_string(i) + ": text.\n";
        CHECK(!has(wn::about_card_for("9.9.9-1", notes), "wn-all") && !has(wn::about_card_for("9.9.9-1", notes), " hidden"),
              "b2-08: fourteen entries are all shown");
        notes += "Easier to use\n";
        for (int i = 15; i <= 18; ++i) notes += "- Entry " + std::to_string(i) + ": text.\n";
        const std::string card = wn::about_card_for("9.9.9-1", notes);
        CHECK(has(card, "id=\"whats-new\"><h2>What is new in beta 9.9.9-1</h2>") && has(card, ">Show all 18</button>") &&
              has(card, "aria-expanded=\"false\""), "b2-08: the card names the release and offers the rest");
        CHECK(b2_08_count(card, "<li") == 18 && b2_08_count(card, "<li hidden>") == 3 && b2_08_count(card, "<li tabindex=\"-1\" hidden>") == 1,
              "b2-08: the entries after the fourteenth are hidden, the first of them takes the focus");
        CHECK(has(card, "margin:16px 0 8px\" hidden>Easier to use</h3><ul class=\"grid-2 wn-list\" hidden>"),
              "b2-08: a group that is wholly behind the button is hidden with its heading");

        const std::string home = wn::home_card_for("9.9.9-1", notes);
        CHECK(has(home, "id=\"home-news\" open><summary>PEROW was updated</summary>") && has(home, "You now have beta 9.9.9-1.") &&
              has(home, ">Entry 1</span>") && has(home, ">Entry 3</span>") && !has(home, "Entry 4") && !has(home, "text."),
              "b2-08: the start page card names three titles");
        CHECK(has(home, "href=\"perow://about/#whats-new\">See what is new</a>") && has(home, "id=\"news-hide\"") &&
              has(home, "post('cfg_release_seen:9.9.9-1')") && !has(home, "data-hide-card"),
              "b2-08: the start page card has its two buttons and its own message");
    }

    CHECK(wn::date_text("2026-12-27") == "27 December 2026" && wn::date_text("2027-01-05") == "5 January 2027", "b2-08: date words");
    CHECK(wn::date_text("2028-02-29") == "29 February 2028" && wn::date_text("2027-02-29").empty() && wn::date_text("2100-02-29").empty(),
          "b2-08: leap days");
    CHECK(wn::date_text("2026-13-01").empty() && wn::date_text("2026-00-10").empty() && wn::date_text("2026-04-31").empty() &&
          wn::date_text("").empty() && wn::date_text("2026-1-5").empty() && wn::date_text("yesterday!").empty(),
          "b2-08: what is not a date gives nothing");
    CHECK(wn::release_line("9.9.9-1", "2026-12-27") == "Beta release 9.9.9-1, 27 December 2026" &&
          wn::release_line("9.9.9-1", "") == "Beta release 9.9.9-1" && wn::release_line("", "2026-12-27").empty(),
          "b2-08: the release line");

    CHECK(!wn::should_announce("", "") && !wn::should_announce("", "9.9.9-1"), "b2-08: a build without an id announces nothing");
    CHECK(wn::should_announce("9.9.9-2", "9.9.9-1") && wn::should_announce("9.9.9-2", "") && !wn::should_announce("9.9.9-2", "9.9.9-2"),
          "b2-08: an older or unknown release is announced, the same one is not");

    CHECK(horeyeus::valid_release_id("2.6.4-12") && horeyeus::valid_release_id("") && !horeyeus::valid_release_id("2.6.4-1 ") &&
          !horeyeus::valid_release_id("');alert(1)//") && !horeyeus::valid_release_id(std::string(33, '1')),
          "b2-08: what a release id may hold");

    std::error_code ec;
    const fs::path missing = test_tmp_path("b2_08_new_profile.ini");
    const fs::path older = test_tmp_path("b2_08_older_profile.ini");
    fs::remove(missing, ec);
    horeyeus::UserConfig fresh;
    fresh.load(missing.string());
    CHECK(fresh.release_seen == id && !wn::should_announce(fresh), "b2-08: a new profile has nothing to be told");
    CHECK(wn::home_card_html(fresh).empty(), "b2-08: no card for a new profile");
    { std::ofstream(older) << "show_tips=1\n"; }
    horeyeus::UserConfig old;
    old.load(older.string());
    CHECK(old.release_seen.empty() && wn::should_announce(old) == !id.empty(), "b2-08: a profile from an older version sees it");
    old.release_seen = "9.9.9-1";
    old.save(older.string());
    horeyeus::UserConfig back;
    back.load(older.string());
    CHECK(back.release_seen == "9.9.9-1", "b2-08: the seen release is saved");
    CHECK(has(back.export_config_text(), "release_seen=9.9.9-1\n"), "b2-08: the seen release is exported");
    back.import_config_text("release_seen=<b>\n");
    CHECK(back.release_seen.empty(), "b2-08: a wrong value in the file is dropped");
    back.release_seen = "9.9.9-1";
    back.reset_to_defaults();
    CHECK(back.release_seen == "9.9.9-1", "b2-08: reset keeps the seen release");
    fs::remove(older, ec);

    {
        horeyeus::UserConfig cfg;
        const fs::path own = cfg.config_path();  // in the throwaway profile of the test run
        const bool had = fs::exists(own, ec);
        cfg.release_seen = "9.9.9-1";
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        const std::string root = test_tmp_path("b2_08_data").string();
        for (const std::string& wrong : {std::string("cfg_release_seen:"), std::string("cfg_release_seen:9.9.9-2"),
                                         "cfg_release_seen:" + id + "x"}) {
            const auto r = horeyeus::port::apply_setting(wrong, cfg, keys, rules, root);
            CHECK(r.handled && !r.pages_changed && r.toast.empty() && cfg.release_seen == "9.9.9-1",
                  "b2-08: a wrong id changes nothing: " + wrong);
        }
        const auto r = horeyeus::port::apply_setting("cfg_release_seen:" + id, cfg, keys, rules, root);
        CHECK(r.handled && !r.pages_changed && !r.layout_changed && r.toast.empty() && cfg.release_seen == (id.empty() ? "9.9.9-1" : id),
              "b2-08: this build's id is saved without a message or a reload");
        if (!had) fs::remove(own, ec);
    }

    {
        bool listed = false, live = false;
        for (const auto& m : horeyeus::page_messages::all()) listed = listed || std::string(m.name) == "cfg_release_seen:";
        for (const auto& m : horeyeus::page_actions::live_page_messages()) live = live || m == "cfg_release_seen:";
        CHECK(listed && live, "b2-08: the message is whitelisted and live");
    }

    {
        horeyeus::AboutInfo info;
        info.version = "1.2.3";
        CHECK(!has(horeyeus::report_text(info), "Beta release"), "b2-08: no beta line in the report without a release");
        horeyeus::UserConfig cfg;
        std::string page = horeyeus::about_page_html(info, cfg);
        CHECK(!has(page, "Beta release") && !has(page, "id=\"whats-new\""), "b2-08: the About page of a stable build shows the version only");
        info.release = "9.9.9-1";
        info.release_date = "2026-12-27";
        CHECK(horeyeus::report_text(info).rfind("PEROW 1.2.3\nBeta release: 9.9.9-1\n", 0) == 0,
              "b2-08: the report names the release after the version");
        page = horeyeus::about_page_html(info, cfg);
        CHECK(has(page, "PEROW 1.2.3</h2><p class=\"muted\">Beta release 9.9.9-1, 27 December 2026</p>"),
              "b2-08: the version card names the release");
        CHECK(!id.empty() == has(page, "post('cfg_release_seen:"), "b2-08: an unseen release is reported by the About page");
        const horeyeus::AboutInfo built = horeyeus::collect(cfg, 0, "", "", "");
        CHECK(built.release == id && built.release_date == horeyeus::kBetaDate, "b2-08: the About page takes the values of this build");
        page = horeyeus::about_page_html(built, cfg);
        CHECK(!has(page, "Beta release") && !has(page, "What is new in beta"),
              "b2-08: stable build keeps release notes without a beta label");
        CHECK(!id.empty() == has(page, "id=\"whats-new\""), "b2-08: the About page of a beta build has the card");
        CHECK(id.empty() || page.find("id=\"whats-new\"") < page.find("<h2>Details</h2>"), "b2-08: the card is before the details");
        cfg.release_seen = id;
        CHECK(!has(horeyeus::about_page_html(built, cfg), "cfg_release_seen"), "b2-08: the page posts nothing when the release was seen");

        horeyeus::UserConfig seen;
        seen.release_seen = id;
        CHECK(!has(horeyeus::build_home_page_html(horeyeus::BookmarkManager(), seen), "id=\"home-news\""),
              "b2-08: no start page card once seen");
        horeyeus::UserConfig unseen;
        const std::string home = horeyeus::build_home_page_html(horeyeus::BookmarkManager(), unseen);
        CHECK(!id.empty() == has(home, "id=\"home-news\""), "b2-08: the start page card after an update");
        CHECK(id.empty() || has(home, "<div class=\"home-cards\"><details class=\"card\" id=\"home-news\""), "b2-08: it is the first card");
    }
    return 0;
}
