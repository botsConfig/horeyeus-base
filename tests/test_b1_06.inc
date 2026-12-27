// Tests for item 06: the About page and its "Copy details" text.
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/about_page.hpp"
#include "../src/page_messages.hpp"

#include <fstream>
#include <string>

static int run_b1_06_tests() {
    using horeyeus::mask_home;
    using horeyeus::os_release_name;
    auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    CHECK(mask_home("/home/anna/.local/share/perow", "/home/anna") == "~/.local/share/perow", "b1-06: a path inside home starts with ~");
    CHECK(mask_home("/home/anna", "/home/anna") == "~" && mask_home("/home/anna", "/home/anna/") == "~", "b1-06: home itself is ~");
    CHECK(mask_home("/srv/data", "/home/anna") == "/srv/data", "b1-06: a path outside home stays");
    CHECK(mask_home("/home/anna2/data", "/home/anna") == "/home/anna2/data", "b1-06: a longer user name is not inside home");
    CHECK(mask_home("/home/anna/data", "") == "/home/anna/data" && mask_home("/data", "/") == "/data", "b1-06: an empty or root home changes nothing");

    CHECK(os_release_name("NAME=x\nPRETTY_NAME=\"Fedora Linux 44\"\nID=fedora\n") == "Fedora Linux 44", "b1-06: os-release name with quotes");
    CHECK(os_release_name("PRETTY_NAME=Arch Linux\n") == "Arch Linux", "b1-06: os-release name without quotes");
    CHECK(os_release_name("NAME=Fedora\n").empty() && os_release_name("").empty(), "b1-06: os-release without PRETTY_NAME");
    CHECK(os_release_name("PRETTY_NAME=\"<b>OS</b>\"\n") == "<b>OS</b>", "b1-06: os-release name is returned as text");

    horeyeus::AboutInfo bare;
    bare.version = "1.2.3";
    bare.data_dir = "~/data";
    const std::string small = horeyeus::report_text(bare);
    CHECK(small.rfind("PEROW 1.2.3\nData folder: ~/data\n\nSettings\nHardware acceleration: Off\n", 0) == 0 &&
          has(small, "Extensions switched on: 0\n"), "b1-06: the copied text leaves out unknown details");
    CHECK(!has(small, "Web engine") && !has(small, "Toolkit") && !has(small, "System:") && !has(small, "Processor") && !has(small, "Display"),
          "b1-06: no empty detail lines");

    std::error_code ec;
    const std::filesystem::path list = test_tmp_path("b1_06_secretlist.txt");
    { std::ofstream(list) << "||ads.example^\n"; }
    horeyeus::UserConfig cfg;
    cfg.custom_search_url = "https://private-search.example/?q=%s";
    cfg.homepage = "https://private-home.example/";
    cfg.startup_url = "https://private-start.example/";
    cfg.autofill_profile = "{\"name\":\"Private Person\"}";
    cfg.autofill_enabled = true;
    cfg.filter_list_path = list.string();
    cfg.js_blocker_enabled = true;
    horeyeus::AccountSession account;
    account.username = "private-account";
    const horeyeus::AboutInfo info = horeyeus::collect(cfg, 2, "WebKitGTK 2.50.1", "GTK 3.24.43", "Wayland");
    const std::string report = horeyeus::report_text(info);
    CHECK(has(report, "Web engine: WebKitGTK 2.50.1\nToolkit: GTK 3.24.43\n") && has(report, "Display: Wayland\n") &&
          has(report, "JavaScript blocker: On\n") && has(report, "Filter list: On\n") && has(report, "Extensions switched on: 2\n"),
          "b1-06: the copied text has the details and the settings");
    CHECK(!cfg.bridge_token.empty() && !has(report, cfg.bridge_token) && !has(report, account.username) && !has(report, "private-search") &&
          !has(report, "private-home") && !has(report, "private-start") && !has(report, "Private Person") && !has(report, "secretlist") &&
          !has(report, "://"), "b1-06: the copied text holds no token, name, address or file name");
    std::filesystem::remove(list, ec);

    horeyeus::AboutInfo evil;
    evil.version = evil.engine = evil.toolkit = evil.system = evil.processor = evil.display = evil.data_dir = "</textarea><b>&\"x";
    cfg.release_seen = horeyeus::kBetaRelease;  // no unseen release: the page posts nothing of its own
    const std::string page = horeyeus::about_page_html(evil, cfg);
    CHECK(!has(page, "</textarea><b>") && has(page, "&lt;/textarea&gt;&lt;b&gt;&amp;"), "b1-06: the page escapes every field");
    CHECK(has(page, "id=\"ab-copy\"") && has(page, "id=\"ab-manual\" hidden") && has(page, "perow://shortcuts/") &&
          has(page, "https://horeyeus.com/contact.html") && has(page, "https://horeyeus.com/legal.html"), "b1-06: the page has its buttons and the manual box");

    size_t posted = 0;
    for (size_t at = page.find("post('"); at != std::string::npos; at = page.find("post('", at + 6)) {
        const size_t end = page.find_first_of("':", at + 6);
        const std::string name = page.substr(at + 6, end - at - 6) + (page[end] == ':' ? ":" : "");
        bool known = false;
        for (const auto& m : horeyeus::page_messages::all()) known = known || name == m.name;
        CHECK(known, "b1-06: the page posts only whitelisted names: " + name);
        ++posted;
    }
    CHECK(posted == 1, "b1-06: the page posts check_updates");
    return 0;
}
