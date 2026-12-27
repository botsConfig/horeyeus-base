// Tests for "Page info: decide there what the site may do" (page_facts.hpp and page_info_html).
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/page_facts.hpp"
#include "../src/page_messages.hpp"

namespace b3_03 {

static size_t count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) ++n;
    return n;
}

// The control of one kind: from its data-kind to the end of its drop-down.
static std::string control(const std::string& html, const std::string& kind) {
    const size_t at = html.find("data-kind=\"" + kind + "\"");
    if (at == std::string::npos) return std::string();
    const size_t end = html.find("</select>", at);
    return end == std::string::npos ? std::string() : html.substr(at, end - at);
}

}  // namespace b3_03

static int run_b3_03_tests() {
    namespace pf = horeyeus::page_facts;
    using b3_03::control;
    using b3_03::count;
    using horeyeus::PageInfoData;
    using horeyeus::page_info_html;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };

    // ---- certificate names ----
    {
        CHECK(pf::name_part("CN=example.org,O=Let's Encrypt,C=US", "CN") == "example.org" &&
                  pf::name_part("CN=example.org,O=Let's Encrypt,C=US", "O") == "Let's Encrypt",
              "b3-03: common name and organisation");
        CHECK(pf::name_part("C=US, O=Org, CN=example.org", "CN") == "example.org" && pf::name_part("c=US,cn=a.example", "CN") == "a.example",
              "b3-03: any order, spaces and lower case keys");
        CHECK(pf::name_part("CN=x,O=\"A, B\",C=US", "O") == "A, B", "b3-03: a quoted value with a comma");
        CHECK(pf::name_part("O=A\\, B,CN=c", "O") == "A, B" && pf::name_part("O=A\\2C B", "O") == "A, B" &&
                  pf::name_part("O=Z\\C3\\BC,CN=c", "O") == "Z\xC3\xBC",
              "b3-03: escaped comma and escaped bytes");
        CHECK(pf::name_part("O=CN\\=fake,CN=real", "CN") == "real", "b3-03: a key inside a value is not a key");
        for (const char* plain : {"example.org", "Example, Inc.", "A \"B\" C\\D", "R3;x+y=z"})
            CHECK(pf::name_part(pf::as_common_name(plain), "CN") == plain, std::string("b3-03: a plain name as a common name: ") + plain);
        CHECK(pf::as_common_name("").empty(), "b3-03: no name stays unknown");
        CHECK(pf::name_part("O=Only", "CN").empty() && pf::name_part("", "CN").empty() && pf::name_part("CN=", "CN").empty() &&
                  pf::name_part("nonsense", "CN").empty(),
              "b3-03: a missing part and empty text");
    }

    // ---- days ----
    {
        CHECK(pf::date_words(0).empty() && pf::date_words(-5).empty() && pf::date_words(999999999999LL).empty(), "b3-03: unknown day");
        CHECK(pf::date_words(1835395200) == "29 February 2028", "b3-03: a leap day");
        CHECK(pf::date_words(1835395200 + 86399) == "29 February 2028" && pf::date_words(1835395200 + 86400) == "1 March 2028",
              "b3-03: the UTC day");
        CHECK(pf::date_words(1804032000) == "3 March 2027" && pf::date_words(1798761599) == "31 December 2026", "b3-03: day words");
    }

    pf::Certificate cert;
    cert.subject = "CN=example.org";
    cert.issuer = "CN=R11,O=Let's Encrypt,C=US";
    cert.valid_until = 1804032000;
    pf::Certificate broken = cert;
    broken.problems = true;

    // ---- kinds and words ----
    {
        CHECK(pf::kind_of("https://example.org/", false, cert) == pf::PageKind::Https &&
                  pf::kind_of("https://example.org/", false, broken) == pf::PageKind::HttpsProblem &&
                  pf::kind_of("http://example.org/", false, {}) == pf::PageKind::Http &&
                  pf::kind_of("perow://settings/", false, {}) == pf::PageKind::BuiltIn &&
                  pf::kind_of("file:///a.txt", false, {}) == pf::PageKind::File &&
                  pf::kind_of("https://example.org/", true, cert) == pf::PageKind::Failed &&
                  pf::kind_of("goudp://x/", false, {}) == pf::PageKind::Other && pf::kind_of("about:blank", false, {}) == pf::PageKind::Other,
              "b3-03: every kind of page");
        CHECK(pf::builtin_name("perow://market/") == "market" && pf::builtin_name("perow://forum/?t=1") == "forum" &&
                  pf::builtin_name("https://market/").empty(),
              "b3-03: name of a built-in page");

        const pf::Connection s = pf::connection_text(pf::PageKind::Https, "example.org", cert);
        CHECK(s.pill == "Encrypted" && s.pill_class == "pill ok" &&
                  s.text == "The connection to example.org is encrypted. Others on the network cannot read or change what you send." &&
                  s.certificate == "Certificate for example.org, issued by Let's Encrypt, valid until 3 March 2027.",
              "b3-03: https");
        pf::Certificate part;
        CHECK(pf::certificate_text(part).empty(), "b3-03: nothing known, no sentence");
        part.subject = "CN=example.org";
        CHECK(pf::certificate_text(part) == "Certificate for example.org.", "b3-03: only the name");
        part = pf::Certificate();
        part.issuer = "CN=Some CA";
        CHECK(pf::certificate_text(part) == "Certificate issued by Some CA.", "b3-03: only the issuer, by its common name");
        part = pf::Certificate();
        part.valid_until = 1804032000;
        CHECK(pf::certificate_text(part) == "Certificate valid until 3 March 2027.", "b3-03: only the day");

        const pf::Connection p = pf::connection_text(pf::PageKind::HttpsProblem, "example.org", broken);
        CHECK(p.pill == "Certificate problem" && p.pill_class == "pill danger" && p.certificate.empty() &&
                  p.text == "The certificate of this site has problems. Do not enter passwords here.",
              "b3-03: certificate problems");
        CHECK(pf::connection_text(pf::PageKind::Http, "example.org", {}).pill == "Not secure", "b3-03: http");
        CHECK(pf::connection_text(pf::PageKind::BuiltIn, "settings", {}).text ==
                  "This page is part of PEROW. Nothing is sent over the network to show it.",
              "b3-03: built-in page");
        CHECK(pf::connection_text(pf::PageKind::BuiltIn, "market", {}).text == "This page is part of PEROW." &&
                  pf::connection_text(pf::PageKind::BuiltIn, "forum", {}).text == "This page is part of PEROW.",
              "b3-03: market and forum load data");
        CHECK(pf::connection_text(pf::PageKind::File, "", {}).text == "This file is on your computer." &&
                  pf::connection_text(pf::PageKind::Failed, "", {}).text == "This page did not load, so there is no connection to describe." &&
                  pf::connection_text(pf::PageKind::Failed, "", {}).pill == "Did not load",
              "b3-03: file and failed page");
        const pf::Connection o = pf::connection_text(pf::PageKind::Other, "", {});
        CHECK(o.pill.empty() && o.text == "PEROW has no details about this kind of address.", "b3-03: other addresses");

        CHECK(pf::cookies_text(0) == "No cookies" && pf::cookies_text(1) == "1 cookie" && pf::cookies_text(12) == "12 cookies",
              "b3-03: cookie words");
        CHECK(pf::trackers_text(0) == "No tracker addresses seen in this window since it was opened" &&
                  pf::trackers_text(1) == "1 tracker address seen in this window since it was opened" &&
                  pf::trackers_text(7) == "7 tracker addresses seen in this window since it was opened, on all pages together",
              "b3-03: tracker words");
    }

    // ---- the address ----
    {
        CHECK(pf::shown_address("https://me:secret@example.org/a@b?c=d@e") == "https://example.org/a@b?c=d@e" &&
                  pf::shown_address("http://a@b@example.org") == "http://example.org" &&
                  pf::shown_address("https://example.org/x@y") == "https://example.org/x@y" &&
                  pf::shown_address("file:///home.txt") == "file:///home.txt",
              "b3-03: user name and password are removed, nothing else");
        CHECK(pf::cut_text("abc", 3) == "abc" && pf::cut_text("abcd", 3) == "abc\xE2\x80\xA6" &&
                  pf::cut_text("\xC3\xBC\xC3\xBC\xC3\xBC", 2) == "\xC3\xBC\xC3\xBC\xE2\x80\xA6",
              "b3-03: cut by characters");
    }

    // ---- who may choose ----
    {
        CHECK(pf::may_choose("example.org", "example.org", false, "camera") && pf::may_choose("example.org", "example.org", false, "zoom") &&
                  pf::may_choose("example.org", "example.org", false, "reader"),
              "b3-03: the site Page info was opened for");
        CHECK(!pf::may_choose("other.example", "example.org", false, "camera") && !pf::may_choose("", "", false, "camera") &&
                  !pf::may_choose("example.org", "example.org", true, "camera") &&
                  !pf::may_choose("example.org", "example.org", false, "user_agent") &&
                  !pf::may_choose("example.org", "example.org", false, "hidden"),
              "b3-03: other hosts, private tabs and other kinds are refused");
    }

    // ---- the page ----
    PageInfoData d;
    d.url = "https://me:secret@example.org/path";
    d.host = "example.org";
    d.kind = pf::PageKind::Https;
    d.certificate = cert;
    {
        const std::string html = page_info_html(d);
        CHECK(!has(html, "secret") && has(html, "https://example.org/path") && has(html, "Page info: example.org"), "b3-03: address without password");
        CHECK(count(html, "<select ") == 7 && count(html, "role=\"switch\"") == 1, "b3-03: eight controls");
        CHECK(has(html, "What this site may do") && has(html, "aria-label=\"Camera for example.org\"") &&
                  has(html, "Sound and video start by themselves") && !has(html, ">Changed<"),
              "b3-03: labels, without a Changed mark");
        CHECK(has(control(html, "camera"), "<option value=\"ask\" selected>Ask</option>") &&
                  has(control(html, "popups"), "<option value=\"ask\" selected>As in Settings</option>") &&
                  has(control(html, "autoplay"), "<option value=\"allow\" selected>Allow</option>") && !has(control(html, "autoplay"), "\"ask\"") &&
                  has(control(html, "zoom"), "<option value=\"100\" selected>100%</option>"),
              "b3-03: nothing stored");
        CHECK(has(html, "No cookies") && has(html, "class=\"confirm\"") && has(html, "Delete the cookies and stored data of example.org?"),
              "b3-03: cookies row with a question");
        CHECK(has(html, "<dt>Certificate for</dt><dd>CN=example.org</dd>") && has(html, "<dt>Valid until</dt><dd>3 March 2027</dd>"),
              "b3-03: technical details");
        CHECK(!has(html, "<span data-refused="), "b3-03: nothing refused");

        horeyeus::UserConfig cfg;
        cfg.bridge_token = "tok";
        const std::string live = page_info_html(d, &cfg);
        size_t posted = 0;
        for (const auto& name : horeyeus::page_messages::posted_by(live)) {
            ++posted;
            CHECK(horeyeus::page_messages::find(name) != nullptr, "b3-03: a message of the page is not on the whitelist: " + name);
        }
        CHECK(posted == 3, "b3-03: the page posts choices and the deletion");
    }
    {
        PageInfoData s = d;
        s.perms_json = "{\"camera\":\"block\",\"microphone\":\"yes\",\"location\":\"allow\",\"autoplay\":\"block\"}";
        s.zoom = 130;
        s.reader = true;
        s.refused = {"camera", "location"};
        const std::string html = page_info_html(s);
        CHECK(has(control(html, "camera"), "value=\"block\" selected") && has(control(html, "microphone"), "value=\"ask\" selected") &&
                  has(control(html, "location"), "value=\"allow\" selected") && has(control(html, "autoplay"), "value=\"block\" selected") &&
                  has(control(html, "zoom"), "<option value=\"130\" selected>130%</option>"),
              "b3-03: stored choices; an unknown value reads as Ask");
        CHECK(has(html, "<span data-refused=\"camera\">Refused for all sites.</span>") &&
                  has(html, "<span data-refused=\"location\">Refused for all sites, but allowed here.</span>") &&
                  has(html, "href=\"perow://settings/?tab=privacy#site-asks\"") &&
                  has(html, "aria-label=\"Open the setting for all sites: camera\"") && !has(html, "data-refused=\"microphone\""),
              "b3-03: a refused kind shows its sentence");
        CHECK(has(html, "onchange=\"setReader(this)\" checked"), "b3-03: reader switch on");
    }
    {
        PageInfoData s = d;
        s.is_private = true;
        s.cookie_count = 2;
        std::string html = page_info_html(s);
        CHECK(!has(html, "<select") && !has(html, "role=\"switch\"") &&
                  has(html, "This tab is isolated. Choices for single sites are not used here."),
              "b3-03: an isolated tab has no choices");
        CHECK(has(html, "2 cookies") && has(html, "They are forgotten when the tab closes.") && !has(html, ">Delete data of this site<") &&
                  !has(html, "perow://site-settings/"),
              "b3-03: an isolated tab has no buttons");
        s.is_tor = true;
        html = page_info_html(s);
        CHECK(!has(html, "<select") && has(html, "This tab uses Tor. Choices for single sites are not used here."), "b3-03: a Tor tab");
    }
    {
        PageInfoData s;
        s.url = "perow://settings/";
        s.kind = pf::PageKind::BuiltIn;
        const std::string html = page_info_html(s);
        CHECK(has(html, "Part of PEROW") && has(html, "This page has no cookies of its own.") && !has(html, "id=\"choices\"") &&
                  !has(html, ">Delete data of this site<") && !has(html, "Not secure") && !has(html, "perow://site-settings/"),
              "b3-03: a built-in page is not called insecure");
        s.url = "file:///notes.txt";
        s.kind = pf::PageKind::File;
        CHECK(has(page_info_html(s), "This file is on your computer.") && !has(page_info_html(s), "Not secure"), "b3-03: a local file");
        PageInfoData f = d;
        f.kind = pf::PageKind::Failed;
        f.certificate = pf::Certificate();
        const std::string failed = page_info_html(f);
        CHECK(has(failed, "Did not load") && !has(failed, "id=\"choices\"") && !has(failed, "<dt>Certificate for</dt>"), "b3-03: a failed page");
    }
    {
        const std::string none = page_info_html(PageInfoData());
        CHECK(has(none, "There is no page to describe yet.") && has(none, "Open a website and choose Page info in the menu.") &&
                  !has(none, "<select") && !has(none, "<details") && !has(none, "id=\"connection\""),
              "b3-03: no page");
    }
    {
        PageInfoData s = d;
        s.host = "a\"<x>.example";
        s.url = "https://a.example/<x>";
        s.certificate.subject = "CN=<img src=x>";
        s.certificate.issuer = "O=<script>bad()</script>";
        const std::string html = page_info_html(s);
        CHECK(!has(html, "<x>") && !has(html, "<img src=x>") && !has(html, "<script>bad()"), "b3-03: names and addresses are escaped");
    }
    return 0;
}
