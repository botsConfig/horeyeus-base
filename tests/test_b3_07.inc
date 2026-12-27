// Tests for item 07, Where is it? (help_page.hpp). Included by tests/test_suite.cpp after the CHECK macro. The table
// is checked against the pages and actions of this build, so a row cannot point at something that is not there.
#include "../src/help_page.hpp"

static bool b3_07_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static const horeyeus::help_page::Entry* b3_07_row(const std::string& ours) {
    for (const auto& e : horeyeus::help_page::entries())
        if (ours == e.ours) return &e;
    return nullptr;
}

// The page script's rule: every word of the query is somewhere in the row's search text.
static std::vector<std::string> b3_07_search(const std::string& query) {
    std::vector<std::string> hits;
    for (const auto& e : horeyeus::help_page::entries()) {
        const std::string text = horeyeus::help_page::find_text(e);
        std::istringstream words(query);
        bool all = true;
        for (std::string w; words >> w;) all = all && b3_07_has(text, w);
        if (all) hits.push_back(e.ours);
    }
    return hits;
}

static bool b3_07_found(const std::string& query, const std::string& ours) {
    for (const auto& hit : b3_07_search(query))
        if (hit == ours) return true;
    return false;
}

static int b3_07_test_table() {
    namespace hp = horeyeus::help_page;
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager exts;
    const std::string settings = horeyeus::build_settings_page_html(cfg, exts, "general", nullptr, horeyeus::AccountSession(), true);
    const auto section = [&settings](const std::string& tab) {
        const size_t from = settings.find("<section id=\"sec-" + tab + "\"");
        if (from == std::string::npos) return std::string();
        const size_t to = settings.find("<section id=\"sec-", from + 1);
        return settings.substr(from, to == std::string::npos ? std::string::npos : to - from);
    };
    // What each row that leads into Settings promises to find in the section it opens.
    const std::map<std::string, std::vector<std::string>> promised = {
        {"Search engine", {">Search engine<"}},
        {"Home page and new tabs", {">Home page<", ">New tabs open<"}},
        {"When PEROW starts", {">Reopen tabs from last time<"}},
        {"Make PEROW the default browser", {"setDefaultBrowser()"}},
        {"Download folder", {"id=\"cfg-dl-dir\""}},
        {"Shortcut set", {">Shortcut set<"}},
        {"Theme", {"id=\"themes\""}},
        {"Advanced", {"id=\"sec-advanced\""}},
#if defined(__linux__)
        {"Bookmarks bar", {">Bookmarks bar<"}},
        {"History", {"id=\"hk-keep\""}},
        {"What sites may ask for", {"id=\"site-asks\""}},
        {"Block ads and trackers with a filter list", {">Block ads and trackers with a filter list<"}},
        {"Privacy and security", {"id=\"cfg-cookie-keep\""}},
#endif
    };

    std::set<std::string> hosts;
    for (const auto& p : horeyeus::internal_pages()) hosts.insert(p.host);

    for (const auto& e : hp::entries()) {
        const std::string name = e.ours, href = e.href, action = e.action;
        bool in_group = false;
        for (const char* g : hp::groups()) in_group = in_group || std::string(g) == e.group;
        CHECK(in_group && *e.theirs && *e.ours && *e.text, "b3-07: a complete row: " + name);
        // A way to get there: a page or words for a place (words also stand in for a missing key). Translation is the one
        // thing nothing here replaces.
        if (name == "Not available")
            CHECK(href.empty() && action.empty() && !*e.menu, "b3-07: translation promises nothing");
        else
            CHECK(!href.empty() || *e.menu, "b3-07: a way to get there: " + name);
        CHECK(action.empty() || *e.menu, "b3-07: words for an action without a key: " + name);

        std::istringstream ids(action);
        for (std::string id; ids >> id;) {
#if defined(__linux__)
            CHECK(horeyeus::keybinds::find_action(id) != nullptr, "b3-07: the action exists: " + id);
#endif
        }

        std::istringstream words(e.theirs);
        for (std::string w; words >> w;) {
            while (!w.empty() && w.back() == ',') w.pop_back();
            for (char& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            CHECK(b3_07_found(w, name), "b3-07: found by its old name: " + name + " / " + w);
        }

        if (href.empty()) continue;
        CHECK(href.rfind("perow://", 0) == 0, "b3-07: only built-in pages: " + href);
        const std::string host = href.substr(8, href.find('/', 8) - 8);
        CHECK(hosts.count(host) == 1, "b3-07: the page is in internal_pages: " + href);
        if (host != "settings") continue;
        const size_t q = href.find("?tab=");
        CHECK(q != std::string::npos, "b3-07: a settings link names its section: " + href);
        const size_t hash = href.find('#', q);
        const std::string tab = href.substr(q + 5, hash == std::string::npos ? std::string::npos : hash - q - 5);
        CHECK(horeyeus::settings_section_for_tab(tab) == tab, "b3-07: Settings knows the section: " + href);
        const std::string body = section(tab);
        CHECK(!body.empty(), "b3-07: the section is on the page: " + href);
        CHECK(promised.count(name) == 1, "b3-07: the row in Settings is named here: " + name);
        for (const auto& mark : promised.at(name)) CHECK(b3_07_has(body, mark), "b3-07: the setting is there: " + name + " / " + mark);
        if (hash == std::string::npos) continue;
        const std::string anchor = href.substr(hash + 1);
#if !defined(__linux__)
        if (anchor == "stay-signed-in") continue;  // only the Linux page has this card; elsewhere the section opens at its top
#endif
        CHECK(b3_07_has(body, "id=\"" + anchor + "\""), "b3-07: the anchor is in that section: " + href);
    }

    for (const char* q : {"incognito", "private window", "inprivate"})
        CHECK(b3_07_found(q, "Isolated tab"), std::string("b3-07: finds the isolated tab: ") + q);
    CHECK(b3_07_found("sync", "Export and import"), "b3-07: sync is under what is missing");
    CHECK(b3_07_search("xyzzy").empty(), "b3-07: nothing for nonsense");
#if defined(__linux__)
    CHECK(b3_07_found("cookies", "Cookies"), "b3-07: cookies");
    CHECK(b3_07_found("staying signed in", "Privacy and security"), "b3-07: staying signed in");
#else
    for (const char* gone : {"Tab groups", "Tor tab", "View page source", "Cookies", "Search open tabs", "Reading list"})
        CHECK(!b3_07_row(gone), std::string("b3-07: not offered where it does not work: ") + gone);
#endif
    return 0;
}

static int b3_07_test_keys() {
    namespace hp = horeyeus::help_page;
    namespace kb = horeyeus::keybinds;
    const auto* iso = b3_07_row("Isolated tab");
    const auto* find = b3_07_row("Find in page");
    CHECK(iso && find, "b3-07: the rows of the key tests");
    const auto key = [](const char* combo) { return horeyeus::shortcut_kbd(kb::display(combo)); };
    const std::string words = "<span class=\"muted\">Menu, New, New isolated tab</span>";

    kb::Keymap keys;
    CHECK(b3_07_has(hp::row_html(*iso, keys), key("ctrl+alt+i")) && !b3_07_has(hp::row_html(*iso, keys), words),
          "b3-07: the default key");
    keys.overrides["new_iso_tab"] = {};
    CHECK(b3_07_has(hp::row_html(*iso, keys), words) && !b3_07_has(hp::row_html(*iso, keys), "<kbd>"),
          "b3-07: without a key the place in the menu");
    keys.overrides["find"] = {"ctrl+alt+f"};
    CHECK(b3_07_has(hp::row_html(*find, keys), key("ctrl+alt+f")) && b3_07_has(hp::page_html(horeyeus::UserConfig(), keys), key("ctrl+alt+f")),
          "b3-07: the key the user has now");
    return 0;
}

static int b3_07_test_page() {
    namespace hp = horeyeus::help_page;
    CHECK(hp::is_request("perow://help/") && hp::is_request("perow://help") && hp::is_request("perow://help/?q=1") &&
              hp::is_request("perow://help?q=1") && hp::is_request("PEROW://HELP/") && !hp::is_request("perow://helpx/") &&
              !hp::is_request("https://help/") && !hp::is_request("perow://hel/") && !hp::is_request(""),
          "b3-07: is_request");

    horeyeus::UserConfig cfg;
    const auto served = [&cfg](const std::string& url) {
        return horeyeus::build_load_error_page_html(cfg, url, "not known: there is no such PEROW page");
    };
    const std::string page = served("perow://help/");
    CHECK(page == hp::page_html(cfg), "b3-07: the error builder serves the page");
    const std::string marked = served("perow://help/?q=<b>zzmarkup</b>");
    CHECK(marked == page && !b3_07_has(marked, "zzmarkup") && b3_07_has(marked, ".textContent='Nothing found for"),
          "b3-07: the query is never written into the page");

    const std::string count = std::to_string(hp::entries().size());
    size_t rows = 0;
    for (size_t at = page.find("data-hp data-find="); at != std::string::npos; at = page.find("data-hp data-find=", at + 1)) ++rows;
    CHECK(rows == hp::entries().size() && b3_07_has(page, ">" + count + " entries</span>"), "b3-07: every row, and the count");
    size_t last = 0;
    for (const char* g : hp::groups()) {
        const size_t at = page.find("<h2 class=\"hp-h\">" + std::string(g) + "</h2>");
#if defined(__linux__)
        CHECK(at != std::string::npos, std::string("b3-07: the group: ") + g);
#endif
        if (at == std::string::npos) continue;  // a group with nothing for this system is left out
        CHECK(at > last, std::string("b3-07: the order of the groups: ") + g);
        last = at;
    }
    const auto* translate = b3_07_row("Not available");
    CHECK(translate && b3_07_has(hp::row_html(*translate, {}), "<span class=\"muted\">No replacement</span>") &&
              !b3_07_has(hp::row_html(*translate, {}), "<a "),
          "b3-07: translation has no link");
    CHECK(!b3_07_has(page, "href=\"http") && !b3_07_has(page, "postMessage"), "b3-07: no web links and nothing is changed");

#if defined(__linux__)
    bool listed = false;
    for (const auto& p : horeyeus::internal_pages()) listed = listed || std::string(p.host) == "help";
    CHECK(listed, "b3-07: listed on perow://pages/");
#endif
    return 0;
}

static int b3_07_test_ways_in() {
    horeyeus::UserConfig cfg;
    horeyeus::ExtensionsManager exts;
    const std::string settings = horeyeus::build_settings_page_html(cfg, exts);
    const size_t link = settings.find("<a class=\"btn btn-ghost btn-sm\" href=\"perow://help/\">Where is it?</a>");
    const size_t docs = settings.find("#docs\">Docs</a>");
    CHECK(link != std::string::npos && docs != std::string::npos && link < docs, "b3-07: the link in Settings, before Docs");

    const std::string setup = horeyeus::build_onboarding_page_html(cfg);
    const size_t done = setup.find("<section class=\"step\" data-step=\"done\"");
    const size_t button = setup.find("data-default-browser>", done);
    const size_t hint = setup.find("Coming from Chrome or Firefox? <a href=\"perow://help/\" target=\"_blank\" rel=\"noopener\">", done);
    CHECK(done != std::string::npos && button != std::string::npos && hint != std::string::npos && button < hint &&
              hint < setup.find("</section>", done),
          "b3-07: the sentence in the last step of the set-up");
    return 0;
}

static int run_b3_07_tests() {
    if (b3_07_test_table() != 0) return 1;
    if (b3_07_test_keys() != 0) return 1;
    if (b3_07_test_page() != 0) return 1;
    if (b3_07_test_ways_in() != 0) return 1;
    return 0;
}
