#pragma once
// Prowseir corner style (by roman a. s. arco): Themes -> Corners.
//   theme   - each theme/reskin keeps its own corners (default; nothing changes)
//   square  - every corner square
//   round   - rounded corners
//   angle-s - corners cut at 45 degrees, small cut
//   angle-l - corners cut at 45 degrees, large cut
// Built-in horeyeus:// pages get real cut corners (CSS clip-path). The GTK3 browser frame cannot cut
// corners (its CSS has no clip-path), so the angled styles use tight rounding there.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::corners {

// ==================== STYLE LIST ====================
inline const std::vector<std::pair<std::string, std::string>>& styles() {
    static const std::vector<std::pair<std::string, std::string>> k = {
        {"square", "Square"},
        {"round", "Round"},
        {"angle-s", "Angled (small cut)"},
        {"angle-l", "Angled (large cut)"},
    };
    return k;
}

inline bool is_style(const std::string& s) {
    for (const auto& st : styles()) if (st.first == s) return true;
    return false;
}

// "round" from "horeyeus://settings/?tab=themes&corners=round"; "" when absent or unknown.
inline std::string style_from_uri(const std::string& uri) {
    size_t q = uri.find('?');
    if (q == std::string::npos) return "";
    size_t p = uri.find("corners=", q);
    while (p != std::string::npos && uri[p - 1] != '?' && uri[p - 1] != '&') p = uri.find("corners=", p + 8);
    if (p == std::string::npos) return "";
    size_t e = uri.find_first_of("&#", p + 8);
    std::string v = uri.substr(p + 8, e == std::string::npos ? std::string::npos : e - (p + 8));
    return is_style(v) ? v : "";
}

// ==================== PAGE CSS ====================
// Stylesheet for the built-in pages ("" for theme).
inline std::string page_css(const std::string& style) {
    if (style == "square") return "*,*::before,*::after{border-radius:0!important}";
    // Boxes that read as "elements": controls, cards, pills, badges, chips, tiles, code.
    static const char* kBoxes =
        "button,input,select,textarea,.btn,[class*=\"btn\"],[class*=\"card\"],[class*=\"pill\"],[class*=\"badge\"],"
        "[class*=\"chip\"],[class*=\"tile\"],.swatch,kbd";
    // Boxes that only hold other things, or hold a list that opens outside them: a cut would clip their content.
    static const char* kNoCut = ".searchpill,.home-cards,.tiles{clip-path:none!important;background-image:none!important}";
    if (style == "round") {
        return std::string(kBoxes) + ",[class*=\"panel\"],[class*=\"box\"],section,fieldset,pre,img,"
               "[class*=\"tab-\"],.tab{border-radius:10px!important}"
               "code,kbd,[class*=\"badge\"],[class*=\"chip\"],.swatch{border-radius:6px!important}"
               "button,.btn,[class*=\"btn\"],input[type=\"text\"],input[type=\"search\"],input[type=\"url\"],select,.searchpill,.eng-badge{border-radius:999px!important}.art-pick{border-radius:10px!important}.el-card.shape-pill{border-radius:999px!important}.el-card.shape-oval{border-radius:50%!important}.art{border-radius:0!important}";
    }
    if (style == "angle-s" || style == "angle-l") {
        const char* cut = (style == "angle-s") ? "4px" : "9px";
        return std::string("*,*::before,*::after{border-radius:0!important}") + kBoxes + "{--hx-cut:" + cut +
               ";clip-path:polygon(var(--hx-cut) 0,calc(100% - var(--hx-cut)) 0,100% var(--hx-cut),"
               "100% calc(100% - var(--hx-cut)),calc(100% - var(--hx-cut)) 100%,var(--hx-cut) 100%,"
               "0 calc(100% - var(--hx-cut)),0 var(--hx-cut))!important}"
               // Redraw the border along each cut: clip-path removes the box border at the corners.
               "button,input,textarea,.btn,[class*=\"btn\"],[class*=\"card\"],[class*=\"pill\"],[class*=\"badge\"],"
               "[class*=\"chip\"],[class*=\"tile\"],kbd{--hx-line:color-mix(in srgb,currentColor 55%,transparent);"
               "background-image:"
               "linear-gradient(to bottom right,transparent 50%,var(--hx-line) 50%,var(--hx-line) calc(50% + 1.2px),transparent calc(50% + 1.2px)),"
               "linear-gradient(to bottom left,transparent 50%,var(--hx-line) 50%,var(--hx-line) calc(50% + 1.2px),transparent calc(50% + 1.2px)),"
               "linear-gradient(to top left,transparent 50%,var(--hx-line) 50%,var(--hx-line) calc(50% + 1.2px),transparent calc(50% + 1.2px)),"
               "linear-gradient(to top right,transparent 50%,var(--hx-line) 50%,var(--hx-line) calc(50% + 1.2px),transparent calc(50% + 1.2px))!important;"
               "background-size:var(--hx-cut) var(--hx-cut)!important;background-repeat:no-repeat!important;"
               "background-origin:border-box!important;"
               "background-position:top left,top right,bottom right,bottom left!important}" + kNoCut;
    }
    return "";
}

// Adds the corner stylesheet at the end of <head> so it follows the page's own styles.
inline std::string apply_to_page(const std::string& html, const std::string& style) {
    const std::string css = page_css(style);
    if (css.empty()) return html;
    const std::string tag = "<style id=\"horeyeus-corners\">" + css + "</style>";
    size_t at = html.find("</head>");
    if (at != std::string::npos) return html.substr(0, at) + tag + html.substr(at);
    at = html.find("<body");
    if (at != std::string::npos) return html.substr(0, at) + tag + html.substr(at);
    return html + tag;
}

// ==================== NATIVE FRAME AND TOOLBAR ====================
// GTK3 browser-frame rules, appended after the theme/reskin CSS so they win ("" for theme).
// reskin_radius: corner size of the active reskin's controls, or -1. own_tab_shape: the chosen tab look draws
// its own shape (pill, folder, bracket ...), so "round" leaves the tabs alone.
inline std::string gtk_css(const std::string& style, double ui_scale, int reskin_radius = -1, bool own_tab_shape = false) {
    if (!is_style(style) || style == "theme") return "";
    const double sc = std::clamp(ui_scale, 0.75, 2.0);
    auto px = [sc](int base) { return std::max(1, static_cast<int>(std::round(base * sc))); };
    int r = 0;
    if (style == "round") r = px(8);
    else if (style == "angle-s") r = px(2);
    else if (style == "angle-l") r = px(4);
    std::string css = std::string("button, entry, popover, popover.menu-popover, menu, menu menuitem, window:not(.dialog) treeview.view, modelbutton, scrollbar slider, .panel-summary, .theme-pill, #sec-badge") +
                      std::string(style == "round" && own_tab_shape ? "" :
                      ", .tab-item, .tab-item.tab-active, .tab-item.tab-split, .tab-item.tab-iso, .tab-item.tab-tor, .tab-close") +
                      " { border-radius: " + std::to_string(r) + "px; }\n";
    // Toolbar controls next to the address bar: rectangles (square), ellipses/pills (round), tight corners
    // (angled). Named explicitly so reskin rules cannot override them; their sizes are left untouched.
    if (style == "round" && reskin_radius >= 0) r = px(reskin_radius);
    const std::string bar_r = (style == "round" && reskin_radius < 0) ? "999px" : (std::to_string(r) + "px");
    css += ".plain-btn, .icon-btn, #downloads-btn, #share-btn, #menu-btn, #privacy-btn, #sec-badge, #url-entry, "
           "#downloads-btn.dl-active, #privacy-btn.panel-active { border-radius: " + bar_r + "; }\n";
    return css;
}

// Corner radius for the native toolbar controls of the macOS and Windows ports (address bar row), for a control
// `height` px tall. "round" gives full pills and circles, or the active reskin's own
// control corners (reskin_radius, -1 = none); a square or angled choice always wins.
inline int native_radius(const std::string& style, int height, int reskin_radius = -1) {
    if (style == "square") return 0;
    if (style == "angle-s") return std::max(1, height / 14);
    if (style == "angle-l") return std::max(2, height / 7);
    if (reskin_radius >= 0) return std::min(reskin_radius, height / 2);
    return std::max(1, height / 2);
}

} // namespace horeyeus::corners
