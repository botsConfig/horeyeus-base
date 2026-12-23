#pragma once
// Last step for every built-in page on all three ports (by roman a. s. arco): the user's own look choices that
// are not part of a page: corners (and the reskin's corner sizes), then the page language.

#include "config.hpp"
#include "corner_style.hpp"
#include "ui_i18n.hpp"

#include <string>

namespace horeyeus {

// ==================== RESKIN CORNERS ====================
// "Round" follows the corner sizes of the active reskin; square and angled corners always win over it.
inline const beta::Preset* reskin_with_corners(const UserConfig& cfg) {
    const beta::Preset* p = cfg.beta.active_preset();
    return (p && p->card_radius > 0 && cfg.corner_style == "round") ? p : nullptr;
}
// Corner size of the reskin's buttons and fields for the native toolbar, or -1 when the corner setting decides.
inline int reskin_control_radius(const UserConfig& cfg) {
    const beta::Preset* p = reskin_with_corners(cfg);
    return p ? p->ctl_radius : -1;
}
inline std::string reskin_radius_css(const beta::Preset& p) {
    const std::string card = std::to_string(p.card_radius) + "px", ctl = std::to_string(p.ctl_radius) + "px";
    return ":root{--r-card:" + card + ";--r-md:" + card + ";--r-lg:" + card + ";--r-ctl:" + ctl + ";--r-sm:" + ctl + "}";
}

// ==================== PAGE FINISH ====================
inline std::string add_page_style(const std::string& html, const std::string& id, const std::string& css) {
    if (css.empty()) return html;
    const std::string tag = "<style id=\"" + id + "\">" + css + "</style>";
    size_t at = html.find("</head>");
    if (at == std::string::npos) at = html.find("<body");
    return at == std::string::npos ? html + tag : html.substr(0, at) + tag + html.substr(at);
}

// ==================== TEXT AND MOTION ====================
// Font, text size and animations of the built-in pages ("" when all are at their defaults).
inline std::string page_text_css(const UserConfig& cfg) {
    std::string css;
    const std::string f = cfg.page_font;
    const char* stack = f == "system" ? "system-ui,-apple-system,'Segoe UI',sans-serif"
                      : f == "serif" ? "Georgia,'Iowan Old Style','Noto Serif','DejaVu Serif',serif"
                      : f == "mono" ? "'JetBrains Mono','Cascadia Mono',Menlo,'DejaVu Sans Mono',monospace"
                      : f == "rounded" ? "'SF Pro Rounded','Nunito','Varela Round','Segoe UI',system-ui,sans-serif" : nullptr;
    if (stack) css += std::string(":root{--font:") + stack + "}body{font-family:var(--font)}";
    if (cfg.page_text_size != 100) css += "html{zoom:" + std::to_string(cfg.page_text_size) + "%}";
    if (!cfg.page_animations)
        css += "*,*::before,*::after{animation:none!important;transition:none!important;scroll-behavior:auto!important}";
    return css;
}

inline std::string finish_builtin_page(const std::string& html, const UserConfig& cfg, bool with_language_picker) {
    const beta::Preset* p = reskin_with_corners(cfg);
    std::string shaped = p ? add_page_style(html, "horeyeus-reskin-corners", reskin_radius_css(*p))
                           : corners::apply_to_page(html, cfg.corner_style);
    shaped = add_page_style(shaped, "horeyeus-text", page_text_css(cfg));
    return ui_i18n::localize(shaped, cfg.ui_language, with_language_picker);
}

}  // namespace horeyeus
