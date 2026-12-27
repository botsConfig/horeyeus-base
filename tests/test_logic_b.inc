// Tests for ideas unit "logic_b". Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/platform.hpp"
#include "../src/search_keywords.hpp"
#include "../src/sessions_store.hpp"
#include "../src/site_prefs.hpp"
#include "../src/ui_keys.hpp"
#include "../src/keybinds.hpp"
#include "../src/ui_gaps.hpp"

static int run_logic_b_site_prefs_tests() {
    using horeyeus::Perm;
    using horeyeus::SitePrefs;

    // host_of table
    struct HostCase { const char* url; const char* host; };
    const HostCase cases[] = {
        {"https://www.Example.com/path?q=1#x", "example.com"},
        {"http://user:pw@Sub.Example.COM:8080/a", "sub.example.com"},
        {"HTTPS://EXAMPLE.org", "example.org"},
        {"https://example.com?x=1", "example.com"},
        {"https://example.com:443", "example.com"},
        {"https://www./", "www"},
        {"https://[::1]:8080/x", "[::1]"},
        {"http://192.168.0.1:3000/", "192.168.0.1"},
        {"ftp://example.com/", ""},
        {"file:///etc/passwd", ""},
        {"perow://settings", ""},
        {"about:blank", ""},
        {"example.com", ""},
        {"", ""},
        {"https://", ""},
        {"https://exa mple.com/", ""},
        {"https://www.www.example.com/", "www.example.com"},
        {"https://example.com./", "example.com"},
    };
    for (const auto& c : cases) {
        CHECK(SitePrefs::host_of(c.url) == c.host, std::string("host_of(") + c.url + ") = '" + SitePrefs::host_of(c.url) + "'");
    }

    // zoom: default none, clamp both ends, clear
    SitePrefs sp;
    CHECK(!sp.zoom("a.com").has_value(), "zoom unset by default");
    CHECK(sp.hosts().empty(), "no hosts initially");
    sp.set_zoom("a.com", 1.25);
    CHECK(sp.zoom("a.com") && *sp.zoom("a.com") == 1.25, "zoom stored");
    {
        // locale-free number text: old to_chars output parses to the same value, write->read->write is stable
        const double vals[] = {1.0, 1.25, 0.1, 0.3, 1.1, 0.5, 3.0, 1.0 / 3.0, 1e-7, 123456.789};
        for (double v : vals) {
            const std::string t = horeyeus::site_prefs_detail::num_to_string(v);
            double back = 0;
            CHECK(horeyeus::site_prefs_detail::parse_double(t, back) && back == v, "zoom text round trip " + t);
            CHECK(horeyeus::site_prefs_detail::num_to_string(back) == t, "zoom text stable " + t);
        }
        double d = 0;
        CHECK(horeyeus::site_prefs_detail::parse_double("1.25", d) && d == 1.25, "old file 1.25 parses");
        CHECK(horeyeus::site_prefs_detail::parse_double("1.1", d) && d == 1.1, "old file 1.1 parses");
        CHECK(!horeyeus::site_prefs_detail::parse_double("1.2x", d), "trailing junk rejected");
        CHECK(!horeyeus::site_prefs_detail::parse_double("", d), "empty rejected");
        CHECK(horeyeus::site_prefs_detail::num_to_string(1.25) == "1.25", "1.25 text");
    }
    sp.set_zoom("a.com", 99);
    CHECK(*sp.zoom("a.com") == 2.5, "zoom clamped high");
    sp.set_zoom("a.com", 0.01);
    CHECK(*sp.zoom("a.com") == 0.5, "zoom clamped low");
    sp.set_zoom("a.com", std::nan(""));
    CHECK(*sp.zoom("a.com") == 0.5, "NaN zoom ignored");
    sp.clear_zoom("a.com");
    CHECK(!sp.zoom("a.com").has_value(), "clear_zoom");
    CHECK(sp.hosts().empty(), "host with no settings disappears");

    // the macOS 12 safe number text/parse functions give the text std::to_chars gives for stored zoom values
    // (std::to_chars for double is not callable on macOS 12, so the expected text is spelled out)
    struct ZoomText { double v; const char* text; };
    for (const ZoomText& zt : {ZoomText{0.5, "0.5"}, ZoomText{0.75, "0.75"}, ZoomText{1.0, "1"}, ZoomText{1.1, "1.1"},
                               ZoomText{1.25, "1.25"}, ZoomText{1.5, "1.5"}, ZoomText{2.0, "2"}, ZoomText{2.5, "2.5"},
                               ZoomText{1.0 / 3.0, "0.3333333333333333"}}) {
        CHECK(horeyeus::site_prefs_detail::num_to_string_portable(zt.v) == zt.text, std::string("portable num_to_string ") + zt.text);
        double back = 0;
        CHECK(horeyeus::site_prefs_detail::parse_double_portable(zt.text, back) && back == zt.v, std::string("portable parse_double ") + zt.text);
    }
    {
        double d = 0;
        CHECK(horeyeus::site_prefs_detail::parse_double_portable("1.25", d) && d == 1.25, "portable parse_double reads 1.25");
        CHECK(horeyeus::site_prefs_detail::parse_double_portable("-0.5", d) && d == -0.5, "portable parse_double reads -0.5");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable("", d), "portable parse_double rejects empty");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable("abc", d), "portable parse_double rejects text");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable("1.2x", d), "portable parse_double rejects trailing text");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable(" 1", d), "portable parse_double rejects leading space");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable("inf", d), "portable parse_double rejects inf");
        CHECK(!horeyeus::site_prefs_detail::parse_double_portable("nan", d), "portable parse_double rejects nan");
        CHECK(horeyeus::site_prefs_detail::num_to_string_portable(std::nan("")) == "1", "portable num_to_string of NaN");
    }

    // permissions: default Ask, unknown kind ignored, setting Ask removes the host
    CHECK(sp.permission("a.com", "camera") == Perm::Ask, "default Ask");
    sp.set_permission("a.com", "camera", Perm::Allow);
    sp.set_permission("a.com", "popups", Perm::Block);
    CHECK(sp.permission("a.com", "camera") == Perm::Allow, "camera allow");
    CHECK(sp.permission("a.com", "popups") == Perm::Block, "popups block");
    CHECK(sp.permission("a.com", "location") == Perm::Ask, "other kinds stay Ask");
    sp.set_permission("a.com", "teleport", Perm::Allow);
    CHECK(sp.permission("a.com", "teleport") == Perm::Ask, "unknown kind reads Ask");
    CHECK(sp.hosts().size() == 1, "unknown kind did not add anything");
    {
        SitePrefs only_unknown;
        only_unknown.set_permission("b.com", "Camera", Perm::Allow);  // kinds are exact, lowercase
        CHECK(only_unknown.hosts().empty(), "unknown kind on a new host creates no entry");
    }
    sp.set_permission("a.com", "camera", Perm::Ask);
    sp.set_permission("a.com", "popups", Perm::Ask);
    CHECK(sp.hosts().empty(), "all Ask removes the host");
    const char* kinds[] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
    for (const char* k : kinds) {
        sp.set_permission("k.com", k, Perm::Block);
        CHECK(sp.permission("k.com", k) == Perm::Block, std::string("kind ") + k);
    }
    sp.clear("k.com");
    CHECK(sp.hosts().empty(), "clear(host)");

    // user agent
    sp.set_user_agent("u.com", "X/1");
    CHECK(sp.user_agent("u.com") == "X/1", "ua stored");
    CHECK(sp.user_agent("nope.com").empty(), "ua unset is empty");
    sp.set_user_agent("u.com", "");
    CHECK(sp.hosts().empty(), "empty ua removes host");

    // round trip with awkward bytes
    SitePrefs x;
    x.set_zoom("one.com", 1.1);
    x.set_zoom("two.org", 0.7);
    x.set_permission("one.com", "microphone", Perm::Allow);
    x.set_permission("one.com", "autoplay", Perm::Block);
    x.set_user_agent("one.com", std::string("Mozilla/5.0 (a=b; 100%) %41\r\n\t\x01 \xc3\xa9\xff end  "));
    x.set_user_agent("two.org", "[evil]\n[injected.com]\nzoom=2");
    x.set_permission("[::1]", "camera", Perm::Block);
    SitePrefs y = SitePrefs::parse(x.serialize());
    CHECK(x == y, "parse(serialize(x)) == x");
    CHECK(y.serialize() == x.serialize(), "serialize is stable");
    CHECK(y.hosts().size() == 3, "injected section did not create a host");
    CHECK(y.user_agent("one.com") == x.user_agent("one.com"), "ua with odd bytes survives");
    CHECK(SitePrefs::parse("").hosts().empty(), "parse empty");
    CHECK(SitePrefs::parse(SitePrefs().serialize()) == SitePrefs(), "empty round trip");

    // tolerant parse
    SitePrefs t = SitePrefs::parse(
        "garbage line\nzoom=1.5\n[good.com]\r\nzoom=3.9\r\ncamera=allow\r\nmicrophone=maybe\nbogus=1\nno equals\n"
        "[bad host]\nzoom=1.2\n[\n[x.com\nzoom=1.3\n\n[last.com]\nzoom=abc\nuser_agent=\n");
    CHECK(t.hosts() == std::vector<std::string>{"good.com"}, "tolerant parse keeps only good data");
    CHECK(*t.zoom("good.com") == 2.5, "parsed zoom is clamped");
    CHECK(t.permission("good.com", "camera") == Perm::Allow, "parsed permission");
    CHECK(t.permission("good.com", "microphone") == Perm::Ask, "bad permission value is Ask");

    // to_json
    SitePrefs j;
    CHECK(j.to_json() == "[]", "empty json");
    j.set_zoom("a.com", 1.5);
    j.set_permission("a.com", "camera", Perm::Allow);
    j.set_user_agent("a.com", "UA \"q\" \\ <b>\n\x01\xff\xe2\x80\xa8 \xc3\xa9");
    std::string js = j.to_json();
    CHECK(js.front() == '[' && js.back() == ']', "json is an array");
    CHECK(js.find("\"host\":\"a.com\"") != std::string::npos, "json host");
    CHECK(js.find("\"zoom\":1.5") != std::string::npos, "json zoom");
    CHECK(js.find("\"camera\":\"allow\"") != std::string::npos, "json camera");
    CHECK(js.find("\"microphone\":\"ask\"") != std::string::npos, "json microphone");
    CHECK(js.find("\"autoplay\":\"ask\"") != std::string::npos, "json autoplay");
    CHECK(js.find("\\\"q\\\"") != std::string::npos, "json escapes quotes");
    CHECK(js.find("\\\\ ") != std::string::npos, "json escapes backslash");
    CHECK(js.find('\n') == std::string::npos && js.find('\x01') == std::string::npos, "json has no raw control bytes");
    CHECK(js.find('<') == std::string::npos, "json has no raw <");
    CHECK(js.find("\\ufffd") != std::string::npos, "json replaces invalid UTF-8");
    CHECK(js.find("\\u2028") != std::string::npos, "json escapes U+2028");
    CHECK(js.find("\xc3\xa9") != std::string::npos, "json keeps valid UTF-8");
    j.clear_zoom("a.com");
    CHECK(j.to_json().find("\"zoom\":null") != std::string::npos, "json null zoom");
    return 0;
}

static int run_logic_b_ua_preset_tests() {
    const auto presets = horeyeus::ua_presets();
    const char* ids[] = {"default", "firefox-linux", "chrome-linux", "chrome-windows", "safari-macos", "android-mobile"};
    CHECK(presets.size() == 6, "six presets");
    for (size_t i = 0; i < 6; ++i) CHECK(presets[i].id == ids[i], std::string("preset id order ") + ids[i]);
    for (size_t i = 0; i < presets.size(); ++i) {
        for (size_t k = i + 1; k < presets.size(); ++k) CHECK(presets[i].id != presets[k].id, "preset ids unique");
        CHECK(!presets[i].label.empty(), "preset has a label");
        if (presets[i].id != "default") CHECK(presets[i].ua.rfind("Mozilla/5.0 (", 0) == 0, "realistic UA " + presets[i].id);
    }
    const auto* d = horeyeus::find_ua_preset("default");
    CHECK(d && d->ua.empty(), "default preset has empty ua");
    const auto* f = horeyeus::find_ua_preset("firefox-linux");
    CHECK(f && f->ua.find("Firefox/") != std::string::npos && f->ua.find("Linux") != std::string::npos, "firefox lookup");
    const auto* a = horeyeus::find_ua_preset("android-mobile");
    CHECK(a && a->ua.find("Mobile") != std::string::npos, "android is mobile");
    CHECK(horeyeus::find_ua_preset("nope") == nullptr, "lookup miss");
    CHECK(horeyeus::find_ua_preset("") == nullptr, "empty id is a miss");
    return 0;
}

static int run_logic_b_keyword_tests() {
    using namespace horeyeus;
    const auto defs = default_keywords();
    CHECK(defs.size() == 6, "six default keywords");
    const char* keys[] = {"w", "ddg", "b", "sp", "gh", "yt"};
    for (size_t i = 0; i < 6; ++i) {
        CHECK(defs[i].key == keys[i], std::string("default key ") + keys[i]);
        CHECK(defs[i].url_template.rfind("https://", 0) == 0 && defs[i].url_template.find("%s") != std::string::npos,
              "default template is https with %s");
    }
    CHECK(defs[0].name == "Wikipedia" && defs[1].name == "DuckDuckGo" && defs[2].name == "Brave Search" &&
              defs[3].name == "Startpage" && defs[4].name == "GitHub search" && defs[5].name == "YouTube search",
          "default names");

    // expansion and encoding
    auto r = expand_keyword(defs, "w rust lang");
    CHECK(r && *r == "https://en.wikipedia.org/w/index.php?search=rust%20lang", "wikipedia expansion");
    r = expand_keyword(defs, "  W   rust    lang  ");
    CHECK(r && *r == "https://en.wikipedia.org/w/index.php?search=rust%20lang", "case-insensitive key, space collapsed");
    r = expand_keyword(defs, "yt a&b=c/d?e#f+g%h");
    CHECK(r && *r == "https://www.youtube.com/results?search_query=a%26b%3Dc%2Fd%3Fe%23f%2Bg%25h", "reserved chars encoded");
    r = expand_keyword(defs, "ddg caf\xc3\xa9 \xe2\x82\xac");
    CHECK(r && *r == "https://duckduckgo.com/?q=caf%C3%A9%20%E2%82%AC", "utf-8 percent encoded");
    r = expand_keyword(defs, "gh rust\tlang");
    CHECK(r && *r == "https://github.com/search?q=rust%20lang", "tab is white space");
    r = expand_keyword(defs, "b it's \"x\"");
    CHECK(r && r->find("it%27s%20%22x%22") != std::string::npos, "quotes encoded");

    // no match
    CHECK(!expand_keyword(defs, "w"), "lone keyword");
    CHECK(!expand_keyword(defs, "w   "), "keyword with only space");
    CHECK(!expand_keyword(defs, "zz rust"), "unknown keyword");
    CHECK(!expand_keyword(defs, ""), "empty text");
    CHECK(!expand_keyword(defs, "https://w rust"), "url scheme");
    CHECK(!expand_keyword(defs, "mailto:me w"), "mailto scheme");
    CHECK(!expand_keyword(defs, "w:rust lang"), "scheme-like start");
    CHECK(!expand_keyword({}, "w rust"), "empty list");
    CHECK(!expand_keyword({{"x", "X", "https://x.example/"}}, "x foo"), "template without %s never matches");

    // hint
    auto h = keyword_hint(defs, "w rust lang");
    CHECK(h && *h == "Search Wikipedia for rust lang", "hint text");
    h = keyword_hint(defs, "gh   a   b");
    CHECK(h && *h == "Search GitHub search for a b", "hint collapses space");
    CHECK(!keyword_hint(defs, "w"), "no hint for a lone keyword");
    CHECK(!keyword_hint(defs, "nope x"), "no hint for unknown keyword");
    CHECK(!keyword_hint(defs, "http://a b"), "no hint for urls");

    // override of a default key: the last entry wins
    auto list = defs;
    list.push_back({"W", "My wiki", "https://wiki.example/?s=%s&x=%s"});
    r = expand_keyword(list, "w hello");
    CHECK(r && *r == "https://wiki.example/?s=hello&x=hello", "override wins, every %s replaced");
    h = keyword_hint(list, "w hello");
    CHECK(h && *h == "Search My wiki for hello", "override hint");

    // serialization: one line, round trip, nothing special survives raw
    std::string one = serialize_keywords(defs);
    CHECK(one.find('\n') == std::string::npos && one.find('\r') == std::string::npos, "serialized is one line");
    auto back = parse_keywords(one);
    CHECK(back.size() == defs.size(), "round trip size");
    for (size_t i = 0; i < back.size(); ++i)
        CHECK(back[i].key == defs[i].key && back[i].name == defs[i].name && back[i].url_template == defs[i].url_template,
              "round trip entry " + defs[i].key);
    std::vector<SearchKeyword> odd = {
        {"k1", "Na;me | with\nnewline\tand % # signs ", "https://a.example/?q=%s&t=100%25;x|y#z"},
        {"caf\xc3\xa9", "\xe2\x82\xac shop", "http://shop.example/s/%s"},
    };
    one = serialize_keywords(odd);
    CHECK(one.find('\n') == std::string::npos && one.find('\t') == std::string::npos, "odd serialized is one line");
    back = parse_keywords(one);
    CHECK(back.size() == 2, "odd round trip size");
    CHECK(back[0].key == "k1" && back[0].name == "Na;me | with\nnewline\tand % # signs" &&
              back[0].url_template == odd[0].url_template,
          "odd entry 0 round trip");
    CHECK(back[1].key == odd[1].key && back[1].name == odd[1].name && back[1].url_template == odd[1].url_template,
          "odd entry 1 round trip");

    // defaults and invalid entries
    CHECK(parse_keywords("").size() == 6 && parse_keywords("")[0].key == "w", "empty string gives defaults");
    CHECK(parse_keywords("   ").size() == 6, "blank string gives defaults");
    auto p = parse_keywords(
        "|NoKey|https://a.example/%s;"            // empty key
        "has%20space|Sp|https://a.example/%s;"     // key with a space
        "nos|NoS|https://a.example/;"              // no %s
        "ftp|Ftp|ftp://a.example/%s;"              // not http(s)
        "js|Js|javascript:alert(%s);"              // not http(s)
        "onlytwo|fields;"                          // malformed
        "a|b|c|d;"                                 // too many fields
        "ok|Ok|https://ok.example/?q=%s;"
        "OK|Ok2|https://ok2.example/?q=%s");
    CHECK(p.size() == 1, "only the valid entry (deduped) is left");
    CHECK(p[0].key == "OK" && p[0].name == "Ok2" && p[0].url_template == "https://ok2.example/?q=%s", "later duplicate replaces");
    CHECK(parse_keywords("zz|Bad|nothing").size() == 6, "all invalid falls back to defaults");
    return 0;
}

static int run_logic_b_form_keyword_tests() {
    using namespace horeyeus;
    using Fields = std::vector<std::pair<std::string, std::string>>;

    // plain GET form
    auto k = keyword_from_form("https://www.Example.com/search", "GET", "q", {});
    CHECK(k && k->key.empty() && k->name == "example.com" && k->url_template == "https://www.Example.com/search?q=%s",
          "plain GET form");
    // the result must be usable as a keyword
    {
        SearchKeyword use = *k;
        use.key = "ex";
        auto r = expand_keyword({use}, "ex hello world");
        CHECK(r && *r == "https://www.Example.com/search?q=hello%20world", "built template expands");
        CHECK(!parse_keywords(serialize_keywords({use})).empty() && parse_keywords(serialize_keywords({use}))[0].key == "ex",
              "built template survives serialize/parse");
    }
    // method: empty and any case of get are GET
    CHECK(keyword_from_form("http://a.com/s", "", "q", {}), "empty method is GET");
    CHECK(keyword_from_form("http://a.com/s", " get ", "q", {}), "lowercase get with space");
    CHECK(!keyword_from_form("http://a.com/s", "POST", "q", {}), "POST rejected");
    CHECK(!keyword_from_form("http://a.com/s", "post", "q", {}), "post rejected");
    CHECK(!keyword_from_form("http://a.com/s", "dialog", "q", {}), "other method rejected");
    // only absolute http(s) actions
    CHECK(!keyword_from_form("/search", "get", "q", {}), "relative action rejected");
    CHECK(!keyword_from_form("javascript:void(0)", "get", "q", {}), "javascript rejected");
    CHECK(!keyword_from_form("ftp://a.com/s", "get", "q", {}), "ftp rejected");
    CHECK(!keyword_from_form("", "get", "q", {}), "empty action rejected");
    CHECK(!keyword_from_form("https://user:pw@a.com/s", "get", "q", {}), "credentials in action rejected");
    CHECK(!keyword_from_form("https://a.com/s", "get", "", {}), "empty field name rejected");
    CHECK(!keyword_from_form("https://a.com/s", "get", "password", {}), "password search field rejected");
    CHECK(keyword_from_form("https://a.com/s", "get", "keyword", {}), "'keyword' is a fine search field name");
    // existing query kept, other fields kept and encoded, search field last
    k = keyword_from_form("https://search.example.org:8080/find?lang=en&safe=1#frag", "get", "query",
                          Fields{{"cat", "a b&c"}, {"t\xc3\xa9", "\xe2\x82\xac"}});
    CHECK(k && k->name == "search.example.org" &&
              k->url_template == "https://search.example.org:8080/find?lang=en&safe=1&cat=a%20b%26c&t%C3%A9=%E2%82%AC&query=%s",
          "existing query and other fields kept");
    k = keyword_from_form("https://a.com", "get", "q", {});
    CHECK(k && k->url_template == "https://a.com/?q=%s", "empty path becomes /");
    k = keyword_from_form("https://a.com/s?q=old&x=1", "get", "q", {});
    CHECK(k && k->url_template == "https://a.com/s?x=1&q=%s", "old value of the search field replaced");
    k = keyword_from_form("https://a.com/s?", "get", "q", {});
    CHECK(k && k->url_template == "https://a.com/s?q=%s", "empty query");
    // sensitive fields dropped, in other fields and in the action's own query
    k = keyword_from_form("https://a.com/s?sessionid=1&token=abc&ok=1", "get", "q",
                          Fields{{"password", "x"}, {"Passwd", "x"}, {"pwd", "x"}, {"csrf_token", "x"}, {"_csrf", "x"},
                                 {"auth", "x"}, {"X-Auth-Key", "x"}, {"session", "x"}, {"api_key", "x"}, {"apikey", "x"},
                                 {"lang", "en"}});
    CHECK(k && k->url_template == "https://a.com/s?ok=1&lang=en&q=%s", "sensitive fields dropped");
    // a literal %s in the action cannot create a second placeholder
    k = keyword_from_form("https://a.com/%s/s?a=%s", "get", "q", Fields{{"v", "%s"}});
    CHECK(k && k->url_template == "https://a.com/%25s/s?a=%25s&v=%25s&q=%s", "literal %s defused");
    auto r = expand_keyword({{"a", "A", k->url_template}}, "a hi");
    CHECK(r && *r == "https://a.com/%25s/s?a=%25s&v=%25s&q=hi", "only the search field is replaced");
    return 0;
}

static int run_logic_b_sessions_tests() {
    using namespace horeyeus;
    namespace fs = std::filesystem;

    // sanitizer
    CHECK(sanitize_session_name("  Work  ") == "Work", "trim");
    CHECK(sanitize_session_name("../x") == "x", "dotdot slash");
    CHECK(sanitize_session_name("/etc/passwd") == "etcpasswd", "absolute path");
    CHECK(sanitize_session_name("..") == "", "dotdot");
    CHECK(sanitize_session_name(".") == "", "dot");
    CHECK(sanitize_session_name("...hidden") == "hidden", "leading dots");
    CHECK(sanitize_session_name("a\\b/c") == "abc", "separators");
    CHECK(sanitize_session_name(std::string("a\x01" "b\nc\x7f" "d")) == "abcd", "control characters");
    CHECK(sanitize_session_name("a\xc2\x85" "b") == "ab", "C1 control");
    CHECK(sanitize_session_name("") == "" && sanitize_session_name("   ") == "" && sanitize_session_name("/\\") == "", "empty results");
    CHECK(sanitize_session_name("caf\xc3\xa9 \xe2\x82\xac") == "caf\xc3\xa9 \xe2\x82\xac", "utf-8 kept");
    CHECK(sanitize_session_name("ends with dots...") == "ends with dots", "trailing dots");
    CHECK(sanitize_session_name("bad\xff" "byte") == "badbyte", "invalid utf-8 dropped");
    {
        std::string long_ascii(100, 'a');
        CHECK(sanitize_session_name(long_ascii).size() == 60, "ascii cut to 60");
        std::string euro;  // 3-byte characters: 59 'a' then a euro sign straddles the 60 byte limit
        euro.assign(59, 'a');
        euro += "\xe2\x82\xac" "tail";
        std::string cut = sanitize_session_name(euro);
        CHECK(cut == std::string(59, 'a'), "cut on a utf-8 boundary");
        std::string e2;
        for (int i = 0; i < 20; ++i) e2 += "\xe2\x82\xac";
        std::string c2 = sanitize_session_name(e2);
        CHECK(c2.size() == 60, "20 euro signs fit exactly");
        e2 += "\xe2\x82\xac";
        CHECK(sanitize_session_name(e2).size() == 60, "never splits a character");
        std::string ending_space = std::string(59, 'a') + " b";
        CHECK(sanitize_session_name(ending_space) == std::string(59, 'a'), "trailing space after cut removed");
    }
    {
        std::string once = sanitize_session_name("  ..a/b:c*d  e.. ");
        CHECK(once == "abcd  e" && sanitize_session_name(once) == once, "sanitize is idempotent");
    }

    // files in a temp dir
    fs::path root = platform::temp_root_dir() / ("prowseir-sessions-test-" + std::to_string(platform::current_pid()));
    std::error_code ec;
    fs::remove_all(root, ec);
    std::string dir = (root / "nested" / "sessions").string();  // does not exist yet
    CHECK(list_sessions(dir).empty(), "list on missing dir");
    CHECK(load_named_session(dir, "none").empty(), "load missing");
    CHECK(!delete_session(dir, "none"), "delete missing");

    std::vector<SessionTab> tabs = {
        {"https://a.example/", "Plain", false},
        {"https://b.example/?q=1&x=\\n", "Two\nlines\tand\ttabs\r\nand \\ backslash and \\n literal", true},
        {"https://c.example/", "", false},
        {"", "No url", true},
    };
    CHECK(save_named_session(dir, "Work", tabs), "save");
    CHECK(fs::is_directory(dir), "dir created");
    auto loaded = load_named_session(dir, "Work");
    CHECK(loaded.size() == tabs.size(), "load count");
    for (size_t i = 0; i < loaded.size(); ++i) {
        CHECK(loaded[i].url == tabs[i].url && loaded[i].title == tabs[i].title && loaded[i].pinned == tabs[i].pinned,
              "tab round trip " + std::to_string(i));
    }
    CHECK(load_named_session(dir, "  Work ").size() == tabs.size(), "name is sanitized on load too");
    CHECK(save_named_session(dir, "Empty", {}), "save empty session");
    CHECK(load_named_session(dir, "Empty").empty(), "empty session loads empty");

    // owner only, no temp file left behind
    {
#if !defined(_WIN32)  // Windows has no permission bits
        auto perms = fs::status(fs::path(dir) / "Work.session").permissions();
        CHECK((perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "session file is owner-only");
#endif
        size_t files = 0;
        for (auto& e : fs::directory_iterator(dir)) { (void)e; ++files; }
        CHECK(files == 2, "no stray temp files");
    }

    // overwrite
    CHECK(save_named_session(dir, "Work", {{"https://new.example/", "New", false}}), "overwrite");
    loaded = load_named_session(dir, "Work");
    CHECK(loaded.size() == 1 && loaded[0].url == "https://new.example/", "overwrite replaced the content");

    // list: newest first
    CHECK(save_named_session(dir, "Alpha", tabs) && save_named_session(dir, "Beta", tabs), "save more");
    auto now = fs::file_time_type::clock::now();
    fs::last_write_time(fs::path(dir) / "Alpha.session", now - std::chrono::hours(3), ec);
    fs::last_write_time(fs::path(dir) / "Beta.session", now - std::chrono::hours(1), ec);
    fs::last_write_time(fs::path(dir) / "Work.session", now - std::chrono::hours(2), ec);
    fs::last_write_time(fs::path(dir) / "Empty.session", now - std::chrono::hours(4), ec);
    {
        std::ofstream(fs::path(dir) / "notes.txt") << "not a session";
        std::ofstream(fs::path(dir) / ".hidden.session") << "x";
    }
    auto names = list_sessions(dir);
    CHECK((names == std::vector<std::string>{"Beta", "Work", "Alpha", "Empty"}), "list newest first, ignores other files");

    // a name can never escape the directory
    const char* evil[] = {"../x", "/etc/passwd", "..", "../../escape", "a/../../b", "..\\..\\w", "/", "."};
    for (const char* n : evil) {
        std::string label = n;
        bool saved = save_named_session(dir, n, tabs);
        std::string clean = sanitize_session_name(n);
        CHECK(saved == !clean.empty(), "save only when a name is left: " + label);
        CHECK(clean.find('/') == std::string::npos && clean.find('\\') == std::string::npos && clean.rfind("..", 0) != 0,
              "clean name has no separators: " + label);
    }
    CHECK(!fs::exists(root / "nested" / "x.session") && !fs::exists(root / "x.session") &&
              !fs::exists(root / "nested" / "escape.session"),
          "nothing written outside dir");
    CHECK(!fs::exists(fs::path("/etc/passwd.session")), "no write to /etc");
    {
        size_t outside = 0;
        for (auto& e : fs::directory_iterator(root / "nested")) { (void)e; ++outside; }
        CHECK(outside == 1, "only the sessions dir lives next to it");
    }
    CHECK(!load_named_session(dir, "..").size() && !delete_session(dir, "..") && !delete_session(dir, "/"), "dotdot load/delete inert");

    // delete
    CHECK(delete_session(dir, "Work"), "delete");
    CHECK(!fs::exists(fs::path(dir) / "Work.session"), "file gone");
    CHECK(!delete_session(dir, "Work"), "second delete fails");
    names = list_sessions(dir);
    CHECK(std::find(names.begin(), names.end(), "Work") == names.end(), "deleted not listed");
    CHECK(load_named_session(dir, "Work").empty(), "deleted loads empty");

    // damaged file
    {
        std::ofstream(fs::path(dir) / "Broken.session") << "garbage\nmore";
        CHECK(load_named_session(dir, "Broken").empty(), "foreign file loads empty");
        std::ofstream(fs::path(dir) / "Half.session") << "PROWSEIR-SESSION 1\nbadline\n1\thttps://ok.example/\tOK\n9\tx\ty\n";
        auto half = load_named_session(dir, "Half");
        CHECK(half.size() == 1 && half[0].url == "https://ok.example/" && half[0].pinned, "bad lines skipped");
    }
    fs::remove_all(root, ec);
    return 0;
}

static int run_logic_b_reader_hidden_tests() {
    using horeyeus::Perm;
    using horeyeus::SitePrefs;

    // A69 reader default
    SitePrefs sp;
    CHECK(!sp.reader_default("r.com"), "reader off by default");
    sp.set_reader_default("R.com", true);
    CHECK(sp.reader_default("r.com") && sp.reader_default("R.COM"), "reader on, host normalized");
    CHECK(sp.hosts().size() == 1, "reader alone makes a host");
    sp.set_reader_default("nope", false);
    CHECK(sp.hosts().size() == 1, "turning off an unknown host adds nothing");
    sp.set_reader_default("bad host", true);
    CHECK(sp.hosts().size() == 1, "invalid host ignored");
    SitePrefs back = SitePrefs::parse(sp.serialize());
    CHECK(back == sp && back.reader_default("r.com"), "reader round trip");
    CHECK(sp.serialize().find("reader=1") != std::string::npos, "reader line written");
    sp.set_reader_default("r.com", false);
    CHECK(sp.hosts().empty() && !sp.reader_default("r.com"), "reader off removes the host");

    // old format (first version of this header) loads with reader false and no hidden selectors
    SitePrefs old = SitePrefs::parse("[old.com]\nzoom=1.5\ncamera=allow\nuser_agent=X%2F1\n");
    CHECK(!old.reader_default("old.com") && old.hidden_selectors("old.com").empty(), "old file: reader false, none hidden");
    CHECK(*old.zoom("old.com") == 1.5 && old.permission("old.com", "camera") == Perm::Allow && old.user_agent("old.com") == "X/1",
          "old file keeps its settings");
    CHECK(SitePrefs::parse("[x.com]\nreader=0\n").hosts().empty(), "reader=0 makes no host");
    CHECK(SitePrefs::parse("[x.com]\nreader=true\n").reader_default("x.com"), "reader=true accepted");
    CHECK(!SitePrefs::parse("[x.com]\nreader=maybe\nzoom=1\n").reader_default("x.com"), "unknown reader value is off");

    // A78 hidden selectors
    SitePrefs h;
    CHECK(h.hidden_selectors("h.com").empty(), "none hidden by default");
    CHECK(h.add_hidden_selector("h.com", "div.cookie-banner"), "add");
    CHECK(h.add_hidden_selector("h.com", "  #ad > .x:not(.y)  "), "add trims");
    CHECK(h.add_hidden_selector("h.com", "a[href^=\"https://x.com/?a{\"]") == false, "brace inside quotes still rejected");
    CHECK(h.add_hidden_selector("h.com", "a[href^=\"https://x.com/\"], a[title='q']"), "quotes and brackets ok");
    CHECK(h.add_hidden_selector("h.com", "div.cookie-banner"), "duplicate counts as stored");
    CHECK(h.hidden_selectors("h.com").size() == 3, "deduped");
    CHECK(h.hidden_selectors("h.com")[1] == "#ad > .x:not(.y)", "stored trimmed, in order");
    CHECK(h.hidden_selectors("other.com").empty(), "per host");

    // rejection
    const char* bad[] = {"", "   ", "a{b", "a}b", "a<b", "a */ b", "a/* b", "@import x", "a\nb", "a\tb", "a\x01" "b",
                         "a\x7f" "b", "a[href", "a)", "a(b", "a]", "a[b=\"x]", "a\\", "a[b='x'", "p\\{x"};
    for (const char* b : bad) {
        CHECK(!h.add_hidden_selector("h.com", b), std::string("rejected selector: ") + b);
    }
    CHECK(h.add_hidden_selector("h.com", "a\\:b"), "escaped colon is fine");
    CHECK(h.add_hidden_selector("h.com", "\xc3\xa9l\xc3\xa9ment"), "non-ASCII selector is fine");
    CHECK(!h.add_hidden_selector("bad host", "div"), "invalid host rejected");
    CHECK(!h.add_hidden_selector("", "div"), "empty host rejected");
    std::string s300(300, 'a'), s301(301, 'a');
    CHECK(h.add_hidden_selector("len.com", s300), "300 bytes accepted");
    CHECK(!h.add_hidden_selector("len.com", s301), "301 bytes rejected");

    // cap of 100
    SitePrefs cap;
    for (int i = 0; i < 100; ++i) CHECK(cap.add_hidden_selector("cap.com", ".c" + std::to_string(i)), "add up to cap");
    CHECK(!cap.add_hidden_selector("cap.com", ".one-too-many"), "101st rejected");
    CHECK(cap.add_hidden_selector("cap.com", ".c5"), "duplicate at the cap is still stored");
    CHECK(cap.hidden_selectors("cap.com").size() == 100, "cap holds");
    CHECK(cap.add_hidden_selector("cap2.com", ".c0"), "cap is per host");

    // round trip with odd bytes
    SitePrefs rt;
    rt.add_hidden_selector("rt.com", "a[title=\"100%\"] \xff\xfe");
    rt.add_hidden_selector("rt.com", "a[title='%41']");
    rt.add_hidden_selector("rt.com", ".tail ");
    rt.set_reader_default("rt.com", true);
    rt.set_zoom("rt.com", 1.2);
    SitePrefs rt2 = SitePrefs::parse(rt.serialize());
    CHECK(rt == rt2, "hidden + reader round trip");
    CHECK(rt2.hidden_selectors("rt.com") == rt.hidden_selectors("rt.com") && rt2.hidden_selectors("rt.com").size() == 3,
          "selectors identical after round trip");
    CHECK(h == SitePrefs::parse(h.serialize()), "hidden round trip, second set");
    CHECK(rt.serialize().find('\r') == std::string::npos, "no raw CR in output");
    // a hand-edited file with a bad selector line: the bad one is dropped, the rest stays
    SitePrefs tol = SitePrefs::parse("[t.com]\nhidden=ok\nhidden=a{b\nhidden=ok\nhidden=\nhidden=.two\n");
    CHECK((tol.hidden_selectors("t.com") == std::vector<std::string>{"ok", ".two"}), "bad hidden lines dropped on parse");

    // clear
    rt.clear_hidden_selectors("rt.com");
    CHECK(rt.hidden_selectors("rt.com").empty() && rt.reader_default("rt.com") && rt.zoom("rt.com"), "clear only hidden");
    rt.set_reader_default("rt.com", false);
    rt.clear_zoom("rt.com");
    CHECK(rt.hosts().empty(), "host disappears when last setting is gone");
    cap.clear_hidden_selectors("cap.com");
    CHECK(cap.hidden_selectors("cap.com").empty() && cap.hosts() == std::vector<std::string>{"cap2.com"}, "clear removes empty host");

    // json
    SitePrefs j;
    j.set_reader_default("j.com", true);
    j.add_hidden_selector("j.com", ".a");
    j.add_hidden_selector("j.com", ".b\"quote");  // quote unbalanced: rejected
    j.add_hidden_selector("j.com", ".b");
    std::string js = j.to_json();
    CHECK(js.find("\"reader\":true") != std::string::npos, "json reader true");
    CHECK(js.find("\"hidden\":2") != std::string::npos, "json hidden count");
    CHECK(js.find(".a") == std::string::npos, "json does not list the selectors");
    j.set_reader_default("j.com", false);
    CHECK(j.to_json().find("\"reader\":false") != std::string::npos, "json reader false");
    return 0;
}

static int run_logic_b_autosave_tests() {
    using namespace horeyeus;
    namespace fs = std::filesystem;
    fs::path root = platform::temp_root_dir() / ("prowseir-autosave-test-" + std::to_string(platform::current_pid()));
    std::error_code ec;
    fs::remove_all(root, ec);
    std::string dir = (root / "sess").string();
    auto mk = [](int n) {
        std::vector<SessionTab> v;
        for (int i = 0; i < n; ++i) v.push_back({"https://site" + std::to_string(n) + ".example/" + std::to_string(i), "T\t" + std::to_string(n), i == 0});
        return v;
    };
    auto first_url = [&](int idx) {  // does autosave-<idx> exist?
        std::error_code e;
        return fs::exists(fs::path(dir) / (".autosave-" + std::to_string(idx) + ".session"), e);
    };

    CHECK(!last_autosave(dir), "no autosave in a missing dir");
    CHECK(clear_autosaves(dir), "clear in a missing dir is fine");
    CHECK(autosave_session(dir, {}), "empty tab list writes nothing");
    CHECK(!fs::exists(dir), "empty autosave did not create the dir");

    // rotation with keep = 3
    for (int n = 1; n <= 5; ++n) CHECK(autosave_session(dir, mk(n), 3), "autosave " + std::to_string(n));
    CHECK(first_url(1) && first_url(2) && first_url(3) && !first_url(4), "exactly 3 files kept");
    {
        auto last = last_autosave(dir);
        CHECK(last && last->size() == 5 && (*last)[0].url == "https://site5.example/0" && (*last)[0].pinned, "newest is autosave-1");
        CHECK((*last)[2].title == "T\t5" && !(*last)[2].pinned, "tab fields round trip");
        std::vector<SessionTab> t2, t3;
        CHECK(sessions_store_detail::read_session_file(fs::path(dir) / ".autosave-2.session", true, t2) && t2.size() == 4, "autosave-2 holds the previous one");
        CHECK(sessions_store_detail::read_session_file(fs::path(dir) / ".autosave-3.session", true, t3) && t3.size() == 3, "autosave-3 holds the one before");
    }
    // identical tabs do not rotate
    CHECK(autosave_session(dir, mk(5), 3), "same tabs again");
    {
        std::vector<SessionTab> t2;
        CHECK(sessions_store_detail::read_session_file(fs::path(dir) / ".autosave-2.session", true, t2) && t2.size() == 4, "no copy was rotated");
    }
    // never visible in list_sessions, never collides with a user session
    CHECK(list_sessions(dir).empty(), "autosaves are not listed");
    CHECK(save_named_session(dir, "autosave-1", mk(2)) && save_named_session(dir, ".autosave-1", mk(1)), "user sessions named like autosaves (both map to one file)");
    CHECK((list_sessions(dir) == std::vector<std::string>{"autosave-1"}), "user session listed once");
    CHECK(sanitize_session_name(".autosave-1") == "autosave-1", "leading dot stripped, so no collision");
    CHECK(last_autosave(dir)->size() == 5, "autosave untouched by user sessions");
    CHECK(load_named_session(dir, "autosave-1").size() == 1, "user session content is its own");
    CHECK(delete_session(dir, "autosave-1"), "delete user session");
    CHECK(last_autosave(dir)->size() == 5, "delete did not touch autosaves");

    // owner only, no temp left
    {
#if !defined(_WIN32)  // Windows has no permission bits
        auto perms = fs::status(fs::path(dir) / ".autosave-1.session").permissions();
        CHECK((perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "autosave is owner-only");
#endif
        CHECK(!fs::exists(fs::path(dir) / ".autosave.tmp"), "no temp file left");
    }

    // damaged newest falls back to the next
    {
        std::ofstream(fs::path(dir) / ".autosave-1.session", std::ios::trunc) << "PROWSEIR-SESSION 1\n0\thttps://half.exam";  // cut off
    }
    {
        auto last = last_autosave(dir);
        CHECK(last && last->size() == 4, "cut-off newest falls back to autosave-2");
    }
    {
        std::ofstream(fs::path(dir) / ".autosave-2.session", std::ios::trunc) << "not a session\n";
        auto last = last_autosave(dir);
        CHECK(last && last->size() == 3, "foreign file falls back to autosave-3");
    }
    {
        std::ofstream(fs::path(dir) / ".autosave-3.session", std::ios::trunc) << "PROWSEIR-SESSION 1\nbad line\n";
        CHECK(!last_autosave(dir), "all damaged gives nullopt");
        std::ofstream(fs::path(dir) / ".autosave-1.session", std::ios::trunc) << "PROWSEIR-SESSION 1\n";  // empty session
        CHECK(!last_autosave(dir), "an empty autosave does not count");
        std::ofstream(fs::path(dir) / ".autosave-1.session", std::ios::trunc) << "";
        CHECK(!last_autosave(dir), "a zero-byte file does not count");
    }
    // a new autosave after damage works and wins
    CHECK(autosave_session(dir, mk(2), 3), "autosave after damage");
    {
        auto last = last_autosave(dir);
        CHECK(last && last->size() == 2, "fresh autosave is returned");
    }

    // lowering keep removes the extra files
    CHECK(autosave_session(dir, mk(6), 1), "keep = 1");
    CHECK(first_url(1) && !first_url(2) && !first_url(3), "keep = 1 leaves one file");
    CHECK(last_autosave(dir)->size() == 6, "newest after keep = 1");
    CHECK(autosave_session(dir, mk(7), 0) && last_autosave(dir)->size() == 7, "keep below 1 is treated as 1");
    CHECK(autosave_session(dir, mk(8), 999) && last_autosave(dir)->size() == 8, "keep above the limit is clamped");

    // clear
    CHECK(save_named_session(dir, "keepme", mk(1)), "a user session to keep");
    CHECK(clear_autosaves(dir), "clear");
    CHECK(!last_autosave(dir), "nothing left after clear");
    CHECK(!first_url(1) && !first_url(2), "files gone");
    CHECK(load_named_session(dir, "keepme").size() == 1, "clear keeps user sessions");
    CHECK(clear_autosaves(dir), "clear twice is fine");
    fs::remove_all(root, ec);
    return 0;
}

// [keys] find bar counter: label text, wrap-around index, unknown counts
static int run_logic_b_find_counter_tests() {
    using namespace horeyeus;
    CHECK(find_label_text(false, 1, 0) == "", "find counter: empty until counted");
    CHECK(find_label_text(true, 0, 0) == "No matches", "find counter: counted zero is No matches");
    CHECK(find_label_text(true, 1, 6) == "1 of 6", "find counter: 1 of 6");
    CHECK(find_label_text(true, 3, 3) == "3 of 3", "find counter: 3 of 3");
    CHECK(find_step_index(1, 6, true) == 2, "find step: next");
    CHECK(find_step_index(6, 6, true) == 1, "find step: next wraps to 1");
    CHECK(find_step_index(1, 6, false) == 6, "find step: previous wraps to last");
    CHECK(find_step_index(4, 6, false) == 3, "find step: previous");
    CHECK(find_step_index(0, 6, false) == 6, "find step: previous from 0 wraps");
    CHECK(find_step_index(3, 0, true) == 0, "find step: no matches keeps 0");
    CHECK(find_step_index(1, 1, true) == 1 && find_step_index(1, 1, false) == 1, "find step: single match");
    unsigned t = 7;
    CHECK(find_total_from_webkit(6, &t) && t == 6, "find total: reported count taken");
    CHECK(find_total_from_webkit(0, &t) && t == 0, "find total: zero taken");
    t = 9;
    CHECK(!find_total_from_webkit(0xFFFFFFFFu, &t) && t == 9, "find total: unknown keeps the old total");
    return 0;
}

// [keys] B40 Ctrl+Enter completion and the new keybind defaults (B82, B42, A85)
static int run_logic_b_keys_tests() {
    using horeyeus::complete_dotcom;
    CHECK(complete_dotcom("example") == "https://www.example.com", "dotcom: single word");
    CHECK(complete_dotcom("  Example  ") == "https://www.example.com", "dotcom: trimmed and lower-cased");
    CHECK(complete_dotcom("my-site2") == "https://www.my-site2.com", "dotcom: digits and hyphen");
    CHECK(complete_dotcom("example.com").empty(), "dotcom: a dot is left alone");
    CHECK(complete_dotcom("two words").empty(), "dotcom: a space is left alone");
    CHECK(complete_dotcom("").empty() && complete_dotcom("   ").empty(), "dotcom: empty");
    CHECK(complete_dotcom("-bad").empty() && complete_dotcom("bad-").empty(), "dotcom: edge hyphens");
    CHECK(complete_dotcom("a/b").empty() && complete_dotcom("a:b").empty() && complete_dotcom("a?b").empty(), "dotcom: other characters");
    CHECK(complete_dotcom("caf\xC3\xA9").empty(), "dotcom: non-ASCII is left alone");
    CHECK(complete_dotcom(std::string(63, 'a')) == "https://www." + std::string(63, 'a') + ".com", "dotcom: 63 characters ok");
    CHECK(complete_dotcom(std::string(64, 'a')).empty(), "dotcom: 64 characters too long");

    const horeyeus::keybinds::Action* hr = horeyeus::keybinds::find_action("hard_reload");
    CHECK(hr && hr->defaults.size() == 2 && hr->defaults[0] == "ctrl+shift+r" && hr->defaults[1] == "shift+f5", "keys: hard reload defaults");
    const horeyeus::keybinds::Action* cw = horeyeus::keybinds::find_action("close_window");
    CHECK(cw && cw->defaults.size() == 1 && cw->defaults[0] == "ctrl+shift+w", "keys: close window default");
    const horeyeus::keybinds::Action* cb = horeyeus::keybinds::find_action("caret_browsing");
    CHECK(cb && cb->defaults.size() == 1 && cb->defaults[0] == "f7", "keys: caret browsing default");
    // No default combination is used by two actions.
    std::map<std::string, std::string> seen;
    for (const auto& a : horeyeus::keybinds::actions())
        for (const auto& d : a.defaults) {
            CHECK(!seen.count(d), std::string("keys: default clash ") + d + " (" + a.id + " vs " + seen[d] + ")");
            seen[d] = a.id;
        }
    return 0;
}

// [keys] B61 wheel steps and A95 Markdown link
static int run_logic_b_wheel_markdown_tests() {
    using horeyeus::markdown_link;
    using horeyeus::wheel_zoom_steps;
    double acc = 0;
    CHECK(wheel_zoom_steps(&acc, -1.0) == 1, "wheel: one notch up zooms in");
    CHECK(wheel_zoom_steps(&acc, 1.0) == -1, "wheel: one notch down zooms out");
    acc = 0;
    CHECK(wheel_zoom_steps(&acc, 0.4) == 0 && wheel_zoom_steps(&acc, 0.4) == 0, "wheel: small deltas add up");
    CHECK(wheel_zoom_steps(&acc, 0.4) == -1, "wheel: third small delta makes a step out");
    acc = 0.6;
    CHECK(wheel_zoom_steps(&acc, -0.2) == 0 && acc < 0, "wheel: direction change drops the remainder");
    acc = 0;
    CHECK(wheel_zoom_steps(&acc, -20.0) == 5, "wheel: a burst is capped at 5 steps");
    CHECK(markdown_link("Title", "https://a.com/x") == "[Title](https://a.com/x)", "md: plain");
    CHECK(markdown_link("a [b] (c)", "https://a.com") == "[a \\[b\\] \\(c\\)](https://a.com)", "md: brackets and parentheses escaped");
    CHECK(markdown_link("a\\b", "https://a.com") == "[a\\\\b](https://a.com)", "md: backslash escaped");
    CHECK(markdown_link("line1\nline2", "https://a.com") == "[line1 line2](https://a.com)", "md: newline becomes a space");
    CHECK(markdown_link("T", "https://a.com/a b(1)") == "[T](https://a.com/a%20b%281%29)", "md: url space and parentheses encoded");
    CHECK(markdown_link("", "https://a.com/") == "[https://a.com/](https://a.com/)", "md: empty title falls back to the address");
    CHECK(markdown_link("  ", "https://a.com/").rfind("[", 0) == 0, "md: blank title still a link");
    return 0;
}

// [keys] B60 zoom chip text and A31 hover link text
static int run_logic_b_chip_hover_tests() {
    using horeyeus::link_hover_text;
    using horeyeus::zoom_chip_text;
    CHECK(zoom_chip_text(1.0, 1.0).empty(), "chip: default zoom hides it");
    CHECK(zoom_chip_text(1.25, 1.0) == "125%", "chip: 125%");
    CHECK(zoom_chip_text(0.9, 1.0) == "90%", "chip: 90%");
    CHECK(zoom_chip_text(1.2, 1.2).empty() && zoom_chip_text(1.0, 1.2) == "100%", "chip: relative to the configured default");
    CHECK(link_hover_text("https://example.com/a") == "https://example.com/a", "hover: short url unchanged");
    CHECK(link_hover_text("https://a.com/\x01\x1b[31mx\x7f") == "https://a.com/[31mx", "hover: control characters dropped");
    CHECK(link_hover_text("https://a.com/\xE2\x80\xAEgpj.exe") == "https://a.com/gpj.exe", "hover: bidi override dropped");
    CHECK(link_hover_text("https://a.com/\xE2\x80\x8Bx\xEF\xBB\xBFy") == "https://a.com/xy", "hover: zero-width dropped");
    CHECK(link_hover_text("ab\xFF" "cd\xC3") == "abcd", "hover: invalid UTF-8 dropped");
    CHECK(link_hover_text("caf\xC3\xA9") == "caf\xC3\xA9", "hover: valid UTF-8 kept");
    CHECK(link_hover_text("\xED\xA0\x80x") == "x", "hover: surrogate dropped");
    CHECK(link_hover_text("<b>x</b> & y") == "<b>x</b> & y", "hover: markup stays literal text");
    const std::string longu = "https://example.com/" + std::string(300, 'a') + "/end.html";
    const std::string cut = link_hover_text(longu);
    CHECK(cut.size() == 3 + 99 && cut.rfind("https://example.com/", 0) == 0 && cut.find("\xE2\x80\xA6") != std::string::npos, "hover: long url cut to 100 chars");
    CHECK(cut.size() >= 9 && cut.compare(cut.size() - 9, 9, "/end.html") == 0, "hover: end of a long url stays");
    const std::string huge = "https://h.com/" + std::string(200000, 'z') + "/tail";
    const std::string hc = link_hover_text(huge);
    CHECK(hc.size() == 3 + 99 && hc.compare(hc.size() - 5, 5, "/tail") == 0, "hover: huge url handled");
    std::string wide;
    for (int i = 0; i < 150; ++i) wide += "\xC3\xA9";
    CHECK(link_hover_text(wide).size() == 2 * 99 + 3, "hover: multi-byte characters counted as characters");
    CHECK(link_hover_text("abcdefghij", 5) == "ab\xE2\x80\xA6ij", "hover: custom max");
    CHECK(link_hover_text("").empty(), "hover: empty");
    return 0;
}

// [gaps] A59 / A77 / B51 (and the later gaps items): pure helpers of src/ui_gaps.hpp and the autosave files they rely on.
static int run_logic_b_gaps_tests() {
    namespace gp = horeyeus::ui_gaps;
    using namespace horeyeus;
    // A77: the question differs by reason; nothing to ask for an ordinary tab
    CHECK(gp::unload_ask_text(false, false).empty(), "A77: nothing to ask for a plain tab");
    CHECK(gp::unload_ask_text(true, false).find("pinned") != std::string::npos, "A77: pinned wording");
    CHECK(gp::unload_ask_text(false, true).find("sound") != std::string::npos, "A77: audio wording");
    CHECK(gp::unload_ask_text(true, true).find("pinned") != std::string::npos && gp::unload_ask_text(true, true).find("sound") != std::string::npos,
          "A77: both reasons named");
    // B51: address line
    CHECK(gp::tab_address_line("https://example.com/a?b=1") == "https://example.com/a?b=1", "B51: short address unchanged");
    CHECK(gp::tab_address_line("https://user:secret@example.com/x") == "https://example.com/x", "B51: user and password dropped");
    CHECK(gp::tab_address_line("https://user@example.com") == "https://example.com", "B51: user dropped");
    CHECK(gp::tab_address_line("https://example.com/a@b") == "https://example.com/a@b", "B51: an @ in the path stays");
    CHECK(gp::tab_address_line("perow://passwords/?token=abc#x") == "perow://passwords", "B51: built-in page only by its name");
    CHECK(gp::tab_address_line("PEROW://home/") == "perow://home", "B51: built-in name, any case");
    CHECK(gp::tab_address_line("data:text/html;base64,AAAA") == "data:", "B51: data: only the scheme");
    CHECK(gp::tab_address_line("javascript:alert(1)") == "javascript:", "B51: javascript: only the scheme");
    CHECK(gp::tab_address_line("").empty(), "B51: empty address");
    {
        const std::string long_url = "https://example.com/" + std::string(200, 'a') + "/END";
        const std::string cut = gp::tab_address_line(long_url);
        CHECK(cut.find("\xE2\x80\xA6") != std::string::npos, "B51: long address is cut with an ellipsis");
        CHECK(cut.rfind("https://example.com", 0) == 0 && cut.size() >= 4 && cut.compare(cut.size() - 4, 4, "/END") == 0,
              "B51: both ends of a long address stay visible");
        CHECK(cut.size() <= 3 * horeyeus::ui_gaps::kTabAddressChars, "B51: bounded length");
    }
    CHECK(gp::tab_address_line("https://a.example/\x01\xE2\x80\xAE" "evil") == "https://a.example/evil", "B51: control and direction characters dropped");
    // B51: plain tooltip
    CHECK(gp::tab_tooltip_dash("Example", "https://example.com/") == "Example \xE2\x80\x94 https://example.com/", "B51: tooltip is 'title - address'");
    CHECK(gp::tab_tooltip_dash("", "https://example.com/") == "https://example.com/", "B51: tooltip without a title is the address");
    CHECK(gp::tab_tooltip_dash("https://example.com/", "https://example.com/") == "https://example.com/", "B51: title equal to the address once");
    CHECK(gp::tab_tooltip_dash("Passwords", "perow://passwords/?x=1") == "Passwords \xE2\x80\x94 perow://passwords", "B51: built-in page tooltip by name");
    CHECK(gp::tab_tooltip_dash("", "").empty(), "B51: nothing at all");
    // A86: the Ask choice of the autoplay select goes away; other selects keep theirs
    {
        const std::string sel_ask =
            "<select data-host=\"a.example\" data-kind=\"camera\"><option value=\"ask\" selected>Ask</option><option value=\"allow\">Allow</option><option value=\"block\">Block</option></select>"
            "<select data-host=\"a.example\" data-kind=\"autoplay\" onchange=\"x\"><option value=\"ask\" selected>Ask</option><option value=\"allow\">Allow</option><option value=\"block\">Block</option></select>"
            "<select data-host=\"b.example\" data-kind=\"autoplay\"><option value=\"ask\">Ask</option><option value=\"allow\">Allow</option><option value=\"block\" selected>Block</option></select>";
        const std::string out = gp::autoplay_without_ask(sel_ask);
        CHECK(out.find("data-kind=\"camera\"><option value=\"ask\" selected>Ask</option>") != std::string::npos, "A86: other selects keep Ask");
        CHECK(out.find("data-kind=\"autoplay\" onchange=\"x\"><option value=\"allow\" selected>Allow</option><option value=\"block\">Block</option></select>") != std::string::npos,
              "A86: a selected Ask becomes a selected Allow");
        CHECK(out.find("data-host=\"b.example\" data-kind=\"autoplay\"><option value=\"allow\">Allow</option><option value=\"block\" selected>Block</option>") != std::string::npos,
              "A86: Block stays selected");
        size_t asks = 0;
        for (size_t at = out.find("value=\"ask\""); at != std::string::npos; at = out.find("value=\"ask\"", at + 1)) ++asks;
        CHECK(asks == 1, "A86: exactly the camera Ask is left");
        CHECK(gp::autoplay_without_ask("<p>none</p>") == "<p>none</p>", "A86: unrelated html unchanged");
    }
    // B91: which downloads "Open" will start, and which notification keys are ours
    CHECK(gp::download_openable("report.pdf") && gp::download_openable("archive") && gp::download_openable("photo.JPG"), "B91: ordinary files open");
    CHECK(!gp::download_openable("run.sh") && !gp::download_openable("SETUP.EXE") && !gp::download_openable("app.AppImage") && !gp::download_openable("x.desktop"),
          "B91: programs and scripts do not open");
    CHECK(gp::notice_action_kind("open") == 1 && gp::notice_action_kind("folder") == 2, "B91: our two action keys");
    CHECK(gp::notice_action_kind("default") == 0 && gp::notice_action_kind("") == 0 && gp::notice_action_kind("OPEN") == 0 && gp::notice_action_kind("rm -rf") == 0,
          "B91: any other key is ignored");
    // A48: the privacy panel rows
    {
        const std::vector<std::pair<std::string, int>> top = {{"ads.example", 12}, {"t.example", 1}, {"", 5}, {"x.example", 0}, {"y.example", 3}, {"z.example", 2}};
        const auto rows = gp::top_blocked_rows(top, 3);
        CHECK(rows.size() == 3 && rows[0] == "ads.example \xE2\x80\x94 12 blocks" && rows[1] == "t.example \xE2\x80\x94 1 block" && rows[2] == "y.example \xE2\x80\x94 3 blocks",
              "A48: three rows, singular and plural, empty host and zero count skipped");
        CHECK(gp::top_blocked_rows({}, 3).empty(), "A48: no rows when nothing was blocked");
        CHECK(gp::top_blocked_rows({{"a\nb.example", 2}}, 3)[0].find('\n') == std::string::npos, "A48: a host is one line");
    }
    // A59: the autosave the menu entry reads. Newest first, and clearing removes every file.
    {
        const fs::path dir = test_tmp_path("gaps-autosave");
        const std::string d = dir.string();
        CHECK(!last_autosave(d).has_value(), "A59: no autosave in an empty directory (entry not shown)");
        CHECK(autosave_session(d, {{"https://one.example/", "One", false}}), "A59: first autosave written");
        CHECK(autosave_session(d, {{"https://two.example/", "Two", true}, {"https://three.example/", "Three", false}}), "A59: second autosave");
        const auto last = last_autosave(d);
        CHECK(last.has_value() && last->size() == 2 && (*last)[0].url == "https://two.example/" && (*last)[0].pinned, "A59: the newest autosave comes back");
        CHECK(clear_autosaves(d) && !last_autosave(d).has_value(), "A59: clearing data removes the autosaves");
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    return 0;
}

static int run_logic_b_tests() {
    if (run_logic_b_site_prefs_tests() != 0) return 1;
    if (run_logic_b_ua_preset_tests() != 0) return 1;
    if (run_logic_b_reader_hidden_tests() != 0) return 1;
    if (run_logic_b_keyword_tests() != 0) return 1;
    if (run_logic_b_form_keyword_tests() != 0) return 1;
    if (run_logic_b_sessions_tests() != 0) return 1;
    if (run_logic_b_autosave_tests() != 0) return 1;
    if (run_logic_b_find_counter_tests() != 0) return 1;
    if (run_logic_b_keys_tests() != 0) return 1;
    if (run_logic_b_wheel_markdown_tests() != 0) return 1;
    if (run_logic_b_chip_hover_tests() != 0) return 1;
    if (run_logic_b_gaps_tests() != 0) return 1;
    return 0;
}
