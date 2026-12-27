// Tests for the look of Reader mode (reader_look.hpp, the config keys reader_*, the reader scripts and the card
// "Reader mode"). Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/content_scripts.hpp"
#include "../src/page_actions.hpp"
#include "../src/page_messages.hpp"
#include "../src/port_common.hpp"
#include "../src/reader_look.hpp"

#include <cmath>

static bool b3_05_has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

// WCAG 2 contrast of two "#rrggbb" colours.
static double b3_05_contrast(const std::string& a, const std::string& b) {
    const auto luminance = [](const std::string& hex) {
        const auto channel = [&](std::size_t at) {
            const double c = std::stoi(hex.substr(at, 2), nullptr, 16) / 255.0;
            return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(1) + 0.7152 * channel(3) + 0.0722 * channel(5);
    };
    const double x = luminance(a), y = luminance(b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}

static int run_b3_05_tests() {
    namespace rl = horeyeus::reader_look;
    namespace fs = std::filesystem;
    using horeyeus::UserConfig;

    // ---- one choice ----
    {
        rl::Look l;
        CHECK(l.size == 2 && l.width == 2 && l.font == "serif" && l.colors == "auto", "b3-05: the default look");
        for (int i = 0; i < 5; ++i) {
            CHECK(rl::parse_choice("size=" + std::to_string(i), l) && l.size == i, "b3-05: every size");
            CHECK(rl::parse_choice("width=" + std::to_string(i), l) && l.width == i, "b3-05: every width");
        }
        for (const char* f : {"serif", "sans", "mono"}) CHECK(rl::parse_choice(std::string("font=") + f, l) && l.font == f, "b3-05: every font");
        for (const char* c : {"auto", "light", "sepia", "dark"})
            CHECK(rl::parse_choice(std::string("colors=") + c, l) && l.colors == c, "b3-05: every paper");
        const rl::Look before = l;
        for (const char* bad : {"size=5", "size=-1", "size=1.5", "size=", "size", "size=10", "width=9", "font=", "font=Serif", "colors=blue",
                                "colors=", "margin=2", "", "=3"})
            CHECK(!rl::parse_choice(bad, l), std::string("b3-05: refused: ") + bad);
        CHECK(l.size == before.size && l.width == before.width && l.font == before.font && l.colors == before.colors,
              "b3-05: a refused choice changes nothing");
    }

    // ---- the settings there and back ----
    {
        UserConfig c;
        CHECK(c.reader_size == 2 && c.reader_width == 2 && c.reader_font == "serif" && c.reader_colors == "auto", "b3-05: config defaults");
        c.reader_size = 4;
        c.reader_width = 0;
        c.reader_font = "mono";
        c.reader_colors = "sepia";
        const std::string text = c.export_config_text();
        CHECK(b3_05_has(text, "reader_size=4\n") && b3_05_has(text, "reader_width=0\n") && b3_05_has(text, "reader_font=mono\n") &&
                  b3_05_has(text, "reader_colors=sepia\n"),
              "b3-05: written as plain words and numbers");
        UserConfig back;
        back.import_config_text(text);
        CHECK(back.reader_size == 4 && back.reader_width == 0 && back.reader_font == "mono" && back.reader_colors == "sepia",
              "b3-05: config round trip");
        back.import_config_text("reader_size=5\nreader_width=-1\nreader_font=comic\nreader_colors=blue\n");
        CHECK(back.reader_size == 2 && back.reader_width == 2 && back.reader_font == "serif" && back.reader_colors == "auto",
              "b3-05: values outside give the default");
        back.import_config_text("reader_size=1.5\nreader_width=\n");
        CHECK(back.reader_size == 2 && back.reader_width == 2, "b3-05: a broken number gives the default");
        c.reader_size = 7;
        c.reader_colors = "plaid";
        const rl::Look l = rl::from_config(c);
        CHECK(l.size == 2 && l.width == 0 && l.font == "mono" && l.colors == "auto", "b3-05: from_config takes only known values");
    }

    // ---- the page message ----
    {
        const fs::path dir = test_tmp_path("b3-05-settings");
        fs::create_directories(dir);
        std::error_code ec;
        const fs::path ini = UserConfig().config_path();
        const fs::path keep = dir / "config.before";
        const bool had = fs::copy_file(ini, keep, ec);
        horeyeus::keybinds::Keymap keys;
        horeyeus::site_modes::Rules rules;
        UserConfig s;
        const auto r = horeyeus::port::apply_setting("cfg_reader:colors=sepia", s, keys, rules, dir.string());
        horeyeus::port::apply_setting("cfg_reader:size=3", s, keys, rules, dir.string());
        UserConfig loaded;
        loaded.load();
        CHECK(r.handled && !r.pages_changed && loaded.reader_colors == "sepia" && loaded.reader_size == 3, "b3-05: apply_setting saves");
        horeyeus::port::apply_setting("cfg_reader:size=9", s, keys, rules, dir.string());
        CHECK(s.reader_size == 3, "b3-05: a bad message changes nothing");
        if (had) fs::copy_file(keep, ini, fs::copy_options::overwrite_existing, ec);
        else fs::remove(ini, ec);
        CHECK(horeyeus::page_messages::find("cfg_reader:") != nullptr, "b3-05: the message is on the list");
        bool live = false;
        for (const std::string& p : horeyeus::page_actions::live_page_messages()) live = live || p == "cfg_reader:";
        CHECK(live, "b3-05: and keeps the page as it is");
    }

    // ---- the article reader ----
    {
        rl::Look l;
        l.size = 4;
        l.width = 1;
        l.font = "sans";
        l.colors = "sepia";
        const std::string js = horeyeus::reader_extract_js("Back to page", l);
        CHECK(b3_05_has(js, "var si=load(KEY_S,4),wi=load(KEY_W,1);"), "b3-05: the script holds size and width");
        CHECK(b3_05_has(js, "var fi=loadWord(KEY_F,FONTS,1);") && b3_05_has(js, "var ci=loadWord(KEY_C,COLORS,2);"),
              "b3-05: the script holds font and paper");
        bool ascii = true;
        for (unsigned char ch : js) ascii = ascii && ch < 0x80;
        CHECK(ascii, "b3-05: the script is ASCII");
        CHECK(!b3_05_has(js, "postMessage") && !b3_05_has(js, "fetch("), "b3-05: the reader sends nothing");
        for (const char* x : {"'Font: '", "'Colours: '", "'Serif','Sans serif','Monospace'", "'System','Light','Sepia','Dark'",
                              "Press for the next font.", "Press for the next colours.", "minWidth='11em'", "focus-visible{outline:2px solid"})
            CHECK(b3_05_has(js, x), std::string("b3-05: the reader bar: ") + x);
        CHECK(b3_05_has(js, "addEventListener('__horeyeus_reader_close',close,false)") &&
                  b3_05_has(js, "dispatchEvent(new Event('__horeyeus_reader_close'))") && b3_05_has(js, "'closed'") &&
                  b3_05_has(js, "if(!true) return true;"),
              "b3-05: the command closes an open reader");
        CHECK(b3_05_has(horeyeus::reader_extract_js("Back to page", l, false), "if(!false) return true;"),
              "b3-05: the choice stored for a site leaves an open reader open");
        const std::string rules = rl::reader_rules();
        for (const rl::Paper& p : rl::kPapers)
            CHECK(b3_05_has(rules, p.paper) && b3_05_has(rules, p.text) && b3_05_has(rules, p.quiet) && b3_05_has(rules, p.link),
                  "b3-05: the reader holds every paper of the table");
        CHECK(b3_05_has(rules, ".scroller[data-colors=dark]{") && b3_05_has(rules, ".scroller[data-font=mono]{") &&
                  b3_05_has(rules, "prefers-color-scheme:dark"),
              "b3-05: the choices and the system's own");
    }

    // ---- the simple reader ----
    {
        horeyeus::UserConfig c;
        const auto pal = c.palette();
        const std::string plain =
            "html,body{background:" + pal.bg + " !important;color:" + pal.fg + " !important;}"
            "body{max-width:74ch !important;margin:32px auto !important;padding:0 24px !important;font-family:Georgia,'Times New Roman',serif !important;font-size:19px !important;line-height:1.72 !important;}"
            "nav,aside,footer,header,[role='banner'],[role='navigation'],.sidebar,.ads,[id*='cookie']{display:none !important;}"
            "a{color:" + pal.accent + " !important;} img,video{max-width:100% !important;height:auto !important;}";
        const std::string today =
            "(function(){try{var id='__horeyeus_reader_css';var st=document.getElementById(id)||document.createElement('style');st.id=id;st.textContent=" +
            horeyeus::ExtensionsManager::js_string_literal(plain) + ";(document.head||document.documentElement).appendChild(st);}catch(_){}})();";
        CHECK(horeyeus::port::reader_mode_script(pal, true) == today && horeyeus::port::reader_mode_script(pal, true, rl::Look()) == today,
              "b3-05: the default look gives the plain style");
        rl::Look l;
        l.size = 0;
        l.width = 4;
        l.font = "mono";
        l.colors = "dark";
        const std::string own = horeyeus::port::reader_mode_script(pal, true, l);
        CHECK(b3_05_has(own, "max-width:102ch") && b3_05_has(own, "font-size:16px") && b3_05_has(own, "monospace") &&
                  b3_05_has(own, "background:#1b1b1d") && b3_05_has(own, "color:#e4e4e6") && b3_05_has(own, "color:#8ab4f8"),
              "b3-05: size, width, font and paper apply to the simple reader");
        CHECK(horeyeus::port::reader_mode_script(pal, false, l) == horeyeus::port::reader_mode_script(pal, false),
              "b3-05: closing does not depend on the look");
    }

    // ---- every text colour can be read on its paper ----
    for (const rl::Paper& p : rl::kPapers) {
        const std::string name = p.name;
        CHECK(b3_05_contrast(p.text, p.paper) >= 4.5, "b3-05: text on " + name);
        CHECK(b3_05_contrast(p.quiet, p.paper) >= 4.5, "b3-05: quiet text on " + name);
        CHECK(b3_05_contrast(p.link, p.paper) >= 4.5, "b3-05: links on " + name);
    }

    // ---- the card ----
    {
        UserConfig c;
        c.reader_size = 4;
        c.reader_font = "sans";
        c.reader_colors = "sepia";
        const auto row = [](const std::string& title, const std::string&, const std::string&, const std::string& ctl) { return title + ctl; };
        const auto choice = [](const std::string& msg, const std::string& current, const std::vector<std::pair<std::string, std::string>>& options,
                               const std::string&) {
            std::string o = "<select data-post=\"" + msg + "\" onchange=\"choose(this)\">";
            for (const auto& [v, label] : options) o += "<option value=\"" + v + "\"" + (v == current ? " selected" : "") + ">" + label + "</option>";
            return o + "</select>";
        };
        const std::string card = rl::card_html(c, "<h2>Reader mode</h2>", row, choice);
        CHECK(b3_05_has(card, "id=\"reader-mode\"") && b3_05_has(card, "value=\"size=4\" selected") &&
                  b3_05_has(card, "value=\"width=2\" selected") && b3_05_has(card, "value=\"font=sans\" selected") &&
                  b3_05_has(card, "value=\"colors=sepia\" selected") && b3_05_has(card, "choose(this);readerSample()"),
              "b3-05: the card shows the stored choices");
        CHECK(b3_05_has(card, "id=\"rl-sample\"") && b3_05_has(card, "--rl-size:24px") && b3_05_has(card, "--rl-width:68ch") &&
                  b3_05_has(card, "--rl-paper:#f6ecd9;--rl-text:#3b2f1e;--rl-link:#7a3e00\""),
              "b3-05: the sample is built with the choices set");
#if defined(__linux__) && !defined(__APPLE__)
        const std::string page = horeyeus::build_settings_page_html(c, horeyeus::ExtensionsManager(), "browsing");
        const std::size_t at = page.find("id=\"reader-mode\"");
        CHECK(at != std::string::npos && at < page.find("<span>Power users</span>") && at > page.find("<span>Media</span>"),
              "b3-05: the card stands before Power users");
#else
        const std::string page = horeyeus::build_settings_page_html(c, horeyeus::ExtensionsManager(), "browsing");
        CHECK(!b3_05_has(page, "id=\"reader-mode\""), "b3-05: the card is drawn on Linux only");
#endif
    }
    return 0;
}
