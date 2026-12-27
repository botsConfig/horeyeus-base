#pragma once
// Builds the HTML of the built-in perow:// pages: start page (classic and reskin layouts), bookmarks,
// settings, reskin chooser and first-run onboarding. Shared by all three ports (GTK, macOS, Windows).

#include "bookmark_form.hpp"
#include "bookmarks.hpp"
#include "bookmarks_bulk.hpp"
#include "builtin_extra_pages.hpp"
#include "changed_settings.hpp"
#include "config.hpp"
#include "corner_style.hpp"
#include "keybinds.hpp"
#include "site_modes.hpp"
#include "extensions_manager.hpp"
#include "extensions_section.hpp"
#include "external_links.hpp"
#include "favicon_cache.hpp"
#include "history_suggest.hpp"
#include "home_layouts.hpp"
#include "notes_page.hpp"
#include "navigation.hpp"
#include "page_style.hpp"
#include "page_art.hpp"
#include "privacy_checkup.hpp"
#include "start_tiles.hpp"
#include "startup_pages.hpp"
#include "whats_new.hpp"
#include "top_sites.hpp"
#include "engagement.hpp"
#include "search_presets.hpp"
#include "shortcut_groups.hpp"
#include "gtk_icons.hpp"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus {

// ==================== HTML HELPERS AND LOGO ART ====================
// Small stroked icon for nav rows, taken from the shared icon set (empty when the name is unknown).
inline std::string page_icon(const std::string& name) {
    const gtk_icons::IconDef* def = gtk_icons::find(name.c_str());
    if (!def) return std::string();
    return std::string("<svg class=\"ni\" viewBox=\"0 0 24 24\" width=\"18\" height=\"18\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.75\" stroke-linecap=\"round\" stroke-linejoin=\"round\" aria-hidden=\"true\"><path d=\"")
           + def->d + "\"/></svg>";
}
// Settings card heading: a line icon from the artwork kit (art::icon), then the title.
inline std::string card_title(const std::string& icon, const std::string& text) { return "<h2 class=\"h-ico\">" + art::icon(icon) + "<span>" + text + "</span></h2>"; }
// Settings section id -> icon name in the shared icon set.
inline std::string settings_nav_icon(const std::string& id) {
    if (id == "general") return "sliders";
    if (id == "appearance") return "contrast";
    if (id == "privacy") return "shield";
    if (id == "browsing") return "layout-grid";
    if (id == "account") return "user";
    if (id == "extensions") return "puzzle";
    if (id == "shortcuts") return "keyboard";
    return "terminal";
}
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

// Cached site icon of a bookmark (favicon_cache.hpp): `icon_hosts` holds the hosts that have a PNG on disk, so a page
// never asks for an icon that is not there. The img sits over the letter, which stays as the fallback.
inline bool bookmark_has_icon(const std::set<std::string>* icon_hosts, const std::string& url) {
    return icon_hosts && icon_hosts->count(favicon_cache::host_of(url)) > 0;
}
inline std::string bookmark_icon_img(const std::string& url) {
    return "<img class=\"tile-ico\" src=\"perow://favicon/?host=" + html_escape(favicon_cache::host_of(url)) +
           "\" alt=\"\" loading=\"lazy\" width=\"20\" height=\"20\" onerror=\"this.parentNode.classList.remove('has-ico');this.remove()\">";
}
// Separate rules for the icons so they stay out of the page's own CSS: the letter hides while the icon shows.
inline const char* bookmark_icon_css() {
    return R"ICO(
.tile-icon.has-ico{position:relative;color:transparent;overflow:hidden}
.tile-ico{position:absolute;inset:0;margin:auto;width:32px;height:32px;object-fit:contain}
.item .tile-ico{width:24px;height:24px}
.layout-board .tile-ico{width:20px;height:20px}
)ICO";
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

// ==================== RESKIN CHOOSER PREVIEWS ====================
// Reskins: chooser page (perow://reskins/) + mini wireframe previews
inline std::string reskin_display_name(const std::string& id) {
    if (id == "classic") return "Original";
    if (const beta::Preset* p = beta::find_preset(id)) return p->name;
    return "Custom mix";
}

inline std::string reskin_display_blurb(const beta::Preset& p) {
    if (std::string(p.id) == "classic") return "The original PEROW look. Always installed.";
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
    const int rad = p.card_radius > 0 ? p.card_radius : 4, pr = p.card_radius > 0 ? p.ctl_radius : 4;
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
    const std::string dots = "<div style=\"display:flex;gap:3px;justify-content:center;flex-wrap:wrap\">" + d + d + d + d + "</div>";
    const std::string sites4 = [] {
        std::string o = "<div style=\"display:grid;grid-template-columns:repeat(4,1fr);gap:2px\">";
        for (int i = 0; i < 8; ++i) o += "<i class=\"rp-cd\" style=\"height:12px\"></i>";
        return o + "</div>";
    }();
    const std::string cards3 = "<div style=\"display:flex;gap:3px;flex:1\"><i class=\"rp-cd\" style=\"flex:1\"></i><i class=\"rp-cd\" style=\"flex:1\"></i><i class=\"rp-cd\" style=\"flex:1\"></i></div>";
    const std::string search = "<i class=\"rp-sb\"></i>";
    if (hm == "desk") {
        page = "<div class=\"rp-col\" style=\"flex:1\"><div style=\"display:flex;gap:3px\"><div class=\"rp-cd rp-col\" style=\"flex:2;padding:6px 4px\"><i class=\"rp-h\"></i>" + search +
               "</div><div class=\"rp-cd\" style=\"flex:1;padding:6px 3px\">" + dots + "</div></div><i class=\"rp-cd\" style=\"height:12px\"></i>" + cards3 + "</div>";
    } else if (hm == "stage") {
        page = "<div class=\"rp-col\" style=\"width:64%;margin:0 auto\"><i class=\"rp-h\" style=\"margin-top:14px\"></i>" + search + sites4 +
               "<i class=\"rp-m\" style=\"margin-top:4px\"></i><i class=\"rp-m\"></i></div>";
    } else if (hm == "shelf") {
        page = "<div class=\"rp-col\" style=\"flex:1\"><div style=\"display:flex;gap:6px;align-items:center;margin-top:8px\"><i class=\"rp-h\" style=\"flex:2;width:auto\"></i><i class=\"rp-sb\" style=\"flex:3\"></i></div>"
               "<div class=\"rp-cd\" style=\"padding:6px 3px;border-bottom-width:3px;margin-top:4px\">" + dots + "</div>" + cards3 + "</div>";
    } else if (hm == "board") {
        page = "<div class=\"rp-col\" style=\"flex:1\"><i class=\"rp-m\" style=\"width:30%\"></i>" + search +
               "<div style=\"display:flex;gap:1px;flex:1\"><div class=\"rp-cd rp-col\" style=\"width:26%;padding:4px\"><i class=\"rp-m\"></i><i class=\"rp-m\"></i><i class=\"rp-m\"></i><i class=\"rp-m\"></i></div>"
               "<div style=\"flex:1;display:grid;grid-template-columns:1fr 1fr;gap:1px\"><i class=\"rp-cd\" style=\"grid-column:1/-1\"></i><i class=\"rp-cd\"></i><i class=\"rp-cd\"></i></div></div></div>";
    } else if (hm == "rail") {
        page = "<div class=\"rp-col\" style=\"flex:1;padding:14px 8px 0\"><i class=\"rp-h\"></i>" + search + dots +
               "</div><div class=\"rp-col\" style=\"width:32%;padding:4px;background:var(--p-bar);border-left:1px solid var(--p-border)\">" + stack3 + "</div>";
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

// Name of the last favourite from beta.voted ("lagoon|lagoon,walnut,classic" -> "lagoon").
inline std::string reskin_last_favourite(const UserConfig& cfg) {
    const std::string& v = cfg.beta.voted;
    return v.substr(0, v.find('|'));
}

// ==================== ONBOARDING PAGE ====================
// Setup walkthrough, eight skippable steps: welcome, import, look, search engine, shortcuts, new tab page, privacy, done.
// ?step=<name> opens a step (the import page links back to ?step=look). Back / Skip this step / Skip setup are on the middle steps.
// Nothing is applied until "Start browsing" (a reskin switch reloads reskin pages, which would reset the steps); only changed choices are sent.
// Same bridge calls and first-run flag (beta.prompted, set by reskins_install / reskins_done) as the old chooser.
// import_browsers: names of other browsers whose bookmarks or history can be imported ("Google Chrome", "Firefox", ...), found by the
// caller with data_import::detect_profiles(). The import step is always shown; the names, when there are any, are listed on it.
inline std::string build_onboarding_page_html(const UserConfig& cfg, const std::vector<std::string>* import_browsers = nullptr) {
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
      << "<title>Welcome // PEROW</title><style>" << page_base_css(pal) << reskin_preview_css()
      << ".onb{min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;padding:32px 16px;gap:24px}"
      << ".onb-card{width:min(640px,100%);background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card);padding:40px 40px 28px}"
      << ".dots{display:flex;gap:8px;justify-content:center;list-style:none;margin:0;padding:0}"
      << ".dots li{width:8px;height:8px;border-radius:999px;background:var(--border)}.dots li.on{background:var(--accent);width:24px}.dots li.past{background:var(--accent);opacity:.5}"
      << ".step{display:none}.step.active{display:block}.step h1{font:600 28px/1.2 var(--font);margin:0 0 8px;outline:0}"
      << ".step .lead{color:var(--muted);font-size:15px;margin:0 0 24px}"
      << ".step-head{display:flex;align-items:center;gap:20px;margin-bottom:24px}.step-head .lead{margin:0}.step-head .art{flex:none;width:148px}@media(max-width:520px){.step-head .art{display:none}}"
      << ".hero{display:flex;justify-content:center;margin-bottom:24px}"
      << ".hero .art{max-height:26vh;width:auto}"
      << "@media(max-height:620px){.hero{display:none}}"
      << ".choices{display:grid;gap:8px;margin:0 0 8px;padding:0;border:0;min-width:0}"
      << ".choice{display:flex;align-items:center;gap:12px;padding:12px 16px;border:1px solid var(--border);border-radius:var(--r-ctl);background:var(--card);cursor:pointer;min-height:56px}"
      << ".choice:hover{border-color:var(--strong)}.choice:has(input:checked){border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}"
      << ".choice:has(input:focus-visible){outline:2px solid var(--accent);outline-offset:2px}"
      << ".choice input{accent-color:var(--accent);width:16px;height:16px;margin:0}.choice b{font-weight:600}.choice small{display:block;color:var(--muted);font-size:12px}"
      << ".modes{display:flex;justify-content:center;margin:0 0 20px}"
      << ".looks{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:12px;margin:0;border:0;padding:0;min-width:0}.looks .choice{flex-direction:column;align-items:stretch}"
      << ".looks .rp{height:110px}.hint{color:var(--muted);font-size:12px;margin:12px 0 0}"
      << ".facts{list-style:none;margin:0 0 8px;padding:0;display:grid;gap:12px}"
      << ".facts li{display:flex;gap:12px;align-items:flex-start;padding:12px 16px;border:1px solid var(--border);border-radius:var(--r-ctl);background:var(--card)}"
      << ".facts b{display:block;font-weight:600}.facts span{color:var(--muted);font-size:13px}"
      << ".onb-actions{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-top:28px}.onb-actions .right{display:flex;gap:8px;margin-left:auto}"
      << ".onb-foot{color:var(--muted);font-size:12px}"
      << "@media (max-width:520px){.onb-card{padding:28px 20px 20px}}"
      << "</style></head><body><main class=\"onb\"><div class=\"onb-card\">"
      << "<ol class=\"dots\" aria-label=\"Setup progress\">";
    std::vector<std::string> found;
    if (import_browsers)
        for (const auto& b : *import_browsers)
            if (!b.empty() && std::find(found.begin(), found.end(), b) == found.end() && found.size() < 6) found.push_back(b);
    const std::vector<std::string> step_names = {"welcome", "import", "look", "search", "shortcuts", "newtab", "privacy", "done"};
    for (size_t i = 0; i < step_names.size(); ++i) o << "<li></li>";
    o << "</ol><p class=\"hint\" id=\"step-count\" role=\"status\" aria-live=\"polite\" style=\"text-align:center\">Step 1 of " << step_names.size() << "</p>"
      << "<div style=\"height:16px\"></div>";
    // Buttons under every step. Back is left out on the first step; "Skip this step" leaves a middle step as it was; Skip setup leaves setup
    // altogether. The welcome step has only Skip setup (there is nothing to skip) and the last step only Back and the finish button.
    auto actions = [&](bool back, const char* next_attr, const char* next_label, bool with_skip_step, bool with_skip_setup = true) {
        std::string a = "<div class=\"onb-actions\">";
        if (back) a += "<button type=\"button\" class=\"btn btn-ghost\" data-back>Back</button>";
        a += "<div class=\"right\">";
        if (with_skip_setup) a += "<button type=\"button\" class=\"btn btn-ghost\" data-skip-setup title=\"Leave without applying your choices\">Skip setup</button>";
        if (with_skip_step) a += "<button type=\"button\" class=\"btn btn-ghost\" data-skip>Skip this step</button>";
        a += std::string("<button type=\"button\" class=\"btn btn-primary\" ") + next_attr + ">" + next_label + "</button></div></div></section>";
        return a;
    };

    // Step: welcome.
    o << "<section class=\"step active\" data-step=\"welcome\" aria-labelledby=\"h-welcome\"><div class=\"hero\">" << art::img("welcome/hello", pal.is_light, 270, 175) << "</div>"
      << "<h1 id=\"h-welcome\" tabindex=\"-1\" style=\"text-align:center\">Welcome to PEROW</h1>"
      << "<p class=\"lead\" style=\"text-align:center\">A fast browser that keeps you in control. This walkthrough brings over your data from another browser, picks a look, "
         "sets your shortcuts and what new tabs show. Skip anything you like; everything can be changed later in Settings.</p>"
      << actions(false, "data-next", "Get started", false);

    // Step: import (always shown). The import itself runs on the import page (it needs the privileged bridge); that page links back to ?step=look.
    {
        o << "<section class=\"step\" data-step=\"import\" aria-labelledby=\"h-import\"><div class=\"step-head\">" << art::img("welcome/discover", pal.is_light, 148, 96)
          << "<div><h1 id=\"h-import\" tabindex=\"-1\">Bring your data from another browser</h1>";
        if (!found.empty()) {
            std::string names;
            for (size_t i = 0; i < found.size(); ++i) names += (i ? (i + 1 == found.size() ? " and " : ", ") : "") + html_escape(found[i]);
            o << "<p class=\"lead\">PEROW found " << names << " on this computer. Nothing is copied unless you choose it.</p></div></div><ul class=\"facts\">";
            for (const auto& b : found)
                o << "<li><div><b>" << html_escape(b) << "</b><a class=\"btn btn-sm\" href=\"perow://import/?from=setup\" data-import-from=\"" << html_escape(b)
                  << "\">Bring your bookmarks and history from " << html_escape(b) << "</a></div></li>";
            o << "</ul>";
        } else {
            o << "<p class=\"lead\">PEROW did not find another browser's data on this computer. You can still open the import page, "
                 "or do it later in Settings, General, Import from another browser.</p></div></div>";
        }
        o << "<p class=\"hint\"><a class=\"btn\" href=\"perow://import/?from=setup\" data-import>Open the import page</a></p>"
          << "<p class=\"hint\">The import page lets you pick what to bring, then brings you back here. Come back to this step any time with Back.</p>"
          << actions(true, "data-next", "Continue", true);
    }

    // Step: look. Light/Dark/System plus the installed reskins (first run: just Original).
    o << "<section class=\"step\" data-step=\"look\" aria-labelledby=\"h-look\"><div class=\"step-head\">" << art::img("welcome/customise", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-look\" tabindex=\"-1\">Choose your look</h1>"
      << "<p class=\"lead\">Pick a colour mode. You can fine-tune themes, corners and layouts in Settings.</p></div></div>"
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
    o << "</fieldset><p class=\"hint\">More reskins can be installed later in Settings, under Appearance.</p>" << actions(true, "data-next", "Continue", true);

    // Step: search engine.
    o << "<section class=\"step\" data-step=\"search\" aria-labelledby=\"h-search\"><div class=\"step-head\">" << art::img("welcome/discover", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-search\" tabindex=\"-1\">Pick a search engine</h1>"
      << "<p class=\"lead\">Used by the address bar and the start page. Change it any time in Settings.</p></div></div>"
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">Search engine</legend>";
    for (const auto& e : engines) {
        o << "<label class=\"choice\"><input type=\"radio\" name=\"engine\" value=\"" << e.key << "\"" << (engine == e.key ? " checked" : "") << "><span><b>"
          << e.label << "</b><small>" << e.note << "</small></span></label>";
    }
    o << "</fieldset>" << actions(true, "data-next", "Continue", true);

    // Step: shortcuts. A preset (kb_preset), the Vim-style command bar, and the handful of shortcuts worth knowing.
    o << "<section class=\"step\" data-step=\"shortcuts\" aria-labelledby=\"h-shortcuts\"><div class=\"step-head\">" << art::img("welcome/customise", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-shortcuts\" tabindex=\"-1\">Keyboard shortcuts</h1>"
      << "<p class=\"lead\">Start from a set that feels familiar. Every shortcut can be changed in Settings.</p></div></div>"
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">Shortcut set</legend>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"preset\" value=\"keep\" checked><span><b>Keep my current shortcuts</b><small>Nothing changes.</small></span></label>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"preset\" value=\"default\"><span><b>PEROW default</b><small>The standard set; replaces any shortcut you changed.</small></span></label>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"preset\" value=\"firefox\"><span><b>Firefox</b><small>" << shortcut_kbd("Ctrl+K") << " address bar, "
      << shortcut_kbd("Ctrl+Shift+P") << " isolated tab, " << shortcut_kbd("Ctrl+Shift+Y") << " downloads.</small></span></label></fieldset>"
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">Command bar</legend>"
      << "<label class=\"choice\"><input type=\"checkbox\" name=\"vim\" value=\"1\"" << (cfg.vim_mode_enabled ? " checked" : "") << "><span><b>Vim-style command bar</b>"
      << "<small>Off by default. Press : to open the command bar.</small></span></label></fieldset>"
      << "<ul class=\"facts\" aria-label=\"Handy shortcuts\">"
      << "<li><div><b>" << shortcut_kbd("Ctrl+T") << "</b><span>New tab</span></div></li>"
      << "<li><div><b>" << shortcut_kbd("Ctrl+L") << "</b><span>Address bar</span></div></li>"
      << "<li><div><b>" << shortcut_kbd("Ctrl+K") << "</b><span>Quick find</span></div></li>"
      << "<li><div><b>" << shortcut_kbd("Ctrl+Shift+T") << "</b><span>Reopen closed tab</span></div></li>"
      << "<li><div><b>" << shortcut_kbd("Ctrl+D") << "</b><span>Bookmark</span></div></li></ul>"
      << "<p class=\"hint\"><a href=\"perow://settings/?tab=shortcuts\" target=\"_blank\" rel=\"noopener\">See all shortcuts</a> &middot; "
         "<a href=\"perow://settings/#shortcuts\" target=\"_blank\" rel=\"noopener\">Change shortcuts in Settings</a></p>"
      << actions(true, "data-next", "Continue", true);

    // Step: new tab page.
    const bool own_page = cfg.new_tab_page == "homepage";
    o << "<section class=\"step\" data-step=\"newtab\" aria-labelledby=\"h-newtab\"><div class=\"step-head\">" << art::img("welcome/discover", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-newtab\" tabindex=\"-1\">What should a new tab show?</h1>"
      << "<p class=\"lead\">Choose what you see when you open a tab. You can change it in Settings.</p></div></div>"
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">New tab page</legend>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"newtab\" value=\"home\"" << (cfg.new_tab_page == "home" || (cfg.new_tab_page != "blank" && !own_page) ? " checked" : "")
      << "><span><b>The start page</b><small>Search box, top sites and cards.</small></span></label>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"newtab\" value=\"blank\"" << (cfg.new_tab_page == "blank" ? " checked" : "")
      << "><span><b>A blank page</b><small>Nothing at all.</small></span></label>"
      << "<label class=\"choice\"><input type=\"radio\" name=\"newtab\" value=\"homepage\"" << (own_page ? " checked" : "")
      << "><span><b>My own page</b><small>Opens the address below, in new tabs and new windows.</small></span></label></fieldset>"
      << "<input class=\"input\" id=\"hp\" type=\"url\" spellcheck=\"false\" autocomplete=\"off\" placeholder=\"https://example.com/\" aria-label=\"Address of your own page\" value=\""
      << html_escape(cfg.homepage == "perow://home/" ? std::string() : cfg.homepage) << "\">"
      << "<p class=\"hint\" id=\"hp-msg\" role=\"status\" aria-live=\"polite\"></p>"
      << actions(true, "data-next", "Continue", true);

    // Step: privacy. Truthful about defaults; the only thing it can change is the opt-in session restore.
    o << "<section class=\"step\" data-step=\"privacy\" aria-labelledby=\"h-privacy\"><div class=\"step-head\">" << art::img("welcome/protect", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-privacy\" tabindex=\"-1\">Your privacy</h1>"
      << "<p class=\"lead\">Here is what PEROW does by default. Nothing here changes unless you choose it.</p></div></div>"
      << "<ul class=\"facts\">"
      << "<li><div><b>The privacy shield shows what it sees</b><span>Trackers on the page you are viewing are counted and listed, so you can see who is watching.</span></div></li>"
      << "<li><div><b>The cache is cleared when you close the browser</b><span>Temporary files do not pile up between sessions.</span></div></li>"
      << "<li><div><b>Stronger protection is yours to switch on</b><span>Strict tracker blocking, tab isolation, Tor and the JavaScript blocker are all off by default. "
         "Find them in Settings, under Privacy and security.</span></div></li></ul>"
      // Session restore is a choice, off unless the user ticks it (it is sent only when ticked).
      << "<fieldset class=\"choices\"><legend class=\"sr-only\">Start up</legend>"
      << "<label class=\"choice\"><input type=\"checkbox\" name=\"restore\" value=\"1\"" << (cfg.restore_tabs ? " checked" : "") << "><span><b>Reopen my tabs when PEROW starts</b>"
      << "<small>Tor and isolated tabs never reopen. Change it any time in Settings.</small></span></label></fieldset>"
      << actions(true, "data-next", "Continue", true);

    // Step: done. The summary is filled in by the script from what is chosen; "Start browsing" applies it.
    o << "<section class=\"step\" data-step=\"done\" aria-labelledby=\"h-done\"><div class=\"step-head\">" << art::img("welcome/hello", pal.is_light, 148, 96)
      << "<div><h1 id=\"h-done\" tabindex=\"-1\">You are all set</h1>"
      << "<p class=\"lead\">Here is what PEROW will use. Nothing changes until you press Start browsing.</p></div></div>"
      << "<ul class=\"facts\" id=\"summary\" aria-label=\"Your choices\"></ul>"
      << "<p class=\"hint\"><button type=\"button\" class=\"btn\" data-default-browser>Make PEROW my default browser</button> "
      << "<span class=\"muted\" id=\"defbrowser-msg\" role=\"status\" aria-live=\"polite\"></span></p>"
      << "<p class=\"hint\">Coming from Chrome or Firefox? <a href=\"perow://help/\" target=\"_blank\" rel=\"noopener\">See where everything is</a></p>"
      << actions(true, "data-finish", "Start browsing", false, false)
      << "</div><div class=\"onb-foot\">PEROW // by roman a. s. arco</div></main><script>"
      << "const PAL_LIGHT=" << pal_json(light_cfg.palette()) << ",PAL_DARK=" << pal_json(dark_cfg.palette()) << ";"
      << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
      << "const START_MODE=" << (is_light ? "'light'" : "'dark'") << ",START_ENGINE=" << ExtensionsManager::js_string_literal(engine)
      << ",START_RESTORE=" << (cfg.restore_tabs ? "true" : "false") << ",START_USE=" << ExtensionsManager::js_string_literal(use) << ",INSTALLED=" << ExtensionsManager::js_string_literal(installed_csv)
      << ",START_VIM=" << (cfg.vim_mode_enabled ? "true" : "false") << ",START_NEWTAB=" << ExtensionsManager::js_string_literal(cfg.new_tab_page) << ";"
      << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
      // The name has a dash, so it is built here (the page-message scan reads only [a-z_] names in post('...')).
      << "const DEFAULT_BROWSER_MSG='set-default-browser';"
      << R"JS(
const $=s=>document.querySelector(s),$$=s=>Array.from(document.querySelectorAll(s));
const STEPS=$$('.step'),LAST=STEPS.length,NAMES=STEPS.map(s=>s.dataset.step);
let cur=1;const touched={};
function stepName(){return STEPS[cur-1]?STEPS[cur-1].dataset.step:'';}
function stepOf(el){const s=el&&el.closest?el.closest('.step'):null;return s?s.dataset.step:'';}
function chosen(name){const r=$('input[name='+name+']:checked');if(!r)return '';const l=r.closest('label'),b=l?l.querySelector('b'):null;return((b?b.textContent:(l?l.textContent:r.value))||'').trim();}
function modeValue(){const r=$('input[name=mode]:checked');return r?r.value:START_MODE;}
function resolvedMode(){const m=modeValue();if(m==='system'){return(window.matchMedia&&matchMedia('(prefers-color-scheme: light)').matches)?'light':'dark';}return m;}
function preview(){const pal=resolvedMode()==='light'?PAL_LIGHT:PAL_DARK;for(const k in pal)document.documentElement.style.setProperty('--'+k,pal[k]);}
// The own page address: https://, http:// or perow:// as typed; a bare name like example.com gets https://. '' = not usable.
function cleanUrl(v){v=(v||'').trim();if(!v||v.length>2048||/[\s"'<>\\]/.test(v)||/[\u0000-\u001f]/.test(v))return '';
 if(/^(https?|horeyeus):\/\/[^\/?#]+/i.test(v))return v;
 if(/^[a-z][a-z0-9+.-]*:/i.test(v))return '';
 return/^[^\/?#:]+\.[^\/?#:]+/.test(v)?'https://'+v:'';}
function newtabOk(){const r=$('input[name=newtab]:checked'),m=$('#hp-msg'),i=$('#hp');
 if(!r||r.value!=='homepage'){if(m)m.textContent='';if(i)i.removeAttribute('aria-invalid');return true;}
 const u=cleanUrl(i?i.value:'');
 if(!u){if(m)m.textContent='Type the address of your page, for example https://example.com/';if(i){i.setAttribute('aria-invalid','true');i.focus();}return false;}
 if(i){i.value=u;i.removeAttribute('aria-invalid');}if(m)m.textContent='';return true;}
function summary(){const ul=$('#summary');if(!ul)return;ul.textContent='';
 const rows=[['Look',chosen('mode')+(chosen('use')?', '+chosen('use'):'')],['Search engine',chosen('engine')],
  ['Shortcuts',chosen('preset')],['Vim-style command bar',($('input[name=vim]')||{}).checked?'On':'Off'],
  ['New tabs',chosen('newtab')+(($('input[name=newtab]:checked')||{}).value==='homepage'?': '+(cleanUrl(($('#hp')||{}).value)||'(no address yet)'):'')],
  ['Reopen my tabs when PEROW starts',($('input[name=restore]')||{}).checked?'Yes':'No']];
 rows.forEach(r=>{const li=document.createElement('li'),d=document.createElement('div'),b=document.createElement('b'),s=document.createElement('span');
  b.textContent=r[0];s.textContent=r[1];d.appendChild(b);d.appendChild(s);li.appendChild(d);ul.appendChild(li);});}
function show(n){cur=Math.max(1,Math.min(LAST,n));
 STEPS.forEach((s,i)=>s.classList.toggle('active',i+1===cur));
 $$('.dots li').forEach((d,i)=>{d.classList.toggle('on',i+1===cur);d.classList.toggle('past',i+1<cur);});
 const c=$('#step-count');if(c)c.textContent='Step '+cur+' of '+LAST;
 if(stepName()==='done')summary();
 const h=$('.step.active h1');if(h)h.focus({preventScroll:true});}
function goHome(){setTimeout(()=>{location.href='perow://home/';},250);}
function finish(){
 if(!newtabOk()){show(NAMES.indexOf('newtab')+1);newtabOk();return;}
 // Only touched choices are sent. Order matters: the reskin switch first, so a colour mode chosen here is the last word.
 const use=(($('input[name=use]:checked')||{}).value)||START_USE;
 post('reskins_install:'+INSTALLED);
 post('reskin_switch:'+use);
 if(touched.look)post('cfg_theme:'+(resolvedMode()==='light'?'light':'obsidian'));
 if(touched.search){const e=$('input[name=engine]:checked');if(e)post('cfg_engine:'+e.value);}
 if(touched.shortcuts){const p=$('input[name=preset]:checked');if(p&&p.value!=='keep')post('kb_preset:'+p.value);
  const v=$('input[name=vim]');if(v&&v.checked!==START_VIM)post('cfg_vim_mode:'+(v.checked?'1':'0'));}
 if(touched.newtab){const n=$('input[name=newtab]:checked');if(n){if(n.value==='homepage')post('cfg_homepage:'+cleanUrl($('#hp').value));post('cfg_newtab:'+n.value);}}
 const rs=$('input[name=restore]');if(rs&&rs.checked!==START_RESTORE)post('cfg_restore_tabs:'+(rs.checked?'1':'0'));
 post('cfg_home_show:card-setup:0');// the walkthrough is done: its start page card goes away
 post('reskins_done');goHome();}
// A skipped step keeps what it had.
function resetStep(name){const s=STEPS[NAMES.indexOf(name)];if(!s)return;
 s.querySelectorAll('input').forEach(i=>{if(i.type==='radio'||i.type==='checkbox')i.checked=i.defaultChecked;else i.value=i.defaultValue;});
 touched[name]=false;if(name==='look')preview();if(name==='newtab')newtabOk();}
function next(){if(stepName()==='newtab'&&!newtabOk())return;if(cur>=LAST)finish();else show(cur+1);}
document.addEventListener('change',e=>{const t=e.target;if(!t||!t.name)return;touched[stepOf(t)]=true;if(t.name==='mode')preview();});
document.addEventListener('input',e=>{const t=e.target;if(!t||t.id!=='hp')return;touched.newtab=true;const r=$('input[name=newtab][value=homepage]');if(r)r.checked=true;});
document.addEventListener('click',e=>{const b=e.target&&e.target.closest?e.target.closest('button'):null;if(!b)return;
 if(b.hasAttribute('data-next'))next();
 else if(b.hasAttribute('data-skip')){resetStep(stepName());show(cur+1);}
 else if(b.hasAttribute('data-skip-setup'))post('reskins_done'),goHome();// leaves every setting as it is
 else if(b.hasAttribute('data-back'))show(cur-1);
 else if(b.hasAttribute('data-default-browser')){post(DEFAULT_BROWSER_MSG);const m=$('#defbrowser-msg');if(m)m.textContent=' Asked your system. PEROW will say whether it worked.';}
 else if(b.hasAttribute('data-finish'))finish();});
document.addEventListener('keydown',e=>{
 if(e.key==='Escape'&&cur>1){show(cur-1);return;}
 if(e.key==='Enter'&&!e.shiftKey&&!e.ctrlKey&&!e.metaKey&&!e.altKey){const tag=e.target&&e.target.tagName;
  if(tag==='BUTTON'||tag==='A'||tag==='TEXTAREA'||tag==='SELECT')return;// those use Enter themselves
  e.preventDefault();next();}});
// ?step=<name> opens that step (the import page links back to ?step=look).
// location.search is empty where the page is loaded from a string (Windows): the browser then sets window.__pageQuery.
function pageQuery(){return location.search||window.__pageQuery||'';}
(function(){let n='welcome';try{n=new URLSearchParams(pageQuery()).get('step')||'welcome';}catch(_){}
 const i=NAMES.indexOf(n);show(i<0?1:i+1);})();
)JS"
      << "</script></body></html>";
    return o.str();
}

// ==================== RESKINS PAGE ====================
inline std::string build_reskins_page_html(const UserConfig& cfg, bool first_run, const std::vector<std::string>* import_browsers = nullptr) {
    if (first_run) return build_onboarding_page_html(cfg, import_browsers);  // the first-run chooser is now the 4-step onboarding
    const ThemePalette pal = cfg.palette();
    std::string use = cfg.beta.preset;
    if (!beta::find_preset(use) || !cfg.beta.is_installed(use)) use = "classic";
    const bool voted = !cfg.beta.voted.empty();
    const std::string last_fav = reskin_last_favourite(cfg);
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>" << (first_run ? "Choose your look" : "Reskins") << " // PEROW</title><style>"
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
      << "<header class=\"page-head\"><div class=\"brand\">" << art::img("mascot/amazed", pal.is_light, 112, 91)
      << "<div><span class=\"eyebrow\">PEROW // by roman a. s. arco</span>"
      << "<h1>" << (first_run ? "Choose your look" : "Reskins") << "</h1>"
      << "<p>" << (first_run ? "Pick the reskins you want. You can switch any time in Settings &rarr; Reskins."
                             : "Install the reskins you like and switch between them. Original is always installed.") << "</p></div></div></header>"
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
    else o << "<a class=\"btn\" href=\"perow://settings/?tab=reskins\">Back to settings</a>";
    o << "<span id=\"status\" role=\"status\" aria-live=\"polite\"></span></div></form>"
      << "</main><script>"
      << "const IDS=" << beta::preset_ids_js() << ";const FIRST=" << (first_run ? "true" : "false") << ";"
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

// ==================== TOR BLOCKED PAGE AND START PAGE SCRIPT ====================
inline std::string build_tor_blocked_page_html(const UserConfig& cfg) {
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>Tor blocked // PEROW</title><style>" << page_base_css(cfg.palette()) << "</style></head><body>"
      << "<main class=\"page\"><header class=\"page-head\"><div><h1>Tor blocked</h1><p>Fail-closed: nothing was sent.</p></div></header>"
      << "<div class=\"card art-split\">" << art::img("error/blocked", cfg.palette().is_light, 180, 108) << "<div><p>The requested address has not been opened because Tor is not available. "
      << "Restore Tor and retry, or choose to open it over a normal (clearnet) connection.</p>"
      << "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"post('tor_retry')\">Retry Tor</button>"
      << "<button type=\"button\" class=\"btn\" onclick=\"post('tor_direct')\">Open directly (clearnet)</button></div></div></div></main>"
      << "<script>function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage("
      << ExtensionsManager::js_string_literal("@internal:" + cfg.bridge_token + ":") << "+m)}catch(_){}}</script></body></html>";
    return o.str();
}

inline const char* home_page_script_body() {
    return R"HOME(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function setEngine(e){engine=e;post('cfg_engine:'+e);document.querySelectorAll('[data-eng]').forEach(b=>{const active=b.dataset.eng===e;b.classList.toggle('active',active);b.setAttribute('aria-pressed',String(active));});}
function searchTarget(raw){
 const q=raw.trim();if(!q)return '';
 const low=q.toLowerCase();
 const pages=['home','bookmarks','settings','extensions','notes','downloads','history','account','passwords'];
 for(const p of pages)if(low==='about:'+p||low==='perow://'+p)return 'perow://'+p+'/';
 const map={ddg:'https://duckduckgo.com/?q=',wikipedia:'https://en.wikipedia.org/w/index.php?search=',scholar:'https://scholar.google.com/scholar?q=',brave:'https://search.brave.com/search?q=',startpage:'https://www.startpage.com/sp/search?query='};
 const bang=q.match(/^\?(w|s|b|ddg|sp)\s+([\s\S]*)$/i);
 if(bang){const keys={w:'wikipedia',s:'scholar',b:'brave',ddg:'ddg',sp:'startpage'};return map[keys[bang[1].toLowerCase()]]+encodeURIComponent(bang[2].trim()).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());}
 if(/^(https?:\/\/|file:\/\/|(perow|horeyeus|prowseir):\/\/)/i.test(q)||low==='about:blank')return q;
 const authority=low.split(/[/?#]/)[0];
 const match=authority.match(/^(localhost|127\.0\.0\.1|\[[0-9a-f:.]+\]|[a-z0-9-]+(?:\.[a-z0-9-]+)+)(?::([0-9]{1,5}))?$/i);
 if(match&&!/[\s<>"'\\]/.test(q)&&(!match[2]||(+match[2]>0&&+match[2]<=65535))&&validSearchHost(match[1])){const local=['localhost','127.0.0.1','[::1]'].includes(match[1]);return (local?'http://':'https://')+q;}
 const words=encodeURIComponent(q).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());
 if(engine==='custom'&&typeof CUSTOM_SEARCH==='string'&&CUSTOM_SEARCH)return CUSTOM_SEARCH.replace('%s',words);
 return (map[engine]||map.ddg)+words;
}
function validSearchHost(host){if(host==='localhost')return true;if(host.startsWith('[')){try{return host.includes(':')&&new URL('https://'+host).hostname.length>0;}catch(_){return false;}}return host.length<=253&&host.split('.').every(label=>label.length>0&&label.length<=63&&!label.startsWith('-')&&!label.endsWith('-'));}
function goSearch(){const q=document.getElementById('q');const target=q?searchTarget(q.value):'';if(target)location.href=target;return false;}
function filterBookmarks(){const query=document.getElementById('bookmark-filter').value.trim().toLocaleLowerCase();let visible=0;document.querySelectorAll('[data-bookmark]').forEach(row=>{row.hidden=!row.textContent.toLocaleLowerCase().includes(query);if(!row.hidden)visible++;});document.getElementById('bookmark-count').textContent=visible+' shown';document.getElementById('no-matches').hidden=visible!==0;}
document.addEventListener('keydown',e=>{if(e.ctrlKey||e.metaKey||e.altKey||e.isComposing)return;const el=e.target;if(el.closest&&el.closest('input,textarea,select,[contenteditable="true"],button,a'))return;if(e.key==='/'){const q=document.getElementById('q');if(q){e.preventDefault();q.focus();}}});
)HOME";
}


// ==================== START PAGE SEARCH SUGGESTIONS ====================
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
const LABEL={past:'Past search',page:'Page',bookmark:'Bookmark',rec:'Suggested',calc:'Answer'};
const ICON={
 past:'<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
 page:'<circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18"/>',
 bookmark:'<path d="M12 3l2.8 5.8 6.2.9-4.5 4.4 1.1 6.2L12 17.3 6.4 20.3l1.1-6.2L3 9.7l6.2-.9z"/>',
 rec:'<circle cx="11" cy="11" r="6.5"/><path d="M16 16l5 5"/>',
 calc:'<path d="M5 9h14M5 15h14"/>'};
function shown(e){const web=/^https?:\/\//i.test(e.v||'');if(e.t==='page'&&web)return e.v;if(e.t==='bookmark'&&web&&e.l!==e.v)return e.l+'  \u2014  '+e.v;return e.l;}
let rows=[],active=-1;
function close(){box.classList.remove('open');input.setAttribute('aria-expanded','false');input.removeAttribute('aria-activedescendant');active=-1;}
function mark(){box.querySelectorAll('.hy-sg').forEach((li,i)=>{const on=i===active;li.classList.toggle('active',on);li.setAttribute('aria-selected',String(on));if(on){input.setAttribute('aria-activedescendant',li.id);li.scrollIntoView({block:'nearest'});}});if(active<0)input.removeAttribute('aria-activedescendant');}
// A sum or a conversion (quickAnswer, quick_answers.hpp): choosing its row keeps the result in the box, selected.
function answerFor(v){return typeof quickAnswer==='function'?quickAnswer(v):null;}
function choose(i){const e=rows[i];if(!e)return;input.value=e.v;close();if(e.t==='calc'){input.focus();input.select();return;}goSearch();}
// Live suggestions from the search provider (WEB_SUG: the setting is on and Tor mode is off). The page only
// posts the typed text; the browser fetches and answers with hyWebSug(text,[...]). Same merge rule as
// suggest_merge_web (web_suggest.hpp): local past/page/bookmark rows first (at most 4), then the web rows.
function norm(s){return low(s).replace(WSE,'').replace(WS,' ');}
function webWanted(v){const t=norm(v);if(t.length<2||t.length>256||answerFor(v))return false;return !['perow://','goudp://','go://','file:','about:','?w','?s','?b'].some(p=>t.startsWith(p));}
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
 const local=suggest(input.value,8),ans=answerFor(input.value);
 if(ans){local.unshift({t:'calc',l:ans.label,v:ans.value});if(local.length>8)local.length=8;}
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
// perow://home/?q=<text> fills the box and opens the list; it never searches by itself.
let asked='';try{asked=new URLSearchParams(location.search||window.__pageQuery||'').get('q')||'';}catch(_){}
if(asked){input.value=asked;input.focus();input.setSelectionRange(input.value.length,input.value.length);render();}
});
)SUGG";
}

inline std::string driftline_panel_html() {
    return R"DLP(<div id="driftline" class="dlp" role="dialog" aria-modal="true" aria-labelledby="dlp-title" hidden onclick="if(event.target===this)hideDriftline()">
<form class="dlp-card" onsubmit="return openDriftline()">
<div class="dlp-head">)DLP" + art::img("drift/welcome", false, 144, 144) + R"DLP(<div><h2 id="dlp-title">Driftline</h2>
<p>Private conversations with Driftline. Paste a chat address to join:</p></div></div>
<label class="sr-only" for="dlp-url">Server address</label>
<input id="dlp-url" type="text" autocomplete="off" spellcheck="false" placeholder="goudp://host:port/fingerprint">
<p class="dlp-err" id="dlp-err" role="alert"></p>
<div class="dlp-row"><button type="submit" class="dlp-go">Open chat</button><button type="button" onclick="hideDriftline()">Close</button></div>
<h3 class="dlp-h">)DLP" + art::img("drift/account", false, 28, 28) + R"DLP(Find someone</h3>
<div class="dlp-row"><label class="sr-only" for="dlp-find">PEROW account name</label><input id="dlp-find" type="text" autocomplete="off" spellcheck="false" placeholder="PEROW account name" maxlength="40"><button type="button" onclick="findDriftline()">Find</button></div>
<div id="dlp-found" aria-live="polite"></div>
<details><summary>More options</summary><h3 class="dlp-h">)DLP" + art::img("drift/share", false, 28, 28) + R"DLP(Your own server</h3>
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
.dlp-row input{flex:1;min-width:0}.dlp-h{margin:8px 0 0;font-size:15px;font-weight:600;display:flex;align-items:center;gap:8px}.dlp-head{display:flex;align-items:center;gap:16px}.dlp-head .art{flex:none;width:144px}@media(max-width:520px){.dlp-head .art{width:96px}}#dlp-found a{display:block;margin:4px 0}#dlp-found .dlp-dm{font-weight:600}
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

// ==================== HOME PROGRESS CARD ====================
// Home progress card (streak ring, week ring, badge ring, badge chips). Local stats only.
inline const char* home_progress_css() {
    return R"CSS(
.prog{margin:var(--s5) 0 0;padding:var(--s4) var(--s5);background:var(--panel);border:1px solid var(--border);border-radius:var(--r,var(--r-lg));box-shadow:var(--e1);font-family:var(--f,var(--font))}
.prog-head{display:flex;align-items:center;justify-content:space-between;gap:var(--s3);margin:0 0 var(--s3)}
.prog-head h2{margin:0;font-size:var(--t-lead);line-height:1.25;font-weight:600;color:var(--fg);display:flex;align-items:center;gap:8px}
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
.bdg{display:inline-flex;align-items:center;gap:var(--s2);min-height:48px;padding:0 var(--s3) 0 var(--s2);border:1px solid var(--border);border-radius:var(--r-pill);font-size:var(--t-cap);font-weight:500;color:var(--muted)}
.bdg .art{flex:none;width:36px;height:36px}.bdg.locked .art{filter:grayscale(1);opacity:.45}
.bdg.got{border-color:var(--accent);color:var(--fg)}
.bdg.locked{border-style:dashed}
.bdg .new{padding:0 var(--s2);border:1px solid var(--ok);border-radius:var(--r-pill);background:transparent;color:var(--fg);font-size:var(--t-cap);font-weight:600}
.prog-note{margin:var(--s3) 0 0;font-size:var(--t-cap);color:var(--muted)}
@media(max-width:760px){.rings{grid-template-columns:1fr}.prog{padding:var(--s4)}}
@media(prefers-reduced-motion:no-preference){.ring{animation:hy-pop var(--m-slow) var(--ease-out) both}.ring-item:nth-child(2) .ring{animation-delay:60ms}.ring-item:nth-child(3) .ring{animation-delay:120ms}.bdg.got{transition:transform var(--m-fast) var(--ease-out),box-shadow var(--m-fast) var(--ease-out)}.bdg.got:hover{transform:translateY(-2px);box-shadow:0 0 0 4px var(--glow)}.bdg.is-new .art{animation:hy-pop var(--m-slow) var(--ease-out) 200ms both}}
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
    const std::string sub2 = "Days you used PEROW in the last 7";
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
    out << "<section class=\"prog\" aria-labelledby=\"prog-h\"><div class=\"prog-head\"><h2 id=\"prog-h\">" << art::img("deco/sparkle", false, 24, 24) << "Your progress</h2>"
        << "<span><a href=\"perow://settings/?tab=privacy\">Progress settings</a>"
        << "<a href=\"#\" role=\"button\" data-hide-card=\"progress\">Hide this card</a></span></div><div class=\"rings\">"
        << ring(p1, std::to_string(cur), title1, sub1, label1)
        << ring(p2, std::to_string(w), title2, sub2, label2)
        << ring(p3, std::to_string(earned), title3, sub3, label3)
        << "</div><ul class=\"badges\" aria-label=\"Badges\">";
    const auto badge_art_name = [](const std::string& id) -> std::string {
        if (id == "first_day") return "sun";
        if (id == "streak7") return "shield";
        if (id == "streak30") return "moon";
        if (id == "days30") return "check";
        if (id == "pages100") return "globe";
        if (id == "bookmarks10") return "book-open";
        if (id == "make_it_yours") return "wand";
        return "star";  // streak3 and any other badge
    };
    for (size_t i = 0; i < badges.size(); ++i) {
        const EngagementBadge& b = badges[i];
        const bool is_new = engagement_badge_new(b.id, s, today);
        const std::string rule = html_escape(b.rule);
        out << "<li class=\"" << (got[i] ? "bdg got" : "bdg locked") << (is_new ? " is-new" : "") << "\" title=\"" << rule << "\">"
            << art::img("badge/" + badge_art_name(b.id), false, 36, 36)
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

// Start page background: a colour or the saved picture (Settings -> Start page), over the theme colour.
inline std::string home_background_css(const UserConfig& cfg) {
    std::string css;
    if (!cfg.home_background.empty()) css += "body{background:" + cfg.home_background + "}";
    // Scene artwork (Settings -> Start page) wins over a saved picture; the scene follows the light or dark theme.
    std::string img;
    if (UserConfig::valid_home_art(cfg.home_art)) img = art::data_uri("scene/" + cfg.home_art, cfg.palette().is_light);
    else if (cfg.home_background_image) img = UserConfig::load_background_image(UserConfig::home_background_path());
    if (!img.empty())
        css += "body{background:var(--bg) url(\"" + img + "\") center/cover fixed no-repeat}"
                   ".hero h1{text-shadow:0 1px 3px color-mix(in srgb,var(--bg) 80%,transparent)}"
                   ".home-nav,.hint,.home-foot,.tile-label{background:color-mix(in srgb,var(--bg) 84%,transparent);border-radius:8px}"
                   ".hint{width:fit-content;margin-left:auto;margin-right:auto;padding:4px 12px}.home-nav{padding:4px}"
                   ".tile-label{padding:0 8px;color:var(--fg)}.home-foot{border-top:0;padding-top:16px;padding-bottom:16px;margin-bottom:16px;border-radius:12px}";
    if (!img.empty()) css += page_outline_off_css();  // the artwork or picture is the background, not the outline
    return css;
}

// "Hide this card" at the bottom of a start page card. The click handler (home script) posts the existing cfg_home_show message
// ("tools:0" or "driftline:0": the Settings switch itself; "card-<id>:0" for cards without a switch) and removes the card; Settings -> Start page -> "Show hidden cards" brings back the cards that have no switch.
inline std::string home_hide_card_row(const std::string& id) {
    return "<div class=\"row\"><span class=\"row-desc\">You can show it again in Settings.</span><button type=\"button\" class=\"btn btn-ghost btn-sm\" data-hide-card=\"" + id +
           "\">Hide this card</button></div>";
}

// Extensions card of the reskins' start pages: a switch and the extension's own buttons per row.
inline std::string home_extensions_card_html(const std::vector<HoreyeusExtension>* exts, bool open) {
    std::ostringstream o;
    o << "<details class=\"card home-ext\"" << (open ? " open" : "") << "><summary>Extensions</summary>";
    if (!exts || exts->empty()) {
        o << "<div class=\"row\"><div><span class=\"row-title\">No extensions yet</span><span class=\"row-desc\">Add tools that change how websites look and work.</span></div>"
             "<a class=\"btn\" href=\"perow://extensions/\">Add extensions</a></div>" << home_hide_card_row("extensions") << "</details>";
        return o.str();
    }
    for (const auto& e : *exts) {
        std::string sub = e.dock_subtitle;
        if (sub.empty()) {
            sub = ExtensionsManager::printable_ascii_or_utf8(e.description, 60);
            if (ExtensionsManager::printable_ascii_or_utf8(e.description, 100000).size() > sub.size()) sub += "...";
        }
        const std::string name = html_escape(e.name.empty() ? e.id : e.name), id = html_escape(e.id);
        o << "<div class=\"row\"><div><span class=\"row-title\">" << name << "</span><span class=\"row-desc\">" << html_escape(sub)
          << "</span></div><div class=\"row-ctl\">";
        for (const auto& [aid, label] : e.dock_actions) {
            o << "<button type=\"button\" class=\"btn btn-sm\" data-ext-action=\"" << html_escape(aid) << "\" data-ext-id=\"" << id << "\""
              << (e.enabled ? "" : " disabled") << ">" << html_escape(label) << "</button>";
        }
        o << "<label class=\"switch\"><span class=\"sr-only\">Enable " << name << "</span><input type=\"checkbox\" role=\"switch\" data-ext-toggle data-ext-id=\"" << id
          << "\"" << (e.enabled ? " checked" : "") << "><span class=\"track\"></span></label></div></div>";
    }
    o << "<div class=\"row\"><span class=\"row-desc\">Actions run on your most recent website tab.</span><a class=\"btn btn-sm\" href=\"perow://extensions/\">Manage extensions</a></div>" << home_hide_card_row("extensions") << "</details>";
    return o.str();
}

inline const char* home_extensions_script() {
    return R"JS(
document.addEventListener('click',function(e){const t=e.target&&e.target.closest?e.target.closest('[data-ext-toggle],[data-ext-action]'):null;if(!t||t.disabled)return;const id=t.dataset.extId||'';if(!/^[a-z0-9_-]{1,64}$/.test(id))return;
if(t.hasAttribute('data-ext-toggle')){post('ext_toggle:'+id);setTimeout(function(){location.reload();},180);return;}
const act=t.dataset.extAction||'';if(!/^[a-z0-9_-]{1,24}$/.test(act))return;post('ext_action:'+id+':'+act);});
)JS";
}

// ==================== START PAGE TIPS ====================
// One short tip under the search box, a different one on each load, with a "Hide tips" link. Plain text and <kbd> only (trusted, built here).
// The link posts the existing cfg_home_show message ("tips:0"); Settings -> Start page has the switch that brings the tips back (show_tips).
inline std::vector<std::string> home_tips(bool apple = kShortcutsUseMacKeys) {
    auto key = [&](const char* combo) { return "<kbd>" + html_escape(shortcut_text(combo, apple)) + "</kbd>"; };
    return {
        "Tip: " + key("Ctrl+K") + " opens Quick find for tabs, actions and bookmarks",
        "Tip: " + key("Ctrl+Shift+T") + " reopens the tab you closed last",
        "Tip: " + key("Ctrl+L") + " jumps to the address bar",
        "Tip: type a search keyword and your words in the address bar, for example <kbd>w cats</kbd>, to search one site",
        "Tip: " + key("Ctrl+Shift+Delete") + " clears your browsing data"};
}

// The next tip to show: every load takes the following one, starting at a different tip on each run of the browser.
inline size_t home_next_tip_index() {
    static std::atomic<size_t> counter{static_cast<size_t>(std::time(nullptr))};
    return counter.fetch_add(1) % home_tips().size();
}

// "" when the tips are off. Same look as the keyboard hint above it (class hint, kbd, a plain link).
inline std::string home_tip_html(const UserConfig& cfg, size_t index, bool apple = kShortcutsUseMacKeys) {
    if (!cfg.show_tips) return std::string();
    const auto tips = home_tips(apple);
    return "<p class=\"hint home-tip\" id=\"home-tip\">" + tips[index % tips.size()] +
           " &nbsp;&middot;&nbsp; <a href=\"#\" role=\"button\" onclick=\"return hideTips()\">Hide tips</a></p>";
}

// Placeholder of the start page search box: names the search engine in use ("Search with DuckDuckGo or type an address").
// A custom engine has no name worth showing, so it gets the plain text.
inline std::string home_search_placeholder(const std::string& engine_label, bool custom = false) {
    if (custom || engine_label.empty()) return "Search or type an address";
    return "Search with " + engine_label + " or type an address";
}

inline std::string build_home_page_html(const BookmarkManager& bm,
                                        const UserConfig& cfg,
                                        const PrivacyManager* pm = nullptr,
                                        const AccountSession& acc = AccountSession(),
                                        const std::vector<HoreyeusExtension>* exts = nullptr,
                                        const EngagementStats* eng = nullptr,
                                        const std::set<std::string>* icon_hosts = nullptr,
                                        const std::vector<std::string>* import_browsers = nullptr) {
    // Start page layout of the reskin ("" for the classic page).
    const std::string layout_css = home_layout_css(cfg.beta.get(beta::kHome));
    const std::string layout = layout_css.empty() ? std::string() : cfg.beta.get(beta::kHome);
    const char* card_open = layout == "stage" ? "" : " open";  // the one-column page starts with quiet, closed cards
    const auto pal = cfg.palette();
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Start page // PEROW</title><style>" << page_base_css(pal)
        << R"HOME(
.home{min-height:100vh;display:flex;flex-direction:column}
.home-top{display:flex;align-items:center;justify-content:space-between;gap:16px;flex-wrap:wrap;padding:16px 32px}
.home-brand{display:flex;align-items:center;gap:8px;font-size:15px;font-weight:600;color:var(--fg);text-decoration:none}
.home-nav{display:flex;gap:4px;flex-wrap:wrap;align-items:center}.home-nav .btn{gap:8px;padding:0 12px;min-height:36px}.home-nav .ni{width:16px;height:16px;color:var(--muted)}
.home-main{flex:1;width:100%;max-width:960px;margin:0 auto;padding:0 32px 32px}
.hero{padding-top:max(32px,calc(30vh - 80px));text-align:center}
.hero h1{font-size:40px;line-height:1.15;font-weight:600;letter-spacing:-.02em}
.hero-art{width:128px;margin:0 auto 8px}.hero:has(.hero-art){padding-top:max(16px,calc(30vh - 190px))}@media(max-height:640px){.hero-art{display:none}}
.searchpill{position:relative;display:flex;align-items:center;gap:8px;height:56px;max-width:640px;margin:24px auto 0;padding:0 8px;border:1px solid var(--border);border-radius:999px;background:var(--panel)}
.searchpill:focus-within{border-color:var(--accent);box-shadow:0 0 0 3px color-mix(in srgb,var(--accent) 30%,transparent)}
.searchpill input{flex:1;min-width:0;height:40px;min-height:0;padding:0 8px;border:0;border-radius:0;background:transparent;box-shadow:none;font-size:15px;color:var(--fg)}
.searchpill input:focus{border:0;box-shadow:none;outline:0}
.eng{position:static}
.eng-badge{list-style:none;display:inline-flex;align-items:center;height:40px;padding:0 16px;border-radius:999px;background:var(--bar);color:var(--muted);font-size:13px;font-weight:500;cursor:pointer;white-space:nowrap;gap:8px}
.eng-badge::-webkit-details-marker{display:none}.eng-badge::after{content:"";width:6px;height:6px;margin-top:-3px;border-right:1.5px solid currentColor;border-bottom:1.5px solid currentColor;transform:rotate(45deg)}
.eng[open] .eng-badge{color:var(--fg)}
.eng-menu{position:absolute;left:8px;top:calc(100% + 8px);z-index:10;min-width:200px;padding:8px;display:grid;gap:2px;background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card);box-shadow:0 8px 24px rgba(0,0,0,.28);text-align:left}
.eng-opt{display:flex;justify-content:space-between;align-items:center;min-height:36px;padding:0 12px;border:0;border-radius:var(--r-ctl);background:transparent;color:var(--fg);font:500 13px var(--font);cursor:pointer}
.eng-opt:hover{background:var(--bar)}.eng-opt.active{color:var(--accent)}.eng-opt.active::after{content:"\2713"}
.go{flex:none;display:grid;place-items:center;width:40px;height:40px;padding:0;border:0;border-radius:999px;background:var(--accent);color:var(--accent-fg);font-size:18px;cursor:pointer}
.go:hover{filter:brightness(1.08)}
.hint{margin:12px 0 0;font-size:12px;color:var(--muted)}
.tiles{display:flex;flex-wrap:wrap;justify-content:center;gap:16px;max-width:720px;margin:32px auto 0}
.tile{position:relative}
.tile-x{position:absolute;top:-6px;right:6px;display:grid;place-items:center;width:20px;height:20px;border-radius:999px;background:var(--panel);border:1px solid var(--border);color:var(--muted);font-size:14px;line-height:1;cursor:pointer;opacity:0}
.tile:hover .tile-x,.tile:focus-within .tile-x{opacity:1}.tile-x:hover,.tile-x:focus-visible{color:var(--fg);border-color:var(--accent)}
.layout-board .tile-x{top:50%;right:12px;margin-top:-10px}
.tile-btn{position:absolute;top:-8px;left:0;display:grid;place-items:center;width:24px;height:24px;border-radius:999px;background:var(--panel);border:1px solid var(--border);color:var(--muted);cursor:pointer;opacity:0}
.tile-btn .ni{width:14px;height:14px}.tile-own .tile-btn{left:auto;right:0}
.tile-x{top:-8px;right:0;width:24px;height:24px}
.tile:hover .tile-btn,.tile:focus-within .tile-btn{opacity:1}.tile-btn:hover,.tile-btn:focus-visible{color:var(--fg);border-color:var(--accent)}
@media(hover:none){.tile-x,.tile-btn{opacity:1}}
.layout-board .tile-x{margin-top:-12px}.layout-board .tile-btn{top:50%;left:auto;right:40px;margin-top:-12px}.layout-board .tile-own .tile-btn{right:12px}
.tile-add{padding:0;border:0;background:transparent;font:400 12px/1.5 var(--font);cursor:pointer}.tile-add .tile-icon{border-style:dashed;color:var(--muted)}
.sites-none{margin-top:24px;text-align:center}.hl .sites-none{margin-top:0;text-align:left}.sites-none .btn{margin-top:12px}
.site-form{flex:0 0 100%;grid-column:1/-1;width:100%;margin-top:8px;text-align:left}.site-form .card{max-width:480px;margin:0 auto}.hl .site-form .card{margin:0}
.site-form label{display:block;margin:12px 0 4px}.site-form p{margin:4px 0 0}.site-form .actions{margin-top:16px}.site-err{color:var(--danger);font-size:13px}.site-err:empty{display:none}
.toast a{color:var(--accent);font-weight:600;cursor:pointer}
.home-cards{display:grid;grid-template-columns:1fr;gap:16px;margin-top:40px;align-items:start}
@media(min-width:960px){.home-cards{grid-template-columns:1fr 1fr}}
.home-cards .card{margin:0}
.row-ico{flex:none;display:grid;place-items:center;width:36px;height:36px;border-radius:var(--r-ctl);background:var(--bar);color:var(--accent)}
.home-cards .row>.grow{flex:1 1 160px;min-width:0}.home-cards .row>.art{flex:none}
.home-link{color:var(--fg);text-decoration:none;cursor:pointer}
.home-link:hover .row-title{color:var(--accent)}
.home-link .go-arrow{color:var(--muted);font-size:15px}
.home-foot{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:16px;max-width:960px;width:100%;margin:0 auto;padding:16px 32px 32px;border-top:1px solid var(--border);font-size:12px;color:var(--muted)}
.home-foot .creator-arch{width:150px}
@media(max-width:640px){.home-top,.home-main,.home-foot{padding-left:16px;padding-right:16px}.hero h1{font-size:28px}}
@media (prefers-reduced-motion:no-preference){.eng-menu{animation:eng-in var(--ease-pop) ease-out}@keyframes eng-in{from{opacity:0;transform:translateY(-4px)}to{opacity:1;transform:none}}.eng-opt,.go,.eng-badge{transition:background-color var(--ease-hover) ease-out,color var(--ease-hover) ease-out,filter var(--ease-hover) ease-out}}
)HOME"
        << home_suggest_css() << home_progress_css() << bookmark_icon_css() << layout_css << home_background_css(cfg) << "</style><script>"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const CUSTOM_SEARCH=" << ExtensionsManager::js_string_literal(UserConfig::valid_custom_search_url(cfg.custom_search_url) ? cfg.custom_search_url : std::string()) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "const SUGGEST_DATA=" << home_suggest_data_json(bm, pm) << ";"
        << "const WEB_SUG=" << ((cfg.web_suggestions_enabled && !cfg.tor_whole_browser && cfg.search_engine != "custom") ? "true" : "false") << ";"
        << home_page_script_body() << quick_answers::script() << home_suggest_script() << (layout.empty() ? "" : home_extensions_script())
        << R"HOME(
function pickEngine(e,label){setEngine(e);const b=document.getElementById('eng-badge');if(b)b.textContent=label;const d=document.getElementById('eng');if(d)d.open=false;document.getElementById('q').focus();}
document.addEventListener('click',e=>{const d=document.getElementById('eng');if(d&&d.open&&!d.contains(e.target))d.open=false;});
document.addEventListener('keydown',e=>{if(e.key==='Escape'){const d=document.getElementById('eng');if(d&&d.open){d.open=false;document.getElementById('q').focus();}}});
// Hide tips: the link under the search box posts the cfg_home_show switch with tips:0 and drops the tip at once.
function hideTips(){post('cfg_home_show:tips:0');const t=document.getElementById('home-tip');if(t)t.remove();return false;}
// Hide a card: "Hide this card" posts the cfg_home_show switch (tools:0 / driftline:0 for the two cards that have a Settings switch,
// card-<id>:0 for the others) and removes the card at once.
document.addEventListener('click',e=>{const b=e.target&&e.target.closest?e.target.closest('[data-hide-card]'):null;if(!b)return;e.preventDefault();
 const id=b.dataset.hideCard||'';if(!/^[a-z]{1,16}$/.test(id))return;post('cfg_home_show:'+(id==='tools'||id==='driftline'?id:'card-'+id)+':0');const c=b.closest('details.card,section.prog');if(c)c.remove();});
// Remove a top site: the x on a tile hides it; Undo stays for 5 seconds. Both post the same message.
const TOP_SITE_MSG='top-site-hide';let tsTimer=0,tsLast=null;
function tsPost(host,undo){post(TOP_SITE_MSG+':'+JSON.stringify(undo?{host:host,undo:true}:{host:host}));}
function tsHide(x){const tile=x.closest('.tile'),host=x.dataset.host||'';if(!tile||!host)return;
 if(tsLast&&tsLast.tile!==tile)tsLast.tile.remove();
 tile.hidden=true;tsLast={tile:tile,host:host};tsPost(host,false);
 const bar=document.getElementById('tile-undo'),msg=document.getElementById('tile-undo-msg');
 if(msg)msg.textContent=host;if(bar)bar.hidden=false;
 clearTimeout(tsTimer);tsTimer=setTimeout(()=>{if(bar)bar.hidden=true;if(tsLast){tsLast.tile.remove();tsLast=null;}},5000);}
function tsUndo(){if(!tsLast)return;clearTimeout(tsTimer);tsLast.tile.hidden=false;tsPost(tsLast.host,true);tsLast=null;const bar=document.getElementById('tile-undo');if(bar)bar.hidden=true;}
)HOME"
        << start_tiles::script()
        << R"HOME(
document.addEventListener('click',e=>{const x=e.target&&e.target.closest?e.target.closest('.tile-x'):null;if(x){e.preventDefault();e.stopPropagation();tsHide(x);return;}
 const u=e.target&&e.target.closest?e.target.closest('#tile-undo-btn'):null;if(u){e.preventDefault();tsUndo();}},true);
// Keyboard use of the start page: Tab reaches every top site and tool row, the arrow keys, Home and End move between them, Enter opens one.
function navItems(t){return Array.from(document.querySelectorAll(t.classList.contains('tile')?'.tiles .tile':'.home-cards a.home-link')).filter(x=>!x.hidden&&x.offsetParent!==null);}
function navNext(items,i,key){if(key==='Home')return 0;if(key==='End')return items.length-1;
 if(key==='ArrowRight')return Math.min(items.length-1,i+1);if(key==='ArrowLeft')return Math.max(0,i-1);
 const r=items[i].getBoundingClientRect(),cx=r.left+r.width/2,dn=key==='ArrowDown';let best=-1,bt=1e9,bx=1e9;
 items.forEach((x,j)=>{if(j===i)return;const q=x.getBoundingClientRect();if(dn?q.top<r.bottom-4:q.bottom>r.top+4)return;const dt=Math.abs(q.top-r.top),dx=Math.abs(q.left+q.width/2-cx);if(dt<bt-4||(Math.abs(dt-bt)<=4&&dx<bx)){best=j;bt=dt;bx=dx;}});
 return best<0?i:best;}
document.addEventListener('keydown',e=>{if(e.ctrlKey||e.metaKey||e.altKey||e.shiftKey||!/^(Arrow(Left|Right|Up|Down)|Home|End)$/.test(e.key))return;
 const t=e.target&&e.target.closest?e.target.closest('.tiles .tile,.home-cards a.home-link'):null;if(!t||(e.target.classList&&e.target.classList.contains('tile-x')))return;
 const items=navItems(t),i=items.indexOf(t);if(i<0)return;e.preventDefault();items[navNext(items,i,e.key)].focus();});
document.addEventListener('keydown',e=>{if(e.key!=='Enter'&&e.key!==' ')return;const x=e.target&&e.target.classList&&e.target.classList.contains('tile-x')?e.target:null;if(x){e.preventDefault();e.stopPropagation();tsHide(x);}},true);
</script></head>)HOME"
        << (layout.empty() ? std::string("<body>") : "<body class=\"hl layout-" + layout + "\">")
        << R"HOME(<div class="home"><header class="home-top"><a class="home-brand" href="perow://home/" aria-label="PEROW home">)HOME"
        << build_horeyeus_mark_svg(32, cfg.brand_logo)
        << R"HOME(<span>PEROW</span></a><nav class="home-nav" aria-label="Workspace"><a class="btn btn-ghost btn-sm" href="perow://bookmarks/">)HOME"
        << page_icon("bookmark") << "Bookmarks"
        << R"HOME(</a><a class="btn btn-ghost btn-sm" href="perow://history/">)HOME" << page_icon("clock") << "History"
        << R"HOME(</a><a class="btn btn-ghost btn-sm" href="perow://downloads/">)HOME" << page_icon("download") << "Downloads"
        << R"HOME(</a><a class="btn btn-ghost btn-sm" href="perow://account/">)HOME" << page_icon("user")
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Sign in"))
        << R"HOME(</a><a class="btn btn-ghost btn-sm" href="perow://settings/">)HOME" << page_icon("sliders") << "Settings"
        << R"HOME(</a></nav></header>
<main class="home-main"><section class="hero" )HOME"
        << (cfg.home_show_greeting ? "aria-labelledby=\"greet\">" : "aria-label=\"Search\">");
    if (cfg.home_show_greeting) {
        std::time_t now = std::time(nullptr);
        std::tm lt{};
#if defined(_WIN32)
        localtime_s(&lt, &now);
#else
        localtime_r(&now, &lt);
#endif
        const char* greeting = lt.tm_hour < 5 ? "Good evening" : lt.tm_hour < 12 ? "Good morning" : lt.tm_hour < 18 ? "Good afternoon" : "Good evening";
        if (cfg.home_art.empty() && !cfg.home_background_image) {
            const char* mascot = lt.tm_hour < 5 ? "mascot/asleep" : lt.tm_hour < 12 ? "mascot/welcome" : lt.tm_hour < 18 ? "mascot/browsing" : "mascot/listening";
            out << "<div class=\"hero-art\">" << art::img(mascot, pal.is_light, 128, 104) << "</div>";
        }
        out << "<h1 id=\"greet\">" << greeting << "</h1>";
    }
    std::string engine_label = "DuckDuckGo";
    const std::string cur_engine = cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine;
    const std::vector<std::pair<std::string, std::string>> engines = {
        {"ddg", "DuckDuckGo"}, {"brave", "Brave"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"}};
    std::vector<std::pair<std::string, std::string>> engine_list = engines;
    if (UserConfig::valid_custom_search_url(cfg.custom_search_url)) engine_list.push_back({"custom", search_presets::label_for(cfg.custom_search_url, "Custom")});
    for (const auto& [k, l] : engine_list) if (k == cur_engine) engine_label = l;
    out << "<form class=\"searchpill\" role=\"search\" onsubmit=\"return goSearch();\">"
        << "<details class=\"eng\" id=\"eng\"><summary class=\"eng-badge\" id=\"eng-badge\" aria-label=\"Search engine\">" << engine_label << "</summary><div class=\"eng-menu\" role=\"group\" aria-label=\"Search with\">";
    for (const auto& [key, label] : engine_list) {
        const bool active = cur_engine == key;
        out << "<button type=\"button\" class=\"eng-opt" << (active ? " active" : "") << "\" data-eng=\"" << key
            << "\" aria-pressed=\"" << (active ? "true" : "false") << "\" onclick=\"pickEngine('" << key << "','" << label << "')\">" << label << "</button>";
    }
    out << "</div></details>"
        << "<label class=\"sr-only\" for=\"q\">Search the web or enter a web address</label>"
        << "<input id=\"q\" type=\"text\" autocomplete=\"off\" spellcheck=\"false\" placeholder=\"" << html_escape(home_search_placeholder(engine_label, cur_engine == "custom" && engine_label == "Custom")) << "\">"
        << "<button class=\"go\" type=\"submit\" aria-label=\"Search\" title=\"Search\">&rarr;</button>" << home_suggest_markup(cfg.suggestion_animation_enabled) << "</form>"
        << "<p class=\"hint\"><kbd>/</kbd> Focus search &nbsp;&middot;&nbsp; <kbd>?w</kbd> Wikipedia &nbsp; <kbd>?s</kbd> Scholar &nbsp; <kbd>?b</kbd> Brave &nbsp; <kbd>?sp</kbd> Startpage</p>"
        << home_tip_html(cfg, home_next_tip_index()) << "</section>";

    // Top sites: the user's own tiles, then bookmarks and visited sites as chosen in Settings (top_sites.hpp).
    if (cfg.home_show_sites) {
        std::ostringstream tiles;
        size_t n = 0;
        const std::vector<start_tiles::Tile> own = start_tiles::parse(cfg.home_pins);  // the user's own sites come first
        std::set<std::string> own_hosts;  // no automatic tile for a site the user already keeps
        for (const auto& t : own) own_hosts.insert(UserConfig::normalize_top_site_host(PrivacyManager::extract_site_host(t.url)));
        own_hosts.erase(std::string());
        auto is_own = [&](const std::string& url) {
            return own_hosts.count(UserConfig::normalize_top_site_host(PrivacyManager::extract_site_host(url))) > 0;
        };
        // `pin` is the place of an own site in its list, -1 for an automatic tile.
        auto add_tile = [&](const std::string& url, const std::string& label, bool bookmarked = false, int pin = -1) {
            const bool ico = bookmarked && bookmark_has_icon(icon_hosts, url);
            // Bookmarks and history are user data: never turn executable schemes into links.
            const std::string target = normalize_browser_input(url, cfg);
            const std::string host = UserConfig::normalize_top_site_host(PrivacyManager::extract_site_host(url));
            tiles << "<a class=\"tile" << (pin >= 0 ? " tile-own" : "") << "\" tabindex=\"0\" href=\"" << html_escape(target) << "\" title=\"" << html_escape(label) << "\"";
            if (pin >= 0)
                tiles << " data-pin-url=\"" << html_escape(url) << "\" data-pin-name=\"" << html_escape(label) << "\" data-pin-i=\"" << pin << "\" data-pin-n=\"" << own.size() << "\"";
            tiles << "><span class=\"tile-icon" << (ico ? " has-ico" : "") << "\" aria-hidden=\"true\">"
                  << html_escape(favicon_letter(label)) << (ico ? bookmark_icon_img(url) : std::string()) << "</span><span class=\"tile-label\">" << html_escape(label) << "</span>";
            if (pin >= 0) {
                tiles << "<span class=\"tile-btn\" data-pin-act=\"edit\" role=\"button\" tabindex=\"0\" aria-label=\"Edit site: " << html_escape(label)
                      << "\" title=\"Edit site\">" << page_icon("ellipsis-vertical") << "</span>";
            } else {
                const std::string keep = start_tiles::clean_url(url);  // "" for anything that is not a web address
                if (!keep.empty())
                    tiles << "<span class=\"tile-btn\" data-pin-act=\"keep\" data-pin-url=\"" << html_escape(keep) << "\" data-pin-name=\"" << html_escape(label)
                          << "\" role=\"button\" tabindex=\"0\" aria-label=\"Always show this site: " << html_escape(label) << "\" title=\"Always show this site\">"
                          << page_icon("pin") << "</span>";
                if (!host.empty())
                    tiles << "<span class=\"tile-x\" role=\"button\" tabindex=\"0\" data-host=\"" << html_escape(host) << "\" aria-label=\"Remove from top sites\" title=\"Remove from top sites\">&times;</span>";
            }
            tiles << "</a>";
            ++n;
        };
        for (size_t i = 0; i < own.size(); ++i) add_tile(own[i].url, own[i].title, true, static_cast<int>(i));
        std::vector<top_sites::Site> ranked;  // worked out from the history this window has; nothing is saved
        if (pm && cfg.home_sites != "own")
            ranked = top_sites::rank(pm->history(), pm->history_times(), static_cast<int64_t>(std::time(nullptr)), pm->history().size());
        for (const auto& t : top_sites::choose(cfg.home_sites, static_cast<size_t>(cfg.home_sites_count), own.size(), bm.page_bookmarks(), ranked,
                                               [&](const std::string& url) { return cfg.is_top_site_hidden(url) || is_own(url); }))
            add_tile(t.url, t.label, t.bookmarked);
        const std::string add_site = own.size() < start_tiles::kMaxTiles ? start_tiles::add_button_html(n > 0, page_icon("plus")) : std::string();
        // The form is a child of the tile row: a sibling would take a grid cell of its own in the reskin layouts.
        if (n > 0) out << "<nav class=\"tiles\" aria-label=\"Top sites\">" << tiles.str() << add_site << start_tiles::form_html() << "</nav>"
                       << "<div id=\"tile-undo\" class=\"toast\" role=\"status\" aria-live=\"polite\" hidden><span>Removed</span> <b id=\"tile-undo-msg\"></b> "
                          "<a href=\"#\" id=\"tile-undo-btn\">Undo</a></div>";
        else out << "<div class=\"sites-none\"><p class=\"hint tiles-empty\">"
                 << (cfg.home_sites == "own" ? "Add the sites you want to see here." : "Sites you visit often will show up here.") << "</p>" << add_site << start_tiles::form_html() << "</div>";
    }

    const std::string progress = ((eng && cfg.engagement_badges_enabled && !cfg.is_home_card_hidden("progress")) ? home_progress_html(*eng, engagement_day_key(std::time(nullptr)), bm.page_bookmarks().size(), home_enabled_ext_count(exts), !cfg.theme_follows_reskin) : std::string());
    std::ostringstream cards;
    cards << whats_new::home_card_html(cfg);  // after an update: "PEROW was updated", the first card
    // Switching help: a card naming the other browsers found on this computer (import_browsers, from data_import::detect_profiles()
    // in the port; nullptr or empty = no card) and a card for the setup walkthrough. Each hides with the usual "Hide this card" row.
    {
        std::vector<std::string> found;
        if (import_browsers)
            for (const auto& b : *import_browsers)
                if (!b.empty() && std::find(found.begin(), found.end(), b) == found.end() && found.size() < 6) found.push_back(b);
        if (!found.empty() && !cfg.is_home_card_hidden("import")) {
            std::string names;
            for (size_t i = 0; i < found.size(); ++i) names += (i ? ", " : "") + html_escape(found[i]);
            cards << "<details class=\"card\" id=\"home-import\" open><summary>Switching from another browser?</summary>"
                  << "<div class=\"row\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("sync") << "</span><div class=\"grow\"><span class=\"row-title\">Bring your bookmarks and history from "
                  << names << "</span><span class=\"row-desc\">Nothing is copied until you choose what to bring.</span></div>"
                  << "<div class=\"row-ctl\"><a class=\"btn btn-primary\" href=\"perow://import/\">Import now</a></div></div>"
                  << home_hide_card_row("import") << "</details>";
        }
        if (!cfg.is_home_card_hidden("setup")) {
            cards << "<details class=\"card\" id=\"home-setup\" open><summary>Set up PEROW</summary>"
                  << "<div class=\"row\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("launch") << "</span><div class=\"grow\"><span class=\"row-title\">Make PEROW yours in a few minutes</span>"
                  << "<span class=\"row-desc\">Import your browser data, pick a look, choose shortcuts and what new tabs show.</span></div>"
                  << "<div class=\"row-ctl\"><a class=\"btn btn-primary\" href=\"perow://onboarding/\">Set up PEROW</a></div></div>"
                  << home_hide_card_row("setup") << "</details>";
        }
    }
    if (cfg.home_show_tools && !cfg.is_home_card_hidden("tools")) cards
        << "<details class=\"card\"" << card_open << "><summary>Workspace tools</summary>"
        << "<a class=\"row home-link\" href=\"perow://notes/\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("type") << "</span><div class=\"grow\"><span class=\"row-title\">Notes and mindmap</span><span class=\"row-desc\">Notes, checklists, images and mind maps on one board.</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"perow://bookmarks/\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("archive") << "</span><div class=\"grow\"><span class=\"row-title\">Bookmarks</span><span class=\"row-desc\">" << bm.page_bookmarks().size() << " saved pages</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"perow://history/\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("history") << "</span><div class=\"grow\"><span class=\"row-title\">History</span><span class=\"row-desc\">" << hist_cnt << (hist_cnt == 1 ? " page" : " pages") << "</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << "<a class=\"row home-link\" href=\"perow://downloads/\"><span class=\"row-ico\" aria-hidden=\"true\">" << art::icon("storage") << "</span><div class=\"grow\"><span class=\"row-title\">Downloads</span><span class=\"row-desc\">Files saved from this session.</span></div><span class=\"go-arrow\" aria-hidden=\"true\">&rarr;</span></a>"
        << home_hide_card_row("tools") << "</details>";
    if (cfg.home_show_driftline && !cfg.is_home_card_hidden("driftline")) cards
        << "<details class=\"card\"" << card_open << "><summary>Driftline</summary>"
        << "<div class=\"row\">" << art::img("drift/chat", false, 56, 56) << "<div class=\"grow\"><span class=\"row-title\">Private chat</span><span class=\"row-desc\">End-to-end encrypted conversations over goudp://. Paste a chat address, find a friend or run your own server.</span></div>"
        << "<div class=\"row-ctl\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"showDriftline()\" aria-haspopup=\"dialog\">Driftline chat</button></div></div>"
        << "<div class=\"row\"><div><span class=\"row-title\">Learn more</span><span class=\"row-desc\">Hosted servers, the Android app and docs.</span></div>"
        << "<div class=\"row-ctl\"><a class=\"btn\" href=\"https://horeyeus.com/#dl-hub\">horeyeus.com</a></div></div>"
        << home_hide_card_row("driftline") << "</details>";
    if (!layout.empty() && !cfg.is_home_card_hidden("extensions")) cards << home_extensions_card_html(exts, *card_open != 0);
    // The reskins place the progress card among the other cards; the classic page prints it under its home cards.
    if (!cards.str().empty()) out << "<div class=\"home-cards\">" << (layout.empty() ? std::string() : progress) << cards.str() << "</div>";
    if (layout.empty()) out << progress;
    out << "</main>"
        << "<footer class=\"home-foot\"><span>PEROW &middot; Free desktop browser &middot; no built-in AI</span>"
        << build_creator_arch_svg(pal.fg)
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All rights reserved</span></footer></div>"
        << driftline_panel_html() << "</body></html>";
    return out.str();
}

// ==================== BOOKMARKS PAGE ====================
// One saved page as the bookmarks page shows it. folder == "" is the top level.
struct BookmarkPageRow {
    std::string url;
    std::string title;
    std::string folder;
    std::string added_at;
    std::string keyword = std::string();  // address bar keyword (PageBookmark::keyword); "" = none
};

// Page messages (names with a dash are built in the script, see the note in build_home_page_html):
//   bookmark-move:{"url":"...","folder":"Name"}            folder "" = back to the top level
//   bookmark-edit:{"old_url":"...","title":"...","url":"..."}
//   bookmark-keyword:{"url":"...","keyword":"wiki"}        sent after bookmark-edit when the keyword changed; url is the
//                                                          bookmark's address after the edit; keyword "" clears it
// The edit form (bookmark_form.hpp) sends edit, keyword, move in this order, each only for what changed.
// duplicates: groups of two or more bookmark addresses that point at the same page (find_duplicate_bookmarks); nullptr = none to show.
inline std::string build_bookmarks_page_html(const std::vector<BookmarkPageRow>& rows, const UserConfig& cfg,
                                             const std::set<std::string>* icon_hosts = nullptr,
                                             const std::vector<std::vector<std::string>>* duplicates = nullptr,
                                             const std::string& backups_html = "") {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Bookmarks // PEROW</title><style>" << page_base_css(pal)
        << R"LIBRARY(
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin-bottom:16px}
.tools input[type=search]{flex:1;min-width:200px}.tools select{width:auto}
.item{display:flex;align-items:center;gap:16px;margin-bottom:8px;padding:12px 16px}.item[hidden]{display:none}
.item .tile-icon{width:40px;height:40px;font-size:15px;flex:none;border-radius:var(--r-ctl)}
.copy{min-width:0;flex:1}.link{display:block;font-weight:500;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:var(--fg);text-decoration:none}.link:hover{color:var(--accent)}
.url{display:block;font-size:12px;color:var(--muted);overflow:hidden;text-overflow:ellipsis;white-space:nowrap;margin:0}.meta{font-size:12px;color:var(--muted)}
.folder{margin:0 0 16px}.folder[hidden]{display:none}.folder>summary{cursor:pointer;font-weight:600;padding:8px 0;color:var(--fg)}
.acts{display:flex;flex-wrap:wrap;align-items:center;gap:8px;flex:none}
)LIBRARY"
        << bookmark_icon_css() << "</style>" << bookmarks_bulk::style_html() << bookmark_form::style_html() << "<script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << R"LIBRARY(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
const BM_MOVE_MSG='bookmark-move',BM_EDIT_MSG='bookmark-edit',BM_KEYWORD_MSG='bookmark-keyword';
function updateLibrary(){const q=document.getElementById('library-search').value.trim().toLocaleLowerCase();const mode=document.getElementById('library-sort').value;
 const cmp=(a,b)=>mode==='title'?a.querySelector('.link').textContent.localeCompare(b.querySelector('.link').textContent):mode==='address'?a.querySelector('.url').textContent.localeCompare(b.querySelector('.url').textContent):Number(a.dataset.order)-Number(b.dataset.order);
 let shown=0,total=0;
 document.querySelectorAll('[data-group]').forEach(g=>{const rs=Array.from(g.querySelectorAll(':scope > [data-saved-page]'));rs.sort(cmp);let any=false;
  rs.forEach(row=>{g.appendChild(row);total++;const hit=row.querySelector('.copy').textContent.toLocaleLowerCase().includes(q);row.hidden=!hit;if(hit){shown++;any=true;}});
  const box=g.closest('details.folder');if(box){box.hidden=!any&&rs.length>0;if(q&&any)box.open=true;}});
 document.getElementById('library-status').textContent=shown+' of '+total+(total===1?' bookmark':' bookmarks');document.getElementById('library-empty').hidden=shown!==0;}
function bmOpenAll(btn,go){const box=btn.closest('.folder-tools'),g=btn.closest('details.folder'),rows=g?Array.from(g.querySelectorAll('[data-saved-page]')).filter(r=>!r.hidden):[];
 const ask=box.querySelector('.open-ask'),b=box.querySelector('[data-open-all]');
 if(!go&&rows.length>10){ask.hidden=false;b.hidden=true;ask.querySelector('b').textContent=rows.length;return;}
 ask.hidden=true;b.hidden=false;
 rows.forEach(r=>{const a=r.querySelector('.link');if(a&&a.href)window.open(a.href,'_blank','noopener');});}
function bmOpenCancel(btn){const box=btn.closest('.folder-tools');box.querySelector('.open-ask').hidden=true;box.querySelector('[data-open-all]').hidden=false;}
function toggleDups(){const p=document.getElementById('dup-panel'),b=document.getElementById('dup-btn');if(!p)return;p.hidden=!p.hidden;if(b)b.setAttribute('aria-expanded',p.hidden?'false':'true');if(!p.hidden)p.scrollIntoView({block:'nearest'});}
function bmRow(el){return el.closest('[data-saved-page]');}
</script></head><body><main class="page"><header class="page-head"><div class="brand">)LIBRARY" << art::img("mascot/saved", pal.is_light, 112, 91) << R"LIBRARY(<div><h1>Saved bookmarks</h1><p>The pages you want to come back to. Search by title or web address.</p></div></div><div class="actions"><a class="btn" href="perow://home/">Start page</a><button class="btn" id="dup-btn" aria-expanded="false" aria-controls="dup-panel" onclick="toggleDups()">Find duplicates</button>)LIBRARY" << bookmarks_bulk::head_button_html(!rows.empty()) << R"LIBRARY(<button class="btn" onclick="post('bm_export')">Export</button></div></header>
<section aria-label="Find and sort bookmarks"><div class="tools"><label class="sr-only" for="library-search">Search saved bookmarks</label><input id="library-search" class="input" type="search" autocomplete="off" placeholder="Search titles and addresses" oninput="updateLibrary()" onkeydown="if(event.key==='Escape'){this.value='';updateLibrary();}"><label class="muted" for="library-sort">Sort by</label><select id="library-sort" onchange="updateLibrary()"><option value="saved">Saved order</option><option value="title">Title A&ndash;Z</option><option value="address">Web address</option></select></div><p class="muted" id="library-status" role="status" aria-live="polite">)LIBRARY"
        << bookmarks_bulk::count_text(rows.size()) << "</p></section>";
    // Duplicate groups (hidden until Find duplicates is pressed). Each address has its own Remove, the same message the list uses.
    {
        out << "<section id=\"dup-panel\" aria-label=\"Duplicate bookmarks\" hidden>";
        size_t groups = 0;
        if (duplicates) {
            for (const auto& g : *duplicates) {
                if (g.size() < 2) continue;
                ++groups;
                out << "<article class=\"card\" data-dup-group><p class=\"muted\">These " << g.size() << " bookmarks open the same page</p>";
                for (const auto& u : g) {
                    std::string title;
                    for (const auto& r : rows) if (r.url == u) title = r.title;
                    out << "<div class=\"item\" data-dup-url=\"" << html_escape(u) << "\"><div class=\"copy\"><span class=\"link\">" << html_escape(title.empty() ? u : title)
                        << "</span><p class=\"url\">" << html_escape(u) << "</p></div><button class=\"btn btn-ghost btn-sm\" aria-label=\"Remove duplicate: " << html_escape(title.empty() ? u : title)
                        << "\" onclick=\"post('bm_del_page:' + decodeURIComponent('" << html_escape(url_encode(u)) << "'))\">Remove</button></div>";
                }
                out << "</article>";
            }
        }
        if (groups == 0) out << "<p class=\"muted\">No duplicate bookmarks found.</p>";
        out << "</section>";
    }
    out << "<section id=\"saved-pages\" aria-label=\"Saved pages\">";

    // Folders in name order; bookmarks without a folder come first.
    std::vector<std::string> folders;
    for (const auto& r : rows) if (!r.folder.empty() && std::find(folders.begin(), folders.end(), r.folder) == folders.end()) folders.push_back(r.folder);
    std::sort(folders.begin(), folders.end(), [](const std::string& a, const std::string& b) {
        std::string la = a, lb = b;
        for (auto& c : la) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (auto& c : lb) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return la != lb ? la < lb : a < b;
    });
    std::string move_options = "<option value=\"\" selected disabled>Move to folder</option><option value=\"top\">No folder (top level)</option>";
    for (const auto& f : folders) move_options += "<option value=\"f:" + html_escape(f) + "\">" + html_escape(f) + "</option>";
    move_options += "<option value=\"new\">New folder&hellip;</option>";
    std::string form_folders;
    for (const auto& f : folders) form_folders += "<option value=\"f:" + html_escape(f) + "\">" + html_escape(f) + "</option>";
    out << bookmarks_bulk::bar_html(move_options) << bookmark_form::form_html(form_folders);

    size_t order = 0;
    auto row_html = [&](const BookmarkPageRow& page, size_t index) {
        const std::string shown = page.title.empty() ? page.url : page.title;
        std::ostringstream r;
        r << "<article class=\"card item\" data-saved-page data-order=\"" << index << "\" data-url=\"" << html_escape(page.url) << "\" data-title=\"" << html_escape(page.title)
          << "\" data-folder=\"" << html_escape(page.folder) << "\" data-keyword=\"" << html_escape(page.keyword) << "\">" << bookmarks_bulk::row_tick_html(html_escape(shown)) << "<span class=\"tile-icon" << (bookmark_has_icon(icon_hosts, page.url) ? " has-ico" : "") << "\" aria-hidden=\"true\">" << html_escape(favicon_letter(shown))
          << (bookmark_has_icon(icon_hosts, page.url) ? bookmark_icon_img(page.url) : std::string()) << "</span><div class=\"copy\">"
          << "<a class=\"link\" href=\"" << html_escape(normalize_browser_input(page.url, cfg)) << "\">"
          << html_escape(shown) << "</a><p class=\"url\">" << html_escape(page.url)
          << "</p><span class=\"meta\">Saved " << html_escape(page.added_at) << "</span>"
          << " <span class=\"meta\" data-kw" << (page.keyword.empty() ? " hidden" : "") << ">" << (page.keyword.empty() ? std::string() : "<span>Keyword:</span> <span>" + html_escape(page.keyword) + "</span>") << "</span></div>"
          << "<div class=\"acts\">"
          // Only where the browser handles the form's messages (page_messages.hpp: bookmark-edit is Linux only).
          << (bookmarks_bulk::kDrawn ? "<button type=\"button\" class=\"btn btn-ghost btn-sm\" data-edit aria-label=\"Edit bookmark: " + html_escape(shown) + "\" onclick=\"bmEdit(this)\">Edit</button>" : std::string())
          << "<button type=\"button\" class=\"btn btn-ghost btn-sm\" aria-label=\"Remove bookmark: " << html_escape(shown)
          << "\" onclick=\"post('bm_del_page:' + decodeURIComponent('" << html_escape(url_encode(page.url)) << "'))\">Remove</button></div></article>";
        return r.str();
    };
    // Row order inside the page is the saved order, whatever the folder.
    std::vector<std::string> html_rows;
    for (const auto& r : rows) html_rows.push_back(row_html(r, order++));
    out << "<div data-group=\"\">";
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].folder.empty()) out << html_rows[i];
    out << "</div>";
    for (const auto& f : folders) {
        size_t n = 0;
        for (const auto& r : rows) if (r.folder == f) ++n;
        out << "<details class=\"folder\" open><summary>" << html_escape(f) << " (" << n << ")</summary>"
            << "<div class=\"folder-tools tools\"><button type=\"button\" class=\"btn btn-sm\" data-open-all onclick=\"bmOpenAll(this,false)\">Open all in tabs</button>"
            << "<span class=\"open-ask muted\" hidden role=\"alert\">Open <b></b> tabs at once? <button type=\"button\" class=\"btn btn-primary btn-sm\" onclick=\"bmOpenAll(this,true)\">Open them</button>"
            << " <button type=\"button\" class=\"btn btn-ghost btn-sm\" onclick=\"bmOpenCancel(this)\">Cancel</button></span>" << bookmarks_bulk::folder_menu_html(html_escape(f), page_icon("ellipsis-vertical"))
            << "</div><div data-group=\"" << html_escape(f) << "\">";
        for (size_t i = 0; i < rows.size(); ++i) if (rows[i].folder == f) out << html_rows[i];
        out << "</div></details>";
    }
    out << "</section>" << bookmark_form::script_html() << bookmarks_bulk::script_html() << "<div class=\"empty\" id=\"library-empty\"" << (order ? " hidden" : "") << ">"
        << (order ? art::img("empty/search", pal.is_light, 220, 132) + "<p class=\"empty-title\">No matches</p><p class=\"muted\">Try a different title or address.</p>"
                  : art::img("empty/bookmarks", pal.is_light, 220, 132) + "<p class=\"empty-title\">No bookmarks yet</p><p class=\"muted\">Press " + shortcut_text("Ctrl+D") + " or click the star to save a page.</p>")
        << "</div>" << backups_html << "<footer>" << build_creator_arch_svg(pal.fg)
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All rights reserved</span></footer></main></body></html>";
    return out.str();
}

// Uses each bookmark's folder and finds the duplicates itself (find_duplicate_bookmarks).
inline std::string build_bookmarks_page_html(const BookmarkManager& bm, const UserConfig& cfg,
                                             const std::set<std::string>* icon_hosts = nullptr) {
    std::vector<BookmarkPageRow> rows;
    for (const auto& page : bm.page_bookmarks()) rows.push_back({page.url, page.title, page.folder, page.added_at, page.keyword});
    const auto dups = find_duplicate_bookmarks(bm);
    const std::string backups = bookmark_backups::kAutomatic
        ? bookmark_backups::section_html(bookmark_backups::folder(bm.storage_dir()), rows.size())
        : std::string();
    return build_bookmarks_page_html(rows, cfg, icon_hosts, &dups, backups);
}

// ==================== SETTINGS PANES FOR THEMES AND RESKINS ====================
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
    o << "<div class=\"card\" id=\"reskins\" data-keywords=\"reskins skins layout tabs toolbar start page original\">" << card_title("wand", "Reskins") << ""
      << "<p class=\"muted bt-intro\">Each reskin is a complete look: colours, tab style and placement, toolbar and start page.</p>"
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
      << " installed. Original is always included.</span></div><a class=\"btn\" href=\"perow://reskins/\">Choose installed reskins</a></div>"
      << "<div class=\"row\"><div><span class=\"row-title\">Anonymous vote</span><span class=\"row-desc\">";
    if (cfg.beta.voted.empty()) o << "You have not voted. Voting is optional and sends nothing unless you confirm it.";
    else o << "Your last vote: " << html_escape(reskin_display_name(reskin_last_favourite(cfg))) << ".";
    o << "</span></div><a class=\"btn\" href=\"perow://reskins/#vote\">Vote</a></div></div>";
    return o.str();
}

// ==================== SETTINGS PAGE HELPERS ====================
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

// ==================== SETTINGS BUILDING BLOCKS ====================
// Settings page building blocks (all text is plain English; ui_i18n translates it at load)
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

// ==================== SEARCH KEYWORDS (Settings -> General) ====================
// One address-bar keyword: type "w cats" to search Wikipedia. The browser keeps them in config.search_keywords
// (opaque text made by search_keywords.hpp); the settings page only needs the rows to show and a way to read the edit back.
struct SettingsKeywordRow {
    std::string key;   // a-z 0-9, 1..12 characters
    std::string name;  // shown name
    std::string url;   // https address with one %s where the words go
};

inline std::vector<SettingsKeywordRow> default_settings_keyword_rows() {
    return {{"w", "Wikipedia", "https://en.wikipedia.org/w/index.php?search=%s"},
            {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q=%s"},
            {"b", "Brave", "https://search.brave.com/search?q=%s"},
            {"sp", "Startpage", "https://www.startpage.com/sp/search?query=%s"},
            {"gh", "GitHub", "https://github.com/search?q=%s"},
            {"yt", "YouTube", "https://www.youtube.com/results?search_query=%s"}};
}

inline bool valid_settings_keyword_row(const SettingsKeywordRow& r) {
    if (r.key.empty() || r.key.size() > 12) return false;
    for (unsigned char c : r.key) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
    if (r.name.empty() || r.name.size() > 40) return false;
    for (unsigned char c : r.name) if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == '"' || c == '\\') return false;
    return UserConfig::valid_custom_search_url(r.url);
}

// What the page posts with "cfg_search_keywords:": rows joined by '|', each row "key,name,url" with every field
// percent-encoded (encodeURIComponent). An empty payload means "back to the built-in keywords" (the caller stores "").
// Rows that fail valid_settings_keyword_row, repeated keys and everything past 50 rows are dropped.
inline std::vector<SettingsKeywordRow> parse_search_keywords_payload(const std::string& payload) {
    std::vector<SettingsKeywordRow> out;
    size_t pos = 0;
    while (pos <= payload.size() && out.size() < 50) {
        size_t bar = payload.find('|', pos);
        if (bar == std::string::npos) bar = payload.size();
        const std::string row = payload.substr(pos, bar - pos);
        pos = bar + 1;
        const size_t c1 = row.find(',');
        const size_t c2 = c1 == std::string::npos ? std::string::npos : row.find(',', c1 + 1);
        if (c2 == std::string::npos) continue;
        SettingsKeywordRow r{UserConfig::url_decode_simple(row.substr(0, c1)), UserConfig::url_decode_simple(row.substr(c1 + 1, c2 - c1 - 1)),
                             UserConfig::url_decode_simple(row.substr(c2 + 1))};
        if (!valid_settings_keyword_row(r)) continue;
        bool dup = false;
        for (const auto& o : out) if (o.key == r.key) dup = true;
        if (!dup) out.push_back(r);
    }
    return out;
}

inline std::string settings_keyword_row_html(const SettingsKeywordRow& r) {
    return "<div class=\"row\" data-kw-row data-keywords=\"search keyword shortcut " + html_escape(r.key + " " + r.name) + "\"><div class=\"row-ctl\">"
           "<input class=\"ctl-short\" type=\"text\" data-kw=\"key\" maxlength=\"12\" spellcheck=\"false\" value=\"" + html_escape(r.key) + "\" aria-label=\"Keyword\">"
           "<input class=\"ctl-mid\" type=\"text\" data-kw=\"name\" maxlength=\"40\" value=\"" + html_escape(r.name) + "\" aria-label=\"Name\">"
           "<input class=\"ctl-wide\" type=\"text\" data-kw=\"url\" spellcheck=\"false\" value=\"" + html_escape(r.url) + "\" aria-label=\"Search address with %s\">"
           "<button type=\"button\" class=\"btn btn-del\" onclick=\"kwRemove(this)\">Remove</button></div></div>";
}

// The "Search keywords" card. rows == nullptr: the built-in keywords.
inline std::string settings_keywords_card_html(const std::vector<SettingsKeywordRow>* rows) {
    const std::vector<SettingsKeywordRow> shown = rows ? *rows : default_settings_keyword_rows();
    std::string o = "<div class=\"card\" id=\"search-keywords\" data-keywords=\"search keywords shortcuts address bar bang\">" +
                    card_title("search", "Search keywords") +
                    "<p class=\"muted\">Type a keyword, a space and your words in the address bar to search that site: type <kbd>w cats</kbd> to search Wikipedia. "
                    "Use %s in the address where the words go.</p><div id=\"kw-rows\">";
    for (const auto& r : shown) o += settings_keyword_row_html(r);
    o += "</div><template id=\"kw-new\">" + settings_keyword_row_html({"", "", "https://"}) + "</template>"
         "<div class=\"btn-row\"><button type=\"button\" class=\"btn\" onclick=\"kwAdd()\">Add keyword</button>"
         "<button type=\"button\" class=\"btn btn-primary\" onclick=\"kwSave()\">Save keywords</button>"
         "<button type=\"button\" class=\"btn btn-ghost\" onclick=\"kwReset()\">Back to the built-in keywords</button>"
         "<span class=\"muted\" id=\"kw-msg\" role=\"status\"></span></div></div>";
    return o;
}

inline const char* settings_page_css() {
    return R"CSS(
.settings{display:grid;grid-template-columns:220px minmax(0,1fr);gap:32px;max-width:1120px;margin:0 auto;padding:32px}
.side{position:sticky;top:16px;align-self:start;display:flex;flex-direction:column;gap:16px}
.side-head{display:flex;align-items:center;gap:8px;font-size:16px;font-weight:600}
.side nav{display:flex;flex-direction:column;gap:2px}
.navlink{display:flex;align-items:center;gap:12px;min-height:40px;padding:0 12px;border:0;border-radius:var(--r-ctl);background:transparent;color:var(--fg);font:500 14px var(--font);text-align:left;cursor:pointer}
.navlink:hover{background:var(--bar)}
.navlink[aria-current=page]{background:color-mix(in srgb,var(--accent) 18%,transparent);color:var(--fg);font-weight:600}
.navlink .ni{color:var(--muted)}.navlink[aria-current=page] .ni{color:var(--accent)}
.side-links{display:flex;flex-wrap:wrap;gap:4px}
.row>.row-ctl:has(>input[type=text]),.row>.row-ctl:has(>input[type=url]){flex:1 1 380px;flex-wrap:nowrap}.row>.row-ctl>input[type=text],.row>.row-ctl>input[type=url]{flex:0 1 260px;min-width:0}
@media(max-width:640px){.row{flex-wrap:wrap}}
.side .creator-arch{width:150px}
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
.kb-list{display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:flex-end}
.kb-chip{display:inline-flex;gap:4px;align-items:center}.kb-chip .btn{min-height:24px;padding:0 8px;font-size:12px}
.file-btn input{display:none}
.art-row{flex-wrap:wrap}.art-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(132px,1fr));gap:12px;flex:1 1 100%}.art-pick{display:flex;flex-direction:column;gap:4px;padding:4px 4px 8px;border:1px solid var(--border);border-radius:12px;background:var(--bg);color:var(--fg);font:500 13px var(--font);cursor:pointer}.art-pick:hover{border-color:var(--accent)}.art-pick.on{border-color:var(--accent);box-shadow:inset 0 0 0 1px var(--accent)}.art-pick img{width:100%;height:auto;aspect-ratio:16/9;object-fit:cover;border-radius:8px}
.logo-grid{grid-template-columns:repeat(auto-fill,minmax(120px,1fr))}.logo-pick{align-items:center;padding:12px 4px 8px;text-align:center}
.config-note{align-self:center}
@media(max-width:900px){.settings{grid-template-columns:1fr;gap:16px;padding:16px}.side{position:static}.side nav{flex-direction:row;flex-wrap:wrap}}
)CSS";
}

// ==================== SETTINGS PAGE BUILDER ====================
// A drop-down posting "<msg>:<value>"; reload=true redraws the page after the change.
inline std::string settings_choice(const std::string& msg, const std::string& current,
                                   const std::vector<std::pair<std::string, std::string>>& options, const std::string& label,
                                   bool reload = false) {
    std::string o = "<select class=\"ctl-mid\" data-post=\"" + msg + "\"" + (reload ? " data-reload=\"1\"" : "") +
                    " aria-label=\"" + html_escape(label) + "\" onchange=\"choose(this)\">";
    for (const auto& [v, l] : options)
        o += "<option value=\"" + html_escape(v) + "\"" + (v == current ? " selected" : "") + ">" + html_escape(l) + "</option>";
    return o + "</select>";
}

// Appearance -> Layout, Start page, Text and motion.
// Artwork picker for the start page: five scene pictures drawn for the current light or dark theme.
inline std::string artwork_row_html(bool light, const std::string& current) {
    static const std::pair<const char*, const char*> kScenes[] = {
        {"orbit", "Orbit"}, {"daydream", "Daydream"}, {"tidal", "Tidal"}, {"eclipse", "Eclipse"}, {"sunrise", "Sunrise"}};
    std::string grid;
    for (const auto& scene : kScenes) {
        const std::string label = scene.second;
        const std::string name = scene.first;
        const bool on = current == name;
        grid += "<button type=\"button\" class=\"art-pick" + std::string(on ? " on" : "") + "\" onclick=\"post('cfg_home_art:" + name +
                "');setTimeout(()=>location.reload(),150)\" aria-pressed=\"" + (on ? "true" : "false") + "\" aria-label=\"Use the " + label +
                " artwork\"><img src=\"" + art::data_uri("scene/" + name, light) + "\" width=\"160\" height=\"90\" alt=\"\" loading=\"lazy\"><span>" +
                label + "</span></button>";
    }
    const std::string unset = current.empty() ? std::string()
        : "<button type=\"button\" class=\"btn btn-ghost\" onclick=\"post('cfg_home_art:');setTimeout(()=>location.reload(),150)\">Remove artwork</button>";
    return "<div class=\"row art-row\" data-keywords=\"artwork background picture start page\"><div><span class=\"row-title\">Artwork</span>"
           "<span class=\"row-desc\">Changes with your light or dark theme</span>" + unset + "</div><div class=\"art-grid\">" + grid + "</div></div>";
}

// Logo picker (Appearance): the brand mark on the built-in pages. Same tile look as the artwork picker; the window and tab icons stay.
inline std::string logo_card_html(const UserConfig& cfg) {
    std::string grid;
    for (const auto& [id, label] : UserConfig::brand_logos()) {
        const bool on = cfg.brand_logo == id;
        grid += "<button type=\"button\" class=\"art-pick logo-pick" + std::string(on ? " on" : "") + "\" onclick=\"post('cfg_brand_logo:" + id +
                "');setTimeout(()=>location.reload(),150)\" aria-pressed=\"" + (on ? "true" : "false") + "\" aria-label=\"Use the " + html_escape(label) +
                " logo\">" + build_horeyeus_mark_svg(56, id) + "<span>" + html_escape(label) + "</span></button>";
    }
    return "<div class=\"card\" id=\"logo\" data-keywords=\"logo icon brand mark pirate eye octopus\">" + card_title("eye", "Logo") +
           "<div class=\"row art-row\" data-keywords=\"logo icon brand mark\"><div><span class=\"row-title\">Choose a logo</span>"
           "<span class=\"row-desc\">The mark in the corner of the start page and Settings. The window and tab icons stay the same.</span></div>"
           "<div class=\"art-grid logo-grid\">" + grid + "</div></div></div>";
}

// The two rows under "Top sites": what fills the start page tiles and how many there are. The messages do not load the
// page again, so the script switches the number off and on itself.
inline std::string home_sites_rows_html(const UserConfig& cfg) {
    const bool on = cfg.home_show_sites;
    const bool own = cfg.home_sites == "own";
    const std::string first = "Turn on Top sites first.";
    const std::string about_source = "Sites you added yourself always come first.";
    const std::string about_count = "Sites you added are always all shown, even if there are more.";
    const std::string unused_count = "Only used when PEROW fills up the tiles.";
    std::string source = settings_choice("cfg_home_sites", cfg.home_sites,
                                         {{"bookmarks", "My bookmarks, then sites I visit most"}, {"visited", "Sites I visit most"}, {"own", "Only sites I added"}},
                                         "Sites to show");
    std::string count = settings_choice("cfg_home_sites_count", std::to_string(cfg.home_sites_count),
                                        {{"4", "4"}, {"8", "8"}, {"12", "12"}, {"16", "16"}}, "Number of sites");
    const size_t change = source.find("choose(this)");
    if (change != std::string::npos) source.insert(change + 12, ";homeSitesSource(this)");
    const size_t width = count.find("ctl-mid");
    if (width != std::string::npos) count.replace(width, 7, "ctl-short");
    source.insert(7, std::string(" style=\"width:300px;max-width:100%\"") + (on ? "" : " disabled"));  // 7: after "<select"
    if (!on || own) count.insert(7, " disabled");
    return settings_row("Sites to show", on ? about_source : first, "top sites tiles start page bookmarks visited most used own", source) +
           settings_row("Number of sites", !on ? first : own ? unused_count : about_count, "top sites tiles number how many count start page", count) +
           "<style>#start-page select:disabled{opacity:.6;cursor:default}</style>"
           "<script>function homeSitesSource(el){const n=document.querySelector('#start-page [data-post=cfg_home_sites_count]');if(!n)return;"
           "const own=el.value==='own',d=n.closest('.row').querySelector('.row-desc');n.disabled=own;"
           "if(d)d.textContent=own?'" + unused_count + "':'" + about_count + "';}</script>";
}

// Settings -> Tabs and browsing, "Tabs and windows": where a link's tab stands and which tab follows a closed one
// (tab_order.hpp). Only the Linux window does both, so the other systems show no rows.
inline std::string link_tab_rows_html(const UserConfig& cfg) {
#if defined(__linux__)
    std::string links = settings_choice("cfg_tab_links", cfg.tab_links_open, {{"beside", "Beside the page"}, {"end", "At the end"}}, "Links open");
    std::string closing = settings_choice("cfg_tab_after_close", cfg.tab_after_close,
                                          {{"opener", "The page it came from"}, {"recent", "The tab I used before"}, {"next", "The next tab"}},
                                          "After closing a tab, show");
    for (std::string* list : {&links, &closing}) list->insert(7, " style=\"width:240px;max-width:100%\"");  // 7: after "<select"
    return settings_row("<span id=\"links-open\">Links open</span>",
                        "Where the tab stands when you open a link in a new tab. Empty new tabs follow Appearance, Layout, New tabs open.",
                        "links open new tab place position beside next end order opener middle click background", links) +
           settings_row("After closing a tab, show", "Which tab comes up when you close the one you are looking at.",
                        "close tab after show next previous last used opener parent page order", closing);
#else
    (void)cfg;
    return std::string();
#endif
}

inline std::string build_layout_settings_cards_html(const UserConfig& cfg) {
    std::ostringstream o;
    o << "<div class=\"card\" id=\"layout\" data-keywords=\"layout tabs toolbar tab position density new tab button\">" << card_title("display", "Layout") << ""
      << "<p class=\"muted\">Mix your own layout. Changing one makes it a custom mix; pick a reskin above to go back to one.</p>";
    for (const auto& opt : beta::options()) {
        if (std::string(opt.key) == beta::kHome) continue;  // the start page arrangement belongs to the reskins
        std::vector<std::pair<std::string, std::string>> choices;
        for (const auto& ch : opt.choices) choices.push_back({std::string(opt.key) + "=" + ch.value, ch.label});
        o << settings_row(opt.label, "", std::string("layout ") + opt.label,
                          settings_choice("cfg_beta", std::string(opt.key) + "=" + cfg.beta.get(opt.key), choices, opt.label, true));
    }
    o << "</div><div class=\"card\" id=\"start-page\" data-keywords=\"start page home greeting sites tools driftline background picture\">" << card_title("flag", "Start page") << ""
      << settings_row("Greeting", "", "greeting hello start page", settings_switch("cfg_home_show:greeting", cfg.home_show_greeting, "Show the greeting"))
      << settings_row("Tips", "One short tip under the search box", "tips hints start page", settings_switch("cfg_home_show:tips", cfg.show_tips, "Show tips on the start page"))
      << settings_row("Top sites", "Tiles under the search box", "top sites tiles start page", settings_switch("cfg_home_show:sites", cfg.home_show_sites, "Show top sites"));
#if defined(__linux__) && !defined(__APPLE__)
    o << home_sites_rows_html(cfg);
#endif
    o << settings_row("Workspace tools", "", "tools notes bookmarks history start page", settings_switch("cfg_home_show:tools", cfg.home_show_tools, "Show workspace tools"))
      << settings_row("Driftline", "", "driftline chat start page", settings_switch("cfg_home_show:driftline", cfg.home_show_driftline, "Show Driftline"))
      << settings_row("Hidden cards", "Cards you hid with Hide this card on the start page", "hidden cards show restore start page",
                      std::string("<button type=\"button\" class=\"btn\" onclick=\"post('cfg_home_show:cards:1');this.disabled=true;flashSaved()\"") +
                          (UserConfig::without_switch_cards(cfg.hidden_home_cards).empty() ? " disabled" : "") + ">Show hidden cards</button>")
      << settings_row("Background colour", "Replaces the theme colour behind the start page", "background colour color start page",
                      "<input id=\"cfg-home-bg\" type=\"color\" aria-label=\"Start page background colour\" value=\"" +
                          html_escape(cfg.home_background.empty() ? cfg.palette().bg : cfg.home_background) + "\">"
                          "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_home_bg:'+document.getElementById('cfg-home-bg').value)\">Use colour</button>"
                          "<button type=\"button\" class=\"btn btn-ghost\" onclick=\"post('cfg_home_bg:')\">Theme colour</button>")
      << settings_row("Background picture", cfg.home_background_image ? "A picture is set" : "PNG, JPEG, WebP or GIF. Large pictures are made smaller. It stays on this computer.",
                      "background picture image photo wallpaper start page",
                      std::string("<label class=\"btn file-btn\">Choose picture<input type=\"file\" accept=\"image/png,image/jpeg,image/webp,image/gif\" onchange=\"homeBgImage(this)\"></label>") +
                          (cfg.home_background_image ? "<button type=\"button\" class=\"btn btn-ghost\" onclick=\"post('cfg_home_bg_image:');setTimeout(()=>location.reload(),150)\">Remove</button>" : ""))
      << artwork_row_html(cfg.palette().is_light, cfg.home_art)
      << "</div><div class=\"card\" id=\"text-motion\" data-keywords=\"font text size animations motion reduce\"><span id=\"accessibility\"></span>" << card_title("type", "Text and motion") << ""
      << settings_row("Page font", "Font of the built-in pages", "font typeface serif mono",
                      settings_choice("cfg_page_font", cfg.page_font,
                                      {{"default", "PEROW (Inter)"}, {"system", "System"}, {"serif", "Serif"}, {"mono", "Monospace"}, {"rounded", "Rounded"}},
                                      "Page font", true))
      << settings_row("Text size", "Size of text on the built-in pages", "text size bigger smaller zoom",
                      settings_choice("cfg_text_size", std::to_string(cfg.page_text_size),
                                      {{"90", "90%"}, {"100", "100%"}, {"110", "110%"}, {"125", "125%"}, {"150", "150%"}}, "Text size", true))
      << settings_row("Smallest text on websites", "Websites cannot show text smaller than this. Helpful if small print is hard to read.", "minimum font size small text accessibility readable",
                      settings_choice("cfg_min_font", std::to_string(UserConfig::clamp_min_font_size(cfg.min_font_size)),
                                      {{"0", "Off"}, {"9", "9 px"}, {"10", "10 px"}, {"12", "12 px"}, {"14", "14 px"}, {"16", "16 px"}, {"18", "18 px"}, {"20", "20 px"}, {"24", "24 px"}},
                                      "Smallest text on websites"))
      << settings_row("Animations", "Fades and slides on the built-in pages", "animations motion reduce transitions",
                      settings_switch("cfg_motion", cfg.page_animations, "Animations"))
      << "</div>";
    return o.str();
}

// The name of the search provider that live suggestions go to, as a sentence part ("DuckDuckGo", "your custom search engine").
inline std::string settings_engine_name(const UserConfig& cfg) {
    const std::string e = cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine;
    if (e == "brave") return "Brave Search";
    if (e == "startpage") return "Startpage";
    if (e == "wikipedia") return "Wikipedia";
    if (e == "scholar") return "Google Scholar";
    if (e == "custom" && UserConfig::valid_custom_search_url(cfg.custom_search_url)) return search_presets::label_for(cfg.custom_search_url, "your custom search engine");
    return "DuckDuckGo";
}

// ==================== DEFAULT ZOOM CHOICES ====================
// The percentages the default-zoom select offers; picking one posts "cfg_zoom:<percent>" and the browser stores percent / 100
// in config.default_zoom (limits 0.5 .. 2.5).
inline const std::vector<int>& zoom_percent_options() {
    static const std::vector<int> list = {50, 67, 80, 90, 100, 110, 125, 150, 175, 200, 250};
    return list;
}
inline double zoom_from_percent(int pct) { return std::clamp(pct / 100.0, 0.5, 2.5); }

// The select for the current default_zoom. A value saved by hand (say 120%) stays selectable as an extra choice.
inline std::string settings_zoom_select(double default_zoom) {
    const int cur = static_cast<int>(std::lround(default_zoom * 100.0));
    std::vector<std::pair<std::string, std::string>> opts;
    bool known = false;
    for (int z : zoom_percent_options()) {
        if (z == cur) known = true;
        opts.push_back({std::to_string(z), std::to_string(z) + "%"});
    }
    if (!known) {
        size_t at = 0;
        while (at < opts.size() && std::stoi(opts[at].first) < cur) ++at;
        opts.insert(opts.begin() + static_cast<std::ptrdiff_t>(at), {std::to_string(cur), std::to_string(cur) + "%"});
    }
    return settings_choice("cfg_zoom", std::to_string(cur), opts, "Default page zoom");
}

// Settings -> General -> "Keep history". Each choice carries the text the row "History" then shows.
inline std::string history_keep_select_html(const std::string& current, bool something_saved) {
    static const std::pair<const char*, const char*> kChoices[] = {
        {"session", "Until I close PEROW"}, {"7", "7 days"}, {"30", "30 days"}, {"90", "90 days"}, {"365", "1 year"},
        {"max", "As long as there is room (5000 pages)"}};
    std::string o = "<select id=\"hk-keep\" class=\"ctl-mid\" style=\"width:280px;max-width:100%\" aria-label=\"Keep history\" data-now=\"" +
                    html_escape(current) + "\" data-saved=\"" + (something_saved ? "1" : "0") + "\" onchange=\"hkPick(this)\">";
    for (const auto& [v, l] : kChoices)
        o += std::string("<option value=\"") + v + "\" data-row=\"" + html_escape(history_keep::keep_text(v).row) + "\"" +
             (current == v ? " selected" : "") + ">" + l + "</option>";
    return o + "</select>";
}

inline std::string build_settings_page_html(const UserConfig& cfg,
                                            const ExtensionsManager& exts,
                                            const std::string& initial_tab = "general",
                                            const PrivacyManager* pm = nullptr,
                                            const AccountSession& acc = AccountSession(),
                                            bool builtin_passwords = false,  // platforms with a vault
                                            // Search keywords to list; nullptr = the built-in ones (see settings_keywords_card_html)
                                            const std::vector<SettingsKeywordRow>* keyword_rows = nullptr) {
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
    // One mascot per settings section; the script shows the one matching the section picked in the sidebar.
    const std::vector<std::pair<const char*, const char*>> sec_mascots = {
        {"general", "focused"}, {"appearance", "inspired"}, {"privacy", "private"}, {"browsing", "browsing"},
        {"account", "welcome"}, {"extensions", "exploring"}, {"shortcuts", "wink"}, {"advanced", "puzzled"}};
    std::string sec_art;
    for (const auto& [sec, mascot] : sec_mascots) {
        sec_art += std::string("<span data-art=\"") + sec + "\"" + (active_sec == sec ? "" : " hidden") + ">" +
                   art::img(std::string("mascot/") + mascot, pal.is_light, 112, 91) + "</span>";
    }

    // ==================== SETTINGS PAGE HEAD AND SCRIPT ====================
    // Extensions has its own head line and page title (setHead() in the script keeps them when the section changes).
    const bool ext_head = active_sec == "extensions";
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>" << (ext_head ? "Extensions" : "Settings") << " // PEROW</title><style>"
        << page_base_css(pal) << reskin_preview_css() << settings_page_css()
        << ".rp{height:150px}"
        << "</style><script>"
        << "try{const o=JSON.parse(sessionStorage.getItem('hy_sec')||'null');if(o&&Date.now()-o.t<5000)document.documentElement.classList.add('hy-noenter');}catch(_){}"
        << "const SETTINGS_INITIAL=" << ExtensionsManager::js_string_literal(active_sec) << ";"
        << "const BRIDGE_PREFIX = " << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "let CUR_SEC=SETTINGS_INITIAL;"
        // Remember the section and the scroll position so a change that reloads this page (its own location.reload(), a handler
        // that redraws it, or the perow://act/ round trip, which calls window.__hyKeep first) returns to the same place.
        << "function keepPlace(){try{sessionStorage.setItem('hy_sec',JSON.stringify({s:CUR_SEC,y:Math.round(window.pageYOffset||0),t:Date.now()}));}catch(_){}}"
        << "window.__hyKeep=keepPlace;"
        << "function post(m){keepPlace();try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function toggle(el){if(el.dataset.msg){post(el.dataset.msg);if(el.dataset.reload!=='0')setTimeout(()=>location.reload(),150);}else{post(el.dataset.post+':'+(el.checked?'1':'0'));flashSaved();}}"
        << "let HY_SAVED_T=0;function flashSaved(){const t=document.getElementById('hy-saved');if(!t)return;t.hidden=false;clearTimeout(HY_SAVED_T);HY_SAVED_T=setTimeout(()=>{t.hidden=true;},1500);}"
        << "function choose(el){post(el.dataset.post+':'+el.value);if(el.dataset.reload==='1')setTimeout(()=>location.reload(),150);else flashSaved();}"
        // Start page picture: small ones are kept as they are, larger ones are redrawn as a JPEG that fits. The port redraws
        // this page once the picture is saved.
        << "const PICTURE_MAX=" << UserConfig::kMaxBackgroundText << ",PICTURE_BACK=" << ExtensionsManager::js_string_literal(cfg.palette().bg) << ";"
        << "function shrinkPicture(img){const w=img.naturalWidth,h=img.naturalHeight;if(!w||!h)return '';"
           "const c=document.createElement('canvas'),x=c.getContext('2d');let k=Math.min(1,2560/Math.max(w,h));"
           "for(let i=0;i<10;i++,k*=.75){c.width=Math.max(1,Math.round(w*k));c.height=Math.max(1,Math.round(h*k));"
           "x.fillStyle=PICTURE_BACK;x.fillRect(0,0,c.width,c.height);x.drawImage(img,0,0,c.width,c.height);"
           "for(const q of [.88,.75,.6]){const u=c.toDataURL('image/jpeg',q);if(u.startsWith('data:image/jpeg;base64,')&&u.length<=PICTURE_MAX)return u;}}return '';}"
        << "function homeBgImage(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;inp.value='';"
           "const bad=()=>alert('This picture could not be used. Pick a PNG, JPEG, WebP or GIF under 40 MB.');"
           "if(f.size>40*1024*1024){bad();return;}"
           "const r=new FileReader();r.onerror=bad;r.onload=()=>{const u=String(r.result||'');"
           "if(u.length<=PICTURE_MAX&&/^data:image\\/(png|jpeg|webp|gif);base64,./.test(u)){post('cfg_home_bg_image:'+u);return;}"
           "const img=new Image();img.onerror=bad;img.onload=()=>{const s=shrinkPicture(img);if(s)post('cfg_home_bg_image:'+s);else bad();};img.src=u;};r.readAsDataURL(f);}"
        << "const ACTIVE_THEME_SHARE = " << ExtensionsManager::js_string_literal(cfg.export_theme_share_code()) << ";"
        << "const ACTIVE_PTHEME_TEXT = " << ExtensionsManager::js_string_literal(cfg.export_ptheme_text()) << ";"
        << "const STORE_URL = " << ExtensionsManager::js_string_literal(cfg.extensions_store_url) << ";"
        << "function copyThemeCode(code,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText){navigator.clipboard.writeText(code);}else{const t=document.createElement('textarea');t.value=code;document.body.appendChild(t);t.select();document.execCommand('copy');t.remove();}if(btn){const o=btn.textContent;btn.textContent='Copied';setTimeout(()=>{btn.textContent=o;},1400);}}catch(_){}}"
        << "function exportPthemeFile(){post('notes_save:utf8:perow-theme.ptheme\\n'+ACTIVE_PTHEME_TEXT);const b=new Blob([ACTIVE_PTHEME_TEXT],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='perow-theme.ptheme';a.click();}"
        << "function exportThemeJsonFile(){const j=JSON.stringify({name:" << ExtensionsManager::js_string_literal(cfg.theme_display_label()) << ",share_code:ACTIVE_THEME_SHARE,bg:" << ExtensionsManager::js_string_literal(pal.bg) << ",bar:" << ExtensionsManager::js_string_literal(pal.bar) << ",fg:" << ExtensionsManager::js_string_literal(pal.fg) << ",accent:" << ExtensionsManager::js_string_literal(pal.accent) << ",ok:" << ExtensionsManager::js_string_literal(pal.ok) << ",danger:" << ExtensionsManager::js_string_literal(pal.danger) << ",border:" << ExtensionsManager::js_string_literal(pal.border) << "},null,2);post('notes_save:utf8:horeyeus-theme.json\\n'+j);const b=new Blob([j],{type:'application/json;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='horeyeus-theme.json';a.click();}"
        << "function loadConfigIniFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('cfg-export-box').value=String(r.result||'');importConfigIni();};r.readAsText(f);}"
        << "function applySharedThemeInput(){const v=document.getElementById('theme-share-in').value.trim();if(v)post('theme_import:'+v);}"
        << "function loadPthemeFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('theme-share-in').value=String(r.result||'');applySharedThemeInput();};r.readAsText(f);}"
        << "function saveCustomTheme(){const nm=(document.getElementById('ct-name').value.trim()||'Custom Shared').replace(/[|]/g,' ');const code=['PTHEME1:'+encodeURIComponent(nm),document.getElementById('ct-bg').value.slice(1),document.getElementById('ct-bar').value.slice(1),document.getElementById('ct-fg').value.slice(1),document.getElementById('ct-acc').value.slice(1),document.getElementById('ct-ok').value.slice(1),document.getElementById('ct-danger').value.slice(1),document.getElementById('ct-border').value.slice(1)].join('|');post('theme_import:'+code);}"
        << "function shareThemeToStore(){location.href=STORE_URL+(STORE_URL.includes('?')?'&':'?')+'share_theme='+encodeURIComponent(ACTIVE_THEME_SHARE);}"
        << (beta::dev_enabled() ? "function betaSet(k,v){post('cfg_beta:'+k+'='+v);setTimeout(()=>location.reload(),150);}function betaPreset(id){post('cfg_beta_preset:'+id);setTimeout(()=>location.reload(),150);}" : "")
        << "document.addEventListener('click',e=>{const b=e.target&&e.target.closest?e.target.closest('[data-reskin-use]'):null;if(!b||b.disabled)return;const id=b.dataset.reskinUse||'';if(!" << beta::preset_ids_js() << ".includes(id))return;post('reskin_switch:'+id);setTimeout(()=>location.reload(),150);});"
        << "function downloadConfigIni(){"
        << "  post('cfg_export');"
        << "  const txt=document.getElementById('cfg-export-box').value;"
        << "  const blob=new Blob([txt],{type:'text/plain;charset=utf-8'});"
        << "  const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='perow-config.ini';a.click();"
        << "}"
        << "function importConfigIni(){"
        << "  const txt=document.getElementById('cfg-export-box').value;"
        << "  post('cfg_import:'+txt);"
        << "}"
        << R"JS(
function setHead(id){const e=id==='extensions',p=document.getElementById('head-line');if(p)p.textContent=e?'Add-ons that change how PEROW works.':'Make PEROW feel right for you.';document.title=(e?'Extensions':'Settings')+' // PEROW';}
function setSection(id){
 CUR_SEC=id;
 document.querySelectorAll('#sec-art>[data-art]').forEach(a=>{a.hidden=a.dataset.art!==id;});
 document.querySelectorAll('.sec').forEach(s=>{s.classList.toggle('active',s.id==='sec-'+id);s.hidden=false;});
 document.querySelectorAll('.navlink').forEach(b=>{if(b.dataset.sec===id)b.setAttribute('aria-current','page');else b.removeAttribute('aria-current');});
 const t=document.getElementById('sec-title'),s=document.getElementById('sec-'+id);if(t&&s)t.textContent=s.dataset.title;
 setHead(id);
 const q=document.getElementById('s-q');if(q&&q.value){q.value='';filterSettings('');}
 window.scrollTo(0,0);
}
function filterSettings(raw){
 const q=raw.trim().toLowerCase();const secs=Array.from(document.querySelectorAll('.sec'));const nr=document.getElementById('no-results');
 if(!q){secs.forEach(s=>{s.hidden=false;s.classList.toggle('active',s.id==='sec-'+CUR_SEC);s.querySelectorAll('.row,.card').forEach(x=>x.hidden=false);});nr.hidden=true;
  const t=document.getElementById('sec-title'),c=document.getElementById('sec-'+CUR_SEC);if(t&&c)t.textContent=c.dataset.title;setHead(CUR_SEC);return;}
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
 setHead('');
}
function csProblem(u){if(!u)return'';if(u.indexOf('https://')!==0)return'Must start with https://';const i=u.indexOf('%s');if(i<0)return'Must contain %s';if(u.indexOf('%s',i+2)>=0)return'Use %s only once';
 const h=u.slice(8).search(/[\/?#]/);if(h===0||(h>0&&h+8>i)||i<9)return'%s cannot be in the website name';if(u.length>300)return'Address is too long';if(u.length<12||/[^\x21-\x7e]/.test(u)||/["'<>\\]/.test(u))return'Remove spaces and special characters';return'';}
function csCheck(){const i=document.getElementById('cfg-search'),m=document.getElementById('cs-msg'),b=document.getElementById('cs-save');if(!i||!m)return;const v=i.value.trim(),p=csProblem(v);
 m.textContent=p||(v?'Example search for "test": '+v.replace('%s','test'):'');if(b)b.disabled=!!p;}
// Deep links: perow://settings#privacy opens that section; #search, #downloads and #accessibility open the card (and its section) and flash its heading.
function gotoHash(){let h='';try{h=decodeURIComponent((location.hash||'').slice(1));}catch(_){return;}if(!h)return;
 const sec=document.getElementById('sec-'+h),el=sec?null:document.getElementById(h);if(!sec&&!el)return;
 const owner=sec||el.closest('.sec');if(!owner)return;setSection(owner.id.slice(4));
 const head=sec?document.getElementById('sec-title'):(el.closest('.card')||el).querySelector('h2')||el;
 if(el)(el.closest('.card')||el).scrollIntoView({block:'start'});
 if(head){head.style.outline='2px solid var(--accent)';head.style.outlineOffset='4px';setTimeout(()=>{head.style.outline='';head.style.outlineOffset='';},1600);}}
window.addEventListener('hashchange',gotoHash);
// A privacy change only reaches pages loaded from now on: say so and offer to reload the open tabs. The flag survives the page reload some switches cause.
function reloadHint(on){const h=document.getElementById('reload-hint');if(h)h.hidden=!on;try{if(on)sessionStorage.setItem('hy_rh','1');else sessionStorage.removeItem('hy_rh');}catch(_){}}
function reloadTabs(){post('reload_tabs');reloadHint(false);flashSaved();}
// The name has a dash, so it is built here (the page-message scan reads only [a-z_] names in post('...')).
const DEFAULT_BROWSER_MSG='set-default-browser';
function setDefaultBrowser(){post(DEFAULT_BROWSER_MSG);const m=document.getElementById('defbrowser-msg');if(m)m.textContent=' Asked your system. PEROW will say whether it worked.';}
function rsAsk(on){const c=document.getElementById('rs-confirm'),b=document.getElementById('rs-ask');if(c)c.hidden=!on;if(b)b.hidden=on;}
function rsDo(){post('cfg_reset_defaults');setTimeout(()=>location.reload(),500);}
// Keep history. Going back to "until close" while something is saved asks first; nothing is posted before the answer.
function hkPost(s){post('cfg_history_keep:'+s.value);s.dataset.now=s.value;if(s.value!=='session')s.dataset.saved='1';
 const d=document.getElementById('hk-row');if(d)d.textContent=s.options[s.selectedIndex].dataset.row;flashSaved();}
function hkPick(s){const a=document.getElementById('hk-ask');
 if(s.value==='session'&&s.dataset.saved==='1'){a.hidden=false;a.querySelector('.btn:not(.btn-del)').focus();return;}
 a.hidden=true;hkPost(s);}
function hkAnswer(yes){const s=document.getElementById('hk-keep');document.getElementById('hk-ask').hidden=true;
 if(yes){s.value='session';hkPost(s);s.dataset.saved='0';}else s.value=s.dataset.now;s.focus();}
document.addEventListener('keydown',e=>{const a=document.getElementById('hk-ask');if(e.key==='Escape'&&a&&!a.hidden){e.preventDefault();hkAnswer(false);}});
function kwRows(){return Array.from(document.querySelectorAll('#kw-rows [data-kw-row]'));}
function kwField(r,k){const i=r.querySelector('[data-kw='+k+']');return i?i.value.trim():'';}
function kwSay(m){const e=document.getElementById('kw-msg');if(e)e.textContent=m;}
function kwCollect(){const seen={},out=[];
 for(const r of kwRows()){const k=kwField(r,'key').toLowerCase(),n=kwField(r,'name'),u=kwField(r,'url');
  if(!k&&!n&&(!u||u==='https://'))continue;
  if(!/^[a-z0-9]{1,12}$/.test(k)){kwSay('A keyword is 1 to 12 letters or digits.');return null;}
  if(seen[k]){kwSay('Each keyword can be used once.');return null;}
  if(!n||n.length>40){kwSay('Give each keyword a name.');return null;}
  if(!/^https:\/\/[^\/?#\s%]+/.test(u)||(u.split('%s').length!==2)||u.length>300||/["'<>\\\s]/.test(u)){kwSay('The address must start with https:// and contain %s once.');return null;}
  seen[k]=1;out.push(encodeURIComponent(k)+','+encodeURIComponent(n)+','+encodeURIComponent(u));}
 kwSay('');return out.join('|');}
function kwSave(){const p=kwCollect();if(p===null)return;post('cfg_search_keywords:'+p);flashSaved();}
function kwAdd(){const tp=document.getElementById('kw-new'),box=document.getElementById('kw-rows');if(!tp||!box)return;box.appendChild(tp.content.cloneNode(true));const rs=kwRows(),f=rs[rs.length-1].querySelector('[data-kw=key]');if(f)f.focus();}
function kwRemove(b){const r=b.closest('[data-kw-row]');if(r)r.remove();kwSave();}
function kwReset(){post('cfg_search_keywords:');setTimeout(()=>location.reload(),150);}
function previewTheme(el){const pv=document.getElementById('theme-preview');if(!pv)return;let p;try{p=JSON.parse(el.dataset.pal||pv.dataset.active);}catch(_){return;}
 for(const k of ['bg','bar','card','fg','muted','border','accent'])pv.style.setProperty('--pv-'+k,p[k]);}
document.addEventListener('DOMContentLoaded',()=>{
 try{const o=JSON.parse(sessionStorage.getItem('hy_sec')||'null');sessionStorage.removeItem('hy_sec');
  if(o&&Date.now()-o.t<5000&&document.getElementById('sec-'+o.s)){setSection(o.s);
   const y=Math.max(0,Number(o.y)||0);if(y){window.scrollTo(0,y);window.addEventListener('load',()=>window.scrollTo(0,y));}}}catch(_){}
 document.querySelectorAll('.navlink').forEach(b=>b.addEventListener('click',()=>setSection(b.dataset.sec)));
 gotoHash();
 try{if(sessionStorage.getItem('hy_rh'))reloadHint(true);}catch(_){}
 const ps=document.getElementById('sec-privacy');if(ps)ps.addEventListener('change',e=>{if(e.target&&e.target.closest&&e.target.closest('.row'))reloadHint(true);});
 const q=document.getElementById('s-q');if(q){q.addEventListener('input',()=>filterSettings(q.value));q.addEventListener('keydown',e=>{if(e.key==='Escape'){q.value='';filterSettings('');}});}
 // "/" jumps to the settings search, unless a field is being typed in.
 document.addEventListener('keydown',e=>{if(e.key!=='/'||e.ctrlKey||e.metaKey||e.altKey||e.defaultPrevented)return;
  const a=document.activeElement,tg=a&&a.tagName?a.tagName.toUpperCase():'';
  if(tg==='INPUT'||tg==='TEXTAREA'||tg==='SELECT'||(a&&a.isContentEditable))return;
  if(q){e.preventDefault();q.focus();q.select();}});
 document.querySelectorAll('.theme-tile').forEach(t=>{t.addEventListener('mouseenter',()=>previewTheme(t));t.addEventListener('focus',()=>previewTheme(t));
  t.addEventListener('mouseleave',()=>{const pv=document.getElementById('theme-preview');if(pv)previewTheme(pv);});
  t.addEventListener('keydown',e=>{if((e.key==='Enter'||e.key===' ')&&e.target===t){e.preventDefault();t.click();}});});
});
)JS"
        << "</script></head><body><div class=\"settings\"><aside class=\"side\" aria-label=\"Settings sections\">"
        << "<div class=\"side-head\">" << build_horeyeus_mark_svg(32, cfg.brand_logo) << "<span>Settings</span></div>"
        << "<div><label class=\"sr-only\" for=\"s-q\">Search settings</label><input id=\"s-q\" class=\"input\" type=\"search\" autocomplete=\"off\" placeholder=\"Search settings\"></div>"
        << "<nav aria-label=\"Sections\">";
    for (const auto& n : nav) {
        out << "<button type=\"button\" class=\"navlink\" data-sec=\"" << n.id << "\"" << (active_sec == n.id ? " aria-current=\"page\"" : "") << ">" << page_icon(settings_nav_icon(n.id)) << n.label;
        if (std::string(n.id) == "account" && acc.is_signed_in()) out << " (@" << html_escape(acc.username) << ")";
        out << "</button>";
    }
    out << "</nav><div class=\"side-links\"><a class=\"btn btn-ghost btn-sm\" href=\"perow://home/\">Home</a>"
        << "<a class=\"btn btn-ghost btn-sm\" href=\"perow://downloads/\">Downloads</a><a class=\"btn btn-ghost btn-sm\" href=\"perow://history/\">History</a>"
        << "<a class=\"btn btn-ghost btn-sm\" href=\"perow://help/\">Where is it?</a>"
        << "<a class=\"btn btn-ghost btn-sm\" href=\"https://horeyeus.com/#docs\">Docs</a></div>"
        << build_creator_arch_svg(pal.fg) << "</aside><main class=\"main\">"
        << "<header class=\"page-head\"><div class=\"brand\"><span id=\"sec-art\">" << sec_art << "</span><div><h1 id=\"sec-title\">" << active_title << "</h1><p id=\"head-line\">"
        << (ext_head ? "Add-ons that change how PEROW works." : "Make PEROW feel right for you.") << "</p></div></div></header>"
        << "<p class=\"nores\" id=\"no-results\" hidden>No settings match your search.</p>"
        << "<div id=\"hy-saved\" class=\"toast\" role=\"status\" aria-live=\"polite\" hidden><span class=\"tick\" aria-hidden=\"true\">&#10003;</span><span>Saved</span></div>";

    // ==================== GENERAL ====================
    out << sec_open("general", "General")
        << "<div class=\"card\" id=\"search\">" << card_title("launch", "Search and startup") << "";
    {
        std::string seg = "<div class=\"segmented\" role=\"group\" aria-label=\"Search engine\">";
        for (const auto& [ek, el] : std::vector<std::pair<std::string, std::string>>{
                 {"ddg", "DuckDuckGo"}, {"brave", "Brave"}, {"startpage", "Startpage"}, {"wikipedia", "Wikipedia"}, {"scholar", "Scholar"},
                 {"custom", search_presets::label_for(cfg.custom_search_url, "Custom")}}) {
            if (ek == "custom" && !UserConfig::valid_custom_search_url(cfg.custom_search_url)) continue;
            const bool on = cfg.search_engine == ek || (ek == "wikipedia" && cfg.search_engine == "wiki");
            seg += "<button type=\"button\"" + std::string(on ? " class=\"on\"" : "") + " aria-pressed=\"" + (on ? "true" : "false") +
                   "\" onclick=\"post('cfg_engine:" + ek + "');setTimeout(()=>location.reload(),120);\">" + el + "</button>";
        }
        seg += "</div>";
        out << settings_row("Search engine", "Used by the address bar and the start page search box", "search engine duckduckgo brave startpage wikipedia scholar default", seg)
            << search_presets::settings_row_html(cfg)
            << settings_row("Home page", "The page new windows open on",
                            "homepage startup start page url",
                            "<input id=\"cfg-home\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.homepage) + "\" aria-label=\"Home page address\">"
                            "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_homepage:'+document.getElementById('cfg-home').value);flashSaved()\">Save</button>")
            << settings_row("Custom search", "Your own search address: https, with %s where the words go", "custom search engine url address own",
                            "<input id=\"cfg-search\" class=\"ctl-wide\" type=\"url\" placeholder=\"https://example.com/search?q=%s\" value=\"" +
                                html_escape(cfg.custom_search_url) + "\" aria-label=\"Custom search address\" oninput=\"csCheck()\">"
                                "<button type=\"button\" id=\"cs-save\" class=\"btn\" onclick=\"post('cfg_search_custom:'+document.getElementById('cfg-search').value);setTimeout(()=>location.reload(),150)\">Save and use</button>"
                                "<p class=\"muted\" id=\"cs-msg\" role=\"status\" aria-live=\"polite\">" +
                                html_escape(UserConfig::custom_search_problem(cfg.custom_search_url).empty()
                                                ? (UserConfig::custom_search_preview(cfg.custom_search_url).empty() ? std::string() : "Example search for \"test\": " + UserConfig::custom_search_preview(cfg.custom_search_url))
                                                : UserConfig::custom_search_problem(cfg.custom_search_url)) + "</p>")
            << settings_row("New tabs open", "What a new tab shows", "new tab page blank start homepage",
                            settings_choice("cfg_newtab", cfg.new_tab_page, {{"home", "Start page"}, {"homepage", "Home page"}, {"blank", "Blank page"}}, "New tabs open"))
            << settings_row("Language", "Language of the built-in pages", "language translate english french german spanish russian chinese",
                            "<div data-lang-picker></div>")
            << settings_row("Make PEROW the default browser", "Links from other programs open in PEROW. PEROW asks your system, which may ask you to confirm.",
                            "default browser xdg-settings make default links open",
                            "<button type=\"button\" class=\"btn\" onclick=\"setDefaultBrowser()\">Make default</button>"
                            "<span class=\"muted\" id=\"defbrowser-msg\" role=\"status\" aria-live=\"polite\"></span>")
            << settings_row("Import from another browser", "Bring your bookmarks and history from Chrome, Firefox, Edge and other browsers.",
                            "import chrome firefox edge brave opera vivaldi safari switch switching move bookmarks history other browser",
                            "<a class=\"btn\" href=\"perow://import/\">Import</a>")
            << settings_row("Set up PEROW", "A short walkthrough: import your data, pick a look, shortcuts, new tab page and default browser.",
                            "setup set up welcome onboarding first run again wizard tour walkthrough guide",
                            "<a class=\"btn\" href=\"perow://onboarding/\">Set up PEROW</a>");
    }
    const std::filesystem::path saved_data = pm && !pm->saved_dir().empty()
        ? std::filesystem::path(pm->saved_dir()) : std::filesystem::path(UserConfig::data_root_dir()) / "saved_data";
    const std::string keep = history_keep::shown(cfg.history_keep, cfg.synced_history_keep(), cfg.config_path());
    out << "</div>" << startup_pages::card_html(cfg, card_title("power", "When PEROW starts"), settings_row, settings_switch)
        << settings_keywords_card_html(keyword_rows) << "<div class=\"card\" id=\"downloads\">" << card_title("history", "Downloads and history") << ""
        << settings_row("Downloads", "See saved files and progress (" + shortcut_text("Ctrl+J") + ")", "downloads files folder", "<a class=\"btn\" href=\"perow://downloads/\">Open downloads</a>")
        << settings_row("Download folder", "Full path of the folder new downloads go to. Empty: your Downloads folder.", "download folder directory save location path",
                        "<input id=\"cfg-dl-dir\" class=\"ctl-wide\" type=\"text\" spellcheck=\"false\" value=\"" + html_escape(cfg.download_dir) +
                            "\" aria-label=\"Download folder\"><button type=\"button\" class=\"btn\" onclick=\"post('cfg_download_dir:'+document.getElementById('cfg-dl-dir').value)\">Save</button>")
        << settings_row("Ask where to save each file", "A save window opens for every download, starting in the download folder above.",
                        "ask where save download location folder prompt each file dialog",
                        settings_switch("cfg_ask_download", cfg.ask_download_location, "Ask where to save each file"))
#if defined(__linux__) && !defined(__APPLE__)
        << settings_row("Remember downloads after closing",
                        "The list is still there after a restart. Turning this off deletes the saved list, never your files. Downloads from isolated and Tor tabs are not saved.",
                        "remember keep downloads list history after closing restart save",
                        settings_switch("cfg_remember_downloads", cfg.remember_downloads, "Remember downloads after closing"))
#endif
#if defined(__linux__) && !defined(__APPLE__)
        << settings_row("Keep history",
                        "Pages older than this are deleted by themselves. Pages without a known date, such as an imported history, stay until you delete them.",
                        "history keep days save remember forget delete old automatically",
                        history_keep_select_html(keep, keep != "session" || history_keep::saved(saved_data)))
        << "<div id=\"hk-ask\" role=\"group\" aria-labelledby=\"hk-q\" hidden><p id=\"hk-q\"><strong>Delete the history saved on this computer?</strong></p>"
           "<p class=\"muted\">Pages in open windows stay in their lists until you close them.</p>"
           "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-del\" onclick=\"hkAnswer(true)\">Delete it</button>"
           "<button type=\"button\" class=\"btn\" onclick=\"hkAnswer(false)\">Cancel</button></div></div>"
#endif
        << settings_row("History", "<span id=\"hk-row\">" + history_keep::keep_text(keep).row + "</span>", "history clear saved browsing device", "<a class=\"btn\" href=\"perow://history/\">Open history</a>")
        << settings_row("Share the current page", "Copy the address of the page you are viewing", "share url link copy", "<button type=\"button\" class=\"btn\" onclick=\"post('share_url')\">Share current URL</button>")
        << "</div><div class=\"card\">" << card_title("sync", "Updates") << ""
        << settings_row("Update automatically", "Verify the SHA-256 checksum and update PEROW when started from the desktop launcher",
                        "auto update launcher check updates version",
                        settings_switch("cfg_auto_update", cfg.auto_update_enabled, "Update automatically") +
                            "<button type=\"button\" class=\"btn\" onclick=\"post('check_updates')\">Check for updates now</button>")
        << "</div></section>";

    // ==================== APPEARANCE ====================
    out << sec_open("appearance", "Appearance")
        << "<div class=\"card\" id=\"themes\" data-keywords=\"theme colours colors dark light palette preview\">" << card_title("moon", "Theme") << ""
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
        << logo_card_html(cfg)
        << "<div class=\"card\" id=\"corners\" data-keywords=\"corners square round angled shape\">" << card_title("focus", "Corners") << ""
        << "<p class=\"muted\">Shape of every corner in the browser: tabs, buttons, the address bar, menus and these pages.</p>"
        << "<div class=\"segmented\" role=\"group\" aria-label=\"Corner style\">";
    for (const auto& [ck, cl] : corners::styles()) {
        const bool on = (cfg.corner_style == ck);
        out << "<a" << (on ? " class=\"on\" aria-current=\"true\"" : "") << " href=\"perow://settings/?tab=themes&amp;corners=" << ck << "#corners\">" << html_escape(cl) << "</a>";
    }
    out << "</div></div>" << build_layout_settings_cards_html(cfg) << "<div class=\"card\">" << card_title("eye", "Display") << ""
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
                        cfg.search_engine == "custom" ? std::string("Not used with this search engine. What you type is sent only when you press Enter.")
                            : "What you type in the address bar is sent to " + settings_engine_name(cfg) + " to get suggestions. Off while Tor mode is on.",
                        "suggestions live search web provider autocomplete privacy",
                        settings_switch("cfg_websug", cfg.web_suggestions_enabled, "Live search suggestions"));
#if defined(__linux__) && !defined(__APPLE__)
    out << settings_row("Window buttons above the tabs",
                        "Shows macOS-style close, minimize and maximize buttons in the thin row above the tabs. Takes effect the next time PEROW starts.",
                        "window buttons title bar decorations close minimize maximize macos",
                        settings_switch("cfg_winbtn", cfg.linux_window_buttons, "Window buttons above the tabs"));
#endif
    out << "</div>"
        << "<div class=\"card\" data-keywords=\"custom theme studio create colours\">" << card_title("sun", "Custom theme studio") << ""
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
        << "<div class=\"card\" data-keywords=\"share import export ptheme theme code market publish\">" << card_title("mail", "Share or import a theme") << ""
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

    // ==================== PRIVACY AND SECURITY ====================
    out << sec_open("privacy", "Privacy and security")
        << "<p class=\"muted\" id=\"reload-hint\" role=\"status\" aria-live=\"polite\" hidden>Applies to pages you load from now on. "
           "<button type=\"button\" class=\"btn btn-sm\" onclick=\"reloadTabs()\">Reload open tabs</button> "
           "<button type=\"button\" class=\"btn btn-ghost btn-sm\" onclick=\"reloadHint(false)\">Dismiss</button></p>"
        << privacy_checkup::card_html(cfg)
        << "<div class=\"card\">" << card_title("blocked", "Tracking protection") << ""
        << settings_row("Strict third-party tracker blocking", "Blocks cookies that other sites set while you browse, every time PEROW starts. Some embedded logins, comments and payment boxes may stop working (off by default).",
                        "tracker blocking strict itp cookies shield third party",
                        settings_switch("cfg_strict_trk", cfg.strict_tracker_block_on_start, "Strict third-party tracker blocking"))
        << settings_row("Strip tracking parameters from links", "Removes tracking tags such as utm_*, fbclid and gclid from addresses you open. A few links that need such a tag may land on a different page (off by default).",
                        "strip tracking parameters utm fbclid gclid clean urls",
                        settings_switch("cfg_cleantrack", cfg.strip_tracking_params, "Strip tracking parameters from links"))
        << settings_row("Block ads and trackers with a filter list", "PEROW never downloads a list by itself. Download one in EasyList format yourself and give its file below.",
                        "ads trackers filter list easylist adblock block ublock",
                        settings_switch("cfg_adblock", cfg.adblock_enabled, "Block ads and trackers with a filter list"))
        << settings_row("Filter list file", cfg.filter_list_path.empty() || cfg.filter_list_file_exists()
                                                ? "Full path of the list file, for example /home/you/easylist.txt"
                                                : "The file was not found. Check the path.",
                        "filter list file path easylist adblock",
                        "<input id=\"cfg-filter-list\" class=\"ctl-wide\" type=\"text\" spellcheck=\"false\" value=\"" +
                            html_escape(UserConfig::valid_filter_list_path(cfg.filter_list_path) ? cfg.filter_list_path : std::string()) + "\" aria-label=\"Filter list file\">"
                            "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_filter_list:'+document.getElementById('cfg-filter-list').value.trim());flashSaved()\">Save</button>")
        << settings_row("Progress and badges on the home page", "Daily streak, progress rings and badges. Counted and stored only on this computer, never sent anywhere (on by default)",
                        "engagement streak badges achievements progress rings home stats",
                        settings_switch("cfg_engage", cfg.engagement_badges_enabled, "Progress and badges on the home page"))
        << (kAiCompanionAvailable ? std::string(
settings_row("Send debug logs and install debug triggers", "Off by default. When on, a short redacted log (error codes, app version, system; never page addresses, content, chats or keys) is sent to horeyeus.com after a crash or an AI error. Turning it off clears the log",
                        "debug logs triggers crash report diagnostics send",
                        settings_switch("cfg_debuglogs", cfg.debug_logs_enabled, "Send debug logs and install debug triggers"))
 + settings_row("PEROW AI", "Choose the AI mode (free local, subscription or your own key), the model and the AI sandbox folder",
                        "ai assistant claude ollama local model subscription key sandbox",
                        "<a class=\"btn btn-sm\" href=\"perow://ai/\">Open AI settings</a>")
) : std::string())
        << "</div><div class=\"card\">" << card_title("filter", "Privacy suite (all off by default)") << ""
        << settings_row("Isolate tabs", "Gives each tab its own cookies and storage, so sites cannot connect your tabs. You will have to sign in again in every tab.", "isolation isolate tabs iso sessions",
                        settings_msg_switch("priv_isolate_toggle", cfg.isolate_tabs, "Isolate tabs"))
        << settings_row("Route the whole browser through Tor", "Sends all pages through the Tor network to hide your address. Needs Tor on the SOCKS5 port below, and pages load more slowly.", "tor onion proxy socks whole browser",
                        settings_msg_switch("priv_tor_browser_toggle", cfg.tor_whole_browser, "Route the whole browser through Tor"))
        << settings_row("Block JavaScript", "Stops every script on web pages. It blocks most tracking, but many sites will look broken or not work at all.", "javascript js blocker scripts",
                        settings_msg_switch("priv_js_toggle", cfg.js_blocker_enabled, "Block JavaScript"))
        << settings_row("Tor SOCKS5 port (" + std::to_string(cfg.tor_socks_port) + ")", "9050 for the system Tor daemon, 9150 for Tor Browser", "tor port socks 9050 9150",
                        "<input id=\"cfg-tor-port\" class=\"ctl-short\" type=\"text\" value=\"" + std::to_string(cfg.tor_socks_port) + "\" aria-label=\"Tor SOCKS5 port\">"
                        "<button type=\"button\" class=\"btn" + std::string(cfg.tor_socks_port == 9050 ? " btn-primary" : "") + "\" onclick=\"post('cfg_tor_port:9050')\">9050</button>"
                        "<button type=\"button\" class=\"btn" + std::string(cfg.tor_socks_port == 9150 ? " btn-primary" : "") + "\" onclick=\"post('cfg_tor_port:9150')\">9150</button>"
                        "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_tor_port:'+document.getElementById('cfg-tor-port').value);flashSaved()\">Save port</button>")
        << "</div>";
#if defined(__linux__) && !defined(__APPLE__)
    out << permission_defaults::card_html(cfg, card_title("camera", "What sites may ask for"), settings_row, [](const std::string& msg, const std::string& current, const std::vector<std::pair<std::string, std::string>>& options, const std::string& label) { return settings_choice(msg, current, options, label); });
#endif
    out << "<div class=\"card\">" << card_title("archive", "Your data and tools") << ""
        << settings_row("Site settings", "Permissions and saved data for each website", "site settings permissions per site camera microphone location cookies",
                        "<a class=\"btn\" href=\"perow://site-settings\">Site settings&hellip;</a>")
        << settings_row("Delete browsing data", "Remove history, cookies and the cache for a time range", "clear browsing data history cookies cache delete erase",
                        "<a class=\"btn\" href=\"perow://clear-data\">Delete browsing data&hellip;</a>")
#if defined(__linux__)
        << settings_row("Delete the cookies of a saved session when I close PEROW",
                        "PEROW always forgets cookies when it closes, except on the websites under Stay signed in. Only Save all session data keeps the others too. Switched on, those are deleted as well.",
                        "cookies delete exit close clear sign out session",
                        settings_switch("cfg_clear_cookies_exit", cfg.clear_cookies_on_exit, "Delete the cookies of a saved session when I close PEROW"))
#else
        << settings_row("Delete cookies when I close PEROW", "Sites listed below keep their cookies that have an expiry date after a normal close; cookies that end when the browser closes are always removed.",
                        "cookies delete exit close clear sign out session",
                        settings_switch("cfg_clear_cookies_exit", cfg.clear_cookies_on_exit, "Delete cookies when I close PEROW"))
        << settings_row("Sites that keep their cookies", "Website addresses separated by commas, for example example.com, mail.example.org. Their subdomains keep cookies too.",
                        "cookies keep sites exceptions allow list exit",
                        "<input id=\"cfg-cookie-keep\" class=\"ctl-wide\" type=\"text\" spellcheck=\"false\" placeholder=\"example.com, mail.example.org\" value=\"" +
                            html_escape(cfg.cookie_keep_sites.empty() ? std::string() : [&] { std::string s; for (char c : UserConfig::sanitize_cookie_keep_sites(cfg.cookie_keep_sites)) { s += c; if (c == ',') s += ' '; } return s; }()) +
                            "\" aria-label=\"Sites that keep their cookies\"><button type=\"button\" class=\"btn\" onclick=\"post('cfg_cookie_keep:'+document.getElementById('cfg-cookie-keep').value.trim());flashSaved()\">Save</button>")
#endif
        << settings_row("Recently closed tabs", "Open a tab you closed by mistake", "recently closed tabs reopen undo restore",
                        "<a class=\"btn\" href=\"perow://recently-closed\">Recently closed tabs</a>")
        << "</div>";
    {
        // Site modes: how typed links to each site open (isolated / Tor / standard).
        site_modes::Rules rules;
        rules.load(UserConfig::data_root_dir());
        out << "<div class=\"card\" id=\"site-modes\" data-keywords=\"site modes isolated tor standard\">" << card_title("location", "Site modes") << ""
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
    out << build_saved_sites_settings_section(pm, &cfg) << "</section>";

    // ==================== TABS AND BROWSING ====================
    out << sec_open("browsing", "Tabs and browsing")
        << "<div class=\"card\">" << card_title("layers", "Tabs and windows") << ""
        // "Block" is the opposite of the saved allow_popups, so the switch posts the inverted value to the existing cfg_popups message.
        << settings_row("Block pop-up windows", "Stops websites from opening extra windows. You can allow a site on its own in Site settings.",
                        "popups pop-up windows blocker block allow",
                        "<label class=\"switch\"><span class=\"sr-only\">Block pop-up windows</span><input type=\"checkbox\" role=\"switch\" id=\"cfg-block-popups\"" +
                            std::string(cfg.allow_popups ? "" : " checked") +
                            " onchange=\"post('cfg_popups:'+(this.checked?'0':'1'));flashSaved()\"><span class=\"track\"></span></label>"
                            "<a class=\"btn btn-sm\" href=\"perow://site-settings\">Site settings&hellip;</a>")
        << settings_row("Free memory from tabs you haven't used", "A background tab you have not looked at for this long is unloaded to free memory. It reloads when you open it.",
                        "memory saver unload sleep discard idle tabs ram",
                        settings_choice("cfg_unload_minutes", std::to_string(UserConfig::valid_unload_idle_minutes(cfg.unload_idle_tabs_minutes) ? cfg.unload_idle_tabs_minutes : 0),
                                        {{"0", "Off"}, {"15", "After 15 minutes"}, {"30", "After 30 minutes"}, {"60", "After 1 hour"}}, "Free memory from tabs you haven't used"))
        << settings_row("Ask before closing a window with several tabs", "A message asks you first, so a stray click does not close your tabs. PEROW always asks while files are downloading.",
                        "confirm close window tabs ask warn several many",
                        settings_switch("cfg_confirm_close", cfg.confirm_close_tabs, "Ask before closing a window with several tabs"))
        << link_tab_rows_html(cfg)
        << settings_row("Make websites dark (experimental)", "Darkens pages that only come in a light theme. Some sites may look odd; turn it off if one does.",
                        "dark mode websites force dark night theme invert experimental",
                        settings_switch("cfg_force_dark", cfg.force_dark_web, "Make websites dark (experimental)"))
        << settings_row("Split-screen tabs", "View two tabs side by side (" + shortcut_text("Ctrl+\\") + ")", "split screen tabs side by side",
                        "<button type=\"button\" class=\"btn\" onclick=\"post('split_toggle')\">Toggle split screen</button>")
        << settings_row("Default page zoom (" + std::to_string(zoom_pct) + "%)", "Applied to new tabs", "zoom page size default percent",
                        settings_zoom_select(cfg.default_zoom))
        << settings_row("Sites with their own zoom", "A site you zoomed on its own keeps that zoom instead of the default.", "zoom sites own per site manage remembered",
                        "<a class=\"btn\" href=\"perow://site-settings\">Manage&hellip;</a>");
#if defined(__linux__) || defined(__APPLE__) || defined(_WIN32)
    out << settings_row("Smallest tab size", "Tabs get smaller as the window narrows or more tabs open. At this size they stop and the tab strip scrolls.",
                        "tab size width shrink small narrow scroll",
                        settings_choice("cfg_tab_min", cfg.tab_min_size, {{"tiny", "Tiny"}, {"small", "A few letters"}, {"readable", "Readable title"}}, "Smallest tab size"))
        << settings_row("Close button on tabs", "Small tabs show it only on the active tab. A middle click closes any tab.",
                        "tab close button x hover middle click",
                        settings_choice("cfg_tab_close", cfg.tab_close_button, {{"hover", "When pointing at a tab"}, {"always", "On every tab"}, {"active", "Only on the active tab"}}, "Close button on tabs")
                            .insert(7, " style=\"width:240px;max-width:100%\""))  // 7: after "<select"
        << settings_row("Rearrange tabs by dragging", "Drag a tab left or right and the other tabs make room as you go. Off keeps every tab in its place; you can still pull a tab out into its own window.",
                        "tab drag move reorder rearrange order animation slide",
                        settings_choice("cfg_tab_drag", cfg.tab_drag_mode, {{"animated", "Animated"}, {"instant", "No animation"}, {"off", "Off"}}, "Rearrange tabs by dragging"));
    out << settings_row("Bookmarks bar", "Show your bookmarks in a row under the toolbar. " + shortcut_text("Ctrl+Shift+B") + " turns it on or off.",
                        "bookmarks bar toolbar favorites row shortcut",
                        settings_choice("cfg_bmbar_mode", cfg.bookmarks_bar_mode_effective(),
                                        {{"always", "Always"}, {"new_tab_only", "Only on the new tab page"}, {"never", "Never"}}, "Bookmarks bar"));
#endif
#if defined(__linux__) && !defined(__APPLE__)
    // The card comes without its closing tag: the next "</div>" closes it, the one here closes "Tabs and windows".
    out << "</div>" << external_links::card_html(cfg, card_title("mail", "Email links"));
#endif
    out << "</div><div class=\"card\">" << card_title("type", "Writing") << ""
        << settings_row("Check spelling while I type", "Uses dictionaries installed on this computer. Nothing is sent anywhere.",
                        "spell check spelling dictionary typo language writing",
                        settings_switch("cfg_spell", cfg.spell_check, "Check spelling while I type"))
        // The saved address lives in the password manager: when that is turned off there is nothing to edit or fill,
        // so the row shows a disabled switch and no link (the passwords page itself would only say "turned off").
        << settings_row("Offer to fill address forms",
                        cfg.password_manager_enabled
                            ? "Adds Fill address to the page menu. The address you save stays on this computer and is filled only when you choose it."
                            : "Needs the Password manager, which is turned off. Turn it on under Extensions to fill address forms.",
                        "autofill address forms fill name street phone email",
                        cfg.password_manager_enabled
                            ? settings_switch("cfg_autofill", cfg.autofill_enabled, "Offer to fill address forms") +
                                  "<a class=\"btn btn-sm\" href=\"perow://passwords/\">Edit address&hellip;</a>"
                            : "<label class=\"switch\"><span class=\"sr-only\">Offer to fill address forms</span>"
                              "<input type=\"checkbox\" role=\"switch\" disabled aria-disabled=\"true\"><span class=\"track\"></span></label>")
        << settings_row("Spelling languages", "Language codes separated by commas, like en_US, de_DE. Empty uses the language of PEROW.",
                        "spell check spelling languages dictionary codes en_US de_DE",
                        "<input id=\"cfg-spell-langs\" class=\"ctl-mid\" type=\"text\" spellcheck=\"false\" placeholder=\"en_US\" value=\"" +
                            html_escape(UserConfig::sanitize_spell_languages(cfg.spell_check_languages)) + "\" aria-label=\"Spelling languages\">"
                            "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_spell_langs:'+document.getElementById('cfg-spell-langs').value.trim());flashSaved()\">Save</button>")
        << "</div><div class=\"card\">" << card_title("camera", "Media") << ""
        << settings_row("Smooth media playback", "GPU video compositing, MediaSource, WebAudio, WebGL, accelerated canvas and smooth scrolling", "media video smooth playback gpu mse webgl",
                        settings_switch("cfg_smooth_media", cfg.smooth_media_playback, "Smooth media playback"))
        << settings_row("Mouse gestures", "Hold the right mouse button and drag on a page. Left goes back, right goes forward, up then down reloads, down then right closes the tab. A short press still opens the menu. Off by default.",
                        "mouse gestures drag right button back forward reload close tab",
                        settings_switch("cfg_gestures", cfg.mouse_gestures, "Mouse gestures"))
        << settings_row("Smooth scrolling", "Pages glide when you scroll with the wheel or keys. Turn off for instant jumps.", "smooth scrolling animation scroll glide wheel",
                        settings_switch("cfg_smooth_scroll", cfg.smooth_scrolling, "Smooth scrolling"))
        << settings_row("Full-screen videos automatically", "Off by default so videos play inline. Turn on to expand playing videos automatically", "auto fullscreen full-screen video",
                        settings_switch("cfg_autofs", cfg.auto_fullscreen_videos, "Full-screen videos automatically"))
#if defined(__linux__) && !defined(__APPLE__)
        // The reader card comes without its closing tag, like the one for email links.
        << "</div>" << reader_look::card_html(cfg, card_title("eye", "Reader mode"), settings_row, [](const std::string& msg, const std::string& current, const std::vector<std::pair<std::string, std::string>>& options, const std::string& label) { return settings_choice(msg, current, options, label); })
#endif
        << "</div><div class=\"card\">" << card_title("code", "Power users") << ""
        << settings_row("Vim-style command prompt", "Press : to open a command bar. Off by default; every action is also in the menu and Settings",
                        "vim command prompt keyboard power user",
                        settings_switch("cfg_vim_mode", cfg.vim_mode_enabled, "Vim-style command prompt"))
        << settings_row("Web inspector", "Inspect DOM, network and console on the active tab (F12 or " + shortcut_text("Ctrl+Shift+I") + ")", "devtools developer inspector f12",
                        "<button type=\"button\" class=\"btn btn-primary\" onclick=\"post('devtools')\">Open developer tools</button>")
        << "</div></section>";

    // ==================== ACCOUNT AND SYNC ====================
    out << sec_open("account", "Account and sync") << "<div class=\"card\" data-keywords=\"account sign in sync forum karma\">" << card_title("account", "PEROW account") << "";
    if (acc.is_signed_in()) {
        out << "<div class=\"row\"><div><span class=\"row-title\">Signed in as @" << html_escape(acc.username) << "</span>"
            << "<span class=\"row-desc\"><span class=\"pill ok\">Active session</span> <span class=\"pill accent\">Karma: " << acc.karma << "</span></span>"
            << "<span class=\"row-desc\">Your account stays signed in across this browser, the website, the extensions market and the community forum.</span></div>"
            << "<div class=\"row-ctl\"><a class=\"btn btn-primary\" href=\"perow://account/\">Manage account</a><a class=\"btn\" href=\"perow://forum/\">Open forum</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('account_signout:')\">Sign out</button></div></div>";
    } else {
        out << "<div class=\"row\"><div><span class=\"row-title\">Not signed in yet</span>"
            << "<span class=\"row-desc\">Use your forum username and password (no email or phone) across the whole project and inside PEROW.</span></div>"
            << "<a class=\"btn btn-primary\" href=\"perow://account/\">Sign in or create an account</a></div>";
    }
    out << "</div></section>";

    // ==================== EXTENSIONS ====================
    out << extensions_section::section_html(cfg, exts, builtin_passwords, sec_open("extensions", "Extensions"));

    // ==================== SHORTCUTS ====================
    {
        keybinds::Keymap km;
        km.load(UserConfig::data_root_dir());
        out << sec_open("shortcuts", "Shortcuts") << shortcut_groups::card_style()
            << "<div class=\"card\" id=\"kb-sets\" data-keywords=\"keyboard shortcuts keybinds reset\">" << card_title("keyboard", "Ready-made shortcuts")
            << settings_row("Shortcut set", shortcut_groups::set_description(km),
                            "preset firefox chrome keyboard shortcuts keybinds switch layout reset all defaults", shortcut_groups::set_control_html(km))
            << shortcut_groups::set_question_html(km)
            << "</div><div class=\"card\" id=\"kb-edit\" data-keywords=\"keyboard shortcuts keybinds\">" << shortcut_groups::card_body_html(km)
            << "</div>" << shortcut_groups::card_script() << "</section>";
    }

    // ==================== ADVANCED ====================
    out << sec_open("advanced", "Advanced")
        << "<div class=\"card\">" << card_title("speed", "Performance") << ""
        << settings_row("GPU hardware acceleration", "Force WebKit GPU compositing and the DMA-BUF renderer on every page (applies to new tabs and the next launch). Off by default",
                        "gpu hardware acceleration dma-buf compositing performance",
                        settings_switch("cfg_hardware", cfg.hardware_acceleration, "GPU hardware acceleration"))
        << "</div><div class=\"card\">" << card_title("network", "Service addresses") << ""
        << settings_row("Extensions store URL", "", "extensions store url market",
                        "<input id=\"cfg-store-url\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.extensions_store_url) + "\" aria-label=\"Extensions store URL\">"
                        "<button class=\"btn\" onclick=\"post('cfg_store_url:'+document.getElementById('cfg-store-url').value);flashSaved()\">Save store URL</button>")
        << settings_row("Community forum URL", "", "forum community url",
                        "<input id=\"cfg-forum-url\" class=\"ctl-wide\" type=\"text\" value=\"" + html_escape(cfg.forum_url) + "\" aria-label=\"Community forum URL\">"
                        "<button class=\"btn\" onclick=\"post('cfg_forum_url:'+document.getElementById('cfg-forum-url').value);flashSaved()\">Save forum URL</button>")
        ; out << changed_settings::card_in_place(cfg, card_title("history", "Settings you changed"), out.str()); out  // the page so far gives two titles
        << "</div><div class=\"card\" data-keywords=\"reset settings defaults restore factory start over\">" << card_title("sync", "Reset settings") << ""
        << settings_row("Reset settings to defaults", "Puts every PEROW setting back to how it was when you installed it. Your bookmarks, history, saved passwords, extensions and downloads are kept.",
                        "reset settings defaults restore factory start over",
                        "<button type=\"button\" class=\"btn btn-del\" id=\"rs-ask\" onclick=\"rsAsk(true)\">Reset settings to defaults</button>")
        << "<div id=\"rs-confirm\" hidden><p><strong>Reset all settings?</strong></p>"
           "<p class=\"muted\">This cannot be undone. Only settings change; your bookmarks, history, saved passwords and extensions are kept.</p>"
           "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-del\" onclick=\"rsDo()\">Yes, reset settings</button>"
           "<button type=\"button\" class=\"btn\" onclick=\"rsAsk(false)\">Cancel</button></div></div>"
        << "</div><div class=\"card\" data-keywords=\"config ini export import backup edit raw\">" << card_title("archive", "Export and import config (config.ini)") << ""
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
