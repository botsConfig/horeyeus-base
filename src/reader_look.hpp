// The look of Reader mode: text size, line width, font and paper colours. Chosen in Settings > Tabs and browsing and used
// by the article reader (content_scripts.hpp) and by the simple reader (port::reader_mode_script).
// Pure C++, header-only. config.hpp includes this file, so this file must not include config.hpp or a page builder.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace horeyeus::reader_look {

struct Look {
    int size = 2, width = 2;  // steps 0..4; 2 is "Normal"
    std::string font = "serif", colors = "auto";
};

inline constexpr int kSteps = 5;
inline constexpr int kSizes[kSteps] = {16, 18, 19, 21, 24};        // text size in px
inline constexpr int kWidths[kSteps] = {48, 58, 68, 80, 96};       // line width in ch: article reader and sample
inline constexpr int kPageWidths[kSteps] = {54, 64, 74, 86, 102};  // line width in ch: simple reader

// ---- the paper colours ----
// They belong to the article and not to the browser's theme, so they are literal. Every text colour has a contrast of at
// least 4.5 to 1 on its paper (checked in the unit tests).
struct Paper { const char* name; const char* paper; const char* text; const char* quiet; const char* link; };
inline constexpr Paper kPapers[] = {
    {"light", "#ffffff", "#1d1d1f", "#5c5c61", "#0b57d0"},
    {"sepia", "#f6ecd9", "#3b2f1e", "#6b5b45", "#7a3e00"},
    {"dark", "#1b1b1d", "#e4e4e6", "#a9a9ae", "#8ab4f8"},
};

// Single quotes only: the lists are written into style attributes and into JavaScript strings.
inline constexpr const char* kSerif = "Charter,'Iowan Old Style',Georgia,'Times New Roman',serif";
inline constexpr const char* kSans = "system-ui,-apple-system,'Segoe UI',Roboto,'Helvetica Neue',Arial,sans-serif";
inline constexpr const char* kMono = "ui-monospace,SFMono-Regular,Menlo,Consolas,'DejaVu Sans Mono',monospace";

inline constexpr const char* kFontNames[] = {"serif", "sans", "mono"};
inline constexpr const char* kColorNames[] = {"auto", "light", "sepia", "dark"};

inline int font_index(const std::string& font) {
    for (int i = 0; i < 3; ++i)
        if (font == kFontNames[i]) return i;
    return 0;
}
inline int colors_index(const std::string& colors) {
    for (int i = 0; i < 4; ++i)
        if (colors == kColorNames[i]) return i;
    return 0;
}
inline bool valid_font(const std::string& font) { return font == kFontNames[font_index(font)]; }
inline bool valid_colors(const std::string& colors) { return colors == kColorNames[colors_index(colors)]; }
inline bool valid_step(int step) { return step >= 0 && step < kSteps; }

// A stored step: one digit from 0 to 4, everything else is "Normal".
inline int step_from_text(const std::string& text) {
    return text.size() == 1 && text[0] >= '0' && text[0] < '0' + kSteps ? text[0] - '0' : Look().size;
}

// Values outside the lists become the default.
inline Look normalized(Look look) {
    if (!valid_step(look.size)) look.size = Look().size;
    if (!valid_step(look.width)) look.width = Look().width;
    if (!valid_font(look.font)) look.font = Look().font;
    if (!valid_colors(look.colors)) look.colors = Look().colors;
    return look;
}

// One choice as the Settings page sends it: "size=3", "width=0", "font=sans", "colors=sepia".
// Anything else returns false and changes nothing.
inline bool parse_choice(const std::string& text, Look& look) {
    const std::size_t eq = text.find('=');
    if (eq == std::string::npos) return false;
    const std::string key = text.substr(0, eq), value = text.substr(eq + 1);
    if (key == "size" || key == "width") {
        if (value.size() != 1 || value[0] < '0' || value[0] >= '0' + kSteps) return false;
        (key == "size" ? look.size : look.width) = value[0] - '0';
    } else if (key == "font") {
        if (!valid_font(value)) return false;
        look.font = value;
    } else if (key == "colors") {
        if (!valid_colors(value)) return false;
        look.colors = value;
    } else {
        return false;
    }
    return true;
}

template <class Config>
Look from_config(const Config& cfg) {
    Look look;
    look.size = cfg.reader_size;
    look.width = cfg.reader_width;
    look.font = cfg.reader_font;
    look.colors = cfg.reader_colors;
    return normalized(look);
}

// The paper of a colour choice; "auto" (and anything unknown) gives Light.
inline const Paper& paper(const std::string& colors) {
    for (const Paper& p : kPapers)
        if (colors == p.name) return p;
    return kPapers[0];
}

inline const char* font_stack(const std::string& font) { return font == "sans" ? kSans : font == "mono" ? kMono : kSerif; }
// Headings and the byline stay sans serif, except with Monospace.
inline const char* heading_stack(const std::string& font) { return font == "mono" ? kMono : kSans; }

// The style rules of the article reader: the choice is made by the attributes data-colors and data-font on `.scroller`,
// so that the buttons of the reader bar only have to change an attribute. "auto" follows the system.
inline std::string reader_rules() {
    const auto colours = [](const Paper& p) {
        return std::string("--paper:") + p.paper + ";--text:" + p.text + ";--quiet:" + p.quiet + ";--link:" + p.link;
    };
    std::string o = ".scroller{" + colours(kPapers[0]) + ";color-scheme:light dark}"
                    "@media (prefers-color-scheme:dark){.scroller{" + colours(paper("dark")) + "}}";
    for (const Paper& p : kPapers)
        o += std::string(".scroller[data-colors=") + p.name + "]{" + colours(p) + ";color-scheme:" +
             (std::string(p.name) == "dark" ? "dark" : "light") + "}";
    for (const std::string font : kFontNames) {
        o += font == "serif" ? std::string(".scroller") : ".scroller[data-font=" + font + "]";
        o += std::string("{--ff:") + font_stack(font) + ";--hf:" + heading_stack(font) + "}";
    }
    return o;
}

// The declarations that give the sample on the Settings page this look. With "auto" no colour is set here: the style
// sheet of the card follows the system.
inline std::string css(const Look& chosen) {
    const Look look = normalized(chosen);
    std::string o = "--rl-size:" + std::to_string(kSizes[look.size]) + "px;--rl-width:" + std::to_string(kWidths[look.width]) +
                    "ch;--rl-font:" + font_stack(look.font);
    if (look.colors != "auto") {
        const Paper& p = paper(look.colors);
        o += std::string(";--rl-paper:") + p.paper + ";--rl-text:" + p.text + ";--rl-link:" + p.link;
    }
    return o;
}

// The sample paragraph with its styles and the script that shows a new choice at once.
inline std::string sample_html(const Look& look) {
    const auto colours = [](const Paper& p) {
        return std::string("--rl-paper:") + p.paper + ";--rl-text:" + p.text + ";--rl-link:" + p.link;
    };
    std::string o =
        "<style>.rl-sample{" + colours(kPapers[0]) + "}"
        "@media (prefers-color-scheme:dark){.rl-sample{" + colours(paper("dark")) + "}}"
        ".rl-sample{margin-top:var(--s4);padding:var(--s5) var(--s4);border:1px solid var(--border);border-radius:var(--r-card);"
        "background:var(--rl-paper);color:var(--rl-text);overflow:hidden}"
        ".rl-text{max-width:var(--rl-width);margin:0 auto;font-family:var(--rl-font);font-size:var(--rl-size);line-height:1.7}"
        ".rl-link{color:var(--rl-link);text-decoration:underline}</style>"
        "<div class=\"rl-sample\" id=\"rl-sample\" aria-label=\"Sample\" role=\"img\" style=\"" + css(look) + "\"><div class=\"rl-text\">"
        "The harbour woke up slowly that morning. Two boats came in, and somebody opened the caf&eacute; by the water. "
        "<span class=\"rl-link\">This is what a link looks like.</span></div></div>";
    std::string sizes, widths, fonts, papers;
    for (int i = 0; i < kSteps; ++i) {
        sizes += (i ? "," : "") + std::to_string(kSizes[i]);
        widths += (i ? "," : "") + std::to_string(kWidths[i]);
    }
    for (const char* font : kFontNames) fonts += std::string(fonts.empty() ? "" : ",") + font + ":\"" + font_stack(font) + "\"";
    for (const Paper& p : kPapers)
        papers += std::string(papers.empty() ? "" : ",") + p.name + ":['" + p.paper + "','" + p.text + "','" + p.link + "']";
    o += "<script>function readerSample(){const s=document.getElementById('rl-sample');if(!s)return;const v={};"
         "document.querySelectorAll('#reader-mode select[data-post=cfg_reader]').forEach(e=>{const p=e.value.split('=');v[p[0]]=p[1];});"
         "const S=[" + sizes + "],W=[" + widths + "],F={" + fonts + "},C={" + papers + "},c=C[v.colors];"
         "s.style.setProperty('--rl-size',S[v.size]+'px');s.style.setProperty('--rl-width',W[v.width]+'ch');"
         "s.style.setProperty('--rl-font',F[v.font]);"
         "['--rl-paper','--rl-text','--rl-link'].forEach((n,i)=>{if(c)s.style.setProperty(n,c[i]);else s.style.removeProperty(n);});}"
         "</script>";
    return o;
}

// The card on Settings > Tabs and browsing. The page builder passes its heading and its row and drop-down makers
// (settings_row, settings_choice), so the card looks like every other one. The card comes without its closing tag.
template <class Config, class Row, class Choice>
std::string card_html(const Config& cfg, const std::string& heading, Row row, Choice choice) {
    using Options = std::vector<std::pair<std::string, std::string>>;
    struct Line { const char* key; const char* title; const char* keywords; Options options; };
    const Line lines[] = {
        {"size", "Text size", "reader text size bigger smaller",
         {{"size=0", "Very small"}, {"size=1", "Small"}, {"size=2", "Normal"}, {"size=3", "Large"}, {"size=4", "Very large"}}},
        {"width", "Line width", "reader line width narrow wide column",
         {{"width=0", "Very narrow"}, {"width=1", "Narrow"}, {"width=2", "Normal"}, {"width=3", "Wide"}, {"width=4", "Very wide"}}},
        {"font", "Font", "reader font serif sans monospace",
         {{"font=serif", "Serif"}, {"font=sans", "Sans serif"}, {"font=mono", "Monospace"}}},
        {"colors", "Colours", "reader colours paper sepia dark light",
         {{"colors=auto", "Like the system"}, {"colors=light", "Light"}, {"colors=sepia", "Sepia"}, {"colors=dark", "Dark"}}}};
    const Look look = from_config(cfg);
    const std::string current[] = {"size=" + std::to_string(look.size), "width=" + std::to_string(look.width), "font=" + look.font,
                                   "colors=" + look.colors};
    std::string o = "<div class=\"card\" id=\"reader-mode\" data-keywords=\"reader mode reading view article font size width colours sepia dark light\">" +
                    heading + "<p class=\"muted\">How articles look in Reader mode, on every website.</p>";
    for (int i = 0; i < 4; ++i) {
        const Line& line = lines[i];
        std::string select = choice("cfg_reader", current[i], line.options, line.title);
        const std::size_t change = select.find("choose(this)");
        if (change != std::string::npos) select.insert(change + 12, ";readerSample()");
        o += row(line.title, "", line.keywords, select);
    }
    return o + sample_html(look) +
           "<p class=\"muted\" style=\"margin:8px 0 0\">The buttons inside Reader mode change only the page you are reading and "
           "further pages of the same website in that tab.</p>";
}

}  // namespace horeyeus::reader_look
