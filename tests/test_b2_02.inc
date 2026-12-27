// Release item 02 of 2.6.4-2, email, phone and program links (external_links.hpp): which links leave the browser, the
// rebuilt addresses, the question texts, the setting and its card. Included by tests/test_suite.cpp after the CHECK
// macro. Every path lives under horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/external_links.hpp"

namespace b2_02 {

namespace el = horeyeus::external_links;

static bool has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static bool clean(const std::string& uri) {
    for (unsigned char c : uri)
        if (c <= 0x20 || c >= 0x7F || c == '"' || c == '\'' || c == '\\' || c == '<' || c == '>') return false;
    return true;
}

}  // namespace b2_02

static int run_b2_02_tests() {
    using namespace b2_02;

    // ---- which links are external ----
    CHECK(el::kind_of("mailto:a@example.org") == el::Kind::Email && el::kind_of("MAILTO:a@example.org") == el::Kind::Email,
          "b2-02: email links");
    for (const char* s : {"tel", "sms", "magnet", "webcal", "xmpp", "sip", "irc", "ircs", "zoommtg", "msteams", "slack", "tg",
                          "spotify", "steam", "TEL", "Magnet"})
        CHECK(el::kind_of(std::string(s) + ":x") == el::Kind::Known, std::string("b2-02: known kind ") + s);
    for (const char* u : {"http://a", "HTTPS://a", "file:///x", "about:blank", "data:text/plain,x", "blob:https://a/1",
                          "javascript:void(0)", "perow://home/", "horeyeus://home/", "prowseir://home/", "go://a", "goudp://a", "view-source:https://a",
                          "ws://a", "wss://a", "webkit-pdfjs-viewer://pdfjs/web/viewer.html?file=", "webkit://gpu", "mailto", "",
                          "C:/x", "/a:b", "1abc:x", "a b:c"})
        CHECK(el::kind_of(u) == el::Kind::NotExternal, std::string("b2-02: stays on today's path: ") + u);
    CHECK(el::kind_of("abc:x") == el::Kind::Unknown && el::kind_of("ms-word:x") == el::Kind::Unknown &&
              el::kind_of("ftp://a") == el::Kind::Unknown,
          "b2-02: unknown kinds");

    // ---- reading an email link ----
    {
        const el::Mail m = el::parse_mailto(
            "mailto:a@example.org,b+x@example.org?CC=c@example.org&Subject=Gr%C3%BC%C3%9Fe%0A%0DBcc%3A&body=one%0D%0Atwo%0Athree+%"
            "zz&attach=/etc/passwd&attachment=/etc/shadow&bcc=d@example.org&x-header=1");
        CHECK(m.to.size() == 2 && m.to[0] == "a@example.org" && m.to[1] == "b+x@example.org", "b2-02: two recipients, plus kept");
        CHECK(m.cc.size() == 1 && m.cc[0] == "c@example.org" && m.bcc.size() == 1, "b2-02: cc and bcc, names in any case");
        CHECK(m.subject == "Gr\xC3\xBC\xC3\x9F" "eBcc:", "b2-02: umlauts in the subject, line breaks removed");
        CHECK(m.body == "one\ntwo\nthree+%zz", "b2-02: line breaks in the body kept, a broken % stays text");
        const std::string u = el::mailto_uri(m);
        CHECK(u == "mailto:a@example.org,b%2Bx@example.org?cc=c@example.org&bcc=d@example.org&subject=Gr%C3%BC%C3%9FeBcc%3A"
                   "&body=one%0D%0Atwo%0D%0Athree%2B%25zz",
              "b2-02: the address is built again: " + u);
        CHECK(clean(u) && !has(u, "attach") && !has(u, "passwd") && el::safe_for_launch(u), "b2-02: nothing else gets through");
        CHECK(el::parse_mailto(u).to == m.to && el::parse_mailto(u).body == m.body, "b2-02: and reads back the same");
        const el::Mail t = el::parse_mailto("mailto:?to=a@example.org%2Cb@example.org&subject=%22%3C%5C%20");
        CHECK(t.to.size() == 2 && clean(el::mailto_uri(t)), "b2-02: the to field; an encoded comma separates");
    }

    // ---- web mail ----
    {
        const el::Mail m = el::parse_mailto("mailto:a@example.org?subject=Hi%20there");
        CHECK(el::webmail_url("gmail", "", m) ==
                  "https://mail.google.com/mail/?extsrc=mailto&url=mailto%3Aa%40example.org%3Fsubject%3DHi%2520there",
              "b2-02: the Gmail address");
        CHECK(el::webmail_url("custom", "https://mail.example.org/new?m=%s", m) ==
                  "https://mail.example.org/new?m=mailto%3Aa%40example.org%3Fsubject%3DHi%2520there",
              "b2-02: an own web mail");
        CHECK(el::webmail_url("program", "", m).empty() && el::webmail_url("yahoo", "", m).empty() &&
                  el::webmail_url("custom", "", m).empty() && el::webmail_url("custom", "http://mail.example.org/%s", m).empty(),
              "b2-02: otherwise the email program");
    }

    // ---- handing over ----
    CHECK(el::safe_for_launch("tel:+4930123") && el::safe_for_launch("mailto:a@example.org"), "b2-02: safe addresses");
    CHECK(!el::safe_for_launch("tel:+49 30") && !el::safe_for_launch("tel:\"1") && !el::safe_for_launch("tel:'1") &&
              !el::safe_for_launch("tel:1\n2") && !el::safe_for_launch("tel:<1>") && !el::safe_for_launch("tel:1\\2"),
          "b2-02: space, quotes, newline and the like are refused");
    CHECK(el::safe_for_launch("tel:" + std::string(3996, '1')) && !el::safe_for_launch("tel:" + std::string(3997, '1')),
          "b2-02: at most 4000 characters");
    CHECK(!el::safe_for_launch("file:///x") && !el::safe_for_launch("abc:x") && !el::safe_for_launch("-x:y") &&
              !el::safe_for_launch("https://a") && !el::safe_for_launch(""),
          "b2-02: only the listed schemes");
    CHECK(el::launch_uri("MAGNET:?xt=urn:btih:ab&dn=a%20b'c \"d\n") == "magnet:?xt=urn:btih:ab&dn=a%20b%27c%20%22d",
          "b2-02: a known link is encoded again");
    CHECK(el::launch_uri("file:///x").empty() && el::launch_uri("abc:x").empty() &&
              el::launch_uri("mailto:a@example.org?attach=x") == "mailto:a@example.org",
          "b2-02: nothing else is handed over");

    // ---- the question ----
    CHECK(el::question_text("mailto:info@example.org", false) == "Write an email to info@example.org in your email program?",
          "b2-02: one recipient");
    CHECK(el::question_text("mailto:info@example.org,b@x.de?cc=c@x.de", false) ==
              "Write an email to info@example.org and 2 more in your email program?",
          "b2-02: three recipients");
    CHECK(el::question_text("mailto:?subject=x", false) == "Write an email in your email program?", "b2-02: no recipient");
    CHECK(el::question_text("tel:+49%2030%201234567", false) == "Call or text +49 30 1234567 in your phone program?" &&
              el::question_text("sms:+4930?body=hi", false) == "Call or text +4930 in your phone program?",
          "b2-02: phone numbers");
    CHECK(el::question_text("magnet:?xt=1", false) == "Open this download link in your torrent program?" &&
              el::question_text("webcal://x/c.ics", false) == "Add this calendar in your calendar program?" &&
              el::question_text("ircs://x", false) == "Open this chat or call link in another program?" &&
              el::question_text("zoommtg://x", false) == "Open this link in the Zoom program?" &&
              el::question_text("msteams:x", false) == "Open this link in the Microsoft Teams program?" &&
              el::question_text("steam://run/1", false) == "Open this link in the Steam program?",
          "b2-02: the other kinds");
    CHECK(el::question_text("magnet:?xt=1", true) == "Open this download link in your torrent program? That program does not use Tor.",
          "b2-02: the Tor sentence");
    CHECK(el::question_text("mailto:%E2%80%AEgro.elpmaxe%0A%00@x", false) == "Write an email to gro.elpmaxe@x in your email program?",
          "b2-02: no direction or control characters");
    CHECK(el::question_text("mailto:%3Cb%3Ex%3C%2Fb%3E", false) == "Write an email to <b>x</b> in your email program?",
          "b2-02: markup stays plain text");
    CHECK(el::shown_text(std::string(100, 'a')) == std::string(59, 'a') + "\xE2\x80\xA6" && el::shown_text(std::string(60, 'a')).size() == 60 &&
              el::shown_text("a\xFF\xC3(b") == "a(b",
          "b2-02: cut to 60 characters, broken UTF-8 dropped");

    // ---- what a click does ----
    {
        const el::Step ask = el::plan("mailto:info@example.org?attach=/etc/passwd", "program", "", false);
        CHECK(ask.what == el::Step::Ask && ask.url == "mailto:info@example.org" &&
                  ask.text == "Write an email to info@example.org in your email program?",
              "b2-02: ask before the email program");
        const el::Step web = el::plan("mailto:info@example.org", "gmail", "", true);
        CHECK(web.what == el::Step::WebMail && web.url.rfind("https://mail.google.com/mail/?", 0) == 0, "b2-02: web mail at once");
        CHECK(el::plan("tel:1", "gmail", "", false).what == el::Step::Ask, "b2-02: the choice is for email only");
        const el::Step unknown = el::plan("abcdefghijklmnopqrstuvwxyz:x", "program", "", false);
        CHECK(unknown.what == el::Step::Tell && unknown.url.empty() &&
                  unknown.text == "This link needs a program PEROW does not know (abcdefghijklmnopqrst:). Nothing was opened.",
              "b2-02: unknown kinds are not opened");
        std::string many = "mailto:a0@x.de";
        for (int i = 1; i < 20; ++i) many += ",a" + std::to_string(i) + "@x.de";
        CHECK(el::plan(many, "program", "", false).what == el::Step::Ask, "b2-02: 20 recipients are fine");
        const el::Step over = el::plan(many + "?bcc=z@x.de", "gmail", "", false);
        CHECK(over.what == el::Step::Tell && over.text == "This email link is too long. Nothing was opened.", "b2-02: 21 are not");
        CHECK(el::plan("mailto:a@x.de?body=" + std::string(4000, 'b'), "program", "", false).text == over.text,
              "b2-02: neither are more than 4000 characters");
        const el::Step long_link = el::plan("magnet:?xt=" + std::string(4000, 'a'), "program", "", false);
        CHECK(long_link.what == el::Step::Tell && long_link.text == "This link is too long. Nothing was opened.", "b2-02: long link");
    }

    // ---- the setting ----
    {
        horeyeus::UserConfig c;
        CHECK(c.email_links == "program" && c.email_links_url.empty(), "b2-02: the email program is the default");
        c.email_links = "custom";
        c.email_links_url = "https://mail.example.org/new?m=%s";
        horeyeus::UserConfig back;
        back.import_config_text(c.export_config_text());
        CHECK(back.email_links == "custom" && back.email_links_url == c.email_links_url, "b2-02: config round trip");
        back.import_config_text("email_links=yahoo\nemail_links_url=http://mail.example.org/%s\n");
        CHECK(back.email_links == "program" && back.email_links_url.empty(), "b2-02: unknown values read as the default");

        std::string choice = "program", url;
        CHECK(!el::apply_choice("custom", choice, url) && !el::apply_choice("custom=http://x/%s", choice, url) &&
                  !el::apply_choice("yahoo", choice, url) && choice == "program" && url.empty(),
              "b2-02: a bad value changes nothing");
        CHECK(el::apply_choice("gmail", choice, url) && choice == "gmail", "b2-02: Gmail");
        CHECK(el::apply_choice("custom=https://m.example.org/%s", choice, url) && choice == "custom" &&
                  url == "https://m.example.org/%s" && el::apply_choice("program", choice, url) && el::apply_choice("custom", choice, url),
              "b2-02: a saved own address");
    }

    // ---- the page message saves ----
    {
        const fs::path dir = test_tmp_path("b2-02-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = horeyeus::UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        horeyeus::UserConfig s;
        const auto r = horeyeus::port::apply_setting("cfg_email_links:gmail", s, keys, rules, dir.string());
        horeyeus::UserConfig loaded;
        loaded.load();
        CHECK(r.handled && !r.pages_changed && loaded.email_links == "gmail", "b2-02: apply_setting saves the choice");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);
        CHECK(horeyeus::page_messages::find("cfg_email_links:") != nullptr, "b2-02: the message is on the list");
        bool live = false;
        for (const std::string& p : horeyeus::page_actions::live_page_messages()) live = live || p == "cfg_email_links:";
        CHECK(live, "b2-02: and keeps the page as it is");
    }

    // ---- the card ----
    {
        horeyeus::UserConfig c;
        std::string card = el::card_html(c, "<h2>Email links</h2>");
        CHECK(has(card, "id=\"email-links\"") && has(card, "Open email links in") && has(card, "value=\"program\" selected") &&
                  has(card, ">My email program<") && has(card, ">Gmail<") && has(card, ">Another web mail<") && !has(card, "Yahoo") &&
                  has(card, "style=\"flex:1 1 100%\" hidden"),
              "b2-02: the card with the default");
        c.email_links = "custom";
        c.email_links_url = "https://mail.example.org/new?a=1&m=%s";
        card = el::card_html(c, "");
        CHECK(has(card, "value=\"custom\" selected") && has(card, "value=\"https://mail.example.org/new?a=1&amp;m=%s\"") &&
                  !has(card, "style=\"flex:1 1 100%\" hidden"),
              "b2-02: the card with an own web mail");
#if defined(__linux__) && !defined(__APPLE__)
        const std::string page = horeyeus::build_settings_page_html(c, horeyeus::ExtensionsManager(), "browsing");
        const size_t at = page.find("id=\"email-links\"");
        CHECK(at != std::string::npos && at < page.find("<span>Writing</span>") && at > page.find("Split-screen tabs"),
              "b2-02: the card stands before Writing");
#endif
    }
    return 0;
}
