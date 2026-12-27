// Tests for ideas unit "logic_c": tab groups (A14) and ABP -> WebKit content-blocker conversion (A15).
// Included by tests/test_suite.cpp after the CHECK macro.
#include <cctype>
#include "../src/filter_list.hpp"
#include "../src/tab_groups.hpp"
#include "../src/ui_life.hpp"
#include "../src/web_suggest.hpp"

namespace logic_c_test {

// ---- minimal strict JSON parser, to prove the converter output is valid JSON ----
struct J {
    char type = 0;  // 'n' null, 'b' bool, '#' number, 's' string, 'a' array, 'o' object
    std::string str;
    std::vector<J> arr;
    // Object members as two parallel vectors: std::vector<std::pair<std::string, J>> needs J complete (clang rejects it).
    std::vector<std::string> obj_keys;
    std::vector<J> obj_vals;
    const J* get(const std::string& k) const {
        for (size_t n = 0; n < obj_keys.size(); ++n)
            if (obj_keys[n] == k) return &obj_vals[n];
        return nullptr;
    }
};

struct JParser {
    const std::string& s;
    size_t i = 0;
    explicit JParser(const std::string& text) : s(text) {}
    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool lit(const char* w, char type, J& out) {
        size_t n = std::string(w).size();
        if (s.compare(i, n, w) != 0) return false;
        i += n;
        out.type = type;
        return true;
    }
    bool string(std::string& out) {
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        while (i < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"') {
                ++i;
                return true;
            }
            if (c < 0x20) return false;
            if (c == '\\') {
                ++i;
                if (i >= s.size()) return false;
                char e = s[i];
                if (e == 'u') {
                    if (i + 4 >= s.size()) return false;
                    for (int k = 1; k <= 4; ++k)
                        if (!isxdigit(static_cast<unsigned char>(s[i + k]))) return false;
                    out += '?';
                    i += 5;
                    continue;
                }
                if (std::string("\"\\/bfnrt").find(e) == std::string::npos) return false;
                out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e;
                ++i;
                continue;
            }
            out += static_cast<char>(c);
            ++i;
        }
        return false;
    }
    bool value(J& out, int depth = 0) {
        if (depth > 64) return false;
        ws();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') {
            ++i;
            out.type = 'o';
            ws();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            for (;;) {
                ws();
                std::string k;
                if (!string(k)) return false;
                ws();
                if (i >= s.size() || s[i] != ':') return false;
                ++i;
                J v;
                if (!value(v, depth + 1)) return false;
                out.obj_keys.push_back(std::move(k));
                out.obj_vals.push_back(std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return false;
            }
        }
        if (c == '[') {
            ++i;
            out.type = 'a';
            ws();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            for (;;) {
                J v;
                if (!value(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return false;
            }
        }
        if (c == '"') {
            out.type = 's';
            return string(out.str);
        }
        if (lit("true", 'b', out) || lit("false", 'b', out) || lit("null", 'n', out)) return true;
        size_t st = i;
        if (s[i] == '-') ++i;
        while (i < s.size() && isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i == st || (i == st + 1 && s[st] == '-')) return false;
        out.type = '#';
        return true;
    }
    bool parse(J& out) {
        if (!value(out)) return false;
        ws();
        return i == s.size();
    }
};

inline bool parse_json(const std::string& text, J& out) {
    JParser p(text);
    return p.parse(out);
}

// What WebKit's URLFilterParser accepts, as far as the converter could violate it.
inline bool url_filter_ok(const std::string& f) {
    if (f.empty()) return false;
    for (size_t i = 0; i < f.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(f[i]);
        if (c < 0x20 || c >= 0x7f) return false;
    }
    bool in_class = false;
    for (size_t i = 0; i < f.size(); ++i) {
        char c = f[i];
        if (c == '\\') {
            if (i + 1 >= f.size()) return false;
            char e = f[i + 1];
            if (isalnum(static_cast<unsigned char>(e))) return false;  // \d \w \s \b \1 ... unsupported
            ++i;
            continue;
        }
        if (in_class) {
            if (c == ']') in_class = false;
            continue;
        }
        if (c == '[') in_class = true;
        else if (c == '|' || c == '{' || c == '}') return false;
        else if (c == '(' && i + 1 < f.size() && f[i + 1] == '?') return false;
        else if (c == '^' && i != 0) return false;
        else if (c == '$' && i + 1 != f.size()) return false;
    }
    return !in_class;
}

inline std::vector<std::string> action_types(const J& root) {
    std::vector<std::string> t;
    for (const J& r : root.arr) t.push_back(r.get("action")->get("type")->str);
    return t;
}

inline std::string url_filter_of(const J& rule) {
    return rule.get("trigger")->get("url-filter")->str;
}

inline bool has_str(const J* arr, const std::string& v) {
    if (!arr) return false;
    for (const J& x : arr->arr)
        if (x.str == v) return true;
    return false;
}

}  // namespace logic_c_test

static int run_logic_c_tests() {
    using horeyeus::TabGroups;
    using namespace logic_c_test;

    // ==================== A14: tab groups ====================
    {
        TabGroups g;
        int a = g.create("Work");
        int b = g.create("Fun");
        CHECK(a > 0 && b > 0 && a != b, "tab groups: ids are unique and positive");
        CHECK(g.groups() == (std::vector<int>{a, b}), "tab groups: groups() in creation order");
        CHECK(g.name(a) == "Work" && g.name(b) == "Fun", "tab groups: names");
        CHECK(g.name(999) == "" && !g.collapsed(999) && g.tabs_in(999).empty(), "tab groups: unknown group is empty");
        CHECK(!g.group_of(1).has_value(), "tab groups: ungrouped tab has no group");

        g.assign(10, a);
        g.assign(11, a);
        g.assign(12, b);
        CHECK(g.group_of(10) == a && g.group_of(12) == b, "tab groups: assign");
        CHECK(g.tabs_in(a) == (std::vector<uint64_t>{10, 11}), "tab groups: tabs_in keeps assignment order");
        g.assign(10, a);
        CHECK(g.tabs_in(a) == (std::vector<uint64_t>{10, 11}), "tab groups: re-assign to the same group keeps order");

        // move: a tab lives in at most one group
        g.assign(10, b);
        CHECK(g.group_of(10) == b, "tab groups: assign moves the tab");
        CHECK(g.tabs_in(b) == (std::vector<uint64_t>{12, 10}), "tab groups: moved tab goes to the end");
        CHECK(g.tabs_in(a) == (std::vector<uint64_t>{11}), "tab groups: moved tab left its old group");

        // auto-delete when the last tab leaves, by move and by unassign
        g.assign(11, b);
        CHECK(g.groups() == (std::vector<int>{b}), "tab groups: group deleted when its last tab is moved away");
        CHECK(g.name(a).empty() && g.tabs_in(a).empty(), "tab groups: deleted group is gone");
        g.unassign(12);
        g.unassign(10);
        CHECK(g.groups() == (std::vector<int>{b}), "tab groups: group stays while tabs remain");
        g.unassign(11);
        CHECK(g.groups().empty(), "tab groups: group deleted when its last tab is unassigned");
        g.unassign(11);  // no-op
        int c = g.create("Again");
        CHECK(c != a && c != b, "tab groups: ids are never reused");

        // unknown group does nothing
        g.assign(50, 12345);
        CHECK(!g.group_of(50).has_value(), "tab groups: assign to unknown group does nothing");
        g.assign(51, c);
        g.assign(51, 12345);
        CHECK(g.group_of(51) == c, "tab groups: failed assign leaves the tab where it was");
        g.rename(12345, "x");
        g.set_collapsed(12345, true);
        CHECK(g.groups() == (std::vector<int>{c}), "tab groups: ops on unknown group are ignored");

        // an empty, freshly created group survives
        int d = g.create("Empty");
        CHECK(g.groups() == (std::vector<int>{c, d}), "tab groups: new empty group exists");

        // remove ungroups the tabs
        g.remove(c);
        CHECK(!g.group_of(51).has_value() && g.groups() == (std::vector<int>{d}), "tab groups: remove ungroups tabs");

        g.rename(d, "Renamed");
        g.set_collapsed(d, true);
        CHECK(g.name(d) == "Renamed" && g.collapsed(d), "tab groups: rename and collapse");
        g.set_collapsed(d, false);
        CHECK(!g.collapsed(d), "tab groups: expand");
    }
    {
        TabGroups g;
        std::vector<int> ids;
        for (int i = 0; i < 20; ++i) ids.push_back(g.create("g"));
        bool ok = true;
        for (int id : ids) {
            int ci = g.color_index(id);
            ok = ok && ci >= 0 && ci <= 7 && ci == g.color_index(id);
        }
        CHECK(ok, "tab groups: color_index within 0..7 and stable");
        CHECK(g.color_index(ids[0]) != g.color_index(ids[1]), "tab groups: neighbours get different colours");
        CHECK(g.color_index(ids[0]) == g.color_index(ids[8]), "tab groups: colours wrap after 8");
        CHECK(g.color_index(424242) >= 0 && g.color_index(424242) <= 7 && g.color_index(-5) == 0 &&
                  g.color_index(0) == 0,
              "tab groups: color_index of odd ids stays in range");
    }

    // round trip by id, including hostile names
    {
        TabGroups g;
        std::string nasty = std::string("a b\n\"q\"\\ \t\r\xff\x00 end", 17);
        nasty += "\xe2\x82\xac ";
        int a = g.create(nasty);
        int b = g.create("");
        int c = g.create("Third");
        g.assign(100, a);
        g.assign(5, a);
        g.assign(7, c);
        g.set_collapsed(a, true);
        g.remove(b);
        int d = g.create("after");
        std::string s = g.serialize();
        TabGroups r = TabGroups::parse(s);
        CHECK(r.groups() == g.groups(), "tab groups: round trip keeps the groups");
        CHECK(r.name(a) == nasty, "tab groups: round trip keeps names with any bytes");
        CHECK(r.collapsed(a) && !r.collapsed(c), "tab groups: round trip keeps collapsed");
        CHECK(r.tabs_in(a) == (std::vector<uint64_t>{100, 5}), "tab groups: round trip keeps tab order");
        CHECK(r.group_of(7) == c && !r.group_of(8).has_value(), "tab groups: round trip keeps membership");
        CHECK(r.color_index(c) == g.color_index(c), "tab groups: round trip keeps colours");
        int e = r.create("new");
        CHECK(e != a && e != b && e != c && e != d, "tab groups: ids stay unique after parse, even removed ones");
        CHECK(r.serialize() == TabGroups::parse(r.serialize()).serialize(), "tab groups: serialize is stable");
        // the big id range survives
        TabGroups big;
        int bg = big.create("big");
        big.assign(18446744073709551615ULL, bg);
        CHECK(TabGroups::parse(big.serialize()).group_of(18446744073709551615ULL) == bg,
              "tab groups: uint64 max tab id round trips");
    }

    // round trip by position (tab ids change between runs)
    {
        TabGroups g;
        int a = g.create("A");
        int b = g.create("B");
        int gone = g.create("Gone");
        g.assign(900, a);
        g.assign(902, a);
        g.assign(901, b);
        g.assign(777, gone);  // tab not open at save time
        g.set_collapsed(b, true);
        std::vector<uint64_t> old_order = {900, 901, 902, 903};
        std::string s = g.serialize_by_position(old_order);
        std::vector<uint64_t> new_order = {11, 12, 13, 14, 15};
        TabGroups r = TabGroups::parse_by_position(s, new_order);
        CHECK(r.tabs_in(a) == (std::vector<uint64_t>{11, 13}), "tab groups: by-position restores group A on new ids");
        CHECK(r.tabs_in(b) == (std::vector<uint64_t>{12}) && r.collapsed(b), "tab groups: by-position restores B");
        CHECK(!r.group_of(14).has_value() && !r.group_of(900).has_value(), "tab groups: other tabs stay ungrouped");
        CHECK(r.groups() == (std::vector<int>{a, b}), "tab groups: group with no surviving tab is dropped");
        CHECK(r.name(a) == "A" && r.color_index(a) == g.color_index(a), "tab groups: by-position keeps name/colour");
        int n = r.create("n");
        CHECK(n != a && n != b && n != gone, "tab groups: ids not reused after by-position restore");
        // fewer tabs on restore: positions beyond the end are dropped, empty groups removed
        TabGroups r2 = TabGroups::parse_by_position(s, std::vector<uint64_t>{21});
        CHECK(r2.groups() == (std::vector<int>{a}) && r2.group_of(21) == a && r2.tabs_in(a).size() == 1,
              "tab groups: positions outside the new tab list are dropped, emptied groups removed");
        CHECK(TabGroups::parse_by_position(s, {}).groups().empty(), "tab groups: restore with no tabs is empty");
    }

    // malformed input never crashes and never invents data
    {
        const char* bad[] = {"",
                             "garbage",
                             "TG1",
                             "TG1\ng",
                             "TG1\ng x y z\nt a b\nt 1\nn\nn -5\n",
                             "TG1\ng 0 0 41\ng -1 0 41\ng 99999999999999999999 0 41\n",
                             "TG1\ng 1 0 zz\ng 1 0 4\n",
                             "TG1\ng 1 0 41\nt 5 2\nt 99999999999999999999 1\nt 5 1\nt 5 1\n",
                             "TG1\r\ng 1 0 41\r\nt 5 1\r\n",
                             "\x01\x02\xff\xfe",
                             "TG1\n\n\n   \n\xff\xff\n"};
        for (const char* text : bad) {
            TabGroups p = TabGroups::parse(text);
            TabGroups q = TabGroups::parse_by_position(text, std::vector<uint64_t>{1, 2, 3});
            (void)p.serialize();
            (void)q.serialize();
        }
        CHECK(TabGroups::parse("").groups().empty() && TabGroups::parse("garbage").groups().empty(),
              "tab groups: input without header gives an empty model");
        TabGroups p = TabGroups::parse(bad[7]);
        CHECK(p.groups() == (std::vector<int>{1}) && p.tabs_in(1) == (std::vector<uint64_t>{5}) &&
                  p.name(1) == "A",
              "tab groups: bad lines skipped, unknown group and duplicate tab ignored");
        TabGroups crlf = TabGroups::parse(bad[8]);
        CHECK(crlf.group_of(5) == 1, "tab groups: CRLF input is accepted");
        TabGroups dup = TabGroups::parse(bad[6]);
        CHECK(dup.groups() == (std::vector<int>{1}) && dup.name(1) == "", "tab groups: bad hex name becomes empty");
        TabGroups ids = TabGroups::parse(bad[5]);
        CHECK(ids.groups().empty(), "tab groups: invalid group ids dropped");
        int fresh = ids.create("x");
        CHECK(fresh > 0, "tab groups: usable after parsing garbage");
        // a huge declared next id must not overflow create()
        TabGroups huge = TabGroups::parse("TG1\nn 2147483646\n");
        int h1 = huge.create("a");
        int h2 = huge.create("b");
        CHECK(h1 > 0 && h2 == 0, "tab groups: exhausted id space returns 0 instead of overflowing");
    }

    // ==================== A15: filter list conversion ====================
    {
        CHECK(horeyeus::abp_to_content_rules_json("") == "[]", "filter list: empty input gives []");
        size_t sk = 99;
        CHECK(horeyeus::abp_to_content_rules_json("\n\n  \n", 10, &sk) == "[]" && sk == 0,
              "filter list: blank lines give [] and no skips");
        CHECK(horeyeus::count_rules("[]") == 0 && horeyeus::count_rules("") == 0 &&
                  horeyeus::count_rules("{\"a\":1}") == 0,
              "filter list: count_rules of empty / non-array");
        CHECK(horeyeus::count_rules("[{\"a\":{\"b\":[{},{}]}},{\"s\":\"}{\\\"}\"}, {}]") == 3,
              "filter list: count_rules counts top-level objects only and respects strings");
    }
    {
        // each rule kind
        std::string txt =
            "[Adblock Plus 2.0]\n"
            "! Title: test\n"
            "||ads.example.com^\n"
            "||tracker.net/pixel.gif\n"
            "|https://start.example/ads\n"
            "/banner/*/img^\n"
            "ad-frame.|\n"
            "||cdn.example^$third-party,script,image\n"
            "||own.example^$~third-party\n"
            "||dom.example^$domain=a.com|b.org\n"
            "||dom2.example^$domain=~c.com\n"
            "||x.example^$stylesheet,xmlhttprequest,font,media,popup\n"
            "||frame.example^$subdocument\n"
            "@@||ads.example.com/ok^\n"
            "##.banner-ad\n"
            "a.com,b.org##div.promo\n"
            "~c.com##.nag\n"
            "||case.example^$match-case\n";
        size_t skipped = 99;
        std::string json = horeyeus::abp_to_content_rules_json(txt, 50000, &skipped);
        J root;
        CHECK(parse_json(json, root) && root.type == 'a', "filter list: output is valid JSON");
        CHECK(root.arr.size() == 16 && horeyeus::count_rules(json) == 16, "filter list: every supported rule emitted");
        CHECK(skipped == 0, "filter list: nothing skipped in a fully supported list");
        bool all_ok = true;
        for (const J& r : root.arr) {
            all_ok = all_ok && r.get("trigger") && r.get("action") && url_filter_ok(url_filter_of(r));
        }
        CHECK(all_ok, "filter list: every url-filter stays inside WebKit's regex dialect");

        const J& r0 = root.arr[0];
        CHECK(url_filter_of(r0) == "^[^:]+://+([^:/]+\\.)?ads\\.example\\.com[^a-zA-Z0-9_.%-]",
              "filter list: ||domain^ -> anchored regex with separator");
        CHECK(r0.get("action")->get("type")->str == "block", "filter list: block action");
        CHECK(url_filter_of(root.arr[1]) == "^[^:]+://+([^:/]+\\.)?tracker\\.net/pixel\\.gif",
              "filter list: ||domain/path escapes dots");
        CHECK(url_filter_of(root.arr[2]) == "^https://start\\.example/ads", "filter list: |https start anchor");
        CHECK(url_filter_of(root.arr[3]) == "/banner/.*/img[^a-zA-Z0-9_.%-]",
              "filter list: substring with * and ^ (no anchors)");
        CHECK(url_filter_of(root.arr[4]) == "ad-frame\\.$", "filter list: trailing | gives $");
        const J* t5 = root.arr[5].get("trigger");
        CHECK(has_str(t5->get("load-type"), "third-party") && has_str(t5->get("resource-type"), "script") &&
                  has_str(t5->get("resource-type"), "image"),
              "filter list: $third-party + script + image");
        CHECK(has_str(root.arr[6].get("trigger")->get("load-type"), "first-party"),
              "filter list: $~third-party -> first-party");
        const J* t7 = root.arr[7].get("trigger");
        CHECK(has_str(t7->get("if-domain"), "*a.com") && has_str(t7->get("if-domain"), "*b.org") &&
                  !t7->get("unless-domain"),
              "filter list: $domain= includes use if-domain with *domain");
        const J* t8 = root.arr[8].get("trigger");
        CHECK(has_str(t8->get("unless-domain"), "*c.com") && !t8->get("if-domain"),
              "filter list: $domain=~x uses unless-domain");
        const J* t9 = root.arr[9].get("trigger");
        CHECK(has_str(t9->get("resource-type"), "style-sheet") && has_str(t9->get("resource-type"), "raw") &&
                  has_str(t9->get("resource-type"), "font") && has_str(t9->get("resource-type"), "media") &&
                  has_str(t9->get("resource-type"), "popup"),
              "filter list: resource types map to WebKit names");
        const J* t10 = root.arr[10].get("trigger");
        CHECK(has_str(t10->get("resource-type"), "document") && has_str(t10->get("load-type"), "third-party"),
              "filter list: subdocument -> document limited to third-party");

        // order: blocks, then hides, then exceptions last
        std::vector<std::string> types = action_types(root);
        CHECK(types.back() == "ignore-previous-rules", "filter list: exception rule is last");
        size_t last_non_exception = 0;
        for (size_t i = 0; i < types.size(); ++i)
            if (types[i] != "ignore-previous-rules") last_non_exception = i;
        CHECK(last_non_exception + 1 == types.size() - 1, "filter list: exceptions come after all other rules");
        const J& ex = root.arr.back();
        CHECK(url_filter_of(ex) == "^[^:]+://+([^:/]+\\.)?ads\\.example\\.com/ok[^a-zA-Z0-9_.%-]",
              "filter list: @@ rule keeps its pattern");

        // element hiding
        const J& h = root.arr[12];
        CHECK(h.get("action")->get("type")->str == "css-display-none" &&
                  h.get("action")->get("selector")->str == ".banner-ad" && url_filter_of(h) == ".*" &&
                  !h.get("trigger")->get("if-domain"),
              "filter list: generic ##selector");
        const J& h2 = root.arr[13];
        CHECK(h2.get("action")->get("selector")->str == "div.promo" &&
                  has_str(h2.get("trigger")->get("if-domain"), "*a.com") &&
                  has_str(h2.get("trigger")->get("if-domain"), "*b.org"),
              "filter list: a.com,b.org##selector uses if-domain");
        const J& h3 = root.arr[14];
        CHECK(has_str(h3.get("trigger")->get("unless-domain"), "*c.com"),
              "filter list: ~c.com##selector uses unless-domain");
        CHECK(root.arr[11].get("trigger")->get("url-filter-is-case-sensitive") != nullptr,
              "filter list: $match-case sets case sensitivity");
    }
    {
        // exception ordering when the exception comes first in the file
        std::string json = horeyeus::abp_to_content_rules_json("@@||good.example^\n||bad.example^\n##.x\n");
        J root;
        CHECK(parse_json(json, root) && root.arr.size() == 3, "filter list: exception-first list parses");
        std::vector<std::string> t = action_types(root);
        CHECK(t[0] == "block" && t[1] == "css-display-none" && t[2] == "ignore-previous-rules",
              "filter list: exception moved after block and hide rules");
    }
    {
        // skipped rules are counted, comments are not
        std::string txt =
            "! comment\n"
            "[Adblock Plus 2.0]\n"
            "\n"
            "/ads\\d+/\n"
            "||a.example^$csp=script-src 'none'\n"
            "||b.example^$redirect=noopjs\n"
            "||c.example^$removeparam=utm\n"
            "example.com#?#div:-abp-has(.x)\n"
            "example.com#@#.ad\n"
            "example.com##+js(aopr, foo)\n"
            "example.com##div:has-text(Ad)\n"
            "example.com#$#abort-on-property-read foo\n"
            "||d.example^$~script\n"
            "||e.example^$object\n"
            "||f.example^$domain=a.com|~b.com\n"
            "##.a{color:red}\n"
            "*\n"
            "||\xc3\xa4.example^\n"
            "||ok.example^\n";
        size_t skipped = 0;
        std::string json = horeyeus::abp_to_content_rules_json(txt, 50000, &skipped);
        J root;
        CHECK(parse_json(json, root), "filter list: skip list output is valid JSON");
        CHECK(root.arr.size() == 1 && url_filter_of(root.arr[0]).find("ok\\.example") != std::string::npos,
              "filter list: only the supported rule survives");
        CHECK(skipped == 15, "filter list: skipped counts unsupported rules only (not comments/blank/header)");
        // null skipped pointer is fine
        CHECK(horeyeus::abp_to_content_rules_json(txt) == json, "filter list: skipped pointer is optional");
    }
    {
        // cap
        std::string txt;
        for (int i = 0; i < 100; ++i) txt += "||site" + std::to_string(i) + ".example^\n";
        txt += "@@||site0.example/allowed\n";
        size_t skipped = 0;
        std::string json = horeyeus::abp_to_content_rules_json(txt, 10, &skipped);
        J root;
        CHECK(parse_json(json, root) && root.arr.size() == 10 && horeyeus::count_rules(json) == 10,
              "filter list: cap limits the number of rules");
        CHECK(skipped == 91, "filter list: over-cap rules count as skipped");
        CHECK(action_types(root).back() == "ignore-previous-rules", "filter list: exceptions survive the cap");
        CHECK(horeyeus::abp_to_content_rules_json(txt, 0, &skipped) == "[]" && skipped == 101,
              "filter list: cap 0 gives []");
    }
    {
        // hostile input: always valid JSON, regex stays safe
        std::string txt;
        txt += "##div[title=\"a\\\"b\"]\n";
        txt += "##a[href='x\\y']::after\n";
        txt += "##.caf\xc3\xa9 \xe2\x82\xac\n";
        txt += "##.bad\xff\xfe\n";
        txt += "##.ctl\x01x\n";
        txt += "||quo\"te.example^\n";
        txt += "||back\\slash.example^\n";
        txt += "||uni\xe2\x82\xac.example^\n";
        txt += "/tab\there\n";
        txt += "||brk[et](paren){brace}+plus?q|pipe\n";
        txt += "||x.example^$domain=\"quote\".com\n";
        txt += "||y.example^$domain=a\\b.com\n";
        txt += "a\"b.com##.x\n";
        txt += "||\\u0041.example^\n";
        txt += "|||triple\n";
        txt += "||dbl.example^^**\n";
        txt += "||e.example/*.js|\n";
        txt += std::string("||nul") + std::string(1, '\0') + "byte.example^\n";
        size_t skipped = 0;
        std::string json = horeyeus::abp_to_content_rules_json(txt, 50000, &skipped);
        J root;
        CHECK(parse_json(json, root) && root.type == 'a', "filter list: hostile input still yields valid JSON");
        bool all_ok = true;
        for (const J& r : root.arr) all_ok = all_ok && url_filter_ok(url_filter_of(r));
        CHECK(all_ok, "filter list: hostile input keeps every url-filter inside WebKit's dialect");
        bool has_quote_selector = false, has_unicode_selector = false;
        for (const J& r : root.arr) {
            const J* sel = r.get("action")->get("selector");
            if (sel && sel->str == "div[title=\"a\\\"b\"]") has_quote_selector = true;
            if (sel && sel->str.find("caf\xc3\xa9") != std::string::npos) has_unicode_selector = true;
        }
        CHECK(has_quote_selector, "filter list: quotes and backslashes in a selector round-trip through JSON");
        CHECK(has_unicode_selector, "filter list: unicode selector is kept as valid UTF-8");
        CHECK(json.find('\xff') == std::string::npos && json.find('\x01') == std::string::npos &&
                  json.find('\0') == std::string::npos,
              "filter list: invalid UTF-8 and control bytes never reach the output");
        CHECK(skipped > 0, "filter list: hostile rules are skipped and counted");
        // the escaped metacharacter rule is emitted with escapes
        bool found_escaped = false;
        for (const J& r : root.arr) {
            std::string f = url_filter_of(r);
            if (f.find("brk\\[et\\]\\(paren\\)\\{brace\\}\\+plus\\?q") != std::string::npos) found_escaped = true;
        }
        CHECK(found_escaped, "filter list: regex metacharacters are escaped");
        // "||dbl.example^^**" collapses its stars; leading ** is trimmed for substring rules
        std::string j2 = horeyeus::abp_to_content_rules_json("**ads**\n||x.example^*\n");
        J r2;
        CHECK(parse_json(j2, r2) && r2.arr.size() == 2 && url_filter_of(r2.arr[0]) == "ads" &&
                  url_filter_of(r2.arr[1]) == "^[^:]+://+([^:/]+\\.)?x\\.example[^a-zA-Z0-9_.%-]",
              "filter list: redundant leading/trailing wildcards are trimmed");
    }
    {
        // many rules with CRLF line endings and trailing whitespace
        std::string txt = "||a.example^  \r\n||b.example^\r\n! c\r\n##.x \r\n";
        std::string json = horeyeus::abp_to_content_rules_json(txt);
        J root;
        CHECK(parse_json(json, root) && root.arr.size() == 3 && horeyeus::count_rules(json) == 3,
              "filter list: CRLF and trailing spaces are handled");
    }

    // ==================== B64: should_query_web_suggest ====================
    {
        using horeyeus::should_query_web_suggest;
        const char* yes[] = {"rust async await", "How to bake bread", "weather prague", "ab", "c++ templates",
                             "best laptop 2026", "python 3.12 release notes", "node.js tutorial for beginners",
                             "example.com review", "what is 3:1 ratio", "data: structures explained",
                             "\xe6\x97\xa5\xe6\x9c\xac", "caf\xc3\xa9 near me", "pneumonoultramicroscopicsilicovolcanoconiosis meaning",
                             "iphone15 pro max case", "3.14", "v1.5", "e.g", "  spaced   out   query  "};
        for (const char* q : yes)
            CHECK(should_query_web_suggest(q, false), std::string("suggest gate: ordinary search is asked: ") + q);
        const char* no[] = {"",
                            "a",
                            " a ",
                            "\xe6\x97",  // a lone... (one CJK char cut short, not 2 characters)
                            "https://example.com",
                            "HTTP://Example.com/Path",
                            "http:",
                            "mailto:me",
                            "javascript:alert(1)",
                            "data:text/html,hi",
                            "ftp://files.example",
                            "example.com",
                            "www.exam",
                            "www.",
                            "github.com/user/repo",
                            "sub.domain.example.co.uk/path?x=1#frag",
                            "example.com:8080/x",
                            "xn--bcher-kva.example",
                            "b\xc3\xbc" "cher.de",
                            "192.168.1.1",
                            "192.168.1",
                            "10.0.0.1:3000/admin",
                            "127.0.0.1",
                            "[::1]:8080",
                            "::1",
                            "fe80::1",
                            "localhost",
                            "localhost:3000",
                            "localhost/admin",
                            "app.localhost",
                            "intranet:8080",
                            "me@example.com",
                            "user:pass@host",
                            "reset password for bob@mail",
                            "@handle",
                            "abcdefghij1234567890",
                            "my key sk1234567890abcdefghij",
                            "0123456789abcdef0123456789abcdef",
                            "AbCdEfGhIjKlMnOpQrStUvWxYz0123456789+/==",
                            "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA1",
                            "perow://settings",
                            "goudp://host/room",
                            "go://x",
                            "file:///etc/hosts",
                            "about:blank",
                            "?w cats",
                            "?s cats",
                            "?b cats"};
        for (const char* q : no)
            CHECK(!should_query_web_suggest(q, false), std::string("suggest gate: not asked: ") + q);
        CHECK(!should_query_web_suggest("rust async await", true), "suggest gate: private or Tor tab never asks");
        std::string w200;
        for (int i = 0; i < 40; ++i) w200 += "word ";
        w200.pop_back();  // 199 bytes
        w200 += "xx";     // 201 bytes
        CHECK(!should_query_web_suggest(w200, false), "suggest gate: more than 200 bytes is never sent");
        w200.pop_back();
        CHECK(should_query_web_suggest(w200, false), "suggest gate: exactly 200 bytes is still fine");
        CHECK(!should_query_web_suggest(std::string(300, 'x'), false), "suggest gate: 300 bytes is never sent");
    }

    // ==================== web suggest timeout ====================
    {
        CHECK(horeyeus::kWebSuggestTimeoutMs == 800, "web suggest: timeout constant is 800 ms");
    }

    // ==================== [life] closed tabs on disk, unload, lazy restore, recovery, links, context menu ====================
    {
        namespace ul = horeyeus::ui_life;
        // item 1: closed tabs reach the disk only while tabs are kept across restarts
        CHECK(ul::closed_tabs_may_persist(true, false), "life: restore_tabs on -> the closed list may be written");
        CHECK(!ul::closed_tabs_may_persist(false, false), "life: restore_tabs off -> memory only");
        CHECK(!ul::closed_tabs_may_persist(true, true), "life: Tor for the whole browser -> memory only");
        CHECK(!ul::closed_tabs_may_persist(false, true), "life: both off -> memory only");
        for (const char* ok : {"https://example.org/a?b=c", "http://example.org/", "file:///home/x/doc.html"})
            CHECK(ul::closed_tab_address_ok(ok), std::string("life: closed address kept: ") + ok);
        for (const char* no : {"", "about:blank", "perow://home/", "perow://reskins/", "perow://page-info/", "goudp://host/room",
                               "go://x", "data:text/html,hi", "javascript:alert(1)", "https://a/\nb", "https://x/@internal:tok:y",
                               "ftp://example.org/"})
            CHECK(!ul::closed_tab_address_ok(no), std::string("life: closed address refused: ") + no);
        CHECK(!ul::closed_tab_address_ok("https://example.org/" + std::string(5000, 'a')), "life: a 5000 byte address is refused");

        // A77: unload verdicts
        {
            ul::UnloadFacts f;
            f.web_page = true;
            f.tab_count = 3;
            CHECK(ul::unload_verdict(f) == ul::UnloadVerdict::Ok, "life: plain background web tab unloads");
            f.current = true;
            CHECK(ul::unload_verdict(f) == ul::UnloadVerdict::Ok, "life: the current tab unloads when another tab exists");
            f.tab_count = 1;
            CHECK(ul::unload_verdict(f) == ul::UnloadVerdict::OnlyTab, "life: the only tab never unloads");
            f = ul::UnloadFacts();
            f.web_page = true;
            f.tab_count = 2;
            auto with = [&](auto setter) { ul::UnloadFacts g = f; setter(g); return ul::unload_verdict(g); };
            CHECK(with([](ul::UnloadFacts& g) { g.pinned = true; }) == ul::UnloadVerdict::Pinned, "life: pinned tab refused");
            CHECK(with([](ul::UnloadFacts& g) { g.playing_audio = true; }) == ul::UnloadVerdict::PlayingAudio, "life: audio tab refused");
            CHECK(with([](ul::UnloadFacts& g) { g.private_tab = true; }) == ul::UnloadVerdict::PrivateTab, "life: private tab refused");
            CHECK(with([](ul::UnloadFacts& g) { g.web_page = false; }) == ul::UnloadVerdict::NotWebPage, "life: built-in page refused");
            CHECK(with([](ul::UnloadFacts& g) { g.loading = true; }) == ul::UnloadVerdict::Loading, "life: loading tab refused");
            CHECK(with([](ul::UnloadFacts& g) { g.split_pane = true; }) == ul::UnloadVerdict::SplitPane, "life: split pane refused");
            CHECK(with([](ul::UnloadFacts& g) { g.already_unloaded = true; }) == ul::UnloadVerdict::AlreadyUnloaded, "life: unloaded tab refused");
            CHECK(std::string(ul::unload_refusal_text(ul::UnloadVerdict::Ok)).empty(), "life: Ok has no refusal text");
            for (auto v : {ul::UnloadVerdict::AlreadyUnloaded, ul::UnloadVerdict::NotWebPage, ul::UnloadVerdict::PrivateTab, ul::UnloadVerdict::Pinned,
                           ul::UnloadVerdict::PlayingAudio, ul::UnloadVerdict::Loading, ul::UnloadVerdict::SplitPane, ul::UnloadVerdict::OnlyTab})
                CHECK(*ul::unload_refusal_text(v) != 0, "life: every refusal has a text");
        }
        CHECK(ul::neighbour_to_select(0, {false}) == -1, "life: neighbour of a lone tab: none");
        CHECK(ul::neighbour_to_select(0, {false, false, false}) == 1, "life: neighbour prefers the right side");
        CHECK(ul::neighbour_to_select(2, {false, false, false}) == 1, "life: last tab falls back to the left neighbour");
        CHECK(ul::neighbour_to_select(1, {false, true, true, false}) == 0, "life: loaded left neighbour beats an unloaded right one");
        CHECK(ul::neighbour_to_select(1, {true, true, true}) == 2, "life: all unloaded -> the right neighbour");
        CHECK(ul::neighbour_to_select(2, {true, true, true}) == 1, "life: all unloaded, last tab -> the left neighbour");
        CHECK(ul::neighbour_to_select(5, {false, false}) == -1, "life: index out of range -> none");

        // A76: lazy restore
        CHECK(ul::starts_unloaded(false, false, true), "life: a restored background tab starts unloaded");
        CHECK(!ul::starts_unloaded(true, false, true), "life: the shown tab loads at once");
        CHECK(!ul::starts_unloaded(false, false, false), "life: tabs opened any other way load at once");
        CHECK(!ul::starts_unloaded(false, true, true), "life: private tabs are never lazy");
        CHECK(ul::lazy_tab_title("https://www.example.org/path?q=1") == "example.org", "life: lazy title is the site name");
        CHECK(ul::lazy_tab_title("https://user:pw@secret.example/x") == "secret.example", "life: lazy title never shows a password");
        CHECK(ul::lazy_tab_title("perow://settings/") == "settings", "life: lazy title of a built-in page");
        CHECK(ul::lazy_tab_title("") == "New Tab", "life: lazy title of nothing");
        CHECK(ul::lazy_tab_title("https://" + std::string(200, 'a') + ".org/").size() <= 60, "life: lazy title is short");
        CHECK(ul::session_address("https://a.org/", "https://a.org/", true, "") == "https://a.org/", "life: unloaded tab writes its pending address");
        CHECK(ul::session_address("about:blank", "https://a.org/", true, "about:blank") == "https://a.org/", "life: never about:blank for an unloaded tab");
        CHECK(ul::session_address("https://a.org/x", "", false, "https://a.org/x") == "https://a.org/x", "life: loaded tab writes its address");
        CHECK(ul::session_address("", "", false, "https://v.org/") == "https://v.org/", "life: view address as the last resort");
        CHECK(ul::session_address("about:blank", "", false, "about:blank").empty(), "life: about:blank alone writes nothing");

        // B92: recovery lock
        CHECK(ul::recovery_lock_name(4242) == "running-4242.lock", "life: lock file name");
        CHECK(ul::recovery_lock_pid("running-4242.lock") == 4242, "life: pid from lock file name");
        for (const char* bad : {"running-.lock", "running-12a.lock", "running-1.lock.bak", "closed_tabs.txt", "running-99999999999.lock", "xrunning-1.lock", ""})
            CHECK(ul::recovery_lock_pid(bad) == 0, std::string("life: not a lock file name: ") + bad);
        {
            const std::vector<ul::RecoveryTab> tabs = {{"https://a.org/", false}, {"https://b.org/x?y=1", true}, {"perow://home/", false},
                                                       {"file:///etc/passwd", false}, {"about:blank", false}, {"https://c.org/\nhttps://evil/", false}};
            const std::string text = ul::serialize_recovery_lock(77, 123456, tabs);
            CHECK(text.find("perow://") == std::string::npos && text.find("file://") == std::string::npos && text.find("about:") == std::string::npos,
                  "life: lock holds no internal, file or blank address");
            CHECK(text.find("evil") == std::string::npos, "life: an address with a line break is dropped");
            const ul::RecoveryLock l = ul::parse_recovery_lock(text);
            CHECK(l.valid && l.pid == 77 && l.start == 123456, "life: lock round trip header");
            CHECK(l.tabs.size() == 2 && l.tabs[0].url == "https://a.org/" && !l.tabs[0].pinned && l.tabs[1].url == "https://b.org/x?y=1" && l.tabs[1].pinned,
                  "life: lock round trip tabs and pinned flag");
            CHECK(!ul::parse_recovery_lock("").valid && !ul::parse_recovery_lock("garbage\npid 1\nstart 2\n").valid &&
                      !ul::parse_recovery_lock("PWLOCK 1\npid x\nstart 2\n").valid && !ul::parse_recovery_lock("PWLOCK 1\npid 1\n").valid,
                  "life: damaged lock files do not parse");
            const ul::RecoveryLock hostile = ul::parse_recovery_lock("PWLOCK 1\r\npid 5\r\nstart 6\r\nperow://passwords/\r\nhttps://ok.org/\r\njavascript:1\r\n");
            CHECK(hostile.valid && hostile.tabs.size() == 1 && hostile.tabs[0].url == "https://ok.org/", "life: a hand-edited lock only yields web addresses");
            std::vector<ul::RecoveryTab> many;
            for (int i = 0; i < 300; ++i) many.push_back({"https://h" + std::to_string(i) + ".org/", false});
            CHECK(ul::parse_recovery_lock(ul::serialize_recovery_lock(1, 1, many)).tabs.size() == ul::kMaxRecoveryTabs, "life: lock holds at most 100 tabs");
            CHECK(ul::serialize_recovery_lock(1, 1, {}) == "PWLOCK 1\npid 1\nstart 1\n", "life: an empty lock holds no address");
        }
        CHECK(ul::parse_proc_start_time("1234 (bash) S 1 1234 1234 34816 1234 4194304 100 0 0 0 1 2 0 0 20 0 1 0 987654 12345 600 18446744073709551615 0 0")
                  == 987654, "life: /proc stat start time");
        CHECK(ul::parse_proc_start_time("77 (my (odd) name) S 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 424242 1 1") == 424242,
              "life: /proc stat with parentheses in the command name");
        CHECK(ul::parse_proc_start_time("") == -1 && ul::parse_proc_start_time("1 (x) S 1 2") == -1, "life: short /proc stat gives -1");
        CHECK(!ul::lock_owner_alive(false, 5, 5), "life: dead pid -> lock is stale");
        CHECK(ul::lock_owner_alive(true, 5, 5), "life: same pid and start -> still running");
        CHECK(!ul::lock_owner_alive(true, 5, 6), "life: reused pid -> lock is stale");
        CHECK(ul::lock_owner_alive(true, 0, 6), "life: unknown start time -> assume running (no offer by mistake)");
        {
            const std::vector<ul::RecoveryTab> rec = {{"https://a.org/", false}, {"https://b.org/", true}, {"https://a.org/", false}, {"perow://home/", false}};
            CHECK(ul::recovery_to_offer(rec, {}).size() == 2, "life: offer drops duplicates and internal pages");
            CHECK(ul::recovery_to_offer(rec, {"https://a.org/"}).size() == 1, "life: offer drops tabs that are already open");
            CHECK(ul::recovery_to_offer(rec, {"https://a.org/", "https://b.org/"}).empty(), "life: nothing to offer when everything is open");
            CHECK(ul::recovery_to_offer({}, {}).empty(), "life: nothing recovered, nothing offered");
        }
        CHECK(ul::recovery_offer_text(1) == "PEROW closed unexpectedly. Restore your tab?", "life: offer text, one tab");
        CHECK(ul::recovery_offer_text(5) == "PEROW closed unexpectedly. Restore your 5 tabs?", "life: offer text, several tabs");

        // A43: link clicks
        using LO = ul::LinkOpen;
        CHECK(ul::link_open_mode(true, true, 1, ul::kModCtrl) == LO::Background, "life: Ctrl+click -> background tab");
        CHECK(ul::link_open_mode(true, true, 2, 0) == LO::Background, "life: middle click -> background tab");
        CHECK(ul::link_open_mode(true, true, 1, ul::kModCtrl | ul::kModShift) == LO::Foreground, "life: Ctrl+Shift+click -> tab in front");
        CHECK(ul::link_open_mode(true, true, 2, ul::kModShift) == LO::Foreground, "life: Shift+middle click -> tab in front");
        CHECK(ul::link_open_mode(true, true, 1, 0) == LO::Normal, "life: plain click is untouched");
        CHECK(ul::link_open_mode(true, true, 1, ul::kModShift) == LO::Normal, "life: Shift+click is untouched");
        CHECK(ul::link_open_mode(true, true, 3, ul::kModCtrl) == LO::Normal, "life: right button is untouched");
        CHECK(ul::link_open_mode(true, true, 1, ul::kModCtrl | ul::kModAlt) == LO::Normal, "life: Ctrl+Alt+click is untouched");
        CHECK(ul::link_open_mode(true, true, 2, ul::kModSuper) == LO::Normal, "life: Super+middle is untouched");
        CHECK(ul::link_open_mode(false, true, 2, 0) == LO::Normal, "life: not a link click -> untouched");
        CHECK(ul::link_open_mode(true, false, 2, ul::kModCtrl) == LO::Normal, "life: a script's click without a gesture is untouched");
        CHECK(ul::link_open_mode(true, true, 0, 0) == LO::Normal, "life: no mouse button and no Ctrl (plain Enter) is untouched");
        CHECK(ul::link_open_mode(true, false, 0, ul::kModCtrl) == LO::Normal, "life: no mouse button without a gesture (script) is untouched");
        {
            ul::TabMode m = ul::inherited_tab_mode(false, false, false);
            CHECK(!m.isolated && !m.tor, "life: a normal tab opens normal tabs");
            m = ul::inherited_tab_mode(true, false, false);
            CHECK(m.isolated && !m.tor, "life: an isolated tab opens isolated tabs");
            m = ul::inherited_tab_mode(true, true, false);
            CHECK(m.isolated && m.tor, "life: a Tor tab opens Tor tabs");
            m = ul::inherited_tab_mode(false, true, false);
            CHECK(m.isolated && m.tor, "life: Tor implies isolated, never downgraded");
            m = ul::inherited_tab_mode(false, false, true);
            CHECK(m.isolated && !m.tor, "life: Tor for the whole browser keeps tabs isolated");
        }

        // A44: context menu text
        CHECK(ul::menu_label_text("hello world") == "hello world", "life: short label unchanged");
        CHECK(ul::menu_label_text("snake_case_name") == "snake case name", "life: no mnemonic underscores in a label");
        CHECK(ul::menu_label_text("_Quit").find('_') == std::string::npos, "life: a leading underscore is gone too");
        CHECK(ul::menu_label_text("a\n\n  b\t\tc") == "a b c", "life: white space collapses to one space");
        CHECK(ul::menu_label_text(std::string("a\x01\x1b[31m" "b")) == "a[31m" "b", "life: control characters are dropped");
        CHECK(ul::menu_label_text("<b>bold</b> & \"x\"") == "<b>bold</b> & \"x\"", "life: plain text kept as text (labels are never markup)");
        CHECK(ul::menu_label_text(std::string(100, 'x')) == std::string(40, 'x') + "\xE2\x80\xA6", "life: label cut at 40 characters with an ellipsis");
        {
            std::string u;
            for (int i = 0; i < 60; ++i) u += "\xC3\xA9";  // 60 x e-acute, 120 bytes
            const std::string l = ul::menu_label_text(u);
            CHECK(l.size() == 80 + 3, "life: label cut counts characters, not bytes");
            CHECK(ul::menu_label_text(std::string("ok\xff\xfe" "ok")) == "okok", "life: invalid UTF-8 bytes are dropped");
            CHECK(ul::menu_label_text(std::string("a\xC3")) == "a", "life: a cut-off character is dropped");
        }
        CHECK(ul::menu_label_text("   ").empty() && ul::menu_label_text("").empty(), "life: blank selection gives an empty label");
        CHECK(ul::clean_selection(std::string(500, 'q')).size() == 200, "life: the searched text is capped at 200 characters");
        {
            std::string u;
            for (int i = 0; i < 300; ++i) u += "\xE2\x82\xAC";
            const std::string c = ul::clean_selection(u);
            CHECK(c.size() == 600, "life: the 200 character cap counts characters");
        }
        CHECK(ul::clean_selection("  two\nwords \t") == "two words", "life: searched text is one trimmed line");
        CHECK(ul::search_selection_label("ddg", "rust lang") == "Search DuckDuckGo for \xE2\x80\x9Crust lang\xE2\x80\x9D", "life: search label");
        CHECK(ul::search_selection_label("brave", "x_y").find("Brave") != std::string::npos && ul::search_selection_label("brave", "x_y").find('_') == std::string::npos,
              "life: search label names the engine, no underscore from the page");
        CHECK(ul::search_engine_label("wiki") == "Wikipedia" && ul::search_engine_label("Startpage") == "Startpage" && ul::search_engine_label("scholar") == "Scholar" &&
                  ul::search_engine_label("") == "DuckDuckGo" && ul::search_engine_label("custom") == "your search engine",
              "life: engine names");
    }
    // [fix2] 4: the download name Linux uses (port::sanitize_filename) keeps spaces: an underscore in a saved name comes from WebKit's suggestion.
    {
        using horeyeus::port::sanitize_filename;
        CHECK(sanitize_filename("\xD0\x9E\xD1\x82\xD1\x87\xD1\x91\xD1\x82 2026.pdf") == "\xD0\x9E\xD1\x82\xD1\x87\xD1\x91\xD1\x82 2026.pdf", "fix2: a space in a download name stays a space");
        CHECK(sanitize_filename("  my  report 1.pdf ") == "my  report 1.pdf", "fix2: inner spaces stay, the ends are trimmed");
    }
    return 0;
}
