// Tests for "Stored on this computer" (storage_page.hpp: measuring, deleting and the page).
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/storage_page.hpp"
#include "../src/port_common.hpp"

namespace b3_06 {

static void put(const fs::path& file, const std::string& content) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << content;
}

static bool there(const fs::path& file) {
    std::error_code ec;
    return fs::exists(file, ec);
}

static size_t count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

// The markup of one row, "" when the kind has no row.
static std::string row(const std::string& page, const std::string& id) {
    const size_t at = page.find("<div class=\"row\" data-kind=\"" + id + "\">");
    if (at == std::string::npos) return "";
    size_t end = page.find("<div class=\"row\" data-kind=", at + 10);
    const size_t section = page.find("</section>", at);
    if (end == std::string::npos || section < end) end = section;
    return page.substr(at, end - at);
}

}  // namespace b3_06

static int run_b3_06_tests() {
    namespace sp = horeyeus::storage_page;
    using b3_06::count;
    using b3_06::put;
    using b3_06::row;
    using b3_06::there;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    horeyeus::UserConfig cfg;
    std::error_code ec;

    // ---- size and count texts ----
    {
        CHECK(sp::size_text(0) == "0 bytes" && sp::size_text(1) == "1 byte" && sp::size_text(812) == "812 bytes" &&
                  sp::size_text(1023) == "1023 bytes",
              "b3-06: sizes below 1 KB");
        CHECK(sp::size_text(1024) == "1 KB" && sp::size_text(2500) == "2.4 KB" && sp::size_text(4198) == "4.1 KB" &&
                  sp::size_text(84 * 1024) == "84 KB",
              "b3-06: one decimal, .0 left out");
        CHECK(sp::size_text(1048576) == "1 MB" && sp::size_text(1048575) == "1 MB" && sp::size_text(13002342) == "12.4 MB" &&
                  sp::size_text(3ull * 1024 * 1024 * 1024) == "3 GB",
              "b3-06: larger units, never 1024 of one");
        CHECK(sp::count_text(1, "file", "files") == "1 file" && sp::count_text(2, "file", "files") == "2 files" &&
                  sp::count_text(0, "file", "files") == "0 files" && sp::count_text(20000, "file", "files") == "20,000 files",
              "b3-06: 1 file, 2 files");
        CHECK(sp::short_path("/home/anna/.local/share/x", "/home/anna/") == "~/.local/share/x" &&
                  sp::short_path("/home/anna2/x", "/home/anna") == "/home/anna2/x" && sp::short_path("/home/anna", "/home/anna") == "~" &&
                  sp::short_path("/srv/x", "") == "/srv/x",
              "b3-06: the home folder is written as ~");
    }

    // ---- an empty and a missing folder ----
    {
        const fs::path dir = test_tmp_path("b3-06-empty");
        const sp::Measured missing = sp::measure(dir.string());
        CHECK(!missing.readable && missing.files == 0 && missing.bytes == 0, "b3-06: a missing folder is not readable");
        CHECK(has(sp::page_html(cfg, missing, ""), ">&mdash;</strong>") && !has(sp::page_html(cfg, missing, ""), "0 bytes"),
              "b3-06: a missing folder shows a dash, not 0");
        fs::create_directories(dir, ec);
        const sp::Measured m = sp::measure(dir.string());
        CHECK(m.readable && !m.truncated && m.files == 0 && m.bytes == 0, "b3-06: an empty folder");
        const std::string page = sp::page_html(cfg, m, "");
        CHECK(has(page, ">0 bytes</strong> <span class=\"muted\">in 0 files</span>"), "b3-06: the sum of an empty folder");
        CHECK(count(page, "<div class=\"row\" data-kind=") == 0, "b3-06: no rows without data");
        CHECK(has(page, "Nothing stored: history, recently closed tabs, tabs for the next start, saved sessions, list of downloads, "
                        "saved session data and cookies.") &&
                  has(page, "Nothing stored: exported files, crash log, website icons.") && has(page, "Nothing stored: everything else."),
              "b3-06: empty groups are one line");
    }

    // ---- every kind with its files ----
    const fs::path dir = test_tmp_path("b3-06-full");
    {
        const std::string address = "https://secret-address.example/private", title = "Secret Title";
        put(dir / "saved_data" / "history.txt", address + "\n" + address + "/2\n" + address + "/3\n");
        put(dir / "saved_data" / "history_times.txt", "5\t" + address + "\n");
        put(dir / "saved_data" / "webkit_data" / "cookies.sqlite", std::string(100, 'c'));
        put(dir / "closed_tabs.txt", "T\t" + address + "\t" + title + "\nW\t0\t" + address + "\nnoise\n");
        put(dir / "open-tabs.txt", address + "\npin " + address + "\n");
        put(dir / "open-tab-groups.txt", "PWGROUPS\n");
        put(dir / "running-123.lock", "PWLOCK 1\n");
        put(dir / "sessions" / "Secret Session.session", "PROWSEIR-SESSION 1\n");
        put(dir / "downloads.tsv", "1-1\tcompleted\t0\t5\t" + title + "\t" + address + "\t/x\nshort\n");
        put(dir / "bookmarks.tsv", address + "\t" + title + "\t2026-12-20 10:00\n");
        put(dir / "bookmarks.tsv.damaged", "x");
        put(dir / "bookmark-backups" / "bookmarks-20261224-090000.tsv", address + "\n");
        put(dir / "reading_list.tsv", address + "\t" + title + "\t1\t0\n" + address + "/b\t" + title + "\t2\t1\n");
        put(dir / "reading_words.tsv", address + "\t100\n");
        put(dir / "reading_offline.tsv", address + "\t/x\n");
        put(dir / "reading_offline" / "one.mhtml", "page");
        put(dir / "notes_boards.json", "{}");
        put(dir / "vault.bin", "v");
        put(dir / "passkeys.json", "{}");
        put(dir / "account.ini", "a=1\n");
        put(dir / "config.ini", "a=1\n");
        put(dir / "window-state.ini", "a=1\n");
        put(dir / "engagement.ini", "a=1\n");
        put(dir / "keybinds.ini", "a=1\n");
        put(dir / "site_prefs.ini", "a=1\n");
        put(dir / "site_modes.ini", "a=1\n");
        put(dir / "extensions" / "one.pext", "{}");
        put(dir / "home-background.txt", "data:");
        put(dir / "filters" / "list.json", "[]");
        put(dir / "exports" / "a.ini", std::string(2000, 'a'));
        put(dir / "exports" / "b.txt", std::string(500, 'b'));
        put(dir / "debug-crash.log", std::string(300, 'd'));
        put(dir / "bookmark-icons" / "0123456789abcdef.png", std::string(10, 'i'));
        put(dir / "bookmark-icons" / "fedcba9876543210.png.tmp", std::string(5, 'i'));
        put(dir / "bookmark-icons" / "failed.tsv", "h\t1\n");
        put(dir / "exports" / "inner" / "kept.txt", "k");
        put(dir / "something-else.dat", "zz");

        const sp::Measured m = sp::measure(dir.string());
        CHECK(m.readable && !m.truncated, "b3-06: the folder is read");
        for (const sp::Kind& k : sp::kinds()) CHECK(m.of(k.id).files > 0, std::string("b3-06: files of ") + k.id);
        std::uint64_t bytes = 0, files = 0;
        for (const auto& [id, a] : m.kinds) {
            bytes += a.bytes;
            files += a.files;
            CHECK(!a.unreadable && !a.partial, "b3-06: all readable: " + id);
        }
        CHECK(bytes == m.bytes && files == m.files, "b3-06: the sum is the sum of the kinds");
        CHECK(m.of("history").entries == 3 && m.of("history").files == 2 && m.of("session-data").files == 1, "b3-06: history apart from session data");
        CHECK(m.of("closed-tabs").entries == 2 && m.of("next-tabs").entries == 2 && m.of("next-tabs").files == 3, "b3-06: tab counts");
        CHECK(m.of("sessions").entries == 1 && m.of("downloads").entries == 1 && m.of("bookmarks").entries == 1 && m.of("backups").entries == 1,
              "b3-06: sessions, downloads, bookmarks, backups");
        CHECK(m.of("reading").entries == 2 && m.of("offline").entries == 1 && m.of("extensions").entries == 1, "b3-06: reading list and extensions");
        CHECK(m.of("exports").files == 2 && m.of("exports").bytes == 2500 && m.of("crash-log").bytes == 300 && m.of("icons").files == 2 &&
                  m.of("icons").bytes == 15,
              "b3-06: what is left over");
        CHECK(m.of("other").files == 3, "b3-06: unknown files go to the last group");

        const std::string page = sp::page_html(cfg, m, "");
        CHECK(!has(page, "secret-address") && !has(page, title) && !has(page, "Secret Session") && !has(page, "a.ini"),
              "b3-06: no address, title or file name of the user on the page");
        CHECK(has(row(page, "history"), "<span class=\"muted st-n\">3 pages, ") && has(row(page, "history"), "href=\"perow://history/\">Open history</a>"),
              "b3-06: the history row");
        CHECK(has(row(page, "exports"), "2 files, 2.4 KB") && has(row(page, "exports"), "aria-label=\"Delete exported files\"") &&
                  has(row(page, "exports"), "Delete 2 files?"),
              "b3-06: the exported files row");
        CHECK(has(row(page, "crash-log"), ">300 bytes<") && has(row(page, "crash-log"), "Delete the crash log?"), "b3-06: the crash log row");
        CHECK(has(row(page, "icons"), "2 icons, 15 bytes") && has(row(page, "icons"), "Delete 2 icons?"), "b3-06: the icons row");
        CHECK(!has(row(page, "other"), "<a ") && !has(row(page, "other"), "<button"), "b3-06: no button for everything else");
        CHECK(has(row(page, "next-tabs"), "aria-label=\"Open setting: tabs for the next start\"") &&
                  has(row(page, "closed-tabs"), "aria-label=\"Open list: recently closed tabs\""),
              "b3-06: buttons with a general label get the name");
        CHECK(!has(page, "Nothing stored:"), "b3-06: no empty line when everything has data");
        CHECK(has(page, "data-path=\"") && has(page, "Downloaded files and the cache of this window are not counted."), "b3-06: the head");
        CHECK(has(sp::page_html(cfg, m, dir.parent_path().string()), "<code>~"), "b3-06: the path is shortened");

        size_t posted = 0;
        for (const auto& name : horeyeus::page_messages::posted_by(page)) {
            ++posted;
            CHECK(horeyeus::page_messages::find(name) != nullptr, "b3-06: the page posts only listed names: " + name);
        }
        CHECK(posted == 1, "b3-06: the page posts storage-delete");
    }

    // ---- counting stops ----
    {
        const sp::Measured m = sp::measure(dir.string(), 6);
        CHECK(m.truncated && m.files == 6, "b3-06: counting stops at the limit");
        const std::string page = sp::page_html(cfg, m, "");
        CHECK(has(page, ">More than ") && has(page, "in more than 6 files"), "b3-06: the page says more than");
        CHECK(has(row(page, "sessions"), "Not counted"), "b3-06: a kind that was not reached is not called empty");
    }

    // ---- deleting ----
    {
        CHECK(!sp::delete_kind(dir.string(), "history").known && !sp::delete_kind(dir.string(), "../x").known &&
                  !sp::delete_kind(dir.string(), "").known && sp::delete_kind(dir.string(), "exports/..").message.empty(),
              "b3-06: only the three ids");
        CHECK(there(dir / "saved_data" / "history.txt"), "b3-06: an unknown id deletes nothing");
        const sp::Deleted exports = sp::delete_kind(dir.string(), "exports");
        CHECK(exports.files == 2 && exports.message == "2 exported files deleted (2.4 KB).", "b3-06: exports: " + exports.message);
        CHECK(!there(dir / "exports" / "a.ini") && !there(dir / "exports" / "b.txt") && there(dir / "exports" / "inner" / "kept.txt"),
              "b3-06: only the files directly in exports go");
        CHECK(sp::delete_kind(dir.string(), "exports").message == "There was nothing to delete.", "b3-06: deleting twice is no error");

        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        const auto set = horeyeus::port::apply_setting("storage-delete:crash-log", cfg, keys, rules, dir.string());
        CHECK(set.handled && set.toast == "Crash log deleted (300 bytes)." && !there(dir / "debug-crash.log"), "b3-06: the message: " + set.toast);
        CHECK(sp::delete_kind(dir.string(), "crash-log").message == "There was nothing to delete.", "b3-06: crash log twice");

        const sp::Deleted icons = sp::delete_kind(dir.string(), "icons");
        CHECK(icons.files == 2 && icons.message == "2 website icons deleted (15 bytes).", "b3-06: icons: " + icons.message);
        CHECK(there(dir / "bookmark-icons" / "failed.tsv") && !there(dir / "bookmark-icons" / "0123456789abcdef.png"), "b3-06: only icons go");
        CHECK(sp::delete_kind(dir.string(), "icons").message == "There was nothing to delete.", "b3-06: icons twice");

        put(dir / "exports" / "one.ini", std::string(500, 'x'));
        CHECK(sp::delete_kind(dir.string(), "exports").message == "1 exported file deleted (500 bytes).", "b3-06: one file");
        CHECK(sp::page_html(cfg, sp::measure(dir.string()), "").find("Nothing stored: exported files, crash log, website icons.") != std::string::npos,
              "b3-06: deleted kinds are collected in the empty line");
    }

#if !defined(_WIN32)
    // ---- links out of the folder ----
    {
        const fs::path base = test_tmp_path("b3-06-links");
        const fs::path root = base / "root", outside = base / "outside";
        put(outside / "precious.txt", "keep me");
        put(outside / "0123456789abcdef.png", "keep me too");
        fs::create_directories(root, ec);
        fs::create_directory_symlink(outside, root / "exports", ec);
        fs::create_directory_symlink(outside, root / "bookmark-icons", ec);
        fs::create_directory_symlink(outside, root / "sessions", ec);
        fs::create_symlink(outside / "precious.txt", root / "debug-crash.log", ec);
        const sp::Measured m = sp::measure(root.string());
        CHECK(m.readable && m.files == 0 && m.bytes == 0, "b3-06: links are neither followed nor counted");
        for (const char* id : {"exports", "icons", "crash-log"}) CHECK(sp::delete_kind(root.string(), id).files == 0, std::string("b3-06: nothing through a link: ") + id);
        CHECK(there(outside / "precious.txt") && there(outside / "0123456789abcdef.png"), "b3-06: the files outside stay");

        fs::remove(root / "exports", ec);
        fs::create_directories(root / "exports", ec);
        fs::create_symlink(outside / "precious.txt", root / "exports" / "link.txt", ec);
        put(root / "exports" / "real.txt", "r");
        CHECK(sp::delete_kind(root.string(), "exports").files == 1 && there(outside / "precious.txt"), "b3-06: a link inside exports is not followed");
    }

    // ---- what cannot be read ----
    {
        const fs::path root = test_tmp_path("b3-06-locked");
        put(root / "sessions" / "a.session", "x");
        put(root / "reading_list.tsv", "u\tt\t1\t0\n");
        fs::permissions(root / "sessions", fs::perms::none, fs::perm_options::replace, ec);
        fs::permissions(root / "reading_list.tsv", fs::perms::none, fs::perm_options::replace, ec);
        const bool locked = !std::ifstream(root / "reading_list.tsv");  // not as the administrator, who reads everything
        const sp::Measured m = sp::measure(root.string());
        fs::permissions(root / "sessions", fs::perms::owner_all, fs::perm_options::replace, ec);
        fs::permissions(root / "reading_list.tsv", fs::perms::owner_all, fs::perm_options::replace, ec);
        if (locked) {
            CHECK(m.readable && m.of("sessions").unreadable && m.of("reading").unreadable && m.of("reading").bytes == 0,
                  "b3-06: unreadable counts as 0");
            const std::string page = sp::page_html(cfg, m, "");
            CHECK(has(row(page, "sessions"), "Could not be read") && has(row(page, "reading"), "Could not be read"), "b3-06: the row says so");
        }
    }
#endif

    // ---- ways in ----
    {
#if defined(__linux__)
        CHECK(sp::is_request("perow://storage/") && sp::is_request("perow://storage") && sp::is_request("PEROW://STORAGE/#left-over") &&
                  sp::is_request("perow://storage?x=1") && !sp::is_request("perow://storagex/") && !sp::is_request("https://storage/") &&
                  !sp::is_request(""),
              "b3-06: which address is the page");
        CHECK(has(horeyeus::build_load_error_page_html(cfg, "perow://storage/", "not known"), "<h1>Stored on this computer</h1>"),
              "b3-06: the error builder serves the page");
        CHECK(has(horeyeus::privacy_report_html("{}", &cfg), "href=\"perow://storage/\">Stored on this computer</a>"),
              "b3-06: linked from the privacy report");
        bool listed = false;
        for (const auto& p : horeyeus::internal_pages()) listed = listed || std::string(p.host) == "storage";
        CHECK(listed, "b3-06: listed on the page of all pages");
#else
        CHECK(!sp::is_request("perow://storage/"), "b3-06: the page is Linux only");
#endif
    }
    return 0;
}
