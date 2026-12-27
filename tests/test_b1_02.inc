// Release item 02, answers while you type (quick_answers.hpp): sums and unit conversions, the extra row of the address
// bar list, no live suggestions for an answered text, and the start page script. Included by tests/test_suite.cpp
// after the CHECK macro. Every path lives under horeyeus::platform::temp_root_dir() through test_tmp_path().
#include "../src/quick_answers.hpp"

namespace b1_02 {

namespace qa = horeyeus::quick_answers;

static bool gives(const std::string& typed, const std::string& label, const std::string& value) {
    const auto a = qa::answer(typed);
    if (a && a->label == label && a->value == value) return true;
    std::cerr << "quick answer for '" << typed << "': " << (a ? a->label + " / " + a->value : std::string("none")) << "\n";
    return false;
}

static bool value_is(const std::string& typed, const std::string& value) {
    const auto a = qa::answer(typed);
    if (a && a->value == value) return true;
    std::cerr << "quick answer for '" << typed << "': " << (a ? a->value : std::string("none")) << "\n";
    return false;
}

static bool none(const std::string& typed) {
    const auto a = qa::answer(typed);
    if (!a) return true;
    std::cerr << "quick answer for '" << typed << "' (wanted none): " << a->label << "\n";
    return false;
}

static std::string repeat(const std::string& s, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += s;
    return out;
}

static size_t occurrences(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) ++n;
    return n;
}

}  // namespace b1_02

static int run_b1_02_tests() {
    using namespace b1_02;
    using horeyeus::Suggestion;
    using horeyeus::SuggestKind;

    // ---- sums ----
    CHECK(gives("12 * 7 + 3", "12 * 7 + 3 = 87", "87"), "b1-02: the example sum");
    CHECK(gives("  12   *  7+3 ", "12 * 7+3 = 87", "87"), "b1-02: the label has the typed text, trimmed, single spaces");
    CHECK(gives("15% of 80", "15% of 80 = 12", "12") && value_is("15 % OF 80", "12"), "b1-02: percent of");
    CHECK(none("15%") && none("50% + 1") && none("10 % 3") && none("15% of") && none("15% off 80") && none("(15% of 80)"),
          "b1-02: any other use of % gives nothing");
    CHECK(value_is("2 + 3 * 4", "14") && value_is("(2 + 3) * 4", "20") && value_is("10 - 4 * 2", "2"), "b1-02: order of operations and brackets");
    CHECK(value_is("2^3^2", "512") && value_is("-2^2", "-4") && value_is("2^-1", "0.5"), "b1-02: powers from the right");
    CHECK(value_is("-3 + 5", "2") && value_is("2 * -3", "-6") && value_is("0.1 + 0.2", "0.3") && value_is("0.1 + 0.2 - 0.3", "0"),
          "b1-02: leading minus and decimals");
    CHECK(value_is("6 x 7", "42") && value_is("6X7", "42") && value_is("6 \xC3\x97 7", "42") && value_is("9\xC3\xB7" "2", "4.5") &&
              value_is("9 / 2", "4.5"),
          "b1-02: every way to write times and divided by");
    CHECK(gives("1,234,567 + 1", "1,234,567 + 1 = 1234568", "1234568") && value_is("12,345,678 + 0", "12345678") &&
              value_is("100,000,000 / 4", "25000000"),
          "b1-02: two or more groups of three are thousands");
    CHECK(none("1,234 + 1") && none("1 + 1,234") && none("=1,234 + 1") && none("100,000 + 1") && none("15% of 1,234") &&
              none("1,234 m in km") && none("-1,234 * 2") && none("(1,234) + 1"),
          "b1-02: one comma before three digits could be either, so no answer");
    CHECK(gives("0,125 + 1", "0,125 + 1 = 1.125", "1.125") && gives("1,5 * 2", "1,5 * 2 = 3", "3") && value_is("12,25 + 0", "12.25") &&
              value_is("1234,567 + 0", "1234.567") && value_is("01,234 + 0", "1.234") && value_is("1,23 + 1", "2.23") &&
              value_is("1,2345 + 0", "1.2345") && value_is(",5 + 1", "1.5") && value_is("0,125 km in m", "125"),
          "b1-02: every other single comma is a decimal comma");
    CHECK(none("1,234.5 + 1") && none("1,234,567.5 + 0.5") && none("1.234,5 + 1") && none("1.5,3 + 1") && none("1,23,4 + 1") &&
              none("1,2345,678 + 1") && none("1,234,56 + 1") && none("0,123,456 + 1") && none("1234,567,890 + 1") &&
              none("1,,234 + 1") && none("1,234, + 1") && none("1, + 1"),
          "b1-02: a point with a comma, or commas in another shape, give no answer");
    CHECK(value_is("1 / 3", "0.3333333333") && value_is("10^12 * 10^12", "1e+24") && value_is("1 / 10^9", "1e-9") &&
              value_is("1234567890 + 0.5", "1234567891"),
          "b1-02: at most 10 significant digits");
    CHECK(none("2026-12-25") && none("555-1234") && none("9/11") && none("24/7") && none("2.6.4-1") && none("192.168.1.1") &&
              none("192.168.0.1/24") && none("(555) 123-4567") && none("+420 123 456 789") && none("0x10") && none("10 -4"),
          "b1-02: dates, phone numbers, codes, versions and addresses are not sums");
    CHECK(gives("=9/11", "9/11 = 0.8181818182", "0.8181818182") && value_is("= 555-1234", "-679") && value_is("9 / 11", "0.8181818182") &&
              value_is("555 - 1234", "-679"),
          "b1-02: spaces or a leading = make it a sum");
    CHECK(none("1/0") && none("=1/0") && none("1 / 0") && none("0 / 0 + 1") && none("10^400") && none("0^-1 + 1") && none("(-8)^0.5"),
          "b1-02: division by zero and overflow give nothing");
    CHECK(none("12") && none("-5") && none("(7)") && none("=5") && none("12 *") && none("(1 + 2") && none("1 + 2)") && none("") &&
              none("=") && none("rust book") && none("<script>") && none("<script>1+1</script>") && none("1 + 1 cats"),
          "b1-02: bare numbers, half-typed sums and words give nothing");
    CHECK(value_is("1" + repeat("+1", 31), "32") && value_is("10" + repeat("+1", 31), "41") && none("1" + repeat("+1", 32)),
          "b1-02: 64 characters at most");
    CHECK(value_is(repeat("(", 20) + "1+1" + repeat(")", 20), "2") && none(repeat("(", 21) + "1+1" + repeat(")", 21)),
          "b1-02: 20 nested brackets at most");
    CHECK(gives("1" + repeat(" + 1", 10), "1" + repeat(" + 1", 9) + " +\xE2\x80\xA6 = 11", "11") &&
              gives("10" + repeat(" + 1", 9) + " +1", "10" + repeat(" + 1", 9) + " \xE2\x80\xA6 = 20", "20"),
          "b1-02: a long sum is cut so that the result stays visible");

    // ---- conversions ----
    CHECK(gives("5 km in miles", "5 km = 3.106855961 mi", "3.106855961") && gives("5km to mi", "5 km = 3.106855961 mi", "3.106855961") &&
              gives("5 KM IN Miles", "5 km = 3.106855961 mi", "3.106855961") && value_is("1 mi in km", "1.609344"),
          "b1-02: length");
    CHECK(value_is("1 ft in in", "12") && value_is("5 in in cm", "12.7") && value_is("1 yd to m", "0.9144") && value_is("25.4 mm in inches", "1") &&
              gives("1,000,000 m in km", "1000000 m = 1000 km", "1000"),
          "b1-02: more lengths");
    CHECK(value_is("1 lb in kg", "0.45359237") && value_is("1 kg in lb", "2.204622622") && value_is("16 oz to pounds", "1") &&
              value_is("2 t in kg", "2000"),
          "b1-02: weight");
    CHECK(gives("100 f in c", "100 \xC2\xB0" "F = 37.77777778 \xC2\xB0" "C", "37.77777778") && value_is("100 c in f", "212") &&
              gives("-40 c in f", "-40 \xC2\xB0" "C = -40 \xC2\xB0" "F", "-40") && gives("-10 \xC2\xB0" "C in K", "-10 \xC2\xB0" "C = 263.15 K", "263.15") &&
              value_is("273.15 kelvin to celsius", "0") && value_is("-500 F in C", "-295.5555556"),
          "b1-02: temperature, also below zero");
    CHECK(value_is("1 gal in l", "3.785411784") && value_is("1 l in gal", "0.2641720524") && value_is("1 fl oz in ml", "29.57352956") &&
              value_is("3 tsp in tbsp", "1") && value_is("500 ml to L", "0.5"),
          "b1-02: volume");
    CHECK(value_is("100 km/h in mph", "62.13711922") && value_is("10 mph in kmh", "16.09344") && value_is("1 kn in km/h", "1.852") &&
              value_is("10 m/s to km/h", "36"),
          "b1-02: speed");
    CHECK(gives("2 h in min", "2 h = 120 min", "120") && value_is("90 min in h", "1.5") && value_is("1 week in days", "7") &&
              value_is("1500 ms in s", "1.5"),
          "b1-02: time");
    CHECK(gives("1.5 GB in MB", "1.5 GB = 1500 MB", "1500") && value_is("1500 MB in GB", "1.5") && value_is("1 KiB in B", "1024") &&
              value_is("1 kB in B", "1000") && gives("1 MB in Mb", "1 MB = 8 Mb", "8") && gives("8 Mb in MB", "8 Mb = 1 MB", "1") &&
              value_is("1 GiB in MiB", "1024") && value_is("8 bit in byte", "1"),
          "b1-02: data, and the case of b and B counts");
    CHECK(none("5 km in kg") && none("5 usd in eur") && none("5 km in") && none("km in mi") && none("5 km mi") && none("=5 km in mi") &&
              none("1 h in m"),
          "b1-02: other kinds, currencies and half-typed conversions give nothing");

    // ---- address bar ----
    {
        std::vector<std::string> history;
        for (int i = 0; i < 12; ++i) history.push_back("https://example.com/12*7/" + std::to_string(i));
        const auto rows = horeyeus::suggest_combined(history, {}, "12*7");
        CHECK(rows.size() == 8 && rows[0].kind == SuggestKind::Recommended && rows[0].label == "12*7 = 84" && rows[0].value == "12*7" &&
                  rows[1].kind == SuggestKind::Page,
              "b1-02: the answer is the first row and the list keeps 8 rows");
        CHECK(horeyeus::suggest_combined(history, {}, "12*7", 1).size() == 1 && horeyeus::suggest_combined(history, {}, "12*7", 0).empty(),
              "b1-02: the maximum holds");
        const auto plain = horeyeus::suggest_combined(history, {}, "example");
        const auto before = horeyeus::suggest_rank_entries(horeyeus::suggest_entries(history, {}), "example");
        bool same = plain.size() == before.size();
        for (size_t i = 0; same && i < plain.size(); ++i)
            same = plain[i].kind == before[i].kind && plain[i].label == before[i].label && plain[i].value == before[i].value;
        CHECK(same && !plain.empty(), "b1-02: ordinary words give the same rows as before");
    }
    {
        horeyeus::UserConfig cfg;
        CHECK(!horeyeus::web_suggest_wanted(cfg, "12*7") && !horeyeus::web_suggest_wanted(cfg, "5 km in miles"),
              "b1-02: an answered text is not sent to the search provider");
        CHECK(horeyeus::web_suggest_wanted(cfg, "rust book") && horeyeus::web_suggest_wanted(cfg, "2026-12-25"),
              "b1-02: other texts still are");
    }

    // ---- start page ----
    {
        const fs::path dir = test_tmp_path("b1-02");
        fs::create_directories(dir);
        horeyeus::BookmarkManager bm;
        bm.init((dir / "bookmarks.txt").string());
        horeyeus::UserConfig cfg;
        const std::string html = horeyeus::build_home_page_html(bm, cfg);
        CHECK(occurrences(html, "function quickAnswer(") == 1 && occurrences(html, "const QA_UNITS=") == 1,
              "b1-02: the page holds the script once");
        CHECK(html.find("function quickAnswer(") < html.find("const input=document.getElementById('q'),box"),
              "b1-02: the script stands before the suggestion script");
        CHECK(occurrences(html, "calc:'Answer'") == 1 && occurrences(html, "calc:'<path d=\"M5 9h14M5 15h14\"/>'") == 1 &&
                  occurrences(html, "if(e.t==='calc'){input.focus();input.select();return;}") == 1 &&
                  occurrences(html, ".get('q')") == 1,
              "b1-02: the answer row, its choice and ?q= are in the page");
        const std::string js = horeyeus::quick_answers::script();
        CHECK(js.find("['mi',0,1609344,1000,0,0,'mile|miles']") != std::string::npos &&
                  js.find("['K',2,1,1,-273.14999999999998,0,'kelvin|kelvins']") != std::string::npos,
              "b1-02: the script's unit table is written from the C++ one");
    }
    return 0;
}
