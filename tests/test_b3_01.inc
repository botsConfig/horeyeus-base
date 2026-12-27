// Tests for "stay signed in on the sites I choose" (kept_cookies.hpp, the Settings card, the check-up line).
// Included by tests/test_suite.cpp after the CHECK macro. Every path lives under
// horeyeus::platform::temp_root_dir() through test_tmp_path(). The cookie values are made up.
#include "../src/builtin_extra_pages.hpp"
#include "../src/kept_cookies.hpp"
#include "../src/privacy_checkup.hpp"

namespace b3_01 {

static horeyeus::kept_cookies::Cookie cookie(const std::string& name, const std::string& value, const std::string& domain,
                                             int64_t expires = 0) {
    horeyeus::kept_cookies::Cookie c;
    c.name = name;
    c.value = value;
    c.domain = domain;
    c.path = "/";
    c.expires = expires;
    return c;
}

static std::string slurp(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

static bool has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

}  // namespace b3_01

static int run_b3_01_tests() {
    namespace kc = horeyeus::kept_cookies;
    namespace pfs = std::filesystem;
    using b3_01::cookie;
    using b3_01::has;
    using b3_01::slurp;
    std::error_code ec;
    const pfs::path dir = test_tmp_path("horeyeus_test_b3_01");
    pfs::remove_all(dir, ec);
    pfs::create_directories(dir, ec);

    // ---- the file's text, there and back ----
    {
        kc::Store s;
        kc::Cookie c = cookie("se\tss", "a%09b\tc\nd\re%", ".example.org", 1900000000);
        c.secure = true;
        c.http_only = true;
        c.same_site = 2;
        s.sites["example.org"].push_back(c);
        s.sites["shop.example"];
        const std::string text = kc::serialize(s);
        CHECK(text.rfind("# kept cookies 1\n", 0) == 0, "b3-01: the file starts with its header");
        const kc::Store back = kc::parse(text);
        CHECK(back.sites.size() == 2 && back.sites.at("shop.example").empty(), "b3-01: a site without cookies stays an empty entry");
        const auto& got = back.sites.at("example.org");
        CHECK(got.size() == 1 && kc::same_cookie(got[0], c) && got[0].expires == 1900000000 && got[0].secure && got[0].http_only &&
                  got[0].same_site == 2,
              "b3-01: TAB, percent and line breaks in a value come back unchanged");
    }
    {
        const std::string text =
            "# kept cookies 1\nsite\texample.org\n"
            "cookie\texample.org\t/\t0\t0\t0\t1\tone\t1\n"
            "cookie\texample.org\t/\tsoon\t0\t0\t1\tbad\t1\n"
            "cookie\texample.org\t/\t0\t0\n"
            "garbage\n"
            "cookie\texample.org\t/\t0\t0\t0\t7\tbad2\t1\n"
            "cookie\texample.org\t/\t0\t0\t0\t1\ttwo\t2\r\n"
            "sit\tdamaged.example\n"
            "cookie\ta.other.example\t/\t0\t0\t0\t1\tthree\t3\n";
        const kc::Store s = kc::parse(text);
        CHECK(s.sites.at("example.org").size() == 2 && s.sites.at("example.org")[1].value == "2", "b3-01: a damaged line loses only itself");
        CHECK(s.sites.count("other.example") && s.sites.at("other.example").size() == 1,
              "b3-01: after a damaged site line a cookie goes to the site of its own domain");
        std::string many = "site\texample.org\n";
        for (int i = 0; i < 250; ++i) many += "cookie\texample.org\t/\t0\t0\t0\t1\tn" + std::to_string(i) + "\tv\n";
        CHECK(kc::parse(many).sites.at("example.org").size() == kc::kMaxPerSite, "b3-01: at most 200 cookies per site");
        kc::Store big;
        for (int i = 0; i < 40; ++i)
            for (int j = 0; j < 20; ++j)
                big.sites["s" + std::to_string(i) + ".example"].push_back(
                    cookie("n" + std::to_string(j), std::string(4000, 'v'), "s" + std::to_string(i) + ".example"));
        CHECK(kc::serialize(big).size() <= kc::kMaxBytes, "b3-01: at most 2 MB in all");
    }

    // ---- which site a cookie belongs to ----
    {
        const std::vector<std::string> list = kc::sites("mail.example.org,*.shop.example,127.0.0.1", {"*.example.org", "www.other.example"});
        CHECK((list == std::vector<std::string>{"127.0.0.1", "example.org", "other.example", "shop.example"}),
              "b3-01: the list is base domains, without repeats, in order");
        CHECK(kc::site_for(".example.org", list) == "example.org" && kc::site_for("a.example.org", list) == "example.org" &&
                  kc::site_for("EXAMPLE.org", list) == "example.org",
              "b3-01: the site covers its subdomains");
        CHECK(kc::site_for("notexample.org", list).empty() && kc::site_for("example.org.evil.example", list).empty() &&
                  kc::site_for("", list).empty(),
              "b3-01: a longer name is another site");
        CHECK(kc::site_for("127.0.0.1", list) == "127.0.0.1" && kc::site_for("127.0.0.2", list).empty(), "b3-01: an IP address");
    }

    // ---- end dates ----
    {
        kc::Store s;
        s.sites["example.org"] = {cookie("gone", "1", "example.org", 1000), cookie("stays", "1", "example.org", 1001),
                                  cookie("open", "1", "example.org")};
        const auto left = kc::without_expired(s, 1000).sites.at("example.org");
        CHECK(left.size() == 2 && left[0].name == "stays" && left[1].name == "open",
              "b3-01: expired at the exact second, no end date stays");
    }

    // ---- what is written ----
    {
        const std::vector<std::string> list = {"example.org"};
        const auto entry = [](const std::string& value, int64_t expires = 0) {
            kc::Store s;
            s.sites["example.org"] = {cookie("s", value, "example.org", expires)};
            return s;
        };
        kc::Store none;
        kc::Store empty;
        empty.sites["example.org"];
        CHECK(kc::merge(entry("theirs"), entry("old"), entry("old"), list).sites.at("example.org")[0].value == "theirs",
              "b3-01: unchanged here and changed in the file: the file stays");
        CHECK(kc::merge(entry("theirs"), entry("old"), entry("mine"), list).sites.at("example.org")[0].value == "mine",
              "b3-01: changed here: this window wins");
        const kc::Store out = kc::merge(entry("old"), entry("old"), empty, list);
        CHECK(out.sites.count("example.org") && out.sites.at("example.org").empty(), "b3-01: signed out here: an empty entry");
        CHECK(kc::merge(entry("old"), entry("old"), entry("mine"), {}).sites.empty(), "b3-01: a site off the list is not written again");
        CHECK(kc::merge(none, none, empty, list).sites.empty(), "b3-01: a site never signed in to gets no entry");
        CHECK(kc::merge(entry("a", 2000), entry("a", 1000), entry("a", 3000), list).sites.at("example.org")[0].expires == 3000 &&
                  kc::merge(entry("a", 3000), entry("a", 1000), entry("a", 2000), list).sites.at("example.org")[0].expires == 3000,
              "b3-01: the same sign-in keeps the later end date");
    }

    // ---- the start ----
    {
        const std::vector<std::string> list = {"example.org"};
        kc::Store file;
        file.sites["example.org"] = {cookie("s", "kept", "example.org")};
        const std::vector<kc::Cookie> live = {cookie("s", "older", "example.org"), cookie("extra", "1", "example.org"),
                                              cookie("t", "1", "other.example")};
        kc::StartFacts old_copy;
        old_copy.cookie_copy = true;
        const kc::StartPlan a = kc::plan_start(file, live, list, old_copy);
        CHECK(a.old_copy && a.add.size() == 1 && a.add[0].value == "kept" && a.remove.size() == 2 && a.remove[0].name == "extra" &&
                  a.remove[1].name == "t",
              "b3-01: an old copy: the chosen sites are taken over, all others dropped");
        kc::StartFacts session = old_copy;
        session.tabs_file = true;
        const kc::StartPlan b = kc::plan_start(file, live, list, session);
        CHECK(!b.old_copy && b.remove.size() == 1 && b.remove[0].name == "extra",
              "b3-01: a saved session keeps other sites; a listed site follows the file");
        const kc::StartPlan c = kc::plan_start(kc::Store{}, live, list, old_copy);
        CHECK(c.add.empty() && c.remove.size() == 1 && c.remove[0].name == "t", "b3-01: a site the file does not know keeps the copy's cookies");
        const kc::StartPlan d = kc::plan_start(file, live, {}, old_copy);
        CHECK(d.old_copy && d.add.empty() && d.remove.size() == live.size(), "b3-01: no list, an old copy: every cookie is dropped");
        const kc::StartPlan f = kc::plan_start(kc::Store{}, live, {}, session);
        CHECK(!f.old_copy && f.add.empty() && f.remove.empty(), "b3-01: no list, a saved session: nothing to do");
        const kc::StartPlan g = kc::plan_start(kc::Store{}, live, {}, kc::StartFacts{});
        CHECK(!g.old_copy && g.add.empty() && g.remove.empty(), "b3-01: no list, no copy: nothing to do");
        kc::StartFacts tor = old_copy;
        tor.tor_whole_browser = true;
        const kc::StartPlan e = kc::plan_start(file, live, list, tor);
        CHECK(!e.old_copy && e.add.empty() && e.remove.empty(), "b3-01: Tor for the whole browser: nothing is read or deleted");
        const kc::StartPlan h = kc::plan_start(file, live, {}, tor);
        CHECK(!h.old_copy && h.add.empty() && h.remove.empty(), "b3-01: no list, Tor for the whole browser: nothing");
    }

    // ---- no plain-text copy of the cookies ----
    {
        const pfs::path saved = dir / "export";
        pfs::create_directories(saved, ec);
        std::ofstream(saved / "cookies_export.tsv") << "made up";
        horeyeus::PrivacyManager pm;
        pm.init_directories(saved.string());
        CHECK(!pfs::exists(saved / "cookies_export.tsv", ec), "b3-01: a leftover cookie export is deleted at the start");
        pm.save_all_browsing_data({"https://example.org/"}, [](const std::string&) {});
        CHECK(has(slurp(saved / "tabs.txt"), "https://example.org/") && !pfs::exists(saved / "cookies_export.tsv", ec),
              "b3-01: saving all data writes the tabs and no cookie export");
    }

    // ---- two windows store into one folder ----
    {
        const pfs::path root = dir / "two";
        const std::string saved = (root / "saved_data").string();
        const std::string ini = (root / "config.ini").string();
        pfs::create_directories(root, ec);
        horeyeus::UserConfig seed;
        seed.cookie_keep_sites = "example.org";
        seed.save(ini);
        kc::Store base_a, base_b;
        CHECK(kc::store_now(saved, ini, "", {}, base_a, 100) && !pfs::exists(kc::file_in(saved).parent_path() / "kept_cookies.tsv.tmp", ec),
              "b3-01: a store with nothing signed in");
        CHECK(kc::store_now(saved, ini, "", {cookie("s", "anna", "example.org"), cookie("t", "no", "other.example")}, base_a, 100),
              "b3-01: the first window signs in");
        CHECK(has(slurp(kc::file_in(saved)), "anna") && !has(slurp(kc::file_in(saved)), "other.example"),
              "b3-01: only listed sites are written");
        CHECK(kc::store_now(saved, ini, "", {}, base_b, 100) && has(slurp(kc::file_in(saved)), "anna"),
              "b3-01: a window that never signed in leaves the other's entry");
        CHECK(kc::store_now(saved, ini, "", {}, base_a, 100) && !has(slurp(kc::file_in(saved)), "anna") &&
                  has(slurp(kc::file_in(saved)), "site\texample.org"),
              "b3-01: signing out counts");
        horeyeus::UserConfig off;
        off.load(ini);
        off.cookie_keep_sites.clear();
        off.save(ini);
        CHECK(kc::store_now(saved, ini, "example.org", {cookie("s", "back", "example.org")}, base_b, 100) &&
                  !has(slurp(kc::file_in(saved)), "back") && !has(slurp(kc::file_in(saved)), "example.org"),
              "b3-01: a site another window took off the list is not written again");
        kc::remove_file(saved);
        CHECK(!pfs::exists(kc::file_in(saved), ec), "b3-01: clearing all cookies removes the file");
        pfs::create_directories(kc::file_in(saved), ec);  // something that cannot be read in the file's place
        CHECK(!kc::store_now(saved, ini, "example.org", {}, base_b, 100) && pfs::is_directory(kc::file_in(saved), ec),
              "b3-01: a file that cannot be read is left alone");
    }

    // ---- the list, in two windows ----
    {
        const pfs::path root = dir / "list";
        const std::string saved = (root / "saved_data").string();
        const std::string ini = (root / "config.ini").string();
        pfs::create_directories(root, ec);
        horeyeus::UserConfig{}.save(ini);
        horeyeus::UserConfig a, b;
        a.load(ini);
        b.load(ini);
        horeyeus::PrivacyManager pa, pb;
        pa.init_directories(saved);
        pb.init_directories(saved);
        CHECK(kc::set_site(a, pa, ini, "example.org", true) && kc::set_site(b, pb, ini, "shop.example", true), "b3-01: each window adds a site");
        CHECK(a.cookie_keep_sites == "example.org" && b.cookie_keep_sites == "example.org,shop.example",
              "b3-01: the second window keeps the first one's choice");
        CHECK(pa.save_site_data("mail.old.example", "{}") && pb.save_site_data("one.example"), "b3-01: entries of the older list");
        CHECK(kc::is_on(a, pa, ini, "old.example") && kc::is_on(a, pa, ini, "one.example") && kc::is_on(a, pa, ini, "shop.example"),
              "b3-01: older entries count, also those of another window");
        CHECK(kc::set_site(a, pa, ini, "old.example", false) && !kc::is_on(b, pb, ini, "old.example") && kc::is_on(b, pb, ini, "one.example"),
              "b3-01: removing takes a site from both lists");
        CHECK(kc::set_site(a, pa, ini, "example.org", false) && !kc::is_on(b, pb, ini, "example.org"), "b3-01: removed in one window");
        CHECK(kc::set_site(b, pb, ini, "third.example", true) && !kc::is_on(a, pa, ini, "example.org"),
              "b3-01: the other window does not bring a removed site back");
        CHECK(!kc::set_site(a, pa, ini, "localhost", true) && !kc::set_site(a, pa, ini, "", true), "b3-01: a name the list cannot hold");
        kc::Store base;
        CHECK(kc::store_now(saved, ini, "", {cookie("s", "anna", "shop.example")}, base, 100) && has(slurp(kc::file_in(saved)), "anna"),
              "b3-01: stored for a listed site");
        CHECK(kc::set_site(a, pa, ini, "shop.example", false) && !has(slurp(kc::file_in(saved)), "anna"),
              "b3-01: removing a site deletes its stored cookies at once");
        CHECK(kc::clear_list(b, pb, ini) && kc::sites(b.cookie_keep_sites, pb.saved_sites()).empty() && !pfs::exists(kc::file_in(saved), ec),
              "b3-01: remove all empties the list and the file");
    }

    // ---- "Clear all cookies" and saving a site ----
    {
        const std::string saved = (dir / "privacy").string();
        horeyeus::PrivacyManager pm;
        pm.init_directories(saved);
        std::ofstream(pfs::path(pm.data_dir()) / "cookies.sqlite") << "x";
        CHECK(pm.save_site_data("saved.example", "{}") && pm.save_site_domain("example.net"), "b3-01: saving a site");
#if defined(__linux__)
        CHECK(!pfs::exists(pfs::path(saved) / "webkit_data", ec), "b3-01: saving a site copies no cookies");
#endif
        std::ofstream(kc::file_in(saved)) << "# kept cookies 1\nsite\tsaved.example\n";
        pm.remove_all_cookies({}, [](const std::string&) {});
        CHECK(!pfs::exists(kc::file_in(saved), ec), "b3-01: clearing all cookies empties what is kept");
    }

#if defined(__linux__)
    // ---- the privacy check-up ----
    {
        const pfs::path saved = pfs::path(horeyeus::UserConfig::data_root_dir()) / "saved_data";
        pfs::remove(saved / "tabs.txt", ec);
        const auto line = [](const horeyeus::UserConfig& cfg) {
            for (const auto& it : horeyeus::privacy_checkup::items(cfg))
                if (it.id == "exit") return it;
            return horeyeus::privacy_checkup::CheckItem{};
        };
        horeyeus::UserConfig c;
        CHECK(line(c).title == "Forget cookies when PEROW closes" && line(c).state == horeyeus::privacy_checkup::State::On &&
                  line(c).text == "Websites do not recognise you the next time, except those you chose under Stay signed in.",
              "b3-01: on: cookies are forgotten at closing anyway");
        pfs::create_directories(saved / "webkit_data", ec);
        std::ofstream(saved / "tabs.txt") << "";
        std::ofstream(saved / "webkit_data" / "cookies.sqlite") << "x";
        CHECK(line(c).state == horeyeus::privacy_checkup::State::Off && line(c).button == "Turn on" &&
                  line(c).text == "You saved a session with its cookies. Websites recognise you until you switch this on.",
              "b3-01: off while a saved session holds cookies");
        c.clear_cookies_on_exit = true;
        CHECK(line(c).state == horeyeus::privacy_checkup::State::On, "b3-01: on with the setting");
        kc::remove_saved_cookie_files(saved.string());
        CHECK(!pfs::exists(saved / "webkit_data" / "cookies.sqlite", ec) && pfs::exists(saved / "tabs.txt", ec),
              "b3-01: the setting deletes the saved session's cookie files only");
        pfs::remove(saved / "tabs.txt", ec);
    }

    // ---- the Settings card ----
    {
        horeyeus::PrivacyManager pm;
        pm.init_directories((dir / "card").string());
        horeyeus::UserConfig c;
        std::string html = horeyeus::build_saved_sites_settings_section(&pm, &c);
        CHECK(has(html, "id=\"stay-signed-in\"") && has(html, "id=\"keep-none\">No website yet.") && has(html, "id=\"cfg-cookie-keep\"") &&
                  !has(html, "id=\"keep-all\"") && has(html, "Delete all cookies? You are signed out everywhere.</span>") &&
                  !has(html, "Tor is on for the whole browser"),
              "b3-01: the card without a site");
        c.cookie_keep_sites = "shop.example,example.org";
        c.tor_whole_browser = true;
        html = horeyeus::build_saved_sites_settings_section(&pm, &c);
        CHECK(has(html, "data-keep-remove=\"example.org\"") && has(html, "aria-label=\"Remove shop.example from the list\"") &&
                  html.find("data-keep-remove=\"example.org\"") < html.find("data-keep-remove=\"shop.example\""),
              "b3-01: a row for each site, in order");
        CHECK(has(html, "Remove all 2 websites?") && has(html, "also on the 2 websites in the list.") &&
                  has(html, "Tor is on for the whole browser"),
              "b3-01: the questions name the number");
        CHECK(has(html, "post('site_save:'+h)") && has(html, "post('site_remove:'+") && has(html, "post('site_clear_all:')") &&
                  has(html, "post('clear_cookies')"),
              "b3-01: the card's messages");
        horeyeus::ExtensionsManager em;
        const std::string page = horeyeus::build_settings_page_html(c, em, "privacy", &pm);
        CHECK(has(page, "Delete the cookies of a saved session when I close PEROW") && !has(page, "Sites that keep their cookies") &&
                  has(page, "data-keep-remove=\"shop.example\""),
              "b3-01: the Settings page has the new row and one list");
    }
#endif
    return 0;
}
