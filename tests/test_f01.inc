// Tests for config.ini written by several windows.
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path().

static std::string f01_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

static int run_f01_tests() {
    using horeyeus::UserConfig;
    const fs::path dir = test_tmp_path("f01-config");
    fs::create_directories(dir);
    const std::string ini = (dir / "config.ini").string();
    const auto has_line = [&ini](const std::string& line) { return ("\n" + f01_text(ini)).find("\n" + line + "\n") != std::string::npos; };
    const auto read = [&ini] {
        UserConfig c;
        c.load(ini);
        return c;
    };
    // a file with the defaults and two windows that have read it
    const auto start = [&ini](UserConfig& a, UserConfig& b) {
        std::error_code ec;
        fs::remove(ini, ec);
        UserConfig{}.save(ini);
        a = UserConfig{};
        b = UserConfig{};
        a.load(ini);
        b.load(ini);
    };
    UserConfig a, b;

    // ---- one key each ----
    for (const bool a_first : {true, false}) {
        start(a, b);
        a.allow_popups = false;
        b.default_zoom = 1.5;
        (a_first ? a : b).save(ini);
        (a_first ? b : a).save(ini);
        CHECK(!read().allow_popups && read().default_zoom == 1.5, "f01: two windows, one setting each, both are there");
    }
    start(a, b);
    a.allow_popups = false;
    a.save(ini);
    b.default_zoom = 1.25;
    b.save(ini);
    b.save(ini);
    CHECK(!read().allow_popups && read().default_zoom == 1.25, "f01: a second save of the other window still keeps it");
    CHECK(b.allow_popups, "f01: saving does not change the live settings");
    b.default_zoom = 1.0;
    b.save(ini);
    CHECK(read().default_zoom == 1.0, "f01: a change back is a change too");

    // ---- a switch turned off stays off ----
    start(a, b);
    a.web_suggestions_enabled = false;
    a.confirm_close_tabs = false;
    a.save(ini);
    b.show_tips = false;
    b.save(ini);
    CHECK(has_line("web_suggestions_enabled=0") && has_line("confirm_close_tabs=0") && has_line("show_tips=0"),
          "f01: a switch turned off in one window is not turned on by another");

    // ---- lines that are only there sometimes: custom theme, the reskin vote ----
    start(a, b);
    CHECK(a.import_shared_theme("PTHEME1:Mine|101010|202020|303030|404040|F0F0F0|A0A0A0|505050|606060|FFFFFF|000000|80FF80|8080FF|FF8080|0"),
          "f01: theme code accepted");
    a.beta.voted = "classic";
    a.save(ini);
    b.default_zoom = 1.5;
    b.save(ini);
    UserConfig seen = read();
    CHECK(seen.has_custom_theme && seen.custom_theme_label == "Mine" && seen.theme == horeyeus::ThemeMode::CustomShared,
          "f01: a custom theme set in one window survives the other");
    CHECK(seen.beta.voted == "classic" && seen.default_zoom == 1.5, "f01: and so does a line the other window never had");
    UserConfig c = read();
    a.has_custom_theme = false;
    a.theme = horeyeus::ThemeMode::DarkObsidian;
    a.beta.voted.clear();
    a.save(ini);
    c.default_zoom = 1.25;
    c.save(ini);
    CHECK(f01_text(ini).find("custom_theme_code=") == std::string::npos && f01_text(ini).find("beta_voted=") == std::string::npos &&
          !read().has_custom_theme, "f01: removed in one window stays removed");

    // ---- reset to defaults ----
    start(a, b);
    a.home_pins = "https://one.example/\tOne";
    a.history_keep = "30";
    a.autofill_profile = "{\"name\":\"A\"}";
    a.save(ini);
    a.load(ini);
    b = read();
    b.home_pins += "\nhttps://two.example/\tTwo";
    b.allow_popups = false;
    b.default_zoom = 1.5;
    b.hidden_top_sites = "ads.example";
    b.save(ini);
    a.reset_to_defaults();
    a.save(ini);
    seen = read();
    CHECK(seen.allow_popups && seen.default_zoom == 1.0 && seen.hidden_top_sites.empty(), "f01: a reset writes the defaults");
    CHECK(seen.home_pins == "https://one.example/\tOne\nhttps://two.example/\tTwo", "f01: and keeps the pins, the other window's too");
    CHECK(seen.history_keep == "30" && seen.autofill_profile == "{\"name\":\"A\"}", "f01: and the history choice and the address");

    // ---- an import is a choice made here ----
    start(a, b);
    b.default_zoom = 1.5;
    b.allow_popups = false;
    b.save(ini);
    a.import_config_text("default_zoom=1\n");
    a.save(ini);
    CHECK(read().default_zoom == 1.0 && !read().allow_popups, "f01: import wins for its keys only");

    // ---- lists both windows changed ----
    start(a, b);
    a.home_pins = "https://p.example/\tP";
    a.hidden_top_sites = "old.example";
    a.cookie_keep_sites = "old.example";
    a.save(ini);
    a = read();
    b = read();
    a.home_pins += "\nhttps://a.example/\tA";
    a.hide_top_site("a.example");
    a.cookie_keep_sites = "old.example,a.example";
    a.save(ini);
    b.home_pins += "\nhttps://b.example/\tB";
    b.hide_top_site("b.example");
    b.cookie_keep_sites = "old.example,b.example";
    b.save(ini);
    CHECK(read().home_pins == "https://p.example/\tP\nhttps://a.example/\tA\nhttps://b.example/\tB", "f01: pins added in both windows");
    CHECK(read().hidden_top_sites == "old.example\na.example\nb.example", "f01: removed tiles added in both windows");
    CHECK(read().cookie_keep_sites == "old.example,a.example,b.example", "f01: cookie sites added in both windows");
    a = read();
    a.home_pins = "https://a.example/\tA\nhttps://b.example/\tB";
    a.unhide_top_site("old.example");
    a.cookie_keep_sites = "a.example,b.example";
    a.save(ini);
    b.home_pins += "\nhttps://c.example/\tC";
    b.hide_top_site("c.example");
    b.cookie_keep_sites += ",c.example";
    b.save(ini);
    CHECK(read().home_pins == "https://a.example/\tA\nhttps://b.example/\tB\nhttps://c.example/\tC", "f01: a removed pin stays removed");
    CHECK(read().hidden_top_sites == "a.example\nb.example\nc.example", "f01: a restored tile stays restored");
    CHECK(read().cookie_keep_sites == "a.example,b.example,c.example", "f01: a removed cookie site stays removed");

    // ---- bookmarks bar: the ports change only the boolean ----
    start(a, b);
    a.bookmarks_bar_enabled = true;
    a.save(ini);
    CHECK(has_line("bookmarks_bar_enabled=1") && has_line("bookmarks_bar_mode=always"), "f01: the boolean alone turns the bar on");
    b.default_zoom = 1.5;
    b.save(ini);
    CHECK(read().bookmarks_bar_enabled && read().bookmarks_bar_mode == "always", "f01: and the other window keeps it on");
    a.bookmarks_bar_enabled = false;
    a.save(ini);
    CHECK(has_line("bookmarks_bar_enabled=0") && has_line("bookmarks_bar_mode=never"), "f01: the boolean alone turns it off");
    start(a, b);
    a.set_bookmarks_bar_mode("new_tab_only");
    a.save(ini);
    b.save(ini);
    CHECK(read().bookmarks_bar_mode == "new_tab_only" && !read().bookmarks_bar_enabled, "f01: a mode chosen elsewhere stays");

    // ---- the file appears after this window started ----
    std::error_code ec;
    fs::remove(ini, ec);
    a = UserConfig{};
    a.load(ini);
    b = UserConfig{};
    b.load(ini);
    b.allow_popups = false;
    b.save(ini);
    a.default_zoom = 1.5;
    a.save(ini);
    CHECK(!read().allow_popups && read().default_zoom == 1.5, "f01: a new profile does not undo another window's choice");

    // ---- chosen() and adopt() ----
    start(a, b);
    b.allow_popups = false;
    b.history_keep = "30";
    b.save(ini);
    CHECK(a.synced_history_keep() == "session" && UserConfig{}.synced_history_keep() == "session", "f01: the last known history choice");
    a.chosen("allow_popups");
    a.chosen("history_keep");
    CHECK(a.synced_history_keep().empty(), "f01: a chosen key has no last value");
    a.save(ini);
    CHECK(read().allow_popups && read().history_keep == "session", "f01: chosen() writes a value that looks unchanged");
    start(a, b);
    a.remember_downloads = true;  // taken over from the file, not chosen here
    a.adopt("remember_downloads");
    a.save(ini);
    CHECK(!read().remember_downloads, "f01: an adopted value is not written over the file");

    // ---- a folder that is away is not a changed setting ----
    const fs::path downloads = dir / "downloads";
    fs::create_directories(downloads);
    start(a, b);
    a.download_dir = UserConfig::path_to_utf8(downloads);
    a.save(ini);
    b = read();
    fs::remove_all(downloads, ec);
    b.default_zoom = 1.5;
    b.save(ini);
    CHECK(has_line("download_dir=" + UserConfig::path_to_utf8(downloads)), "f01: the download folder stays in the file");

    // ---- an empty file is not "all defaults" ----
    start(a, b);
    a.allow_popups = false;
    a.save(ini);
    { std::ofstream empty(ini, std::ios::trunc); }
    a.save(ini);
    CHECK(!read().allow_popups && has_line("theme=" + a.theme_name()), "f01: then everything comes from memory");

    // ---- the file itself ----
    CHECK(a.export_config_text().substr(a.export_config_text().find('\n') + 1) == f01_text(ini), "f01: save writes the exported lines");
#if !defined(_WIN32)
    struct stat sb{};
    CHECK(::stat(ini.c_str(), &sb) == 0 && (sb.st_mode & 0777) == 0600, "f01: only the user can read config.ini");
#endif
    CHECK(!fs::exists(ini + ".tmp"), "f01: no temp file is left behind");

    fs::remove_all(dir, ec);
    return 0;
}
