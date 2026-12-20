#pragma once

#include "bookmarks.hpp"
#include "builtin_extra_pages.hpp"
#include "config.hpp"
#include "corner_style.hpp"
#include "keybinds.hpp"
#include "site_modes.hpp"
#include "extensions_manager.hpp"
#include "history_suggest.hpp"
#include "notes_page.hpp"
#include "navigation.hpp"
#include "page_style.hpp"
#include "engagement.hpp"

#include <algorithm>
#include <ctime>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus {

inline std::string html_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

// First letter of a title or address (UTF-8 aware, upper-cased for ASCII) for favicon-style tiles.
inline std::string favicon_letter(const std::string& text) {
    size_t i = 0;
    for (const char* skip : {"https://", "http://"}) {
        const size_t n = std::char_traits<char>::length(skip);
        if (text.compare(0, n, skip) == 0) { i = n; break; }
    }
    if (text.compare(i, 4, "www.") == 0) i += 4;
    while (i < text.size() && !std::isalnum(static_cast<unsigned char>(text[i])) && static_cast<unsigned char>(text[i]) < 0x80) ++i;
    if (i >= text.size()) return "?";
    size_t n = 1;
    while (i + n < text.size() && (static_cast<unsigned char>(text[i + n]) & 0xC0) == 0x80) ++n;
    std::string out = text.substr(i, n);
    if (n == 1) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

inline std::string build_creator_arch_svg(const std::string& fg_color = "#FFFFFF") {
    struct Glyph {
        char ch;
        int w;
        std::vector<const char*> rows;
    };
    const std::vector<Glyph> font = {
        {'b', 6, {"##....","##....","#####.","##..##","##..##","##..##","#####.","......"}},
        {'y', 6, {"......","......","##..##","##..##","##..##",".#####","....##",".####."}},
        {'r', 5, {".....",".....","##.##","###..","##...","##...","##...","....."}},
        {'o', 6, {"......","......",".####.","##..##","##..##","##..##",".####.","......"}},
        {'m', 7, {".......",".......","##.#.##","#######","##.#.##","##.#.##","##.#.##","......."}},
        {'a', 6, {"......","......",".####.","....##",".#####","##..##",".#####","......"}},
        {'c', 6, {"......","......",".#####","##....","##....","##....",".#####","......"}},
        {'n', 6, {"......","......","#####.","##..##","##..##","##..##","##..##","......"}},
        {'s', 6, {"......","......",".#####","##....",".####.","....##","#####.","......"}},
        {'.', 2, {"..","..","..","..","..","##","##",".."}},
        {' ', 4, {"....","....","....","....","....","....","....","...."}}
    };

    const std::string text = "by roman a. s. arco";
    const double px = 2.0;
    const double letter_h = 7.0 * px;
    const double gap = 2.0 * px;

    std::vector<const Glyph*> seq;
    double total_w = 0.0;
    for (char c : text) {
        for (const auto& g : font) {
            if (g.ch == c) {
                seq.push_back(&g);
                total_w += g.w * px + gap;
                break;
            }
        }
    }
    if (total_w > gap) total_w -= gap;

    const double pad_x = 14.0;
    const double arch_rise = 15.0;
    const double x0 = pad_x;
    const double x2 = pad_x + total_w;
    const double xm = (x0 + x2) * 0.5;
    const double base_y = arch_rise + letter_h + 6.0;
    const double ctrl_y = base_y - 2.0 * arch_rise;
    const double svg_w = x2 + pad_x;
    const double svg_h = base_y + 8.0;

    std::ostringstream svg;
    svg << std::fixed << std::setprecision(1);
    svg << "<svg class=\"creator-arch\" xmlns=\"http://www.w3.org/2000/svg\" "
        << "width=\"" << svg_w << "\" height=\"" << svg_h << "\" "
        << "viewBox=\"0 0 " << svg_w << " " << svg_h << "\" "
        << "role=\"img\" aria-label=\"by roman a. s. arco\" shape-rendering=\"crispEdges\">";

    double cursor = 0.0;
    for (const Glyph* g : seq) {
        double gw = g->w * px;
        double center_s = cursor + gw * 0.5;
        double t = (total_w > 0.0) ? (center_s / total_w) : 0.5;
        double u = 1.0 - t;
        double bx = u * u * x0 + 2.0 * u * t * xm + t * t * x2;
        double by = u * u * base_y + 2.0 * u * t * ctrl_y + t * t * base_y;
        double dx = 2.0 * u * (xm - x0) + 2.0 * t * (x2 - xm);
        double dy = 2.0 * u * (ctrl_y - base_y) + 2.0 * t * (base_y - ctrl_y);
        double deg = std::atan2(dy, dx) * (180.0 / 3.14159265358979323846);

        if (g->ch != ' ') {
            svg << "<g transform=\"translate(" << bx << "," << by << ") rotate(" << deg << ")\" fill=\"" << fg_color << "\">";
            for (int r = 0; r < static_cast<int>(g->rows.size()); ++r) {
                for (int col = 0; col < g->w; ++col) {
                    if (g->rows[r][col] == '#') {
                        double rx = -gw * 0.5 + col * px;
                        double ry = -letter_h + r * px;
                        svg << "<rect x=\"" << rx << "\" y=\"" << ry
                            << "\" width=\"" << px << "\" height=\"" << px << "\"/>";
                    }
                }
            }
            svg << "</g>";
        }
        cursor += gw + gap;
    }

    svg << "</svg>";
    return svg.str();
}

// ===== Reskins: chooser page (horeyeus://reskins/) + mini wireframe previews =====
inline std::string reskin_display_name(const std::string& id) {
    if (id == "classic") return "Original";
    if (const beta::Preset* p = beta::find_preset(id)) return p->name;
    return "Custom mix";
}

inline std::string reskin_display_blurb(const beta::Preset& p) {
    if (std::string(p.id) == "classic") return "The original Prowseir look. Always installed.";
    return p.blurb;
}

// Palette of a reskin: parsed from its PTHEME1 code; Original = the Playful Obsidian palette.
inline ThemePalette reskin_palette(const beta::Preset& p) {
    ThemePalette pal{"#121216", "#1A1A20", "#202028", "#26262F", "#ECECF2", "#A0A0B0",
                     "#30303A", "#F4F4FA", "#8B8BFF", "#0E0E14", "#4ADE80", "#60A5FA", "#F87171", false};
    const std::string code = p.theme_code;
    if (code.rfind("PTHEME1:", 0) != 0) return pal;
    std::vector<std::string> f;
    std::istringstream is(code.substr(8));
    std::string tok;
    while (std::getline(is, tok, '|')) f.push_back(tok);
    if (f.size() < 14) return pal;
    auto hex = [&](size_t i, const std::string& fb) -> std::string {
        if (i >= f.size() || f[i].size() != 6) return fb;
        for (char c : f[i]) if (!std::isxdigit(static_cast<unsigned char>(c))) return fb;
        return "#" + f[i];
    };
    pal.bg = hex(1, pal.bg); pal.bar = hex(2, pal.bar); pal.panel = hex(3, pal.panel); pal.card = hex(4, pal.card);
    pal.fg = hex(5, pal.fg); pal.muted = hex(6, pal.muted); pal.border = hex(7, pal.border); pal.strong = hex(8, pal.strong);
    pal.accent = hex(9, pal.accent); pal.accent_fg = hex(10, pal.accent_fg); pal.ok = hex(11, pal.ok);
    pal.info = hex(12, pal.info); pal.danger = hex(13, pal.danger);
    if (f.size() > 15) pal.tor = hex(15, ""); if (f.size() > 16) pal.on_ok = hex(16, ""); if (f.size() > 17) pal.on_danger = hex(17, "");
    return with_derived_colors(pal);
}

inline const char* reskin_preview_css() {
    return R"CSS(
.rp{position:relative;height:150px;border:1px solid var(--p-border);background:var(--p-bg);display:flex;flex-direction:column;overflow:hidden;border-radius:var(--p-r);font-size:0}
.rp *{box-sizing:border-box}
.rp.pos-left{flex-direction:row}
.rp-main{flex:1;min-width:0;min-height:0;display:flex;flex-direction:column}
.rp-tabs{display:flex;gap:3px;padding:4px 5px 0;background:var(--p-bar);align-items:flex-end;height:17px;flex:none}
.rp-t{height:11px;width:34px;background:var(--p-card);border:1px solid var(--p-border);border-bottom:0;display:flex;align-items:center;padding:0 4px}
.rp-t i{display:block;height:2px;width:100%;background:var(--p-muted)}
.rp-t.on{background:var(--p-panel)}.rp-t.on i{background:var(--p-fg)}
.rp-plus{width:8px;height:8px;border:1px solid var(--p-muted);flex:none;margin-bottom:1px}
.pos-bottom .rp-tabs{padding:0 5px 4px;align-items:flex-start;border-top:1px solid var(--p-border)}
.pos-bottom .rp-t{border-bottom:1px solid var(--p-border);border-top:0}
.pos-left .rp-tabs{flex-direction:column;align-items:stretch;height:auto;width:46px;padding:5px;border-right:1px solid var(--p-border)}
.pos-left .rp-t{width:auto;border:1px solid var(--p-border)}
.pos-left .rp-plus{margin:2px 0 0}
.rp-tb .rp-tabs{background:transparent;padding:0;height:auto;align-items:center;flex:none}
.rp-tb .rp-t{width:22px;height:9px}
.ts-folder .rp-t{border-radius:4px 4px 0 0}
.ts-folder .pos-bottom .rp-t,.ts-folder.pos-bottom .rp-t{border-radius:0 0 4px 4px}
.ts-underline .rp-t{background:transparent;border:0;border-bottom:2px solid transparent;border-radius:0}
.ts-underline .rp-t.on{border-bottom-color:var(--p-accent)}
.ts-underline .rp-tabs{background:var(--p-panel)}
.ts-pill .rp-t{border-radius:8px;height:9px;margin-bottom:3px;border:1px solid var(--p-border);background:transparent}
.ts-pill .rp-t.on{background:var(--p-accent);border-color:var(--p-accent)}.ts-pill .rp-t.on i{background:var(--p-afg)}
.ts-pill.pos-bottom .rp-tabs{padding-top:4px;align-items:center}.ts-pill.pos-bottom .rp-t{margin:0}
.ts-bracket .rp-t{border-radius:0;border:1px solid var(--p-border)}
.ts-bracket .rp-t.on{border-color:var(--p-accent);border-left-width:2px;border-right-width:2px}
.ts-indicator .rp-t{border:0;border-left:3px solid transparent;background:var(--p-card)}
.ts-indicator .rp-t.on{border-left-color:var(--p-accent)}
.rp-tb{display:flex;gap:3px;align-items:center;padding:4px 5px;background:var(--p-panel);height:19px;border-bottom:1px solid var(--p-border);flex:none}
.rp-d{width:7px;height:7px;border-radius:50%;background:var(--p-muted);flex:none}
.rp-s{width:7px;height:7px;background:var(--p-ok);flex:none}
.rp-a{flex:1;height:9px;border:1px solid var(--p-border);background:var(--p-bg);border-radius:var(--p-pr);min-width:8px}
.rp-a.c{flex:none;width:52%}.rp-sp{flex:1}
.rp-pg{flex:1;min-height:0;position:relative;padding:6px;display:flex;gap:4px;background:var(--p-bg)}
.rp-pg>div{min-width:0}
.rp-col{display:flex;flex-direction:column;gap:3px}
.rp-h{height:5px;width:62%;background:var(--p-fg)}.rp-h.w{width:80%}
.rp-m{height:3px;background:var(--p-muted)}.rp-m.s{width:70%}
.rp-sb{height:9px;border:1px solid var(--p-border);background:var(--p-bg);border-radius:var(--p-pr)}
.rp-cd{background:var(--p-card);border:1px solid var(--p-border);border-radius:calc(var(--p-pr)/2)}
.rp-ac{background:var(--p-accent)}
.rp-rail{flex:none;width:14px;background:var(--p-bar);border:1px solid var(--p-border)}
.rp-cen{align-items:center;text-align:center}.rp-cen .rp-h,.rp-cen .rp-m,.rp-cen .rp-sb{margin-left:auto;margin-right:auto}
.rp-bar{display:flex;gap:3px;padding:0 0 2px;flex:none}.rp-bar i{display:block;width:16px;height:5px;border-radius:5px;background:var(--p-border)}.rp-bar i.on{background:var(--p-accent)}
.hm-hud .rp-pg>div.rp-col{border:1px dashed var(--p-border);padding:3px}
.hm-hud .rp-cd{background:transparent}
.hm-hud .rp-tk{position:absolute;width:5px;height:5px;border:0 solid var(--p-accent)}
.hm-panels .rp-pg{gap:3px;padding:3px}.hm-panels .rp-pg>div{background:var(--p-panel);border:1px solid var(--p-border);padding:4px}
.hm-panels .rp-cd{border-left:2px solid var(--p-accent)}
)CSS";
}

inline std::string reskin_preview_html(const beta::Preset& p) {
    auto val = [&](const char* key) -> std::string {
        for (const auto& kv : p.values) if (std::string(kv.first) == key) return kv.second;
        return beta::default_value(key);
    };
    const std::string id = p.id;
    const ThemePalette pal = reskin_palette(p);
    const std::string ts = val(beta::kTabStyle), pos = val(beta::kTabPosition), nt = val(beta::kNewTabButton);
    const std::string tb = val(beta::kToolbar), hm = val(beta::kHome);
    int rad = 4, pr = 4;
    if (id == "terracotta") { rad = 10; pr = 10; }
    else if (id == "ultraviolet") { rad = 6; pr = 6; }
    else if (id == "sage") { rad = 8; pr = 14; }
    else if (id == "abyss") { rad = 8; pr = 16; }
    else if (id == "avionics") { rad = 4; pr = 4; }
    const int pr_px = std::min(pr / 2, 6);
    const std::string plus = "<b class=\"rp-plus\"></b>";
    std::string tabs;
    for (int i = 0; i < 3; ++i) tabs += std::string("<span class=\"rp-t") + (i == 0 ? " on" : "") + "\"><i></i></span>";
    if (nt == "start") tabs = plus + tabs;
    else if (nt == "end") tabs += plus;
    const std::string d = "<i class=\"rp-d\"></i>";
    const std::string s = "<i class=\"rp-s\"></i>";
    std::string bar;
    if (tb == "centered") bar = d + d + d + "<i class=\"rp-sp\"></i><i class=\"rp-a c\"></i><i class=\"rp-sp\"></i>" + d + d;
    else if (tb == "split") bar = d + d + d + "<i class=\"rp-a\"></i>" + d + d + d;
    else if (tb == "minimal") bar = d + d + "<i class=\"rp-a\"></i>" + d;
    else if (tb == "cockpit") bar = s + s + "<i class=\"rp-a\"></i>" + d + d + d;
    else bar = d + d + d + "<i class=\"rp-a\"></i>" + d + d + d;
    std::string toolbar;
    if (pos == "inline") toolbar = "<div class=\"rp-tb\"><div class=\"rp-tabs\">" + tabs + "</div>" + bar + "</div>";
    else toolbar = std::string("<div class=\"rp-tb\">") + (nt == "toolbar" ? plus : std::string()) + bar + "</div>";
    const std::string tabs_html = "<div class=\"rp-tabs\">" + tabs + "</div>";

    const std::string hero = "<i class=\"rp-h\"></i><i class=\"rp-m\"></i><i class=\"rp-m s\"></i>";
    const std::string cards2 = "<div style=\"display:flex;gap:3px;flex:1\"><i class=\"rp-cd\" style=\"flex:1\"></i><i class=\"rp-cd\" style=\"flex:1\"></i></div>";
    const std::string stack3 = "<i class=\"rp-cd\" style=\"height:15px\"></i><i class=\"rp-cd\" style=\"height:15px\"></i><i class=\"rp-cd\" style=\"height:15px\"></i>";
    std::string page;
    if (hm == "dock") {
        page = "<i class=\"rp-rail\"></i><div class=\"rp-col\" style=\"flex:1\">" + hero + "<i class=\"rp-sb\" style=\"margin-top:3px\"></i>" + cards2 + "</div><div class=\"rp-col\" style=\"width:34%\">" + stack3 + "</div>";
    } else if (hm == "centered") {
        page = "<i class=\"rp-rail\" style=\"width:8px\"></i><div class=\"rp-col rp-cen\" style=\"flex:1\"><i class=\"rp-h w\" style=\"margin-top:8px\"></i><i class=\"rp-m\" style=\"width:60%\"></i><i class=\"rp-sb\" style=\"width:72%;margin-top:4px\"></i></div><div class=\"rp-col\" style=\"width:20%\">" + stack3 + "</div>";
    } else if (hm == "cards") {
        page = "<div class=\"rp-col\" style=\"flex:1\"><div class=\"rp-bar\"><i class=\"on\"></i><i></i><i></i><i></i></div><div class=\"rp-cd rp-col\" style=\"padding:5px;flex:1\">" + hero + "<i class=\"rp-sb\" style=\"margin-top:3px\"></i></div></div><div class=\"rp-col\" style=\"width:36%\">" + stack3 + "</div>";
    } else if (hm == "hud") {
        page = "<i class=\"rp-rail\"></i><div class=\"rp-col\" style=\"flex:1\">" + hero + "<i class=\"rp-sb\" style=\"margin-top:3px\"></i>" + cards2 + "</div><div class=\"rp-col\" style=\"width:34%\">" + stack3 + "</div>"
               "<i class=\"rp-tk\" style=\"left:2px;top:2px;border-left-width:1px;border-top-width:1px\"></i><i class=\"rp-tk\" style=\"right:2px;top:2px;border-right-width:1px;border-top-width:1px\"></i>"
               "<i class=\"rp-tk\" style=\"left:2px;bottom:2px;border-left-width:1px;border-bottom-width:1px\"></i><i class=\"rp-tk\" style=\"right:2px;bottom:2px;border-right-width:1px;border-bottom-width:1px\"></i>";
    } else if (hm == "panels") {
        page = "<div class=\"rp-col\" style=\"width:24%\"><i class=\"rp-m\"></i><i class=\"rp-m\"></i><i class=\"rp-m\"></i></div><div class=\"rp-col\" style=\"flex:1\">" + hero + "<i class=\"rp-sb\" style=\"margin-top:3px\"></i></div><div class=\"rp-col\" style=\"width:30%\"><i class=\"rp-cd\" style=\"height:13px\"></i><i class=\"rp-cd\" style=\"height:13px\"></i></div>";
    } else {
        page = "<div class=\"rp-col\" style=\"flex:1\"><i class=\"rp-h\" style=\"margin-top:5px\"></i><i class=\"rp-m\"></i><i class=\"rp-m s\"></i><i class=\"rp-sb\" style=\"margin:3px 0\"></i>" + cards2 + "</div>";
    }
    const std::string pg = "<div class=\"rp-pg\">" + page + "</div>";

    std::ostringstream o;
    o << "<div class=\"rp-wrap ts-" << ts << " hm-" << hm << "\"><div class=\"rp pos-" << pos << " ts-" << ts << " hm-" << hm << "\" role=\"img\" aria-label=\""
      << html_escape(reskin_display_name(id)) << " layout preview: tabs " << pos << ", " << ts << " tab style, " << tb << " toolbar, " << hm << " start page\" style=\""
      << "--p-bg:" << pal.bg << ";--p-bar:" << pal.bar << ";--p-panel:" << pal.panel << ";--p-card:" << pal.card << ";--p-fg:" << pal.fg
      << ";--p-muted:" << pal.muted << ";--p-border:" << pal.border << ";--p-accent:" << pal.accent << ";--p-afg:" << pal.accent_fg
      << ";--p-ok:" << pal.ok << ";--p-r:" << std::max(2, rad / 2) << "px;--p-pr:" << pr_px << "px\">";
    if (pos == "top") o << tabs_html << toolbar << pg;
    else if (pos == "bottom") o << toolbar << pg << tabs_html;
    else if (pos == "left") o << tabs_html << "<div class=\"rp-main\">" << toolbar << pg << "</div>";
    else o << toolbar << pg;
    o << "</div></div>";
    return o.str();
}

inline std::string reskin_strip_html(const beta::Preset& p) {
    const ThemePalette pal = reskin_palette(p);
    std::string o = "<div class=\"rk-sw\" aria-hidden=\"true\">";
    for (const std::string& c : {pal.bg, pal.card, pal.fg, pal.accent, pal.ok, pal.danger}) o += "<i style=\"background:" + c + "\"></i>";
    return o + "</div>";
}

// Name of the last favourite from beta.voted ("abyss|abyss,sage,classic" -> "abyss").
inline std::string reskin_last_favourite(const UserConfig& cfg) {
    const std::string& v = cfg.beta.voted;
    return v.substr(0, v.find('|'));
}

// First-run onboarding: four skippable steps (welcome, look, search engine, privacy).
// Nothing is applied until "Start browsing" (a reskin switch reloads reskin pages, which would reset the steps).
// Same bridge calls and first-run flag (beta.prompted, set by reskins_install / reskins_done) as the old chooser.
inline std::string build_onboarding_page_html(const UserConfig& cfg) {
    const ThemePalette pal = cfg.palette();
    std::string use = cfg.beta.preset;
    if (!beta::find_preset(use) || !cfg.beta.is_installed(use)) use = "classic";
    auto pal_json = [](const ThemePalette& tp) {
        return "{\"bg\":\"" + tp.bg + "\",\"bar\":\"" + tp.bar + "\",\"panel\":\"" + tp.panel + "\",\"card\":\"" + tp.card + "\",\"fg\":\"" + tp.fg +
               "\",\"muted\":\"" + tp.muted + "\",\"border\":\"" + tp.border + "\",\"strong\":\"" + tp.strong + "\",\"accent\":\"" + tp.accent +
               "\",\"accent-fg\":\"" + tp.accent_fg + "\",\"ok\":\"" + tp.ok + "\"}";
    };
    UserConfig light_cfg = cfg;
    light_cfg.set_theme_by_name("light");
    UserConfig dark_cfg = cfg;
    dark_cfg.set_theme_by_name("obsidian");
    const bool is_light = cfg.theme_name() == "light";
    const std::string engine = cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine;
    struct Eng { const char* key; const char* label; const char* note; };
    const std::vector<Eng> engines = {{"ddg", "DuckDuckGo", "Private by default"},
                                      {"brave", "Brave Search", "Independent search index"},
                                      {"startpage", "Startpage", "Web results without tracking"},
                                      {"wikipedia", "Wikipedia", "Search the encyclopedia directly"},
                                      {"scholar", "Google Scholar", "Papers and academic sources"}};
    std::string installed_csv;  // every installed reskin; "classic" always included
    for (const auto& p : beta::presets()) {
        if (!cfg.beta.is_installed(p.id) && std::string(p.id) != "classic") continue;
        installed_csv += (installed_csv.empty() ? "" : ",") + std::string(p.id);
    }
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>Welcome // Prowseir</title><style>" << page_base_css(pal) << reskin_preview_css()
      << ".onb{min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;padding:32px 16px;gap:24px}"
      << ".onb-card{width:min(640px,100%);background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card);padding:40px 40px 28px}"
      << ".dots{display:flex;gap:8px;justify-content:center;list-style:none;margin:0;padding:0}"
      << ".dots li{width:8px;height:8px;border-radius:999px;background:var(--border)}.dots li.on{background:var(--accent);width:24px}.dots li.past{background:var(--accent);opacity:.5}"
      << ".step{display:none}.step.active{display:block}.step h1{font:600 28px/1.2 var(--font);margin:0 0 8px;outline:0}"
      << ".step .lead{color:var(--muted);font-size:15px;margin:0 0 24px}"
      << ".hero{display:flex;justify-content:center;margin-bottom:24px}"
      << ".choices{display:grid;gap:8px;margin:0 0 8px;padding:0;border:0;min-width:0}"
      << ".choice{display:flex;align-items:center;gap:12px;padding:12px 16px;border:1px solid var(--border);border-radius:var(--r-ctl);background:var(--card);cursor:pointer;min-height:56px}"
      << ".choice:hover{border-color:var(--strong)}.choice:has(input:checked){border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}"
      << ".choice:has(input:focus-visible){outline:2px solid var(--accent);outline-offset:2px}"
      << ".choice input{accent-color:var(--accent);width:16px;height:16px;margin:0}.choice b{font-weight:600}.choice small{display:block;color:var(--muted);font-size:12px}"
      << ".modes{display:flex;justify-content:center;margin:0 0 20px}"
      << ".looks{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:12px;margin:0}.looks .choice{flex-direction:column;align-items:stretch}"
      << ".looks .rp{height:110px}.hint{color:var(--muted);font-size:12px;margin:12px 0 0}"
      << ".facts{list-style:none;margin:0 0 8px;padding:0;display:grid;gap:12px}"
      << ".facts li{display:flex;gap:12px;align-items:flex-start;padding:12px 16px;border:1px solid var(--border);border-radius:var(--r-ctl);background:var(--card)}"
      << ".facts b{display:block;font-weight:600}.facts span{color:var(--muted);font-size:13px}"
      << ".onb-actions{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-top:28px}.onb-actions .right{display:flex;gap:8px;margin-left:auto}"
      << ".onb-foot{color:var(--muted);font-size:12px}"
      << "@media (max-width:520px){.onb-card{padding:28px 20px 20px}}"
      << "</style></head><body><main class=\"onb\"><div class=\"onb-card\">"
      << "<ol class=\"dots\" aria-label=\"Setup progress\"><li></li><li></li><li></li><li></li></ol><div style=\"height:24px\"></div>";

    // Step 1: welcome. No import button: Prowseir has no bookmark-import bridge action yet.
    o << "<section class=\"step active\" data-step=\"1\" aria-labelledby=\"h1\"><div class=\"hero\">" << build_horeyeus_mark_svg(72) << "</div>"
      << "<h1 id=\"h1\" tabindex=\"-1\" style=\"text-align:center\">Welcome to Prowseir</h1>"
      << "<p class=\"lead\" style=\"text-align:center\">A fast browser that keeps you in control. Four quick steps, and you can skip any of them. Everything can be changed later in Settings.</p>"
      << "<div class=\"onb-actions\"><button type=\"button\" class=\"btn btn-ghost\" data-skip>Skip</button>"
      << "<div class=\"right\"><button type=\"button\" class=\"btn btn-primary\" data-next>Get started</button></div></div></section>";

    // Step 2: look. Light/Dark/System plus the installed reskins (first run: just Original).
    o << "<section class=\"step\" data-step=\"2\" aria-labelledby=\"h2\"><h1 id=\"h2\" tabindex=\"-1\">Choose your look</h1>"
      << "<p class=\"lead\">Pick a colour mode. You can fine-tune themes, corners and layouts in Settings.</p>"
      << "<div class=\"modes\"><div class=\"segmented\" role=\"radiogroup\" aria-label=\"Colour mode\">"
      << "<label><input type=\"radio\" name=\"mode\" value=\"light\"" << (is_light ? " checked" : "") << ">Light</label>"
      << "<label><input type=\"radio\" name=\"mode\" value=\"dark\"" << (!is_light ? " checked" : "") << ">Dark</label>"
      << "<label><input type=\"radio\" name=\"mode\" value=\"system\">System</label></div></div>"
      << "<fieldset class=\"looks\"><legend class=\"sr-only\">Layout</legend>";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        if (!cfg.beta.is_installed(id)) continue;
        o << "<label class=\"choice\"><span>" << reskin_preview_html(p) << "</span><span><input type=\"radio\" name=\"use\" value=\"" << id << "\" data-use=\"" << id << "\""
          << (id == use ? " checked" : "") << "> <b>" << html_escape(reskin_display_name(id)) << "</b><small>" << html_escape(reskin_display_blurb(p)) << "</small></span></label>";
    }
    o << "</fieldset><p class=\"hint\">More reskins can be installed later in Settings, under Appearance.</p>"
      << "<div class=\"onb-actions\"><button type=\"button\" class=\"btn btn-ghost\" data-back>Back</button>"
      << "<div class=\"right\"><button type=\"button\" class=\"btn btn-ghost\" data-skip>Skip</button><button type=\"button\" class=\"btn btn-primary\" data-next>Continue</button></div></div></section>";

    // Step 3: search engine.
    o << "<section class=\"step\" data-step=\"3\" aria-labelledby=\"h3\"><h1 id=\"h3\" tabindex=\"-1\">Pick a search engine</h1>"
      << "<p class=\"lead\">Used by the address bar and the start page. Change it any time in Settings.</p>"
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">Search engine</legend>";
    for (const auto& e : engines) {
        o << "<label class=\"choice\"><input type=\"radio\" name=\"engine\" value=\"" << e.key << "\"" << (engine == e.key ? " checked" : "") << "><span><b>"
          << e.label << "</b><small>" << e.note << "</small></span></label>";
    }
    o << "</fieldset><div class=\"onb-actions\"><button type=\"button\" class=\"btn btn-ghost\" data-back>Back</button>"
      << "<div class=\"right\"><button type=\"button\" class=\"btn btn-ghost\" data-skip>Skip</button><button type=\"button\" class=\"btn btn-primary\" data-next>Continue</button></div></div></section>";

    // Step 4: privacy. Truthful about defaults; changes no setting.
    o << "<section class=\"step\" data-step=\"4\" aria-labelledby=\"h4\"><h1 id=\"h4\" tabindex=\"-1\">Your privacy</h1>"
      << "<p class=\"lead\">Here is what Prowseir does by default. Nothing here changes unless you choose it.</p>"
      << "<ul class=\"facts\">"
      << "<li><div><b>The privacy shield shows what it sees</b><span>Trackers on the page you are viewing are counted and listed, so you can see who is watching.</span></div></li>"
      << "<li><div><b>The cache is cleared when you close the browser</b><span>Temporary files do not pile up between sessions.</span></div></li>"
      << "<li><div><b>Stronger protection is yours to switch on</b><span>Strict tracker blocking, tab isolation, Tor and the JavaScript blocker are all off by default. "
         "Find them in Settings, under Privacy and security.</span></div></li></ul>"
      << "<div class=\"onb-actions\"><button type=\"button\" class=\"btn btn-ghost\" data-back>Back</button>"
      << "<div class=\"right\"><button type=\"button\" class=\"btn btn-primary\" data-finish>Start browsing</button></div></div></section>"
      << "</div><div class=\"onb-foot\">Prowseir // by roman a. s. arco</div></main><script>"
      << "const PAL_LIGHT=" << pal_json(light_cfg.palette()) << ",PAL_DARK=" << pal_json(dark_cfg.palette()) << ";"
      << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
      << "const START_MODE=" << (is_light ? "'light'" : "'dark'") << ",START_ENGINE=" << ExtensionsManager::js_string_literal(engine)
      << ",START_USE=" << ExtensionsManager::js_string_literal(use) << ",INSTALLED=" << ExtensionsManager::js_string_literal(installed_csv) << ";"
      << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
      << R"JS(
const $=s=>document.querySelector(s),$$=s=>Array.from(document.querySelectorAll(s));
const LAST=4;let cur=1,modeTouched=false,engineTouched=false,useTouched=false;
function show(n){cur=Math.max(1,Math.min(LAST,n));
 $$('.step').forEach(s=>s.classList.toggle('active',+s.dataset.step===cur));
 $$('.dots li').forEach((d,i)=>{d.classList.toggle('on',i+1===cur);d.classList.toggle('past',i+1<cur);});
 const h=$('.step.active h1');if(h)h.focus({preventScroll:true});}
function modeValue(){const r=$('input[name=mode]:checked');return r?r.value:START_MODE;}
function resolvedMode(){const m=modeValue();if(m==='system'){return(window.matchMedia&&matchMedia('(prefers-color-scheme: light)').matches)?'light':'dark';}return m;}
function preview(){const pal=resolvedMode()==='light'?PAL_LIGHT:PAL_DARK;for(const k in pal)document.documentElement.style.setProperty('--'+k,pal[k]);}
function finish(){
 // Only touched choices are sent. Order matters: the reskin switch first, so a colour mode chosen here is the last word.
 const use=(($('input[name=use]:checked')||{}).value)||START_USE;
 post('reskins_install:'+INSTALLED);
 post('reskin_switch:'+use);
 if(modeTouched)post('cfg_theme:'+(resolvedMode()==='light'?'light':'obsidian'));
 if(engineTouched){const e=$('input[name=engine]:checked');if(e)post('cfg_engine:'+e.value);}
 post('reskins_done');}
document.addEventListener('change',e=>{const t=e.target;if(!t||!t.name)return;
 if(t.name==='mode'){modeTouched=true;preview();}
 if(t.name==='engine')engineTouched=true;
 if(t.name==='use')useTouched=true;});
document.addEventListener('click',e=>{const b=e.target&&e.target.closest?e.target.closest('button'):null;if(!b)return;
 if(b.hasAttribute('data-next')||b.hasAttribute('data-skip')){
  if(b.hasAttribute('data-skip')){// a skipped step keeps what it had
   if(cur===2){modeTouched=false;useTouched=false;const r=$('input[name=mode][value='+START_MODE+']');if(r)r.checked=true;const u=$('input[name=use][value='+START_USE+']');if(u)u.checked=true;preview();}
   if(cur===3){engineTouched=false;}}
  show(cur+1);}
 else if(b.hasAttribute('data-back'))show(cur-1);
 else if(b.hasAttribute('data-finish'))finish();});
document.addEventListener('keydown',e=>{if(e.key==='Escape'&&cur>1)show(cur-1);});
show(1);
)JS"
      << "</script></body></html>";
    return o.str();
}

inline std::string build_reskins_page_html(const UserConfig& cfg, bool first_run) {
    if (first_run) return build_onboarding_page_html(cfg);  // the first-run chooser is now the 4-step onboarding
    const ThemePalette pal = cfg.palette();
    std::string use = cfg.beta.preset;
    if (!beta::find_preset(use) || !cfg.beta.is_installed(use)) use = "classic";
    const bool voted = !cfg.beta.voted.empty();
    const std::string last_fav = reskin_last_favourite(cfg);
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>" << (first_run ? "Choose your look" : "Reskins") << " // Prowseir</title><style>"
      << page_base_css(pal)
      // The colour preview (JS, set on <html>) drives --afg; the shared sheet reads --accent-fg, so link them.
      << ":root{--afg:" << pal.accent_fg << ";--accent-fg:var(--afg)}"
      << ".wrap{max-width:1120px;padding-bottom:120px}"
      << "fieldset{border:0;margin:0;padding:0;min-width:0}legend{padding:0}"
      << ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(310px,1fr));gap:16px}"
      << ".rk-card{background:var(--card);margin:0;display:flex;flex-direction:column;gap:12px}"
      << ".rk-card.on{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}"
      << ".rk-card>h2{margin:0}.rk-card p{margin:0;color:var(--muted);font-size:12px;flex:1}"
      << ".rk-sw{display:flex;height:16px;border:1px solid var(--border);border-radius:999px;overflow:hidden}.rk-sw i{flex:1}"
      << ".rk-ctl{display:flex;gap:16px;flex-wrap:wrap;border-top:1px solid var(--border);padding-top:12px}"
      << ".rk-ctl label,.vote label{display:flex;align-items:center;gap:8px;cursor:pointer}.rk-ctl label:has(:disabled){cursor:not-allowed;color:var(--muted)}"
      << ".vote{background:var(--card);margin:24px 0 0}.vote h2{font-size:18px}"
      << ".vote .favs{display:flex;flex-wrap:wrap;gap:8px 24px;margin:12px 0 16px}.vote p{margin:8px 0;color:var(--muted);font-size:12px;max-width:720px}"
      << ".vote .consent{font-weight:600}.vote[hidden],#votebody[hidden]{display:none}"
      << ".actions.sticky{position:sticky;bottom:0;padding:16px 0;margin-top:24px;background:var(--bg);border-top:1px solid var(--border)}"
      << "#status{color:var(--ok);font-size:13px}.note{color:var(--muted);font-size:12px;margin-top:16px}"
      << reskin_preview_css() << "</style></head><body><main class=\"wrap\">"
      << "<header class=\"page-head\"><div><span class=\"eyebrow\">Prowseir // by roman a. s. arco</span>"
      << "<h1>" << (first_run ? "Choose your look" : "Reskins") << "</h1>"
      << "<p>" << (first_run ? "Pick the reskins you want. You can switch any time in Settings &rarr; Reskins."
                             : "Install the reskins you like and switch between them. Original is always installed.") << "</p></div></header>"
      << "<form id=\"rk\" onsubmit=\"return false\"><fieldset><legend class=\"sr-only\">Available reskins</legend><div class=\"grid\">";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        const bool inst = cfg.beta.is_installed(id);
        const bool is_use = id == use;
        const std::string name = html_escape(reskin_display_name(id));
        o << "<article class=\"rk-card card" << (is_use ? " on" : "") << "\" data-card=\"" << id << "\"><h2>" << name << "</h2><p>" << html_escape(reskin_display_blurb(p)) << "</p>"
          << reskin_preview_html(p) << reskin_strip_html(p)
          << "<div class=\"rk-ctl\"><label><input type=\"checkbox\" data-install=\"" << id << "\"" << (inst ? " checked" : "") << (id == "classic" ? " disabled" : "")
          << "> Install<span class=\"sr-only\"> " << name << "</span></label>"
          << "<label><input type=\"radio\" name=\"use\" value=\"" << id << "\" data-use=\"" << id << "\"" << (is_use ? " checked" : "") << (inst ? "" : " disabled")
          << "> Use now<span class=\"sr-only\"> " << name << "</span></label></div></article>";
    }
    o << "</div></fieldset>";
    // Step 2: colours are chosen separately from the layout.
    o << "<section class=\"vote card\" id=\"colors\" aria-labelledby=\"colors-h\"><h2 id=\"colors-h\">Colours</h2>"
      << "<p>Use the reskin's own colours, or pick any theme. You can change this any time in Settings &rarr; Themes.</p><div class=\"favs\">"
      << "<label><input type=\"radio\" name=\"colors\" value=\"reskin\"" << (cfg.theme_follows_reskin ? " checked" : "") << "> Reskin's own colours</label>";
    for (const auto& [tk, tl] : UserConfig::all_themes()) {
        UserConfig tmp = cfg;
        tmp.set_theme_by_name(tk);
        const ThemePalette tp = tmp.palette();
        const bool on = !cfg.theme_follows_reskin && cfg.theme_name() == tk;
        o << "<label><input type=\"radio\" name=\"colors\" value=\"" << tk << "\"" << (on ? " checked" : "")
          << " data-pal='{\"bg\":\"" << tp.bg << "\",\"bar\":\"" << tp.bar << "\",\"card\":\"" << tp.card << "\",\"fg\":\"" << tp.fg
          << "\",\"muted\":\"" << tp.muted << "\",\"border\":\"" << tp.border << "\",\"strong\":\"" << tp.strong << "\",\"accent\":\""
          << tp.accent << "\",\"afg\":\"" << tp.accent_fg << "\",\"ok\":\"" << tp.ok << "\"}'> "
          << "<span class=\"rk-sw\" style=\"width:46px;height:12px;display:inline-flex\"><i style=\"background:" << tp.bg << "\"></i><i style=\"background:"
          << tp.fg << "\"></i><i style=\"background:" << tp.accent << "\"></i></span> " << html_escape(tl) << "</label>";
    }
    o << "</div></section>"
      << "<section class=\"vote card\" id=\"vote\" aria-labelledby=\"vote-h\"><h2 id=\"vote-h\">Help choose the favourite (optional)</h2>";
    if (voted) {
        o << "<p>Your last vote: <strong>" << html_escape(reskin_display_name(last_fav)) << "</strong>. "
          << "<button type=\"button\" class=\"btn btn-sm\" id=\"revote\">Vote again</button></p>";
    }
    o << "<div id=\"votebody\"" << (voted ? " hidden" : "") << "><fieldset><legend>Favourite</legend><div class=\"favs\">";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        o << "<label><input type=\"radio\" name=\"fav\" value=\"" << id << "\" data-fav=\"" << id << "\"" << (id == use ? " checked" : "") << "> "
          << html_escape(reskin_display_name(id)) << "</label>";
    }
    o << "</div></fieldset><label class=\"consent\"><input type=\"checkbox\" id=\"vote-ok\"> Count my picks as an anonymous vote</label>"
      << "<p>Nothing is sent unless this box is ticked and you press the button below. A vote contains exactly four things: a random vote id, the reskins you picked, your favourite, "
      << "and the app version. Nothing else is sent and your IP address is not stored. Tick it again later to replace your vote. "
      << "<a href=\"https://horeyeus.com/reskins\" target=\"_blank\" rel=\"noopener\">See the results on horeyeus.com/reskins</a>.</p></div></section>"
      << "<div class=\"actions sticky\"><button type=\"button\" class=\"btn btn-primary\" id=\"save\">" << (first_run ? "Save and start browsing" : "Save") << "</button>";
    if (first_run) o << "<button type=\"button\" class=\"btn\" id=\"keep\">Keep the original</button>";
    else o << "<a class=\"btn\" href=\"horeyeus://settings/?tab=reskins\">Back to settings</a>";
    o << "<span id=\"status\" role=\"status\" aria-live=\"polite\"></span></div></form>"
#if defined(__APPLE__) || defined(_WIN32)
      << "<p class=\"note\">Tab and toolbar arrangements are Linux-only for now; colours, start page and extension looks apply everywhere.</p>"
#endif
      << "</main><script>"
      << "const IDS=['classic','terracotta','ultraviolet','sage','avionics','abyss'];const FIRST=" << (first_run ? "true" : "false") << ";"
      << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
      << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
      << R"JS(
const $=s=>document.querySelector(s),$$=s=>Array.from(document.querySelectorAll(s));
let favTouched=false;
function ok(id){return IDS.indexOf(id)>=0;}
function installed(){return IDS.filter(id=>{const c=$('[data-install="'+id+'"]');return id==='classic'||(c&&c.checked);});}
function picked(sel){const r=$(sel+':checked');return r&&ok(r.value)?r.value:'classic';}
function refresh(){
 const inst=installed();let use=picked('input[name=use]');
 if(inst.indexOf(use)<0){use='classic';}
 $$('[data-use]').forEach(r=>{const on=inst.indexOf(r.dataset.use)>=0;r.disabled=!on;r.checked=(r.dataset.use===use);});
 $$('[data-card]').forEach(c=>c.classList.toggle('on',c.dataset.card===use));
 if(!favTouched){const f=$('[data-fav="'+use+'"]');if(f)f.checked=true;}
}
const ORIG=getComputedStyle(document.documentElement);const BASE={};['bg','bar','card','fg','muted','border','strong','accent','afg','ok'].forEach(k=>BASE[k]=ORIG.getPropertyValue('--'+k));
function previewColors(){const c=$('input[name=colors]:checked');let pal=BASE;if(c&&c.dataset.pal){try{pal=JSON.parse(c.dataset.pal);}catch(_){}}
 Object.keys(pal).forEach(k=>document.documentElement.style.setProperty('--'+k,pal[k]));}
document.addEventListener('change',e=>{const t=e.target;if(!t||!t.dataset)return;
 if(t.name==='colors')previewColors();
 if(t.dataset.fav)favTouched=true;
 if(t.dataset.install||t.dataset.use)refresh();});
function done(m){const s=$('#status');if(s)s.textContent=m;}
function save(){
 const inst=installed();const use=picked('input[name=use]');const fav=picked('input[name=fav]');
 if(!ok(use)||!inst.every(ok)||inst.indexOf(use)<0)return;
 const csv=inst.join(',');
 post('reskins_install:'+csv);post('reskin_switch:'+use);
 const col=$('input[name=colors]:checked');if(col)post('cfg_theme:'+col.value);
 const v=$('#vote-ok');
 if(v&&v.checked&&ok(fav))post('reskin_vote:'+fav+':'+csv+':1');
 if(FIRST)post('reskins_done');else done(v&&v.checked?'Saved. Vote sent.':'Saved.');
}
document.addEventListener('click',e=>{const t=e.target&&e.target.closest?e.target.closest('button'):null;if(!t)return;
 if(t.id==='save')save();
 else if(t.id==='keep'){post('reskins_install:classic');post('reskin_switch:classic');post('reskins_done');}
 else if(t.id==='revote')openVote();});
function openVote(){const b=$('#votebody');if(b)b.hidden=false;const r=$('#revote');if(r)r.hidden=true;const v=$('#vote');if(v)v.scrollIntoView({block:'center'});}
refresh();
if(location.hash==='#vote')openVote();else{try{history.scrollRestoration='manual';}catch(_){}scrollTo(0,0);}
)JS"
      << "</script></body></html>";
    return o.str();
}

inline std::string build_tor_blocked_page_html(const UserConfig& cfg) {
    std::string h = "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>Tor blocked</title><style>";
    h += page_base_css(cfg.palette());
    h += "</style></head><body><main class=\"page\" style=\"max-width:640px\"><div class=\"card\"><h2>Tor is not reachable</h2>"
         "<p class=\"muted\">This address was not opened, so nothing left your computer outside Tor. Retry Tor, or choose a direct (clearnet) connection on purpose.</p>"
         "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"post('tor_retry')\">Retry Tor</button>"
         "<button type=\"button\" class=\"btn btn-danger\" onclick=\"post('tor_direct')\">Open directly (clearnet)</button></div></div></main>"
         "<script>function post(m){window.webkit.messageHandlers.horeyeus.postMessage(" +
         ExtensionsManager::js_string_literal("@internal:" + cfg.bridge_token + ":") + "+m)}</script></body></html>";
    return h;
}

inline const char* home_page_script_body() {
    return R"HOME(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function setEngine(e){engine=e;post('cfg_engine:'+e);document.querySelectorAll('[data-eng]').forEach(b=>{const active=b.dataset.eng===e;b.classList.toggle('active',active);b.setAttribute('aria-pressed',String(active));});}
function searchTarget(raw){
 const q=raw.trim();if(!q)return '';
 const low=q.toLowerCase();
 const pages=['home','bookmarks','settings','extensions','notes','downloads','history','account','passwords'];
 for(const p of pages)if(low==='about:'+p||low==='horeyeus://'+p)return 'horeyeus://'+p+'/';
 const map={ddg:'https://duckduckgo.com/?q=',wikipedia:'https://en.wikipedia.org/w/index.php?search=',scholar:'https://scholar.google.com/scholar?q=',brave:'https://search.brave.com/search?q=',startpage:'https://www.startpage.com/sp/search?query='};
 const bang=q.match(/^\?(w|s|b|ddg|sp)\s+([\s\S]*)$/i);
 if(bang){const keys={w:'wikipedia',s:'scholar',b:'brave',ddg:'ddg',sp:'startpage'};return map[keys[bang[1].toLowerCase()]]+encodeURIComponent(bang[2].trim()).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());}
 if(/^(https?:\/\/|file:\/\/|horeyeus:\/\/)/i.test(q)||low==='about:blank')return q;
 const authority=low.split(/[/?#]/)[0];
 const match=authority.match(/^(localhost|127\.0\.0\.1|\[[0-9a-f:.]+\]|[a-z0-9-]+(?:\.[a-z0-9-]+)+)(?::([0-9]{1,5}))?$/i);
 if(match&&!/[\s<>"'\\]/.test(q)&&(!match[2]||(+match[2]>0&&+match[2]<=65535))&&validSearchHost(match[1])){const local=['localhost','127.0.0.1','[::1]'].includes(match[1]);return (local?'http://':'https://')+q;}
 return (map[engine]||map.ddg)+encodeURIComponent(q).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());
}
function validSearchHost(host){if(host==='localhost')return true;if(host.startsWith('[')){try{return host.includes(':')&&new URL('https://'+host).hostname.length>0;}catch(_){return false;}}return host.length<=253&&host.split('.').every(label=>label.length>0&&label.length<=63&&!label.startsWith('-')&&!label.endsWith('-'));}
function goSearch(){const target=searchTarget(document.getElementById('q').value);if(target)location.href=target;return false;}
function filterBookmarks(){const query=document.getElementById('bookmark-filter').value.trim().toLocaleLowerCase();let visible=0;document.querySelectorAll('[data-bookmark]').forEach(row=>{row.hidden=!row.textContent.toLocaleLowerCase().includes(query);if(!row.hidden)visible++;});document.getElementById('bookmark-count').textContent=visible+' shown';document.getElementById('no-matches').hidden=visible!==0;}
document.addEventListener('keydown',e=>{if(e.ctrlKey||e.metaKey||e.altKey||e.isComposing)return;const el=e.target;if(el.closest&&el.closest('input,textarea,select,[contenteditable="true"],button,a'))return;if(e.key==='/'){e.preventDefault();document.getElementById('q').focus();}});
)HOME";
}


// ===== Start page search suggestions =====
// The ranking rule is documented once in history_suggest.hpp ("ONE RULE") and mirrored in
// home_suggest_script() below. Data is embedded at build time (nothing is fetched while typing).
inline std::string home_suggest_data_json(const BookmarkManager& bm, const PrivacyManager* pm) {
    std::vector<SuggestBookmark> marks;
    for (const auto& b : bm.page_bookmarks()) marks.push_back(SuggestBookmark{b.url, b.title});
    static const std::vector<std::string> none;
    const std::vector<SuggestEntry> entries = suggest_entries(pm ? pm->history() : none, marks, 500);
    std::string j = "[";
    bool first = true;
    for (const auto& e : entries) {
        const char* t = e.kind == SuggestKind::Past ? "past" : e.kind == SuggestKind::Page ? "page"
                        : e.kind == SuggestKind::Bookmark ? "bookmark" : "rec";
        if (!first) j += ",";
        first = false;
        j += "{\"k\":" + ExtensionsManager::js_string_literal(e.key) + ",\"l\":" + ExtensionsManager::js_string_literal(e.label) +
             ",\"v\":" + ExtensionsManager::js_string_literal(e.value) + ",\"t\":\"" + t + "\"";
        if (!e.url_key.empty()) j += ",\"u\":" + ExtensionsManager::js_string_literal(e.url_key);
        j += "}";
    }
    return j + "]";
}

// The browser's answer to the start page's "websug:<text>" message: a call of the page's hyWebSug().
inline std::string home_web_suggest_reply_js(const std::string& typed, const std::vector<std::string>& web) {
    std::string js = "if(window.hyWebSug)window.hyWebSug(" + ExtensionsManager::js_string_literal(typed) + ",[";
    for (size_t i = 0; i < web.size(); ++i) js += (i ? "," : "") + ExtensionsManager::js_string_literal(web[i]);
    return js + "]);";
}

inline const char* home_suggest_css() {
    // Self-contained: own class names (no .card/.item/.pill rules of any layout apply) and only the palette
    // variables page_vars_css() defines for every layout (--panel --border --card --fg --muted --accent --font).
    return R"SUGG(
.search-box{position:relative}
.hy-sugg{position:absolute;left:0;right:0;top:calc(100% + 6px);z-index:1000;box-sizing:border-box;margin:0;padding:6px;list-style:none;text-align:left;max-height:min(380px,60vh);overflow:auto;background:var(--panel);border:1px solid var(--border);border-radius:12px;box-shadow:none;visibility:hidden;opacity:0;transform:translateY(-4px);pointer-events:none;transition:opacity 120ms ease-out,transform 120ms ease-out,visibility 120ms}
.hy-sugg.open{visibility:visible;opacity:1;transform:none;pointer-events:auto}
.hy-sg{display:flex;align-items:center;gap:10px;box-sizing:border-box;height:36px;margin:0;padding:0 10px;list-style:none;border:0;border-radius:8px;background:transparent;color:var(--fg);font:400 13px/1.2 var(--font);letter-spacing:0;text-transform:none;cursor:pointer}
.hy-sg::marker{content:none}
.hy-sg:hover,.hy-sg.active{background:var(--card)}
.hy-sg-i{flex:none;width:16px;height:16px;fill:none;stroke:var(--muted);stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round}
.hy-sg.active .hy-sg-i{stroke:var(--accent)}
.hy-sg-t{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.hy-sg-k{flex:none;font-size:12px;color:var(--muted)}
@media (prefers-reduced-motion:reduce){.hy-sugg{transition:none;transform:none}}
@media (prefers-reduced-motion:no-preference){.hy-sugg.hy-anim .hy-sg{animation:hy-sg-in 160ms ease-out both}@keyframes hy-sg-in{from{opacity:0;transform:translateY(4px)}to{opacity:1;transform:none}}}
)SUGG";
}

// animate (UserConfig::suggestion_animation_enabled): rows fade and slide in whenever the list opens or is
// rebuilt (every typed key). The CSS runs only under prefers-reduced-motion:no-preference.
inline const char* home_suggest_markup(bool animate) {
    return animate ? "<ul class=\"hy-sugg hy-anim\" id=\"q-sugg\" role=\"listbox\" aria-label=\"Search suggestions\"></ul>"
                   : "<ul class=\"hy-sugg\" id=\"q-sugg\" role=\"listbox\" aria-label=\"Search suggestions\"></ul>";
}

inline const char* home_suggest_script() {
    return R"SUGG(
document.addEventListener('DOMContentLoaded',()=>{
const input=document.getElementById('q'),box=document.getElementById('q-sugg');
if(!input||!box||typeof SUGGEST_DATA==='undefined')return;
const WS=/[ \t\n\r\f\v]+/g,WSE=/^[ \t\n\r\f\v]+|[ \t\n\r\f\v]+$/g;
const KINDS=['past','page','bookmark','rec'],CAP=[4,4,3,2];
function low(s){return s.replace(/[A-Z]/g,c=>c.toLowerCase());}
function urlKey(s){s=low(s);if(s.startsWith('https://'))s=s.slice(8);else if(s.startsWith('http://'))s=s.slice(7);if(s.startsWith('www.'))s=s.slice(4);return s;}
function isWord(c){return (c>=48&&c<=57)||(c>=65&&c<=90)||(c>=97&&c<=122)||c>=128;}
function rank(h,n){if(!n)return 0;let p=h.indexOf(n);if(p<0)return 0;if(p===0)return 3;for(;p>=0;p=h.indexOf(n,p+1)){if(!isWord(h.charCodeAt(p-1)))return 2;}return 1;}
function looksAddr(t){return t.indexOf(' ')<0&&(t.indexOf('://')>=0||t.indexOf('.')>=0||t.indexOf('/')>=0||t.indexOf(':')>=0);}
function suggest(typed,max){
 const t=low(typed).replace(WSE,'').replace(WS,' ');
 if(!t||t.length>256)return [];
 const u=urlKey(t),all=[];let real=0,recHits=0;
 SUGGEST_DATA.forEach((e,i)=>{let r=0;
  if(e.t==='past')r=e.k===t?0:rank(e.k,t);
  else if(e.t==='page')r=rank(e.k,u);
  else if(e.t==='bookmark')r=Math.max(rank(e.k,t),rank(e.u||'',u));
  else r=rank(e.k,t);
  if(r>0){all.push([r,KINDS.indexOf(e.t),i,e]);if(e.t==='rec')recHits++;else real++;}});
 if(!real){
  if(recHits)return all.slice(0,Math.min(max,6)).map(x=>x[3]);
  if(t.indexOf(' ')>=0||looksAddr(t))return [];
  return SUGGEST_DATA.filter(e=>e.t==='rec').slice(0,Math.min(max,6));}
 all.sort((a,b)=>b[0]-a[0]||a[1]-b[1]||a[2]-b[2]);
 const taken=[0,0,0,0],pick=new Array(all.length).fill(false);let used=0;
 for(let i=0;i<all.length&&used<max;i++){const k=all[i][1];if(taken[k]>=CAP[k])continue;taken[k]++;pick[i]=true;used++;}
 for(let i=0;i<all.length&&used<max;i++)if(!pick[i]){pick[i]=true;used++;}
 return all.filter((x,i)=>pick[i]).map(x=>x[3]);
}
const LABEL={past:'Past search',page:'Page',bookmark:'Bookmark',rec:'Suggested'};
const ICON={
 past:'<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
 page:'<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18"/>',
 bookmark:'<path d="M12 3l2.8 5.8 6.2.9-4.5 4.4 1.1 6.2L12 17.3 6.4 20.3l1.1-6.2L3 9.7l6.2-.9z"/>',
 rec:'<circle cx="11" cy="11" r="6.5"/><path d="M16 16l5 5"/>'};
function shown(e){return (e.t==='page'||e.t==='bookmark')&&/^https?:\/\//i.test(e.l)?e.l.replace(/^https?:\/\/(www\.)?/i,'').replace(/\/$/,''):e.l;}
let rows=[],active=-1;
function close(){box.classList.remove('open');input.setAttribute('aria-expanded','false');input.removeAttribute('aria-activedescendant');active=-1;}
function mark(){box.querySelectorAll('.hy-sg').forEach((li,i)=>{const on=i===active;li.classList.toggle('active',on);li.setAttribute('aria-selected',String(on));if(on){input.setAttribute('aria-activedescendant',li.id);li.scrollIntoView({block:'nearest'});}});if(active<0)input.removeAttribute('aria-activedescendant');}
function choose(i){const e=rows[i];if(!e)return;input.value=e.v;close();goSearch();}
// Live suggestions from the search provider (WEB_SUG: the setting is on and Tor mode is off). The page only
// posts the typed text; the browser fetches and answers with hyWebSug(text,[...]). Same merge rule as
// suggest_merge_web (web_suggest.hpp): local past/page/bookmark rows first (at most 4), then the web rows.
function norm(s){return low(s).replace(WSE,'').replace(WS,' ');}
function webWanted(v){const t=norm(v);if(t.length<2||t.length>256)return false;return !['horeyeus://','goudp://','go://','file:','about:','?w','?s','?b'].some(p=>t.startsWith(p));}
function mergeWeb(local,web,typed,max){
 const out=[],seen=[norm(typed)];let added=0;
 local.forEach(e=>{if(e.t==='rec'||out.length>=4||out.length>=max)return;out.push(e);seen.push(norm(e.l),norm(e.v));});
 web.forEach(w=>{if(out.length>=max||typeof w!=='string')return;const k=norm(w);if(!k||seen.indexOf(k)>=0)return;seen.push(k);out.push({t:'rec',k:k,l:w,v:w});added++;});
 return added?out:local;
}
window.hyWebSug=function(q,list){
 if(typeof WEB_SUG==='undefined'||!WEB_SUG||!Array.isArray(list)||q!==input.value||document.activeElement!==input||active>=0)return;
 const merged=mergeWeb(suggest(input.value,8),list,q,8);
 if(merged.length)draw(merged,true);
};
function render(){
 const local=suggest(input.value,8);
 if(typeof WEB_SUG!=='undefined'&&WEB_SUG&&webWanted(input.value))post('websug:'+input.value);
 draw(local,false);
}
function draw(list,still){
 rows=list;box.textContent='';
 if(!rows.length){close();return;}
 rows.forEach((e,i)=>{
  const li=document.createElement('li');li.className='hy-sg';if(still)li.style.animation='none';li.id='q-sugg-'+i;li.setAttribute('role','option');li.setAttribute('aria-selected','false');
  const ic=document.createElementNS('http://www.w3.org/2000/svg','svg');ic.setAttribute('class','hy-sg-i');ic.setAttribute('viewBox','0 0 24 24');ic.setAttribute('aria-hidden','true');ic.innerHTML=ICON[e.t];
  const tx=document.createElement('span');tx.className='hy-sg-t';tx.textContent=shown(e);
  const kd=document.createElement('span');kd.className='hy-sg-k';kd.textContent=LABEL[e.t];
  li.append(ic,tx,kd);
  li.addEventListener('mousedown',ev=>{ev.preventDefault();choose(i);});
  li.addEventListener('mousemove',()=>{if(active!==i){active=i;mark();}});
  box.appendChild(li);});
 active=-1;box.classList.add('open');input.setAttribute('aria-expanded','true');
}
input.setAttribute('role','combobox');input.setAttribute('aria-autocomplete','list');input.setAttribute('aria-controls','q-sugg');input.setAttribute('aria-expanded','false');
input.addEventListener('input',render);
input.addEventListener('blur',()=>setTimeout(close,120));
input.addEventListener('keydown',e=>{
 const open=box.classList.contains('open');
 if(e.key==='ArrowDown'||e.key==='ArrowUp'){
  if(!open){if(input.value.trim())render();if(!box.classList.contains('open'))return;e.preventDefault();return;}
  e.preventDefault();const n=rows.length;active=e.key==='ArrowDown'?(active+1)%n:(active<=0?n-1:active-1);mark();
 }else if(e.key==='Enter'){if(open&&active>=0){e.preventDefault();choose(active);}}
 else if(e.key==='Escape'){if(open){e.preventDefault();e.stopPropagation();close();}}
});
});
)SUGG";
}

// ===== Developer beta start page layouts (dock / centered / cards / hud / panels) =====
inline std::string beta_icon_svg(const std::string& name, int px = 18, const std::string& cls = "i") {
    static const std::vector<std::pair<const char*, const char*>> kPaths = {
        {"eye", "<path d=\"M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z\"/><circle cx=\"12\" cy=\"12\" r=\"3\"/>"},
        {"lock", "<rect x=\"5\" y=\"11\" width=\"14\" height=\"10\" rx=\"2\"/><path d=\"M8 11V8a4 4 0 0 1 8 0v3\"/>"},
        {"book", "<path d=\"M3 5.5C5.5 4 9 4 12 6c3-2 6.5-2 9-.5V19c-2.5-1.5-6-1.5-9 .5-3-2-6.5-2-9-.5z\"/><path d=\"M12 6v13.5\"/>"},
        {"palette", "<path d=\"M12 3a9 9 0 1 0 0 18c1.4 0 2-1 1.5-2.2-.6-1.4.3-2.8 1.8-2.8H18a3 3 0 0 0 3-3C21 6.5 17 3 12 3z\"/><circle cx=\"7.5\" cy=\"11\" r=\"1\"/><circle cx=\"10\" cy=\"7.5\" r=\"1\"/><circle cx=\"14.5\" cy=\"7.5\" r=\"1\"/>"},
        {"shield", "<path d=\"M12 3l8 3v6c0 4.5-3.2 8-8 9-4.8-1-8-4.5-8-9V6z\"/><path d=\"M9 12l2 2 4-4\"/>"},
        {"star", "<path d=\"M12 3l2.8 5.8 6.2.9-4.5 4.4 1.1 6.2L12 17.3 6.4 20.3l1.1-6.2L3 9.7l6.2-.9z\"/>"},
        {"bolt", "<path d=\"M13 2L4 14h7l-1 8 9-12h-7z\"/>"},
        {"grid", "<rect x=\"4\" y=\"4\" width=\"7\" height=\"7\"/><rect x=\"13\" y=\"4\" width=\"7\" height=\"7\"/><rect x=\"4\" y=\"13\" width=\"7\" height=\"7\"/><rect x=\"13\" y=\"13\" width=\"7\" height=\"7\"/>"},
        {"home", "<path d=\"M3 11l9-8 9 8\"/><path d=\"M5 10v10h14V10\"/>"},
        {"download", "<path d=\"M12 3v12\"/><path d=\"M7 11l5 5 5-5\"/><path d=\"M4 20h16\"/>"},
        {"history", "<path d=\"M3 12a9 9 0 1 0 3-6.7\"/><path d=\"M3 4v5h5\"/><path d=\"M12 8v5l3 2\"/>"},
        {"bookmark", "<path d=\"M6 3h12v18l-6-4-6 4z\"/>"},
        {"note", "<path d=\"M6 3h9l4 4v14H6z\"/><path d=\"M9 12h7M9 16h7\"/>"},
        {"user", "<circle cx=\"12\" cy=\"8\" r=\"4\"/><path d=\"M4 21c1-4.5 4-6 8-6s7 1.5 8 6\"/>"},
        {"puzzle", "<path d=\"M5 8h5V6a2 2 0 1 1 4 0v2h5v5h-2a2 2 0 1 0 0 4h2v3H5z\"/>"},
        {"gear", "<circle cx=\"12\" cy=\"12\" r=\"3\"/><path d=\"M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9l2.1 2.1M17 17l2.1 2.1M4.9 19.1L7 17M17 7l2.1-2.1\"/>"},
        {"plus", "<path d=\"M12 5v14M5 12h14\"/>"},
    };
    for (const auto& [k, v] : kPaths) {
        if (name == k) {
            return "<svg class=\"" + cls + "\" width=\"" + std::to_string(px) + "\" height=\"" + std::to_string(px) +
                   "\" viewBox=\"0 0 24 24\" aria-hidden=\"true\" focusable=\"false\">" + v + "</svg>";
        }
    }
    return {};
}

inline std::string beta_home_nav_html(const AccountSession& acc, size_t hist_cnt) {
    struct Item { const char* num; const char* icon; const char* href; std::string label; };
    const std::vector<Item> items = {
        {"01", "home", "horeyeus://home/", "Start page"},
        {"02", "download", "horeyeus://downloads/", "Downloads"},
        {"03", "history", "horeyeus://history/", "History (" + std::to_string(hist_cnt) + ")"},
        {"04", "bookmark", "horeyeus://bookmarks/", "Bookmarks"},
        {"05", "note", "horeyeus://notes/", "Notes &amp; mindmap"},
        {"06", "user", "horeyeus://account/", acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Project account")},
        {"07", "puzzle", "horeyeus://extensions/", "Extensions"},
        {"08", "gear", "horeyeus://settings/", "Settings"},
    };
    std::ostringstream o;
    o << "<nav aria-label=\"Workspace\">";
    for (size_t i = 0; i < items.size(); ++i) {
        o << "<a" << (i == 0 ? " aria-current=\"page\"" : "") << " href=\"" << items[i].href << "\"><span class=\"n\">" << items[i].num
          << "</span>" << beta_icon_svg(items[i].icon, 18, "i ic") << "<span class=\"t\">" << items[i].label << "</span></a>";
    }
    o << "</nav>";
    return o.str();
}

inline std::string beta_home_brand_html(const std::string& edition = "Base &middot; free &middot; no AI") {
    return "<a class=\"brand\" href=\"horeyeus://home/\" aria-label=\"Prowseir home\">" + build_horeyeus_mark_svg(44) +
           "<div class=\"bt\">Prowseir<span class=\"edition\">" + edition + "</span></div></a>";
}

inline std::string beta_home_rail_note_html(const AccountSession& acc, size_t saved_sites_cnt, const std::string& fg) {
    std::ostringstream o;
    o << "<div class=\"rail-note\"><strong><i class=\"status-dot\" aria-hidden=\"true\"></i>100% free &amp; built-in privacy.</strong>"
      << "Choose what works for you in Settings. Saved sites (" << saved_sites_cnt
      << ").<a class=\"signin\" href=\"horeyeus://account/\">"
      << (acc.is_signed_in() ? ("Signed in as @" + html_escape(acc.username) + " &rarr;") : std::string("Sign in to your account &rarr;"))
      << "</a>" << build_creator_arch_svg(fg) << "</div>";
    return o.str();
}


// Driftline: the goudp:// encrypted chat. A start-page button opens this panel; "Open chat" follows a
// real link (each port opens goudp:// only from a user's click) and the Android app is linked below.
inline std::string driftline_button_html() {
    return "<button type=\"button\" class=\"theme-link\" onclick=\"showDriftline()\" aria-haspopup=\"dialog\">Driftline chat</button>";
}

inline std::string driftline_panel_html() {
    return R"DLP(<div id="driftline" class="dlp" role="dialog" aria-modal="true" aria-labelledby="dlp-title" hidden onclick="if(event.target===this)hideDriftline()">
<form class="dlp-card" onsubmit="return openDriftline()">
<h2 id="dlp-title">Driftline</h2>
<p>Private conversations with Driftline. Paste a chat address to join:</p>
<label class="sr-only" for="dlp-url">Server address</label>
<input id="dlp-url" type="text" autocomplete="off" spellcheck="false" placeholder="goudp://host:port/fingerprint">
<p class="dlp-err" id="dlp-err" role="alert"></p>
<div class="dlp-row"><button type="submit" class="dlp-go">Open chat &rarr;</button><button type="button" onclick="hideDriftline()">Close</button></div>
<h3 class="dlp-h">Find someone</h3>
<div class="dlp-row"><label class="sr-only" for="dlp-find">Prowseir account name</label><input id="dlp-find" type="text" autocomplete="off" spellcheck="false" placeholder="Prowseir account name" maxlength="40"><button type="button" onclick="findDriftline()">Find</button></div>
<div id="dlp-found" aria-live="polite"></div>
<details><summary>More options</summary><h3 class="dlp-h">Your own server</h3>
<div class="dlp-row"><button type="button" onclick="post('driftline_local_start')">Run a server on this PC</button><button type="button" onclick="post('driftline_local_stop')">Stop it</button></div>
<p class="dlp-note">It runs while the browser is open. Its address is copied for you to share. The relay is still being set up.</p>
<p class="dlp-note"><a href="https://horeyeus.com/#dl-hub">Learn about hosted servers</a> and set up your public profile on horeyeus.com. Hosted services are still being set up.</p>
<p class="dlp-note">On Android: get the Driftline app from the <a href="https://horeyeus.com/fdroid/repo">F-Droid repo</a> or as a <a href="https://horeyeus.com/fdroid/repo/com.horeyeus.udpchat_1.apk">direct .apk</a>.</p>
<a href="https://horeyeus.com/#docs">Docs &rarr;</a></details><a id="dlp-link" hidden></a>
</form></div>
<style>button.theme-link{background:transparent;cursor:pointer;font-family:inherit}.dlp{position:fixed;inset:0;z-index:50;display:grid;place-items:center;background:rgba(0,0,0,.6)}.dlp[hidden]{display:none}
.dlp-card{width:min(460px,92vw);max-height:90vh;overflow-y:auto;background:var(--panel);color:var(--fg);border:1px solid var(--border);border-radius:12px;padding:24px;display:flex;flex-direction:column;gap:12px;font:400 13px/1.5 Inter,Cantarell,'Noto Sans','DejaVu Sans',system-ui,sans-serif}
.dlp-card h2{margin:0;font-size:18px;font-weight:600}.dlp-card p{margin:0;font-size:13px;color:var(--muted)}.dlp-card a{color:var(--accent)}
.dlp-card input{background:var(--bg);color:var(--fg);border:1px solid var(--border);border-radius:8px;min-height:36px;padding:8px 12px;font:400 13px ui-monospace,'DejaVu Sans Mono',monospace}
.dlp-card input:focus{outline:none;border-color:var(--accent);box-shadow:0 0 0 3px color-mix(in srgb,var(--accent) 30%,transparent)}
.dlp-row{display:flex;gap:8px}.dlp-row button{min-height:36px;padding:0 16px;border:1px solid var(--border);border-radius:8px;background:var(--bg);color:var(--fg);font:500 13px Inter,Cantarell,'Noto Sans','DejaVu Sans',system-ui,sans-serif;cursor:pointer}
.dlp-row input{flex:1;min-width:0}.dlp-h{margin:8px 0 0;font-size:15px;font-weight:600}#dlp-found a{display:block;margin:4px 0}#dlp-found .dlp-dm{font-weight:600}
.dlp-row .dlp-go{background:var(--accent);color:var(--accent-fg);border-color:var(--accent);font-weight:600}.dlp-err{color:var(--danger,#ff6b6b)!important;min-height:1em}
.dlp-note{font-size:12px!important}.dlp-card summary{cursor:pointer;font-weight:500}.dlp-card :focus-visible{outline:2px solid var(--accent);outline-offset:2px}</style>
<script>
function showDriftline(){const d=document.getElementById('driftline');d.hidden=false;document.getElementById('dlp-err').textContent='';document.getElementById('dlp-url').focus();}
function hideDriftline(){document.getElementById('driftline').hidden=true;}
function openDriftline(){
 const u=document.getElementById('dlp-url').value.trim();
 if(u.length>512||!/^goudp:\/\/[a-z0-9.\-\[\]:]+:[0-9]{1,5}\/[a-z0-9_-]+$/i.test(u)){document.getElementById('dlp-err').textContent='That is not a goudp://host:port/fingerprint address.';return false;}
 const a=document.getElementById('dlp-link');a.href=u;a.click();return false;
}
async function findDriftline(){
 const box=document.getElementById('dlp-found');box.textContent='Looking\u2026';
 const name=document.getElementById('dlp-find').value.trim().replace(/^@/,'');
 if(!/^[A-Za-z0-9_.-]{1,40}$/.test(name)){box.textContent='Type an account name.';return;}
 const ok=u=>/^goudp:\/\/[a-z0-9.\-\[\]:]+:[0-9]{1,5}\/[a-z0-9_-]+$/i.test(u);
 const link=(text,href,cls)=>{const a=document.createElement('a');a.textContent=text;a.href=href;if(cls)a.className=cls;return a;};
 try{
  const r=await fetch('https://horeyeus.com/api/driftline?action=find&name='+encodeURIComponent(name));
  box.textContent='';
  if(!r.ok){box.textContent='No public Driftline profile for \u201c'+name+'\u201d.';return;}
  const p=await r.json();
  if(p.home&&ok(p.home.url)&&/^[a-z0-9_.-]{1,32}$/.test(p.home.chatName))box.appendChild(link('Chat with @'+p.name+' \u2192',p.home.url+'#dm='+p.home.chatName,'dlp-dm'));
  for(const s of (p.servers||[]))if(ok(s.url))box.appendChild(link('Join '+String(s.name).slice(0,40)+' \u2192',s.url));
  if(!box.childNodes.length)box.textContent='This profile shares nothing yet.';
 }catch(_){box.textContent='Could not reach horeyeus.com.';}
}
document.addEventListener('keydown',e=>{if(e.key==='Escape'&&!document.getElementById('driftline').hidden)hideDriftline();});
</script>)DLP";
}

inline std::string beta_home_topline_html(const UserConfig& cfg, const AccountSession& acc, const std::string& eyebrow) {
    std::ostringstream o;
    o << "<header class=\"topline\"><span class=\"eyebrow\">" << eyebrow << "</span><div class=\"toplinks\">"
      << "<a class=\"theme-link\" href=\"horeyeus://settings/?tab=reskins\">Reskin: " << html_escape(reskin_display_name(cfg.beta.preset)) << " &middot; Switch</a>"
      << "<a class=\"theme-link\" href=\"horeyeus://account/\">"
      << (acc.is_signed_in() ? ("@" + html_escape(acc.username) + " &middot; Karma " + std::to_string(acc.karma)) : std::string("Sign in / account"))
      << "</a><a class=\"theme-link\" href=\"horeyeus://settings/?tab=themes\">Theme / " << html_escape(cfg.theme_display_label()) << "</a>"
      << driftline_button_html() << "</div></header>";
    return o.str();
}

inline std::string beta_home_hero_html(const std::string& layout) {
    std::ostringstream o;
    o << "<section class=\"hero\" aria-labelledby=\"welcome\"><span class=\"eyebrow\">Your space on the web</span>"
      << "<h1 id=\"welcome\">The web looks<br><span>good on you.</span></h1>"
      << "<p>Find your favorite places, gather your ideas, and make every day a little more colorful.</p></section>";
    (void)layout;
    return o.str();
}

inline std::string beta_home_search_html(const UserConfig& cfg) {
    std::ostringstream o;
    o << "<section class=\"search\" aria-label=\"Web search\"><div class=\"search-panel\"><form class=\"search-box\" onsubmit=\"return goSearch();\">"
      << "<label class=\"sr-only\" for=\"q\">Search the web or enter a web address</label>"
      << "<span class=\"s-ic\">" << "<svg class=\"i\" width=\"16\" height=\"16\" viewBox=\"0 0 24 24\" aria-hidden=\"true\" focusable=\"false\"><circle cx=\"11\" cy=\"11\" r=\"6.5\"/><path d=\"M16 16l5 5\"/></svg>" << "</span>"
      << "<input id=\"q\" type=\"text\" autocomplete=\"off\" spellcheck=\"false\" placeholder=\"Search or enter a web address\">"
      << "<button class=\"go\" type=\"submit\">Go &rarr;</button>" << home_suggest_markup(cfg.suggestion_animation_enabled) << "</form><div class=\"engines\"><span class=\"eng-l\">Search with</span>";
    for (const auto& [key, label] : std::vector<std::pair<std::string, std::string>>{
             {"ddg", "DuckDuckGo"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"},
             {"brave", "Brave"}, {"startpage", "Startpage"}}) {
        const bool active = cfg.search_engine == key || (key == "wikipedia" && cfg.search_engine == "wiki");
        o << "<button type=\"button\" class=\"pill" << (active ? " active" : "") << "\" data-eng=\"" << key
          << "\" aria-pressed=\"" << (active ? "true" : "false") << "\" onclick=\"setEngine('" << key << "')\">" << label << "</button>";
    }
    o << "</div></div><p class=\"search-hint\"><kbd>/</kbd> Focus search &nbsp; &middot; &nbsp; <kbd>?w</kbd> Wikipedia &nbsp; <kbd>?s</kbd> Scholar &nbsp; <kbd>?b</kbd> Brave &nbsp; <kbd>?sp</kbd> Startpage</p></section>";
    return o.str();
}

inline std::string beta_home_workspace_html() {
    return "<div class=\"section-head\"><h2>Make room for your ideas</h2><span class=\"count\">Built in</span></div>"
           "<section class=\"workspace-grid\" aria-label=\"Workspace tools\">"
           "<a class=\"workspace-card\" href=\"horeyeus://notes/\"><span class=\"number\">01 / Think it through</span><h3>Connect the dots.</h3><p>Notes, images, and red-string connections on an infinite canvas. Keep it local or export your board.</p><span class=\"cta\">Open notes &amp; mindmap &rarr;</span></a>"
           "<a class=\"workspace-card\" href=\"horeyeus://extensions/\"><span class=\"number\">02 / Make it yours</span><h3>Your browser, your tools.</h3><p>Manage your extensions and choose which websites they run on.</p><span class=\"cta\">Manage extensions &rarr;</span></a></section>";
}

inline std::string beta_home_library_html(const BookmarkManager& bm, const UserConfig& cfg) {
    std::ostringstream out;
    out << "<div class=\"section-head\"><h2>Saved for later</h2><a href=\"horeyeus://bookmarks/\">Open library &rarr;</a></div>"
        << "<section class=\"library\" aria-label=\"Saved bookmarks\"><div class=\"library-tools\"><label class=\"sr-only\" for=\"bookmark-filter\">Filter bookmarks by title or address</label>"
        << "<input id=\"bookmark-filter\" type=\"search\" placeholder=\"Find a bookmark by title or address\" oninput=\"filterBookmarks()\" onkeydown=\"if(event.key==='Escape'){this.value='';filterBookmarks();}\">"
        << "<span class=\"count\" id=\"bookmark-count\" role=\"status\" aria-live=\"polite\">" << bm.page_bookmarks().size() << " saved</span></div>";
    size_t index = 0;
    for (const auto& page : bm.page_bookmarks()) {
        const auto target = normalize_browser_input(page.url, cfg);
        std::ostringstream num;
        num << std::setw(2) << std::setfill('0') << ++index;
        out << "<a data-bookmark class=\"bookmark-row\" href=\"" << html_escape(target) << "\"><span class=\"bookmark-mark\">" << num.str()
            << "</span><span class=\"bookmark-copy\"><span class=\"bookmark-title\">" << html_escape(page.title.empty() ? page.url : page.title)
            << "</span><span class=\"bookmark-url\">" << html_escape(page.url) << "</span></span><span class=\"arrow\" aria-hidden=\"true\">&nearr;</span></a>";
    }
    out << "<p class=\"empty\" id=\"no-matches\"" << (index ? " hidden" : "") << ">"
        << (index ? "No matching bookmarks. Try another title or address." : "Your library starts here. Press Ctrl+D on a page to save your first bookmark.")
        << "</p></section>";
    return out.str();
}

inline std::string beta_home_shortcuts_html() {
    return "<div class=\"shortcuts\" aria-label=\"Keyboard shortcuts\"><span><kbd>Ctrl+L</kbd> Address bar</span>"
           "<span><kbd>Ctrl+D</kbd> Save page</span><span><kbd>Ctrl+F</kbd> Find in page</span>"
           "<span><kbd>Ctrl+J</kbd> Downloads</span><span><kbd>Ctrl+H</kbd> History</span>"
           "<span><kbd>Ctrl+M</kbd> Mute tab</span><a href=\"horeyeus://settings/\"><kbd>Ctrl+,</kbd> Settings &rarr;</a></div>";
}

inline std::string beta_home_footer_html() {
    return "<footer><span>Prowseir &middot; 100% free desktop browser &middot; no built-in AI</span>"
           "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All rights reserved</span></footer>";
}

// Extension dock: one card per installed extension (all text escaped; ids only in data- attributes).
inline std::string beta_home_dock_html(const std::vector<HoreyeusExtension>* exts, const std::string& title) {
    std::ostringstream o;
    o << "<div class=\"dock-head\"><h2>" << title << "</h2><a href=\"horeyeus://extensions/\">Manage</a></div><div class=\"dock-list\">";
    if (!exts || exts->empty()) {
        o << "<a class=\"xc xc-empty\" href=\"horeyeus://extensions/\"><div class=\"xi\">" << beta_icon_svg("plus", 26)
          << "</div><div class=\"xb\"><h3>Add extensions</h3><p>Nothing installed yet. Open the extension manager.</p></div></a>";
    } else {
        for (const auto& e : *exts) {
            std::string sub = e.dock_subtitle;
            if (sub.empty()) {
                sub = ExtensionsManager::printable_ascii_or_utf8(e.description, 38);
                if (ExtensionsManager::printable_ascii_or_utf8(e.description, 100000).size() > sub.size()) sub += "...";
            }
            const std::string name = e.name.empty() ? e.id : e.name;
            o << "<article class=\"xc" << (e.enabled ? " on" : " off") << "\" data-ext-card><div class=\"xi\" aria-hidden=\"true\">";
            const std::string icon = beta_icon_svg(e.dock_icon, 26);
            if (!icon.empty()) {
                o << icon;
            } else {
                std::string first;
                if (!name.empty()) {
                    size_t n = 1;
                    while (n < name.size() && (static_cast<unsigned char>(name[n]) & 0xC0) == 0x80) ++n;
                    first = name.substr(0, n);
                }
                o << "<span class=\"xl\">" << html_escape(first) << "</span>";
            }
            o << "</div><div class=\"xb\"><h3>" << html_escape(name) << "</h3><p>" << html_escape(sub) << "</p></div>"
              << "<button type=\"button\" class=\"sw\" role=\"switch\" aria-checked=\"" << (e.enabled ? "true" : "false")
              << "\" aria-label=\"" << (e.enabled ? "Disable " : "Enable ") << html_escape(name) << "\" data-ext-toggle data-ext-id=\"" << html_escape(e.id)
              << "\"><i></i></button><div class=\"xa\">";
            for (const auto& [aid, label] : e.dock_actions) {
                o << "<button type=\"button\" class=\"ac\" data-ext-action=\"" << html_escape(aid) << "\" data-ext-id=\"" << html_escape(e.id) << "\""
                  << (e.enabled ? "" : " disabled") << ">" << html_escape(label) << "</button>";
            }
            o << "</div><a class=\"xm\" href=\"horeyeus://extensions/\" aria-label=\"Manage " << html_escape(name) << "\">Manage</a></article>";
        }
    }
    o << "</div><p class=\"dock-note\">Actions run on your most recent website tab.</p>";
    return o.str();
}

inline const char* beta_home_dock_script() {
    return R"JS(
document.addEventListener('click',function(e){const t=e.target&&e.target.closest?e.target.closest('[data-ext-toggle],[data-ext-action]'):null;if(!t||t.disabled)return;const id=t.dataset.extId||'';if(!/^[a-z0-9_-]{1,64}$/.test(id))return;
if(t.hasAttribute('data-ext-toggle')){post('ext_toggle:'+id);setTimeout(function(){location.reload();},180);return;}
const act=t.dataset.extAction||'';if(!/^[a-z0-9_-]{1,24}$/.test(act))return;post('ext_action:'+id+':'+act);});
(function(){try{history.scrollRestoration='manual';}catch(_){}
function top0(){var n=null;try{n=performance.getEntriesByType('navigation')[0];}catch(_){}if(n&&n.type==='reload')return;scrollTo(0,0);}
top0();addEventListener('load',top0);addEventListener('pageshow',top0);})();
)JS";
}

inline const char* beta_home_css_base() {
    return R"CSS(
*{box-sizing:border-box}html{overflow-anchor:none;scroll-behavior:auto}body{margin:0;background:var(--bg);color:var(--fg);font-family:var(--f);font-size:14px;line-height:1.5;font-variant-numeric:tabular-nums;overflow-anchor:none}
a{color:inherit;text-decoration:none}button,input{font:inherit}button{color:inherit;cursor:pointer}button:disabled{cursor:not-allowed;opacity:.45}
:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
.sr-only{position:absolute;width:1px;height:1px;padding:0;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}
svg.i{fill:none;stroke:currentColor;stroke-width:1.6;stroke-linecap:round;stroke-linejoin:round}
kbd{font:12px var(--fm);border:1px solid var(--border);padding:1px 5px;border-radius:calc(var(--r)/3);color:var(--fg)}
.eyebrow{font:12px var(--f);color:var(--muted)}
.brand{display:flex;gap:11px;align-items:center;letter-spacing:2px;font-size:14px;font-weight:800}.brand svg,.brand img{flex:none}.edition{display:block;font:12px var(--fm);letter-spacing:1.2px;color:var(--muted);margin-top:2px}
nav{display:grid;gap:4px}nav a{display:flex;align-items:center;gap:10px;padding:10px 12px;font-size:13px;border:1px solid transparent;border-radius:var(--r)}nav a:hover{border-color:var(--border)}
nav .n{font:12px var(--fm);color:var(--muted);min-width:20px}nav .ic{flex:none}
.rail-note{font-size:12px;color:var(--muted)}.rail-note strong{color:var(--fg);display:block;margin-bottom:6px}.status-dot{display:inline-block;width:6px;height:6px;border-radius:50%;background:var(--ok);margin-right:7px}.rail-note .signin{display:block;margin-top:10px;font:12px var(--fm);color:var(--accent)}.creator-arch{display:block;width:150px;height:auto;margin-top:16px}
.topline{display:flex;gap:14px;align-items:center;justify-content:space-between;flex-wrap:wrap}.toplinks{display:flex;gap:8px;flex-wrap:wrap}.theme-link{font:12px var(--fm);color:var(--muted);border:1px solid var(--border);padding:6px 10px;border-radius:var(--r)}.theme-link:hover{color:var(--fg);border-color:var(--accent)}
.hero h1{font-weight:600;line-height:1.1;margin:14px 0 16px}.hero h1 span{color:var(--accent)}.hero p{font-size:14px;color:var(--muted);max-width:570px;margin:0}
.search-box{display:flex;gap:8px;align-items:center}.search-box input{min-width:0;flex:1;background:var(--bg);border:1px solid var(--border);color:var(--fg);padding:15px 16px;font-size:15px;border-radius:var(--r)}.s-ic{display:none}
.go{padding:12px 24px;background:var(--accent);color:var(--accent-fg);border:1px solid var(--accent);font-weight:700;border-radius:var(--r)}
.engines{display:flex;flex-wrap:wrap;align-items:center;gap:6px;margin-top:10px}.eng-l{font:12px var(--fm);color:var(--muted);padding:4px 7px}.pill{background:transparent;border:1px solid var(--border);padding:6px 11px;font-size:12px;color:var(--muted);border-radius:var(--r)}.pill:hover{color:var(--fg);border-color:var(--accent)}.pill.active{color:var(--accent);border-color:var(--accent)}
.search-hint{font:12px var(--fm);color:var(--muted);margin:10px 0 24px}
.section-head{display:flex;align-items:center;justify-content:space-between;gap:12px;margin:26px 0 12px}.section-head h2{font-size:14px;margin:0;font-weight:600}.section-head a,.count{font:12px var(--fm);color:var(--muted)}.section-head a:hover{color:var(--accent)}
.workspace-grid{display:grid;grid-template-columns:1.3fr 1fr;gap:12px}.workspace-card{border:1px solid var(--border);background:var(--panel);padding:20px;display:block;min-width:0;border-radius:var(--r)}.workspace-card:hover{border-color:var(--accent)}.workspace-card .number{font:12px var(--fm);color:var(--accent)}.workspace-card h3{font-size:18px;margin:14px 0 8px;letter-spacing:-.3px}.workspace-card p{font-size:12px;color:var(--muted);margin:0;max-width:340px}.workspace-card .cta{display:block;margin-top:18px;font:12px var(--fm);color:var(--accent)}
.library{border:1px solid var(--border);border-radius:var(--r);overflow:hidden}.library-tools{padding:12px;background:var(--panel);display:flex;gap:12px;align-items:center}.library-tools input{min-width:0;flex:1;background:var(--bg);color:var(--fg);border:1px solid var(--border);padding:9px 12px;font-size:12px;border-radius:calc(var(--r)/1.5)}
.bookmark-row{display:flex;align-items:center;gap:14px;padding:13px 16px;border-top:1px solid var(--border);min-width:0}.bookmark-row:hover{background:var(--panel)}.bookmark-row[hidden]{display:none}.bookmark-mark{font:12px var(--fm);color:var(--muted);width:22px;flex-shrink:0}.bookmark-copy{min-width:0;flex:1}.bookmark-title{font-size:13px;display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.bookmark-url{font:12px var(--fm);color:var(--muted);display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.arrow{color:var(--accent);font-size:17px}.empty{margin:0;padding:22px 16px;color:var(--muted);font-size:12px;border-top:1px solid var(--border)}.empty[hidden]{display:none}
.shortcuts{margin:26px 0;display:flex;flex-wrap:wrap;gap:10px 20px;font-size:12px;color:var(--muted)}
footer{border-top:1px solid var(--border);padding:18px 0 4px;font:12px var(--fm);color:var(--muted);display:flex;gap:12px;justify-content:space-between;flex-wrap:wrap}
.dock-head{display:flex;align-items:baseline;justify-content:space-between;gap:10px;margin:0 0 12px}.dock-head h2{margin:0;font-size:13px;font-weight:600;color:var(--muted)}.dock-head a{font:12px var(--fm);color:var(--accent)}.dock-head a:hover{text-decoration:underline}
.dock-list{display:grid;gap:12px}.dock-note{font-size:12px;color:var(--muted);margin:12px 0 0}
.xc{display:grid;grid-template-columns:auto minmax(0,1fr) auto;grid-template-areas:"i b s" "a a a" "m m m";gap:6px 12px;align-items:center;padding:14px;background:var(--panel);border:1px solid var(--border);border-radius:var(--r);min-width:0}
.xc.xc-empty{grid-template-areas:"i b b";}.xc.xc-empty:hover{border-color:var(--accent)}
.xi{grid-area:i;width:40px;height:40px;display:grid;place-items:center;color:var(--accent);border:1px solid var(--border);border-radius:var(--r)}.xl{font:700 18px var(--f);text-transform:uppercase}
.xb{grid-area:b;min-width:0}.xb h3{margin:0;font-size:14px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.xb p{margin:2px 0 0;font-size:12px;color:var(--muted);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.xa{grid-area:a;display:flex;flex-wrap:wrap;gap:6px}.xa:empty{display:none}.ac{background:transparent;border:1px solid var(--border);padding:5px 11px;font-size:12px;border-radius:var(--r)}.ac:hover:not(:disabled){border-color:var(--accent);color:var(--accent)}
.xm{grid-area:m;font:12px var(--fm);color:var(--muted)}.xm:hover{color:var(--accent)}
.sw{grid-area:s;position:relative;width:38px;height:22px;padding:0;border:1px solid var(--strong);background:var(--bg);border-radius:11px}.sw i{position:absolute;top:3px;left:3px;width:14px;height:14px;border-radius:50%;background:var(--muted)}.sw[aria-checked=true]{background:var(--accent);border-color:var(--accent)}.sw[aria-checked=true] i{left:19px;background:var(--accent-fg)}
.xc.off .xi,.xc.off .xb{opacity:.7}
@media(max-width:760px){.workspace-grid{grid-template-columns:1fr}.hero h1{letter-spacing:-1px}.go{padding:12px 15px}.search-box input{padding:12px;font-size:13px}.search-hint{line-height:1.9}}
)CSS";
}

inline const char* beta_home_css_dock() {
    return R"CSS(
:root{--r:10px;--f:var(--font);--fm:'DejaVu Sans Mono',monospace}
.shell{display:grid;grid-template-columns:230px minmax(0,1fr) 310px;min-height:100vh;max-width:1640px;margin:auto}
.rail{padding:30px 20px;border-right:1px solid var(--border);display:flex;flex-direction:column;gap:30px;background:var(--bar)}
nav a{font-size:14px;padding:11px 12px}nav a .ic{display:none}nav a[aria-current]{background:var(--panel);color:var(--accent);border-color:var(--border)}nav a:hover{background:var(--panel)}
.rail-note{margin-top:auto;padding-top:16px;border-top:1px solid var(--border)}
main{min-width:0;padding:28px clamp(22px,4vw,60px)}.topline{padding-bottom:16px;border-bottom:1px solid var(--border)}
.hero{padding:56px 0 26px;max-width:760px}.hero h1{font-size:clamp(36px,4.6vw,60px);letter-spacing:-2px}
.search-panel{max-width:720px}.search-box{gap:0}.search-box input{border-radius:999px 0 0 999px;border-right:0;padding:16px 22px;font-size:16px;border-color:var(--strong)}.go{border-radius:0 999px 999px 0;padding:16px 30px}.engines .pill{border-radius:999px;border-color:transparent}.engines .pill.active{border-color:var(--accent)}
.dock{padding:30px 22px;border-left:1px solid var(--border);background:var(--bar)}
.xc{box-shadow:none}
@media(max-width:1100px){.shell{grid-template-columns:210px minmax(0,1fr)}.dock{grid-column:1/-1;border-left:0;border-top:1px solid var(--border)}.dock-list{grid-template-columns:repeat(auto-fill,minmax(260px,1fr))}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{padding:16px 20px;border-right:0;border-bottom:1px solid var(--border);gap:14px}.rail nav{display:flex;flex-wrap:wrap;gap:4px}.rail nav a{padding:6px 8px;font-size:12px}.rail nav .n,.rail-note{display:none}main{padding:20px}.hero{padding:30px 0 20px}.dock{padding:20px}}
)CSS";
}

inline const char* beta_home_css_centered() {
    return R"CSS(
:root{--r:6px;--f:var(--font);--fm:'DejaVu Sans Mono',monospace}
.shell{display:grid;grid-template-columns:86px minmax(0,1fr) 280px;min-height:100vh;max-width:1640px;margin:auto}
.rail{padding:18px 8px;border-right:1px solid var(--border);display:flex;flex-direction:column;align-items:center;gap:22px;background:var(--bar)}
.rail .brand .bt,.rail .rail-note{display:none}.rail nav{width:100%}
nav a{flex-direction:column;gap:3px;padding:9px 2px;font-size:12px;text-align:center;border-radius:var(--r)}nav a .n{display:none}nav a .t{display:block;line-height:1.2}nav a[aria-current]{background:var(--panel);color:var(--accent)}nav a:hover{background:var(--panel);border-color:transparent}
main{min-width:0;padding:22px clamp(20px,4vw,56px);display:flex;flex-direction:column}.topline{padding-bottom:14px}
.hero{text-align:center;padding:64px 0 20px;max-width:760px;margin:0 auto}.hero h1{font-size:clamp(34px,4.4vw,54px);letter-spacing:-1.5px}.hero p{margin:0 auto}
.search,.main-col{width:100%;max-width:700px;margin:0 auto}.search-panel{padding:0}.search-box input{padding:16px 18px}.engines{justify-content:center}.search-hint{text-align:center}
.workspace-grid,.library,.section-head,.shortcuts{width:100%;max-width:900px;margin-left:auto;margin-right:auto}.workspace-card{background:transparent}.library-tools{background:transparent}
footer{margin-top:auto;width:100%;max-width:900px;margin-left:auto;margin-right:auto}
.dock{padding:22px 18px;border-left:1px solid var(--border);background:var(--bar)}
.xc{grid-template-columns:auto minmax(0,1fr) auto;padding:10px 12px;background:transparent;gap:4px 10px}.xi{width:32px;height:32px;border:0}.xi svg{width:22px;height:22px}.xb h3{font-size:13px}.xb p{font-size:12px}.ac{padding:3px 9px;font-size:12px}
.dock-list{gap:8px}
@media(max-width:1100px){.shell{grid-template-columns:86px minmax(0,1fr)}.dock{grid-column:1/-1;border-left:0;border-top:1px solid var(--border)}.dock-list{grid-template-columns:repeat(auto-fill,minmax(250px,1fr))}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{flex-direction:row;flex-wrap:wrap;justify-content:center;padding:10px;border-right:0;border-bottom:1px solid var(--border)}.rail nav{display:flex;flex-wrap:wrap;justify-content:center}.rail nav a{flex-direction:row;padding:6px 8px;font-size:12px}.rail nav a .ic{display:none}main{padding:16px}.hero{padding:34px 0 16px}}
)CSS";
}

inline const char* beta_home_css_cards() {
    return R"CSS(
:root{--r:18px;--f:var(--font);--fm:'DejaVu Sans Mono',monospace}
.bar{display:flex;align-items:center;gap:26px;padding:14px clamp(18px,4vw,48px);border-bottom:2px solid var(--strong);background:var(--bar);flex-wrap:wrap}
.bar nav{display:flex;flex-wrap:wrap;gap:2px;flex:1}.bar nav a{padding:8px 13px;border-radius:999px;font-size:13px}.bar nav a .n,.bar nav a .ic{display:none}.bar nav a[aria-current]{background:var(--accent);color:var(--accent-fg)}.bar nav a:hover{border-color:var(--strong)}
.page{display:grid;grid-template-columns:minmax(0,1fr) 400px;gap:28px;max-width:1500px;margin:auto;padding:30px clamp(18px,4vw,48px) 12px}
.main-col{min-width:0}.topline{margin-bottom:18px}
.hero-panel{background:var(--panel);border:1px solid var(--strong);border-radius:var(--r);padding:34px clamp(20px,3vw,40px) 26px;box-shadow:0 5px 0 var(--border)}
.hero{padding:0 0 20px}.hero h1{font-size:clamp(30px,3.8vw,48px);letter-spacing:-1.2px}.hero-panel .search-hint{margin:12px 0 0}
.search-box{background:var(--bg);border:1px solid var(--strong);border-radius:999px;padding:6px 6px 6px 18px}.search-box input{border:0;background:transparent;padding:10px 6px}.search-box input:focus-visible{outline:0}.search-box:focus-within{outline:2px solid var(--accent);outline-offset:2px}.s-ic{display:grid;place-items:center;color:var(--muted)}.go{border-radius:999px;padding:11px 26px}
.engines .pill{border-radius:999px}
.workspace-card{border-radius:var(--r);border-color:var(--strong);padding:24px}.library{border-color:var(--strong)}.library-tools{background:var(--panel)}
.dock-col{min-width:0}.dock-head h2{color:var(--fg)}
.dock-list{gap:16px}.xc{grid-template-columns:minmax(0,1fr) auto;grid-template-areas:"b i" "s i" "a a" "m m";padding:20px;border:1px solid var(--strong);border-radius:var(--r);box-shadow:0 4px 0 var(--border);gap:8px 14px}
.xc .xi{width:72px;height:72px;border:0;color:var(--accent)}.xc .xi svg{width:64px;height:64px;stroke-width:1.1}.xc .xl{font-size:44px;font-weight:300}.xb h3{font-size:16px;white-space:normal}.xb p{white-space:normal}
.xc .sw{justify-self:start}.xc.xc-empty{grid-template-areas:"b i"}.ac{border-radius:999px;border-color:var(--strong)}
.page-foot{max-width:1500px;margin:auto;padding:0 clamp(18px,4vw,48px) 26px}.page-foot .rail-note{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:4px 24px;align-items:center;border:1px solid var(--border);border-radius:var(--r);padding:16px 20px;margin-top:16px}.page-foot .creator-arch{margin:0;grid-row:1/3;grid-column:2}
@media(max-width:1000px){.page{grid-template-columns:1fr}.dock-list{grid-template-columns:repeat(auto-fill,minmax(280px,1fr))}}
@media(max-width:760px){.bar{gap:10px}.page{padding-top:16px}.hero-panel{padding:20px 16px}.page-foot .rail-note{grid-template-columns:1fr}.page-foot .creator-arch{grid-row:auto;grid-column:auto}}
)CSS";
}

inline const char* beta_home_css_hud() {
    return R"CSS(
:root{--r:4px;--f:'DejaVu Sans Mono','JetBrains Mono',monospace;--fm:'DejaVu Sans Mono','JetBrains Mono',monospace}
.shell{display:grid;grid-template-columns:200px minmax(0,1fr) 320px;gap:0;min-height:100vh;max-width:1700px;margin:auto}
.rail{padding:22px 0;border-right:1px solid var(--border);display:flex;flex-direction:column;gap:24px;background:var(--bg)}.rail .brand{padding:0 18px}
nav{gap:0}nav a{padding:10px 18px;font-size:12px;border:0;border-left:2px solid transparent;border-radius:0}nav a .ic{display:none}nav a[aria-current]{background:var(--bar);border-left-color:var(--accent);color:var(--accent)}nav a:hover{background:var(--bar)}
.rail-note{margin-top:auto;padding:16px 18px 0;border-top:1px solid var(--border);font-size:12px}.rail-note strong{font-size:12px}
.reg{position:relative}.reg::before{content:"";position:absolute;inset:8px;pointer-events:none;opacity:.35;
background:linear-gradient(var(--accent),var(--accent)) top left/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) top left/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) top right/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) top right/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) bottom left/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) bottom left/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) bottom right/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) bottom right/1px 10px no-repeat}
main{min-width:0;padding:26px clamp(22px,3.5vw,54px);background:var(--bg)}.topline{padding-bottom:14px;border-bottom:1px solid var(--border)}
.hero{padding:40px 0 22px;max-width:760px}.hero h1{font-size:clamp(24px,3vw,38px);font-weight:500;letter-spacing:-.5px}.hero p{font-size:13px}
.search-box input{padding:14px;font-size:14px;background:var(--bar)}.go{padding:14px 24px;font-size:12px}.pill{padding:6px 10px;font-size:12px}
.workspace-card,.library,.theme-link,.xc,.pill,.ac,kbd{border-radius:var(--r)}.workspace-card{background:var(--bar)}.workspace-card h3{font-size:16px}
.dock{padding:26px 22px;border-left:1px solid var(--border);background:var(--bg)}.dock-head{padding-bottom:10px;border-bottom:1px solid var(--border)}
.xc{background:var(--bar);padding:14px}.xi{border-radius:var(--r);width:36px;height:36px}.xb h3{font-size:13px}.xb p{font-size:12px}
.sw{border-radius:var(--r);width:40px;height:20px}.sw i{border-radius:2px;top:2px;left:2px;width:14px;height:14px}.sw[aria-checked=true] i{left:22px}
@media(max-width:1100px){.shell{grid-template-columns:180px minmax(0,1fr)}.dock{grid-column:1/-1;border-left:0;border-top:1px solid var(--border)}.dock-list{grid-template-columns:repeat(auto-fill,minmax(260px,1fr))}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{padding:14px 0;border-right:0;border-bottom:1px solid var(--border);gap:12px}.rail nav{display:flex;flex-wrap:wrap}.rail nav a{padding:6px 12px;border-left:0}.rail nav .n,.rail-note{display:none}main{padding:18px}.dock{padding:18px}}
)CSS";
}

inline const char* beta_home_css_panels() {
    return R"CSS(
:root{--r:4px;--f:var(--font);--fm:'DejaVu Sans Mono',monospace}
body{padding:12px}.shell{display:grid;grid-template-columns:250px minmax(0,1fr) 320px;gap:12px;min-height:calc(100vh - 24px);max-width:1700px;margin:auto}
.panel{background:var(--bar);border:1px solid var(--border);border-radius:var(--r);min-width:0;display:flex;flex-direction:column}
.p-nav{padding:22px 14px;gap:22px}.p-nav .brand{justify-content:center;flex-direction:column;text-align:center;gap:8px}.p-nav .brand svg{width:64px;height:64px}
nav a{padding:10px 12px;border-radius:0;border-left:3px solid transparent;font-size:14px}nav a .n{font-size:12px;min-width:18px}nav a .ic{color:var(--accent)}nav a[aria-current]{background:var(--panel);border-left-color:var(--accent);color:var(--fg)}nav a:hover{background:var(--panel)}
.p-nav .rail-note{margin-top:auto;padding-top:14px;border-top:1px solid var(--border)}
.p-centre{padding:24px clamp(18px,3vw,40px);background:var(--panel)}.topline{padding-bottom:14px;border-bottom:1px solid var(--border)}
.hero{text-align:center;padding:48px 0 18px;max-width:700px;margin:0 auto}.hero h1{font-size:clamp(30px,3.6vw,46px);letter-spacing:-1px}.hero p{margin:0 auto}
.search{max-width:680px;margin:0 auto;width:100%}.search-panel{border:1px solid var(--strong);padding:8px;border-radius:var(--r);background:var(--bar)}.search-box input{border-radius:2px;padding:14px}.go{border-radius:2px}.engines{justify-content:center}.search-hint{text-align:center}
.workspace-card{background:var(--bar)}.library-tools{background:var(--bar)}
.p-ext{padding:20px 16px}.dock-head h2{color:var(--fg)}
.xc{background:var(--panel);position:relative;padding:14px 14px 14px 18px;border-radius:var(--r)}.xc.on::before{content:"";position:absolute;left:0;top:-1px;bottom:-1px;width:3px;background:var(--accent);border-radius:var(--r) 0 0 var(--r)}.xc.off::before{content:"";position:absolute;left:0;top:-1px;bottom:-1px;width:3px;background:var(--border);border-radius:var(--r) 0 0 var(--r)}
.xi{border-radius:var(--r)}.sw{border-radius:4px}.sw i{border-radius:2px}
@media(max-width:1150px){.shell{grid-template-columns:230px minmax(0,1fr)}.p-ext{grid-column:1/-1}.dock-list{grid-template-columns:repeat(auto-fill,minmax(270px,1fr))}}
@media(max-width:760px){body{padding:8px}.shell{grid-template-columns:1fr}.p-nav{padding:14px}.p-nav .brand{flex-direction:row}.p-nav .brand svg{width:40px;height:40px}.p-nav nav{display:flex;flex-wrap:wrap;gap:4px}.p-nav nav a{padding:6px 8px;font-size:12px;border-left:0}.p-nav nav .n,.p-nav nav .ic,.p-nav .rail-note{display:none}.p-centre{padding:16px}.hero{padding:28px 0 14px}}
)CSS";
}

// Home progress card (streak ring, week ring, badge ring, badge chips). Local stats only.
inline const char* home_progress_css() {
    return R"CSS(
.prog{margin:var(--s5) 0 0;padding:var(--s4) var(--s5);background:var(--panel);border:1px solid var(--border);border-radius:var(--r,var(--r-lg));box-shadow:var(--e1);font-family:var(--f,var(--font))}
.prog-head{display:flex;align-items:center;justify-content:space-between;gap:var(--s3);margin:0 0 var(--s3)}
.prog-head h2{margin:0;font-size:var(--t-lead);line-height:1.25;font-weight:600;color:var(--fg)}
.prog-head a{display:inline-flex;align-items:center;min-height:44px;padding:0 var(--s3);font-size:var(--t-cap);color:var(--muted);border-radius:var(--r-sm);text-decoration:none}
.prog-head a:hover{color:var(--accent)}
.rings{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:var(--s4)}
.ring-item{display:flex;align-items:center;gap:var(--s3);min-width:0}
.ring{--p:0;flex:none;position:relative;display:grid;place-items:center;width:64px;height:64px;border-radius:50%;background:conic-gradient(var(--accent) calc(var(--p) * 1%),var(--border) 0)}
.ring.full{background:var(--ok)}
.ring::before{content:"";position:absolute;inset:6px;border-radius:50%;background:var(--panel)}
.ring b{position:relative;font-size:var(--t-h3);line-height:1;font-weight:600;color:var(--fg)}
.ring-text{min-width:0}
.ring-text strong{display:block;font-size:var(--t-body);line-height:1.3;font-weight:600;color:var(--fg)}
.ring-text span{display:block;font-size:var(--t-cap);line-height:1.4;color:var(--muted)}
.badges{list-style:none;display:flex;flex-wrap:wrap;gap:var(--s2);margin:var(--s4) 0 0;padding:var(--s4) 0 0;border-top:1px solid var(--border)}
.bdg{display:inline-flex;align-items:center;gap:var(--s2);min-height:44px;padding:0 var(--s3) 0 var(--s2);border:1px solid var(--border);border-radius:var(--r-pill);font-size:var(--t-cap);font-weight:500;color:var(--muted)}
.bdg i{display:grid;place-items:center;width:28px;height:28px;border-radius:50%;font-style:normal;font-size:var(--t-body);background:var(--bar);color:var(--muted)}
.bdg.got{border-color:var(--accent);color:var(--fg)}
.bdg.got i{background:var(--accent);color:var(--accent-fg)}
.bdg.locked{border-style:dashed}
.bdg .new{padding:0 var(--s2);border:1px solid var(--ok);border-radius:var(--r-pill);background:transparent;color:var(--fg);font-size:var(--t-cap);font-weight:600}
.prog-note{margin:var(--s3) 0 0;font-size:var(--t-cap);color:var(--muted)}
@media(max-width:760px){.rings{grid-template-columns:1fr}.prog{padding:var(--s4)}}
@media(prefers-reduced-motion:no-preference){.ring{animation:hy-pop var(--m-slow) var(--ease-out) both}.ring-item:nth-child(2) .ring{animation-delay:60ms}.ring-item:nth-child(3) .ring{animation-delay:120ms}.bdg.got{transition:transform var(--m-fast) var(--ease-out),box-shadow var(--m-fast) var(--ease-out)}.bdg.got:hover{transform:translateY(-2px);box-shadow:0 0 0 4px var(--glow)}.bdg.is-new i{animation:hy-pop var(--m-slow) var(--ease-out) 200ms both}}
)CSS";
}

inline std::string home_progress_html(const EngagementStats& s, int today, size_t bookmarks, size_t exts_on, bool custom_colours) {
    // Ring 1: streak. The streak only counts while the last used day is today or yesterday.
    const int cur = (s.last_day != 0 && engagement_days_between(s.last_day, today) <= 1) ? s.current_streak : 0;
    const int next = engagement_next_milestone(cur);
    const int p1 = std::min(100, cur * 100 / next);
    std::string title1;
    if (cur > 1) title1 = std::to_string(cur) + "-day streak";
    else if (s.best_streak > 1) title1 = "Day 1 &middot; welcome back";
    else if (cur == 1) title1 = "Day 1 &middot; nice start";
    else title1 = "Start today";
    const std::string sub1 = "Best " + std::to_string(s.best_streak) + " days &middot; next badge at " + std::to_string(next);
    const std::string label1 = std::to_string(cur) + " day streak, best " + std::to_string(s.best_streak) + " days";

    // Ring 2: days used in the last 7.
    const int w = engagement_week_count(s, today);
    const int p2 = w * 100 / 7;
    const std::string title2 = std::to_string(w) + " of 7 days";
    const std::string sub2 = "Days you used Prowseir in the last 7";
    const std::string label2 = std::to_string(w) + " of 7 days used this week";

    // Ring 3: badges earned.
    const auto& badges = engagement_badges();
    const int total = static_cast<int>(badges.size());
    int earned = 0;
    std::vector<bool> got(badges.size());
    const EngagementBadge* next_locked = nullptr;
    for (size_t i = 0; i < badges.size(); ++i) {
        got[i] = engagement_badge_earned(badges[i].id, s, bookmarks, exts_on, custom_colours);
        if (got[i]) ++earned;
        else if (!next_locked) next_locked = &badges[i];
    }
    const int p3 = earned * 100 / total;
    const std::string title3 = std::to_string(earned) + " of " + std::to_string(total) + " badges";
    const std::string sub3 = next_locked ? "Next: " + html_escape(next_locked->rule) : std::string("All badges earned");
    const std::string label3 = std::to_string(earned) + " of " + std::to_string(total) + " badges earned";

    auto ring = [](int p, const std::string& big, const std::string& title, const std::string& subtitle,
                   const std::string& label) {
        std::ostringstream r;
        r << "<div class=\"ring-item\"><div class=\"" << (p == 100 ? "ring full" : "ring") << "\" style=\"--p:" << p
          << "\" role=\"img\" aria-label=\"" << html_escape(label) << "\"><b>" << big << "</b></div>"
          << "<div class=\"ring-text\"><strong>" << title << "</strong><span>" << subtitle << "</span></div></div>";
        return r.str();
    };

    std::ostringstream out;
    out << "<section class=\"prog\" aria-labelledby=\"prog-h\"><div class=\"prog-head\"><h2 id=\"prog-h\">Your progress</h2>"
        << "<a href=\"horeyeus://settings/?tab=privacy\">Progress settings</a></div><div class=\"rings\">"
        << ring(p1, std::to_string(cur), title1, sub1, label1)
        << ring(p2, std::to_string(w), title2, sub2, label2)
        << ring(p3, std::to_string(earned), title3, sub3, label3)
        << "</div><ul class=\"badges\" aria-label=\"Badges\">";
    for (size_t i = 0; i < badges.size(); ++i) {
        const EngagementBadge& b = badges[i];
        const bool is_new = engagement_badge_new(b.id, s, today);
        const std::string rule = html_escape(b.rule);
        out << "<li class=\"" << (got[i] ? "bdg got" : "bdg locked") << (is_new ? " is-new" : "") << "\" title=\"" << rule << "\">"
            << "<i aria-hidden=\"true\">" << (got[i] ? "&#9733;" : "&#9734;") << "</i>"
            << "<span>" << html_escape(b.title) << "</span>"
            << (got[i] ? std::string("<span class=\"sr-only\">, earned</span>")
                       : ("<span class=\"sr-only\">, locked: " + rule + "</span>"))
            << (is_new ? std::string("<span class=\"new\">New</span>") : std::string())
            << "</li>";
    }
    out << "</ul><p class=\"prog-note\">Stored only on this computer. A missed day just starts a new streak.</p></section>";
    return out.str();
}

inline size_t home_enabled_ext_count(const std::vector<HoreyeusExtension>* exts) {
    if (!exts) return 0;
    size_t n = 0;
    for (const auto& e : *exts) {
        if (e.enabled) ++n;
    }
    return n;
}

inline std::string build_beta_home_html(const std::string& layout,
                                        const BookmarkManager& bm,
                                        const UserConfig& cfg,
                                        const PrivacyManager* pm,
                                        const AccountSession& acc,
                                        const std::vector<HoreyeusExtension>* exts,
                                        const EngagementStats* eng = nullptr) {
    const auto pal = cfg.palette();
    const size_t saved_sites_cnt = pm ? pm->saved_sites().size() : 0;
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Workspace</title><style>"
        << page_vars_css(pal)
        << beta_home_css_base() << page_motion_css();
    if (layout == "dock") out << beta_home_css_dock();
    else if (layout == "centered") out << beta_home_css_centered();
    else if (layout == "cards") out << beta_home_css_cards();
    else if (layout == "hud") out << beta_home_css_hud();
    else out << beta_home_css_panels();
    out << R"CSS(
body{background-image:radial-gradient(880px 420px at 78% 12%,color-mix(in srgb,var(--info) 20%,transparent),transparent 65%),radial-gradient(640px 320px at 14% 0%,color-mix(in srgb,var(--accent) 11%,transparent),transparent 60%)}
.hero h1{font-weight:700;letter-spacing:-.05em}.hero .eyebrow{color:var(--accent)}
.workspace-card{border-radius:16px;transition:border-color .2s ease,transform .2s ease}
.workspace-card:hover{transform:translateY(-3px)}.library{border-radius:16px;overflow:hidden}
.creator-arch{width:112px;opacity:.75}
.dlp-card{border-radius:20px}.dlp-card input,.dlp-row button{border-radius:10px}
@media(prefers-reduced-motion:reduce){.workspace-card{transition:none}.workspace-card:hover{transform:none}}
)CSS";
    out << home_suggest_css();
    out << home_progress_css();
    out << "</style><script>"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "const SUGGEST_DATA=" << home_suggest_data_json(bm, pm) << ";"
        << "const WEB_SUG=" << ((cfg.web_suggestions_enabled && !cfg.tor_whole_browser) ? "true" : "false") << ";"
        << home_page_script_body() << beta_home_dock_script() << home_suggest_script()
        << "</script></head><body class=\"layout-" << layout << "\">";

    const std::string brand = beta_home_brand_html();
    const std::string nav = beta_home_nav_html(acc, hist_cnt);
    const std::string note = beta_home_rail_note_html(acc, saved_sites_cnt, pal.fg);
    const std::string hero = beta_home_hero_html(layout);
    const std::string search = beta_home_search_html(cfg);
    const std::string prog = (eng && cfg.engagement_badges_enabled) ? home_progress_html(*eng, engagement_day_key(std::time(nullptr)), bm.page_bookmarks().size(), home_enabled_ext_count(exts), !cfg.theme_follows_reskin) : std::string();
    const std::string body_tail = prog + beta_home_workspace_html() + beta_home_library_html(bm, cfg) + beta_home_shortcuts_html();

    if (layout == "dock") {
        out << "<div class=\"shell\"><aside class=\"rail\">" << brand << nav << note << "</aside><main>"
            << beta_home_topline_html(cfg, acc, "Prowseir // Workspace") << hero << search << body_tail << beta_home_footer_html()
            << "</main><aside class=\"dock\" aria-label=\"Extensions\">" << beta_home_dock_html(exts, "Extensions") << "</aside></div>";
    } else if (layout == "centered") {
        out << "<div class=\"shell\"><aside class=\"rail\">" << brand << nav << "</aside><main>"
            << beta_home_topline_html(cfg, acc, "Prowseir // Workspace") << hero << search << body_tail << beta_home_footer_html()
            << "</main><aside class=\"dock\" aria-label=\"Extensions\">" << beta_home_dock_html(exts, "Extensions") << "</aside></div>";
    } else if (layout == "cards") {
        out << "<header class=\"bar\">" << brand << nav << "</header><div class=\"page\"><div class=\"main-col\">"
            << beta_home_topline_html(cfg, acc, "Prowseir // Workspace") << "<div class=\"hero-panel\">" << hero << search << "</div>" << body_tail
            << "</div><aside class=\"dock-col\" aria-label=\"Extensions\">" << beta_home_dock_html(exts, "Your extensions") << "</aside></div>"
            << "<div class=\"page-foot\">" << note << beta_home_footer_html() << "</div>";
    } else if (layout == "hud") {
        out << "<div class=\"shell\"><aside class=\"rail\">" << brand << nav << note << "</aside><main class=\"reg\">"
            << beta_home_topline_html(cfg, acc, "Sys // Prowseir // Workspace") << hero << search << body_tail << beta_home_footer_html()
            << "</main><aside class=\"dock reg\" aria-label=\"Extensions\">" << beta_home_dock_html(exts, "Instruments") << "</aside></div>";
    } else {
        out << "<div class=\"shell\"><aside class=\"panel p-nav\">" << brand << nav << note << "</aside><main class=\"panel p-centre\">"
            << beta_home_topline_html(cfg, acc, "Prowseir // Workspace") << hero << search << body_tail << beta_home_footer_html()
            << "</main><aside class=\"panel p-ext\" aria-label=\"Extensions\">" << beta_home_dock_html(exts, "Extensions") << "</aside></div>";
    }
    out << driftline_panel_html() << "</body></html>";
    return out.str();
}

inline std::string build_home_page_html(const BookmarkManager& bm,
                                        const UserConfig& cfg,
                                        const PrivacyManager* pm = nullptr,
                                        const AccountSession& acc = AccountSession(),
                                        const std::vector<HoreyeusExtension>* exts = nullptr,
                                        const EngagementStats* eng = nullptr) {
    {
        const std::string beta_home = cfg.beta.get(beta::kHome);
        if (beta_home != "classic") return build_beta_home_html(beta_home, bm, cfg, pm, acc, exts, eng);
    }
    const auto pal = cfg.palette();
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Workspace</title><style>" << page_base_css(pal)
        << R"HOME(
.home{min-height:100vh;display:flex;flex-direction:column}
.home-top{display:flex;align-items:center;justify-content:space-between;gap:16px;flex-wrap:wrap;padding:16px 32px}
.home-brand{display:flex;align-items:center;gap:8px;font-size:15px;font-weight:600;color:var(--fg);text-decoration:none}
.home-nav{display:flex;gap:4px;flex-wrap:wrap;align-items:center}
.home-main{flex:1;width:100%;max-width:960px;margin:0 auto;padding:0 32px 32px}
.hero{padding-top:max(32px,calc(30vh - 80px));text-align:center}
.hero h1{font-size:40px;line-height:1.15;font-weight:600;letter-spacing:-.02em}
.searchpill{position:relative;display:flex;align-items:center;gap:8px;height:56px;max-width:640px;margin:24px auto 0;padding:0 8px;border:1px solid var(--border);border-radius:999px;background:var(--panel)}
.searchpill:focus-within{border-color:var(--accent);box-shadow:0 0 0 3px color-mix(in srgb,var(--accent) 30%,transparent)}
.searchpill input{flex:1;min-width:0;height:40px;min-height:0;padding:0 8px;border:0;border-radius:0;background:transparent;box-shadow:none;font-size:15px;color:var(--fg)}
.searchpill input:focus{border:0;box-shadow:none;outline:0}
.eng{position:static}
.eng-badge{list-style:none;display:inline-flex;align-items:center;height:40px;padding:0 16px;border-radius:999px;background:var(--bar);color:var(--muted);font-size:12px;font-weight:500;cursor:pointer;white-space:nowrap}
.eng-badge::-webkit-details-marker{display:none}
.eng[open] .eng-badge{color:var(--fg)}
.eng-menu{position:absolute;left:8px;top:calc(100% + 8px);z-index:10;min-width:200px;padding:8px;display:grid;gap:2px;background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card);box-shadow:0 8px 24px rgba(0,0,0,.28);text-align:left}
.eng-opt{display:flex;justify-content:space-between;align-items:center;min-height:36px;padding:0 12px;border:0;border-radius:var(--r-ctl);background:transparent;color:var(--fg);font:500 13px var(--font);cursor:pointer}
.eng-opt:hover{background:var(--bar)}.eng-opt.active{color:var(--accent)}.eng-opt.active::after{content:"\2713"}
.go{flex:none;display:grid;place-items:center;width:40px;height:40px;padding:0;border:0;border-radius:999px;background:var(--accent);color:var(--accent-fg);font-size:18px;cursor:pointer}
.go:hover{filter:brightness(1.08)}
.hint{margin:12px 0 0;font-size:12px;color:var(--muted)}
.tiles{display:flex;flex-wrap:wrap;justify-content:center;gap:16px;max-width:720px;margin:32px auto 0}
.home-cards{display:grid;grid-template-columns:1fr;gap:16px;margin-top:40px;align-items:start}
@media(min-width:960px){.home-cards{grid-template-columns:1fr 1fr}}
.home-cards .card{margin:0}
.home-link{color:var(--fg);text-decoration:none;cursor:pointer}
.home-link:hover .row-title{color:var(--accent)}
.home-link .go-arrow{color:var(--muted);font-size:15px}
.home-foot{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:16px;max-width:960px;width:100%;margin:0 auto;padding:16px 32px 32px;border-top:1px solid var(--border);font-size:12px;color:var(--muted)}
.home-foot .creator-arch{width:112px}
@media(max-width:640px){.home-top,.home-main,.home-foot{padding-left:16px;padding-right:16px}.hero h1{font-size:28px}}
@media (prefers-reduced-motion:no-preference){.eng-menu{animation:eng-in var(--ease-pop) ease-out}@keyframes eng-in{from{opacity:0;transform:translateY(-4px)}to{opacity:1;transform:none}}.eng-opt,.go,.eng-badge{transition:background-color var(--ease-hover) ease-out,color var(--ease-hover) ease-out,filter var(--ease-hover) ease-out}}
)HOME"
        << home_suggest_css() << home_progress_css() << "</style><script>"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "const SUGGEST_DATA=" << home_suggest_data_json(bm, pm) << ";"
        << "const WEB_SUG=" << ((cfg.web_suggestions_enabled && !cfg.tor_whole_browser) ? "true" : "false") << ";"
        << home_page_script_body() << home_suggest_script()
        << R"HOME(
function pickEngine(e,label){setEngine(e);const b=document.getElementById('eng-badge');if(b)b.textContent=label;const d=document.getElementById('eng');if(d)d.open=false;document.getElementById('q').focus();}
document.addEventListener('click',e=>{const d=document.getElementById('eng');if(d&&d.open&&!d.contains(e.target))d.open=false;});
document.addEventListener('keydown',e=>{if(e.key==='Escape'){const d=document.getElementById('eng');if(d&&d.open){d.open=false;document.getElementById('q').focus();}}});
</script></head><body><div class="home"><header class="home-top"><a class="home-brand" href="horeyeus://home/" aria-label="Prowseir home">)HOME"
        << build_horeyeus_mark_svg(32)
        << R"HOME(<span>Prowseir</span></a><nav class="home-nav" aria-label="Workspace"><a class="btn btn-ghost btn-sm" href="horeyeus://bookmarks/">Bookmarks</a><a class="btn btn-ghost btn-sm" href="horeyeus://history/">History</a><a class="btn btn-ghost btn-sm" href="horeyeus://downloads/">Downloads</a><a class="btn btn-ghost btn-sm" href="horeyeus://account/">)HOME"
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Sign in"))
        << R"HOME(</a><a class="btn btn-ghost btn-sm" href="horeyeus://settings/">Settings</a></nav></header>
<main class="home-main"><section class="hero" aria-labelledby="greet">)HOME";
    {
        std::time_t now = std::time(nullptr);
        std::tm lt{};
#if defined(_WIN32)
        localtime_s(&lt, &now);
#else
        localtime_r(&now, &lt);
#endif
        const char* greeting = lt.tm_hour < 5 ? "Good evening" : lt.tm_hour < 12 ? "Good morning" : lt.tm_hour < 18 ? "Good afternoon" : "Good evening";
        out << "<h1 id=\"greet\">" << greeting << "</h1>";
    }
    std::string engine_label = "DuckDuckGo";
    const std::string cur_engine = cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine;
    const std::vector<std::pair<std::string, std::string>> engines = {
        {"ddg", "DuckDuckGo"}, {"brave", "Brave"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"}};
    for (const auto& [k, l] : engines) if (k == cur_engine) engine_label = l;
    out << "<form class=\"searchpill\" role=\"search\" onsubmit=\"return goSearch();\">"
        << "<details class=\"eng\" id=\"eng\"><summary class=\"eng-badge\" id=\"eng-badge\" aria-label=\"Search engine\">" << engine_label << "</summary><div class=\"eng-menu\" role=\"group\" aria-label=\"Search with\">";
    for (const auto& [key, label] : engines) {
        const bool active = cur_engine == key;
        out << "<button type=\"button\" class=\"eng-opt" << (active ? " active" : "") << "\" data-eng=\"" << key
            << "\" aria-pressed=\"" << (active ? "true" : "false") << "\" onclick=\"pickEngine('" << key << "','" << label << "')\">" << label << "</button>";
    }
    out << "</div></details>"
        << "<label class=\"sr-only\" for=\"q\">Search the web or enter a web address</label>"
        << "<input id=\"q\" type=\"text\" autocomplete=\"off\" spellcheck=\"false\" placeholder=\"Search or enter a web address\">"
        << "<button class=\"go\" type=\"submit\" aria-label=\"Search\">&rarr;</button>" << home_suggest_markup(cfg.suggestion_animation_enabled) << "</form>"
        << "<p class=\"hint\"><kbd>/</kbd> Focus search &nbsp;&middot;&nbsp; <kbd>?w</kbd> Wikipedia &nbsp; <kbd>?s</kbd> Scholar &nbsp; <kbd>?b</kbd> Brave &nbsp; <kbd>?sp</kbd> Startpage</p></section>";

    // Top sites: saved bookmarks first, then the most recent distinct history sites (up to 8 tiles).
    {
        std::ostringstream tiles;
        size_t n = 0;
        std::vector<std::string> seen;
        auto add_tile = [&](const std::string& url, const std::string& label) {
            // Bookmarks and history are user data: never turn executable schemes into links.
            const std::string target = normalize_browser_input(url, cfg);
            tiles << "<a class=\"tile\" href=\"" << html_escape(target) << "\" title=\"" << html_escape(label) << "\"><span class=\"tile-icon\" aria-hidden=\"true\">"
                  << html_escape(favicon_letter(label)) << "</span><span class=\"tile-label\">" << html_escape(label) << "</span></a>";
            ++n;
        };
        for (const auto& page : bm.page_bookmarks()) {
            if (n >= 8) break;
            const std::string label = page.title.empty() ? page.url : page.title;
            seen.push_back(PrivacyManager::extract_site_host(page.url));
            add_tile(page.url, label);
        }
        if (pm) {
            const auto& hist = pm->history();
            for (auto it = hist.rbegin(); it != hist.rend() && n < 8; ++it) {
                const std::string host = PrivacyManager::extract_site_host(*it);
                if (host.empty() || std::find(seen.begin(), seen.end(), host) != seen.end()) continue;
                seen.push_back(host);
                add_tile(*it, host);
            }
        }
        if (n > 0) out << "<nav class=\"tiles\" aria-label=\"Top sites\">" << tiles.str() << "</nav>";
    }

    out << ((eng && cfg.engagement_badges_enabled) ? home_progress_html(*eng, engagement_day_key(std::time(nullptr)), bm.page_bookmarks().size(), home_enabled_ext_count(exts), !cfg.theme_follows_reskin) : std::string()) << "<div class=\"home-cards\">"
        << "<details class=\"card\" open><summary>Workspace tools</summary>"
        << "<a class=\"row home-link\" href=\"horeyeus://notes/\"><div><span class=\"row-title\">Notes and mindmap</span><span class=\"row-desc\">Notes, images and red-string connections on an infinite canvas.</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"horeyeus://bookmarks/\"><div><span class=\"row-title\">Bookmarks</span><span class=\"row-desc\">" << bm.page_bookmarks().size() << " saved pages</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"horeyeus://history/\"><div><span class=\"row-title\">History</span><span class=\"row-desc\">" << hist_cnt << " pages this session</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"horeyeus://downloads/\"><div><span class=\"row-title\">Downloads</span><span class=\"row-desc\">Files saved from this session.</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "</details>"
        << "<details class=\"card\" open><summary>Driftline</summary>"
        << "<div class=\"row\"><div><span class=\"row-title\">Private chat</span><span class=\"row-desc\">End-to-end encrypted conversations over goudp://. Paste a chat address, find a friend or run your own server.</span></div>"
        << "<div class=\"row-ctl\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"showDriftline()\" aria-haspopup=\"dialog\">Driftline chat</button></div></div>"
        << "<div class=\"row\"><div><span class=\"row-title\">Learn more</span><span class=\"row-desc\">Hosted servers, the Android app and docs.</span></div>"
        << "<div class=\"row-ctl\"><a class=\"btn\" href=\"https://horeyeus.com/#dl-hub\">horeyeus.com</a></div></div>"
        << "</details></div></main>"
        << "<footer class=\"home-foot\"><span>Prowseir &middot; Free desktop browser &middot; no built-in AI</span>"
        << build_creator_arch_svg(pal.fg)
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All rights reserved</span></footer></div>"
        << driftline_panel_html() << "</body></html>";
    return out.str();
}

inline std::string build_bookmarks_page_html(const BookmarkManager& bm, const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Bookmarks</title><style>" << page_base_css(pal)
        << R"LIBRARY(
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin-bottom:16px}
.tools input[type=search]{flex:1;min-width:200px}.tools select{width:auto}
.item{display:flex;align-items:center;gap:16px;margin-bottom:8px;padding:12px 16px}.item[hidden]{display:none}
.item .tile-icon{width:40px;height:40px;font-size:15px;flex:none;border-radius:var(--r-ctl)}
.copy{min-width:0;flex:1}.link{display:block;font-weight:500;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:var(--fg);text-decoration:none}.link:hover{color:var(--accent)}
.url{display:block;font-size:12px;color:var(--muted);overflow:hidden;text-overflow:ellipsis;white-space:nowrap;margin:0}.meta{font-size:12px;color:var(--muted)}
.empty{padding:32px 16px;border:1px dashed var(--border);border-radius:var(--r-card);color:var(--muted);font-size:13px;text-align:center}
)LIBRARY"
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << R"LIBRARY(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function updateLibrary(){const q=document.getElementById('library-search').value.trim().toLocaleLowerCase();const mode=document.getElementById('library-sort').value;const rows=Array.from(document.querySelectorAll('[data-saved-page]'));rows.sort((a,b)=>mode==='title'?a.querySelector('.link').textContent.localeCompare(b.querySelector('.link').textContent):mode==='address'?a.querySelector('.url').textContent.localeCompare(b.querySelector('.url').textContent):Number(a.dataset.order)-Number(b.dataset.order));let shown=0;const list=document.getElementById('saved-pages');rows.forEach(row=>{list.appendChild(row);row.hidden=!row.querySelector('.copy').textContent.toLocaleLowerCase().includes(q);if(!row.hidden)shown++;});document.getElementById('library-status').textContent=shown+' of '+rows.length+' bookmarks';document.getElementById('library-empty').hidden=shown!==0;}
</script></head><body><main class="page"><header class="page-head"><div><h1>Saved bookmarks</h1><p>The pages you want to come back to. Search by title or web address.</p></div><div class="actions"><a class="btn" href="horeyeus://home/">&larr; Start page</a><button class="btn" onclick="post('bm_export')">Export .txt</button></div></header>
<section aria-label="Find and sort bookmarks"><div class="tools"><label class="sr-only" for="library-search">Search saved bookmarks</label><input id="library-search" class="input" type="search" autocomplete="off" placeholder="Search titles and addresses" oninput="updateLibrary()" onkeydown="if(event.key==='Escape'){this.value='';updateLibrary();}"><label class="muted" for="library-sort">Sort by</label><select id="library-sort" onchange="updateLibrary()"><option value="saved">Saved order</option><option value="title">Title A&ndash;Z</option><option value="address">Web address</option></select></div><p class="muted" id="library-status" role="status" aria-live="polite">)LIBRARY"
        << bm.page_bookmarks().size() << " bookmarks</p></section><section id=\"saved-pages\" aria-label=\"Saved pages\">";
    size_t order = 0;
    for (const auto& page : bm.page_bookmarks()) {
        const std::string shown = page.title.empty() ? page.url : page.title;
        out << "<article class=\"card item\" data-saved-page data-order=\"" << order++ << "\"><span class=\"tile-icon\" aria-hidden=\"true\">" << html_escape(favicon_letter(shown)) << "</span><div class=\"copy\">"
            << "<a class=\"link\" href=\"" << html_escape(normalize_browser_input(page.url, cfg)) << "\">"
            << html_escape(shown) << "</a><p class=\"url\">" << html_escape(page.url)
            << "</p><span class=\"meta\">Saved " << html_escape(page.added_at) << "</span></div>"
            << "<button class=\"btn btn-del btn-sm\" aria-label=\"Remove bookmark: " << html_escape(shown)
            << "\" onclick=\"post('bm_del_page:' + decodeURIComponent('" << html_escape(url_encode(page.url)) << "'))\">Remove</button></article>";
    }
    out << "</section><p class=\"empty\" id=\"library-empty\"" << (order ? " hidden" : "") << ">"
        << (order ? "No bookmarks match your search. Try a different title or address." : "No bookmarks yet. Press Ctrl+D or click the bookmark button while viewing a page to save it here.")
        << "</p><footer>" << build_creator_arch_svg(pal.fg)
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All rights reserved</span></footer></main></body></html>";
    return out.str();
}

inline const char* beta_settings_css() {
    return R"CSS(
.bt-intro{margin:0 0 12px}
.bt-presets{display:grid;grid-template-columns:repeat(auto-fill,minmax(250px,1fr));gap:12px}
.bt-card{border:1px solid var(--border);background:var(--bg);padding:12px;display:flex;flex-direction:column;gap:8px;border-radius:var(--r-card)}
.bt-card.active{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}
.bt-card h3{margin:0;font-size:15px}.bt-card p{margin:0;font-size:12px;flex:1}
.bt-sw{display:flex;height:16px;border:1px solid var(--border);border-radius:999px;overflow:hidden}.bt-sw i{flex:1}
.bt-badge{font-size:12px;font-weight:600;color:var(--accent)}
.bt-group{padding:12px 0;border-bottom:1px solid var(--border)}.bt-group:last-child{border-bottom:0}
.bt-group fieldset{border:0;margin:0;padding:0;min-width:0}.bt-group legend{padding:0;font-weight:500;margin-bottom:8px}
.bt-seg{display:flex;flex-wrap:wrap;gap:8px}
.bt-seg label{display:flex;flex-direction:column;gap:2px;border:1px solid var(--border);padding:8px 12px;cursor:pointer;min-width:120px;flex:1 1 150px;max-width:260px;position:relative;border-radius:var(--r-ctl)}
.bt-seg label:hover{border-color:var(--accent)}
.bt-seg input{position:absolute;opacity:0;pointer-events:none}
.bt-seg label:has(input:checked){border-color:var(--accent);background:var(--accent);color:var(--accent-fg)}
.bt-seg label:has(input:checked) .muted{color:inherit}
.bt-seg label:has(input:focus-visible){outline:2px solid var(--accent);outline-offset:2px}
.bt-seg b{font-size:12px;font-weight:600}
)CSS";
}

inline std::string beta_hex_field(const std::vector<std::string>& f, size_t i, const std::string& fallback) {
    if (i >= f.size() || f[i].size() != 6) return fallback;
    for (char c : f[i]) if (!std::isxdigit(static_cast<unsigned char>(c))) return fallback;
    return "#" + f[i];
}

// Six swatches (bg, card, fg, accent, ok, danger) from a PTHEME1 code; empty code = current palette.
inline std::vector<std::string> beta_theme_swatches(const std::string& code, const ThemePalette& cur) {
    std::vector<std::string> sw = {cur.bg, cur.card, cur.fg, cur.accent, cur.ok, cur.danger};
    if (code.rfind("PTHEME1:", 0) != 0) return sw;
    std::vector<std::string> f;
    std::string rest = code.substr(8), tok;
    std::istringstream is(rest);
    while (std::getline(is, tok, '|')) f.push_back(tok);
    // f[0] = name, then bg bar panel card fg muted border strong accent accent_fg ok info danger
    if (f.size() < 14) return sw;
    static const size_t idx[6] = {1, 4, 5, 9, 11, 13};
    for (size_t k = 0; k < 6; ++k) sw[k] = beta_hex_field(f, idx[k], sw[k]);
    return sw;
}

// Developer beta cards (HOREYEUS_DEV=1 only). Returned without a wrapper: the Advanced section hosts them.
inline std::string build_beta_settings_pane_html(const UserConfig& cfg) {
    const ThemePalette pal = cfg.palette();
    std::ostringstream o;
    o << "<style>" << beta_settings_css() << "</style>"
      << "<div class=\"card\" id=\"pane-beta\" data-keywords=\"developer beta layouts\"><h2>Developer beta</h2><p class=\"muted bt-intro\">A dev-only playground (HOREYEUS_DEV=1): try whole-browser layouts here before they are adopted into the default UI. "
      << "Pick a preset, or mix every option by hand. Classic restores today&rsquo;s layout.</p>"
      << "<div class=\"bt-presets\" role=\"group\" aria-label=\"Layout presets\">";
    for (const auto& p : beta::presets()) {
        const bool is_active = cfg.beta.preset == p.id;
        o << "<div class=\"bt-card" << (is_active ? " active" : "") << "\"><h3>" << html_escape(p.name) << "</h3><div class=\"bt-sw\" aria-hidden=\"true\">";
        for (const auto& c : beta_theme_swatches(p.theme_code, pal)) o << "<i style=\"background:" << c << "\"></i>";
        o << "</div><p class=\"muted\">" << html_escape(p.blurb) << "</p>";
        if (is_active) o << "<span class=\"bt-badge\">Active</span>";
        o << "<button type=\"button\" class=\"btn" << (is_active ? "" : " btn-primary") << "\" onclick=\"betaPreset('" << p.id << "')\""
          << (is_active ? " aria-pressed=\"true\"" : "") << ">" << (is_active ? "Applied" : "Apply") << "</button></div>";
    }
    o << "</div>";
    if (cfg.beta.preset == "custom") o << "<p class=\"bt-badge\">Current: Custom mix</p>";
    o << "</div><div class=\"card\"><h2>Mix options</h2>";
    for (const auto& opt : beta::options()) {
        const std::string cur = cfg.beta.stored(opt.key);
        o << "<div class=\"bt-group\"><fieldset><legend>" << html_escape(opt.label) << "</legend><div class=\"bt-seg\" role=\"radiogroup\">";
        for (const auto& ch : opt.choices) {
            o << "<label><input type=\"radio\" name=\"bt-" << opt.key << "\" value=\"" << ch.value << "\"" << (cur == ch.value ? " checked" : "")
              << " onchange=\"betaSet('" << opt.key << "','" << ch.value << "')\"><b>" << html_escape(ch.label) << "</b><span class=\"muted\">"
              << html_escape(ch.hint) << "</span></label>";
        }
        o << "</div></fieldset></div>";
    }
    o << "</div>";
    return o.str();
}

// Installed reskins: previews and "Use" buttons (cards only; the Appearance section hosts them).
inline std::string build_reskins_settings_pane_html(const UserConfig& cfg) {
    const std::string use = cfg.beta.active() ? cfg.beta.preset : std::string("classic");
    std::ostringstream o;
    o << "<div class=\"card\" id=\"reskins\" data-keywords=\"reskins skins layout tabs toolbar start page original\"><h2>Reskins</h2>"
      << "<p class=\"muted bt-intro\">Each reskin is a complete look: colours, tab style and placement, toolbar and start page.</p>"
#if defined(__APPLE__) || defined(_WIN32)
      << "<p class=\"muted bt-intro\">Tab and toolbar arrangements are Linux-only for now; colours, start page and extension looks apply everywhere.</p>"
#endif
      << "<div class=\"skin-grid\" role=\"group\" aria-label=\"Installed reskins\">";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        if (!cfg.beta.is_installed(id)) continue;
        const bool is_use = id == use;
        const std::string name = html_escape(reskin_display_name(id));
        o << "<div class=\"skin-card" << (is_use ? " on" : "") << "\"><h3>" << name << "</h3>" << reskin_preview_html(p) << reskin_strip_html(p)
          << "<p class=\"muted\">" << html_escape(reskin_display_blurb(p)) << "</p>"
          << "<button type=\"button\" class=\"btn" << (is_use ? "" : " btn-primary") << "\" data-reskin-use=\"" << id << "\"" << (is_use ? " disabled aria-pressed=\"true\"" : "")
          << ">" << (is_use ? "In use" : "Use") << "<span class=\"sr-only\"> " << name << "</span></button></div>";
    }
    o << "</div>"
      << "<div class=\"row\"><div><span class=\"row-title\">Installed reskins</span><span class=\"row-desc\">" << cfg.beta.installed.size() << " of " << beta::presets().size()
      << " installed. Original is always included.</span></div><a class=\"btn\" href=\"horeyeus://reskins/\">Choose installed reskins</a></div>"
      << "<div class=\"row\"><div><span class=\"row-title\">Anonymous vote</span><span class=\"row-desc\">";
    if (cfg.beta.voted.empty()) o << "You have not voted. Voting is optional and sends nothing unless you confirm it.";
    else o << "Your last vote: " << html_escape(reskin_display_name(reskin_last_favourite(cfg))) << ".";
    o << "</span></div><a class=\"btn\" href=\"horeyeus://reskins/#vote\">Vote</a></div></div>";
    return o.str();
}

// Old tab ids (and the new section ids) -> the section that shows them.
inline std::string settings_section_for_tab(const std::string& tab) {
    if (tab == "general" || tab == "appearance" || tab == "privacy" || tab == "browsing" || tab == "account" ||
        tab == "extensions" || tab == "shortcuts" || tab == "advanced")
        return tab;
    if (tab == "themes" || tab == "reskins" || tab == "corners") return "appearance";
    if (tab == "site-modes" || tab == "security") return "privacy";
    if (tab == "tabs") return "browsing";
    if (tab == "beta") return beta::dev_enabled() ? "advanced" : "general";
    return "general";
}

// ---- Settings page building blocks (all text is plain English; ui_i18n translates it at load) ----
inline std::string settings_row(const std::string& title, const std::string& desc, const std::string& keywords, const std::string& ctl) {
    return "<div class=\"row\" data-keywords=\"" + html_escape(keywords) + "\"><div><span class=\"row-title\">" + title + "</span>" +
           (desc.empty() ? std::string() : "<span class=\"row-desc\">" + desc + "</span>") + "</div><div class=\"row-ctl\">" + ctl + "</div></div>";
}

// Toggle posting "<key>:1|0" (cfg_* bridge messages).
inline std::string settings_switch(const std::string& key, bool on, const std::string& label) {
    return "<label class=\"switch\"><span class=\"sr-only\">" + label + "</span><input type=\"checkbox\" role=\"switch\" data-post=\"" + key + "\"" +
           (on ? " checked" : "") + " onchange=\"toggle(this)\"><span class=\"track\"></span></label>";
}

// Toggle posting a plain message ("priv_isolate_toggle"); reloads the page unless reload is false.
inline std::string settings_msg_switch(const std::string& msg, bool on, const std::string& label, bool reload = true) {
    return "<label class=\"switch\"><span class=\"sr-only\">" + label + "</span><input type=\"checkbox\" role=\"switch\" data-msg=\"" + msg + "\"" +
           (reload ? "" : " data-reload=\"0\"") + (on ? " checked" : "") + " onchange=\"toggle(this)\"><span class=\"track\"></span></label>";
}

inline const char* settings_page_css() {
    return R"CSS(
.settings{display:grid;grid-template-columns:220px minmax(0,1fr);gap:32px;max-width:1120px;margin:0 auto;padding:32px}
.side{position:sticky;top:16px;align-self:start;display:flex;flex-direction:column;gap:16px}
.side-head{display:flex;align-items:center;gap:8px;font-size:16px;font-weight:600}
.side nav{display:flex;flex-direction:column;gap:2px}
.navlink{display:flex;align-items:center;min-height:36px;padding:0 12px;border:0;border-radius:var(--r-ctl);background:transparent;color:var(--fg);font:500 14px var(--font);text-align:left;cursor:pointer}
.navlink:hover{background:var(--bar)}
.navlink[aria-current=page]{background:var(--accent);color:var(--accent-fg)}
.side-links{display:flex;flex-wrap:wrap;gap:4px}
.side .creator-arch{width:132px}
.main{min-width:0}
.sec{display:none}.sec.active{display:block}
.nores{padding:32px 16px;text-align:center;color:var(--muted)}
.ctl-wide{width:min(240px,100%)}.ctl-mid{width:180px}.ctl-short{width:120px}
.theme-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(176px,1fr));gap:12px;margin-bottom:16px}
.theme-tile{display:flex;flex-direction:column;gap:8px;padding:12px;border:1px solid var(--border);border-radius:var(--r-card);background:var(--bg);cursor:pointer}
.theme-tile:hover{border-color:var(--strong)}
.theme-tile.on{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}
.theme-tile-head{display:flex;justify-content:space-between;align-items:center;gap:8px}
.theme-tile-name{font-size:14px;font-weight:500}
.swatches{display:flex;height:14px;border-radius:999px;overflow:hidden;border:1px solid var(--border)}.swatches i{flex:1}
.theme-tile-foot{display:flex;justify-content:space-between;align-items:center;gap:8px}
.theme-preview{display:grid;grid-template-rows:auto auto 1fr;min-height:132px;max-width:420px;margin-bottom:16px;border:1px solid var(--pv-border);border-radius:var(--r-card);overflow:hidden;background:var(--pv-bg);color:var(--pv-fg)}
.pv-tabs{display:flex;gap:4px;padding:8px 8px 0;background:var(--pv-bar)}.pv-tabs i{display:block;width:64px;height:12px;border-radius:6px 6px 0 0;background:var(--pv-card)}.pv-tabs i.on{background:var(--pv-bg)}
.pv-bar{display:flex;align-items:center;gap:8px;padding:8px;background:var(--pv-bg);border-bottom:1px solid var(--pv-border)}.pv-bar span{flex:1;height:12px;border-radius:999px;background:var(--pv-card);border:1px solid var(--pv-border)}.pv-bar b{width:8px;height:8px;border-radius:50%;background:var(--pv-muted)}
.pv-page{display:flex;flex-direction:column;gap:6px;padding:12px}.pv-page strong{font-size:13px;font-weight:600}.pv-page em{display:block;width:70%;height:6px;border-radius:3px;background:var(--pv-muted);opacity:.5}.pv-page u{display:block;width:72px;height:20px;border-radius:8px;background:var(--pv-accent)}
.skin-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(250px,1fr));gap:16px;margin-bottom:12px}
.skin-card{display:flex;flex-direction:column;gap:8px;padding:12px;border:1px solid var(--border);border-radius:var(--r-card);background:var(--bg)}.skin-card.on{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}
.skin-card h3{margin:0;font-size:16px}.skin-card p{margin:0;flex:1}
.rk-sw{display:flex;height:14px;border:1px solid var(--border);border-radius:999px;overflow:hidden}.rk-sw i{flex:1}
.studio{display:flex;flex-wrap:wrap;gap:16px;align-items:flex-end;margin-bottom:12px}.studio label{display:flex;flex-direction:column;gap:4px;font-size:12px;color:var(--muted)}
.field{display:flex;flex-direction:column;gap:4px;margin-bottom:12px}.field>span{font-size:12px;color:var(--muted)}
.btn-row{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
.ext-item{border:1px solid var(--border);border-radius:var(--r-card);background:var(--bg);padding:12px;margin-bottom:12px}
.ext-head{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap}
.ext-edit{margin-top:12px;padding-top:12px;border-top:1px solid var(--border)}
.ext-edit .row-ctl{justify-content:flex-start;margin-bottom:8px}
.kb-list{display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:flex-end}
.kb-chip{display:inline-flex;gap:4px;align-items:center}.kb-chip .btn{min-height:24px;padding:0 8px;font-size:12px}
.file-btn input{display:none}
.config-note{align-self:center}
@media(max-width:900px){.settings{grid-template-columns:1fr;gap:16px;padding:16px}.side{position:static}.side nav{flex-direction:row;flex-wrap:wrap}}
)CSS";
}

inline std::string build_settings_page_html(const UserConfig& cfg,
                                            const ExtensionsManager& exts,
                                            const std::string& initial_tab = "general",
                                            const PrivacyManager* pm = nullptr,
                                            const AccountSession& acc = AccountSession(),
                                            bool builtin_passwords = false) {  // platforms with a vault
    const ThemePalette pal = cfg.palette();
    const int zoom_pct = static_cast<int>(std::round(cfg.default_zoom * 100.0));
    const std::string cfg_export_text = cfg.export_config_text();
    const std::string active_sec = settings_section_for_tab(initial_tab);
    auto sec_open = [&](const std::string& id, const std::string& title) {
        return "<section id=\"sec-" + id + "\" class=\"sec" + (active_sec == id ? " active" : "") + "\" data-title=\"" + title + "\">";
    };
    auto pal_json = [](const ThemePalette& tp) {
        return "{\"bg\":\"" + tp.bg + "\",\"bar\":\"" + tp.bar + "\",\"card\":\"" + tp.card + "\",\"fg\":\"" + tp.fg + "\",\"muted\":\"" + tp.muted +
               "\",\"border\":\"" + tp.border + "\",\"accent\":\"" + tp.accent + "\",\"afg\":\"" + tp.accent_fg + "\"}";
    };
    struct Nav { const char* id; const char* label; };
    const std::vector<Nav> nav = {{"general", "General"}, {"appearance", "Appearance"}, {"privacy", "Privacy and security"},
                                  {"browsing", "Tabs and browsing"}, {"account", "Account and sync"}, {"extensions", "Extensions"},
                                  {"shortcuts", "Shortcuts"}, {"advanced", "Advanced"}};
    std::string active_title = "General";
    for (const auto& n : nav) if (active_sec == n.id) active_title = n.label;

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Settings, Privacy, Account &amp; Extensions</title><style>"
        << page_base_css(pal) << reskin_preview_css() << settings_page_css()
        << ".rp{height:150px}"
        << "</style><script>"
        << "try{if(sessionStorage.getItem('hy_sec'))document.documentElement.classList.add('hy-noenter');}catch(_){}"
        << "const SETTINGS_INITIAL=" << ExtensionsManager::js_string_literal(active_sec) << ";"
        << "const BRIDGE_PREFIX = " << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "let CUR_SEC=SETTINGS_INITIAL;"
        // Remember the section so a bridge call that reloads this page returns to it.
        << "function post(m){try{sessionStorage.setItem('hy_sec',JSON.stringify({s:CUR_SEC,t:Date.now()}));}catch(_){}try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function toggle(el){if(el.dataset.msg){post(el.dataset.msg);if(el.dataset.reload!=='0')setTimeout(()=>location.reload(),150);}else{post(el.dataset.post+':'+(el.checked?'1':'0'));flashSaved();}}"
        << "let HY_SAVED_T=0;function flashSaved(){const t=document.getElementById('hy-saved');if(!t)return;t.hidden=false;clearTimeout(HY_SAVED_T);HY_SAVED_T=setTimeout(()=>{t.hidden=true;},1600);}"
        << "const EXT_LIST = " << exts.export_all_json() << ";"
        << "const ACTIVE_THEME_SHARE = " << ExtensionsManager::js_string_literal(cfg.export_theme_share_code()) << ";"
        << "const ACTIVE_PTHEME_TEXT = " << ExtensionsManager::js_string_literal(cfg.export_ptheme_text()) << ";"
        << "const STORE_URL = " << ExtensionsManager::js_string_literal(cfg.extensions_store_url) << ";"
        << "function copyThemeCode(code,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText){navigator.clipboard.writeText(code);}else{const t=document.createElement('textarea');t.value=code;document.body.appendChild(t);t.select();document.execCommand('copy');t.remove();}if(btn){const o=btn.textContent;btn.textContent='Copied';setTimeout(()=>{btn.textContent=o;},1400);}}catch(_){}}"
        << "function exportPthemeFile(){post('notes_save:utf8:horeyeus-theme.ptheme\\n'+ACTIVE_PTHEME_TEXT);const b=new Blob([ACTIVE_PTHEME_TEXT],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='horeyeus-theme.ptheme';a.click();}"
        << "function exportThemeJsonFile(){const j=JSON.stringify({name:" << ExtensionsManager::js_string_literal(cfg.theme_display_label()) << ",share_code:ACTIVE_THEME_SHARE,bg:" << ExtensionsManager::js_string_literal(pal.bg) << ",bar:" << ExtensionsManager::js_string_literal(pal.bar) << ",fg:" << ExtensionsManager::js_string_literal(pal.fg) << ",accent:" << ExtensionsManager::js_string_literal(pal.accent) << ",ok:" << ExtensionsManager::js_string_literal(pal.ok) << ",danger:" << ExtensionsManager::js_string_literal(pal.danger) << ",border:" << ExtensionsManager::js_string_literal(pal.border) << "},null,2);post('notes_save:utf8:horeyeus-theme.json\\n'+j);const b=new Blob([j],{type:'application/json;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='horeyeus-theme.json';a.click();}"
        << "function loadConfigIniFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('cfg-export-box').value=String(r.result||'');importConfigIni();};r.readAsText(f);}"
        << "function buildPextContent(ext){return ['id='+(ext.id||'custom-ext'),'name='+(ext.name||'Custom Extension'),'version='+(ext.version||'1.0.0'),'author='+(ext.author||'local'),'description='+String(ext.description||'').replace(/\\r?\\n/g,' '),'site_pattern='+(ext.site_pattern||'*'),'global='+(ext.global?'1':'0'),'enabled='+(ext.enabled===false?'0':'1')].concat(ext.dock_icon?['dock_icon='+ext.dock_icon]:[],ext.dock_subtitle?['dock_subtitle='+String(ext.dock_subtitle).replace(/\\r?\\n/g,' ')]:[],ext.dock_actions?['dock_actions='+String(ext.dock_actions).replace(/\\r?\\n/g,' ')]:[],['---CODE---',ext.js_code||'','---CSS---',ext.css_code||'']).join('\\n');}"
        << "function exportExtPext(id){const ext=EXT_LIST.find(e=>e.id===id);if(!ext)return;const txt=buildPextContent(ext);const fn=(ext.id||'extension')+'.pext';post('notes_save:utf8:'+fn+'\\n'+txt);const b=new Blob([txt],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=fn;a.click();}"
        << "function exportAllExtJson(){const txt=JSON.stringify(EXT_LIST,null,2);post('notes_save:utf8:horeyeus-extensions.json\\n'+txt);const b=new Blob([txt],{type:'application/json;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='horeyeus-extensions.json';a.click();}"
        << "function exportDraftPext(){const nm=document.getElementById('nx-name').value.trim()||'Draft Extension';const id=(document.getElementById('nx-id').value.trim()||nm).toLowerCase().replace(/[^a-z0-9_-]+/g,'-').replace(/^-+|-+$/g,'')||'draft-ext';const site=document.getElementById('nx-site').value.trim()||'*';const txt=buildPextContent({id,name:nm,version:document.getElementById('nx-ver').value.trim()||'1.0.0',author:'local',description:document.getElementById('nx-desc').value.trim(),site_pattern:site,global:site==='*',enabled:true,js_code:document.getElementById('nx-js').value,css_code:document.getElementById('nx-css').value});post('notes_save:utf8:'+id+'.pext\\n'+txt);const b=new Blob([txt],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=id+'.pext';a.click();}"
        << "function importExtPextFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{const raw=String(r.result||'');if(raw.trim().startsWith('{')||raw.trim().startsWith('[')){try{const p=JSON.parse(raw);const arr=Array.isArray(p)?p:[p];arr.forEach(x=>post('ext_install:'+JSON.stringify(x)));return;}catch(_){}}const cm='\\n---CODE---\\n',sm='\\n---CSS---\\n',ci=raw.indexOf(cm);const hdr=ci<0?raw:raw.slice(0,ci),rest=ci<0?'':raw.slice(ci+cm.length),si=rest.indexOf(sm);const kv={};hdr.split(/\\r?\\n/).forEach(l=>{const eq=l.indexOf('=');if(eq>0)kv[l.slice(0,eq).trim()]=l.slice(eq+1).trim();});document.getElementById('nx-id').value=kv.id||'';document.getElementById('nx-name').value=kv.name||f.name.replace(/\\.pext$/i,'');document.getElementById('nx-ver').value=kv.version||'1.0.0';document.getElementById('nx-site').value=kv.site_pattern||'*';document.getElementById('nx-desc').value=kv.description||'';document.getElementById('nx-js').value=si<0?rest:rest.slice(0,si);document.getElementById('nx-css').value=si<0?'':rest.slice(si+sm.length);installLocalExt();};r.readAsText(f);}"
        << "function applySharedThemeInput(){const v=document.getElementById('theme-share-in').value.trim();if(v)post('theme_import:'+v);}"
        << "function loadPthemeFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('theme-share-in').value=String(r.result||'');applySharedThemeInput();};r.readAsText(f);}"
        << "function saveCustomTheme(){const nm=(document.getElementById('ct-name').value.trim()||'Custom Shared').replace(/[|]/g,' ');const code=['PTHEME1:'+encodeURIComponent(nm),document.getElementById('ct-bg').value.slice(1),document.getElementById('ct-bar').value.slice(1),document.getElementById('ct-fg').value.slice(1),document.getElementById('ct-acc').value.slice(1),document.getElementById('ct-ok').value.slice(1),document.getElementById('ct-danger').value.slice(1),document.getElementById('ct-border').value.slice(1)].join('|');post('theme_import:'+code);}"
        << "function shareThemeToStore(){location.href=STORE_URL+(STORE_URL.includes('?')?'&':'?')+'share_theme='+encodeURIComponent(ACTIVE_THEME_SHARE);}"
        << (beta::dev_enabled() ? "function betaSet(k,v){post('cfg_beta:'+k+'='+v);setTimeout(()=>location.reload(),150);}function betaPreset(id){post('cfg_beta_preset:'+id);setTimeout(()=>location.reload(),150);}" : "")
        << "document.addEventListener('click',e=>{const b=e.target&&e.target.closest?e.target.closest('[data-reskin-use]'):null;if(!b||b.disabled)return;const id=b.dataset.reskinUse||'';if(!['classic','terracotta','ultraviolet','sage','avionics','abyss'].includes(id))return;post('reskin_switch:'+id);setTimeout(()=>location.reload(),150);});"
        << "function downloadConfigIni(){"
        << "  post('cfg_export');"
        << "  const txt=document.getElementById('cfg-export-box').value;"
        << "  const blob=new Blob([txt],{type:'text/plain;charset=utf-8'});"
        << "  const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='horeyeus-config.ini';a.click();"
        << "}"
        << "function importConfigIni(){"
        << "  const txt=document.getElementById('cfg-export-box').value;"
        << "  post('cfg_import:'+txt);"
        << "}"
        << "function installLocalExt(){"
        << "  const obj={"
        << "    id:document.getElementById('nx-id').value.trim(),"
        << "    name:document.getElementById('nx-name').value.trim(),"
        << "    version:document.getElementById('nx-ver').value.trim()||'1.0.0',"
        << "    author:'local',"
        << "    description:document.getElementById('nx-desc').value.trim(),"
        << "    site_pattern:document.getElementById('nx-site').value.trim()||'*',"
        << "    js_code:document.getElementById('nx-js').value,"
        << "    css_code:document.getElementById('nx-css').value"
        << "  };"
        << "  if(!obj.name){alert('Enter an extension name.');return;}"
        << "  post('ext_install:'+JSON.stringify(obj));"
        << "}"
        << "function saveEditedExt(id){"
        << "  const ext=EXT_LIST.find(e=>e.id===id); if(!ext) return;"
        << "  const updated={...ext,"
        << "    site_pattern:document.getElementById('ed-site-'+id).value.trim()||'*',"
        << "    global:document.getElementById('ed-global-'+id).checked,"
        << "    js_code:document.getElementById('ed-js-'+id).value,"
        << "    css_code:document.getElementById('ed-css-'+id).value"
        << "  };"
        << "  post('ext_save:'+JSON.stringify(updated));"
        << "}"
        << R"JS(
function setSection(id){
 CUR_SEC=id;
 document.querySelectorAll('.sec').forEach(s=>{s.classList.toggle('active',s.id==='sec-'+id);s.hidden=false;});
 document.querySelectorAll('.navlink').forEach(b=>{if(b.dataset.sec===id)b.setAttribute('aria-current','page');else b.removeAttribute('aria-current');});
 const t=document.getElementById('sec-title'),s=document.getElementById('sec-'+id);if(t&&s)t.textContent=s.dataset.title;
 const q=document.getElementById('s-q');if(q&&q.value){q.value='';filterSettings('');}
 window.scrollTo(0,0);
}
function filterSettings(raw){
 const q=raw.trim().toLowerCase();const secs=Array.from(document.querySelectorAll('.sec'));const nr=document.getElementById('no-results');
 if(!q){secs.forEach(s=>{s.hidden=false;s.classList.toggle('active',s.id==='sec-'+CUR_SEC);s.querySelectorAll('.row,.card').forEach(x=>x.hidden=false);});nr.hidden=true;
  const t=document.getElementById('sec-title'),c=document.getElementById('sec-'+CUR_SEC);if(t&&c)t.textContent=c.dataset.title;return;}
 let total=0;
 secs.forEach(s=>{
  let any=0;
  s.querySelectorAll('.row').forEach(r=>{const tt=r.querySelector('.row-title');const hit=((tt?tt.textContent:'')+' '+(r.dataset.keywords||'')).toLowerCase().includes(q);r.hidden=!hit;if(hit)any++;});
  s.querySelectorAll('.card').forEach(c=>{
   const rows=c.querySelectorAll('.row');let vis;
   if(rows.length)vis=Array.from(rows).some(r=>!r.hidden);
   else{const h=c.querySelector('h2,summary');vis=((h?h.textContent:'')+' '+(c.dataset.keywords||'')).toLowerCase().includes(q);}
   c.hidden=!vis;if(vis&&!rows.length)any++;});
  s.hidden=!any;s.classList.toggle('active',any>0);total+=any;});
 nr.hidden=total>0;
 const t=document.getElementById('sec-title');if(t)t.textContent='Search results';
}
function previewTheme(el){const pv=document.getElementById('theme-preview');if(!pv)return;let p;try{p=JSON.parse(el.dataset.pal||pv.dataset.active);}catch(_){return;}
 for(const k of ['bg','bar','card','fg','muted','border','accent'])pv.style.setProperty('--pv-'+k,p[k]);}
document.addEventListener('DOMContentLoaded',()=>{
 try{const o=JSON.parse(sessionStorage.getItem('hy_sec')||'null');sessionStorage.removeItem('hy_sec');
  if(o&&Date.now()-o.t<5000&&document.getElementById('sec-'+o.s))setSection(o.s);}catch(_){}
 document.querySelectorAll('.navlink').forEach(b=>b.addEventListener('click',()=>setSection(b.dataset.sec)));
 const q=document.getElementById('s-q');if(q){q.addEventListener('input',()=>filterSettings(q.value));q.addEventListener('keydown',e=>{if(e.key==='Escape'){q.value='';filterSettings('');}});}
 document.querySelectorAll('.theme-tile').forEach(t=>{t.addEventListener('mouseenter',()=>previewTheme(t));t.addEventListener('focus',()=>previewTheme(t));
  t.addEventListener('mouseleave',()=>{const pv=document.getElementById('theme-preview');if(pv)previewTheme(pv);});
  t.addEventListener('keydown',e=>{if((e.key==='Enter'||e.key===' ')&&e.target===t){e.preventDefault();t.click();}});});
});
)JS"
        << "</script></head><body><div class=\"settings\"><aside class=\"side\" aria-label=\"Settings sections\">"
        << "<div class=\"side-head\">" << build_horeyeus_mark_svg(32) << "<span>Settings</span></div>"
        << "<div><label class=\"sr-only\" for=\"s-q\">Search settings</label><input id=\"s-q\" class=\"input\" type=\"search\" autocomplete=\"off\" placeholder=\"Search settings\"></div>"
        << "<nav aria-label=\"Sections\">";
    for (const auto& n : nav) {
        out << "<button type=\"button\" class=\"navlink\" data-sec=\"" << n.id << "\"" << (active_sec == n.id ? " aria-current=\"page\"" : "") << ">" << n.label;
        if (std::string(n.id) == "account" && acc.is_signed_in()) out << " (@" << html_escape(acc.username) << ")";
        out << "</button>";
    }
    out << "</nav><div class=\"side-links\"><a class=\"btn btn-ghost btn-sm\" href=\"horeyeus://home/\">Home</a>"
        << "<a class=\"btn btn-ghost btn-sm\" href=\"horeyeus://downloads/\">Downloads</a><a class=\"btn btn-ghost btn-sm\" href=\"horeyeus://history/\">History</a>"
        << "<a class=\"btn btn-ghost btn-sm\" href=\"https://horeyeus.com/#docs\">Docs</a></div>"
        << build_creator_arch_svg(pal.fg) << "</aside><main class=\"main\">"
        << "<header class=\"page-head\"><div><h1 id=\"sec-title\">" << active_title << "</h1><p>Make Prowseir feel right for you.</p></div></header>"
        << "<p class=\"nores\" id=\"no-results\" hidden>No settings match your search.</p>"
        << "<div id=\"hy-saved\" class=\"toast\" role=\"status\" aria-live=\"polite\" hidden><span class=\"tick\" aria-hidden=\"true\">&#10003;</span><span>Saved</span></div>";

    // ===== General =====
    out << sec_open("general", "General")
        << "<div class=\"card\"><h2>Search and startup</h2>";
    {
        std::string seg = "<div class=\"segmented\" role=\"group\" aria-label=\"Search engine\">";
        for (const auto& [ek, el] : std::vector<std::pair<std::string, std::string>>{
                 {"ddg", "DuckDuckGo"}, {"brave", "Brave"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"}}) {
            const bool on = cfg.search_engine == ek || (ek == "wikipedia" && cfg.search_engine == "wiki");
            seg += "<button type=\"button\"" + std::string(on ? " class=\"on\"" : "") + " aria-pressed=\"" + (on ? "true" : "false") +
                   "\" onclick=\"post('cfg_engine:" + ek + "');setTimeout(()=>location.reload(),120);\">" + el + "</button>";
        }
        seg += "</div>";
        out << settings_row("Search engine", "Used by the address bar and the start page search box", "search engine duckduckgo brave startpage wikipedia scholar default", seg)
            << settings_row("Home page", "The page new windows open on",
                            "homepage startup start page url",
                            "<input id=\"cfg-home\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.homepage) + "\" aria-label=\"Home page address\">"
                            "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_homepage:'+document.getElementById('cfg-home').value);flashSaved()\">Save</button>")
            << settings_row("Language", "Language of the built-in pages", "language translate english french german spanish russian chinese",
                            "<div data-lang-picker></div>");
    }
    out << "</div><div class=\"card\"><h2>Downloads and history</h2>"
        << settings_row("Downloads", "See saved files and progress (Ctrl+J)", "downloads files folder", "<a class=\"btn\" href=\"horeyeus://downloads/\">Open downloads</a>")
        << settings_row("History", "Browse or clear this session&rsquo;s history (Ctrl+H)", "history clear session", "<a class=\"btn\" href=\"horeyeus://history/\">Open history</a>")
        << settings_row("Share the current page", "Copy the address of the page you are viewing", "share url link copy", "<button type=\"button\" class=\"btn\" onclick=\"post('share_url')\">Share current URL</button>")
        << "</div><div class=\"card\"><h2>Updates</h2>"
        << settings_row("Update automatically", "Verify the SHA-256 checksum and update Prowseir when started from the desktop launcher",
                        "auto update launcher check updates version",
                        settings_switch("cfg_auto_update", cfg.auto_update_enabled, "Update automatically") +
                            "<button type=\"button\" class=\"btn\" onclick=\"post('check_updates')\">Check for updates now</button>")
        << "</div></section>";

    // ===== Appearance =====
    out << sec_open("appearance", "Appearance")
        << "<div class=\"card\" id=\"themes\" data-keywords=\"theme colours colors dark light palette preview\"><h2>Theme</h2>"
        << "<p class=\"muted\">Click a theme to apply it live. Hover to preview it here.</p>"
        << "<div class=\"theme-preview\" id=\"theme-preview\" data-active='" << pal_json(pal) << "' style=\"--pv-bg:" << pal.bg << ";--pv-bar:" << pal.bar << ";--pv-card:" << pal.card
        << ";--pv-fg:" << pal.fg << ";--pv-muted:" << pal.muted << ";--pv-border:" << pal.border << ";--pv-accent:" << pal.accent << "\" aria-hidden=\"true\">"
        << "<div class=\"pv-tabs\"><i class=\"on\"></i><i></i><i></i></div><div class=\"pv-bar\"><b></b><b></b><span></span></div>"
        << "<div class=\"pv-page\"><strong>Live preview</strong><em></em><em></em><u></u></div></div>"
        << "<div class=\"theme-grid\">";
    if (cfg.beta.active() && !beta::preset_theme_code(cfg.beta.preset).empty()) {
        out << "<div class=\"theme-tile" << (cfg.theme_follows_reskin ? " on" : "") << "\" role=\"button\" tabindex=\"0\" data-pal='" << pal_json(pal)
            << "' onclick=\"post('cfg_theme:reskin')\"><div class=\"theme-tile-head\"><span class=\"theme-tile-name\">Reskin&rsquo;s own colours</span>"
            << (cfg.theme_follows_reskin ? "<span class=\"pill accent\">Active</span>" : "") << "</div>"
            << "<span class=\"muted\">Colours that come with " << html_escape(reskin_display_name(cfg.beta.preset)) << ". Picking any other theme keeps it when you switch reskins.</span></div>";
    }
    auto theme_tile = [&](const std::string& key, const std::string& label, const ThemePalette& tp, bool active, const std::string& share_code) {
        out << "<div class=\"theme-tile" << (active ? " on" : "") << "\" role=\"button\" tabindex=\"0\" data-pal='" << pal_json(tp) << "' onclick=\"post('cfg_theme:" << key << "')\""
            << (active ? " aria-pressed=\"true\"" : "") << "><div class=\"theme-tile-head\"><span class=\"theme-tile-name\">" << html_escape(label) << "</span>"
            << (active ? "<span class=\"pill accent\">Active</span>" : "") << "</div><div class=\"swatches\" aria-hidden=\"true\">";
        for (const std::string& c : {tp.bg, tp.bar, tp.fg, tp.accent, tp.ok, tp.danger}) out << "<i style=\"background:" << c << "\"></i>";
        out << "</div><div class=\"theme-tile-foot\"><span class=\"muted\">" << html_escape(key) << "</span>"
            << "<button type=\"button\" class=\"btn btn-sm\" data-share=\"" << html_escape(share_code)
            << "\" onclick=\"event.stopPropagation();copyThemeCode(this.dataset.share,this)\">Copy code</button></div></div>";
    };
    for (const auto& [tk, tl] : UserConfig::all_themes()) {
        UserConfig tmp = cfg;
        tmp.set_theme_by_name(tk);
        theme_tile(tk, tl, tmp.palette(), cfg.theme_name() == tk, cfg.export_preset_share_code(tk));
    }
    if (cfg.has_custom_theme) theme_tile("custom", cfg.custom_theme_label, with_derived_colors(cfg.custom_palette), cfg.theme_name() == "custom", cfg.export_custom_theme_share_code());
    out << "</div></div>"
        << build_reskins_settings_pane_html(cfg)
        << "<div class=\"card\" id=\"corners\" data-keywords=\"corners square round angled shape\"><h2>Corners</h2>"
        << "<p class=\"muted\">Shape of every corner in the browser: tabs, buttons, the address bar, menus and these pages.</p>"
        << "<div class=\"segmented\" role=\"group\" aria-label=\"Corner style\">";
    for (const auto& [ck, cl] : corners::styles()) {
        const bool on = (cfg.corner_style == ck);
        out << "<a" << (on ? " class=\"on\" aria-current=\"true\"" : "") << " href=\"horeyeus://settings/?tab=themes&amp;corners=" << ck << "#corners\">" << html_escape(cl) << "</a>";
    }
    out << "</div></div><div class=\"card\"><h2>Display</h2>"
        << "<div class=\"row\" data-keywords=\"window scale size ui zoom interface\"><div><span class=\"row-title\">Window scale (" << static_cast<int>(std::round(cfg.ui_scale * 100.0)) << "%)</span>"
        << "<span class=\"row-desc\">Size of the browser interface, 75% to 200%</span></div><div class=\"row-ctl\"><div class=\"segmented\" role=\"group\" aria-label=\"Window scale\">";
    for (int spct : {75, 85, 100, 125, 150, 175, 200}) {
        const bool on = static_cast<int>(std::round(cfg.ui_scale * 100.0)) == spct;
        out << "<button type=\"button\"" << (on ? " class=\"on\"" : "") << " aria-pressed=\"" << (on ? "true" : "false") << "\" onclick=\"post('priv_scale:" << spct << "')\">" << spct << "%</button>";
    }
    out << "</div></div></div>";
    out << settings_row("Animate suggestions", "Suggestion lists fade in as you type. Turn off for instant lists.",
                        "suggestions animation motion",
                        settings_switch("cfg_suganim", cfg.suggestion_animation_enabled, "Animate suggestions"));
    out << settings_row("Live search suggestions",
                        "Sends what you type in the address bar to your search provider to get suggestions. Off while Tor mode is on.",
                        "suggestions live search web provider autocomplete privacy",
                        settings_switch("cfg_websug", cfg.web_suggestions_enabled, "Live search suggestions"));
#if defined(__linux__) && !defined(__APPLE__)
    out << settings_row("Window buttons above the tabs",
                        "Shows macOS-style close, minimize and maximize buttons in the thin row above the tabs. Takes effect the next time Prowseir starts.",
                        "window buttons title bar decorations close minimize maximize macos",
                        settings_switch("cfg_winbtn", cfg.linux_window_buttons, "Window buttons above the tabs"));
#endif
    out << "</div>"
        << "<div class=\"card\" data-keywords=\"custom theme studio create colours\"><h2>Custom theme studio</h2>"
        << "<div class=\"field\"><span>Theme name</span><input id=\"ct-name\" class=\"ctl-wide\" type=\"text\" value=\"" << html_escape(cfg.has_custom_theme ? cfg.custom_theme_label : "Midnight Gold") << "\"></div>"
        << "<div class=\"studio\">"
        << "<label>Background <input id=\"ct-bg\" type=\"color\" value=\"" << pal.bg << "\"></label>"
        << "<label>Bar <input id=\"ct-bar\" type=\"color\" value=\"" << pal.bar << "\"></label>"
        << "<label>Text <input id=\"ct-fg\" type=\"color\" value=\"" << pal.fg << "\"></label>"
        << "<label>Accent <input id=\"ct-acc\" type=\"color\" value=\"" << pal.accent << "\"></label>"
        << "<label>OK <input id=\"ct-ok\" type=\"color\" value=\"" << pal.ok << "\"></label>"
        << "<label>Warning <input id=\"ct-danger\" type=\"color\" value=\"" << pal.danger << "\"></label>"
        << "<label>Border <input id=\"ct-border\" type=\"color\" value=\"" << pal.border << "\"></label></div>"
        << "<button type=\"button\" class=\"btn btn-primary\" onclick=\"saveCustomTheme()\">Save and apply custom theme</button></div>"
        << "<div class=\"card\" data-keywords=\"share import export ptheme theme code market publish\"><h2>Share or import a theme</h2>"
        << "<p class=\"muted\">Share code for the active theme (<strong>" << html_escape(cfg.theme_display_label()) << "</strong>). Paste it in chat, the forum or the market.</p>"
        << "<div class=\"field\"><input id=\"theme-share-active\" type=\"text\" readonly aria-label=\"Share code\" value=\"" << html_escape(cfg.export_theme_share_code()) << "\"></div>"
        << "<div class=\"btn-row\"><button type=\"button\" class=\"btn\" onclick=\"copyThemeCode(ACTIVE_THEME_SHARE,this)\">Copy share code</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportPthemeFile()\">Export .ptheme file</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportThemeJsonFile()\">Export .json theme</button>"
        << "<button type=\"button\" class=\"btn btn-primary\" onclick=\"shareThemeToStore()\">Publish theme to the market</button></div>"
        << "<div class=\"field\" style=\"margin-top:16px\"><span>Paste a PTHEME1 code or load a .ptheme file to apply it immediately</span>"
        << "<input id=\"theme-share-in\" type=\"text\" placeholder=\"PTHEME1:...\"></div>"
        << "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"applySharedThemeInput()\">Install from code</button>"
        << "<label class=\"btn file-btn\">Load .ptheme<input type=\"file\" accept=\".ptheme,.txt,.json\" onchange=\"loadPthemeFile(this)\"></label></div></div>"
        << "</section>";

    // ===== Privacy and security =====
    out << sec_open("privacy", "Privacy and security")
        << "<div class=\"card\"><h2>Tracking protection</h2>"
        << settings_row("Strict third-party tracker blocking", "Turn on ITP and block third-party cookies every time the browser starts (off by default)",
                        "tracker blocking strict itp cookies shield third party",
                        settings_switch("cfg_strict_trk", cfg.strict_tracker_block_on_start, "Strict third-party tracker blocking"))
        << settings_row("Strip tracking parameters from links", "Remove utm_*, fbclid, gclid, msclkid, igshid, yclid and mc_* tags when you navigate (off by default)",
                        "strip tracking parameters utm fbclid gclid clean urls",
                        settings_switch("cfg_cleantrack", cfg.strip_tracking_params, "Strip tracking parameters from links"))
        << settings_row("Progress and badges on the home page", "Daily streak, progress rings and badges. Counted and stored only on this computer, never sent anywhere (on by default)",
                        "engagement streak badges achievements progress rings home stats",
                        settings_switch("cfg_engage", cfg.engagement_badges_enabled, "Progress and badges on the home page"))
        << (kAiCompanionAvailable ? std::string(
settings_row("Send debug logs and install debug triggers", "Off by default. When on, a short redacted log (error codes, app version, system; never page addresses, content, chats or keys) is sent to horeyeus.com after a crash or an AI error. Turning it off clears the log",
                        "debug logs triggers crash report diagnostics send",
                        settings_switch("cfg_debuglogs", cfg.debug_logs_enabled, "Send debug logs and install debug triggers"))
 + settings_row("Prowseir AI", "Choose the AI mode (free local, subscription or your own key), the model and the AI sandbox folder",
                        "ai assistant claude ollama local model subscription key sandbox",
                        "<a class=\"btn btn-sm\" href=\"horeyeus://ai/\">Open AI settings</a>")
) : std::string())
        << "</div><div class=\"card\"><h2>Privacy suite (all off by default)</h2>"
        << settings_row("Isolate tabs", "Open each tab in its own isolated session", "isolation isolate tabs iso sessions",
                        settings_msg_switch("priv_isolate_toggle", cfg.isolate_tabs, "Isolate tabs"))
        << settings_row("Route the whole browser through Tor", "Needs a Tor daemon or Tor Browser on the SOCKS5 port below", "tor onion proxy socks whole browser",
                        settings_msg_switch("priv_tor_browser_toggle", cfg.tor_whole_browser, "Route the whole browser through Tor"))
        << settings_row("Block JavaScript", "Stop scripts on web pages (many sites will not work)", "javascript js blocker scripts",
                        settings_msg_switch("priv_js_toggle", cfg.js_blocker_enabled, "Block JavaScript"))
        << settings_row("Tor SOCKS5 port (" + std::to_string(cfg.tor_socks_port) + ")", "9050 for the system Tor daemon, 9150 for Tor Browser", "tor port socks 9050 9150",
                        "<input id=\"cfg-tor-port\" class=\"ctl-short\" type=\"text\" value=\"" + std::to_string(cfg.tor_socks_port) + "\" aria-label=\"Tor SOCKS5 port\">"
                        "<button type=\"button\" class=\"btn" + std::string(cfg.tor_socks_port == 9050 ? " btn-primary" : "") + "\" onclick=\"post('cfg_tor_port:9050')\">9050</button>"
                        "<button type=\"button\" class=\"btn" + std::string(cfg.tor_socks_port == 9150 ? " btn-primary" : "") + "\" onclick=\"post('cfg_tor_port:9150')\">9150</button>"
                        "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_tor_port:'+document.getElementById('cfg-tor-port').value);flashSaved()\">Save port</button>")
        << "</div>";
    {
        // Site modes: how typed links to each site open (isolated / Tor / standard).
        site_modes::Rules rules;
        rules.load(UserConfig::data_root_dir());
        out << "<div class=\"card\" id=\"site-modes\" data-keywords=\"site modes isolated tor standard\"><h2>Site modes</h2>"
            << "<p class=\"muted\">When you type a link, a site with a mode opens that way automatically. Sites you have never visited can ask first (isolated, Tor or standard).</p>"
            << settings_row("Ask for new sites", "Only for typed links to sites you have never visited", "site modes ask new sites",
                            settings_msg_switch(std::string("site_ask:") + (rules.ask ? "0" : "1"), rules.ask, "Ask for new sites"));
        if (rules.sites.empty())
            out << "<div class=\"row\" data-keywords=\"site modes\"><div><span class=\"row-title\">No site modes yet</span></div></div>";
        for (const auto& [host, mode] : rules.sites) {
            std::string ctl = "<div class=\"segmented\" role=\"group\" aria-label=\"Mode for " + html_escape(host) + "\">";
            for (const auto& [m, lbl] : {std::pair<const char*, const char*>{"iso", "Isolated"}, {"tor", "Tor"}, {"std", "Standard"}}) {
                ctl += std::string("<button type=\"button\"") + (mode == m ? " class=\"on\" aria-pressed=\"true\"" : " aria-pressed=\"false\"") + " onclick=\"post('site_mode_set:" + html_escape(host) + "=" + m + "')\">" + lbl + "</button>";
            }
            ctl += "</div><button type=\"button\" class=\"btn btn-del\" onclick=\"post('site_mode_del:" + html_escape(host) + "')\">Remove</button>";
            out << settings_row(html_escape(host), html_escape(site_modes::mode_label(mode)) + " (also covers its subdomains)", "site modes " + host, ctl);
        }
        out << settings_row("Add a site", "For example example.com", "site modes add",
                            "<input id=\"sm-host\" class=\"ctl-mid\" type=\"text\" placeholder=\"example.com\" aria-label=\"Site\">"
                            "<select id=\"sm-mode\" class=\"ctl-short\" aria-label=\"Mode\"><option value=\"iso\">Isolated</option><option value=\"tor\">Tor</option><option value=\"std\">Standard</option></select>"
                            "<button type=\"button\" class=\"btn\" onclick=\"var h=document.getElementById('sm-host').value.trim().replace(/^https?:\\/\\//,'').split('/')[0];"
                            "if(h)post('site_mode_set:'+h+'='+document.getElementById('sm-mode').value)\">Add</button>")
            << "</div>";
    }
    out << build_saved_sites_settings_section(pm) << "</section>";

    // ===== Tabs and browsing =====
    out << sec_open("browsing", "Tabs and browsing")
        << "<div class=\"card\"><h2>Tabs and windows</h2>"
        << settings_row("Allow pop-up windows", "Let websites open native pop-up windows (window.open and target=_blank)", "popups pop-up windows blocker",
                        settings_switch("cfg_popups", cfg.allow_popups, "Allow pop-up windows"))
        << settings_row("Split-screen tabs", "View two tabs side by side (Ctrl+\\)", "split screen tabs side by side",
                        "<button type=\"button\" class=\"btn\" onclick=\"post('split_toggle')\">Toggle split screen</button>")
        << settings_row("Default page zoom (" + std::to_string(zoom_pct) + "%)", "Applied to new tabs", "zoom page size default", [&] {
               std::string seg = "<div class=\"segmented\" role=\"group\" aria-label=\"Default page zoom\">";
               for (int z : {80, 90, 100, 110, 125, 150}) {
                   const bool on = zoom_pct == z;
                   seg += std::string("<button type=\"button\"") + (on ? " class=\"on\"" : "") + " aria-pressed=\"" + (on ? "true" : "false") + "\" onclick=\"post('cfg_zoom:" + std::to_string(z) + "')\">" + std::to_string(z) + "%</button>";
               }
               return seg + "</div>";
           }())
        << "</div><div class=\"card\"><h2>Media</h2>"
        << settings_row("Smooth media playback", "GPU video compositing, MediaSource, WebAudio, WebGL, accelerated canvas and smooth scrolling", "media video smooth playback gpu mse webgl",
                        settings_switch("cfg_smooth_media", cfg.smooth_media_playback, "Smooth media playback"))
        << settings_row("Full-screen videos automatically", "Off by default so videos play inline. Turn on to expand playing videos automatically", "auto fullscreen full-screen video",
                        settings_switch("cfg_autofs", cfg.auto_fullscreen_videos, "Full-screen videos automatically"))
        << "</div><div class=\"card\"><h2>Power users</h2>"
        << settings_row("Vim-style command prompt", "Press : to open a command bar. Off by default; every action is also in the menu and Settings",
                        "vim command prompt keyboard power user",
                        settings_switch("cfg_vim_mode", cfg.vim_mode_enabled, "Vim-style command prompt"))
        << settings_row("Web inspector", "Inspect DOM, network and console on the active tab (F12 or Ctrl+Shift+I)", "devtools developer inspector f12",
                        "<button type=\"button\" class=\"btn btn-primary\" onclick=\"post('devtools')\">Open developer tools</button>")
        << "</div></section>";

    // ===== Account and sync =====
    out << sec_open("account", "Account and sync") << "<div class=\"card\" data-keywords=\"account sign in sync forum karma\"><h2>Prowseir account</h2>";
    if (acc.is_signed_in()) {
        out << "<div class=\"row\"><div><span class=\"row-title\">Signed in as @" << html_escape(acc.username) << "</span>"
            << "<span class=\"row-desc\"><span class=\"pill ok\">Active session</span> <span class=\"pill accent\">Karma: " << acc.karma << "</span></span>"
            << "<span class=\"row-desc\">Your account stays signed in across this browser, the website, the extensions market and the community forum.</span></div>"
            << "<div class=\"row-ctl\"><a class=\"btn btn-primary\" href=\"horeyeus://account/\">Manage account</a><a class=\"btn\" href=\"horeyeus://forum/\">Open forum</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('account_signout:')\">Sign out</button></div></div>";
    } else {
        out << "<div class=\"row\"><div><span class=\"row-title\">Not signed in yet</span>"
            << "<span class=\"row-desc\">Use your forum username and password (no email or phone) across the whole project and inside Prowseir.</span></div>"
            << "<a class=\"btn btn-primary\" href=\"horeyeus://account/\">Sign in or create an account</a></div>";
    }
    out << "</div></section>";

    // ===== Extensions =====
    out << sec_open("extensions", "Extensions")
        << "<div class=\"card\" data-keywords=\"extensions themes market store forum docs\"><h2>Extensions and themes</h2>"
        << "<p class=\"muted\">Add useful tools and choose where they can run. You can change your choices whenever you like.</p>"
        << "<div class=\"btn-row\"><a class=\"btn btn-primary\" href=\"horeyeus://market/\">Open extensions and themes market</a>"
        << "<a class=\"btn\" href=\"https://horeyeus.com/#docs\">Docs</a>"
        << "<a class=\"btn btn-ghost\" href=\"" << html_escape(cfg.forum_url) << "\">Open Prowseir forum</a></div></div>"
        << "<details class=\"card\" data-keywords=\"docs extension reference pext api\"><summary>Docs: extension reference</summary>"
        << "<div class=\"muted\">Every <code>.pext</code> file in <code>" << html_escape(exts.storage_dir()) << "</code> auto-loads on startup and receives <code>horeyeusExt</code>: "
        << "<code>horeyeusExt.appendCSS(css)</code>, <code>horeyeusExt.appendHTML(selector, html)</code>, <code>horeyeusExt.onCleanup(fn)</code>, "
        << "plus <code>window.horeyeusBridge.installExtension(obj)</code> and <code>window.horeyeusBridge.installTheme(code)</code>. "
        << "Download the free <strong>Extension Scaffold (.zip)</strong> on the Extensions Store to start building your own extensions.</div></details>"
        << "<div class=\"card\" data-keywords=\"installed extensions import export\"><div class=\"ext-head\"><h2>Installed extensions (" << exts.all().size() + (builtin_passwords ? 1 : 0) << ")</h2>"
        << "<div class=\"btn-row\" style=\"margin:0\"><label class=\"btn file-btn\">Import .pext / .json<input type=\"file\" accept=\".pext,.json,.txt\" onchange=\"importExtPextFile(this)\"></label>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportAllExtJson()\">Export all (.json)</button></div></div>";

    if (builtin_passwords) {
        const bool on = cfg.password_manager_enabled;
        out << "<div class=\"ext-item\" id=\"builtin-passwords\"><div class=\"ext-head\">"
            << "<div><strong>Password manager</strong> <span class=\"pill accent\">Built in</span> "
            << "<span class=\"pill" << (on ? " ok" : "") << "\">" << (on ? "Live" : "Disabled") << "</span></div>"
            << "<div class=\"btn-row\" style=\"margin:0\"><button class=\"btn\" onclick=\"post('pwm_toggle')\">"
            << (on ? "Disable" : "Enable") << "</button>";
        if (on) out << "<a class=\"btn\" href=\"horeyeus://passwords/\">Open passwords</a>";
        out << "</div></div><div class=\"muted\">Saved passwords, encrypted on this computer and filled only when you ask, on https pages of the same site.</div></div>";
    }

    if (exts.all().empty()) {
        out << "<p class=\"muted\">No extensions installed yet. Visit the <strong>Extensions Store</strong> or create a live extension below.</p>";
    } else {
        for (const auto& e : exts.all()) {
            out << "<div class=\"ext-item\"><div class=\"ext-head\">"
                << "<div><strong>" << html_escape(e.name) << "</strong> <span class=\"muted\">v" << html_escape(e.version) << " by " << html_escape(e.author) << "</span> "
                << "<span class=\"pill" << (e.enabled ? " ok" : "") << "\">" << (e.enabled ? "Live" : "Disabled") << "</span> "
                << "<span class=\"pill accent\">" << (e.global ? "Global (all sites)" : ("Site: " + html_escape(e.site_pattern))) << "</span></div>"
                << "<div class=\"btn-row\" style=\"margin:0\">"
                << "<button class=\"btn\" onclick=\"post('ext_toggle:" << html_escape(e.id) << "')\">" << (e.enabled ? "Disable" : "Enable") << "</button>"
                << "<button class=\"btn\" onclick=\"const box=document.getElementById('ed-box-" << html_escape(e.id)
                << "');box.style.display=box.style.display==='none'?'block':'none';\">Edit live code</button>"
                << "<button type=\"button\" class=\"btn\" onclick=\"exportExtPext('" << html_escape(e.id) << "')\">Export .pext</button>"
                << "<button class=\"btn btn-del\" onclick=\"post('ext_delete:" << html_escape(e.id) << "')\">Remove</button>"
                << "</div></div>"
                << "<div class=\"muted\">" << html_escape(e.description) << "</div>"
                << "<div id=\"ed-box-" << html_escape(e.id) << "\" class=\"ext-edit\" style=\"display:none\">"
                << "<div class=\"row-ctl\"><label><input id=\"ed-global-" << html_escape(e.id) << "\" type=\"checkbox\"" << (e.global ? " checked" : "") << "> Use globally (all websites)</label>"
                << "<input id=\"ed-site-" << html_escape(e.id) << "\" class=\"ctl-wide\" type=\"text\" value=\"" << html_escape(e.site_pattern)
                << "\" placeholder=\"Specific domain(s), e.g. wikipedia.org\" aria-label=\"Site pattern\"></div>"
                << "<div class=\"field\"><span>JavaScript (updates live on save)</span><textarea id=\"ed-js-" << html_escape(e.id) << "\">" << html_escape(e.js_code) << "</textarea></div>"
                << "<div class=\"field\"><span>CSS (updates live on save)</span><textarea id=\"ed-css-" << html_escape(e.id) << "\">" << html_escape(e.css_code) << "</textarea></div>"
                << "<button class=\"btn btn-primary\" onclick=\"saveEditedExt('" << html_escape(e.id) << "')\">Save and update live</button>"
                << "</div></div>";
        }
    }

    out << "</div>"
        << "<details class=\"card\" data-keywords=\"create extension new pext code\"><summary>Create an extension</summary>"
        << "<div class=\"grid-2\"><div class=\"field\"><span>Name</span><input id=\"nx-name\" type=\"text\" placeholder=\"My Live Tweaker\"></div>"
        << "<div class=\"field\"><span>Version</span><input id=\"nx-ver\" type=\"text\" value=\"1.0.0\"></div>"
        << "<div class=\"field\"><span>Extension ID (optional)</span><input id=\"nx-id\" type=\"text\" placeholder=\"auto-generated\"></div>"
        << "<div class=\"field\"><span>Site pattern (* or domain.com)</span><input id=\"nx-site\" type=\"text\" value=\"*\"></div></div>"
        << "<div class=\"field\"><span>Description</span><input id=\"nx-desc\" type=\"text\" placeholder=\"What does this extension change?\"></div>"
        << "<div class=\"field\"><span>JavaScript code (added to the site through the live bridge)</span>"
        << "<textarea id=\"nx-js\" placeholder=\"// Example: horeyeusExt.appendCSS('body { outline: 2px solid #FFD400; }');\"></textarea></div>"
        << "<div class=\"field\"><span>CSS code (optional)</span><textarea id=\"nx-css\" placeholder=\"/* Optional live CSS */\"></textarea></div>"
        << "<div class=\"btn-row\"><button class=\"btn btn-primary\" onclick=\"installLocalExt()\">Install extension</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportDraftPext()\">Export draft .pext</button>"
        << "<label class=\"btn file-btn\">Import .pext file<input type=\"file\" accept=\".pext,.json,.txt\" onchange=\"importExtPextFile(this)\"></label></div>"
        << "</details></section>";

    // ===== Shortcuts =====
    {
        keybinds::Keymap km;
        km.load(UserConfig::data_root_dir());
        out << sec_open("shortcuts", "Shortcuts")
            << "<div class=\"card\" data-keywords=\"keyboard shortcuts keybinds reset\"><h2>Keyboard shortcuts</h2>"
            << "<p class=\"muted\">Every action can have several shortcuts. Press <strong>+ Add</strong>, then press the keys (Esc cancels). A quick tap on a single modifier, such as Right Shift, also works. "
            << "A shortcut already used elsewhere moves to the new action. Ctrl+1&hellip;9 always jump to a tab.</p>"
            << "<button class=\"btn btn-del\" onclick=\"post('kb_reset_all')\">Reset all to defaults</button></div>"
            << "<div class=\"card\">";
        for (const auto& a : keybinds::actions()) {
            const auto list = km.combos(a.id);
            std::string ctl = "<div class=\"kb-list\">";
            if (list.empty()) ctl += "<span class=\"muted\">No shortcut</span>";
            for (const auto& c : list) {
                ctl += "<span class=\"pill kb-chip\" translate=\"no\"><kbd>" + html_escape(keybinds::display(c)) + "</kbd>"
                       "<button type=\"button\" class=\"btn btn-ghost\" title=\"Remove\" onclick=\"post('kb_del:" + std::string(a.id) + "|" + html_escape(c) + "')\">&times;</button></span>";
            }
            ctl += "<button class=\"btn btn-sm\" onclick=\"post('kb_record:" + std::string(a.id) + "')\">+ Add</button>";
            if (km.overrides.count(a.id)) ctl += "<button class=\"btn btn-sm\" onclick=\"post('kb_reset:" + std::string(a.id) + "')\">Reset</button>";
            ctl += "</div>";
            out << settings_row(html_escape(a.label), km.overrides.count(a.id) ? "Changed" : "", std::string("shortcut keyboard ") + a.label, ctl);
        }
        out << "</div></section>";
    }

    // ===== Advanced =====
    out << sec_open("advanced", "Advanced")
        << "<div class=\"card\"><h2>Performance</h2>"
        << settings_row("GPU hardware acceleration", "Force WebKit GPU compositing and the DMA-BUF renderer on every page (applies to new tabs and the next launch). Off by default",
                        "gpu hardware acceleration dma-buf compositing performance",
                        settings_switch("cfg_hardware", cfg.hardware_acceleration, "GPU hardware acceleration"))
        << "</div><div class=\"card\"><h2>Service addresses</h2>"
        << settings_row("Extensions store URL", "", "extensions store url market",
                        "<input id=\"cfg-store-url\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.extensions_store_url) + "\" aria-label=\"Extensions store URL\">"
                        "<button class=\"btn\" onclick=\"post('cfg_store_url:'+document.getElementById('cfg-store-url').value);flashSaved()\">Save store URL</button>")
        << settings_row("Community forum URL", "", "forum community url",
                        "<input id=\"cfg-forum-url\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.forum_url) + "\" aria-label=\"Community forum URL\">"
                        "<button class=\"btn\" onclick=\"post('cfg_forum_url:'+document.getElementById('cfg-forum-url').value);flashSaved()\">Save forum URL</button>")
        << "</div><div class=\"card\" data-keywords=\"config ini export import backup edit raw\"><h2>Export and import config (config.ini)</h2>"
        << "<p class=\"muted\">Reflects the browser settings on these pages (account credentials are never included). Export to save or share your setup, or edit and import to apply it immediately.</p>"
        << "<textarea id=\"cfg-export-box\" class=\"ctl-raw\" aria-label=\"config.ini\">" << html_escape(cfg_export_text) << "</textarea>"
        << "<div class=\"btn-row\"><button class=\"btn\" onclick=\"downloadConfigIni()\">Export config (.ini)</button>"
        << "<label class=\"btn file-btn\">Import .ini file<input type=\"file\" accept=\".ini,.cfg,.txt\" onchange=\"loadConfigIniFile(this)\"></label>"
        << "<button class=\"btn btn-primary\" onclick=\"importConfigIni()\">Import and apply config</button>"
        << "<span class=\"muted config-note\">Active file: " << html_escape(cfg.config_path()) << "</span></div></div>";
    if (beta::dev_enabled()) out << build_beta_settings_pane_html(cfg);
    out << "</section></main></div></body></html>";
    return out.str();
}

} // namespace horeyeus
