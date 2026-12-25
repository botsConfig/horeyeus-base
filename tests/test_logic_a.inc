// Tests for ideas unit "logic_a". Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.

#include "../src/find_options.hpp"
#include "../src/closed_tabs_store.hpp"
#include "../src/password_gen.hpp"
#include "../src/vault.hpp"
#include "../src/data_import.hpp"
#if defined(__linux__)
#include "../src/passkeys_openssl.hpp"
#endif
#include "../src/ui_tabs.hpp"
#include "../src/tab_groups.hpp"
#include "../src/keybinds.hpp"
#include "../src/port_common.hpp"
#include "../src/bookmarks.hpp"
#include <sys/stat.h>

#include <set>

static int logic_a_find_tests() {
    using namespace horeyeus;
    // Flag bits are the WebKitFindOptions values.
    CHECK(kFindCaseInsensitive == 1u && kFindAtWordStarts == 2u && kFindBackwards == 8u &&
              kFindWrapAround == 16u,
          "find: WebKitFindOptions bit values");
    FindOptions o;
    CHECK(webkit_find_flags(o) == (kFindCaseInsensitive | kFindWrapAround), "find: default flags");
    o.match_case = true;
    CHECK(webkit_find_flags(o) == kFindWrapAround, "find: match_case clears CASE_INSENSITIVE");
    o.backwards = true;
    CHECK(webkit_find_flags(o) == (kFindWrapAround | kFindBackwards), "find: backwards bit");
    o.match_case = false;
    CHECK(webkit_find_flags(o) == (kFindCaseInsensitive | kFindWrapAround | kFindBackwards),
          "find: insensitive + backwards");
    o.whole_word = true;  // not a WebKit flag: post-filter only
    CHECK((webkit_find_flags(o) & kFindAtWordStarts) == 0, "find: whole_word sets no WebKit bit");

    CHECK(find_count_label(3, 12) == "3 of 12", "find label: 3 of 12");
    CHECK(find_count_label(1, 1) == "1 of 1", "find label: 1 of 1");
    CHECK(find_count_label(0, 0) == "No matches", "find label: none");
    CHECK(find_count_label(5, 0) == "No matches", "find label: none ignores current");
    CHECK(find_count_label(0, 4) == "1 of 4", "find label: current clamped up");
    CHECK(find_count_label(9, 4) == "4 of 4", "find label: current clamped down");

    const std::string t = "cat concat cat_x cat. (cat) cats";
    CHECK(is_whole_word_match(t, 0, 3), "word: start of text, space after");
    CHECK(!is_whole_word_match(t, 7, 3), "word: 'cat' inside concat");
    CHECK(!is_whole_word_match(t, 4, 3), "word: 'con' prefix glued (cat in concat start)");
    CHECK(!is_whole_word_match(t, 11, 3), "word: underscore counts as word char");
    CHECK(is_whole_word_match(t, 17, 3), "word: followed by punctuation");
    CHECK(is_whole_word_match(t, 23, 3), "word: inside parentheses");
    CHECK(!is_whole_word_match(t, 28, 3), "word: 'cats' is not 'cat'");
    CHECK(is_whole_word_match("a cat", 2, 3), "word: end of text");
    CHECK(!is_whole_word_match("a cat", 2, 9), "word: length out of range");
    CHECK(!is_whole_word_match("a cat", 9, 1), "word: pos out of range");
    CHECK(!is_whole_word_match("a cat", 2, 0), "word: empty match");
    // UTF-8: a non-ASCII neighbour byte counts as a word character.
    const std::string u = "caf\xC3\xA9 cat \xC3\xA9" "cat";
    CHECK(!is_whole_word_match("\xC3\xA9" "cat", 2, 3), "word: non-ASCII before");
    CHECK(!is_whole_word_match("cat\xC3\xA9", 0, 3), "word: non-ASCII after");
    CHECK(is_whole_word_match(u, 6, 3), "word: ASCII word between spaces next to UTF-8 words");
    CHECK(!is_whole_word_match(u, 12, 3), "word: UTF-8 letter glued before");
    return 0;
}

static horeyeus::ClosedTab logic_a_tab(const std::string& url, int64_t at = 0) {
    horeyeus::ClosedTab t;
    t.url = url;
    t.title = "T " + url;
    t.closed_at = at;
    return t;
}

static int logic_a_closed_tests() {
    using namespace horeyeus;
    ClosedTabsStore s;
    CHECK(!s.pop().has_value() && !s.pop_window().has_value(), "closed: empty pops");
    s.push(logic_a_tab("a"));
    s.push(logic_a_tab("b"));
    s.push(logic_a_tab("c"));
    CHECK(s.items().size() == 3 && s.items()[0].url == "c", "closed: newest first");
    auto p = s.pop();
    CHECK(p && p->url == "c", "closed: LIFO pop c");
    p = s.pop();
    CHECK(p && p->url == "b", "closed: LIFO pop b");
    CHECK(s.items().size() == 1, "closed: one left");

    // Tab cap: 30, oldest dropped.
    ClosedTabsStore big;
    for (int i = 0; i < 40; ++i) big.push(logic_a_tab("u" + std::to_string(i)));
    CHECK(big.items().size() == 30, "closed: tab cap 30");
    CHECK(big.items().front().url == "u39" && big.items().back().url == "u10",
          "closed: oldest dropped at the cap");

    // Windows: cap 5, LIFO, empty ignored.
    ClosedTabsStore w;
    w.push_window({});
    CHECK(w.windows().empty(), "closed: empty window ignored");
    for (int i = 0; i < 7; ++i)
        w.push_window({logic_a_tab("w" + std::to_string(i) + "a"), logic_a_tab("w" + std::to_string(i) + "b")});
    CHECK(w.windows().size() == 5, "closed: window cap 5");
    auto pw = w.pop_window();
    CHECK(pw && pw->size() == 2 && (*pw)[0].url == "w6a", "closed: newest window pops first");
    CHECK(w.windows().size() == 4, "closed: window popped");

    // remove_at / clear / clear_since.
    ClosedTabsStore r;
    for (int i = 0; i < 4; ++i) r.push(logic_a_tab("r" + std::to_string(i), 100 + i * 10));
    CHECK(!r.remove_at(4), "closed: remove_at out of range");
    CHECK(r.remove_at(1) && r.items().size() == 3 && r.items()[1].url == "r1", "closed: remove_at(1)");
    r.push_window({logic_a_tab("x", 200)});
    r.push_window({logic_a_tab("y", 50)});
    r.clear_since(110);  // keeps closed_at < 110: r0 (100) and r? r1(110) is removed
    CHECK(r.items().size() == 1 && r.items()[0].url == "r0", "closed: clear_since keeps older");
    CHECK(r.windows().size() == 1 && r.windows()[0][0].url == "y", "closed: clear_since windows");
    r.clear();
    CHECK(r.items().empty() && r.windows().empty(), "closed: clear");

    // Serialize round trip with hostile bytes.
    ClosedTabsStore h;
    ClosedTab t;
    t.url = std::string("https://x.test/a\tb\nc\r\\d\x01") + std::string(1, '\0') + "\xFF\xC3\xA9";
    t.title = "line1\nline2\t\\n literal \\x41 \xE2\x82\xAC";
    t.pinned = true;
    t.index = 7;
    t.closed_at = 1700000123;
    h.push(t);
    h.push_window({t, logic_a_tab("w2", 5)});
    h.push(logic_a_tab("second", 9));
    std::string ser = h.serialize();
    CHECK(ser.find('\r') == std::string::npos && ser.find('\0') == std::string::npos,
          "closed: serialized text has no raw CR/NUL");
    size_t lines = 0;
    for (char c : ser) lines += c == '\n';
    CHECK(lines == 4, "closed: one line per record");
    ClosedTabsStore back = ClosedTabsStore::parse(ser);
    CHECK(back.items().size() == 2 && back.items()[0].url == "second", "closed: parse order");
    const ClosedTab& b = back.items()[1];
    CHECK(b.url == t.url && b.title == t.title && b.pinned && b.index == 7 && b.closed_at == 1700000123,
          "closed: tab round trip");
    CHECK(back.windows().size() == 1 && back.windows()[0].size() == 2 &&
              back.windows()[0][0].url == t.url && back.windows()[0][1].url == "w2",
          "closed: window round trip");
    CHECK(back.serialize() == ser, "closed: serialize stable");

    // Malformed input is skipped, valid lines survive.
    std::string bad = "garbage\n"
                      "T\t1\t0\t5\thttps://ok/\tfine\n"
                      "T\tx\t0\t5\turl\ttitle\n"        // bad number
                      "T\t1\t2\t5\turl\ttitle\n"        // pinned not 0/1
                      "T\t1\t0\t5\turl\n"                // missing field
                      "T\t1\t0\t5\turl\tti\\qtle\n"     // bad escape
                      "T\t1\t0\t5\turl\tti\\x4\n"       // truncated \x
                      "T\t1\t0\t5\turl\tti\\\n"         // trailing backslash
                      "W\t0\t1\t0\t5\turl\n"             // window short
                      "Z\t1\t2\t3\t4\t5\n"               // unknown record
                      "\n\r\n"
                      "T\t2\t1\t6\thttps://ok2/\tfine2\r\n";
    ClosedTabsStore pb = ClosedTabsStore::parse(bad);
    CHECK(pb.items().size() == 2 && pb.items()[0].url == "https://ok/" && pb.items()[1].url == "https://ok2/" &&
              pb.items()[1].pinned,
          "closed: malformed lines ignored");
    CHECK(pb.windows().empty(), "closed: malformed window ignored");
    CHECK(ClosedTabsStore::parse("").items().empty(), "closed: parse empty");
    std::string many;
    for (int i = 0; i < 50; ++i) many += "T\t0\t0\t1\tu" + std::to_string(i) + "\tt\n";
    CHECK(ClosedTabsStore::parse(many).items().size() == 30, "closed: parse applies the cap");

    // JSON.
    ClosedTabsStore j;
    CHECK(j.to_json() == "[]", "closed: empty json");
    ClosedTab q;
    q.url = "https://e.test/?a=1&b=<2>";
    q.title = "He said \"hi\"\\\n\t<script>\x01 \xC3\xA9 \xFF bad \xE2\x80\xA8";
    q.closed_at = 42;
    j.push(logic_a_tab("older", 1));
    j.push(q);
    std::string js = j.to_json();
    CHECK(js.find("{\"index\":0,\"url\":\"https://e.test/?a=1\\u0026b=\\u003c2\\u003e\",\"title\":\"") != std::string::npos,
          "closed: json first entry and html-safe escapes");
    CHECK(js.find("He said \\\"hi\\\"\\\\\\n\\t\\u003cscript\\u003e\\u0001 \xC3\xA9 \\ufffd bad \\u2028") !=
              std::string::npos,
          "closed: json title escaping");
    CHECK(js.find(",\"closed_at\":42}") != std::string::npos && js.find("{\"index\":1,\"url\":\"older\"") != std::string::npos,
          "closed: json fields and order");
    CHECK(js.find('\n') == std::string::npos && js.find('\t') == std::string::npos && js.find('<') == std::string::npos,
          "closed: json has no raw control or angle bytes");
    return 0;
}

static bool logic_a_has(const std::string& s, const char* set) {
    return s.find_first_of(set) != std::string::npos;
}

static int logic_a_password_tests() {
    using namespace horeyeus;
    const char* lower = "abcdefghijklmnopqrstuvwxyz";
    const char* upper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const char* digit = "0123456789";
    const char* sym = "!@#$%^&*()-_=+[]{};:,.?";
    std::string p = generate_password();
    CHECK(p.size() == 20, "pw: default length 20");
    CHECK(logic_a_has(p, lower) && logic_a_has(p, upper) && logic_a_has(p, digit) && logic_a_has(p, sym),
          "pw: all four classes");
    CHECK(generate_password(8).size() == 8 && generate_password(64).size() == 64, "pw: lengths honoured");
    CHECK(generate_password(0).size() == 8 && generate_password(3).size() == 8, "pw: clamp low to 8");
    CHECK(generate_password(500).size() == 128 && generate_password(129).size() == 128, "pw: clamp high to 128");

    std::set<std::string> seen;
    for (int i = 0; i < 200; ++i) {
        std::string x = generate_password(12 + (i % 10), (i % 2) == 0);
        CHECK(!x.empty(), "pw: generation did not fail");
        CHECK(logic_a_has(x, lower) && logic_a_has(x, upper) && logic_a_has(x, digit), "pw: letters+digit always");
        if (i % 2 == 0) CHECK(logic_a_has(x, sym), "pw: symbol when enabled");
        else CHECK(!logic_a_has(x, sym), "pw: no symbol when disabled");
        seen.insert(generate_password(20));
    }
    CHECK(seen.size() == 200, "pw: 200 outputs all distinct");
    // Every character class actually appears across many positions (no fixed layout).
    int first_is_lower = 0;
    for (int i = 0; i < 200; ++i) first_is_lower += logic_a_has(generate_password(20).substr(0, 1), lower);
    CHECK(first_is_lower > 20 && first_is_lower < 180, "pw: shuffled, first char not fixed class");
    // Rough uniformity: over a long sample no symbol-free alphabet char is missing.
    std::string big;
    for (int i = 0; i < 100; ++i) big += generate_password(128, false);
    std::set<char> chars(big.begin(), big.end());
    CHECK(chars.size() == 62, "pw: all 62 alphanumerics occur without symbols");

    // Strength.
    CHECK(password_strength("") == 0 && password_strength("abc") == 0 && password_strength("Ab1!") == 0,
          "strength: short is 0");
    CHECK(password_strength("aaaaaaaaaaaaaaaaaaaaaaaa") == 0, "strength: same char is 0");
    CHECK(password_strength("password") == 0 && password_strength("Password1") == 0 &&
              password_strength("PASSWORD") == 0,
          "strength: 'password' is 0");
    CHECK(password_strength("123456") == 0 && password_strength("12345678") == 0 &&
              password_strength("1234567890") == 0,
          "strength: 123456 is 0");
    CHECK(password_strength("qwertyuiop") == 0 && password_strength("asdfghjkl") == 0 &&
              password_strength("abcdefghij") == 0 && password_strength("zyxwvutsrq") == 0,
          "strength: keyboard runs are 0");
    CHECK(password_strength("abcabcabcabc") == 0, "strength: repeated unit is 0");
    CHECK(password_strength("lowercaseonly") >= 1 && password_strength("lowercaseonly") <= 2,
          "strength: single class capped");
    int s8 = password_strength("Xk9#mQ2!");
    int s12 = password_strength("Xk9#mQ2!vL7@");
    int s16 = password_strength("Xk9#mQ2!vL7@pR4$");
    int s20 = password_strength("Xk9#mQ2!vL7@pR4$wT6%");
    CHECK(s8 >= 1 && s8 < s12 && s12 < s16 && s16 < s20 && s20 == 4, "strength: grows with length");
    CHECK(password_strength("xkmqvlprwtzjhgfd") < password_strength("Xk9#mQ2!vL7@pR4$"),
          "strength: classes raise the score");
    CHECK(password_strength(generate_password(20)) == 4, "strength: default generated is Strong");
    CHECK(strength_label(0) == "Very weak" && strength_label(1) == "Weak" && strength_label(2) == "Fair" &&
              strength_label(3) == "Good" && strength_label(4) == "Strong",
          "strength: labels");
    CHECK(strength_label(-3) == "Very weak" && strength_label(9) == "Strong", "strength: label clamps");
    return 0;
}

static int logic_a_vault_tests() {
    using namespace horeyeus;
#if defined(__linux__)  // password health, TOTP and the vault itself need OpenSSL (Linux only)
    // ---- A34 health ----
    std::vector<VaultEntry> v = {
        {"id1", "a.test", "u", "Xk9#mQ2!vL7@pR4$wT6%"},  // strong, unique
        {"id2", "b.test", "u", "Sh4red!Pass#word99xy"},  // reused with id4
        {"id3", "c.test", "u", "abc"},                    // weak, unique
        {"id4", "d.test", "u", "Sh4red!Pass#word99xy"},  // reused with id2
        {"id5", "e.test", "u", "hunter2"},                // weak, reused with id6
        {"id6", "f.test", "u", "hunter2"},
        {"id7", "g.test", "u", ""},                       // empty is not "reused"
        {"id8", "h.test", "u", ""},
    };
    VaultHealth h = vault_health(v);
    CHECK((h.reused_ids == std::vector<std::string>{"id2", "id4", "id5", "id6"}), "health: reused ids in input order");
    CHECK((h.weak_ids == std::vector<std::string>{"id3", "id5", "id6", "id7", "id8"}), "health: weak ids (empty counts as weak)");
    std::string hj = vault_health_json(h);
    CHECK(hj == "{\"reused\":[\"id2\",\"id4\",\"id5\",\"id6\"],\"weak\":[\"id3\",\"id5\",\"id6\",\"id7\",\"id8\"],"
                "\"reused_count\":4,\"weak_count\":5}",
          "health: json shape");
    CHECK(hj.find("hunter2") == std::string::npos && hj.find("Sh4red") == std::string::npos, "health: json holds no password");
    VaultHealth none = vault_health({});
    CHECK(none.reused_ids.empty() && none.weak_ids.empty() && vault_health_json(none) ==
              "{\"reused\":[],\"weak\":[],\"reused_count\":0,\"weak_count\":0}", "health: empty vault");
    VaultHealth q;
    q.weak_ids = {"a\"b"};
    CHECK(vault_health_json(q).find("[\"a\\\"b\"]") != std::string::npos, "health: ids are JSON escaped");

    // ---- A68 TOTP: RFC 6238 appendix B, SHA1, secret "12345678901234567890" ----
    const std::string sec = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
    CHECK(totp_code(sec, 59, 8) == "94287082", "totp: RFC t=59");
    CHECK(totp_code(sec, 1111111109, 8) == "07081804", "totp: RFC t=1111111109 (leading zero)");
    CHECK(totp_code(sec, 1111111111, 8) == "14050471", "totp: RFC t=1111111111");
    CHECK(totp_code(sec, 1234567890, 8) == "89005924", "totp: RFC t=1234567890");
    CHECK(totp_code(sec, 2000000000, 8) == "69279037", "totp: RFC t=2000000000");
    CHECK(totp_code(sec, 20000000000LL, 8) == "65353130", "totp: RFC t=20000000000");
    CHECK(totp_code(sec, 59) == "287082" && totp_code(sec, 59, 7) == "4287082", "totp: 6 and 7 digit truncations");
    CHECK(totp_code(sec, 59) == totp_code(sec, 30) && totp_code(sec, 59) != totp_code(sec, 60), "totp: 30 s steps");
    CHECK(totp_code(sec, 59, 8, 60) == totp_code(sec, 0, 8, 60), "totp: custom period");
    // base32 variants: lower case, spaces, hyphens, padding present or missing
    CHECK(totp_code("gezd gnbv gy3t qojq gezd gnbv gy3t qojq", 59, 8) == "94287082", "totp: lower case + spaces");
    CHECK(totp_code("GEZDGNBV-GY3TQOJQ-GEZDGNBV-GY3TQOJQ", 59, 8) == "94287082", "totp: hyphens");
    CHECK(totp_code("MFRGGZDFMY", 59, 8) == totp_code("MFRGGZDFMY======", 59, 8) && !totp_code("MFRGGZDFMY", 59, 8).empty(),
          "totp: padding optional");
    std::string raw;
    CHECK(totp_base32_decode("MZXW6===", raw) && raw == "foo" && totp_base32_decode("MZXW6", raw) && raw == "foo" &&
              totp_base32_decode("MZXW6YQ=", raw) && raw == "foob" && totp_base32_decode("MZXW6YQ", raw) && raw == "foob",
          "totp: base32 RFC 4648 vectors with and without padding");
    CHECK(totp_code("", 59).empty() && totp_code("!!!!", 59).empty() && totp_code("ABC1", 59).empty() &&
              totp_code("AB=CD", 59).empty() && totp_code("====", 59).empty(),
          "totp: invalid secret gives empty");
    CHECK(totp_code(sec, 59, 5).empty() && totp_code(sec, 59, 9).empty() && totp_code(sec, 59, 6, 0).empty() &&
              totp_code(sec, 59, 6, -30).empty() && totp_code(sec, -1).empty(),
          "totp: invalid digits/period/time gives empty");
    CHECK(totp_seconds_left(0) == 30 && totp_seconds_left(1) == 29 && totp_seconds_left(29) == 1 &&
              totp_seconds_left(30) == 30 && totp_seconds_left(59, 60) == 1 && totp_seconds_left(5, 0) == 0 &&
              totp_seconds_left(-1) == 1,
          "totp: seconds left");

    std::string s_secret, s_issuer, s_account;
    int s_digits = 0, s_period = 0;
    CHECK(parse_otpauth_uri("otpauth://totp/Example:alice@example.com?secret=gezd-gnbv gy3t&issuer=Example&period=60&digits=8",
                            s_secret, s_issuer, s_account, s_digits, s_period) &&
              s_secret == "GEZDGNBVGY3T" && s_issuer == "Example" && s_account == "alice@example.com" && s_digits == 8 &&
              s_period == 60,
          "otpauth: full uri");
    CHECK(parse_otpauth_uri("OTPAUTH://TOTP/ACME%20Co%3Ajohn.doe%40email.com?secret=JBSWY3DPEHPK3PXP&issuer=ACME%20Co&algorithm=sha1",
                            s_secret, s_issuer, s_account, s_digits, s_period) &&
              s_secret == "JBSWY3DPEHPK3PXP" && s_issuer == "ACME Co" && s_account == "john.doe@email.com" &&
              s_digits == 6 && s_period == 30,
          "otpauth: percent decoding, defaults, case-insensitive scheme");
    CHECK(parse_otpauth_uri("otpauth://totp/bob?secret=JBSWY3DPEHPK3PXP===", s_secret, s_issuer, s_account, s_digits, s_period) &&
              s_issuer.empty() && s_account == "bob" && s_secret == "JBSWY3DPEHPK3PXP",
          "otpauth: no issuer, padded secret normalized");
    CHECK(parse_otpauth_uri("otpauth://totp/Old:bob?secret=JBSWY3DPEHPK3PXP&issuer=New", s_secret, s_issuer, s_account,
                            s_digits, s_period) && s_issuer == "New" && s_account == "bob",
          "otpauth: issuer parameter wins");
    const std::string keep = "KEEP";
    s_secret = keep;
    for (const char* bad : {"otpauth://hotp/x?secret=JBSWY3DPEHPK3PXP&counter=1", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA256",
                            "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA512", "otpauth://totp/x", "otpauth://totp/x?secret=!!",
                            "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&digits=5", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&digits=9",
                            "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&period=0", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&period=abc",
                            "otpauth://totp/%zz?secret=JBSWY3DPEHPK3PXP", "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&issuer=%4",
                            "https://totp/x?secret=JBSWY3DPEHPK3PXP", "otpauth://totp?secret=JBSWY3DPEHPK3PXP", "", "otpauth://"}) {
        CHECK(!parse_otpauth_uri(bad, s_secret, s_issuer, s_account, s_digits, s_period), std::string("otpauth: rejected: ") + bad);
    }
    CHECK(s_secret == keep, "otpauth: outputs untouched on failure");
#endif

    // ---- A80 export ----
    std::vector<VaultEntry> ev = {
        {"1", "example.com", "alice", "pa,ss"},
        {"2", "b.test", "bob \"B\"", "line1\nline2\r\nend"},
        {"3", "c.test", "+420123", "=cmd|' /C calc'!A0\"'"},
        {"4", "d.test", "plain", "  spaced  "},
        {"5", "e.test", "", "only-pass"},
    };
    std::string csv = export_vault_csv(ev);
    CHECK(csv.rfind("name,url,username,password,note\r\n", 0) == 0, "export: header");
    CHECK(csv.find("example.com,https://example.com,alice,\"pa,ss\",\r\n") != std::string::npos, "export: comma quoted");
    CHECK(csv.find("\"bob \"\"B\"\"\"") != std::string::npos, "export: quotes doubled");
    CHECK(csv.find("\"line1\nline2\r\nend\"") != std::string::npos, "export: CR/LF quoted");
    CHECK(csv.find(",+420123,\"=cmd|' /C calc'!A0\"\"'\",") != std::string::npos, "export: no formula prefix on username or password");
    CHECK(export_vault_csv({}) == "name,url,username,password,note\r\n", "export: empty vault is header only");
    std::vector<data_import::ImportedLogin> back = data_import::parse_passwords_csv(csv);
    CHECK(back.size() == ev.size(), "export: all rows re-import");
    for (size_t i = 0; i < ev.size() && i < back.size(); ++i) {
        CHECK(back[i].host == "https://" + ev[i].host && back[i].username == ev[i].username && back[i].password == ev[i].password,
              "export: round trip exact for row " + std::to_string(i));
    }

#if defined(__linux__)
    // ---- real vault sample: create, add, health, export, import into a second vault ----
    namespace fs = std::filesystem;
    const fs::path dir = test_tmp_path("horeyeus-logic-a-vault");
    fs::remove_all(dir);
    fs::create_directories(dir);
    passkeys::OpenSslCryptoBackend crypto;
    Vault a(crypto, dir / "a.bin");
    CHECK(a.create("correct horse battery").empty(), "vault sample: create");
    CHECK(a.add("one.test", "u1", "Xk9#mQ2!vL7@pR4$wT6%").empty() && a.add("two.test", "u2", "samepass-123").empty() &&
              a.add("three.test", "u3", "samepass-123").empty() && a.add("four.test", "u4", "abc").empty(),
          "vault sample: add");
    std::vector<VaultEntry> listed = a.list();
    CHECK(listed.size() == 4, "vault sample: list");
    VaultHealth vh = vault_health(listed);
    CHECK(vh.reused_ids.size() == 2 && vh.weak_ids.size() == 1, "vault sample: health counts");
    std::string vcsv = export_vault_csv(listed);
    Vault b(crypto, dir / "b.bin");
    CHECK(b.create("another master pass").empty(), "vault sample: second vault");
    data_import::ImportResult ir = data_import::apply_passwords_csv(vcsv, &b);
    CHECK(ir.error.empty() && ir.passwords == 4, "vault sample: CSV re-imports through apply_passwords_csv");
    std::vector<VaultEntry> bl = b.list();
    CHECK(bl.size() == 4 && bl[0].host == "one.test" && bl[0].username == "u1" && bl[0].password == "Xk9#mQ2!vL7@pR4$wT6%" &&
              bl[3].password == "abc",
          "vault sample: entries identical after round trip");
    Vault::wipe(vcsv);
    Vault::wipe(listed);
    Vault::wipe(bl);
    fs::remove_all(dir);
#endif
    return 0;
}

#if defined(__linux__)
static std::string logic_a_slurp(const std::filesystem::path& f) {
    std::ifstream in(f, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Decrypts a vault file with the master password and returns the entries JSON ("" on failure).
static std::string logic_a_vault_plain(horeyeus::passkeys::CryptoBackend& crypto, const std::filesystem::path& f,
                                       const std::string& master) {
    using namespace horeyeus;
    const std::string raw = logic_a_slurp(f);
    if (raw.size() < 52) return std::string();
    passkeys::Bytes file(raw.begin(), raw.end());
    const passkeys::Bytes salt(file.begin() + 8, file.begin() + 24);
    passkeys::Bytes key, plain;
    if (!crypto.pbkdf2_sha256(master, salt, Vault::kIterations, 32, key)) return std::string();
    const passkeys::Bytes aad(file.begin(), file.begin() + 24);
    const passkeys::Bytes iv(file.begin() + 24, file.begin() + 36);
    const passkeys::Bytes ct(file.begin() + 36, file.end());
    if (!crypto.aes256gcm_decrypt(key, iv, aad, ct, plain)) return std::string();
    return std::string(plain.begin(), plain.end());
}

static int logic_a_totp_storage_tests() {
    using namespace horeyeus;
    namespace fs = std::filesystem;
    const fs::path dir = test_tmp_path("horeyeus-logic-a-totp");
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string master = "correct horse battery";
    const std::string sec = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
    passkeys::OpenSslCryptoBackend crypto;

    // A vault file written by the pre-2FA format: entries JSON with only id/host/user/pass.
    {
        const fs::path f = dir / "old.bin";
        passkeys::Bytes salt(16), iv(12), key, ct;
        for (size_t i = 0; i < salt.size(); ++i) salt[i] = static_cast<uint8_t>(i + 1);
        for (size_t i = 0; i < iv.size(); ++i) iv[i] = static_cast<uint8_t>(0x40 + i);
        CHECK(crypto.pbkdf2_sha256(master, salt, Vault::kIterations, 32, key), "totp: derive key for the old-format file");
        const std::string json = "[{\"id\":\"oldid1\",\"host\":\"old.test\",\"user\":\"olduser\",\"pass\":\"oldpass-123\"},"
                                 "{\"id\":\"oldid2\",\"host\":\"two.test\",\"user\":\"\",\"pass\":\"p2\"}]";
        const char magic[] = "HYVAULT1";
        passkeys::Bytes file(magic, magic + 8);
        file.insert(file.end(), salt.begin(), salt.end());
        const passkeys::Bytes aad = file;
        const passkeys::Bytes plain(json.begin(), json.end());
        CHECK(crypto.aes256gcm_encrypt(key, iv, aad, plain, ct), "totp: encrypt the old-format file");
        file.insert(file.end(), iv.begin(), iv.end());
        file.insert(file.end(), ct.begin(), ct.end());
        { std::ofstream out(f, std::ios::binary); out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size())); }
        Vault v(crypto, f);
        CHECK(v.unlock(master).empty(), "totp: old-format vault unlocks");
        std::vector<VaultEntry> e = v.list();
        CHECK(e.size() == 2 && e[0].id == "oldid1" && e[0].host == "old.test" && e[0].username == "olduser" &&
                  e[0].password == "oldpass-123" && e[0].totp.empty() && !e[0].has_totp() && !e[1].has_totp(),
              "totp: old-format entries load identically with no secret");
        CHECK(v.totp_now("oldid1", 59).empty(), "totp: no secret gives no code");
        CHECK(v.set_totp("oldid1", sec), "totp: set on an old-format vault");
        e = v.list();
        CHECK(e.size() == 2 && e[0].password == "oldpass-123" && e[1].password == "p2" && e[0].has_totp() && !e[1].has_totp(),
              "totp: other fields and entries intact after set");
    }

    // Vault created by the current code path.
    const fs::path f = dir / "v.bin";
    Vault v(crypto, f);
    CHECK(v.create(master).empty(), "totp: create");
    CHECK(v.add("one.test", "alice", "Xk9#mQ2!vL7@pR4$wT6%").empty() && v.add("two.test", "bob", "Another-Pass-77").empty(),
          "totp: add");
    std::vector<VaultEntry> list = v.list();
    CHECK(list.size() == 2, "totp: two entries");
    const std::string id1 = list[0].id, id2 = list[1].id;
    std::string plain0 = logic_a_vault_plain(crypto, f, master);
    CHECK(!plain0.empty() && plain0.find("totp") == std::string::npos, "totp: a vault without secrets has no totp key");

    // set, reload from disk, code matches totp_code
    CHECK(v.set_totp(id1, "gezd-gnbv gy3t qojq gezd-gnbv gy3t qojq=") , "totp: set a bare secret (spaces, hyphens, padding)");
    CHECK(v.totp_now(id1, 59) == totp_code(sec, 59) && v.totp_now(id1, 59) == "287082", "totp: totp_now matches totp_code");
    CHECK(v.totp_now(id1, 1111111109) == totp_code(sec, 1111111109), "totp: another time step");
    CHECK(v.totp_now(id2, 59).empty() && v.totp_now("nope", 59).empty(), "totp: no secret or unknown id gives empty");
    {
        Vault r(crypto, f);
        CHECK(r.unlock(master).empty(), "totp: reload unlock");
        std::vector<VaultEntry> e = r.list();
        CHECK(e.size() == 2 && e[0].id == id1 && e[0].totp == sec && e[0].has_totp() && !e[1].has_totp(),
              "totp: secret normalized and persisted");
        CHECK(r.totp_now(id1, 1234567890) == totp_code(sec, 1234567890), "totp: code after reload");
    }
    std::string plain1 = logic_a_vault_plain(crypto, f, master);
    CHECK(plain1.find("\"totp\":\"" + sec + "\"") != std::string::npos, "totp: key written when set");

    // update keeps the secret; add of another entry keeps it
    CHECK(v.update(id1, "one.test", "alice2", "New-Password-Value-9").empty(), "totp: update username and password");
    CHECK(v.update(id1, "one.test", "alice3", "").empty(), "totp: update with empty password");
    CHECK(v.add("three.test", "carol", "Third-Pass-123").empty(), "totp: add another");
    std::vector<VaultEntry> after = v.list();
    CHECK(after.size() == 3 && after[0].username == "alice3" && after[0].password == "New-Password-Value-9" &&
              after[0].totp == sec && !after[1].has_totp() && !after[2].has_totp(),
          "totp: update and add keep the secret");
    CHECK(v.totp_now(id1, 59) == "287082", "totp: code still works after update");

    // invalid input rejected, file untouched
    const std::string before = logic_a_slurp(f);
    CHECK(!v.set_totp(id1, "not base32 !!") && !v.set_totp(id1, "ABC1") && !v.set_totp(id1, "====") &&
              !v.set_totp(id1, "   ") && !v.set_totp(id1, std::string(2000, 'A')),
          "totp: invalid secrets rejected");
    CHECK(!v.set_totp(id1, "otpauth://hotp/x?secret=JBSWY3DPEHPK3PXP&counter=1") &&
              !v.set_totp(id1, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&algorithm=SHA256") &&
              !v.set_totp(id1, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&digits=8") &&
              !v.set_totp(id1, "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP&period=60") && !v.set_totp(id1, "otpauth://totp/x"),
          "totp: bad or non-default otpauth uris rejected");
    CHECK(!v.set_totp("nope", sec) && !v.set_totp("nope", ""), "totp: unknown id rejected");
    CHECK(logic_a_slurp(f) == before, "totp: rejected input leaves the file byte-identical");
    CHECK(v.list()[0].totp == sec, "totp: secret survives rejected input");

    // otpauth uri
    CHECK(v.set_totp(id2, "otpauth://totp/Example:bob?secret=jbsw y3dp-ehpk3pxp&issuer=Example&digits=6&period=30"),
          "totp: set from an otpauth uri");
    CHECK(v.list()[1].totp == "JBSWY3DPEHPK3PXP" && v.totp_now(id2, 59) == totp_code("JBSWY3DPEHPK3PXP", 59),
          "totp: uri secret normalized");

    // the secret never reaches page-facing output
    std::vector<VaultEntry> now = v.list();
    CHECK(now[0].has_totp() && now[1].has_totp(), "totp: has_totp for pages");
    const std::string csv = export_vault_csv(now);
    const std::string hj = vault_health_json(vault_health(now));
    CHECK(csv.find(sec) == std::string::npos && csv.find("JBSWY3DPEHPK3PXP") == std::string::npos && csv.find("totp") == std::string::npos,
          "totp: not in the CSV export");
    CHECK(hj.find(sec) == std::string::npos && hj.find("JBSWY3DPEHPK3PXP") == std::string::npos, "totp: not in the health json");
    const std::string html = build_passwords_page_html(true, true, now, UserConfig{});
    CHECK(html.find(sec) == std::string::npos && html.find("JBSWY3DPEHPK3PXP") == std::string::npos, "totp: not in the passwords page html");

    // clear
    CHECK(v.set_totp(id1, ""), "totp: clear");
    CHECK(!v.list()[0].has_totp() && v.totp_now(id1, 59).empty() && v.list()[1].has_totp(), "totp: cleared only that entry");
    CHECK(v.set_totp(id2, ""), "totp: clear the other");
    const std::string plain2 = logic_a_vault_plain(crypto, f, master);
    CHECK(!plain2.empty() && plain2.find("totp") == std::string::npos, "totp: key disappears when all secrets are cleared");

    // locked / disabled
    v.lock();
    CHECK(!v.set_totp(id1, sec) && v.totp_now(id1, 59).empty(), "totp: locked vault refuses");
    Vault::wipe(now);
    Vault::wipe(list);
    Vault::wipe(after);
    fs::remove_all(dir);
    return 0;
}

#endif  // __linux__ (vault file and TOTP storage tests)

// [tabs] B51 A45 A96 A54: tab strip text helpers, drops and tab search (src/ui_tabs.hpp).
static int logic_a_ui_tabs_tests() {
    using namespace horeyeus;
    namespace ut = horeyeus::uitabs;
    // plain_line: one line, no control or direction characters, cut with an ellipsis.
    CHECK(ut::plain_line("  a\tb\nc\r\n d  ", 50) == "a b c d", "tabs: plain_line folds whitespace");
    CHECK(ut::plain_line("", 5).empty(), "tabs: plain_line empty");
    CHECK(ut::plain_line(std::string("a\0b", 3), 10) == "a b", "tabs: plain_line NUL is a space");
    CHECK(ut::plain_line("abcdefghij", 10) == "abcdefghij", "tabs: plain_line exact fit is not cut");
    CHECK(ut::plain_line("abcdefghijk", 10) == "abcdefghi\xE2\x80\xA6", "tabs: plain_line cut ends in an ellipsis");
    CHECK(ut::plain_line("a\xE2\x80\xAE" "b", 10) == "ab", "tabs: plain_line drops RLO");
    CHECK(ut::plain_line("a\xE2\x81\xA7" "b", 10) == "ab", "tabs: plain_line drops RLI");
    CHECK(ut::plain_line("a\xC2\x85" "b", 10) == "a b", "tabs: plain_line C1 control is a space");
    CHECK(ut::plain_line("a\xFF" "b", 10) == "a\xEF\xBF\xBD" "b", "tabs: plain_line invalid UTF-8 becomes U+FFFD");
    CHECK(ut::plain_line("a\xE2\x82", 10) == "a\xEF\xBF\xBD\xEF\xBF\xBD", "tabs: plain_line truncated sequence");
    {
        // 60 two-byte letters cut at 50 characters never splits a character.
        std::string s;
        for (int i = 0; i < 60; ++i) s += "\xC3\xA4";
        const std::string cut = ut::plain_line(s, 50);
        size_t n = 0;
        for (unsigned char c : cut) if ((c & 0xC0) != 0x80) ++n;
        CHECK(n == 50 && cut.size() == 49 * 2 + 3 && cut.compare(cut.size() - 3, 3, "\xE2\x80\xA6") == 0,
              "tabs: plain_line cuts on a character boundary");
    }
    CHECK(ut::plain_line("<b>x</b> &amp; _y_", 50) == "<b>x</b> &amp; _y_", "tabs: markup stays literal text");

    // B51: tooltip is title + URL as plain text.
    CHECK(ut::tab_tooltip("Title", "https://a.test/x") == "Title\nhttps://a.test/x", "tabs: tooltip title and url");
    CHECK(ut::tab_tooltip("", "https://a.test/x") == "https://a.test/x", "tabs: tooltip without title");
    CHECK(ut::tab_tooltip("https://a.test/x", "https://a.test/x") == "https://a.test/x", "tabs: tooltip same title and url");
    CHECK(ut::tab_tooltip("T", "") == "T", "tabs: tooltip without url");
    CHECK(ut::tab_tooltip("<big>T</big>\nline2", "u") == "<big>T</big> line2\nu", "tabs: tooltip title is one line, no markup handling");
    CHECK(ut::tab_tooltip(std::string(1000, 'x'), "u").size() <= 3 * ut::kTooltipTitleChars + 3, "tabs: tooltip title is capped");
    CHECK(ut::tab_tooltip("T", std::string(5000, 'y')).size() < 2 + 3 * ut::kTooltipUrlChars + 8, "tabs: tooltip url is capped");

    // A45: recently closed labels.
    CHECK(ut::recent_label("Hello", "https://a.test/") == "Hello", "tabs: recent label is the title");
    CHECK(ut::recent_label("", "https://a.test/") == "https://a.test/", "tabs: recent label falls back to the url");
    CHECK(ut::recent_label("", "") == "(untitled)", "tabs: recent label with nothing");
    CHECK(ut::recent_label(std::string(80, 'a'), "u") == std::string(49, 'a') + "\xE2\x80\xA6", "tabs: recent label cut to 50 characters");
    CHECK(ut::recent_label("a_b <i>c</i>", "u") == "a_b <i>c</i>", "tabs: recent label keeps markup and underscores literal");
    CHECK(ut::kRecentMenuEntries == 10, "tabs: recent menu has 10 entries");

    // A96: drop classification.
    using K = ut::DropAction::Kind;
    {
        auto a = ut::classify_drop("https://example.com/a?b=1");
        CHECK(a.kind == K::OpenUrl && a.value == "https://example.com/a?b=1", "tabs: drop https opens");
        a = ut::classify_drop("HTTP://Example.com");
        CHECK(a.kind == K::OpenUrl && a.value == "HTTP://Example.com", "tabs: drop scheme is case-insensitive");
        a = ut::classify_drop("file:///home/u/doc.pdf");
        CHECK(a.kind == K::OpenUrl, "tabs: drop file url opens");
        a = ut::classify_drop("# comment\r\nhttps://a.test/\r\nhttps://b.test/\r\n");
        CHECK(a.kind == K::OpenUrl && a.value == "https://a.test/", "tabs: uri-list opens its first address");
        a = ut::classify_drop("  https://a.test/  \n");
        CHECK(a.kind == K::OpenUrl && a.value == "https://a.test/", "tabs: drop address is trimmed");
        a = ut::classify_drop("javascript:alert(1)");
        CHECK(a.kind == K::Search && a.value == "javascript:alert(1)", "tabs: drop javascript: is searched, never opened");
        a = ut::classify_drop("data:text/html,<script>x</script>");
        CHECK(a.kind == K::Search, "tabs: drop data: is searched");
        a = ut::classify_drop("horeyeus://settings/");
        CHECK(a.kind == K::Search, "tabs: drop internal page is searched");
        a = ut::classify_drop("ftp://a.test/f");
        CHECK(a.kind == K::Search, "tabs: drop ftp is searched");
        a = ut::classify_drop("https://");
        CHECK(a.kind == K::Search, "tabs: drop bare scheme is searched");
        a = ut::classify_drop("https://a.test/ and more words");
        CHECK(a.kind == K::Search && a.value == "https://a.test/ and more words", "tabs: drop address followed by words is text");
        a = ut::classify_drop("rust borrow checker");
        CHECK(a.kind == K::Search && a.value == "rust borrow checker", "tabs: drop text is searched");
        a = ut::classify_drop("line one\nline two");
        CHECK(a.kind == K::Search && a.value == "line one line two", "tabs: multi-line text becomes one search");
        a = ut::classify_drop("");
        CHECK(a.kind == K::None, "tabs: empty drop does nothing");
        a = ut::classify_drop(" \n\t \r\n");
        CHECK(a.kind == K::None, "tabs: blank drop does nothing");
        a = ut::classify_drop("# only a comment");
        CHECK(a.kind == K::None, "tabs: comment-only drop does nothing");
        a = ut::classify_drop(std::string(100000, 'q'));
        CHECK(a.kind == K::Search && a.value.size() <= 3 * ut::kDropSearchMaxChars, "tabs: long text is capped");
        a = ut::classify_drop("https://a.test/" + std::string(5000, 'p'));
        CHECK(a.kind == K::Search, "tabs: over-long address is not opened");
        a = ut::classify_drop(std::string("https://a.test/\x01x", 17));
        CHECK(a.kind == K::Search, "tabs: control character in an address is not opened");
        a = ut::classify_drop("<script>alert(1)</script>");
        CHECK(a.kind == K::Search && a.value == "<script>alert(1)</script>", "tabs: markup is plain search text");
    }

    // A54: ranking.
    {
        std::vector<ut::TabEntry> t = {
            {"Inbox - Mail", "https://mail.example.com/"},
            {"Rust Programming Language", "https://www.rust-lang.org/"},
            {"New Tab", "horeyeus://home/"},
            {"Docs", "https://docs.rs/"},
        };
        auto all = ut::rank_tabs("", t);
        CHECK(all == std::vector<size_t>({0, 1, 2, 3}), "tabs: empty query lists every tab in strip order");
        auto r = ut::rank_tabs("rust", t);
        CHECK(!r.empty() && r[0] == 1, "tabs: rust finds the rust tab first");
        r = ut::rank_tabs("zzzz", t);
        CHECK(r.empty(), "tabs: no match gives nothing");
        r = ut::rank_tabs("mail", t);
        CHECK(!r.empty() && r[0] == 0, "tabs: title match ranks first");
        r = ut::rank_tabs("docs.rs", t);
        CHECK(!r.empty() && r[0] == 3, "tabs: address match finds the tab");
        r = ut::rank_tabs("RUST", t);
        CHECK(!r.empty() && r[0] == 1, "tabs: query is case-insensitive");
        std::vector<ut::TabEntry> many;
        for (int i = 0; i < 200; ++i) many.push_back({"Tab " + std::to_string(i), "https://x.test/" + std::to_string(i)});
        CHECK(ut::rank_tabs("", many).size() == ut::kTabSearchMaxResults, "tabs: result list is capped");
        CHECK(ut::rank_tabs("", many, 7).size() == 7, "tabs: explicit cap");
        std::vector<ut::TabEntry> tie = {{"abc", ""}, {"abc", ""}};
        CHECK(ut::rank_tabs("abc", tie) == std::vector<size_t>({0, 1}), "tabs: equal scores keep strip order");
    }

    // A55: groups.
    CHECK(ut::group_chip_label("") == "Group" && ut::group_chip_label("  \n ") == "Group", "tabs: unnamed group chip");
    CHECK(ut::group_chip_label("Work") == "Work", "tabs: chip shows the name");
    CHECK(ut::group_chip_label("A very long group name indeed") == "A very long gro\xE2\x80\xA6", "tabs: chip name cut to 16");
    CHECK(ut::group_chip_label("<b>x</b>") == "<b>x</b>", "tabs: chip name is plain text");
    CHECK(ut::clean_group_name(" a\tb\n") == "a b", "tabs: group name is one line");
    CHECK(ut::group_join_slot(5, {}) == 5, "tabs: join slot without other tabs stays");
    CHECK(ut::group_join_slot(5, {1, 2}) == 3, "tabs: tab from the right goes behind the group");
    CHECK(ut::group_join_slot(0, {2, 3}) == 3, "tabs: tab from the left goes to the last slot of the group");
    CHECK(ut::group_join_slot(2, {1, 3}) == 3, "tabs: tab between the group's tabs");
    CHECK(ut::group_tab_visible(false, false, false), "tabs: expanded group shows every tab");
    CHECK(ut::group_tab_visible(true, true, false) && ut::group_tab_visible(true, false, true), "tabs: collapsed group keeps first and current tab");
    CHECK(!ut::group_tab_visible(true, false, false), "tabs: collapsed group hides the others");
    {
        std::vector<ut::SessionTabInfo> strip = {{10, false, true}, {11, true, true}, {12, false, false}, {13, false, true}, {14, true, true}};
        CHECK(ut::session_order(strip) == std::vector<uint64_t>({11, 14, 10, 13}), "tabs: session order is pinned first, unsaveable tabs left out");
        std::vector<ut::SessionTabInfo> many;
        for (uint64_t i = 1; i <= 150; ++i) many.push_back({i, false, true});
        CHECK(ut::session_order(many).size() == 100, "tabs: session order is capped at 100");
        // groups go through serialize_by_position / parse_by_position with that order
        TabGroups g;
        const int a = g.create("Work");
        g.assign(10, a);
        g.assign(13, a);
        const std::string text = g.serialize_by_position(ut::session_order(strip));
        TabGroups back = TabGroups::parse_by_position(text, {101, 102, 103, 104});
        CHECK(back.tabs_in(back.groups().front()) == std::vector<uint64_t>({103, 104}) && back.name(back.groups().front()) == "Work",
              "tabs: groups survive a session round trip by position");
    }
    // A75: hover card.
    CHECK(ut::kHoverCardDelayMs == 600, "tabs: hover card delay");
    CHECK(ut::hover_snapshot_allowed("https://a.test/", false, false), "tabs: snapshot of a normal web tab");
    CHECK(ut::hover_snapshot_allowed("file:///x.html", false, false), "tabs: snapshot of a local file");
    CHECK(!ut::hover_snapshot_allowed("https://a.test/", true, false), "tabs: no snapshot for an isolated tab");
    CHECK(!ut::hover_snapshot_allowed("https://a.test/", false, true), "tabs: no snapshot for a Tor tab");
    for (const char* u : {"horeyeus://passwords/", "horeyeus://passkeys/", "horeyeus://account/", "horeyeus://ai/", "horeyeus://home/",
                          "about:blank", "data:text/html,x", "javascript:1", ""})
        CHECK(!ut::hover_snapshot_allowed(u, false, false), "tabs: no snapshot for an internal or odd address");
    CHECK(ut::hover_host("https://user:pw@www.example.com:8080/a/b?c#d") == "www.example.com", "tabs: hover host without user and port");
    CHECK(ut::hover_host("https://example.com") == "example.com", "tabs: hover host without path");
    CHECK(ut::hover_host("file:///x.html").empty() && ut::hover_host("about:blank").empty(), "tabs: no host for files");
    CHECK(ut::hover_host("http://[::1]:80/") == "[::1]:80", "tabs: ipv6 host kept as written");
    CHECK(ut::hover_snapshot_fresh(0) && ut::hover_snapshot_fresh(29) && !ut::hover_snapshot_fresh(30) && !ut::hover_snapshot_fresh(-1),
          "tabs: snapshot cache lasts 30 seconds");
    // Keybind: tab_search exists, is Ctrl+Shift+E and clashes with nothing.
    {
        const keybinds::Action* a = keybinds::find_action("tab_search");
        CHECK(a != nullptr && a->defaults.size() == 1 && a->defaults[0] == "ctrl+shift+e", "tabs: tab_search defaults to Ctrl+Shift+E");
        int uses = 0;
        for (const auto& act : keybinds::actions())
            for (const auto& c : act.defaults) if (c == "ctrl+shift+e") ++uses;
        CHECK(uses == 1, "tabs: Ctrl+Shift+E is bound to one action only");
    }
    return 0;
}

// [fix5] bookmark export is owner-only, the Quit action exists with Ctrl+Q and clashes with nothing.
static int logic_a_fix5_tests() {
    using namespace horeyeus;
    {
        const fs::path root = test_tmp_path("fix5-bm-export");
        fs::create_directories(root);
        BookmarkManager bm;
        bm.init(root.string());
        bm.add_or_update_page("https://example.com/", "Example");
        // A wide-open exports folder from an older build gets tightened.
        fs::create_directories(root / "exports");
#if !defined(_WIN32)  // POSIX file modes; Windows keeps the per-user profile ACLs
        ::chmod((root / "exports").c_str(), 0755);
#endif
        const std::string path = port::export_bookmarks_file(bm);
        CHECK(!path.empty() && fs::exists(path), "fix5: bookmark export wrote a file");
#if !defined(_WIN32)
        struct stat fst{}, dst{};
        CHECK(::stat(path.c_str(), &fst) == 0, "fix5: export file can be stat'ed");
        CHECK((fst.st_mode & 0777) == 0600, "fix5: exported file mode is 0600");
        CHECK(::stat((root / "exports").c_str(), &dst) == 0 && (dst.st_mode & 0777) == 0700, "fix5: exports folder mode is 0700");
#endif
        std::ifstream in(path);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("https://example.com/") != std::string::npos, "fix5: export file holds the bookmarks");
        // A second export in the same second does not overwrite or fail.
        const std::string path2 = port::export_bookmarks_file(bm);
#if !defined(_WIN32)
        CHECK(!path2.empty() && ::stat(path2.c_str(), &fst) == 0 && (fst.st_mode & 0777) == 0600, "fix5: second export is 0600 too");
#else
        CHECK(!path2.empty(), "fix5: second export works too");
#endif
    }
    {
        const keybinds::Action* a = keybinds::find_action("quit_app");
        CHECK(a != nullptr && a->defaults.size() == 1 && a->defaults[0] == "ctrl+q" && std::string(a->label) == "Quit Prowseir",
              "fix5: quit_app is 'Quit Prowseir' on Ctrl+Q");
        int uses = 0;
        for (const auto& act : keybinds::actions())
            for (const auto& c : act.defaults) if (keybinds::canonical(c) == "ctrl+q") ++uses;
        CHECK(uses == 1, "fix5: Ctrl+Q is bound to one action only");
        keybinds::Keymap km;
        CHECK(km.match(true, false, false, false, "q") == "quit_app", "fix5: pressing Ctrl+Q triggers quit_app");
    }
    return 0;
}

static int run_logic_a_tests() {
    if (logic_a_find_tests() != 0) return 1;
    if (logic_a_closed_tests() != 0) return 1;
    if (logic_a_password_tests() != 0) return 1;
    if (logic_a_vault_tests() != 0) return 1;
#if defined(__linux__)
    if (logic_a_totp_storage_tests() != 0) return 1;
#endif
    if (logic_a_ui_tabs_tests() != 0) return 1;  // [tabs]
    if (logic_a_fix5_tests() != 0) return 1;  // [fix5]
    return 0;
}
