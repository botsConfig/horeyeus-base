// Tests for ideas unit "tools". Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/tools_pages.hpp"
#include "../src/ui_sugg.hpp"
#include "../src/ui_data.hpp"

static size_t tools_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int tools_test_source_view() {
    using namespace horeyeus;
    const std::string html = source_view_html("https://example.com/a?x=1&y=<b>", "<script>alert(1)</script>\nline two\r\n\nlast\n");
    CHECK(html.find("<script>alert(1)</script>") == std::string::npos, "source view must escape the page source");
    CHECK(html.find("&lt;script&gt;alert(1)&lt;/script&gt;") != std::string::npos, "source view shows the escaped source");
    CHECK(tools_count(html, "<tr>") == 4, "source view: one row per line, no row for the trailing newline");
    CHECK(html.find("data-n=\"4\"") != std::string::npos && html.find("data-n=\"5\"") == std::string::npos, "source view: line numbers 1-4");
    CHECK(html.find("<title>Source of https://example.com/a?x=1&amp;y=&lt;b&gt;</title>") != std::string::npos, "source view title");
    CHECK(html.find("Wrap lines") != std::string::npos && html.find("toggleWrap") != std::string::npos, "source view has a wrap toggle");
    CHECK(html.find("\r") == std::string::npos, "source view drops carriage returns");
    const std::string empty = source_view_html("u", "");
    CHECK(tools_count(empty, "<tr>") == 1, "empty source is one empty line");
    return 0;
}

static int tools_test_recently_closed() {
    using namespace horeyeus;
    const std::string empty = recently_closed_html("[]", 1000);
    CHECK(empty.find("No recently closed tabs") != std::string::npos, "recently closed: empty state");
    CHECK(empty.find("reopenClosed(this)\">Reopen") == std::string::npos, "recently closed: no Reopen button when empty");
    CHECK(recently_closed_html("not json", 1000).find("No recently closed tabs") != std::string::npos, "recently closed: bad json is empty");
    const std::string json = "[{\"title\":\"<img src=x onerror=alert(1)>\",\"url\":\"https://a.example/?q=\\\"&x\",\"closed_at\":700},"
                             "42,{\"title\":\"Second\",\"url\":\"https://b.example/\",\"closed_at\":990}]";
    const std::string html = recently_closed_html(json, 1000);
    CHECK(html.find("<img src=x") == std::string::npos, "recently closed: title is escaped");
    CHECK(html.find("&lt;img src=x onerror=alert(1)&gt;") != std::string::npos, "recently closed: escaped title shown");
    CHECK(html.find("q=&quot;&amp;x") != std::string::npos, "recently closed: url is escaped");
    CHECK(html.find("5 min ago") != std::string::npos, "recently closed: 300 s is 5 min ago");
    CHECK(html.find("just now") != std::string::npos, "recently closed: 10 s is just now");
    CHECK(html.find("data-index=\"0\"") != std::string::npos && html.find("data-index=\"2\"") != std::string::npos &&
          html.find("data-index=\"1\"") == std::string::npos, "recently closed: index is the position in the array");
    CHECK(html.find("post('reopen-closed:'+JSON.stringify({index:") != std::string::npos, "recently closed: posts reopen-closed with the index");
    CHECK(html.find("Closed tabs (2)") != std::string::npos, "recently closed: count skips invalid items");
    const std::string store = recently_closed_html("[{\"index\":7,\"url\":\"https://c.example/\",\"title\":\"C\",\"closed_at\":990},{\"index\":3,\"url\":\"https://d.example/\",\"title\":\"D\",\"closed_at\":900}]", 1000);
    CHECK(store.find("data-index=\"7\"") != std::string::npos && store.find("data-index=\"3\"") != std::string::npos &&
          store.find("data-index=\"0\"") == std::string::npos && store.find("data-index=\"1\"") == std::string::npos, "recently closed: the item's own index field is posted");
    return 0;
}

static int tools_test_page_info() {
    using namespace horeyeus;
    PageInfoData d;
    d.url = "https://evil.example/\"><script>alert(1)</script>";
    d.host = "evil.example\"'><b>";
    d.kind = page_facts::PageKind::Https;
    d.certificate.subject = "CN=<b>AES</b>";
    d.cookie_count = 3;
    d.tracker_count = 7;
    d.perms_json = "{\"camera\":\"allow\",\"microphone\":\"<i>x</i>\"}";
    std::string html = page_info_html(d);
    CHECK(html.find("evil.example/\"><script>") == std::string::npos, "page info: url is escaped");
    CHECK(html.find("&quot;&gt;&lt;script&gt;alert(1)&lt;/script&gt;") != std::string::npos, "page info: escaped url shown");
    CHECK(html.find("data-host=\"evil.example&quot;&#39;&gt;&lt;b&gt;\"") != std::string::npos, "page info: host attribute escaped");
    CHECK(html.find("<b>AES</b>") == std::string::npos && html.find("Certificate for &lt;b&gt;AES&lt;/b&gt;.") != std::string::npos, "page info: certificate name escaped");
    CHECK(html.find("<span class=\"pill ok\">Encrypted</span>") != std::string::npos, "page info: encrypted label");
    CHECK(html.find("Not secure") == std::string::npos, "page info: secure page has no insecure warning");
    CHECK(html.find("3 cookies") != std::string::npos, "page info: cookie count");
    CHECK(html.find("7 tracker addresses seen in this window since it was opened, on all pages together") != std::string::npos, "page info: tracker count");
    CHECK(html.find("Trackers blocked") == std::string::npos, "page info: trackers are not called blocked");
    CHECK(html.find("<i>x</i>") == std::string::npos, "page info: an unknown permission value is not written into the page");
    CHECK(html.find("href=\"perow://site-settings/?site=evil.example&quot;") != std::string::npos && html.find("Site settings</a>") != std::string::npos, "page info: site settings link");
    CHECK(html.find(">Delete data of this site</button>") != std::string::npos && html.find("post('clear-site-data:'+JSON.stringify({host:") != std::string::npos, "page info: delete data button posts the host");
    d.kind = page_facts::PageKind::Http;
    d.certificate = page_facts::Certificate();
    d.perms_json = "";
    d.cookie_count = 1;
    html = page_info_html(d);
    CHECK(html.find("<span class=\"pill danger\">Not secure</span>") != std::string::npos, "page info: insecure label");
    CHECK(html.find("Others on the network can read and change what you send and receive here.") != std::string::npos, "page info: insecure wording");
    CHECK(html.find(">Encrypted</span>") == std::string::npos, "page info: insecure page is not labelled encrypted");
    CHECK(html.find("1 cookie<") != std::string::npos, "page info: singular cookie");
    return 0;
}

static int tools_test_site_settings() {
    using namespace horeyeus;
    const std::string empty = site_settings_html("{}");
    CHECK(empty.find("No site has its own settings yet") != std::string::npos, "site settings: empty state text");
    CHECK(empty.find("id=\"no-sites\" hidden") == std::string::npos, "site settings: empty state visible when no sites");
    CHECK(tools_count(empty, "<details class=\"card site\" data-host=") == 0, "site settings: no cards when empty");
    const std::string json = "{\"a.example\":{\"zoom\":125,\"camera\":\"block\",\"location\":\"allow\",\"user_agent\":\"mobile\"},"
                             "\"<b>x.example\":{\"zoom\":1.5,\"popups\":\"bogus\"}}";
    const std::string html = site_settings_html(json);
    CHECK(tools_count(html, "<details class=\"card site\" data-host=") == 2, "site settings: one card per host");
    CHECK(html.find("<b>x.example") == std::string::npos && html.find("&lt;b&gt;x.example") != std::string::npos, "site settings: host escaped");
    CHECK(html.find("<option value=\"125\" selected>125%</option>") != std::string::npos, "site settings: zoom 125 selected");
    CHECK(html.find("<option value=\"150\" selected>150%</option>") != std::string::npos, "site settings: factor 1.5 read as 150%");
    CHECK(html.find("data-kind=\"camera\"") != std::string::npos && html.find("<option value=\"block\" selected>Block</option>") != std::string::npos, "site settings: camera blocked shown");
    CHECK(html.find("<option value=\"allow\" selected>Allow</option>") != std::string::npos, "site settings: location allowed shown");
    CHECK(html.find("data-kind=\"user_agent\"") == std::string::npos && html.find("<span class=\"muted\" style=\"word-break:break-all\">mobile</span>") != std::string::npos, "site settings: without presets the user agent is read-only text");
    CHECK(html.find("data-kind=\"microphone\"") != std::string::npos && html.find("data-kind=\"notifications\"") != std::string::npos &&
          html.find("data-kind=\"popups\"") != std::string::npos && html.find("data-kind=\"autoplay\"") != std::string::npos, "site settings: all kinds present");
    CHECK(html.find("post('site-pref-set:'+JSON.stringify({host:s.dataset.host,kind:s.dataset.kind,value:s.value}))") != std::string::npos, "site settings: posts site-pref-set");
    CHECK(html.find("post('site-pref-clear:'+JSON.stringify({host:") != std::string::npos && html.find(">Reset</button>") != std::string::npos, "site settings: reset posts site-pref-clear");
    const std::string arr = site_settings_html("[{\"host\":\"z.example\",\"autoplay\":\"block\"},{\"nohost\":1}]");
    CHECK(tools_count(arr, "<details class=\"card site\" data-host=") == 1 && arr.find("id=\"no-sites\" hidden") != std::string::npos, "site settings: array form");
    CHECK(html.find("Open in reader view") == std::string::npos && html.find("role=\"switch\" data-host=") == std::string::npos &&
          html.find("Show them again") == std::string::npos, "site settings: no reader switch or hidden line without the keys");

    // SitePrefs::to_json shape, with user-agent presets, reader view and hidden elements
    const std::vector<std::array<std::string, 3>> presets = {{"default", "Default", ""}, {"mobile", "Mobile <phone>", "Mozilla/5.0 (Android)"}};
    const std::string store =
        "[{\"host\":\"a.example\",\"zoom\":null,\"camera\":\"ask\",\"user_agent\":\"Mozilla/5.0 (Android)\",\"reader\":true,\"hidden\":3},"
        "{\"host\":\"b.example\",\"zoom\":110,\"user_agent\":\"\",\"reader\":false,\"hidden\":0},"
        "{\"host\":\"c.example\",\"user_agent\":\"Weird/1.0 <x>\",\"reader\":false,\"hidden\":0}]";
    const std::string pr = site_settings_html(store, presets);
    CHECK(tools_count(pr, "<details class=\"card site\" data-host=") == 3, "site settings: three cards from the store shape");
    CHECK(pr.find("<option value=\"mobile\" selected>Mobile &lt;phone&gt;</option>") != std::string::npos, "site settings: preset with the stored ua is selected");
    CHECK(tools_count(pr, "<option value=\"default\" selected>Default</option>") == 1, "site settings: empty ua selects the default preset");
    CHECK(pr.find("<option value=\"\" selected disabled>Custom</option>") != std::string::npos, "site settings: unknown ua shows a Custom entry");
    CHECK(tools_count(pr, "<option value=\"\" selected disabled>Custom</option>") == 1, "site settings: Custom only for the unmatched site");
    CHECK(pr.find("Weird/1.0") == std::string::npos, "site settings: the custom ua string is not echoed into the page");
    CHECK(tools_count(pr, "Open in reader view") == 3 && pr.find("<span>3 hidden elements") != std::string::npos, "site settings: reader and hidden controls");
    CHECK(tools_count(pr, "onchange=\"setReader(this)\" checked>") == 1 && tools_count(pr, "onchange=\"setReader(this)\">") == 2, "site settings: reader checkbox state");
    CHECK(pr.find("kind:'reader',value:c.checked?'1':'0'") != std::string::npos, "site settings: reader posts 1 or 0");
    CHECK(pr.find("3 hidden elements") != std::string::npos && tools_count(pr, "Show them again</button>") == 1, "site settings: hidden count and button only when above 0");
    CHECK(pr.find("kind:'hidden',value:'clear'") != std::string::npos, "site settings: hidden posts clear");
    // presets without a default entry get one
    const std::string nodef = site_settings_html("[{\"host\":\"d.example\",\"user_agent\":\"\"}]", std::vector<std::array<std::string, 3>>{{"m", "M", "UA-M"}});
    CHECK(nodef.find("<option value=\"default\" selected>Default</option>") != std::string::npos, "site settings: synthetic Default entry");
    return 0;
}

static int tools_test_clear_data() {
    using namespace horeyeus;
    const std::string html = clear_data_html();
    for (const char* item : {"history", "cookies", "cache", "downloads", "closed_tabs"}) {
        CHECK(html.find(std::string("type=\"checkbox\" name=\"item\" value=\"") + item + "\"") != std::string::npos, std::string("clear data: checkbox ") + item);
    }
    for (const char* r : {"hour", "day", "week", "all"}) {
        CHECK(html.find(std::string("type=\"radio\" name=\"range\" value=\"") + r + "\"") != std::string::npos, std::string("clear data: range ") + r);
    }
    CHECK(html.find("Last hour") != std::string::npos && html.find("Last 24 hours") != std::string::npos &&
          html.find("Last 7 days") != std::string::npos && html.find("All time") != std::string::npos, "clear data: range labels");
    CHECK(html.find("Cookies and site data") != std::string::npos && html.find("Download list") != std::string::npos, "clear data: item labels");
    CHECK(html.find("id=\"clear-btn\">Delete data from the last hour</button>") != std::string::npos, "clear data: the button says what it does and is ready");
    CHECK(html.find("b.disabled=items.length===0") != std::string::npos, "clear data: button enabled only with a ticked box");
    CHECK(html.find("post('clear-data:'+JSON.stringify({items:items,range:") != std::string::npos, "clear data: posts clear_data");
    CHECK(valid_clear_data_payload("{\"items\":[\"history\",\"cache\"],\"range\":\"day\"}"), "clear data: good payload accepted");
    CHECK(valid_clear_data_payload("{\"range\":\"all\",\"items\":[\"closed_tabs\",\"cookies\",\"downloads\"]}"), "clear data: key order does not matter");
    CHECK(!valid_clear_data_payload(""), "clear data: empty rejected");
    CHECK(!valid_clear_data_payload("[]"), "clear data: array rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[],\"range\":\"day\"}"), "clear data: no items rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\"]}"), "clear data: missing range rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\"],\"range\":\"year\"}"), "clear data: unknown range rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"passwords\"],\"range\":\"day\"}"), "clear data: unknown item rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\",\"history\"],\"range\":\"day\"}"), "clear data: repeated item rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\",3],\"range\":\"day\"}"), "clear data: non-string item rejected");
    CHECK(!valid_clear_data_payload("{\"items\":\"history\",\"range\":\"day\"}"), "clear data: items must be an array");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\"],\"range\":\"day\",\"extra\":1}"), "clear data: unknown key rejected");
    CHECK(!valid_clear_data_payload("{\"items\":[\"history\"],\"range\":7}"), "clear data: non-string range rejected");
    return 0;
}

static int tools_test_shortcuts_help() {
    using namespace horeyeus;
    const std::string json = "[{\"action\":\"New <tab>\",\"keys\":[\"Ctrl+T\",\"Ctrl+Shift+<\"]},"
                             "{\"label\":\"Find\",\"keys\":\"Ctrl+F\"},{\"action\":\"Unbound\",\"keys\":[]},5,{\"keys\":[\"x\"]}]";
    const std::string html = shortcuts_help_html(json);
    CHECK(tools_count(html, "<tr data-shortcut>") == 3, "shortcuts: one row per valid action");
    CHECK(html.find("New <tab>") == std::string::npos && html.find("New &lt;tab&gt;") != std::string::npos, "shortcuts: action escaped");
    CHECK(html.find(shortcut_kbd("Ctrl+T") + " " + shortcut_kbd("Ctrl+Shift+<")) != std::string::npos && html.find("<kbd><</kbd>") == std::string::npos,
          "shortcuts: keys escaped and listed");
    CHECK(html.find(shortcut_kbd("Ctrl+F")) != std::string::npos, "shortcuts: single string keys");
    CHECK(html.find("No shortcut</span>") != std::string::npos, "shortcuts: unbound action says so");
    CHECK(html.find("id=\"sc-q\"") != std::string::npos && html.find("filterShortcuts") != std::string::npos, "shortcuts: search box");
    CHECK(html.find("href=\"perow://settings/?tab=shortcuts\">Edit shortcuts</a>") != std::string::npos, "shortcuts: edit link");
    CHECK(html.find("3 shortcuts") != std::string::npos, "shortcuts: count");
    CHECK(shortcuts_help_html("[]").find("No shortcuts to show") != std::string::npos, "shortcuts: empty state");
    return 0;
}

static int tools_test_sessions() {
    using namespace horeyeus;
    const std::string dir = test_tmp_path("horeyeus_test_tools_sessions").string();
    const std::string empty = sessions_html({}, nullptr, dir);
    CHECK(empty.find("No saved sessions yet") != std::string::npos && empty.find("id=\"s-empty\" hidden") == std::string::npos, "sessions: empty state shown");
    CHECK(tools_count(empty, "data-session data-name=") == 0, "sessions: no rows when empty");
    CHECK(save_named_session(dir, "Work", {{"https://a.example/", "A", false}}) &&
          save_named_session(dir, "Trip", {{"https://b.example/", "B", false}}), "sessions: files written");
    const std::string html = sessions_html({"Work", "Trip", "<img src=x onerror=1>", "Q\"uote"}, nullptr, dir);
    CHECK(html.find("id=\"s-empty\" hidden") != std::string::npos, "sessions: empty state hidden with entries");
    CHECK(html.find("<div class=\"s-one\" data-session data-name=\"Work\"") != std::string::npos, "sessions: row for Work");
    CHECK(html.find("<img src=x") == std::string::npos && html.find("&lt;img src=x onerror=1&gt;") != std::string::npos, "sessions: name escaped");
    CHECK(html.find("data-name=\"Q&quot;uote\"") != std::string::npos, "sessions: attribute escaped");
    CHECK(tools_count(html, ">Open</button>") == 2, "sessions: Open per readable row (two of the four)");
    CHECK(html.find("Save current tabs as&hellip;") != std::string::npos && html.find(">Save</button>") != std::string::npos, "sessions: save field and button");
    CHECK(html.find("post('session-save:'+JSON.stringify({name:name}))") != std::string::npos, "sessions: posts session-save");
    CHECK(html.find("post('session-open:'+JSON.stringify({name:") != std::string::npos, "sessions: posts session-open");
    CHECK(html.find("post('session-delete:'+JSON.stringify({name:") != std::string::npos, "sessions: posts session-delete");
    CHECK(html.find("Yes, delete") != std::string::npos && html.find("confirm(") == std::string::npos, "sessions: in-page confirm row");
    return 0;
}

static int tools_test_cookies() {
    using namespace horeyeus;
    const std::string empty = cookies_html("[]");
    CHECK(empty.find("No cookies right now") != std::string::npos, "cookies: empty state");
    const std::string json =
        "[{\"domain\":\"a.example\",\"name\":\"sid\",\"expires\":1767225600,\"secure\":true,\"http_only\":true,\"same_site\":\"Lax\"},"
        "{\"domain\":\"a.example\",\"name\":\"<b>x\"},"
        "{\"domain\":\".b.example\\\"\",\"name\":\"t\",\"expires\":0},{\"name\":\"nodomain\"}]";
    const std::string html = cookies_html(json, nullptr, 1700000000);
    CHECK(tools_count(html, "<div class=\"ck\" data-site") == 2, "cookies: sites grouped");
    CHECK(tools_count(html, "<div class=\"row\" data-cookie") == 3, "cookies: one row per cookie");
    CHECK(html.find("a.example</span><span class=\"row-desc ck-n\">2 cookies<") != std::string::npos, "cookies: per-site count");
    CHECK(html.find("Valid until 1 January 2026") != std::string::npos && html.find("2026-01-01 00:00 UTC") != std::string::npos,
          "cookies: expiry date");
    CHECK(html.find("<td>Secure, HttpOnly, SameSite=Lax</td>") != std::string::npos, "cookies: flags");
    CHECK(html.find("Until you close this window") != std::string::npos, "cookies: session cookie");
    CHECK(html.find("<b>x") == std::string::npos && html.find("&lt;b&gt;x") != std::string::npos, "cookies: name escaped");
    CHECK(html.find("data-domain=\".b.example&quot;\"") != std::string::npos, "cookies: domain attribute escaped");
    CHECK(html.find("id=\"ck-q\"") != std::string::npos, "cookies: search box");
    CHECK(html.find("post('cookie-delete:'+JSON.stringify({domain:r.dataset.domain||s.dataset.domain,name:r.dataset.name}))") != std::string::npos, "cookies: posts per-cookie delete");
    CHECK(html.find("post('cookie-delete:'+JSON.stringify({domain:s.dataset.domain}))") != std::string::npos, "cookies: posts per-site delete");
    CHECK(html.find("Delete all cookies</button>") != std::string::npos && html.find(">Delete all</button>") != std::string::npos,
          "cookies: delete all with confirmation");
    // groups as cookies_to_json gives them, kept as given (also a site that appears twice and a group without cookies)
    const std::string grouped =
        "[{\"site\":\"z.example\",\"cookies\":[{\"domain\":\".z.example\",\"name\":\"a\",\"path\":\"/\",\"expires\":1767225600,\"secure\":true,\"httpOnly\":true}]},"
        "{\"site\":\"<m>.example\",\"cookies\":[{\"domain\":\"sub.<m>.example\",\"name\":\"b\",\"expires\":0,\"secure\":false,\"httpOnly\":false},"
        "{\"domain\":\"<m>.example\",\"name\":\"c\"}]},{\"site\":\"empty.example\",\"cookies\":[]}]";
    const std::string g = cookies_html(grouped, nullptr, 1700000000);
    CHECK(tools_count(g, "<div class=\"ck\" data-site") == 3, "cookies: grouped input keeps its groups");
    CHECK(g.find("data-domain=\"z.example\"") != std::string::npos && g.find("data-domain=\".z.example\"") != std::string::npos, "cookies: site and cookie domains");
    CHECK(g.find("z.example</span>") < g.find("&lt;m&gt;.example</span>"), "cookies: group order is kept");
    CHECK(g.find("<m>") == std::string::npos && g.find("data-domain=\"sub.&lt;m&gt;.example\"") != std::string::npos, "cookies: grouped values escaped, own domain on the row");
    CHECK(g.find("<td>Secure, HttpOnly</td>") != std::string::npos && g.find("<td>None</td>") != std::string::npos, "cookies: httpOnly flag read");
    CHECK(g.find(">3 websites</span>") != std::string::npos, "cookies: grouped totals");
    return 0;
}

static std::string tools_qr_text(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s.push_back(static_cast<char>(33 + (i * 37 + i / 3) % 90));
    return s;
}

// Reference matrices made with libqrencode (byte mode, level M) for the same text.
struct ToolsQrRef { const char* label; std::string text; int version; std::vector<std::string> rows; };
static std::vector<ToolsQrRef> tools_qr_refs() {
    std::vector<ToolsQrRef> v;
    v.push_back({"HELLO", "HELLO", 1, {
        "111111101001001111111",
        "100000101111001000001",
        "101110100010101011101",
        "101110101010101011101",
        "101110100001001011101",
        "100000100001101000001",
        "111111101010101111111",
        "000000001001100000000",
        "101101110101101001011",
        "011011010111111001100",
        "100010100101000000011",
        "101100010001001111010",
        "010111111000100100101",
        "000000001111001000101",
        "111111101001100100000",
        "100000101010000111110",
        "101110100000111111011",
        "101110101011001011110",
        "101110101100101100100",
        "100000100010010110001",
        "111111101010010100000",
    }});
    v.push_back({"https://prow", "https://prowseir.example/qr?x=1", 3, {
        "11111110101100011111101111111",
        "10000010101010110110101000001",
        "10111010000001110001001011101",
        "10111010101110001100101011101",
        "10111010001111000101001011101",
        "10000010001110100011101000001",
        "11111110101010101010101111111",
        "00000000111101100110000000000",
        "10110111001111101100001001011",
        "00011100101100011111101110001",
        "00000110101110110010000010110",
        "00010000100011110011010100001",
        "11111010000100001100000101100",
        "01010000110111000111001000111",
        "11010011110100100001011110111",
        "11001101001001010000000100010",
        "10011110010110000011010111010",
        "00010001110011000010100101110",
        "10111110101110000110111000100",
        "00110000000110011100010100100",
        "01010111001011011101111111100",
        "00000000100111110100100011111",
        "11111110100111001011101011010",
        "10000010110010001010100011010",
        "10111010001100111100111110101",
        "10111010111010110010010011010",
        "10111010101001000000110100101",
        "10000010011101011010110011010",
        "11111110101110111000101101010",
    }});
    v.push_back({"!Fk7/'Mr=c.S", tools_qr_text(50), 4, {
        "111111100010111111110010001111111",
        "100000101101101100111011101000001",
        "101110100101011011111000101011101",
        "101110100100111011101110101011101",
        "101110101011101010101001101011101",
        "100000100000000111011111001000001",
        "111111101010101010101010101111111",
        "000000000001011101110101100000000",
        "101010100110100001100101000010010",
        "111001001111110111000000101000000",
        "100110110000101000101000011110011",
        "101110011010011001110110000010000",
        "001100101100101010101110101000000",
        "000111001001101110111000101000110",
        "011010101110100110011010001011011",
        "011010010011110011001110111101000",
        "101100101110001100010110001010001",
        "100100011000000000101011101001101",
        "010101100100010001000010101101001",
        "111011010011111010000100100001011",
        "111110110011011000011001111011010",
        "000111011110010101010101100001111",
        "101011110101110000101000010110001",
        "011011010010011101101111000000011",
        "100110100101101011011000111110101",
        "000000001101111011111011100010011",
        "111111100011111010100001101011011",
        "100000100011001001111111100010000",
        "101110101110111010100100111111100",
        "101110100010110111100010100110101",
        "101110101000101111000110100011001",
        "100000100000010011100101100100010",
        "111111101001000110001110100101011",
    }});
    v.push_back({"!Fk7/'Mr=c.S", tools_qr_text(110), 7, {
        "111111100010101011101010001010111100101111111",
        "100000101010000110101101110000010001001000001",
        "101110101011101011010001100111111101001011101",
        "101110101000010110111000111111011101101011101",
        "101110100100110011011111100111111011101011101",
        "100000100110011111001000110111100100001000001",
        "111111101010101010101010101010101010101111111",
        "000000001110111000011000100110001111000000000",
        "100000101010010001011111100001000000011001110",
        "011010001000010110101001101101110110101011001",
        "110111101111001100010100111111111111101010010",
        "110011011001001010100101100000011000011110110",
        "010011110110101101101011100001111010000110011",
        "100010010111100010000111000011100100110110110",
        "001010101100011000011110101010111001111111110",
        "100101010011000101011101111100001111101010110",
        "111001110111100111101101011101110101011000011",
        "110010000100101001011100100010110100110111101",
        "001101101011110000010000110010010111010010101",
        "001000010000110011000101111111010000110001100",
        "001111111010101001111111101101110000111111011",
        "111010001111111100011000110100111010100011100",
        "110010101010000010101010100100011011101010010",
        "100110001011001011111000101000110000100011110",
        "101011111011011001101111100011101000111111010",
        "001111000110110101110000010101101001001100001",
        "000011110101100011101111101001001110010111100",
        "010011000111011011110001110010100110011001100",
        "011011111110101110000100111101010110010001111",
        "111100001111100000001111010001111001111101001",
        "100101111101100100101001101011001101101000111",
        "111011001001101111111101000011111011000101100",
        "111001101011010100110100001001110000110111110",
        "010110011100011000000001011111110110111110010",
        "000010111110110000001100000101100110010000000",
        "011110000011101010100101100110001111000101110",
        "100110110000001101001111101011111011111111111",
        "000000001010110010011000100101101101100010000",
        "111111100010100011001010110010100110101011010",
        "100000100101100111111000101001110101100010110",
        "101110100010010001001111110101100111111111000",
        "101110100110111010110001000011111100001111001",
        "101110100000111010101010110101100011111010001",
        "100000100100111011001001010110000001000010100",
        "111111101111000111010111100101110000011100010",
    }});
    v.push_back({"!Fk7/'Mr=c.S", tools_qr_text(150), 8, {
        "1111111001110100111001000100011100010100101111111",
        "1000001000110100001110110110101000110111101000001",
        "1011101010001101010011111001101110000001101011101",
        "1011101011110001111100011110011000011001001011101",
        "1011101011110001001001111110001110010100001011101",
        "1000001011010000101101100010100010010010001000001",
        "1111111010101010101010101010101010101010101111111",
        "0000000010010100001000100010100001110111000000000",
        "1011111000101101100011111110010100011101001111100",
        "1111010001001001011101000101111010001100011101010",
        "0101101011011100011010110101010101011110100001001",
        "0010100001101110110010001100111010010011011100011",
        "0011001011100010100001111111000101001000110100111",
        "0100110110101000100111001100111111011101011101001",
        "0000111101011011101010100000011011100100001001011",
        "1011010111111111111110011001011010001010110011011",
        "0101101100100000101000111010000001011001001101101",
        "1000010001000111001101110000111101011100001110000",
        "1100001100100101000100001010000100100011010101111",
        "0010010010000101101100000000110011110111111010010",
        "0110111110111010001100011011001101101011110001100",
        "1000100110000101110100011000011101010100001001011",
        "1010111110001001100011111111011101101100111110011",
        "1010100011110000111011100010001010011001100010010",
        "0100101011010011011111101010011000011110101010000",
        "0010100010110110110100100010001110010000100010000",
        "1010111111010101100111111110110011110111111110011",
        "1110000001010110010110000111100110100110000110001",
        "1110101100011001111001000010010000111101111001001",
        "1101010011001000011001101001101000001000110101100",
        "1001011000111101110100010001000000011011001010101",
        "1000110111000110011010101011100100100110110100000",
        "0111001010010001111011010001010100101101110110011",
        "0010110111111000011001111111001000000000111001110",
        "0010111011111000101101110100110001110111011010101",
        "0111110000000111010010001010101000010000010101010",
        "1010011001011101000110110110011100011111111000110",
        "0010100111100000101001101101011010000101110100000",
        "0100011111110111111110001100110011010110111101101",
        "0111000010101100110110000101110101100110011001010",
        "1110001100000001011001111111001101101011111111110",
        "0000000010111000100101100010011101010101100011001",
        "1111111000010110001010101011000100101010101010011",
        "1000001011011000010011100011011110001011100010011",
        "1011101011110101000010111110010100011101111111111",
        "1011101011101111011101101110111110011100001101011",
        "1011101011111100111000011100001010100000000100000",
        "1000001001001111011101010100011110011011111110001",
        "1111111011010000111100001010010000011101001100111",
    }});
    v.push_back({"!Fk7/'Mr=c.S", tools_qr_text(213), 10, {
        "111111101001000110111010110001110101100111110011001111111",
        "100000101010100011100110001101100011110010011101001000001",
        "101110100010010110100101100010111001110011011011001011101",
        "101110101111111110111100111000010010100001010001001011101",
        "101110100000011010111010001111110101001100001001001011101",
        "100000100000100101000010111000110100101000000110001000001",
        "111111101010101010101010101010101010101010101010101111111",
        "000000001000100011001001011000110111001101000110000000000",
        "101101110100101100010111001111100011000110100110101001011",
        "011100010111101000001011101111110001000000101001100000001",
        "010000111010110001001100001010001010000110110011110101011",
        "011100010010100111000110010010111011110000001101000101001",
        "000101101101011000100101101001000110111001010011001101110",
        "100011010011011000111000000000001100011001011100001111100",
        "000110110001001111110101100111010000001100101111011011010",
        "110111000100010100000000010001111100110010001111111101110",
        "111100110010110100100000000100101110001100001011101101011",
        "000111011100111110111011001101001111000100001110010011001",
        "001111100100101000100101111100111001101111001101001111110",
        "100011011111111110010011111011101100011011110011010100010",
        "000010111110001111101010101110000111000111110101100110001",
        "000011000011111101001001100000111000110000101100110010101",
        "001110110101001100001011011000101000011101100111110100001",
        "111110011100110011001000100101110010111101110100001111011",
        "010101111110101000011110001000010101111000110001011000111",
        "100010010100011101010111001001010000111110011001011100110",
        "011011111001011101001111101111100100011011111000111110010",
        "101110001011110000010111101000110101011111011100100010110",
        "011110101000111100010000101010111100011000001110101010110",
        "110110001001101110001100001000110011000001001011100011110",
        "000011111010111001011101101111111110110100000110111111110",
        "001001010101011010101010000000100100100110101101100001011",
        "100110111000110110101100100001100101010011100010110000110",
        "110100001100011100000110101101011101010001111000100001010",
        "000100100110000111001100100111000111101000011111111110110",
        "010001000001010101101101100100111000111011000110100101010",
        "011000110101111000100101011110110000110001110000000011000",
        "011001000011010111100101000000011001101100000100111101001",
        "100000101001100001100010100111011000101111000001000000000",
        "111010011111111101010011001111001111001101101001000011101",
        "000001110101100010001101000111001011010101111111011011100",
        "110100001010100111001111011010110111010111000111101011000",
        "100110111111000001110101001011101110001110110001010000010",
        "001111010000011101001101001101110011001101010010101110011",
        "101001101110010010110101001010000101000111000010110100111",
        "100010000101100001000011100001001001000110111000011101101",
        "101001111100000010001110011010001010000110101000001110111",
        "111110011100001110101010011111011101010000001101101001001",
        "000000110111100100001110011111100001101001010110111111110",
        "000000001110001011110100011000111101011101011100100011100",
        "111111101010110100101110001010110111101100101111101011010",
        "100000101001101011001100101000111100100011101111100011101",
        "101110100111000111001100001111101110010101001101111111011",
        "101110101111100111010101011110101110100101010110100101010",
        "101110101111100001000110001001111001101111011100100100100",
        "100000100011010111010001111110001100011011110010001101001",
        "111111101110110001111110100001000011000010110101011111100",
    }});
    return v;
}

static int tools_test_qr() {
    using namespace horeyeus;
    namespace q = qr_detail;
    // format information for level M, masks 0-7 (ISO/IEC 18004 table C.1)
    const unsigned fmt[8] = {0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0};
    for (int m = 0; m < 8; ++m) CHECK(q::format_bits(m) == fmt[m], "qr: format bits for mask " + std::to_string(m));
    // version information (table D.1)
    CHECK(q::version_bits(7) == 0x07C94 && q::version_bits(8) == 0x085BC && q::version_bits(9) == 0x09A99 && q::version_bits(10) == 0x0A4D3, "qr: version bits 7-10");
    // version selection by byte length at level M
    const int caps[10] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};
    for (int v = 1; v <= 10; ++v) {
        CHECK(q::byte_capacity(v) == caps[v - 1], "qr: capacity of version " + std::to_string(v));
        CHECK(q::version_for_length(static_cast<size_t>(caps[v - 1])) == v, "qr: longest text of version " + std::to_string(v));
        if (v < 10) CHECK(q::version_for_length(static_cast<size_t>(caps[v - 1]) + 1) == v + 1, "qr: one byte more moves to the next version");
    }
    CHECK(q::version_for_length(214) == 0 && qr_svg(std::string(214, 'a')).empty(), "qr: too long text gives no code");
    CHECK(qr_svg("").empty(), "qr: empty text gives no code");
    // Reed-Solomon: the "HELLO WORLD" 1-M example (data codewords, then ten check bytes)
    const std::vector<unsigned char> hello = {32, 91, 11, 120, 209, 114, 220, 77, 67, 64, 236, 17, 236, 17, 236, 17};
    const std::vector<unsigned char> hello_ec = {196, 35, 39, 119, 235, 215, 231, 226, 93, 23};
    CHECK(q::rs_remainder(hello, 10) == hello_ec, "qr: Reed-Solomon check bytes of the HELLO WORLD example");
    // the whole module matrix against libqrencode for six texts (versions 1, 3, 4, 7, 8, 10; blocks of equal and unequal size)
    for (const auto& ref : tools_qr_refs()) {
        int ver = 0, mask = 0;
        const auto m = qr_matrix(ref.text, &ver, &mask);
        CHECK(ver == ref.version, std::string("qr: version of ") + ref.label);
        CHECK(m.size() == ref.rows.size(), std::string("qr: size of ") + ref.label);
        bool same = true;
        for (size_t y = 0; y < m.size() && same; ++y)
            for (size_t x = 0; x < m.size(); ++x)
                if ((ref.rows[y][x] == '1') != m[y][x]) { same = false; break; }
        CHECK(same, std::string("qr: module matrix equals the reference for ") + ref.label + " (version " + std::to_string(ver) + ", mask " + std::to_string(mask) + ")");
    }
    // function patterns: finder corners, timing, dark module
    const auto m1 = qr_matrix("HELLO");
    CHECK(m1.size() == 21 && m1[0][0] && m1[0][6] && !m1[1][1] && m1[2][2] && m1[0][20] && m1[20][0] && m1[13][8], "qr: finder patterns and the dark module");
    // svg
    const std::string svg = qr_svg("HELLO");
    CHECK(svg.rfind("<svg ", 0) == 0 && svg.find("viewBox=\"0 0 29 29\"") != std::string::npos && svg.find("<path") != std::string::npos && svg.find("</svg>") != std::string::npos, "qr: svg shape and quiet zone");
    CHECK(svg.find("<script") == std::string::npos, "qr: svg has no script");
    return 0;
}

static int tools_test_privacy_report() {
    using namespace horeyeus;
    const std::string empty = privacy_report_html("{\"blocked_total\":0,\"top_blocked\":[],\"cookie_sites\":0,\"cookies_total\":0}");
    CHECK(empty.find("Nothing has been blocked yet this session.") != std::string::npos, "privacy report: empty state");
    CHECK(privacy_report_html("garbage").find("Nothing has been blocked yet this session.") != std::string::npos, "privacy report: bad json is the empty state");
    const std::string json = "{\"blocked_total\":42,\"top_blocked\":[[\"track.example\",30],[\"<b>ads.example\",12],{\"domain\":\"obj.example\",\"count\":2},5],\"cookie_sites\":4,\"cookies_total\":17}";
    const std::string html = privacy_report_html(json);
    CHECK(html.find("Nothing has been blocked") == std::string::npos, "privacy report: no empty state with data");
    CHECK(html.find(">42</strong>") != std::string::npos, "privacy report: blocked total");
    CHECK(html.find("<tr><td style=\"word-break:break-all\">track.example</td><td>30</td></tr>") != std::string::npos, "privacy report: top domain row");
    CHECK(html.find("<b>ads.example") == std::string::npos && html.find("&lt;b&gt;ads.example</td><td>12</td>") != std::string::npos, "privacy report: domain escaped");
    CHECK(html.find("obj.example</td><td>2</td>") != std::string::npos, "privacy report: object entries accepted");
    CHECK(tools_count(html, "<tr><td") == 3, "privacy report: invalid entries skipped");
    CHECK(html.find("17 cookies from 4 sites") != std::string::npos, "privacy report: cookie summary");
    CHECK(html.find("href=\"perow://site-settings\"") != std::string::npos && html.find("href=\"perow://cookies\"") != std::string::npos &&
          html.find("href=\"perow://clear-data\"") != std::string::npos, "privacy report: links");

    const std::vector<std::pair<std::string, int>> top = {{"track.example", 3}};
    const std::string full = ui_data::privacy_report_json(top, 1, 2, 3);
    const std::string cookies = ui_data::privacy_report_json(top, 1, 2, 3, true);
    CHECK(full == ui_data::privacy_report_json(top, 1, 2, 3, false) && full.find("cookies_only") == std::string::npos &&
          cookies.find(",\"cookies_only\":true}") != std::string::npos, "privacy report: cookies_only only when set");
    const std::string blocked_page = privacy_report_html(full);
    CHECK(blocked_page.find("<h2>Trackers blocked this session</h2>") != std::string::npos &&
          blocked_page.find("<span class=\"muted\">blocked</span></p>") != std::string::npos &&
          blocked_page.find("<th>Domain</th><th>Blocked</th>") != std::string::npos &&
          blocked_page.find("were not blocked") == std::string::npos, "privacy report: the words with a filter list");
    const std::string cookie_page = privacy_report_html(cookies);
    CHECK(cookie_page.find("<h2>Trackers kept from storing cookies this session</h2>") != std::string::npos &&
          cookie_page.find("<span class=\"muted\">kept from storing cookies</span></p>") != std::string::npos &&
          cookie_page.find("<th>Domain</th><th>Times seen</th>") != std::string::npos &&
          cookie_page.find("<p>Their requests were not blocked. A filter list in Settings, Privacy and security, blocks those too.</p>") !=
              std::string::npos, "privacy report: the words for cookie blocking only");
    const std::string cookie_empty = privacy_report_html(ui_data::privacy_report_json({}, 0, 0, 0, true));
    CHECK(cookie_empty.find("Nothing has been kept from storing cookies yet this session.") != std::string::npos &&
          cookie_empty.find("were not blocked") == std::string::npos, "privacy report: empty with cookie blocking only");
    return 0;
}

// [sugg] address-bar suggestion wiring: pure rules in src/ui_sugg.hpp.
static int tools_test_sugg_inline() {
    using namespace horeyeus;
    const std::vector<std::pair<std::string, int>> visits = {{"https://github.com/a", 3}, {"https://www.gitlab.com/", 1}, {"https://example.org/", 5}};
    CHECK(sugg_is_typing_append("gi", "git"), "typing one character at the end is typing");
    CHECK(sugg_is_typing_append("", "g"), "the first character is typing");
    CHECK(!sugg_is_typing_append("git", "gi"), "deleting is not typing");
    CHECK(!sugg_is_typing_append("github.com/", "git"), "deleting a selected completion is not typing");
    CHECK(!sugg_is_typing_append("gi", "github"), "a paste is not typing");
    CHECK(!sugg_is_typing_append("git", "git"), "no change is not typing");
    CHECK(!sugg_is_typing_append("ab", "xab"), "an edit at the start is not typing");
    CHECK(sugg_is_typing_append("caf", "caf\xC3\xA9"), "one non-ASCII character is one typed character");
    CHECK(sugg_codepoints("caf\xC3\xA9") == 4, "code points are counted, not bytes");
    CHECK(sugg_inline_tail("gi", "git", false, false, true, false, visits) == "hub.com/", "typing 'git' completes the visited host");
    CHECK(sugg_inline_tail("ww", "www", false, false, true, false, visits).empty(), "'www' alone completes nothing");
    CHECK(sugg_inline_tail("www.gi", "www.git", false, false, true, false, visits) == "hub.com/" ||
          sugg_inline_tail("www.gi", "www.git", false, false, true, false, visits) == "lab.com/", "a typed www. stays");
    CHECK(sugg_inline_tail("Gi", "GiT", false, false, true, false, visits) == "hub.com/", "typed letters keep their case; only the tail is added");
    CHECK(sugg_inline_tail("gi", "git", true, false, true, false, visits).empty(), "never in a Tor or isolated tab");
    CHECK(sugg_inline_tail("gi", "git", false, true, true, false, visits).empty(), "never while Tor mode covers the whole browser");
    CHECK(sugg_inline_tail("gi", "git", false, false, false, false, visits).empty(), "never when the cursor is not at the end");
    CHECK(sugg_inline_tail("gi", "git", false, false, true, true, visits).empty(), "never over an existing selection");
    CHECK(sugg_inline_tail("github.com/", "git", false, false, true, false, visits).empty(), "never right after a deletion");
    CHECK(sugg_inline_tail("gi", "github", false, false, true, false, visits).empty(), "never after a paste");
    CHECK(sugg_inline_tail("gi", "git", false, false, true, false, {}).empty(), "no history, no completion");
    CHECK(sugg_inline_tail("do", "doc", false, false, true, false, visits).empty(), "no visited host starts with the text");
    CHECK(sugg_completion_tail("git", "github.com/") == "hub.com/" && sugg_completion_tail("git", "git").empty() &&
          sugg_completion_tail("git", "gxthub.com/").empty(), "completion tail rules");
    const auto counts = sugg_visit_counts({"https://a.org/", "https://b.org/", "https://a.org/", "", "https://a.org/"});
    CHECK(counts.size() == 2 && counts[0].first == "https://a.org/" && counts[0].second == 3 && counts[1].second == 1, "visit counts per address, first-seen order");
    return 0;
}

static int tools_test_sugg_switch_and_hints() {
    using namespace horeyeus;
    const std::vector<std::string> vals = {"https://www.Example.com/a#frag", "https://other.org/", "https://example.com/a", "github rust"};
    const std::vector<bool> ok = {true, true, false, false};
    const auto marks = sugg_switch_rows(vals, ok, {"http://example.com/a/", "about:blank"});
    CHECK(marks.size() == 4 && marks[0] && !marks[1] && !marks[2] && !marks[3], "switch-to-tab marks only eligible rows whose page is open");
    CHECK(!sugg_switch_rows(vals, ok, {})[0], "no open tabs, no marks");
    UserConfig cfg;
    const std::string word_search = cfg.search_url_for(url_encode("router"));
    CHECK(sugg_intranet_offer("router", word_search, word_search) == std::optional<std::string>("http://router/"), "a single word that was searched is offered as an intranet name");
    CHECK(sugg_intranet_offer("  router ", word_search, word_search).has_value(), "the offer ignores surrounding spaces");
    CHECK(!sugg_intranet_offer("router", "https://router.example/", word_search).has_value(), "no offer when the input did not become the search");
    CHECK(!sugg_intranet_offer("two words", cfg.search_url_for(url_encode("two words")), cfg.search_url_for(url_encode("two words"))).has_value(), "no offer for several words");
    CHECK(!sugg_intranet_offer("Router", cfg.search_url_for(url_encode("Router")), cfg.search_url_for(url_encode("Router"))).has_value(), "no offer for a capitalised word");
    CHECK(normalize_browser_input("router/", cfg) == "http://router/", "typing the offered name with a slash opens the intranet address");
    CHECK(clean_pasted_input("  hello world \n") == "hello world", "paste and go trims the clipboard text");
    CHECK(clean_pasted_input("see https://example.org/x for more") == "https://example.org/x", "paste and go takes the first address of a longer text");
    CHECK(clean_pasted_input("  \n ").empty(), "paste and go of blank text does nothing");
    const long long t0 = 1000;
    CHECK(sugg_typed_for_error("https://nosuch.invalid/", "https://nosuch.invalid", " nosuch.invalid ", t0 + 5, t0) == "nosuch.invalid", "error page: the typed text, trimmed, trailing slash ignored");
    CHECK(sugg_typed_for_error("https://other.org/", "https://nosuch.invalid", "nosuch.invalid", t0 + 5, t0).empty(), "error page: another address shows no search link");
    CHECK(sugg_typed_for_error("https://nosuch.invalid/", "https://nosuch.invalid", "nosuch.invalid", t0 + 4000, t0).empty(), "error page: an old typed text is forgotten");
    CHECK(sugg_typed_for_error("", "", "x", t0, t0).empty(), "error page: nothing without an address");
    const std::string long_typed(300, 'a');
    CHECK(sugg_typed_for_error("https://a/", "https://a/", long_typed, t0, t0).size() == 200, "error page: typed text is capped");
    const std::string cut = sugg_typed_for_error("https://a/", "https://a/", std::string(199, 'a') + "\xC3\xA9\xC3\xA9", t0, t0);
    CHECK(cut.size() == 199, "error page: the cap never cuts a UTF-8 character");
    return 0;
}

static int tools_test_sugg_bookmark_keyword_message() {
    using namespace horeyeus;
    const auto* m = page_messages::find("bookmark-keyword:");
    CHECK(m && (m->ports & page_messages::kLinux), "bookmark-keyword: is accepted from the page and handled on Linux");
    CHECK(page_messages::find("bookmark-keyword") == nullptr, "no bare bookmark-keyword entry");
    return 0;
}

static int tools_test_sugg_download_name() {
    using namespace horeyeus;
    const std::filesystem::path dir = test_tmp_path("sugg-dl-test");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    const auto name_of = [&](const std::string& s) { return UserConfig::path_to_utf8(sugg_safe_download_path(dir, s).filename()); };
    CHECK(name_of("\xD0\x9E\xD1\x82\xD1\x87\xD1\x91\xD1\x82 2026.pdf") == "\xD0\x9E\xD1\x82\xD1\x87\xD1\x91\xD1\x82 2026.pdf", "a Cyrillic name with a space survives");
    CHECK(name_of("../../x") == "x", "path parts are dropped");
    CHECK(name_of("..\\..\\evil.exe") == "evil.exe", "backslash path parts are dropped");
    CHECK(name_of("CON.txt") == "_CON.txt" && name_of("nul") == "_nul" && name_of("com1.log") == "_com1.log", "device names are made safe");
    CHECK(name_of(std::string("a\x01" "b\x7f" "c.txt")) == "abc.txt", "control characters are removed");
    CHECK(name_of("a<b>:c|d.txt") == "a_b__c_d.txt", "characters Windows forbids become underscores");
    CHECK(name_of("") == "perow-download.bin" && name_of("...") == "download", "empty and dot-only names get a fallback");
    CHECK(name_of(std::string(300, 'z') + ".pdf").size() <= 200 && name_of(std::string(300, 'z') + ".pdf").find(".pdf") != std::string::npos, "long names are cut but keep the extension");
    std::filesystem::create_directories(dir, ec);
    { std::ofstream(dir / "a.txt") << "x"; }
    CHECK(name_of("a.txt") == "a-1.txt", "an existing file gets name-1.ext");
    std::filesystem::remove_all(dir, ec);
    return 0;
}

static int run_tools_tests() {
    if (int r = tools_test_source_view()) return r;
    if (int r = tools_test_recently_closed()) return r;
    if (int r = tools_test_page_info()) return r;
    if (int r = tools_test_site_settings()) return r;
    if (int r = tools_test_clear_data()) return r;
    if (int r = tools_test_shortcuts_help()) return r;
    if (int r = tools_test_sessions()) return r;
    if (int r = tools_test_cookies()) return r;
    if (int r = tools_test_qr()) return r;
    if (int r = tools_test_privacy_report()) return r;
    if (int r = tools_test_sugg_inline()) return r;
    if (int r = tools_test_sugg_switch_and_hints()) return r;
    if (int r = tools_test_sugg_download_name()) return r;
    if (int r = tools_test_sugg_bookmark_keyword_message()) return r;
    return 0;
}
