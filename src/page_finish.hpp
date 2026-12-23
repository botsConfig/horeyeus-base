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

inline std::string finish_builtin_page(const std::string& html, const UserConfig& cfg, bool with_language_picker) {
    const beta::Preset* p = reskin_with_corners(cfg);
    const std::string shaped = p ? add_page_style(html, "horeyeus-reskin-corners", reskin_radius_css(*p))
                                 : corners::apply_to_page(html, cfg.corner_style);
    return ui_i18n::localize(shaped, cfg.ui_language, with_language_picker);
}

}  // namespace horeyeus
