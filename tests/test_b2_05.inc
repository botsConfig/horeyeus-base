// Tests for item 05, the question before a window with running downloads closes.
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_pages.hpp"
#include "../src/close_guard.hpp"
#include "../src/config.hpp"
#include "../src/extensions_manager.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

static horeyeus::DownloadItemInfo b205_download(uint64_t id, const std::string& status, const std::string& name = "holiday.zip") {
    horeyeus::DownloadItemInfo d;
    d.id = id;
    d.filename = name;
    d.dest_path = "Downloads/" + name;
    d.status = status;
    return d;
}

static int run_b2_05_tests() {
    namespace cg = horeyeus::close_guard;
    const std::set<uint64_t> none;
    const std::string stop_it = "Closing PEROW stops it.";
    const std::string stop_them = "Closing PEROW stops them.";

    // ---- nothing to ask about ----
    CHECK(!cg::must_ask(cg::running({}, none)), "b2-05: no downloads, no question");
    {
        const auto r = cg::running({b205_download(1, "completed"), b205_download(2, "failed: Network error"), b205_download(3, "canceled")}, none);
        CHECK(r.count == 0 && !cg::must_ask(r), "b2-05: finished, failed and cancelled downloads do not count");
    }

    // ---- one and several ----
    {
        const auto r = cg::running({b205_download(1, "completed", "old.zip"), b205_download(2, "downloading")}, none);
        CHECK(cg::must_ask(r) && r.count == 1 && r.private_count == 0 && r.only_name == "holiday.zip", "b2-05: one running file and its name");
        CHECK(cg::heading(r) == "1 file is still downloading", "b2-05: heading for one");
        CHECK(cg::detail(r) == "holiday.zip\n" + stop_it, "b2-05: detail for one");
    }
    {
        const auto r = cg::running({b205_download(1, "downloading", "a"), b205_download(2, "downloading", "b"),
                                    b205_download(3, "downloading", "c"), b205_download(4, "completed", "d")}, none);
        CHECK(r.count == 3 && r.only_name.empty(), "b2-05: three running files, no name");
        CHECK(cg::heading(r) == "3 files are still downloading", "b2-05: heading for three");
        CHECK(cg::detail(r) == stop_them, "b2-05: detail for three");
    }

    // ---- private tabs: counted, never named ----
    {
        const auto r = cg::running({b205_download(7, "downloading", "secret.pdf")}, {7});
        CHECK(r.count == 1 && r.private_count == 1 && r.only_name.empty(), "b2-05: a private download has no name");
        CHECK(cg::heading(r) == "1 file from a private tab is still downloading", "b2-05: heading for one private");
        CHECK(cg::detail(r) == stop_it, "b2-05: detail for one private");
    }
    {
        const auto r = cg::running({b205_download(7, "downloading"), b205_download(8, "downloading"), b205_download(9, "downloading")}, {7, 8, 9});
        CHECK(cg::heading(r) == "3 files from private tabs are still downloading", "b2-05: heading for several private");
        CHECK(cg::detail(r) == stop_them, "b2-05: detail for several private");
    }
    {
        const auto r = cg::running({b205_download(7, "downloading", "secret.pdf"), b205_download(8, "downloading")}, {7});
        CHECK(r.count == 2 && r.private_count == 1 && r.only_name.empty(), "b2-05: one private and one normal, no name");
        CHECK(cg::heading(r) == "2 files are still downloading", "b2-05: heading for mixed");
        CHECK(cg::detail(r) == stop_them, "b2-05: detail for mixed");
    }

    // ---- the name comes from a web server ----
    auto name_of = [&](const std::string& name) { return cg::running({b205_download(1, "downloading", name)}, none).only_name; };
    CHECK(name_of(std::string(200, 'a')) == std::string(57, 'a') + "...", "b2-05: a long name is cut to 60 characters");
    CHECK(name_of(std::string(60, 'a')) == std::string(60, 'a'), "b2-05: a name of 60 characters is not cut");
    CHECK(name_of(std::string(61, 'a')) == std::string(57, 'a') + "...", "b2-05: a name of 61 characters is cut");
    {
        std::string umlauts, kept;
        for (int i = 0; i < 80; ++i) umlauts += "\xC3\xA4";
        for (int i = 0; i < 57; ++i) kept += "\xC3\xA4";
        CHECK(name_of(umlauts) == kept + "...", "b2-05: the cut counts characters, not bytes");
    }
    CHECK(name_of("<b>a</b>.zip") == "<b>a</b>.zip", "b2-05: markup stays plain text");
    CHECK(name_of("gpj\xE2\x80\xAE" "exe.zip") == "gpjexe.zip", "b2-05: a right-to-left override is removed");
    CHECK(name_of("one\r\ntwo.zip") == "one two.zip", "b2-05: a line break becomes a space");
    CHECK(name_of("one\xE2\x80\xA8two\xE2\x80\xA9three") == "one two three", "b2-05: Unicode line breaks become spaces");
    {
        const auto r = cg::running({b205_download(1, "downloading", "")}, none);
        CHECK(r.only_name.empty() && cg::detail(r) == stop_it, "b2-05: an empty name gives no first line");
    }
    {
        horeyeus::DownloadItemInfo d = b205_download(1, "downloading", "perow-download");
        d.dest_path.clear();  // the save dialog is still open
        CHECK(cg::running({d}, none).only_name.empty(), "b2-05: the stand-in name is not shown");
    }

    // ---- Settings says that downloads are always asked about ----
    {
        const horeyeus::UserConfig cfg;
        horeyeus::ExtensionsManager em;
        const std::string html = horeyeus::build_settings_page_html(cfg, em, "browsing");
        CHECK(html.find("so a stray click does not close your tabs. PEROW always asks while files are downloading.") != std::string::npos,
              "b2-05: the settings row has the second sentence");
    }
    return 0;
}
