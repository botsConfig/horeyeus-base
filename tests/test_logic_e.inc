// Tests for the FIX3 wiring round, unit "logic_e". Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/ui_fix3.hpp"
#include "../src/port_common.hpp"
#include "../src/page_messages.hpp"

static int run_logic_e_tests() {
    // ==================== [fix3] 4: the selected tab survives a restart ====================
    {
        namespace f3 = horeyeus::fix3;
        CHECK(f3::selected_line(0) == "sel 0\n" && f3::selected_line(12) == "sel 12\n", "fix3 sel: line format");
        const std::string file = "https://a.example/\npin https://b.example/\nhttps://c.example/\nsel 2\n";
        CHECK(f3::parse_selected(file, 3) == std::optional<size_t>(2), "fix3 sel: parsed");
        CHECK(!f3::parse_selected(file, 2).has_value(), "fix3 sel: beyond the loaded tabs: ignored");
        CHECK(!f3::parse_selected("https://a.example/\nhttps://c.example/\n", 2).has_value(), "fix3 sel: an old file has no line");
        CHECK(f3::parse_selected("sel 1\r\nhttps://a.example/\r\n", 2) == std::optional<size_t>(1), "fix3 sel: CRLF and position do not matter");
        for (const char* bad : {"sel \n", "sel x\n", "sel -1\n", "sel 1 2\n", "sel 1000\n", "sel +1\n", "SEL 1\n", " sel 1\n", "sel  1\n"})
            CHECK(!f3::parse_selected(bad, 50).has_value(), std::string("fix3 sel: rejects ") + bad);
        CHECK(f3::parse_selected("sel x\nsel 1\n", 5) == std::optional<size_t>(1), "fix3 sel: a bad line is skipped");
        CHECK(f3::selected_position({7, 9, 4}, 4) == std::optional<size_t>(2) && !f3::selected_position({7, 9, 4}, 5).has_value(), "fix3 sel: position in the saved order");

        // Through the real session files: an old loader still reads the same tabs, and a new file without the line selects tab 1.
        const fs::path root = test_tmp_path("fix3-sel");
        fs::create_directories(root);
        horeyeus::UserConfig c;
        c.restore_tabs = true;
        c.tor_whole_browser = false;
        const std::string path = horeyeus::port::open_tabs_path(root.string());
        CHECK(!f3::append_selected(path, 1) && !fs::exists(path), "fix3 sel: no file, no line (nothing is created)");
        CHECK(!f3::read_selected(path, 3).has_value(), "fix3 sel: no file, no selection");
        horeyeus::port::save_open_session(c, {{"https://a.example/", false}, {"https://b.example/", true}, {"https://c.example/", false}}, root.string());
        CHECK(!f3::read_selected(path, 3).has_value(), "fix3 sel: a file written before the line existed selects nothing");
        CHECK(f3::append_selected(path, 2), "fix3 sel: line appended");
        const auto tabs = horeyeus::port::load_open_session(c, root.string());
        CHECK(tabs.size() == 3 && tabs[0].url == "https://b.example/" && tabs[0].pinned && tabs[2].url == "https://c.example/", "fix3 sel: the session loader skips the line and keeps the tabs");
        CHECK(f3::read_selected(path, tabs.size()) == std::optional<size_t>(2), "fix3 sel: read back");
        // The next save writes the file anew: a stale line is gone.
        horeyeus::port::save_open_session(c, {{"https://a.example/", false}}, root.string());
        CHECK(!f3::read_selected(path, 1).has_value(), "fix3 sel: a new save drops the old selection");
        // Setting off: the file (and the line) go away.
        c.restore_tabs = false;
        horeyeus::port::save_open_session(c, {{"https://a.example/", false}}, root.string());
        CHECK(!fs::exists(path), "fix3 sel: setting off removes the file");
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    // ==================== [fix3] 5b: offline reading copies are not history ====================
    {
        namespace f3 = horeyeus::fix3;
        const std::string d = "/home/u/.local/share/prowseir/reading_offline";
        CHECK(f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/abc.mhtml", d), "fix3 offline: a copy in the folder");
        CHECK(f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/a%20b%2Ec.mhtml", d), "fix3 offline: escapes decoded");
        CHECK(f3::is_offline_copy_uri("file://localhost/home/u/.local/share/prowseir/reading_offline/abc.mhtml#x", d), "fix3 offline: localhost and fragment");
        CHECK(f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/abc.mhtml", d + "/"), "fix3 offline: folder with a trailing slash");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline", d), "fix3 offline: the folder itself is not a copy");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/../x.mhtml", d), "fix3 offline: dot dot leaves the folder");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/%2e%2e/x.mhtml", d), "fix3 offline: encoded dot dot leaves the folder");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline2/abc.mhtml", d), "fix3 offline: a sibling with the same prefix is not inside");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/Downloads/page.mhtml", d), "fix3 offline: another local file is still history");
        CHECK(!f3::is_offline_copy_uri("https://example.org/home/u/.local/share/prowseir/reading_offline/a", d), "fix3 offline: not a file address");
        CHECK(!f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/a%", d) && !f3::is_offline_copy_uri("file:///home/u/.local/share/prowseir/reading_offline/a%00b", d), "fix3 offline: bad escapes");
        CHECK(!f3::is_offline_copy_uri("file:///x/a.mhtml", "") && !f3::is_offline_copy_uri("file:///x/a.mhtml", "relative/dir"), "fix3 offline: no folder, no match");
    }
    // ==================== [fix3] 7: whitelist entries for the reading page and the theme bridge ====================
    {
        namespace pm = horeyeus::page_messages;
        for (const char* n : {"reading_toggle:", "reading_remove:", "reading_open:"}) {
            const auto* m = pm::find(n);
            CHECK(m && (m->ports & pm::kLinux), std::string("fix3 whitelist: Linux handles ") + n);
        }
        const auto* ti = pm::find("theme_install:");
        CHECK(ti && ti->ports == pm::kAll, "fix3 whitelist: theme_install: on all ports");
        CHECK(!pm::find("media_fs:") && !pm::find("media_fs:enter"), "fix3 whitelist: media_fs is a web-page script message, not a built-in page message");
    }
    // ==================== [fix3] 2: tab group chip text ====================
    {
        CHECK(horeyeus::fix3::chip_text("Work", false) == "Work", "fix3 chip: expanded group shows its name");
        CHECK(horeyeus::fix3::chip_text("Work", true) == "\xE2\x96\xB8 Work", "fix3 chip: a collapsed group is marked");
    }
    // ==================== [fix3] 8: the AI page opens by itself once per revision ====================
    {
        namespace f3 = horeyeus::fix3;
        CHECK(f3::ai_autoopen_due(true, "", 1), "fix3 ai auto-open: pending and never shown opens it");
        CHECK(!f3::ai_autoopen_due(true, "1", 1), "fix3 ai auto-open: not again for the same revision");
        CHECK(f3::ai_autoopen_due(true, "1", 2), "fix3 ai auto-open: a newer revision opens it once more");
        CHECK(!f3::ai_autoopen_due(false, "", 1), "fix3 ai auto-open: answered onboarding never opens it");
        CHECK(f3::ai_autoopen_due(true, "x", 1) && f3::ai_autoopen_due(true, "-1", 1) && f3::ai_autoopen_due(true, "99999999999", 1), "fix3 ai auto-open: junk counts as never shown");
        CHECK(!f3::ai_autoopen_due(true, "7", 1), "fix3 ai auto-open: a newer stored revision is not shown again");
        horeyeus::UserConfig c;
        CHECK(c.ai_autoopen_shown.empty(), "fix3 ai auto-open: default is empty");
        c.ai_autoopen_shown = "1";
        const fs::path root = test_tmp_path("fix3-ai");
        fs::create_directories(root);
        const std::string ini = (root / "config.ini").string();
        c.save(ini);
        horeyeus::UserConfig d;
        d.load(ini);
        CHECK(d.ai_autoopen_shown == "1" && d.ai_onboarded_version.empty(), "fix3 ai auto-open: saved and loaded, separate from the page's own field");
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    return 0;
}
