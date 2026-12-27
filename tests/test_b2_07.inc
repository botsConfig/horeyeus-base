// Tests for item 07, Keep my history for as long as I say (history_keep.hpp, privacy_manager.cpp and the three pages).
// Included by tests/test_suite.cpp after the CHECK macro. Two PrivacyManager objects on one folder stand for two windows.
#include "../src/history_keep.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"

static std::string b2_07_text(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

static void b2_07_write(const std::filesystem::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

static bool b2_07_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static int b2_07_test_rules() {
    namespace hk = horeyeus::history_keep;
    for (const char* v : {"session", "7", "30", "90", "365", "max"}) CHECK(hk::valid(v), std::string("b2-07: valid ") + v);
    for (const char* v : {"", "0", "8", "Session", "90 ", "forever"}) CHECK(!hk::valid(v) && !hk::keeps(v), std::string("b2-07: not valid ") + v);
    CHECK(hk::days("7") == 7 && hk::days("30") == 30 && hk::days("90") == 90 && hk::days("365") == 365, "b2-07: days");
    CHECK(hk::days("session") == 0 && hk::days("max") == 0 && hk::days("junk") == 0, "b2-07: no age limit");

    const auto says = [](const char* v, const char* row, const char* header) {
        return hk::keep_text(v).row == row && hk::keep_text(v).header == header;
    };
    CHECK(says("session", "Pages you visit are forgotten when you close PEROW.", "Forgotten when you close PEROW."), "b2-07: text session");
    CHECK(says("junk", "Pages you visit are forgotten when you close PEROW.", "Forgotten when you close PEROW."), "b2-07: text unknown");
    CHECK(says("7", "Pages you visit are saved on this computer for 7 days.", "Kept for 7 days."), "b2-07: text 7");
    CHECK(says("30", "Pages you visit are saved on this computer for 30 days.", "Kept for 30 days."), "b2-07: text 30");
    CHECK(says("90", "Pages you visit are saved on this computer for 90 days.", "Kept for 90 days."), "b2-07: text 90");
    CHECK(says("365", "Pages you visit are saved on this computer for 1 year.", "Kept for 1 year."), "b2-07: text 365");
    CHECK(says("max", "Pages you visit are saved on this computer, up to 5000 pages.", "Kept as long as there is room (5000 pages)."),
          "b2-07: text max");

    const int64_t now = 2000000000, limit = now - 7 * 86400;
    const std::vector<hk::Entry> in = {{"https://unknown/", 0}, {"https://old/", limit - 1}, {"https://edge/", limit}, {"https://later/", now + 500}};
    const auto out = hk::prune(in, now, "7");
    CHECK(out.size() == 3 && out[0].url == "https://unknown/" && out[1].url == "https://edge/" && out[2].url == "https://later/",
          "b2-07: exactly at the limit, unknown and future times stay");
    CHECK(hk::prune(in, now, "session").size() == 4 && hk::prune(in, now, "max").size() == 4, "b2-07: no age limit keeps all");
    std::vector<hk::Entry> many;
    for (int i = 0; i < 5001; ++i) many.push_back({"https://p/" + std::to_string(i), 0});
    const auto capped = hk::prune(many, now, "max");
    CHECK(capped.size() == 5000 && capped.front().url == "https://p/1" && capped.back().url == "https://p/5000", "b2-07: the oldest goes at 5001");
    CHECK(hk::without(in, [](const hk::Entry& e) { return e.url == "https://old/"; }).size() == 3, "b2-07: without");
    CHECK(!hk::writable("") && !hk::writable("https://a/\tb") && !hk::writable("https://a/\nb") && !hk::writable("https://a/\rb") &&
              hk::writable("https://a/ \xc3\xa9"),
          "b2-07: one address per line");
    return 0;
}

static int b2_07_test_files() {
    namespace fs = std::filesystem;
    namespace hk = horeyeus::history_keep;
    std::error_code ec;
    const fs::path root = test_tmp_path("horeyeus_test_b2_07_files");
    const fs::path dir = root / "saved_data";
    fs::create_directories(root, ec);
    CHECK(hk::stored_setting(root / "config.ini") == "session", "b2-07: no config.ini is session");
    b2_07_write(root / "config.ini", "theme=dark\r\nhistory_keep=90\r\n");
    CHECK(hk::stored_setting(root / "config.ini") == "90", "b2-07: the stored value");
    b2_07_write(root / "config.ini", "history_keep=12\n");
    CHECK(hk::stored_setting(root / "config.ini") == "session", "b2-07: an unknown value is session");
    CHECK(hk::shown("30", "session", root / "config.ini") == "30", "b2-07: a choice made here is shown");

    CHECK(hk::rewrite(dir, [](std::vector<hk::Entry> e) { return e; }) && !fs::exists(dir, ec), "b2-07: nothing to change writes nothing");
    fs::create_directories(dir, ec);
    // Damaged lines, a line cut off by a crash, and the same address with and without a time.
    b2_07_write(dir / "history.txt", "https://a/\n\nbad\tline\nhttps://b/\nhttps://a/\n");
    b2_07_write(dir / "history_times.txt", "nonsense\nx\thttps://b/\n200\thttps://b/\n300\thttps://a/\n99");
    auto got = hk::read(dir);
    CHECK(got.size() == 3 && got[0].url == "https://a/" && got[1].url == "https://b/" && got[2].url == "https://a/",
          "b2-07: a damaged line loses only itself");
    CHECK(got[0].time == 0 && got[1].time == 200 && got[2].time == 300, "b2-07: times go to the newest entries");
    b2_07_write(dir / "history.txt", "https://a/\nhttps://cut");
    CHECK(hk::append(dir, {{"https://new/", 400}, {"https://no\nway/", 401}}), "b2-07: append");
    got = hk::read(dir);
    CHECK(got.size() == 3 && got[1].url == "https://cut" && got[2].url == "https://new/" && got[2].time == 400,
          "b2-07: a cut line does not take the new one with it");
    CHECK(!b2_07_has(b2_07_text(dir / "history.txt"), "way") && !b2_07_has(b2_07_text(dir / "history_times.txt"), "way"),
          "b2-07: an address with a line break is not written");
    CHECK(!hk::append(dir, {{"https://refused/", 1}}, [] { return false; }) && !b2_07_has(b2_07_text(dir / "history.txt"), "refused"),
          "b2-07: refused under the lock");
#if !defined(_WIN32)
    const auto owner_only = [](const fs::path& f) {
        return (fs::status(f).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none;
    };
    CHECK(owner_only(dir / "history.txt") && owner_only(dir / "history_times.txt"), "b2-07: appended files are private");
#endif
    CHECK(hk::rewrite(dir, [](std::vector<hk::Entry> e) { e.pop_back(); return e; }) && hk::read(dir).size() == 2, "b2-07: rewrite");
#if !defined(_WIN32)
    CHECK(owner_only(dir / "history.txt") && owner_only(dir / "history_times.txt"), "b2-07: rewritten files are private");
#endif
    CHECK(hk::rewrite(dir, [](std::vector<hk::Entry>) { return std::vector<hk::Entry>(); }) && !hk::saved(dir),
          "b2-07: an empty history has no files");
    fs::remove_all(root, ec);
    return 0;
}

static int b2_07_test_windows() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = test_tmp_path("horeyeus_test_b2_07_windows");
    const fs::path dir = root / "saved_data";
    const fs::path config = root / "config.ini";
    const fs::path file = dir / "history.txt";
    fs::create_directories(root, ec);
    const int64_t now = static_cast<int64_t>(std::time(nullptr));

    {
        horeyeus::PrivacyManager a;
        a.init_directories(dir.string());
        a.record_history_at("https://first/", now);
        CHECK(!fs::exists(file, ec) && !fs::exists(dir / "history_times.txt", ec), "b2-07: by default a visit writes nothing");

        b2_07_write(config, "history_keep=90\n");
        a.record_history_at("https://second/", now);
        CHECK(b2_07_text(file) == "https://first/\nhttps://second/\n", "b2-07: the pages from before the choice are saved too");
        CHECK(b2_07_has(b2_07_text(dir / "history_times.txt"), std::to_string(now) + "\thttps://second/\n"), "b2-07: with their times");

        horeyeus::PrivacyManager b;
        b.init_directories(dir.string());
        CHECK(b.history().size() == 2 && b.history_time(1) == now, "b2-07: known again after a start");
        b.record_history_at("https://from-b/", now);
        a.record_history_at("https://from-a/", now);
        CHECK(b2_07_text(file) == "https://first/\nhttps://second/\nhttps://from-b/\nhttps://from-a/\n", "b2-07: both windows add");

        CHECK(b.remove_history_entry("https://second/"), "b2-07: removed in one window");
        a.record_history_at("https://after/", now);
        CHECK(!b2_07_has(b2_07_text(file), "second") && b2_07_has(b2_07_text(file), "https://after/"),
              "b2-07: a visit in the other window does not write it back");
        CHECK(b.remove_history_entry("https://from-a/") && !b2_07_has(b2_07_text(file), "from-a"),
              "b2-07: a page only the other window has leaves the file too");
        CHECK(b.remove_history_for_host("from-b") == 1 && !b2_07_has(b2_07_text(file), "from-b"), "b2-07: forget a site");

        b2_07_write(config, "history_keep=session\n");
        const std::string frozen = b2_07_text(file);
        a.record_history_at("https://off/", now);
        b.record_history_at("https://off-b/", now);
        CHECK(b2_07_text(file) == frozen, "b2-07: switched off holds in every window");
        CHECK(a.remove_history_entry("https://first/"), "b2-07: removal while off");
        CHECK(b2_07_text(file) == "https://after/\n", "b2-07: only the file changes, the session is not written");
        CHECK(a.clear_history_since(now - 10) > 0 && !fs::exists(file, ec) && !fs::exists(dir / "history_times.txt", ec),
              "b2-07: clearing removes the saved files");
    }

    // Old pages go at the start; pages without a time stay. Session loads the file as it is.
    const std::string old_time = std::to_string(now - 200 * 86400), recent = std::to_string(now - 3 * 86400);
    const auto seed = [&] {
        b2_07_write(file, "https://old/\nhttps://recent/\nhttps://undated/\n");
        b2_07_write(dir / "history_times.txt", old_time + "\thttps://old/\n" + recent + "\thttps://recent/\n");
    };
    seed();
    {
        fs::remove(config, ec);
        const std::string before = b2_07_text(file);
        horeyeus::PrivacyManager pm;
        pm.init_directories(dir.string());
        CHECK(pm.history().size() == 3 && b2_07_text(file) == before, "b2-07: session loads all and writes nothing");
    }
    {
        b2_07_write(config, "history_keep=90\n");
        horeyeus::PrivacyManager pm;
        pm.init_directories(dir.string());
        CHECK(pm.history().size() == 2 && pm.history()[0] == "https://recent/", "b2-07: old pages are gone after a start");
        CHECK(b2_07_text(file) == "https://recent/\nhttps://undated/\n", "b2-07: and from the file");

        b2_07_write(config, "history_keep=7\n");
        b2_07_write(file, "https://recent/\nhttps://undated/\nhttps://week-old/\n");
        b2_07_write(dir / "history_times.txt", std::to_string(now - 8 * 86400) + "\thttps://week-old/\n");
        pm.record_history_at("https://today/", now);
        CHECK(b2_07_text(file) == "https://recent/\nhttps://undated/\nhttps://today/\n", "b2-07: a shorter time prunes at the next page");

        // "Save all session data": file and window together, once each.
        b2_07_write(config, "history_keep=session\n");
        b2_07_write(file, "https://today/\nhttps://elsewhere/\n");
        b2_07_write(dir / "history_times.txt", std::to_string(now) + "\thttps://today/\n");
        pm.persist_history();
        const std::string all = b2_07_text(file);
        CHECK(b2_07_has(all, "https://recent/\n") && b2_07_has(all, "https://elsewhere/\n") && b2_07_has(all, "https://undated/\n"),
              "b2-07: save all keeps both");
        CHECK(all.find("https://today/") == all.rfind("https://today/"), "b2-07: without repeats");
    }
    for (const char* value : {"session", "30"}) {
        b2_07_write(config, std::string("history_keep=") + value + "\n");
        b2_07_write(file, "https://kept/\n");
        fs::remove(dir / "history_times.txt", ec);
        horeyeus::PrivacyManager pm;
        pm.init_directories(dir.string());
        b2_07_write(config, "history_keep=session\n");
        pm.record_history_at("https://visited/", now);
        b2_07_write(config, std::string("history_keep=") + value + "\n");
        CHECK(pm.import_history({"https://imported/", "https://visited/", "https://kept/"}) == 1, std::string("b2-07: import count ") + value);
        CHECK(b2_07_text(file) == "https://imported/\nhttps://visited/\nhttps://kept/\n",
              std::string("b2-07: only the imported pages are added ") + value);
    }
    fs::remove_all(root, ec);
    return 0;
}

static int b2_07_test_settings() {
    namespace fs = std::filesystem;
    namespace pmsg = horeyeus::page_messages;
    std::error_code ec;
    const fs::path root = test_tmp_path("horeyeus_test_b2_07_settings");
    const fs::path dir = root / "saved_data";
    fs::create_directories(dir, ec);
    const fs::path config = root / "own.ini";

    {
        horeyeus::UserConfig cfg;
        CHECK(cfg.history_keep == "session", "b2-07: the default");
        cfg.save(config.string());
        horeyeus::UserConfig stale;
        stale.load(config.string());
        horeyeus::UserConfig other;
        other.load(config.string());
        other.history_keep = "30";
        other.save(config.string());
        stale.save(config.string());
        CHECK(horeyeus::history_keep::stored_setting(config) == "30", "b2-07: an old value in memory keeps the one on disk");
        stale.save(config.string());
        CHECK(horeyeus::history_keep::stored_setting(config) == "30", "b2-07: and keeps it on the next save");
        stale.reset_to_defaults();
        stale.save(config.string());
        CHECK(horeyeus::history_keep::stored_setting(config) == "30", "b2-07: a reset keeps it");
        horeyeus::UserConfig again;
        again.load(config.string());
        CHECK(again.history_keep == "30", "b2-07: loaded again");
        again.reset_to_defaults();
        CHECK(again.history_keep == "30", "b2-07: reset keeps the value");
        CHECK(b2_07_has(again.export_config_text(), "history_keep=30\n"), "b2-07: in the exported text");
        again.import_config_text("history_keep=nonsense\n");
        CHECK(again.history_keep == "session", "b2-07: a bad value is session");
    }

    horeyeus::UserConfig cfg;
    const std::string profile_config = cfg.config_path();
    const bool had_config = fs::exists(profile_config, ec);
    const std::string kept_config = b2_07_text(profile_config);
    const std::string old_time = std::to_string(static_cast<long long>(std::time(nullptr)) - 200 * 86400);
    b2_07_write(dir / "history.txt", "https://old/\nhttps://undated/\n");
    b2_07_write(dir / "history_times.txt", old_time + "\thttps://old/\n");
    horeyeus::keybinds::Keymap km;
    horeyeus::site_modes::Rules sr;
    const auto set = horeyeus::port::apply_setting("cfg_history_keep:90", cfg, km, sr, root.string());
    CHECK(set.handled && set.toast.empty() && cfg.history_keep == "90", "b2-07: the message sets the value");
    CHECK(horeyeus::history_keep::stored_setting(profile_config) == "90", "b2-07: and saves it");
    CHECK(b2_07_text(dir / "history.txt") == "https://undated/\n", "b2-07: and deletes what is too old");
    const auto bad = horeyeus::port::apply_setting("cfg_history_keep:5", cfg, km, sr, root.string());
    CHECK(bad.handled && cfg.history_keep == "90", "b2-07: an unknown value changes nothing");
    horeyeus::port::apply_setting("cfg_history_keep:session", cfg, km, sr, root.string());
    CHECK(cfg.history_keep == "session" && !horeyeus::history_keep::saved(dir), "b2-07: back to session removes the files");
    if (had_config) b2_07_write(profile_config, kept_config);
    else fs::remove(profile_config, ec);

    const auto* message = pmsg::find("cfg_history_keep:");
    CHECK(message && (message->ports & pmsg::kLinux), "b2-07: the message is listed");
    CHECK(b2_07_has(horeyeus::page_actions::route_script("t"), "'cfg_history_keep:'"), "b2-07: the message keeps the real bridge");
    fs::remove_all(root, ec);
    return 0;
}

static int b2_07_test_pages() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = test_tmp_path("horeyeus_test_b2_07_pages");
    fs::create_directories(root, ec);
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager exts;
    exts.init((root / "extensions").string());
    horeyeus::BookmarkManager marks;
    marks.init((root / "bookmarks.txt").string());
    horeyeus::PrivacyManager pm;
    pm.init_directories((root / "saved_data").string());

    cfg.history_keep = "90";
    const std::string settings = horeyeus::build_settings_page_html(cfg, exts, "general", &pm);
    CHECK(b2_07_has(settings, "<span id=\"hk-row\">Pages you visit are saved on this computer for 90 days.</span>"),
          "b2-07: the row History tells the truth");
#if defined(__linux__) && !defined(__APPLE__)
    CHECK(b2_07_has(settings, ">Keep history</span>") && b2_07_has(settings, "<option value=\"90\"") &&
              settings.find(">Keep history</span>") < settings.find("id=\"hk-row\""),
          "b2-07: the row Keep history stands before History");
    CHECK(b2_07_has(settings, "data-saved=\"1\"") && b2_07_has(settings, "Delete the history saved on this computer?"),
          "b2-07: going back asks first");
    cfg.history_keep = "session";
    CHECK(b2_07_has(horeyeus::build_settings_page_html(cfg, exts, "general", &pm), "data-saved=\"0\""), "b2-07: nothing saved yet");
    cfg.history_keep = "90";
#else
    CHECK(!b2_07_has(settings, ">Keep history</span>"), "b2-07: no row on this system");
#endif

    const std::string history = horeyeus::build_history_page_dated_html({}, cfg, 2000000000, 0);
    CHECK(b2_07_has(history, "Isolated and Tor tabs are never recorded. <span>Kept for 90 days.</span>"), "b2-07: the history header");
#if defined(__linux__) && !defined(__APPLE__)
    CHECK(b2_07_has(history, "aria-label=\"Change how long history is kept\">Change</a>"), "b2-07: with the link to the setting");
#endif

    pm.record_history("https://one.example/");
    const std::string home = horeyeus::build_home_page_html(marks, cfg, &pm);
    CHECK(b2_07_has(home, ">1 page</span>") && !b2_07_has(home, "saved on this device"), "b2-07: the start page counts");
    fs::remove_all(root, ec);
    return 0;
}

static int run_b2_07_tests() {
    if (int r = b2_07_test_rules()) return r;
    if (int r = b2_07_test_files()) return r;
    if (int r = b2_07_test_windows()) return r;
    if (int r = b2_07_test_settings()) return r;
    if (int r = b2_07_test_pages()) return r;
    return 0;
}
