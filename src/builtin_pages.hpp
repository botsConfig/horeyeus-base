#pragma once

#include "bookmarks.hpp"
#include "builtin_extra_pages.hpp"
#include "config.hpp"
#include "corner_style.hpp"
#include "keybinds.hpp"
#include "site_modes.hpp"
#include "extensions_manager.hpp"
#include "notes_page.hpp"
#include "navigation.hpp"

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

inline std::string build_reskins_page_html(const UserConfig& cfg, bool first_run) {
    const ThemePalette pal = cfg.palette();
    std::string use = cfg.beta.preset;
    if (!beta::find_preset(use) || !cfg.beta.is_installed(use)) use = "classic";
    const bool voted = !cfg.beta.voted.empty();
    const std::string last_fav = reskin_last_favourite(cfg);
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>" << (first_run ? "Choose your look" : "Reskins") << " // Prowseir</title><style>"
      << ":root{--bg:" << pal.bg << ";--bar:" << pal.bar << ";--card:" << pal.card << ";--fg:" << pal.fg << ";--muted:" << pal.muted
      << ";--border:" << pal.border << ";--strong:" << pal.strong << ";--accent:" << pal.accent << ";--afg:" << pal.accent_fg << ";--ok:" << pal.ok << ";}"
      << "*{box-sizing:border-box}html{scroll-behavior:auto}body{margin:0;background:var(--bg);background-image:radial-gradient(860px 400px at 85% 0%,color-mix(in srgb," << pal.info << " 20%,transparent),transparent 65%);color:var(--fg);font:14px/1.5 'DejaVu Sans',system-ui,sans-serif;font-variant-numeric:tabular-nums}"
      << ".wrap{max-width:1120px;margin:0 auto;padding:28px clamp(16px,4vw,40px) 120px}"
      << "h1{margin:0 0 6px;font-size:28px;letter-spacing:-.5px}.lead{margin:0 0 22px;color:var(--muted);max-width:640px}"
      << ".eyebrow{font:11px 'DejaVu Sans Mono',monospace;letter-spacing:1.6px;text-transform:uppercase;color:var(--accent);margin-bottom:10px}"
      << "a{color:var(--accent)}:focus-visible{outline:2px solid var(--accent);outline-offset:2px}"
      << "fieldset{border:0;margin:0;padding:0;min-width:0}legend{padding:0}.sr-only{position:absolute;width:1px;height:1px;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}"
      << ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(310px,1fr));gap:16px}"
      << ".rk-card{border:1px solid var(--border);background:var(--card);padding:16px;display:flex;flex-direction:column;gap:10px;border-radius:16px}"
      << ".rk-card.on{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}"
      << ".rk-card h2{margin:0;font-size:16px}.rk-card p{margin:0;color:var(--muted);font-size:12.5px;flex:1}"
      << ".rk-sw{display:flex;height:14px;border:1px solid var(--border);border-radius:999px;overflow:hidden}.rk-sw i{flex:1}"
      << ".rk-ctl{display:flex;gap:18px;flex-wrap:wrap;border-top:1px solid var(--border);padding-top:10px}"
      << ".rk-ctl label,.vote label{display:flex;align-items:center;gap:7px;cursor:pointer}.rk-ctl label:has(:disabled){cursor:not-allowed;color:var(--muted)}"
      << "input[type=checkbox],input[type=radio]{accent-color:var(--accent);width:16px;height:16px;margin:0}"
      << ".vote{border:1px solid var(--border);background:var(--card);padding:18px;margin-top:20px;border-radius:16px}.vote h2{margin:0 0 6px;font-size:16px}"
      << ".vote .favs{display:flex;flex-wrap:wrap;gap:8px 22px;margin:10px 0 14px}.vote p{margin:8px 0;color:var(--muted);font-size:12.5px;max-width:720px}"
      << ".vote .consent{font-weight:700}.vote[hidden],#votebody[hidden]{display:none}"
      << ".btn{font:inherit;font-weight:700;padding:10px 20px;border:1px solid var(--border);background:var(--bg);color:var(--fg);cursor:pointer;border-radius:999px}"
      << ".btn:hover{border-color:var(--accent)}.btn.pri{background:var(--accent);color:var(--afg);border-color:var(--accent)}.btn.sm{padding:6px 12px;font-size:12px}"
      << ".actions{position:sticky;bottom:0;display:flex;gap:10px;flex-wrap:wrap;align-items:center;padding:14px 0;margin-top:18px;background:var(--bg);border-top:1px solid var(--border)}"
      << "#status{color:var(--ok);font-size:13px}.note{color:var(--muted);font-size:12px;margin-top:14px}"
      << reskin_preview_css() << "</style></head><body><main class=\"wrap\">"
      << "<div class=\"eyebrow\">Prowseir // by roman a. s. arco</div>"
      << "<h1>" << (first_run ? "Choose your look" : "Reskins") << "</h1>"
      << "<p class=\"lead\">" << (first_run ? "Pick the reskins you want. You can switch any time in Settings &rarr; Reskins."
                                            : "Install the reskins you like and switch between them. Original is always installed.") << "</p>"
      << "<form id=\"rk\" onsubmit=\"return false\"><fieldset><legend class=\"sr-only\">Available reskins</legend><div class=\"grid\">";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        const bool inst = cfg.beta.is_installed(id);
        const bool is_use = id == use;
        const std::string name = html_escape(reskin_display_name(id));
        o << "<article class=\"rk-card" << (is_use ? " on" : "") << "\" data-card=\"" << id << "\"><h2>" << name << "</h2><p>" << html_escape(reskin_display_blurb(p)) << "</p>"
          << reskin_preview_html(p) << reskin_strip_html(p)
          << "<div class=\"rk-ctl\"><label><input type=\"checkbox\" data-install=\"" << id << "\"" << (inst ? " checked" : "") << (id == "classic" ? " disabled" : "")
          << "> Install<span class=\"sr-only\"> " << name << "</span></label>"
          << "<label><input type=\"radio\" name=\"use\" value=\"" << id << "\" data-use=\"" << id << "\"" << (is_use ? " checked" : "") << (inst ? "" : " disabled")
          << "> Use now<span class=\"sr-only\"> " << name << "</span></label></div></article>";
    }
    o << "</div></fieldset>";
    // Step 2: colours are chosen separately from the layout.
    o << "<section class=\"vote\" id=\"colors\" aria-labelledby=\"colors-h\"><h2 id=\"colors-h\">Colours</h2>"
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
      << "<section class=\"vote\" id=\"vote\" aria-labelledby=\"vote-h\"><h2 id=\"vote-h\">Help choose the favourite (optional)</h2>";
    if (voted) {
        o << "<p>Your last vote: <strong>" << html_escape(reskin_display_name(last_fav)) << "</strong>. "
          << "<button type=\"button\" class=\"btn sm\" id=\"revote\">Vote again</button></p>";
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
      << "<div class=\"actions\"><button type=\"button\" class=\"btn pri\" id=\"save\">" << (first_run ? "Save and start browsing" : "Save") << "</button>";
    if (first_run) o << "<button type=\"button\" class=\"btn\" id=\"keep\">Keep the Original</button>";
    else o << "<a class=\"btn\" style=\"text-decoration:none;color:var(--fg)\" href=\"horeyeus://settings/?tab=reskins\">Back to Settings</a>";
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
    return "<!doctype html><title>Tor Blocked (Fail-Closed)</title><style>body{background:#10141c;color:white;font:18px system-ui;max-width:680px;margin:12vh auto}button{padding:14px;margin:12px}</style><h1>Tor Blocked (Fail-Closed)</h1><p>The requested address has not been opened. Restore Tor and retry, or explicitly choose a clearnet connection.</p><button onclick=\"post('tor_retry')\">Retry Tor</button><button onclick=\"post('tor_direct')\">Open Directly (Clearnet)</button><script>function post(m){window.webkit.messageHandlers.horeyeus.postMessage(" + ExtensionsManager::js_string_literal("@internal:" + cfg.bridge_token + ":") + "+m)}</script>";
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
        {"06", "user", "horeyeus://account/", acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Project Account")},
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

inline std::string beta_home_brand_html(const std::string& edition = "BASE &middot; FREE &middot; NO AI") {
    return "<a class=\"brand\" href=\"horeyeus://home/\" aria-label=\"Prowseir home\">" + build_horeyeus_mark_svg(44) +
           "<div class=\"bt\">Prowseir<span class=\"edition\">" + edition + "</span></div></a>";
}

inline std::string beta_home_rail_note_html(const AccountSession& acc, size_t saved_sites_cnt, const std::string& fg) {
    std::ostringstream o;
    o << "<div class=\"rail-note\"><strong><i class=\"status-dot\" aria-hidden=\"true\"></i>100% Free &amp; Built-In Privacy.</strong>"
      << "Choose what works for you in Settings. Saved sites (" << saved_sites_cnt
      << ").<a class=\"signin\" href=\"horeyeus://account/\">"
      << (acc.is_signed_in() ? ("Signed in as @" + html_escape(acc.username) + " &rarr;") : std::string("Sign in to your account &rarr;"))
      << "</a>" << build_creator_arch_svg(fg) << "</div>";
    return o.str();
}


// Driftline: the goudp:// encrypted chat. A start-page button opens this panel; "Open chat" follows a
// real link (each port opens goudp:// only from a user's click) and the Android app is linked below.
inline std::string driftline_button_html() {
    return "<button type=\"button\" class=\"theme-link\" onclick=\"showDriftline()\" aria-haspopup=\"dialog\">DRIFTLINE CHAT</button>";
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
.dlp-card{width:min(460px,92vw);max-height:90vh;overflow-y:auto;background:var(--panel);color:var(--fg);border:1px solid var(--border);padding:22px;display:flex;flex-direction:column;gap:10px}
.dlp-card h2{margin:0;font-size:20px}.dlp-card p{margin:0;font-size:13px;color:var(--muted)}.dlp-card a{color:var(--accent)}
.dlp-card input{background:var(--bg);color:var(--fg);border:1px solid var(--border);padding:12px;font:13px monospace}
.dlp-row{display:flex;gap:8px}.dlp-row button{padding:10px 14px;border:1px solid var(--border);background:var(--bg);color:var(--fg)}
.dlp-row input{flex:1;min-width:0}.dlp-h{margin:8px 0 0;font-size:14px}#dlp-found a{display:block;margin:4px 0}#dlp-found .dlp-dm{font-weight:700}
.dlp-row .dlp-go{background:var(--accent);color:var(--accent-fg);border-color:var(--accent);font-weight:700}.dlp-err{color:#ff6b6b!important;min-height:1em}</style>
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
      << (acc.is_signed_in() ? ("@" + html_escape(acc.username) + " &middot; Karma " + std::to_string(acc.karma)) : std::string("SIGN IN / ACCOUNT"))
      << "</a><a class=\"theme-link\" href=\"horeyeus://settings/?tab=themes\">THEME / " << html_escape(cfg.theme_display_label()) << "</a>"
      << driftline_button_html() << "</div></header>";
    return o.str();
}

inline std::string beta_home_hero_html(const std::string& layout) {
    std::ostringstream o;
    o << "<section class=\"hero\" aria-labelledby=\"welcome\"><span class=\"eyebrow\">YOUR SPACE ON THE WEB</span>"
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
      << "<button class=\"go\" type=\"submit\">Go &rarr;</button></form><div class=\"engines\"><span class=\"eng-l\">SEARCH WITH</span>";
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
    return "<div class=\"section-head\"><h2>Make room for your ideas</h2><span class=\"count\">BUILT IN</span></div>"
           "<section class=\"workspace-grid\" aria-label=\"Workspace tools\">"
           "<a class=\"workspace-card\" href=\"horeyeus://notes/\"><span class=\"number\">01 / THINK IT THROUGH</span><h3>Connect the dots.</h3><p>Notes, images, and red-string connections on an infinite canvas. Keep it local or export your board.</p><span class=\"cta\">OPEN NOTES &amp; MINDMAP &rarr;</span></a>"
           "<a class=\"workspace-card\" href=\"horeyeus://extensions/\"><span class=\"number\">02 / MAKE IT YOURS</span><h3>Your browser, your tools.</h3><p>Manage your extensions and choose which websites they run on.</p><span class=\"cta\">MANAGE EXTENSIONS &rarr;</span></a></section>";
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
    return "<footer><span>Prowseir &middot; 100% FREE DESKTOP BROWSER &middot; NO BUILT-IN AI</span>"
           "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All Rights Reserved</span></footer>";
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
*{box-sizing:border-box}html{overflow-anchor:none;scroll-behavior:auto}body{margin:0;background:var(--bg);color:var(--fg);font-family:var(--f);line-height:1.5;font-variant-numeric:tabular-nums;overflow-anchor:none}
a{color:inherit;text-decoration:none}button,input{font:inherit}button{color:inherit;cursor:pointer}button:disabled{cursor:not-allowed;opacity:.45}
:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
.sr-only{position:absolute;width:1px;height:1px;padding:0;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}
svg.i{fill:none;stroke:currentColor;stroke-width:1.6;stroke-linecap:round;stroke-linejoin:round}
kbd{font:11px var(--fm);border:1px solid var(--border);padding:1px 5px;border-radius:calc(var(--r)/3);color:var(--fg)}
.eyebrow{font:11px var(--fm);letter-spacing:1.6px;text-transform:uppercase;color:var(--muted)}
.brand{display:flex;gap:11px;align-items:center;letter-spacing:2px;font-size:14px;font-weight:800}.brand svg,.brand img{flex:none}.edition{display:block;font:10px var(--fm);letter-spacing:1.2px;color:var(--muted);margin-top:2px}
nav{display:grid;gap:4px}nav a{display:flex;align-items:center;gap:10px;padding:10px 12px;font-size:13px;border:1px solid transparent;border-radius:var(--r)}nav a:hover{border-color:var(--border)}
nav .n{font:11px var(--fm);color:var(--muted);min-width:20px}nav .ic{flex:none}
.rail-note{font-size:12px;color:var(--muted)}.rail-note strong{color:var(--fg);display:block;margin-bottom:6px}.status-dot{display:inline-block;width:6px;height:6px;border-radius:50%;background:var(--ok);margin-right:7px}.rail-note .signin{display:block;margin-top:10px;font:11px var(--fm);color:var(--accent)}.creator-arch{display:block;width:150px;height:auto;margin-top:16px}
.topline{display:flex;gap:14px;align-items:center;justify-content:space-between;flex-wrap:wrap}.toplinks{display:flex;gap:8px;flex-wrap:wrap}.theme-link{font:11px var(--fm);color:var(--muted);border:1px solid var(--border);padding:6px 10px;border-radius:var(--r)}.theme-link:hover{color:var(--fg);border-color:var(--accent)}
.hero h1{font-weight:600;line-height:1.1;margin:14px 0 16px}.hero h1 span{color:var(--accent)}.hero p{font-size:14px;color:var(--muted);max-width:570px;margin:0}
.search-box{display:flex;gap:8px;align-items:center}.search-box input{min-width:0;flex:1;background:var(--bg);border:1px solid var(--border);color:var(--fg);padding:15px 16px;font-size:15px;border-radius:var(--r)}.s-ic{display:none}
.go{padding:12px 24px;background:var(--accent);color:var(--accent-fg);border:1px solid var(--accent);font-weight:700;border-radius:var(--r)}
.engines{display:flex;flex-wrap:wrap;align-items:center;gap:6px;margin-top:10px}.eng-l{font:11px var(--fm);color:var(--muted);padding:4px 7px}.pill{background:transparent;border:1px solid var(--border);padding:6px 11px;font-size:12px;color:var(--muted);border-radius:var(--r)}.pill:hover{color:var(--fg);border-color:var(--accent)}.pill.active{color:var(--accent);border-color:var(--accent)}
.search-hint{font:11px var(--fm);color:var(--muted);margin:10px 0 24px}
.section-head{display:flex;align-items:center;justify-content:space-between;gap:12px;margin:26px 0 12px}.section-head h2{font-size:14px;margin:0;font-weight:600}.section-head a,.count{font:11px var(--fm);color:var(--muted)}.section-head a:hover{color:var(--accent)}
.workspace-grid{display:grid;grid-template-columns:1.3fr 1fr;gap:12px}.workspace-card{border:1px solid var(--border);background:var(--panel);padding:20px;display:block;min-width:0;border-radius:var(--r)}.workspace-card:hover{border-color:var(--accent)}.workspace-card .number{font:11px var(--fm);color:var(--accent)}.workspace-card h3{font-size:18px;margin:14px 0 8px;letter-spacing:-.3px}.workspace-card p{font-size:12px;color:var(--muted);margin:0;max-width:340px}.workspace-card .cta{display:block;margin-top:18px;font:11px var(--fm);color:var(--accent)}
.library{border:1px solid var(--border);border-radius:var(--r);overflow:hidden}.library-tools{padding:12px;background:var(--panel);display:flex;gap:12px;align-items:center}.library-tools input{min-width:0;flex:1;background:var(--bg);color:var(--fg);border:1px solid var(--border);padding:9px 12px;font-size:12px;border-radius:calc(var(--r)/1.5)}
.bookmark-row{display:flex;align-items:center;gap:14px;padding:13px 16px;border-top:1px solid var(--border);min-width:0}.bookmark-row:hover{background:var(--panel)}.bookmark-row[hidden]{display:none}.bookmark-mark{font:11px var(--fm);color:var(--muted);width:22px;flex-shrink:0}.bookmark-copy{min-width:0;flex:1}.bookmark-title{font-size:13px;display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.bookmark-url{font:10px var(--fm);color:var(--muted);display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.arrow{color:var(--accent);font-size:17px}.empty{margin:0;padding:22px 16px;color:var(--muted);font-size:12px;border-top:1px solid var(--border)}.empty[hidden]{display:none}
.shortcuts{margin:26px 0;display:flex;flex-wrap:wrap;gap:10px 20px;font-size:11px;color:var(--muted)}
footer{border-top:1px solid var(--border);padding:18px 0 4px;font:10px var(--fm);color:var(--muted);display:flex;gap:12px;justify-content:space-between;flex-wrap:wrap}
.dock-head{display:flex;align-items:baseline;justify-content:space-between;gap:10px;margin:0 0 12px}.dock-head h2{margin:0;font-size:12px;font-weight:700;letter-spacing:1.6px;text-transform:uppercase;color:var(--muted)}.dock-head a{font:11px var(--fm);color:var(--accent)}.dock-head a:hover{text-decoration:underline}
.dock-list{display:grid;gap:12px}.dock-note{font-size:11px;color:var(--muted);margin:12px 0 0}
.xc{display:grid;grid-template-columns:auto minmax(0,1fr) auto;grid-template-areas:"i b s" "a a a" "m m m";gap:6px 12px;align-items:center;padding:14px;background:var(--panel);border:1px solid var(--border);border-radius:var(--r);min-width:0}
.xc.xc-empty{grid-template-areas:"i b b";}.xc.xc-empty:hover{border-color:var(--accent)}
.xi{grid-area:i;width:40px;height:40px;display:grid;place-items:center;color:var(--accent);border:1px solid var(--border);border-radius:var(--r)}.xl{font:700 18px var(--f);text-transform:uppercase}
.xb{grid-area:b;min-width:0}.xb h3{margin:0;font-size:14px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.xb p{margin:2px 0 0;font-size:12px;color:var(--muted);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.xa{grid-area:a;display:flex;flex-wrap:wrap;gap:6px}.xa:empty{display:none}.ac{background:transparent;border:1px solid var(--border);padding:5px 11px;font-size:12px;border-radius:var(--r)}.ac:hover:not(:disabled){border-color:var(--accent);color:var(--accent)}
.xm{grid-area:m;font:11px var(--fm);color:var(--muted)}.xm:hover{color:var(--accent)}
.sw{grid-area:s;position:relative;width:38px;height:22px;padding:0;border:1px solid var(--strong);background:var(--bg);border-radius:11px}.sw i{position:absolute;top:3px;left:3px;width:14px;height:14px;border-radius:50%;background:var(--muted)}.sw[aria-checked=true]{background:var(--accent);border-color:var(--accent)}.sw[aria-checked=true] i{left:19px;background:var(--accent-fg)}
.xc.off .xi,.xc.off .xb{opacity:.7}
@media(max-width:760px){.workspace-grid{grid-template-columns:1fr}.hero h1{letter-spacing:-1px}.go{padding:12px 15px}.search-box input{padding:12px;font-size:13px}.search-hint{line-height:1.9}}
)CSS";
}

inline const char* beta_home_css_dock() {
    return R"CSS(
:root{--r:10px;--f:'DejaVu Sans',system-ui,sans-serif;--fm:'DejaVu Sans Mono',monospace}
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
:root{--r:6px;--f:'DejaVu Sans',system-ui,sans-serif;--fm:'DejaVu Sans Mono',monospace}
.shell{display:grid;grid-template-columns:86px minmax(0,1fr) 280px;min-height:100vh;max-width:1640px;margin:auto}
.rail{padding:18px 8px;border-right:1px solid var(--border);display:flex;flex-direction:column;align-items:center;gap:22px;background:var(--bar)}
.rail .brand .bt,.rail .rail-note{display:none}.rail nav{width:100%}
nav a{flex-direction:column;gap:3px;padding:9px 2px;font-size:10px;text-align:center;border-radius:var(--r)}nav a .n{display:none}nav a .t{display:block;line-height:1.2}nav a[aria-current]{background:var(--panel);color:var(--accent)}nav a:hover{background:var(--panel);border-color:transparent}
main{min-width:0;padding:22px clamp(20px,4vw,56px);display:flex;flex-direction:column}.topline{padding-bottom:14px}
.hero{text-align:center;padding:64px 0 20px;max-width:760px;margin:0 auto}.hero h1{font-size:clamp(34px,4.4vw,54px);letter-spacing:-1.5px}.hero p{margin:0 auto}
.search,.main-col{width:100%;max-width:700px;margin:0 auto}.search-panel{padding:0}.search-box input{padding:16px 18px}.engines{justify-content:center}.search-hint{text-align:center}
.workspace-grid,.library,.section-head,.shortcuts{width:100%;max-width:900px;margin-left:auto;margin-right:auto}.workspace-card{background:transparent}.library-tools{background:transparent}
footer{margin-top:auto;width:100%;max-width:900px;margin-left:auto;margin-right:auto}
.dock{padding:22px 18px;border-left:1px solid var(--border);background:var(--bar)}
.xc{grid-template-columns:auto minmax(0,1fr) auto;padding:10px 12px;background:transparent;gap:4px 10px}.xi{width:32px;height:32px;border:0}.xi svg{width:22px;height:22px}.xb h3{font-size:13px}.xb p{font-size:11px}.ac{padding:3px 9px;font-size:11px}
.dock-list{gap:8px}
@media(max-width:1100px){.shell{grid-template-columns:86px minmax(0,1fr)}.dock{grid-column:1/-1;border-left:0;border-top:1px solid var(--border)}.dock-list{grid-template-columns:repeat(auto-fill,minmax(250px,1fr))}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{flex-direction:row;flex-wrap:wrap;justify-content:center;padding:10px;border-right:0;border-bottom:1px solid var(--border)}.rail nav{display:flex;flex-wrap:wrap;justify-content:center}.rail nav a{flex-direction:row;padding:6px 8px;font-size:11px}.rail nav a .ic{display:none}main{padding:16px}.hero{padding:34px 0 16px}}
)CSS";
}

inline const char* beta_home_css_cards() {
    return R"CSS(
:root{--r:18px;--f:'DejaVu Sans',system-ui,sans-serif;--fm:'DejaVu Sans Mono',monospace}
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
body{text-transform:none}.eyebrow,.edition,nav a,.section-head h2,.dock-head h2,.count,.pill,.go,.ac,.xm,.workspace-card .number,.workspace-card .cta,.theme-link,.shortcuts,footer,.eng-l,.rail-note strong{text-transform:uppercase;letter-spacing:1.2px}
.shell{display:grid;grid-template-columns:200px minmax(0,1fr) 320px;gap:0;min-height:100vh;max-width:1700px;margin:auto}
.rail{padding:22px 0;border-right:1px solid var(--border);display:flex;flex-direction:column;gap:24px;background:var(--bg)}.rail .brand{padding:0 18px}
nav{gap:0}nav a{padding:10px 18px;font-size:12px;border:0;border-left:2px solid transparent;border-radius:0}nav a .ic{display:none}nav a[aria-current]{background:var(--bar);border-left-color:var(--accent);color:var(--accent)}nav a:hover{background:var(--bar)}
.rail-note{margin-top:auto;padding:16px 18px 0;border-top:1px solid var(--border);font-size:11px;text-transform:none}.rail-note strong{font-size:10px}
.reg{position:relative}.reg::before{content:"";position:absolute;inset:8px;pointer-events:none;opacity:.35;
background:linear-gradient(var(--accent),var(--accent)) top left/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) top left/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) top right/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) top right/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) bottom left/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) bottom left/1px 10px no-repeat,
linear-gradient(var(--accent),var(--accent)) bottom right/10px 1px no-repeat,linear-gradient(var(--accent),var(--accent)) bottom right/1px 10px no-repeat}
main{min-width:0;padding:26px clamp(22px,3.5vw,54px);background:var(--bg)}.topline{padding-bottom:14px;border-bottom:1px solid var(--border)}
.hero{padding:40px 0 22px;max-width:760px}.hero h1{font-size:clamp(24px,3vw,38px);font-weight:500;letter-spacing:-.5px;text-transform:uppercase}.hero p{font-size:12px}
.search-box input{padding:14px;font-size:14px;background:var(--bar)}.go{padding:14px 24px;font-size:12px}.pill{padding:6px 10px;font-size:11px}
.workspace-card,.library,.theme-link,.xc,.pill,.ac,kbd{border-radius:var(--r)}.workspace-card{background:var(--bar)}.workspace-card h3{text-transform:none;font-size:16px}
.dock{padding:26px 22px;border-left:1px solid var(--border);background:var(--bg)}.dock-head{padding-bottom:10px;border-bottom:1px solid var(--border)}
.xc{background:var(--bar);padding:14px}.xi{border-radius:var(--r);width:36px;height:36px}.xb h3{font-size:13px;text-transform:uppercase;letter-spacing:.8px}.xb p{font-size:11px}
.sw{border-radius:var(--r);width:40px;height:20px}.sw i{border-radius:2px;top:2px;left:2px;width:14px;height:14px}.sw[aria-checked=true] i{left:22px}
@media(max-width:1100px){.shell{grid-template-columns:180px minmax(0,1fr)}.dock{grid-column:1/-1;border-left:0;border-top:1px solid var(--border)}.dock-list{grid-template-columns:repeat(auto-fill,minmax(260px,1fr))}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{padding:14px 0;border-right:0;border-bottom:1px solid var(--border);gap:12px}.rail nav{display:flex;flex-wrap:wrap}.rail nav a{padding:6px 12px;border-left:0}.rail nav .n,.rail-note{display:none}main{padding:18px}.dock{padding:18px}}
)CSS";
}

inline const char* beta_home_css_panels() {
    return R"CSS(
:root{--r:4px;--f:'DejaVu Sans',system-ui,sans-serif;--fm:'DejaVu Sans Mono',monospace}
body{padding:12px}.shell{display:grid;grid-template-columns:250px minmax(0,1fr) 320px;gap:12px;min-height:calc(100vh - 24px);max-width:1700px;margin:auto}
.panel{background:var(--bar);border:1px solid var(--border);border-radius:var(--r);min-width:0;display:flex;flex-direction:column}
.p-nav{padding:22px 14px;gap:22px}.p-nav .brand{justify-content:center;flex-direction:column;text-align:center;gap:8px}.p-nav .brand svg{width:64px;height:64px}
nav a{padding:10px 12px;border-radius:0;border-left:3px solid transparent;font-size:14px}nav a .n{font-size:11px;min-width:18px}nav a .ic{color:var(--accent)}nav a[aria-current]{background:var(--panel);border-left-color:var(--accent);color:var(--fg)}nav a:hover{background:var(--panel)}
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

inline std::string build_beta_home_html(const std::string& layout,
                                        const BookmarkManager& bm,
                                        const UserConfig& cfg,
                                        const PrivacyManager* pm,
                                        const AccountSession& acc,
                                        const std::vector<HoreyeusExtension>* exts) {
    const auto pal = cfg.palette();
    const size_t saved_sites_cnt = pm ? pm->saved_sites().size() : 0;
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Workspace</title><style>:root{"
        << "--bg:" << pal.bg << ";--bar:" << pal.bar << ";--panel:" << pal.panel << ";--card:" << pal.card << ";--fg:" << pal.fg
        << ";--muted:" << pal.muted << ";--accent:" << pal.accent << ";--accent-fg:" << pal.accent_fg
        << ";--border:" << pal.border << ";--strong:" << pal.strong << ";--ok:" << pal.ok << ";--info:" << pal.info << ";}"
        << beta_home_css_base();
    if (layout == "dock") out << beta_home_css_dock();
    else if (layout == "centered") out << beta_home_css_centered();
    else if (layout == "cards") out << beta_home_css_cards();
    else if (layout == "hud") out << beta_home_css_hud();
    else out << beta_home_css_panels();
    out << R"CSS(
body{background-image:radial-gradient(880px 420px at 78% 12%,color-mix(in srgb,var(--info) 20%,transparent),transparent 65%),radial-gradient(640px 320px at 14% 0%,color-mix(in srgb,var(--accent) 11%,transparent),transparent 60%)}
.hero h1{font-weight:700;letter-spacing:-.05em}.hero .eyebrow{color:var(--accent)}
.workspace-card{border-radius:18px;transition:border-color .2s ease,transform .2s ease}
.workspace-card:hover{transform:translateY(-3px)}.library{border-radius:18px;overflow:hidden}
.creator-arch{width:112px;opacity:.75}
.dlp-card{border-radius:20px}.dlp-card input,.dlp-row button{border-radius:10px}
@media(prefers-reduced-motion:reduce){.workspace-card{transition:none}.workspace-card:hover{transform:none}}
)CSS";
    out << "</style><script>"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << home_page_script_body() << beta_home_dock_script()
        << "</script></head><body class=\"layout-" << layout << "\">";

    const std::string brand = beta_home_brand_html();
    const std::string nav = beta_home_nav_html(acc, hist_cnt);
    const std::string note = beta_home_rail_note_html(acc, saved_sites_cnt, pal.fg);
    const std::string hero = beta_home_hero_html(layout);
    const std::string search = beta_home_search_html(cfg);
    const std::string body_tail = beta_home_workspace_html() + beta_home_library_html(bm, cfg) + beta_home_shortcuts_html();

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
            << beta_home_topline_html(cfg, acc, "SYS // Prowseir // Workspace") << hero << search << body_tail << beta_home_footer_html()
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
                                        const std::vector<HoreyeusExtension>* exts = nullptr) {
    {
        const std::string beta_home = cfg.beta.get(beta::kHome);
        if (beta_home != "classic") return build_beta_home_html(beta_home, bm, cfg, pm, acc, exts);
    }
    const auto pal = cfg.palette();
    const size_t saved_sites_cnt = pm ? pm->saved_sites().size() : 0;
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Workspace</title><style>:root{"
        << "--bg:" << pal.bg << ";--panel:" << pal.bar << ";--fg:" << pal.fg
        << ";--muted:" << pal.muted << ";--accent:" << pal.accent << ";--accent-fg:" << pal.accent_fg
        << ";--border:" << pal.border << ";--strong:" << pal.strong << ";--ok:" << pal.ok << ";--info:" << pal.info << ";}"
        << R"HOME(
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font-family:'DejaVu Sans',system-ui,sans-serif;line-height:1.5}
a{color:inherit;text-decoration:none}button,input{font:inherit}button,a,input{touch-action:manipulation}button{cursor:pointer}
:focus-visible{outline:2px solid var(--accent);outline-offset:4px}button{color:inherit}button:hover,a:hover{border-color:var(--accent)}
.shell{display:grid;grid-template-columns:214px minmax(0,1fr);max-width:1560px;min-height:100vh;margin:auto}
.rail{padding:32px 22px;border-right:1px solid var(--border);display:flex;flex-direction:column;gap:34px;background:var(--panel)}
.brand{display:flex;gap:11px;align-items:center;letter-spacing:2px;font-size:14px;font-weight:800}.brand img{width:38px;height:38px;background:transparent}.edition{display:block;font:10px monospace;letter-spacing:1.2px;color:var(--muted);margin-top:2px}
.eyebrow{font:11px monospace;letter-spacing:1.8px;text-transform:uppercase;color:var(--muted)}nav{display:grid;gap:7px}nav a{padding:11px 12px;font-size:13px;border:1px solid transparent}nav a[aria-current]{border-color:var(--border);background:var(--bg);color:var(--accent)}nav a:hover{background:var(--bg)}nav a span{display:inline-block;width:23px;font:12px monospace;color:var(--muted)}
.rail-note{margin-top:auto;padding-top:18px;border-top:1px solid var(--border);font-size:12px;color:var(--muted)}.rail-note strong{color:var(--fg);display:block;margin-bottom:6px}.status-dot{display:inline-block;width:6px;height:6px;background:var(--ok);margin-right:7px}.creator-arch{display:block;width:160px;height:auto;margin-top:17px}
main{min-width:0;padding:30px clamp(22px,4vw,64px)}.topline{display:flex;gap:14px;align-items:center;justify-content:space-between;border-bottom:1px solid var(--border);padding-bottom:18px}.theme-link{font:11px monospace;color:var(--muted);border:1px solid var(--border);padding:6px 10px}
.hero{padding:48px 0 30px;max-width:850px}.hero h1{font-size:clamp(34px,4.5vw,58px);font-weight:600;letter-spacing:-2px;line-height:1.1;margin:14px 0 18px}.hero h1 span{color:var(--accent)}.hero p{font-size:14px;color:var(--muted);max-width:570px;margin:0}
.search-panel{border:1px solid var(--strong);padding:9px;background:var(--panel)}.search-box{display:flex;gap:8px}.search-box input{min-width:0;flex:1;background:var(--bg);border:1px solid var(--border);color:var(--fg);padding:16px;font-size:15px}.go{padding:12px 24px;background:var(--accent);color:var(--accent-fg);border:1px solid var(--accent);font-weight:700}.engines{display:flex;flex-wrap:wrap;align-items:center;gap:6px;margin-top:9px}.engines>span{font:11px monospace;color:var(--muted);padding:4px 7px}.pill{background:transparent;border:1px solid transparent;padding:6px 8px;font-size:11px;color:var(--muted)}.pill.active{color:var(--accent);border-color:var(--border)}.search-hint{font:11px monospace;color:var(--muted);margin:10px 0 28px}
kbd{font:11px monospace;border:1px solid var(--border);padding:1px 5px;color:var(--fg)}.section-head{display:flex;align-items:center;justify-content:space-between;gap:12px;margin:28px 0 12px}.section-head h2{font-size:14px;margin:0;font-weight:600}.section-head a,.count{font:11px monospace;color:var(--muted)}
.workspace-grid{display:grid;grid-template-columns:1.3fr 1fr;gap:12px}.workspace-card{border:1px solid var(--border);background:var(--panel);padding:22px;display:block;min-width:0}.workspace-card .number{font:11px monospace;color:var(--accent)}.workspace-card h3{font-size:19px;letter-spacing:-.5px;margin:16px 0 8px}.workspace-card p{font-size:12px;color:var(--muted);margin:0;max-width:340px}.workspace-card .cta{display:block;margin-top:22px;font:11px monospace;color:var(--accent)}
.library{border:1px solid var(--border)}.library-tools{padding:12px;background:var(--panel);display:flex;gap:12px;align-items:center}.library-tools input{min-width:0;flex:1;background:var(--bg);color:var(--fg);border:1px solid var(--border);padding:10px 12px;font-size:12px}.bookmark-row{display:flex;align-items:center;gap:14px;padding:14px 16px;border-top:1px solid var(--border);min-width:0}.bookmark-row[hidden]{display:none}.bookmark-mark{font:11px monospace;color:var(--muted);width:22px;flex-shrink:0}.bookmark-copy{min-width:0;flex:1}.bookmark-title{font-size:13px;display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.bookmark-url{font:10px monospace;color:var(--muted);display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.arrow{color:var(--accent);font-size:17px}.empty{padding:23px 16px;color:var(--muted);font-size:12px}.empty[hidden]{display:none}
.shortcuts{margin:28px 0;display:flex;flex-wrap:wrap;gap:12px 20px;font-size:11px;color:var(--muted)}footer{border-top:1px solid var(--border);padding:20px 0 4px;font:10px monospace;color:var(--muted);display:flex;gap:12px;justify-content:space-between;flex-wrap:wrap}
.sr-only{position:absolute;width:1px;height:1px;padding:0;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}
@media(min-width:1500px){.shell{border-left:1px solid var(--border);border-right:1px solid var(--border)}}
@media(max-width:760px){.shell{grid-template-columns:1fr}.rail{padding:16px 20px;border-right:0;border-bottom:1px solid var(--border);gap:15px}.rail nav{display:flex;flex-wrap:wrap;gap:4px}.rail nav a{padding:6px 8px;font-size:11px}.rail nav a span,.rail-note{display:none}main{padding:20px}.hero{padding:30px 0 24px}.hero h1{letter-spacing:-1px}.workspace-grid{grid-template-columns:1fr}.workspace-card{padding:18px}.go{padding:12px 15px}.search-box input{padding:12px;font-size:13px}.search-hint{line-height:1.9}.topline{align-items:flex-start}}
body{background-image:radial-gradient(920px 440px at 78% 12%,color-mix(in srgb,var(--info) 22%,transparent),transparent 65%),radial-gradient(640px 320px at 14% 0%,color-mix(in srgb,var(--accent) 11%,transparent),transparent 60%)}
.hero{background:transparent}
.hero h1{font-weight:700;letter-spacing:-.05em}.hero .eyebrow{color:var(--accent)}
.workspace-card,.library,.search-panel{border-radius:18px;overflow:hidden}.workspace-card{transition:transform .2s ease,border-color .2s ease}.workspace-card:hover{transform:translateY(-3px)}
.search-box input,.go,.theme-link,nav a,.pill{border-radius:999px}.creator-arch{width:112px;opacity:.75}
.dlp-card{border-radius:20px}.dlp-card input,.dlp-row button{border-radius:10px}
@media(prefers-reduced-motion:reduce){.workspace-card{transition:none}.workspace-card:hover{transform:none}}
</style><script>
)HOME"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";";
    out << home_page_script_body() << R"HOME(</script></head><body><div class="shell"><aside class="rail"><a class="brand" href="horeyeus://home/" aria-label="Prowseir home">)HOME"
        << build_horeyeus_mark_svg(44)
        << R"HOME(<div>Prowseir<span class="edition">BASE &middot; FREE &middot; NO AI</span></div></a><nav aria-label="Workspace">
<a aria-current="page" href="horeyeus://home/"><span>01</span> Start page</a><a href="horeyeus://downloads/"><span>02</span> Downloads</a><a href="horeyeus://history/"><span>03</span> History ()HOME"
        << hist_cnt
        << R"HOME()</a><a href="horeyeus://bookmarks/"><span>04</span> Bookmarks</a><a href="horeyeus://notes/"><span>05</span> Notes &amp; mindmap</a><a href="horeyeus://account/"><span>06</span> )HOME"
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Project Account"))
        << R"HOME(</a><a href="horeyeus://extensions/"><span>07</span> Extensions</a><a href="horeyeus://settings/"><span>08</span> Settings</a>
</nav><div class="rail-note"><strong><i class="status-dot" aria-hidden="true"></i>100% Free &amp; Built-In Privacy.</strong>Choose what works for you in Settings. Saved sites ()HOME"
        << saved_sites_cnt << R"HOME().<a href="horeyeus://account/" style="display:block;margin-top:10px;font:11px monospace;color:var(--accent);">)HOME"
        << (acc.is_signed_in() ? ("Signed in as @" + html_escape(acc.username) + " &rarr;") : "Sign in to your account &rarr;")
        << R"HOME(</a>
)HOME"
        << build_creator_arch_svg(pal.fg)
        << "</div></aside><main><header class=\"topline\"><span class=\"eyebrow\">Prowseir &middot; Your Space</span>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;align-items:center;\">"
        << "<a class=\"theme-link\" href=\"horeyeus://account/\">"
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username) + " &middot; Karma " + std::to_string(acc.karma)) : "SIGN IN / ACCOUNT")
        << "</a>"
        << "<a class=\"theme-link\" href=\"horeyeus://settings/?tab=themes\">THEME / " << html_escape(cfg.theme_display_label()) << "</a>"
        << driftline_button_html() << "</div></header>"
        << R"HOME(<section class="hero" aria-labelledby="welcome"><span class="eyebrow">YOUR SPACE ON THE WEB</span><h1 id="welcome">The web looks<br><span>good on you.</span></h1><p>Find your favorite places, gather your ideas, and make every day a little more colorful.</p></section>
<section aria-label="Web search"><div class="search-panel"><form class="search-box" onsubmit="return goSearch();"><label class="sr-only" for="q">Search the web or enter a web address</label><input id="q" type="text" autocomplete="off" spellcheck="false" placeholder="Search or enter a web address"><button class="go" type="submit">Go &rarr;</button></form><div class="engines"><span>SEARCH WITH</span>
)HOME";
    for (const auto& [key, label] : std::vector<std::pair<std::string, std::string>>{
             {"ddg", "DuckDuckGo"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"},
             {"brave", "Brave"}, {"startpage", "Startpage"}}) {
        const bool active = cfg.search_engine == key || (key == "wikipedia" && cfg.search_engine == "wiki");
        out << "<button type=\"button\" class=\"pill" << (active ? " active" : "") << "\" data-eng=\"" << key
            << "\" aria-pressed=\"" << (active ? "true" : "false") << "\" onclick=\"setEngine('" << key << "')\">" << label << "</button>";
    }
    out << R"HOME(</div></div><p class="search-hint"><kbd>/</kbd> Focus search &nbsp; &middot; &nbsp; <kbd>?w</kbd> Wikipedia &nbsp; <kbd>?s</kbd> Scholar &nbsp; <kbd>?b</kbd> Brave &nbsp; <kbd>?sp</kbd> Startpage</p></section>
<div class="section-head"><h2>Make room for your ideas</h2><span class="count">BUILT IN</span></div><section class="workspace-grid" aria-label="Workspace tools"><a class="workspace-card" href="horeyeus://notes/"><span class="number">01 / THINK IT THROUGH</span><h3>Connect the dots.</h3><p>Notes, images, and red-string connections on an infinite canvas. Keep it local or export your board.</p><span class="cta">OPEN NOTES &amp; MINDMAP &rarr;</span></a><a class="workspace-card" href="horeyeus://extensions/"><span class="number">02 / MAKE IT YOURS</span><h3>Your browser, your tools.</h3><p>Manage your extensions and choose which websites they run on.</p><span class="cta">MANAGE EXTENSIONS &rarr;</span></a></section>
<div class="section-head"><h2>Saved for later</h2><a href="horeyeus://bookmarks/">Open library &rarr;</a></div><section class="library" aria-label="Saved bookmarks"><div class="library-tools"><label class="sr-only" for="bookmark-filter">Filter bookmarks by title or address</label><input id="bookmark-filter" type="search" placeholder="Find a bookmark by title or address" oninput="filterBookmarks()" onkeydown="if(event.key==='Escape'){this.value='';filterBookmarks();}"><span class="count" id="bookmark-count" role="status" aria-live="polite">)HOME"
        << bm.page_bookmarks().size() << " saved</span></div>";
    size_t index = 0;
    for (const auto& page : bm.page_bookmarks()) {
        // Bookmarks are user-supplied data: never turn executable schemes into links.
        const auto target = normalize_browser_input(page.url, cfg);
        out << "<a data-bookmark class=\"bookmark-row\" href=\"" << html_escape(target) << "\"><span class=\"bookmark-mark\">"
            << std::setw(2) << std::setfill('0') << ++index << "</span><span class=\"bookmark-copy\"><span class=\"bookmark-title\">"
            << html_escape(page.title.empty() ? page.url : page.title) << "</span><span class=\"bookmark-url\">" << html_escape(page.url)
            << "</span></span><span class=\"arrow\" aria-hidden=\"true\">&nearr;</span></a>";
    }
    out << "<p class=\"empty\" id=\"no-matches\"" << (index ? " hidden" : "") << ">"
        << (index ? "No matching bookmarks. Try another title or address." : "Your library starts here. Press Ctrl+D on a page to save your first bookmark.")
        << "</p></section><div class=\"shortcuts\" aria-label=\"Keyboard shortcuts\"><span><kbd>Ctrl+L</kbd> Address bar</span>"
        << "<span><kbd>Ctrl+D</kbd> Save page</span><span><kbd>Ctrl+F</kbd> Find in page</span>"
        << "<span><kbd>Ctrl+J</kbd> Downloads</span><span><kbd>Ctrl+H</kbd> History</span>"
        << "<span><kbd>Ctrl+M</kbd> Mute tab</span><a href=\"horeyeus://settings/\"><kbd>Ctrl+,</kbd> Settings &rarr;</a>";
    out << "</div><footer><span>Prowseir &middot; 100% FREE DESKTOP BROWSER &middot; NO BUILT-IN AI</span>"
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All Rights Reserved</span>"
        << "</footer></main></div>" << driftline_panel_html() << "</body></html>";
    return out.str();
}

inline std::string build_bookmarks_page_html(const BookmarkManager& bm, const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Prowseir // Bookmarks</title><style>:root{--bg:" << pal.bg << ";--panel:" << pal.bar
        << ";--fg:" << pal.fg << ";--muted:" << pal.muted << ";--accent:" << pal.accent << ";--border:" << pal.border << ";--danger:" << pal.danger << ";--info:" << pal.info << ";}"
        << R"LIBRARY(
*{box-sizing:border-box}body{background:var(--bg);background-image:radial-gradient(820px 380px at 85% 0%,color-mix(in srgb,var(--info) 18%,transparent),transparent 65%);color:var(--fg);font-family:'DejaVu Sans',system-ui,sans-serif;padding:30px 22px;margin:0;line-height:1.5}.wrap{max-width:1050px;margin:auto}a{color:inherit;text-decoration:none}button,input,select{font:inherit}:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
.top{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:20px;border-bottom:1px solid var(--border);padding-bottom:24px;margin-bottom:30px}.eyebrow{font:11px monospace;color:var(--accent);letter-spacing:1.5px}h1{font-size:clamp(28px,4vw,42px);letter-spacing:-1px;margin:10px 0}h2{font-size:15px;margin:0 0 16px}.sub{font-size:13px;color:var(--muted);margin:0}.top-actions{display:flex;gap:8px;flex-wrap:wrap}.btn{background:var(--panel);color:var(--fg);border:1px solid var(--border);padding:9px 15px;font:12px system-ui,sans-serif;font-weight:700;cursor:pointer;display:inline-block;border-radius:999px}.btn:hover{border-color:var(--accent);color:var(--accent)}.btn-del{color:var(--danger)}
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;padding:14px;background:var(--panel);border:1px solid var(--border);border-radius:16px;margin:0 0 20px}.tools label{font:11px monospace;color:var(--muted)}input,select{color:var(--fg);background:var(--bg);border:1px solid var(--border);padding:10px 12px;border-radius:10px;max-width:100%;min-width:0}input{flex:1;min-width:180px;font-size:13px}select{font-size:12px}.item{border:1px solid var(--border);border-radius:16px;padding:18px;margin-bottom:10px;background:var(--panel)}.item[hidden]{display:none}.row{display:flex;justify-content:space-between;align-items:center;gap:14px}.copy{min-width:0}.link{font-weight:600;overflow-wrap:anywhere;font-size:14px}.link:hover{color:var(--accent)}.url{font:11px monospace;color:var(--muted);overflow-wrap:anywhere;margin:6px 0}.meta{font:10px monospace;color:var(--muted)}.empty{padding:30px 20px;border:1px dashed var(--border);border-radius:16px;color:var(--muted);font-size:13px}.empty[hidden]{display:none}footer{margin-top:35px;border-top:1px solid var(--border);padding-top:18px;display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:15px;color:var(--muted);font:10px monospace}.creator-arch{width:136px;height:auto;opacity:.75}.sr-only{position:absolute;width:1px;height:1px;padding:0;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}@media(max-width:500px){body{padding:20px 16px}.tools{align-items:stretch}.tools input{flex-basis:100%}.item{padding:14px}.row{align-items:flex-start}.btn-del{padding:8px}}
</style><script>
)LIBRARY"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << R"LIBRARY(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function updateLibrary(){const q=document.getElementById('library-search').value.trim().toLocaleLowerCase();const mode=document.getElementById('library-sort').value;const rows=Array.from(document.querySelectorAll('[data-saved-page]'));rows.sort((a,b)=>mode==='title'?a.querySelector('.link').textContent.localeCompare(b.querySelector('.link').textContent):mode==='address'?a.querySelector('.url').textContent.localeCompare(b.querySelector('.url').textContent):Number(a.dataset.order)-Number(b.dataset.order));let shown=0;const list=document.getElementById('saved-pages');rows.forEach(row=>{list.appendChild(row);row.hidden=!row.querySelector('.copy').textContent.toLocaleLowerCase().includes(q);if(!row.hidden)shown++;});document.getElementById('library-status').textContent=shown+' of '+rows.length+' bookmarks';document.getElementById('library-empty').hidden=shown!==0;}
</script></head><body><main class="wrap"><header class="top"><div><span class="eyebrow">YOUR LOCAL LIBRARY</span><h1>SAVED BOOKMARKS</h1><p class="sub">The pages you want to come back to. Search by title or web address.</p></div><div class="top-actions"><a class="btn" href="horeyeus://home/">&larr; START PAGE</a><button class="btn" onclick="post('bm_export')">EXPORT .TXT</button></div></header>
<section aria-label="Find and sort bookmarks"><div class="tools"><label class="sr-only" for="library-search">Search saved bookmarks</label><input id="library-search" type="search" autocomplete="off" placeholder="Search titles and addresses" oninput="updateLibrary()" onkeydown="if(event.key==='Escape'){this.value='';updateLibrary();}"><label for="library-sort">SORT BY</label><select id="library-sort" onchange="updateLibrary()"><option value="saved">Saved order</option><option value="title">Title A&ndash;Z</option><option value="address">Web address</option></select></div><p class="sub" id="library-status" role="status" aria-live="polite">)LIBRARY"
        << bm.page_bookmarks().size() << " bookmarks</p></section><section id=\"saved-pages\" aria-label=\"Saved pages\" style=\"margin-top:16px\">";
    size_t order = 0;
    for (const auto& page : bm.page_bookmarks()) {
        out << "<article class=\"item\" data-saved-page data-order=\"" << order++ << "\"><div class=\"row\"><div class=\"copy\">"
            << "<a class=\"link\" href=\"" << html_escape(normalize_browser_input(page.url, cfg)) << "\">"
            << html_escape(page.title.empty() ? page.url : page.title) << "</a><p class=\"url\">" << html_escape(page.url)
            << "</p><span class=\"meta\">Saved " << html_escape(page.added_at) << "</span></div>"
            << "<button class=\"btn btn-del\" aria-label=\"Remove bookmark: " << html_escape(page.title.empty() ? page.url : page.title)
            << "\" onclick=\"post('bm_del_page:' + decodeURIComponent('" << html_escape(url_encode(page.url)) << "'))\">REMOVE</button></div></article>";
    }
    out << "</section><p class=\"empty\" id=\"library-empty\"" << (order ? " hidden" : "") << ">"
        << (order ? "No bookmarks match your search. Try a different title or address." : "No bookmarks yet. Press Ctrl+D or click the bookmark button while viewing a page to save it here.")
        << "</p><footer>" << build_creator_arch_svg(pal.fg)
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All Rights Reserved</span></footer></main></body></html>";
    return out.str();
}


inline const char* beta_settings_css() {
    return R"CSS(
.bt-intro{margin:0 0 14px}
.bt-presets{display:grid;grid-template-columns:repeat(auto-fill,minmax(250px,1fr));gap:12px}
.bt-card{border:1px solid var(--bt-border);background:var(--bt-bg);padding:14px;display:flex;flex-direction:column;gap:10px;border-radius:4px}
.bt-card.active{border-color:var(--bt-accent);border-width:2px;padding:13px}
.bt-card h3{margin:0;font-size:14px}.bt-card p{margin:0;font-size:12px;flex:1}
.bt-sw{display:flex;height:16px;border:1px solid var(--bt-border)}.bt-sw i{flex:1}
.bt-badge{font-size:11px;font-weight:bold;letter-spacing:1px;text-transform:uppercase}
.bt-group{padding:12px 0;border-bottom:1px solid var(--bt-border)}.bt-group:last-child{border-bottom:0}
.bt-group fieldset{border:0;margin:0;padding:0;min-width:0}.bt-group legend{padding:0;font-weight:bold;margin-bottom:8px}
.bt-seg{display:flex;flex-wrap:wrap;gap:6px}
.bt-seg label{display:flex;flex-direction:column;gap:2px;border:1px solid var(--bt-border);padding:7px 11px;cursor:pointer;min-width:120px;flex:1 1 150px;max-width:260px;position:relative;border-radius:4px}
.bt-seg label:hover{border-color:var(--bt-accent)}
.bt-seg input{position:absolute;opacity:0;pointer-events:none}
.bt-seg label:has(input:checked){border-color:var(--bt-accent);background:var(--bt-accent);color:var(--bt-accent-fg)}
.bt-seg label:has(input:checked) .muted{color:inherit}
.bt-seg label:has(input:focus-visible){outline:2px solid var(--bt-accent);outline-offset:2px}
.bt-seg b{font-size:12px}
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

inline std::string build_beta_settings_pane_html(const UserConfig& cfg, bool active) {
    const ThemePalette pal = cfg.palette();
    std::ostringstream o;
    o << "<div id=\"pane-beta\" class=\"pane" << (active ? " active" : "") << "\" style=\"--bt-border:" << pal.border << ";--bt-bg:" << pal.bg
      << ";--bt-accent:" << pal.accent << ";--bt-accent-fg:" << pal.accent_fg << "\">"
      << "<div class=\"card\"><h2>Developer beta</h2><p class=\"muted bt-intro\">A dev-only playground (HOREYEUS_DEV=1): try whole-browser layouts here before they are adopted into the default UI. "
      << "Pick a preset, or mix every option by hand. Classic restores today&rsquo;s layout.</p>"
      << "<div class=\"bt-presets\" role=\"group\" aria-label=\"Layout presets\">";
    for (const auto& p : beta::presets()) {
        const bool is_active = cfg.beta.preset == p.id;
        o << "<div class=\"bt-card" << (is_active ? " active" : "") << "\"><h3>" << html_escape(p.name) << "</h3><div class=\"bt-sw\" aria-hidden=\"true\">";
        for (const auto& c : beta_theme_swatches(p.theme_code, pal)) o << "<i style=\"background:" << c << "\"></i>";
        o << "</div><p class=\"muted\">" << html_escape(p.blurb) << "</p>";
        if (is_active) o << "<span class=\"bt-badge\">Active</span>";
        o << "<button type=\"button\" class=\"btn" << (is_active ? "" : " btn-accent") << "\" onclick=\"betaPreset('" << p.id << "')\""
          << (is_active ? " aria-pressed=\"true\"" : "") << ">" << (is_active ? "APPLIED" : "APPLY") << "</button></div>";
    }
    o << "</div>";
    if (cfg.beta.preset == "custom") o << "<p class=\"bt-badge\" style=\"margin:14px 0 0\">Current: Custom mix</p>";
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
    o << "</div></div>";
    return o.str();
}

inline std::string build_reskins_settings_pane_html(const UserConfig& cfg, bool active) {
    const ThemePalette pal = cfg.palette();
    const std::string use = cfg.beta.active() ? cfg.beta.preset : std::string("classic");
    std::ostringstream o;
    o << "<div id=\"pane-reskins\" class=\"pane" << (active ? " active" : "") << "\" style=\"--bt-border:" << pal.border << ";--bt-bg:" << pal.bg << ";--bt-accent:" << pal.accent << ";--bt-accent-fg:" << pal.accent_fg << "\">"
      << "<div class=\"card\"><h2>Reskins</h2><p class=\"muted bt-intro\">Each reskin is a complete look: colours, tab style and placement, toolbar and start page. Switch between the ones you installed.</p>"
#if defined(__APPLE__) || defined(_WIN32)
      << "<p class=\"muted bt-intro\">Tab and toolbar arrangements are Linux-only for now; colours, start page and extension looks apply everywhere.</p>"
#endif
      << "<div class=\"bt-presets\" role=\"group\" aria-label=\"Installed reskins\">";
    for (const auto& p : beta::presets()) {
        const std::string id = p.id;
        if (!cfg.beta.is_installed(id)) continue;
        const bool is_use = id == use;
        const std::string name = html_escape(reskin_display_name(id));
        o << "<div class=\"bt-card" << (is_use ? " active" : "") << "\"><h3>" << name << "</h3>" << reskin_preview_html(p) << reskin_strip_html(p)
          << "<p class=\"muted\">" << html_escape(reskin_display_blurb(p)) << "</p>";
        if (is_use) o << "<span class=\"bt-badge\">In use</span>";
        o << "<button type=\"button\" class=\"btn" << (is_use ? "" : " btn-accent") << "\" data-reskin-use=\"" << id << "\"" << (is_use ? " disabled aria-pressed=\"true\"" : "")
          << ">" << (is_use ? "IN USE" : "USE") << "<span class=\"sr-only\"> " << name << "</span></button></div>";
    }
    o << "</div><div class=\"row\" style=\"margin-top:12px\"><div><b>Installed reskins</b><div class=\"muted\">" << cfg.beta.installed.size() << " of " << beta::presets().size()
      << " installed. Original is always included.</div></div><a class=\"btn\" href=\"horeyeus://reskins/\">CHOOSE INSTALLED RESKINS</a></div>"
      << "<div class=\"row\"><div><b>Anonymous vote</b><div class=\"muted\">";
    if (cfg.beta.voted.empty()) o << "You have not voted. Voting is optional and sends nothing unless you confirm it.";
    else o << "Your last vote: " << html_escape(reskin_display_name(reskin_last_favourite(cfg))) << ".";
    o << "</div></div><a class=\"btn\" href=\"horeyeus://reskins/#vote\">VOTE</a></div></div></div>";
    return o.str();
}

inline std::string build_settings_page_html(const UserConfig& cfg,
                                            const ExtensionsManager& exts,
                                            const std::string& initial_tab = "general",
                                            const PrivacyManager* pm = nullptr,
                                            const AccountSession& acc = AccountSession(),
                                            bool builtin_passwords = false) {  // platforms with a vault
    ThemePalette pal = cfg.palette();
    int zoom_pct = static_cast<int>(std::round(cfg.default_zoom * 100.0));
    std::string cfg_export_text = cfg.export_config_text();
    std::string active_tab = initial_tab;
    if (active_tab != "general" && active_tab != "privacy" && active_tab != "account" &&
        active_tab != "themes" && active_tab != "extensions" && active_tab != "advanced" && active_tab != "reskins" &&
        !(active_tab == "beta" && beta::dev_enabled())) {
        active_tab = "general";
    }

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>Prowseir // Settings, Privacy, Account &amp; Extensions</title><style>"
        << "*{box-sizing:border-box;}"
        << "body{margin:0;background:" << pal.bg << ";color:" << pal.fg
        << ";font-family:'JetBrains Mono','DejaVu Sans Mono',monospace;padding:24px 22px;line-height:1.5;}"
        << ".wrap{max-width:1040px;margin:0 auto;}"
        << ".top{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:12px;"
        << "border-bottom:3px solid " << pal.strong << ";padding-bottom:12px;margin-bottom:16px;}"
        << "h1{margin:0;font-size:22px;letter-spacing:2px;}"
        << ".tabs{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:18px;border-bottom:2px solid " << pal.border << ";padding-bottom:10px;}"
        << ".tab-btn{background:" << pal.bar << ";color:" << pal.fg << ";border:1px solid " << pal.border
        << ";padding:8px 16px;font-family:inherit;font-size:13px;font-weight:bold;cursor:pointer;}"
        << ".tab-btn.active,.tab-btn:hover{background:" << pal.accent << ";color:" << pal.accent_fg << ";border-color:" << pal.accent << ";}"
        << ".pane{display:none;} .pane.active{display:block;}"
        << ".card{background:" << pal.bar << ";border:1px solid " << pal.border << ";border-top:3px solid " << pal.strong
        << ";padding:16px;margin-bottom:16px;}"
        << ".card h2{margin:0 0 10px;font-size:14px;color:" << pal.accent << ";text-transform:uppercase;letter-spacing:1.2px;}"
        << ".row{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap;"
        << "padding:10px 0;border-bottom:1px solid " << pal.border << ";}"
        << ".row:last-child{border-bottom:none;}"
        << ".muted{color:" << pal.muted << ";font-size:12px;}"
        << ".btn{background:" << pal.bg << ";color:" << pal.fg << ";border:1px solid " << pal.strong
        << ";padding:6px 12px;font-family:inherit;font-size:12px;font-weight:bold;cursor:pointer;text-decoration:none;display:inline-block;}"
        << ".btn:hover{background:" << pal.strong << ";color:" << pal.bg << ";}"
        << ".btn-ok{border-color:" << pal.ok << ";color:" << pal.ok << ";}"
        << ".btn-ok:hover,.btn-ok.on{background:" << pal.ok << ";color:#000;}"
        << ".btn-accent{background:" << pal.accent << ";color:" << pal.accent_fg << ";border-color:" << pal.accent << ";}"
        << ".btn-del{border-color:" << pal.danger << ";color:" << pal.danger << ";}"
        << ".btn-del:hover{background:" << pal.danger << ";color:#fff;}"
        << "input[type=text],select,textarea{width:100%;background:" << pal.bg << ";color:" << pal.fg
        << ";border:1px solid " << pal.border << ";padding:8px 10px;font-family:inherit;font-size:12px;}"
        << "textarea{min-height:92px;resize:vertical;}"
        << ".theme-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(220px,1fr));gap:12px;}"
        << ".theme-card{border:2px solid " << pal.border << ";padding:12px;background:" << pal.bg << ";cursor:pointer;}"
        << ".theme-card.active{border-color:" << pal.accent << ";}"
        << ".swatch-row{display:flex;gap:4px;margin:8px 0;}"
        << ".swatch{height:14px;flex:1;border:1px solid rgba(255,255,255,0.2);}"
        << ".ext-item{border:1px solid " << pal.border << ";background:" << pal.bg << ";padding:12px;margin-bottom:10px;}"
        << ".badge{display:inline-block;padding:2px 7px;border:1px solid " << pal.border << ";font-size:11px;font-weight:bold;}"
        << ".badge-ok{border-color:" << pal.ok << ";color:" << pal.ok << ";}"
        << ".badge-acc{border-color:" << pal.accent << ";color:" << pal.accent << ";}"
        << ".grid-2{display:grid;grid-template-columns:1fr 1fr;gap:10px;}"
        << beta_settings_css() << reskin_preview_css()
        << ".bt-card .rp{height:150px}.sr-only{position:absolute;width:1px;height:1px;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}.rk-sw{display:flex;height:14px;border:1px solid " << pal.border << "}.rk-sw i{flex:1}"
        << ".btn:disabled{cursor:default;opacity:.7}.tab-btn:focus-visible,.btn:focus-visible{outline:2px solid " << pal.accent << ";outline-offset:2px}"
        << "body{font-family:system-ui,'DejaVu Sans',sans-serif;background-image:radial-gradient(880px 420px at 85% 0%,color-mix(in srgb," << pal.info << " 18%,transparent),transparent 65%)}"
        << ".top{border-bottom-width:1px;padding-bottom:20px;margin-bottom:24px}"
        << ".top .creator-arch{width:118px;height:auto;opacity:.75}"
        << "h1{font-size:30px;letter-spacing:-1px}.card{border-top-width:1px;border-radius:18px;padding:24px}.card h2{text-transform:none;letter-spacing:0;font-size:18px}"
        << "details.card>summary{cursor:pointer;font-weight:700;color:" << pal.accent << ";font-size:16px}"
        << ".btn,.tab-btn{border-radius:999px;padding:9px 16px}input[type=text],select,textarea,.theme-card,.ext-item,.bt-card{border-radius:12px}"
        << "</style><script>"
        << "const BRIDGE_PREFIX = " << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "const EXT_LIST = " << exts.export_all_json() << ";"
        << "const ACTIVE_THEME_SHARE = " << ExtensionsManager::js_string_literal(cfg.export_theme_share_code()) << ";"
        << "const ACTIVE_PTHEME_TEXT = " << ExtensionsManager::js_string_literal(cfg.export_ptheme_text()) << ";"
        << "const STORE_URL = " << ExtensionsManager::js_string_literal(cfg.extensions_store_url) << ";"
        << "function copyThemeCode(code,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText){navigator.clipboard.writeText(code);}else{const t=document.createElement('textarea');t.value=code;document.body.appendChild(t);t.select();document.execCommand('copy');t.remove();}if(btn){const o=btn.textContent;btn.textContent='COPIED!';setTimeout(()=>{btn.textContent=o;},1400);}}catch(_){}}"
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
        << "function showTab(name){"
        << "  document.querySelectorAll('.pane').forEach(p=>p.classList.toggle('active',p.id==='pane-'+name));"
        << "  document.querySelectorAll('.tab-btn').forEach(b=>b.classList.toggle('active',b.dataset.tab===name));"
        << "}"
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
        << "</script></head><body><div class=\"wrap\">"
        << "<div class=\"top\"><div style=\"display:flex;align-items:center;gap:14px;\">" << build_horeyeus_mark_svg(56)
        << "<div><h1>Settings</h1>"
        << "<div class=\"muted\">Make Prowseir feel right for you.</div></div></div>"
        << "<div style=\"display:flex;align-items:center;gap:10px;flex-wrap:wrap;\">"
        << build_creator_arch_svg(pal.fg)
        << "<a class=\"btn\" href=\"horeyeus://downloads/\">&#8595; DOWNLOADS</a>"
        << "<a class=\"btn\" href=\"horeyeus://history/\">HISTORY</a>"
        << "<a class=\"btn\" href=\"https://horeyeus.com/#docs\">DOCS</a>"
        << "<a class=\"btn\" href=\"horeyeus://home/\">&#8962; HOME</a>"
        << "</div></div>"
        << "<div class=\"tabs\">"
        << "<button class=\"tab-btn" << (active_tab == "general" ? " active" : "") << "\" data-tab=\"general\" onclick=\"showTab('general')\">GENERAL</button>"
        << "<button class=\"tab-btn" << (active_tab == "privacy" ? " active" : "") << "\" data-tab=\"privacy\" onclick=\"showTab('privacy')\">PRIVACY</button>"
        << "<button class=\"tab-btn" << (active_tab == "account" ? " active" : "") << "\" data-tab=\"account\" onclick=\"showTab('account')\">ACCOUNT"
        << (acc.is_signed_in() ? (" (@" + html_escape(acc.username) + ")") : "") << "</button>"
        << "<button class=\"tab-btn" << (active_tab == "themes" ? " active" : "") << "\" data-tab=\"themes\" onclick=\"showTab('themes')\">THEMES (7)</button>"
        << "<button class=\"tab-btn" << (active_tab == "extensions" ? " active" : "") << "\" data-tab=\"extensions\" onclick=\"showTab('extensions')\">EXTENSIONS (" << exts.all().size() + (builtin_passwords ? 1 : 0) << ")</button>"
        << "<button class=\"tab-btn" << (active_tab == "reskins" ? " active" : "") << "\" data-tab=\"reskins\" onclick=\"showTab('reskins')\">RESKINS</button>"
        << "<button class=\"tab-btn" << (active_tab == "shortcuts" ? " active" : "") << "\" data-tab=\"shortcuts\" onclick=\"showTab('shortcuts')\">SHORTCUTS</button>"
        << "<button class=\"tab-btn" << (active_tab == "advanced" ? " active" : "") << "\" data-tab=\"advanced\" onclick=\"showTab('advanced')\">ADVANCED</button>"
        << (beta::dev_enabled() ? std::string("<button class=\"tab-btn") + (active_tab == "beta" ? " active" : "") + "\" data-tab=\"beta\" onclick=\"showTab('beta')\">DEVELOPER BETA</button>" : std::string())
        << "</div>";

    // === PANE 1: GENERAL & MEDIA ===
    out << "<div id=\"pane-general\" class=\"pane" << (active_tab == "general" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Browser preferences</h2>"
        << "<div class=\"row\"><div><strong>Default Search Engine</strong><div class=\"muted\">Used by the address bar and Home page search box</div></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">";
    for (const auto& [ek, el] : std::vector<std::pair<std::string, std::string>>{
             {"ddg", "DuckDuckGo"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"},
             {"brave", "Brave"}, {"startpage", "Startpage"}}) {
        out << "<button class=\"btn" << (cfg.search_engine == ek ? " btn-accent" : "")
            << "\" onclick=\"post('cfg_engine:" << ek << "');setTimeout(()=>location.reload(),120);\">" << el << "</button>";
    }
    out << "</div></div>"
        << "<div class=\"row\"><div><strong>Allow Pop-up Windows</strong><div class=\"muted\">Allow websites (window.open / target=_blank popups) to open native popup windows</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.allow_popups ? " on" : "")
        << "\" onclick=\"post('cfg_popups:" << (cfg.allow_popups ? "0" : "1") << "')\">"
        << (cfg.allow_popups ? "POP-UPS: ALLOWED (ON)" : "POP-UPS: BLOCKED (OFF)") << "</button></div>"
        << "<div class=\"row\"><div><strong>Split-Screen Tabs</strong><div class=\"muted\">View two browser tabs side-by-side inside the workspace (shortcut: Ctrl+\\)</div></div>"
        << "<button class=\"btn btn-accent\" onclick=\"post('split_toggle')\">TOGGLE SPLIT-SCREEN</button></div>"
        << "<div class=\"row\"><div><strong>Downloads &amp; History Managers</strong><div class=\"muted\">Inspect saved files or browse/clear session history anytime</div></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<a class=\"btn btn-ok\" href=\"horeyeus://downloads/\">OPEN DOWNLOADS (Ctrl+J)</a>"
        << "<a class=\"btn\" href=\"horeyeus://history/\">OPEN HISTORY (Ctrl+H)</a>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('share_url')\">SHARE CURRENT URL</button>"
        << "</div></div>"
        << "<div class=\"row\"><div><strong>GPU Hardware Acceleration</strong><div class=\"muted\">Force always-on WebKit GPU compositing &amp; DMA-BUF renderer across every page (applies to new tabs &amp; next launch)</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.hardware_acceleration ? " on" : "")
        << "\" onclick=\"post('cfg_hardware:" << (cfg.hardware_acceleration ? "0" : "1") << "')\">"
        << (cfg.hardware_acceleration ? "HARDWARE ACCEL: ON" : "HARDWARE ACCEL: OFF (DEFAULT)") << "</button></div>"
        << "<div class=\"row\"><div><strong>Auto Full-Screen Videos</strong><div class=\"muted\">OFF by default so videos play inline cleanly and never auto-fullscreen. Toggle ON only if you want playing videos to expand automatically.</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.auto_fullscreen_videos ? " on" : "")
        << "\" onclick=\"post('cfg_autofs:" << (cfg.auto_fullscreen_videos ? "0" : "1") << "')\">"
        << (cfg.auto_fullscreen_videos ? "AUTO FULL-SCREEN VIDEOS: ON" : "AUTO FULL-SCREEN VIDEOS: OFF (DEFAULT)") << "</button></div>"
        << "<div class=\"row\"><div><strong>Smooth Media Playback &amp; Video Acceleration</strong><div class=\"muted\">Enables on-demand GPU video compositing, MediaSource (MSE), MediaCapabilities, WebAudio, WebGL, accelerated 2D canvas &amp; smooth scrolling</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.smooth_media_playback ? " on" : "")
        << "\" onclick=\"post('cfg_smooth_media:" << (cfg.smooth_media_playback ? "0" : "1") << "')\">"
        << (cfg.smooth_media_playback ? "SMOOTH MEDIA PLAYBACK: ON" : "SMOOTH MEDIA PLAYBACK: OFF") << "</button></div>"
        << "<div class=\"row\"><div><strong>Auto-Updating Launcher</strong><div class=\"muted\">Automatically verify SHA-256 and update Prowseir when launched via the desktop launcher</div></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<button class=\"btn btn-ok" << (cfg.auto_update_enabled ? " on" : "")
        << "\" onclick=\"post('cfg_auto_update:" << (cfg.auto_update_enabled ? "0" : "1") << "')\">"
        << (cfg.auto_update_enabled ? "AUTO-UPDATE: ON" : "AUTO-UPDATE: OFF") << "</button>"
        << "<button class=\"btn\" onclick=\"post('check_updates')\">CHECK FOR UPDATES NOW</button>"
        << "</div></div>"
        << "<div class=\"row\"><div><strong>Web Inspector / DevTools</strong><div class=\"muted\">Inspect DOM, network, and console on the active tab (shortcut: F12 or Ctrl+Shift+I)</div></div>"
        << "<button class=\"btn btn-accent\" onclick=\"post('devtools')\">OPEN DEVTOOLS (F12)</button></div>"
        << "<div class=\"row\"><div><strong>Default Page Zoom (" << zoom_pct << "%)</strong><div class=\"muted\">Applied to new tabs</div></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">";
    for (int z : {80, 90, 100, 110, 125, 150}) {
        out << "<button class=\"btn" << (zoom_pct == z ? " btn-accent" : "")
            << "\" onclick=\"post('cfg_zoom:" << z << "')\">" << z << "%</button>";
    }
    out << "</div></div>"
        << "<div class=\"row\"><div style=\"flex:1;min-width:240px;\"><strong>Homepage URL</strong>"
        << "<input id=\"cfg-home\" type=\"text\" value=\"" << html_escape(cfg.homepage) << "\" style=\"margin-top:6px;\"></div>"
        << "<button class=\"btn\" onclick=\"post('cfg_homepage:'+document.getElementById('cfg-home').value)\">SAVE HOMEPAGE</button></div>"
        << "<div class=\"row\"><div style=\"flex:1;min-width:240px;\"><strong>Extensions Store URL</strong>"
        << "<input id=\"cfg-store-url\" type=\"text\" value=\"" << html_escape(cfg.extensions_store_url) << "\" style=\"margin-top:6px;\"></div>"
        << "<button class=\"btn\" onclick=\"post('cfg_store_url:'+document.getElementById('cfg-store-url').value)\">SAVE STORE URL</button></div>"
        << "<div class=\"row\"><div style=\"flex:1;min-width:240px;\"><strong>Community Forum URL</strong>"
        << "<input id=\"cfg-forum-url\" type=\"text\" value=\"" << html_escape(cfg.forum_url) << "\" style=\"margin-top:6px;\"></div>"
        << "<button class=\"btn\" onclick=\"post('cfg_forum_url:'+document.getElementById('cfg-forum-url').value)\">SAVE FORUM URL</button></div>"
        << "</div></div>";

    // === PANE 2: PRIVACY & SITE DATA ===
    out << "<div id=\"pane-privacy\" class=\"pane" << (active_tab == "privacy" ? " active" : "") << "\">"
        << build_saved_sites_settings_section(pm)
        << "<div class=\"card\"><h2>Privacy controls (off by default)</h2>"
        << "<div class=\"row\"><div><strong>Privacy Controls</strong><div class=\"muted\">1-click Tab Isolation ([ISO]), Tor Routing ([TOR]) &amp; JS Blocker ([JS])</div></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<button class=\"btn btn-ok" << (cfg.isolate_tabs ? " on" : "") << "\" onclick=\"post('priv_isolate_toggle');setTimeout(()=>location.reload(),150);\">ISOLATE TABS: " << (cfg.isolate_tabs ? "ON" : "OFF") << "</button>"
        << "<button class=\"btn btn-ok" << (cfg.tor_whole_browser ? " on" : "") << "\" onclick=\"post('priv_tor_browser_toggle');setTimeout(()=>location.reload(),150);\">TOR BROWSER: " << (cfg.tor_whole_browser ? "ON" : "OFF") << "</button>"
        << "<button class=\"btn btn-del\" onclick=\"post('priv_js_toggle');setTimeout(()=>location.reload(),150);\">JS BLOCKER: " << (cfg.js_blocker_enabled ? "BLOCKING" : "OFF") << "</button>"
        << "</div></div>"
        << "<div class=\"row\"><div><strong>Strict 3rd-Party Tracker Blocking on Start</strong><div class=\"muted\">Automatically enable ITP &amp; no-3P cookies on browser launch</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.strict_tracker_block_on_start ? " on" : "")
        << "\" onclick=\"post('cfg_strict_trk:" << (cfg.strict_tracker_block_on_start ? "0" : "1") << "')\">"
        << (cfg.strict_tracker_block_on_start ? "STRICT BLOCK: ON" : "STRICT BLOCK: OFF") << "</button></div>"
        << "<div class=\"row\"><div><strong>Strip URL Tracking Parameters</strong><div class=\"muted\">Automatically strip utm_*, fbclid, gclid, msclkid, igshid, yclid, and mc_* query tags on navigation</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.strip_tracking_params ? " on" : "")
        << "\" onclick=\"post('cfg_cleantrack:" << (cfg.strip_tracking_params ? "0" : "1") << "')\">"
        << (cfg.strip_tracking_params ? "STRIP TRACKING PARAMS: ON" : "STRIP TRACKING PARAMS: OFF (DEFAULT)") << "</button></div>"
        << "<div class=\"row\"><div style=\"flex:1;min-width:220px;\"><strong>Tor SOCKS5 Port (" << cfg.tor_socks_port << ")</strong><div class=\"muted\">9050 = System Tor daemon &middot; 9150 = Tor Browser</div>"
        << "<input id=\"cfg-tor-port\" type=\"text\" value=\"" << cfg.tor_socks_port << "\" style=\"margin-top:6px;max-width:160px;\"></div>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<button class=\"btn" << (cfg.tor_socks_port == 9050 ? " btn-accent" : "") << "\" onclick=\"post('cfg_tor_port:9050')\">9050</button>"
        << "<button class=\"btn" << (cfg.tor_socks_port == 9150 ? " btn-accent" : "") << "\" onclick=\"post('cfg_tor_port:9150')\">9150</button>"
        << "<button class=\"btn\" onclick=\"post('cfg_tor_port:'+document.getElementById('cfg-tor-port').value)\">SAVE PORT</button>"
        << "</div></div>"
        << "<div class=\"row\"><div><strong>Window Scale (" << static_cast<int>(std::round(cfg.ui_scale * 100.0)) << "%)</strong><div class=\"muted\">UI &amp; viewport scale (75%&ndash;200%)</div></div><div style=\"display:flex;gap:6px;flex-wrap:wrap;\">";
    for (int spct : {75, 85, 100, 125, 150, 175, 200}) {
        out << "<button class=\"btn" << (static_cast<int>(std::round(cfg.ui_scale * 100.0)) == spct ? " btn-accent" : "") << "\" onclick=\"post('priv_scale:" << spct << "')\">" << spct << "%</button>";
    }
    out << "</div></div></div>";
    {
        // Site modes: how typed links to each site open (isolated / Tor / standard).
        site_modes::Rules rules;
        rules.load(UserConfig::data_root_dir());
        out << "<div class=\"card\" id=\"site-modes\"><h2>Site modes</h2>"
            << "<div class=\"muted\" style=\"margin-bottom:10px;\">When you type a link, a site with a mode opens that way automatically. "
            << "Sites you have never visited can ask first (isolated, Tor or standard).</div>"
            << "<div class=\"row\"><div><strong>Ask for new sites</strong><div class=\"muted\">Only for typed links to sites you have never visited</div></div>"
            << "<button class=\"btn" << (rules.ask ? " btn-accent" : "") << "\" onclick=\"post('site_ask:" << (rules.ask ? "0" : "1") << "')\">"
            << (rules.ask ? "ON" : "OFF") << "</button></div>";
        if (rules.sites.empty()) out << "<div class=\"muted\" style=\"margin:8px 0\">No site modes yet.</div>";
        for (const auto& [host, mode] : rules.sites) {
            out << "<div class=\"row\"><div><strong>" << html_escape(host) << "</strong><div class=\"muted\">"
                << html_escape(site_modes::mode_label(mode)) << " (also covers its subdomains)</div></div><div>";
            for (const auto& [m, lbl] : {std::pair<const char*, const char*>{"iso", "Isolated"}, {"tor", "Tor"}, {"std", "Standard"}}) {
                out << "<button class=\"btn" << (mode == m ? " btn-accent" : "") << "\" onclick=\"post('site_mode_set:" << html_escape(host) << "=" << m << "')\">"
                    << lbl << "</button> ";
            }
            out << "<button class=\"btn btn-del\" onclick=\"post('site_mode_del:" << html_escape(host) << "')\">Remove</button></div></div>";
        }
        out << "<div class=\"row\"><div><strong>Add a site</strong><div class=\"muted\">e.g. example.com</div></div><div>"
            << "<input id=\"sm-host\" type=\"text\" placeholder=\"example.com\" style=\"max-width:220px\"> "
            << "<select id=\"sm-mode\"><option value=\"iso\">Isolated</option><option value=\"tor\">Tor</option><option value=\"std\">Standard</option></select> "
            << "<button class=\"btn\" onclick=\"var h=document.getElementById('sm-host').value.trim().replace(/^https?:\\/\\//,'').split('/')[0];"
            << "if(h)post('site_mode_set:'+h+'='+document.getElementById('sm-mode').value)\">Add</button></div></div></div>";
    }
    out << "</div>";

    // === PANE 3: ACCOUNT (UNIFIED FORUM & PROJECT ACCOUNT) ===
    out << "<div id=\"pane-account\" class=\"pane" << (active_tab == "account" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Unified Prowseir Project &amp; Forum Account</h2>";
    if (acc.is_signed_in()) {
        out << "<div class=\"row\"><div><strong>Signed in as @" << html_escape(acc.username) << "</strong> "
            << "<span class=\"badge badge-ok\">ACTIVE SESSION</span> "
            << "<span class=\"badge badge-acc\">Karma: " << acc.karma << "</span>"
            << "<div class=\"muted\" style=\"margin-top:6px;\">Your account stays signed in across this Browser, the Website, Extensions Market, and Community Forum.</div></div>"
            << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
            << "<a class=\"btn btn-accent\" href=\"horeyeus://account/\">MANAGE ACCOUNT</a>"
            << "<a class=\"btn btn-ok\" href=\"horeyeus://forum/\">OPEN FORUM</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('account_signout:')\">SIGN OUT</button>"
            << "</div></div>";
    } else {
        out << "<div class=\"row\"><div><strong>Not signed in yet</strong>"
            << "<div class=\"muted\" style=\"margin-top:4px;\">Use your Forum username + password (no email or phone) across the whole project and inside Prowseir.</div></div>"
            << "<a class=\"btn btn-accent\" href=\"horeyeus://account/\">SIGN IN OR CREATE ACCOUNT &rarr;</a></div>";
    }
    out << "</div></div>";

    out << build_reskins_settings_pane_html(cfg, active_tab == "reskins");
    if (beta::dev_enabled()) out << build_beta_settings_pane_html(cfg, active_tab == "beta");

    // === PANE: SHORTCUTS (rebindable, several per action; recorded natively, no bridge payloads) ===
    {
        keybinds::Keymap km;
        km.load(UserConfig::data_root_dir());
        out << "<div id=\"pane-shortcuts\" class=\"pane" << (active_tab == "shortcuts" ? " active" : "") << "\">"
            << "<div class=\"card\"><h2>Keyboard shortcuts</h2>"
            << "<div class=\"muted\" style=\"margin-bottom:12px;\">Every action can have several shortcuts. Press <strong>+ Add</strong>, then press the keys "
            << "(Esc cancels). A quick tap on a single modifier, such as Right Shift, also works. A shortcut already used elsewhere moves to the new action. "
            << "Ctrl+1&hellip;9 always jump to a tab.</div>"
            << "<button class=\"btn btn-del\" onclick=\"post('kb_reset_all')\">RESET ALL TO DEFAULTS</button></div>"
            << "<div class=\"card\">";
        for (const auto& a : keybinds::actions()) {
            const auto list = km.combos(a.id);
            out << "<div class=\"row\"><div><strong>" << html_escape(a.label) << "</strong>";
            if (km.overrides.count(a.id)) out << "<div class=\"muted\">Changed</div>";
            out << "</div><div style=\"display:flex;flex-wrap:wrap;gap:6px;align-items:center;justify-content:flex-end\">";
            if (list.empty()) out << "<span class=\"muted\">No shortcut</span>";
            for (const auto& c : list) {
                out << "<span class=\"badge\" translate=\"no\" style=\"display:inline-flex;gap:6px;align-items:center\"><kbd>" << html_escape(keybinds::display(c)) << "</kbd>"
                    << "<button type=\"button\" class=\"btn\" style=\"padding:0 6px;font-size:10px\" title=\"Remove\" onclick=\"post('kb_del:" << a.id << "|" << html_escape(c) << "')\">&times;</button></span>";
            }
            out << "<button class=\"btn\" onclick=\"post('kb_record:" << a.id << "')\">+ Add</button>";
            if (km.overrides.count(a.id)) out << "<button class=\"btn\" onclick=\"post('kb_reset:" << a.id << "')\">Reset</button>";
            out << "</div></div>";
        }
        out << "</div></div>";
    }

    // === PANE 4: ADVANCED (CONFIG + COLLAPSED OPTIONAL VIM MODE) ===
    out << "<div id=\"pane-advanced\" class=\"pane" << (active_tab == "advanced" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Export &amp; Import Config (config.ini)</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:8px;\">Reflects browser settings above (strictly excludes account credentials). Export to save/share your setup, or edit &amp; import to apply immediately.</div>"
        << "<textarea id=\"cfg-export-box\" style=\"min-height:150px;\">" << html_escape(cfg_export_text) << "</textarea>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;margin-top:10px;\">"
        << "<button class=\"btn btn-ok\" onclick=\"downloadConfigIni()\">EXPORT CONFIG (.INI)</button>"
        << "<label class=\"btn\" style=\"cursor:pointer;\">IMPORT .INI FILE<input type=\"file\" accept=\".ini,.cfg,.txt\" style=\"display:none;\" onchange=\"loadConfigIniFile(this)\"></label>"
        << "<button class=\"btn btn-accent\" onclick=\"importConfigIni()\">IMPORT / APPLY CONFIG</button>"
        << "<span class=\"muted\" style=\"align-self:center;\">Active file: " << html_escape(cfg.config_path()) << "</span>"
        << "</div></div>"
        << "<div class=\"card\"><details><summary style=\"cursor:pointer;font-weight:bold;color:" << pal.accent << ";\">Advanced Keyboard Command Prompt (Optional &mdash; Off by Default)</summary>"
        << "<div class=\"row\" style=\"margin-top:10px;\"><div><strong>Enable Optional Vim-Style ':' Prompt</strong><div class=\"muted\">Power-user shortcut disabled by default; every action is already available cleanly in the top menu and Settings UI.</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.vim_mode_enabled ? " on" : "")
        << "\" onclick=\"post('cfg_vim_mode:" << (cfg.vim_mode_enabled ? "0" : "1") << "')\">"
        << (cfg.vim_mode_enabled ? "VIM ':' MODE: ON" : "VIM ':' MODE: OFF (DEFAULT)") << "</button></div>"
        << "</details></div></div>";

    // === PANE 5: THEMES ===
    out << "<div id=\"pane-themes\" class=\"pane" << (active_tab == "themes" ? " active" : "") << "\">"
        << "<div class=\"card\" id=\"corners\"><h2>Corners</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:10px;\">Shape of every corner in the browser: tabs, buttons, the address bar, menus and these pages. Theme default keeps each theme's own corners.</div>"
        << "<div style=\"display:flex;flex-wrap:wrap;gap:8px;\">";
    for (const auto& [ck, cl] : corners::styles()) {
        const bool on = (cfg.corner_style == ck);
        out << "<a class=\"btn" << (on ? " btn-accent" : "") << "\" style=\"text-decoration:none;display:inline-block\" href=\"horeyeus://settings/?tab=themes&amp;corners=" << ck << "#corners\""
            << (on ? " aria-current=\"true\"" : "") << ">" << html_escape(cl) << (on ? "<span translate=\"no\"> ✓</span>" : "") << "</a>";
    }
    out << "</div></div>"
        << "<div class=\"card\"><h2>Prowseir High-Contrast &amp; Shareable Themes</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:14px;\">Click any theme to apply live, or copy its 1-line <code>PTHEME1:</code> code to share with anyone. Syncs to the Extensions &amp; Themes Market and Forum.</div>"
        << "<div class=\"theme-grid\">";
    if (cfg.beta.active() && !beta::preset_theme_code(cfg.beta.preset).empty()) {
        out << "<div class=\"theme-card" << (cfg.theme_follows_reskin ? " active" : "") << "\" onclick=\"post('cfg_theme:reskin')\">"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap;\"><strong>Reskin's own colours</strong>"
            << (cfg.theme_follows_reskin ? "<span class=\"badge badge-acc\">ACTIVE</span>" : "<span class=\"muted\">CLICK TO USE</span>")
            << "</div><div class=\"muted\" style=\"margin-top:6px\">Colours that come with " << html_escape(reskin_display_name(cfg.beta.preset))
            << ". Picking any other theme keeps it when you switch reskins.</div></div>";
    }
    for (const auto& [tk, tl] : UserConfig::all_themes()) {
        UserConfig tmp = cfg;
        tmp.set_theme_by_name(tk);
        ThemePalette tp = tmp.palette();
        bool active = (cfg.theme_name() == tk);
        std::string share_code = cfg.export_preset_share_code(tk);
        out << "<div class=\"theme-card" << (active ? " active" : "")
            << "\" onclick=\"post('cfg_theme:" << tk << "')\">"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;\">"
            << "<strong>" << html_escape(tl) << "</strong>"
            << (active ? "<span class=\"badge badge-acc\">ACTIVE</span>" : "<span class=\"muted\">CLICK TO USE</span>")
            << "</div>"
            << "<div class=\"swatch-row\">"
            << "<span class=\"swatch\" style=\"background:" << tp.bg << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << tp.bar << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << tp.fg << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << tp.accent << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << tp.ok << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << tp.danger << "\"></span>"
            << "</div>"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;gap:6px;margin-top:6px;\">"
            << "<span class=\"muted\">Key: <code>" << tk << "</code></span>"
            << "<button type=\"button\" class=\"btn\" style=\"padding:2px 7px;font-size:10px;\" data-share=\"" << html_escape(share_code)
            << "\" onclick=\"event.stopPropagation();copyThemeCode(this.dataset.share,this)\">SHARE</button>"
            << "</div></div>";
    }
    if (cfg.has_custom_theme) {
        const ThemePalette& cp = cfg.custom_palette;
        bool active = (cfg.theme_name() == "custom");
        std::string cshare = cfg.export_custom_theme_share_code();
        out << "<div class=\"theme-card" << (active ? " active" : "")
            << "\" onclick=\"post('cfg_theme:custom')\">"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;\">"
            << "<strong>" << html_escape(cfg.custom_theme_label) << "</strong>"
            << (active ? "<span class=\"badge badge-acc\">ACTIVE</span>" : "<span class=\"muted\">SHARED</span>")
            << "</div>"
            << "<div class=\"swatch-row\">"
            << "<span class=\"swatch\" style=\"background:" << cp.bg << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << cp.bar << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << cp.fg << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << cp.accent << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << cp.ok << "\"></span>"
            << "<span class=\"swatch\" style=\"background:" << cp.danger << "\"></span>"
            << "</div>"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;gap:6px;margin-top:6px;\">"
            << "<span class=\"muted\">Key: <code>custom</code></span>"
            << "<button type=\"button\" class=\"btn\" style=\"padding:2px 7px;font-size:10px;\" data-share=\"" << html_escape(cshare)
            << "\" onclick=\"event.stopPropagation();copyThemeCode(this.dataset.share,this)\">SHARE</button>"
            << "</div></div>";
    }
    out << "</div></div>"
        << "<div class=\"card\"><h2>Share Active Theme or Import Shared Theme (PTHEME1 / .ptheme)</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:8px;\">Active theme (<strong>" << html_escape(cfg.theme_display_label())
        << "</strong>) 1-line share code &mdash; paste in chat, forum, or Extensions Market:</div>"
        << "<input id=\"theme-share-active\" type=\"text\" readonly value=\"" << html_escape(cfg.export_theme_share_code()) << "\" style=\"margin-bottom:8px;\">"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;margin-bottom:14px;\">"
        << "<button type=\"button\" class=\"btn btn-ok\" onclick=\"copyThemeCode(ACTIVE_THEME_SHARE,this)\">COPY SHARE CODE</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportPthemeFile()\">EXPORT .PTHEME FILE</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportThemeJsonFile()\">EXPORT .JSON THEME</button>"
        << "<button type=\"button\" class=\"btn btn-accent\" onclick=\"shareThemeToStore()\">PUBLISH THEME TO MARKET</button>"
        << "</div>"
        << "<div class=\"muted\" style=\"margin-bottom:6px;\">Paste a <code>PTHEME1:...</code> share code or load a <code>.ptheme</code> file to apply immediately:</div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<input id=\"theme-share-in\" type=\"text\" placeholder=\"Paste PTHEME1:... code or .ptheme text here...\" style=\"flex:1;min-width:240px;\">"
        << "<button type=\"button\" class=\"btn btn-accent\" onclick=\"applySharedThemeInput()\">APPLY SHARED THEME</button>"
        << "<label class=\"btn\" style=\"cursor:pointer;\">LOAD .PTHEME<input type=\"file\" accept=\".ptheme,.txt,.json\" style=\"display:none;\" onchange=\"loadPthemeFile(this)\"></label>"
        << "</div></div>"
        << "<div class=\"card\"><h2>Custom Theme Studio (Create &amp; Share)</h2>"
        << "<div class=\"grid-2\" style=\"margin-bottom:10px;\">"
        << "<div><div class=\"muted\">Theme Name</div><input id=\"ct-name\" type=\"text\" value=\"" << html_escape(cfg.has_custom_theme ? cfg.custom_theme_label : "Midnight Gold") << "\"></div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;align-items:flex-end;\">"
        << "<label class=\"muted\">BG <input id=\"ct-bg\" type=\"color\" value=\"" << pal.bg << "\"></label>"
        << "<label class=\"muted\">BAR <input id=\"ct-bar\" type=\"color\" value=\"" << pal.bar << "\"></label>"
        << "<label class=\"muted\">TEXT <input id=\"ct-fg\" type=\"color\" value=\"" << pal.fg << "\"></label>"
        << "<label class=\"muted\">ACCENT <input id=\"ct-acc\" type=\"color\" value=\"" << pal.accent << "\"></label>"
        << "<label class=\"muted\">OK <input id=\"ct-ok\" type=\"color\" value=\"" << pal.ok << "\"></label>"
        << "<label class=\"muted\">WARN <input id=\"ct-danger\" type=\"color\" value=\"" << pal.danger << "\"></label>"
        << "<label class=\"muted\">BORDER <input id=\"ct-border\" type=\"color\" value=\"" << pal.border << "\"></label>"
        << "</div></div>"
        << "<button type=\"button\" class=\"btn btn-ok\" onclick=\"saveCustomTheme()\">SAVE &amp; APPLY CUSTOM THEME</button>"
        << "</div></div>";

    // === PANE 6: EXTENSIONS ===
    out << "<div id=\"pane-extensions\" class=\"pane" << (active_tab == "extensions" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Extensions &amp; themes</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:12px;\">Add useful tools and choose where they can run. "
        << "You can change your choices whenever you like.</div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<a class=\"btn btn-ok\" href=\"horeyeus://market/\">OPEN EXTENSIONS &amp; THEMES MARKET</a>"
        << "<a class=\"btn btn-accent\" href=\"https://horeyeus.com/#docs\">DOCS</a>"
        << "<a class=\"btn\" href=\"" << html_escape(cfg.forum_url) << "\">OPEN Prowseir FORUM</a>"
        << "</div></div>"
        << "<details class=\"card\"><summary>Docs: extension reference</summary>"
        << "<div class=\"muted\">Every <code>.pext</code> file in <code>" << html_escape(exts.storage_dir()) << "</code> auto-loads on startup and receives <code>horeyeusExt</code>: "
        << "<code>horeyeusExt.appendCSS(css)</code>, <code>horeyeusExt.appendHTML(selector, html)</code>, <code>horeyeusExt.onCleanup(fn)</code>, "
        << "plus <code>window.horeyeusBridge.installExtension(obj)</code> and <code>window.horeyeusBridge.installTheme(code)</code>. "
        << "Download the free <strong>Extension Scaffold (.zip)</strong> on the Extensions Store to start building your own extensions.</div></details>"
        << "<div class=\"card\"><div style=\"display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-bottom:8px;\"><h2 style=\"margin:0;\">Installed Extensions (" << exts.all().size() + (builtin_passwords ? 1 : 0) << ")</h2>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<label class=\"btn btn-ok\" style=\"cursor:pointer;\">IMPORT .PEXT / .JSON<input type=\"file\" accept=\".pext,.json,.txt\" style=\"display:none;\" onchange=\"importExtPextFile(this)\"></label>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportAllExtJson()\">EXPORT ALL (.JSON)</button>"
        << "</div></div>";

    if (builtin_passwords) {
        const bool on = cfg.password_manager_enabled;
        out << "<div class=\"ext-item\" id=\"builtin-passwords\">"
            << "<div style=\"display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;\">"
            << "<div><strong>Password Manager</strong> <span class=\"badge badge-acc\">BUILT-IN</span> "
            << "<span class=\"badge " << (on ? "badge-ok" : "") << "\">" << (on ? "LIVE ON" : "DISABLED") << "</span></div>"
            << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
            << "<button class=\"btn btn-ok" << (on ? " on" : "") << "\" onclick=\"post('pwm_toggle')\">"
            << (on ? "DISABLE" : "ENABLE") << "</button>";
        if (on) out << "<a class=\"btn\" href=\"horeyeus://passwords/\">OPEN PASSWORDS</a>";
        out << "</div></div><div class=\"muted\" style=\"margin-top:6px;\">Saved passwords, encrypted on this computer and "
            << "filled only when you ask, on https pages of the same site.</div></div>";
    }

    if (exts.all().empty()) {
        out << "<div class=\"muted\">No extensions installed yet. Visit the <strong>Extensions Store</strong> or create a live extension below.</div>";
    } else {
        for (const auto& e : exts.all()) {
            out << "<div class=\"ext-item\">"
                << "<div style=\"display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;\">"
                << "<div><strong>" << html_escape(e.name) << "</strong> <span class=\"muted\">v" << html_escape(e.version)
                << " by " << html_escape(e.author) << "</span> "
                << "<span class=\"badge " << (e.enabled ? "badge-ok" : "") << "\">" << (e.enabled ? "LIVE ON" : "DISABLED") << "</span> "
                << "<span class=\"badge badge-acc\">" << (e.global ? "GLOBAL (ALL SITES)" : ("SITE: " + html_escape(e.site_pattern))) << "</span></div>"
                << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
                << "<button class=\"btn btn-ok" << (e.enabled ? " on" : "")
                << "\" onclick=\"post('ext_toggle:" << html_escape(e.id) << "')\">" << (e.enabled ? "DISABLE" : "ENABLE") << "</button>"
                << "<button class=\"btn\" onclick=\"const box=document.getElementById('ed-box-" << html_escape(e.id)
                << "');box.style.display=box.style.display==='none'?'block':'none';\">EDIT LIVE CODE</button>"
                << "<button type=\"button\" class=\"btn\" onclick=\"exportExtPext('" << html_escape(e.id) << "')\">EXPORT .PEXT</button>"
                << "<button class=\"btn btn-del\" onclick=\"post('ext_delete:" << html_escape(e.id) << "')\">REMOVE</button>"
                << "</div></div>"
                << "<div class=\"muted\" style=\"margin-top:6px;\">" << html_escape(e.description) << "</div>"
                << "<div id=\"ed-box-" << html_escape(e.id) << "\" style=\"display:none;margin-top:10px;border-top:1px solid " << pal.border << ";padding-top:10px;\">"
                << "<div style=\"display:flex;gap:12px;align-items:center;flex-wrap:wrap;margin-bottom:8px;\">"
                << "<label><input id=\"ed-global-" << html_escape(e.id) << "\" type=\"checkbox\"" << (e.global ? " checked" : "") << "> Use Globally (All Websites)</label>"
                << "<input id=\"ed-site-" << html_escape(e.id) << "\" type=\"text\" value=\"" << html_escape(e.site_pattern)
                << "\" placeholder=\"Specific domain(s), e.g. wikipedia.org\" style=\"max-width:340px;\">"
                << "</div>"
                << "<div class=\"muted\">JavaScript (updates live on save):</div>"
                << "<textarea id=\"ed-js-" << html_escape(e.id) << "\">" << html_escape(e.js_code) << "</textarea>"
                << "<div class=\"muted\" style=\"margin-top:6px;\">CSS (updates live on save):</div>"
                << "<textarea id=\"ed-css-" << html_escape(e.id) << "\" style=\"min-height:60px;\">" << html_escape(e.css_code) << "</textarea>"
                << "<button class=\"btn btn-accent\" style=\"margin-top:8px;\" onclick=\"saveEditedExt('" << html_escape(e.id) << "')\">SAVE &amp; UPDATE LIVE</button>"
                << "</div></div>";
        }
    }

    out << "</div>"
        << "<details class=\"card\"><summary>Create an extension</summary>"
        << "<div class=\"grid-2\" style=\"margin-bottom:8px;\">"
        << "<div><div class=\"muted\">Name</div><input id=\"nx-name\" type=\"text\" placeholder=\"My Live Tweaker\"></div>"
        << "<div><div class=\"muted\">Version</div><input id=\"nx-ver\" type=\"text\" value=\"1.0.0\"></div>"
        << "</div>"
        << "<div class=\"grid-2\" style=\"margin-bottom:8px;\">"
        << "<div><div class=\"muted\">Extension ID (optional)</div><input id=\"nx-id\" type=\"text\" placeholder=\"auto-generated\"></div>"
        << "<div><div class=\"muted\">Suggested Site Pattern (* or domain.com)</div><input id=\"nx-site\" type=\"text\" value=\"*\"></div>"
        << "</div>"
        << "<div style=\"margin-bottom:8px;\"><div class=\"muted\">Description</div><input id=\"nx-desc\" type=\"text\" placeholder=\"What does this extension modify?\"></div>"
        << "<div style=\"margin-bottom:8px;\"><div class=\"muted\">JavaScript Code (appended to site via live bridge)</div>"
        << "<textarea id=\"nx-js\" placeholder=\"// Example: horeyeusExt.appendCSS('body { outline: 2px solid #FFD400; }');\"></textarea></div>"
        << "<div style=\"margin-bottom:10px;\"><div class=\"muted\">CSS Code (optional)</div>"
        << "<textarea id=\"nx-css\" style=\"min-height:64px;\" placeholder=\"/* Optional live CSS */\" ></textarea></div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<button class=\"btn btn-ok\" onclick=\"installLocalExt()\">INSTALL EXTENSION (PROMPT GLOBAL VS SITE)</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportDraftPext()\">EXPORT DRAFT .PEXT</button>"
        << "<label class=\"btn btn-accent\" style=\"cursor:pointer;\">IMPORT .PEXT FILE<input type=\"file\" accept=\".pext,.json,.txt\" style=\"display:none;\" onchange=\"importExtPextFile(this)\"></label>"
        << "</div>"
        << "</details></div>"
        << "</div></body></html>";
    return out.str();
}

} // namespace horeyeus
