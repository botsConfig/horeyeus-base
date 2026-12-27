// Tests for item 13, Site settings as one card per site (site_settings_cards.hpp and site_settings_html). Included by
// tests/test_suite.cpp after the CHECK macro. Pure strings only, no files.
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/site_prefs.hpp"
#include "../src/tools_pages.hpp"
#include "../src/ui_gaps.hpp"

static size_t b1_13_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int b1_13_test_summary() {
    namespace sc = horeyeus::site_cards;
    const sc::UaPresets presets = {{"default", "Default (PEROW)", ""}, {"firefox-linux", "Firefox on Linux", "UA-FF"}};
    sc::SiteView v;
    v.host = "a.example";
    CHECK(sc::summary(v, presets) == "Same as other websites", "b1-13: nothing special");
    v.zoom = 100;
    CHECK(sc::summary(v, presets) == "Same as other websites", "b1-13: a normal zoom is not special");
    v.zoom = 125;
    CHECK(sc::summary(v, presets) == "Zoom 125%", "b1-13: zoom words");
    v.default_zoom = 125;
    CHECK(sc::summary(v, presets) == "Same as other websites", "b1-13: the default zoom is not special");
    v.zoom = 100;
    CHECK(sc::summary(v, presets) == "Zoom 100%", "b1-13: 100% is special when the default differs");
    v = sc::SiteView{};
    static const char* const kNames[] = {"Camera", "Microphone", "Location", "Notifications", "Pop-ups"};
    for (size_t i = 0; i < 5; ++i) {
        sc::SiteView one;
        one.perms[i] = "allow";
        CHECK(sc::summary(one, presets) == std::string(kNames[i]) + " allowed", std::string("b1-13: allowed words ") + kNames[i]);
        one.perms[i] = "block";
        CHECK(sc::summary(one, presets) == std::string(kNames[i]) + " blocked", std::string("b1-13: blocked words ") + kNames[i]);
    }
    v.perms[5] = "allow";
    CHECK(sc::summary(v, presets) == "Same as other websites", "b1-13: allowed autoplay is normal");
    v.perms[5] = "block";
    CHECK(sc::summary(v, presets) == "Autoplay blocked", "b1-13: blocked autoplay");
    v = sc::SiteView{};
    v.reader = true;
    CHECK(sc::summary(v, presets) == "Opens in reader view", "b1-13: reader words");
    v = sc::SiteView{};
    CHECK(sc::hidden_words(v).empty(), "b1-13: no hidden elements");
    v.hidden = 1;
    CHECK(sc::summary(v, presets) == "1 hidden element", "b1-13: one hidden element");
    v.hidden = 3;
    CHECK(sc::summary(v, presets) == "3 hidden elements", "b1-13: three hidden elements");
    v = sc::SiteView{};
    v.ua = "UA-FF";
    CHECK(sc::summary(v, presets) == "Identifies as Firefox on Linux", "b1-13: preset identity");
    v.ua = "Weird/1.0";
    CHECK(sc::summary(v, presets) == "Identifies as another browser", "b1-13: unknown identity");

    v = sc::SiteView{};
    v.ua = "UA-FF";
    v.hidden = 3;
    v.reader = true;
    v.perms = {"block", "block", "allow", "block", "allow", "block"};
    v.zoom = 125;
    CHECK(sc::summary(v, presets) == "Zoom 125%, Camera blocked, Microphone blocked, Location allowed, Notifications blocked, "
                                     "Pop-ups allowed, Autoplay blocked, Opens in reader view, 3 hidden elements, Identifies as Firefox on Linux",
          "b1-13: the words come in a fixed order");

    const auto factor = sc::read_sites("[{\"host\":\"a\",\"zoom\":1.25}]");
    const auto percent = sc::read_sites("{\"a\":{\"zoom\":125}}");
    CHECK(factor.size() == 1 && percent.size() == 1 && sc::summary(factor[0], presets) == "Zoom 125%" &&
          sc::summary(percent[0], presets) == "Zoom 125%", "b1-13: factor 1.25 and 125 give the same text, both JSON forms");
    const auto bad = sc::read_sites("[{\"host\":\"a\",\"zoom\":-3,\"camera\":\"yes\",\"autoplay\":7,\"hidden\":-1}]");
    CHECK(bad.size() == 1 && sc::summary(bad[0], presets) == "Same as other websites" && bad[0].perms[0] == "ask",
          "b1-13: unusable values are the normal behaviour, never allowed");
    return 0;
}

static int b1_13_test_page() {
    using namespace horeyeus;
    const site_cards::UaPresets presets = {{"default", "Default (PEROW)", ""}, {"firefox-linux", "Firefox on Linux", "UA-FF"}};

    const std::string html = site_settings_html(
        "[{\"host\":\"maps.example\",\"zoom\":1.25,\"location\":\"allow\",\"reader\":false,\"hidden\":0,\"user_agent\":\"\"}]", presets);
    CHECK(html.find("<span class=\"muted site-sum\">Zoom 125%, Location allowed</span>") != std::string::npos, "b1-13: closed card summary");
    CHECK(html.find("<details class=\"card site\" data-host=\"maps.example\">") != std::string::npos, "b1-13: card starts closed");
    CHECK(b1_13_count(html, "<h3 class=\"eyebrow\">") == 3, "b1-13: three groups");
    CHECK(b1_13_count(html, " data-changed>") == 2 && b1_13_count(html, ">Changed</span>") == 2, "b1-13: exactly the changed controls are marked");
    CHECK(html.find("aria-label=\"Location for maps.example, changed\"") != std::string::npos &&
          html.find("aria-label=\"Camera for maps.example\"") != std::string::npos &&
          html.find("aria-label=\"Reader view for maps.example\"") != std::string::npos, "b1-13: control names include the site");
    CHECK(html.find("Forget all settings for maps.example?") != std::string::npos && html.find(">Reset this site</button>") != std::string::npos &&
          html.find(">Cancel</button>") != std::string::npos, "b1-13: reset asks in place");
    CHECK(html.find("<p class=\"muted\" id=\"site-cnt\">1 site</p>") != std::string::npos, "b1-13: one site, singular");
    CHECK(html.find("Tells the site it is another browser. Try this if a site refuses to work.") != std::string::npos, "b1-13: identity help");
    CHECK(html.find("value=\"300\"") == std::string::npos && html.find("value=\"250\"") != std::string::npos, "b1-13: zoom list ends at 250%");
    CHECK(site_settings_html("[{\"host\":\"a\",\"zoom\":3}]", presets).find("<option value=\"300\" selected>300%</option>") != std::string::npos,
          "b1-13: a stored other zoom stays in the list");

    UserConfig cfg;
    cfg.default_zoom = 1.1;
    const std::string dz = site_settings_html("[{\"host\":\"a\",\"zoom\":null}]", presets, &cfg);
    CHECK(dz.find("<option value=\"110\" selected>110%</option>") != std::string::npos && dz.find(" data-changed>") == std::string::npos,
          "b1-13: without an own zoom the default zoom is selected");

    auto many = [&](int n) {
        std::string j = "[";
        for (int i = 0; i < n; ++i) j += std::string(i ? "," : "") + "{\"host\":\"s" + std::to_string(i) + ".example\"}";
        return site_settings_html(j + "]", presets);
    };
    const std::string five = many(5), six = many(6);
    CHECK(five.find("id=\"site-q\" type") == std::string::npos && five.find(">5 sites</p>") != std::string::npos, "b1-13: no search field at five sites");
    CHECK(six.find("<input id=\"site-q\" type=\"search\"") != std::string::npos && six.find(">6 sites</span>") != std::string::npos &&
          six.find("Clear search") != std::string::npos && six.find("getElementById('site-q')") != std::string::npos,
          "b1-13: search field at six sites");

    const std::string evil = site_settings_html("[{\"host\":\"<b>\\\"x'.example\",\"camera\":\"block\"}]", presets);
    CHECK(evil.find("<b>\"x") == std::string::npos && evil.find("data-host=\"&lt;b&gt;&quot;x&#39;.example\"") != std::string::npos &&
          evil.find("Camera for &lt;b&gt;&quot;x&#39;.example, changed") != std::string::npos, "b1-13: site names are escaped");

    const std::string broken = site_settings_html("[{\"host\":", presets);
    CHECK(broken.find("No site has its own settings yet") != std::string::npos && broken.find("id=\"no-sites\" hidden") == std::string::npos &&
          broken.find("<details class=\"card site\"") == std::string::npos, "b1-13: broken JSON gives the empty page");

    const std::string two = site_settings_html("[{\"host\":\"a\",\"autoplay\":\"block\",\"camera\":\"block\"},{\"host\":\"b\"}]", presets);
    const std::string cut = ui_gaps::autoplay_without_ask(two);
    const std::string ask = "<option value=\"ask\"";
    CHECK(b1_13_count(two, ask) == 12 && b1_13_count(cut, ask) == 10, "b1-13: exactly the autoplay Ask choices are removed");
    CHECK(b1_13_count(cut, "data-kind=\"autoplay\"") == 2 &&
          cut.find("<option value=\"allow\" selected>Allow</option><option value=\"block\">Block</option>") != std::string::npos &&
          cut.find("<option value=\"block\" selected>Block</option>") != std::string::npos, "b1-13: autoplay shows Allow or Block");

    size_t seen = 0;
    for (const auto& name : page_messages::posted_by(two)) {
        ++seen;
        CHECK(page_messages::find(name) != nullptr, "b1-13: posted name is on the whitelist: " + name);
    }
    CHECK(seen >= 2, "b1-13: the page posts its two messages");
    CHECK(two.find("sessionStorage.setItem('hy_site'") != std::string::npos && two.find("location.reload()") != std::string::npos &&
          two.find(".get('site')") != std::string::npos, "b1-13: the place is kept over the reload and ?site= is read");

    bool live = false;
    for (const std::string& p : page_actions::live_page_messages()) live = live || p == "site-pref-";
    CHECK(live, "b1-13: site-pref messages keep the real bridge");

    // The shape the store really writes.
    SitePrefs store;
    store.set_zoom("maps.example", 1.25);
    store.set_permission("maps.example", "location", Perm::Allow);
    const auto views = site_cards::read_sites(store.to_json());
    CHECK(views.size() == 1 && site_cards::summary(views[0], presets) == "Zoom 125%, Location allowed", "b1-13: reads SitePrefs::to_json");
    return 0;
}

static int run_b1_13_tests() {
    if (int r = b1_13_test_summary()) return r;
    if (int r = b1_13_test_page()) return r;
    return 0;
}
