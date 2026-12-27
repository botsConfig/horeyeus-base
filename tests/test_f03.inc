// Tests for site_prefs.ini and site_modes.ini written by several windows.
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().

static std::string f03_read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static int run_f03_tests() {
    using horeyeus::Perm;
    using horeyeus::SitePrefs;
    std::error_code ec;

    const fs::path root = test_tmp_path("f03-site-settings");
    fs::remove_all(root, ec);
    const fs::path file = root / "new" / "site_prefs.ini";
    const std::string h = "x.example";

    // Two windows on one (not yet existing) file.
    {
        SitePrefs a, b;
        CHECK(!a.load_file(file) && !b.load_file(file), "F-03: a missing file does not load");
        a.set_permission(h, "camera", Perm::Block);
        b.set_zoom(h, 1.5);
        CHECK(a.save_file(file) && b.save_file(file), "F-03: the first save creates the folder and the file");
        SitePrefs c;
        CHECK(c.load_file(file) && c.permission(h, "camera") == Perm::Block && c.zoom(h) == 1.5,
              "F-03: a block from one window and a zoom from another are both kept");
        CHECK(b.permission(h, "camera") == Perm::Block && b == c, "F-03: saving also takes over the other window's block");
        a.save_file(file);
        CHECK(a.zoom(h) == 1.5 && f03_read(file) == c.serialize(), "F-03: an unchanged window writes nothing back over");
    }
    fs::remove(file, ec);
    {
        SitePrefs a, b;
        a.set_permission(h, "camera", Perm::Block);
        b.set_zoom(h, 1.5);
        b.save_file(file);
        a.save_file(file);
        CHECK(a.zoom(h) == 1.5 && a.permission(h, "camera") == Perm::Block, "F-03: the other order keeps both too");
        b.set_zoom("other.example", 2.0);
        b.save_file(file);
        SitePrefs c;
        c.load_file(file);
        CHECK(c.permission(h, "camera") == Perm::Block && b.permission(h, "camera") == Perm::Block &&
                  c.zoom("other.example") == 2.0,
              "F-03: a save about another host keeps the block, and the saving window answers Block");
    }

    // A permission changed on both sides.
    for (const bool block_first : {true, false}) {
        fs::remove(file, ec);
        SitePrefs a, b;
        a.set_permission(h, "camera", block_first ? Perm::Block : Perm::Allow);
        b.set_permission(h, "camera", block_first ? Perm::Allow : Perm::Block);
        a.save_file(file);
        b.save_file(file);
        SitePrefs c;
        c.load_file(file);
        CHECK(c.permission(h, "camera") == Perm::Block && b.permission(h, "camera") == Perm::Block,
              "F-03: Block against Allow from two windows gives Block");
    }
    {
        SitePrefs a;
        a.load_file(file);
        a.set_permission(h, "camera", Perm::Ask);
        CHECK(a.save_file(file) && a.permission(h, "camera") == Perm::Ask && f03_read(file).empty(),
              "F-03: Block changed to Ask in one window stays Ask and leaves no empty entry");
    }

    // Forget this site.
    {
        fs::remove(file, ec);
        SitePrefs a, b;
        a.set_zoom(h, 1.25);
        a.set_zoom("keep.example", 1.1);
        a.save_file(file);
        b.load_file(file);
        b.set_permission(h, "microphone", Perm::Block);
        b.save_file(file);
        a.clear(h);
        a.save_file(file);
        b.set_zoom("keep.example", 1.3);
        b.save_file(file);
        SitePrefs c;
        c.load_file(file);
        CHECK(c.hosts() == std::vector<std::string>{"keep.example"} && b == c && c.zoom("keep.example") == 1.3,
              "F-03: a cleared host stays gone, including what another window had added to it");

        a.load_file(file);
        a.clear("late.example");
        b.set_zoom("late.example", 2.0);
        b.save_file(file);
        a.save_file(file);
        c.load_file(file);
        CHECK(!c.zoom("late.example"), "F-03: clearing a host this window never saw removes it from the file");
    }

    // Hidden elements.
    {
        fs::remove(file, ec);
        SitePrefs a, b;
        a.add_hidden_selector(h, "#old");
        a.add_hidden_selector(h, "#stay");
        a.save_file(file);
        b.load_file(file);
        a.add_hidden_selector(h, ".from-a");
        a.add_hidden_selector(h, ".both");
        b.add_hidden_selector(h, ".from-b");
        b.add_hidden_selector(h, ".both");
        a.save_file(file);
        b.save_file(file);
        const std::vector<std::string> want = {"#old", "#stay", ".from-a", ".both", ".from-b"};
        CHECK(b.hidden_selectors(h) == want, "F-03: hidden selectors added in two windows are all kept, once each");
        a.load_file(file);
        a.clear_hidden_selectors(h);
        a.add_hidden_selector(h, "#stay");
        a.save_file(file);
        b.add_hidden_selector(h, ".later");
        b.save_file(file);
        CHECK(b.hidden_selectors(h) == (std::vector<std::string>{"#stay", ".later"}),
              "F-03: selectors removed in one window stay removed");

        fs::remove(file, ec);
        SitePrefs full, more;
        for (size_t i = 0; i < horeyeus::site_prefs_detail::kMaxHiddenPerHost; ++i) {
            full.add_hidden_selector(h, "#a" + std::to_string(i));
            more.add_hidden_selector(h, "#b" + std::to_string(i));
        }
        full.save_file(file);
        more.save_file(file);
        CHECK(more.hidden_selectors(h).size() == horeyeus::site_prefs_detail::kMaxHiddenPerHost,
              "F-03: the combined selector list stays within its limit");
    }

    // User agent and reader view.
    {
        fs::remove(file, ec);
        SitePrefs a, b;
        a.set_user_agent(h, "Agent/1");
        a.save_file(file);
        b.set_reader_default(h, true);
        b.save_file(file);
        CHECK(b.user_agent(h) == "Agent/1" && b.reader_default(h), "F-03: user agent and reader view combine");
    }

    // refresh
    {
        fs::remove(file, ec);
        SitePrefs a, b;
        a.set_zoom("a.example", 1.5);
        a.save_file(file);
        b.set_permission("b.example", "popups", Perm::Block);
        const std::string before = f03_read(file);
        b.refresh(file);
        CHECK(b.hosts() == (std::vector<std::string>{"a.example", "b.example"}) && f03_read(file) == before,
              "F-03: refresh shows another window's host and writes nothing");
        b.refresh(file);
        b.save_file(file);
        SitePrefs c;
        c.load_file(file);
        CHECK(c.permission("b.example", "popups") == Perm::Block && c.zoom("a.example") == 1.5,
              "F-03: a change made before refresh still goes out");
    }

    // Missing and unreadable files.
    {
        const fs::path dir_as_file = root / "unreadable" / "site_prefs.ini";
        fs::create_directories(dir_as_file, ec);
        SitePrefs a;
        a.set_zoom(h, 1.5);
        const SitePrefs before = a;
        CHECK(!a.load_file(dir_as_file) && a == before, "F-03: an unreadable file does not load");
        CHECK(!a.save_file(dir_as_file) && fs::is_directory(dir_as_file) && a == before,
              "F-03: an unreadable file is not written over");
        a.refresh(dir_as_file);
        CHECK(a == before, "F-03: refresh of an unreadable file changes nothing");
        CHECK(!a.load_file(root / "nothing.ini") && a == before, "F-03: a missing file changes nothing on load");
        a.refresh(root / "nothing.ini");
        CHECK(a == before && !fs::exists(root / "nothing.ini"), "F-03: nor on refresh");

        const fs::path blocker = root / "blocker";
        std::ofstream(blocker) << "x";
        CHECK(!a.save_file(blocker / "site_prefs.ini") && a == before, "F-03: a failed write leaves memory as it was");
    }

#if !defined(_WIN32)
    CHECK((fs::status(file).permissions() & fs::perms::all) == (fs::perms::owner_read | fs::perms::owner_write),
          "F-03: site_prefs.ini is owner-only");
#endif
    CHECK(!fs::exists(file.string() + ".tmp"), "F-03: no temp file is left");

    // Site modes.
    {
        namespace sm = horeyeus::site_modes;
        const fs::path dir = root / "modes";
        const std::string where = dir.string();
        sm::Rules a, b;
        a.load(where);
        b.load(where);
        a.set("a.example", "tor");
        b.set("b.example", "iso");
        CHECK(a.save(where) && b.save(where), "F-03: site modes save");
        sm::Rules c;
        c.load(where);
        CHECK(c.mode_for("a.example") == "tor" && c.mode_for("b.example") == "iso" && b.mode_for("a.example") == "tor",
              "F-03: site rules set in two windows are both kept");

        a.load(where);
        a.remove("a.example");
        a.ask = false;
        a.save(where);
        b.set("c.example", "std");
        b.save(where);
        c.load(where);
        CHECK(c.mode_for("a.example").empty() && b.mode_for("a.example").empty() && c.mode_for("c.example") == "std",
              "F-03: a removed rule stays removed");
        CHECK(!c.ask && !b.ask, "F-03: asking turned off in one window stays off");

        a.load(where);
        a.set("b.example", "tor");
        a.save(where);
        b.set("b.example", "std");
        b.save(where);
        c.load(where);
        CHECK(c.mode_for("b.example") == "std", "F-03: a rule changed in two windows takes the last saver's");

        const fs::path bad = root / "modes-unreadable";
        fs::create_directories(bad / "site_modes.ini", ec);
        sm::Rules d;
        d.set("d.example", "tor");
        d.load(bad.string());
        CHECK(!d.save(bad.string()) && d.mode_for("d.example") == "tor" && fs::is_directory(bad / "site_modes.ini"),
              "F-03: an unreadable site_modes.ini is left alone");
#if !defined(_WIN32)
        CHECK((fs::status(sm::Rules::path(where)).permissions() & fs::perms::all) ==
                  (fs::perms::owner_read | fs::perms::owner_write),
              "F-03: site_modes.ini is owner-only");
#endif
        CHECK(!fs::exists(sm::Rules::path(where).string() + ".tmp"), "F-03: no site modes temp file is left");
    }

    fs::remove_all(root, ec);
    return 0;
}
