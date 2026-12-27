// Tests for item 12: the page "Cookies" in plain words. Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/tools_pages.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"

#include <algorithm>
#include <string>
#include <vector>

static bool b3_12_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static size_t b3_12_count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

static int b3_12_test_texts() {
    namespace ck = horeyeus::cookies_page;
    const long long now = 1798718400;  // 31 December 2026, 12:00 UTC
    CHECK(ck::valid_text(0, now) == "Until you close this window", "b3-12: no end date");
    CHECK(ck::valid_text(now - 86400, now) == "Ended" && ck::valid_text(now, now) == "Ended", "b3-12: a date in the past");
    CHECK(ck::valid_text(now + 3600, now) == "Valid until 31 December 2026", "b3-12: later today");
    CHECK(ck::valid_text(1798761600, now) == "Valid until 1 January 2027", "b3-12: the date in words");
    CHECK(ck::valid_text(1835395200, now) == "Valid until 29 February 2028", "b3-12: leap day");
    CHECK(ck::valid_text(ck::kLastExpiry, now) == "Valid until 31 December 9999", "b3-12: the last date");

    ck::Cookie c;
    CHECK(ck::flags_text(c) == "None", "b3-12: no flags");
    c.secure = c.http_only = true;
    c.same_site = "Lax";
    CHECK(ck::flags_text(c) == "Secure, HttpOnly, SameSite=Lax", "b3-12: all flags");

    CHECK(ck::deleted_text(1, "example.org") == "Deleted 1 cookie of example.org. You are signed out there.", "b3-12: one cookie");
    CHECK(ck::deleted_text(12, "example.org") == "Deleted 12 cookies of example.org. You are signed out there.", "b3-12: twelve");
    CHECK(ck::ask_text(1) == "Delete the cookies of this website? You will be signed out there.", "b3-12: ask about one");
    CHECK(ck::ask_text(12) == "Delete the cookies of all 12 websites? You will be signed out everywhere.", "b3-12: ask about all");
    CHECK(ck::shown_site("user:pw@evil.example") == "evil.example" && ck::shown_site("a.example") == "a.example",
          "b3-12: no user name or password in a website's name");
    return 0;
}

static int b3_12_test_read() {
    namespace ck = horeyeus::cookies_page;
    const auto flat = ck::read("[{\"domain\":\"a.example\",\"name\":\"x\",\"expires\":5},{\"domain\":\"b.example\",\"name\":\"y\"},"
                               "{\"domain\":\"a.example\",\"name\":\"z\",\"expires\":1e300},{\"domain\":\"\",\"name\":\"n\"}]");
    CHECK(flat.size() == 2 && flat[0].key == "a.example" && flat[0].cookies.size() == 2 && flat[1].cookies.size() == 1,
          "b3-12: a flat list is grouped by domain");
    CHECK(flat[0].cookies[0].expires == 5 && flat[0].cookies[1].expires == ck::kLastExpiry, "b3-12: end dates, clamped");
    const auto grouped = ck::read("[{\"site\":\"a.example\",\"cookies\":[{\"name\":\"x\"}]},{\"site\":\"a.example\",\"cookies\":[]},"
                                  "{\"site\":\"\",\"cookies\":[{\"name\":\"y\"}]}]");
    CHECK(grouped.size() == 2 && grouped[0].cookies.size() == 1 && grouped[1].cookies.empty(),
          "b3-12: groups stay as given, a website without a name is left out");
    CHECK(ck::read("[{\"domain\":").empty() && ck::read("").empty() && ck::read("{}").empty(), "b3-12: broken JSON");
    return 0;
}

static int b3_12_test_page() {
    using horeyeus::cookies_html;
    const long long now = 1700000000;
    const std::string one = cookies_html(
        "[{\"site\":\"example.org\",\"cookies\":[{\"domain\":\"example.org\",\"name\":\"session\",\"value\":\"SECRETvalue123\","
        "\"expires\":1798761600}]}]", nullptr, now);
    CHECK(!b3_12_has(one, "SECRETvalue123"), "b3-12: a cookie value is nowhere in the page");
    CHECK(b3_12_has(one, ">1 website</span>") && b3_12_has(one, ">1 cookie</span>"), "b3-12: counts for one");
    CHECK(b3_12_has(one, "Delete the cookies of this website? You will be signed out there."), "b3-12: the question for one");
    CHECK(b3_12_has(one, "Valid until 1 January 2027"), "b3-12: the line of a cookie");
    CHECK(b3_12_has(one, "aria-label=\"Delete the cookie session of example.org\"") &&
          b3_12_has(one, "aria-label=\"Show the cookies of example.org\"") &&
          b3_12_has(one, "aria-label=\"Delete the cookies of example.org\""), "b3-12: the buttons say what they are for");
    CHECK(b3_12_has(one, "data-done=\"Deleted 1 cookie of example.org. You are signed out there.\""), "b3-12: the line to show");
    CHECK(!b3_12_has(one, "<summary><span>") && b3_12_has(one, "<summary>Technical details</summary>"),
          "b3-12: no button inside a summary");

    const std::string two = cookies_html(
        "[{\"site\":\"a.example\",\"cookies\":[{\"name\":\"\",\"value\":\"SECRETvalue456\"}]},"
        "{\"site\":\"\\\"><img src=x>\",\"cookies\":[{\"name\":\"'</script><i>\",\"domain\":\"\"}]}]", nullptr, now);
    CHECK(!b3_12_has(two, "SECRETvalue456"), "b3-12: no value of a nameless cookie");
    CHECK(b3_12_has(two, ">2 websites</span>") && b3_12_has(two, "Delete the cookies of all 2 websites?"), "b3-12: counts for two");
    CHECK(b3_12_has(two, "(no name)"), "b3-12: a cookie without a name");
    CHECK(!b3_12_has(two, "<img src=x>") && !b3_12_has(two, "</script><i>"), "b3-12: names are escaped");
    CHECK(b3_12_has(two, "id=\"ck-empty\" hidden") && !b3_12_has(two, "id=\"ck-end\" hidden"), "b3-12: list shown");

    const std::string none = cookies_html("[]", nullptr, now);
    CHECK(b3_12_has(none, "No cookies right now") && b3_12_has(none, "href=\"perow://settings/?tab=privacy#stay-signed-in\""),
          "b3-12: the empty page and its link");
    CHECK(b3_12_has(none, "id=\"ck-end\" hidden") && b3_12_has(none, "id=\"ck-search\" hidden"),
          "b3-12: no search and no Delete all without cookies");
    CHECK(b3_12_has(none, "href=\"perow://site-settings/\"") && b3_12_has(none, "href=\"perow://clear-data/\""),
          "b3-12: the two links");
    CHECK(b3_12_has(none, "Cookies of isolated and Tor tabs are not listed here."), "b3-12: the second sentence");

    CHECK(b3_12_has(one, "function ckSame(x,name,host){return x.dataset.name===name&&ckHost(x.dataset.domain)===host;}"),
          "b3-12: a row goes only with the same name on the same host");
    CHECK(!b3_12_has(one, "if(!name)") && !b3_12_has(one, "endsWith('.'+host)"), "b3-12: an empty name is not the whole host");
    CHECK(b3_12_has(one, "const text='Deleted the cookie '+(name||'without a name')+' of '+site+'.';"),
          "b3-12: the line after a nameless cookie");

    size_t posts = 0;
    for (const auto& name : horeyeus::page_messages::posted_by(two)) {
        ++posts;
        CHECK(name == "cookie-delete:" || name == "clear_cookies", "b3-12: only known messages: " + name);
        const auto* m = horeyeus::page_messages::find(name);
        CHECK(m && (m->ports & horeyeus::page_messages::kLinux), "b3-12: handled on Linux: " + name);
    }
    CHECK(posts == 3 && b3_12_count(two, "post('clear_cookies')") == 1, "b3-12: the three ways to delete");
    const auto& live = horeyeus::page_actions::live_page_messages();
    CHECK(std::find(live.begin(), live.end(), "cookie-delete:") != live.end(), "b3-12: deleting does not load the page twice");
    CHECK(std::find(live.begin(), live.end(), "clear_cookies") == live.end(), "b3-12: clear_cookies stays as it was");
    return 0;
}

static int run_b3_12_tests() {
    if (b3_12_test_texts() != 0) return 1;
    if (b3_12_test_read() != 0) return 1;
    return b3_12_test_page();
}
