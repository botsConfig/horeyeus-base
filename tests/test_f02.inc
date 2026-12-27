// Tests for keybinds.ini written by several windows.
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().

static int run_f02_tests() {
    namespace kb = horeyeus::keybinds;
    using List = std::vector<std::string>;
    // A fresh folder and two windows that both read it before either of them changes anything.
    int folder = 0;
    auto fresh = [&] { return test_tmp_path("horeyeus_test_f02_" + std::to_string(folder++)).string(); };
    auto window = [](const std::string& dir) { kb::Keymap km; km.load(dir); return km; };
    auto has = [](const kb::Keymap& km, const char* action, const char* combo) {
        const List list = km.combos(action);
        return std::find(list.begin(), list.end(), combo) != list.end();
    };

    // Two windows change different actions: both changes survive, in either save order.
    for (int a_first = 0; a_first < 2; ++a_first) {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(a.add("new_tab", "ctrl+shift+y") && b.add("reload", "ctrl+shift+u"), "f02: both windows add a shortcut");
        kb::Keymap& first = a_first ? a : b;
        kb::Keymap& last = a_first ? b : a;
        CHECK(first.save(dir) && last.save(dir), "f02: both windows save");
        const kb::Keymap disk = window(dir);
        CHECK(has(disk, "new_tab", "ctrl+shift+y") && has(disk, "reload", "ctrl+shift+u"), "f02: both changes are in the file");
        CHECK(has(last, "new_tab", "ctrl+shift+y") && has(last, "reload", "ctrl+shift+u") && last.overrides == disk.overrides,
              "f02: the window that saved last has both");
        CHECK(!std::filesystem::exists(kb::Keymap::path(dir).string() + ".tmp"), "f02: no temp file is left");
#if !defined(_WIN32)
        using std::filesystem::perms;
        CHECK((std::filesystem::status(kb::Keymap::path(dir)).permissions() & perms::all) == (perms::owner_read | perms::owner_write),
              "f02: keybinds.ini is 0600");
#endif
    }

    // A resets one action, B saves something else: it stays reset.
    {
        const std::string dir = fresh();
        kb::Keymap seed = window(dir);
        CHECK(seed.add("new_tab", "ctrl+shift+y") && seed.save(dir), "f02: seed");
        kb::Keymap a = window(dir), b = window(dir);
        a.reset("new_tab");
        CHECK(a.save(dir) && b.add("reload", "ctrl+shift+u") && b.save(dir), "f02: reset, then another window saves");
        const kb::Keymap disk = window(dir);
        CHECK(!disk.overrides.count("new_tab") && !b.overrides.count("new_tab") && has(disk, "reload", "ctrl+shift+u"),
              "f02: a reset action stays reset");
    }

    // An action emptied of all its shortcuts stays empty.
    {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(a.remove("new_tab", "ctrl+t") && a.save(dir) && b.add("reload", "ctrl+shift+u") && b.save(dir), "f02: empty, then save");
        const kb::Keymap disk = window(dir);
        CHECK(disk.combos("new_tab").empty() && b.combos("new_tab").empty(), "f02: an emptied action stays empty");
    }

    // Both give the same new combo to different actions: only the later one has it.
    for (int a_first = 0; a_first < 2; ++a_first) {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(a.add("new_tab", "ctrl+shift+y") && b.add("reload", "ctrl+shift+y"), "f02: the same combo in both windows");
        kb::Keymap& first = a_first ? a : b;
        kb::Keymap& last = a_first ? b : a;
        const char* winner = a_first ? "reload" : "new_tab";
        const char* loser = a_first ? "new_tab" : "reload";
        CHECK(first.save(dir) && last.save(dir), "f02: both save the same combo");
        const kb::Keymap disk = window(dir);
        CHECK(has(disk, winner, "ctrl+shift+y") && !has(disk, loser, "ctrl+shift+y") && disk.action_for("ctrl+shift+y") == winner,
              "f02: only the later action has the combo");
        CHECK(last.overrides == disk.overrides, "f02: the later window agrees with the file");
    }

    // A combo that is another action's default is taken from it even when the file has an entry for that action.
    {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(a.add("focus_url", "ctrl+shift+y") && a.save(dir) && b.add("reload", "ctrl+l") && b.save(dir), "f02: take a default");
        const kb::Keymap disk = window(dir);
        // b changed focus_url too (it lost ctrl+l there), so its list for that action wins.
        CHECK(!has(disk, "focus_url", "ctrl+l") && has(disk, "reload", "ctrl+l") && disk.action_for("ctrl+l") == "reload",
              "f02: a default moves to the later action");
    }

    // reset_all and both presets replace what the other window added.
    for (int how = 0; how < 3; ++how) {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(b.add("reload", "ctrl+shift+u") && b.save(dir), "f02: the other window adds");
        if (how == 0) a.reset_all();
        else CHECK(kb::apply_preset(a, how == 1 ? "default" : "firefox"), "f02: the preset applies");
        const auto expected = a.overrides;
        CHECK(a.save(dir), "f02: replace and save");
        const kb::Keymap disk = window(dir);
        CHECK(disk.overrides == expected && a.overrides == expected && !has(disk, "reload", "ctrl+shift+u"),
              "f02: reset and presets replace the other window's changes");
        // Only that one save replaces; the next one merges again.
        kb::Keymap c = window(dir);
        CHECK(c.add("reload", "ctrl+shift+u") && c.save(dir) && a.save(dir) && has(window(dir), "reload", "ctrl+shift+u"),
              "f02: merging again after a replace");
    }

    // A second save without changes keeps the other window's later change.
    {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(a.add("new_tab", "ctrl+shift+y") && a.save(dir) && b.add("new_tab", "ctrl+shift+u") && b.save(dir), "f02: a then b");
        CHECK(a.save(dir), "f02: a saves again");
        CHECK(has(window(dir), "new_tab", "ctrl+shift+u") && has(a, "new_tab", "ctrl+shift+u"), "f02: the later change is kept");
    }

    // Missing file: nothing to merge, this window's overrides are written.
    {
        const std::string dir = fresh();
        kb::Keymap a = window(dir);
        CHECK(a.overrides.empty() && a.add("new_tab", "ctrl+shift+y") && a.save(dir), "f02: first save without a file");
        std::filesystem::remove(kb::Keymap::path(dir));
        CHECK(a.save(dir) && has(window(dir), "new_tab", "ctrl+shift+y"), "f02: a deleted file is written again");
    }

#if !defined(_WIN32)
    // A failed write reports it and leaves the window as it was.
    {
        const std::string dir = fresh();
        kb::Keymap a = window(dir), b = window(dir);
        CHECK(b.add("reload", "ctrl+shift+u") && b.save(dir), "f02: seed for the failed write");
        std::filesystem::create_directories(kb::Keymap::path(dir).string() + ".tmp/x");  // the temp file cannot be made
        CHECK(a.add("new_tab", "ctrl+shift+y"), "f02: change before the failed write");
        const auto before = a.overrides;
        CHECK(!a.save(dir) && a.overrides == before, "f02: a failed save returns false and changes nothing");
        std::filesystem::remove_all(kb::Keymap::path(dir).string() + ".tmp");
        CHECK(a.save(dir) && has(a, "new_tab", "ctrl+shift+y") && has(a, "reload", "ctrl+shift+u"), "f02: the next save merges");
    }
#endif
    return 0;
}
