#pragma once

#include "bookmarks.hpp"
#include "config.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace prowseir {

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

inline std::string build_home_page_html(const BookmarkManager& bm, const UserConfig& cfg) {
    ThemePalette pal = cfg.palette();
    std::string bg = pal.bg;
    std::string panel = pal.bar;
    std::string fg = pal.fg;
    std::string muted = pal.muted;
    std::string accent = pal.accent;
    std::string accent_fg = pal.accent_fg;
    std::string ok = pal.ok;
    std::string border = pal.border;
    std::string strong_border = pal.strong;

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>PROWSEIR BASE // Free No-AI Browser</title><style>"
        << "*{box-sizing:border-box;}"
        << "body{margin:0;background:" << bg << ";color:" << fg
        << ";font-family:'JetBrains Mono','DejaVu Sans Mono',monospace;padding:28px 22px;line-height:1.5;}"
        << ".wrap{max-width:1020px;margin:0 auto;}"
        << ".header-row{display:flex;align-items:flex-end;justify-content:space-between;flex-wrap:wrap;gap:14px;"
        << "border-bottom:3px solid " << strong_border << ";padding-bottom:14px;margin-bottom:14px;}"
        << ".brand-lockup{display:flex;align-items:center;gap:16px;}"
        << ".brand-logo{width:88px;height:88px;display:block;border:2px solid " << strong_border << ";background:#000;}"
        << ".brand-text h1{font-size:32px;letter-spacing:3px;margin:0;line-height:1.05;}"
        << ".base-tag{display:inline-block;margin-top:6px;padding:2px 8px;border:1px solid " << ok
        << ";color:" << ok << ";font-size:11px;font-weight:bold;letter-spacing:1.2px;}"
        << ".toolbar-pills{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:18px;align-items:center;}"
        << ".pill{background:" << panel << ";color:" << fg << ";border:1px solid " << border
        << ";padding:5px 10px;font-size:12px;font-family:inherit;cursor:pointer;text-decoration:none;}"
        << ".pill:hover,.pill.active{background:" << accent << ";color:" << accent_fg << ";border-color:" << accent << ";font-weight:bold;}"
        << ".search-wrap{background:" << panel << ";border:2px solid " << strong_border << ";padding:12px;margin-bottom:22px;}"
        << ".search-box{display:flex;gap:8px;margin-bottom:10px;}"
        << "input[type=text]{flex:1;background:" << bg << ";color:" << fg << ";border:2px solid " << border
        << ";padding:12px 14px;font-size:15px;font-family:inherit;}"
        << "input[type=text]:focus{outline:none;border-color:" << accent << ";}"
        << "button.go{background:" << accent << ";color:" << accent_fg << ";border:2px solid " << accent
        << ";padding:12px 22px;font-size:14px;font-weight:bold;font-family:inherit;cursor:pointer;}"
        << "button.go:hover{opacity:0.9;}"
        << ".engines{display:flex;gap:6px;flex-wrap:wrap;font-size:12px;align-items:center;color:" << muted << ";}"
        << ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(280px,1fr));gap:14px;margin-bottom:20px;}"
        << ".card{border:1px solid " << border << ";border-top:3px solid " << strong_border
        << ";padding:14px;background:" << panel << ";}"
        << ".card h2{margin:0 0 10px 0;font-size:13px;color:" << accent << ";text-transform:uppercase;letter-spacing:1.2px;}"
        << ".tile-list a{display:flex;justify-content:space-between;align-items:center;color:" << fg
        << ";text-decoration:none;border:1px solid " << border << ";padding:8px 10px;margin-top:7px;background:" << bg << ";}"
        << ".tile-list a:hover{background:" << fg << ";color:" << bg << ";border-color:" << fg << ";}"
        << ".badge-ok{color:" << ok << ";font-size:11px;font-weight:bold;}"
        << ".cmd-grid{display:grid;grid-template-columns:1fr 1fr;gap:6px 10px;font-size:12px;}"
        << "kbd{border:1px solid " << accent << ";color:" << accent << ";padding:1px 5px;font-weight:bold;}"
        << ".stat-row{display:flex;gap:12px;flex-wrap:wrap;margin-top:8px;font-size:12px;color:" << muted << ";}"
        << ".stat-box{border:1px solid " << border << ";padding:6px 10px;background:" << bg << ";}"
        << ".stat-box strong{color:" << ok << ";}"
        << ".footer{border-top:1px solid " << border << ";padding-top:12px;font-size:12px;color:" << muted
        << ";display:flex;justify-content:space-between;flex-wrap:wrap;gap:8px;}"
        << "</style><script>"
        << "let engine='" << html_escape(cfg.search_engine) << "';"
        << "function post(m){try{window.webkit.messageHandlers.prowseir.postMessage(m);}catch(_){}}"
        << "function setEngine(e){engine=e;post('cfg_engine:'+e);document.querySelectorAll('[data-eng]').forEach(b=>b.classList.toggle('active',b.dataset.eng===e));}"
        << "function goSearch(){"
        << "const q=document.getElementById('q').value.trim();if(!q)return false;"
        << "if(/^(https?:\\/\\/|file:\\/\\/|prowseir:\\/\\/|about:)/i.test(q)){location.href=q;return false;}"
        << "if(q.includes('.')&&!q.includes(' ')){location.href='https://'+q;return false;}"
        << "const eq=encodeURIComponent(q);"
        << "const map={ddg:'https://duckduckgo.com/?q=',wikipedia:'https://en.wikipedia.org/w/index.php?search=',"
        << "scholar:'https://scholar.google.com/scholar?q=',brave:'https://search.brave.com/search?q=',"
        << "startpage:'https://www.startpage.com/sp/search?query='};"
        << "location.href=(map[engine]||map.ddg)+eq;return false;}"
        << "</script></head><body><div class=\"wrap\">"
        << "<div class=\"header-row\">"
        << "<div class=\"brand-lockup\"><img class=\"brand-logo\" src=\"prowseir://logo/\" alt=\"Prowseir Logo\">"
        << "<div class=\"brand-text\"><h1>PROWSEIR BASE</h1><span class=\"base-tag\">FREE BASE BROWSER // NO AI // HIGH-CONTRAST</span></div></div>"
        << build_creator_arch_svg(fg)
        << "</div>"
        << "<div class=\"toolbar-pills\">"
        << "<span style=\"font-size:12px;color:" << muted << ";\">THEMES (7):</span>";
    for (const auto& [tk, tl] : UserConfig::all_themes()) {
        out << "<button type=\"button\" class=\"pill" << (cfg.theme_name() == tk ? " active" : "")
            << "\" onclick=\"post('cfg_theme:" << tk << "')\">" << tl << "</button>";
    }
    out << "<a class=\"pill\" href=\"prowseir://bookmarks/\">BOOKMARKS (" << bm.page_bookmarks().size() << ")</a>"
        << "</div>"
        << "<div class=\"search-wrap\">"
        << "<form class=\"search-box\" onsubmit=\"return goSearch();\">"
        << "<input id=\"q\" type=\"text\" placeholder=\"Search the web, type a URL, or use ?w / ?s / ?b / ?ddg shortcuts in the address bar...\">"
        << "<button class=\"go\" type=\"submit\">GO</button></form>"
        << "<div class=\"engines\"><span>Search engine:</span>";

    const std::vector<std::pair<std::string, std::string>> engines = {
        {"ddg", "DuckDuckGo"}, {"wikipedia", "Wikipedia"}, {"scholar", "Google Scholar"},
        {"brave", "Brave"}, {"startpage", "Startpage"}
    };
    for (const auto& [ek, el] : engines) {
        out << "<button type=\"button\" data-eng=\"" << ek << "\" class=\"pill"
            << (cfg.search_engine == ek ? " active" : "")
            << "\" onclick=\"setEngine('" << ek << "')\">" << el << "</button>";
    }

    out << "</div></div>"
        << "<div class=\"grid\">"
        << "<div class=\"card\"><h2>Quick Launch &amp; Bookmarks</h2><div class=\"tile-list\">"
        << "<a href=\"prowseir://bookmarks/\"><span>All Saved Bookmarks</span><span class=\"badge-ok\">"
        << bm.page_bookmarks().size() << " SAVED</span></a>";

    size_t shown = 0;
    for (const auto& p : bm.page_bookmarks()) {
        if (shown >= 4) break;
        out << "<a href=\"" << html_escape(p.url) << "\"><span>" << html_escape(p.title.substr(0, 30))
            << "</span><span class=\"badge-ok\">BOOKMARK</span></a>";
        ++shown;
    }
    if (shown == 0) {
        out << "<a href=\"https://duckduckgo.com\"><span>DuckDuckGo Search</span><span class=\"badge-ok\">WEB</span></a>"
            << "<a href=\"https://en.wikipedia.org\"><span>Wikipedia</span><span class=\"badge-ok\">WEB</span></a>";
    }

    out << "</div></div>"
        << "<div class=\"card\"><h2>Command Prompt (:) &amp; Shortcuts</h2><div class=\"cmd-grid\">"
        << "<div><kbd>:</kbd> Command bar</div><div><kbd>Ctrl+F</kbd> Find in page</div>"
        << "<div><kbd>:s</kbd> Save all data</div><div><kbd>Ctrl+Shift+T</kbd> Reopen tab</div>"
        << "<div><kbd>:rt</kbd> Rm trackers</div><div><kbd>Ctrl+D</kbd> Bookmark</div>"
        << "<div><kbd>:rc</kbd> Rm cookies</div><div><kbd>Ctrl+Tab</kbd> Next tab</div>"
        << "<div><kbd>:c</kbd> Purge cache</div><div><kbd>Ctrl++/-</kbd> Zoom</div>"
        << "<div><kbd>:theme</kbd> Switch theme</div><div><kbd>:engine</kbd> Search engine</div>"
        << "<div><kbd>:bms</kbd> Bookmarks</div><div><kbd>:q</kbd> Quit cleanly</div>"
        << "</div></div>"
        << "<div class=\"card\"><h2>Pure Privacy Browser (Zero AI)</h2>"
        << "<div style=\"font-size:12px;color:" << muted << ";\">Prowseir Base is a fast, distraction-free, <strong>100% AI-free</strong> native C++ web browser. "
        << "Click <strong>SHIELD</strong> on the toolbar for live tracker/cookie controls and instant theme switching.</div>"
        << "<div class=\"stat-row\">"
        << "<div class=\"stat-box\">AI Modules: <strong>NONE (0%)</strong></div>"
        << "<div class=\"stat-box\">Cache: <strong>AUTO-DELETE ON EXIT</strong></div>"
        << "<div class=\"stat-box\">Edition: <strong>FREE BASE BROWSER</strong></div>"
        << "</div></div></div>"
        << "<div class=\"footer\">"
        << "<span>PROWSEIR BASE (Freeware Edition) // Copyright &copy; 2026 Roman A. S. Arco (by roman a. s. arco) — All Rights Reserved</span>"
        << "<span>Config: ~/.local/share/prowseir-base/config.ini</span>"
        << "</div></div></body></html>";
    return out.str();
}

inline std::string build_bookmarks_page_html(const BookmarkManager& bm, const UserConfig& cfg) {
    ThemePalette pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>PROWSEIR BASE // Bookmarks</title><style>"
        << "*{box-sizing:border-box;}"
        << "body{background:" << pal.bg << ";color:" << pal.fg
        << ";font-family:'JetBrains Mono','DejaVu Sans Mono',monospace;padding:28px 22px;margin:0;line-height:1.5;}"
        << ".wrap{max-width:980px;margin:0 auto;}"
        << ".top{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:10px;"
        << "border-bottom:3px solid " << pal.strong << ";padding-bottom:10px;margin-bottom:18px;}"
        << "h1{margin:0;font-size:22px;letter-spacing:2px;}"
        << "h2{color:" << pal.accent << ";font-size:14px;text-transform:uppercase;letter-spacing:1px;"
        << "margin:24px 0 10px 0;border-bottom:1px solid " << pal.border << ";padding-bottom:4px;}"
        << ".btn{background:" << pal.bg << ";color:" << pal.fg << ";border:1px solid " << pal.strong
        << ";padding:5px 10px;font-family:inherit;font-size:12px;font-weight:bold;cursor:pointer;text-decoration:none;display:inline-block;}"
        << ".btn:hover{background:" << pal.strong << ";color:" << pal.bg << ";}"
        << ".btn-del{border-color:" << pal.danger << ";color:" << pal.danger << ";}"
        << ".btn-del:hover{background:" << pal.danger << ";color:#fff;}"
        << ".item{border:1px solid " << pal.border << ";background:" << pal.bar << ";padding:12px;margin-bottom:10px;}"
        << ".row{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;}"
        << "a.link{color:" << pal.fg << ";font-weight:bold;text-decoration:none;word-break:break-all;}"
        << "a.link:hover{color:" << pal.accent << ";text-decoration:underline;}"
        << ".meta{color:" << pal.muted << ";font-size:12px;margin-top:4px;}"
        << ".empty{color:" << pal.muted << ";font-style:italic;}"
        << "</style><script>"
        << "function post(msg){try{window.webkit.messageHandlers.prowseir.postMessage(msg);}catch(_){}}"
        << "</script></head><body><div class=\"wrap\">"
        << "<div class=\"top\"><h1>SAVED BOOKMARKS</h1>"
        << "<div style=\"display:flex;align-items:center;gap:12px;flex-wrap:wrap;\">"
        << build_creator_arch_svg(pal.fg)
        << "<a class=\"btn\" href=\"prowseir://home/\">HOME</a>"
        << "<button class=\"btn\" onclick=\"post('bm_export')\">EXPORT .TXT</button>"
        << "</div></div>"
        << "<h2>Saved Pages (" << bm.page_bookmarks().size() << ")</h2>";

    if (bm.page_bookmarks().empty()) {
        out << "<p class='empty'>No bookmarks yet. Click [*] on the toolbar, press Ctrl+D, or type :b in the command bar.</p>";
    } else {
        for (const auto& p : bm.page_bookmarks()) {
            out << "<div class='item'>"
                << "<div class='row'><div>"
                << "<a class='link' href='" << html_escape(p.url) << "'>" << html_escape(p.title) << "</a>"
                << "</div><div>"
                << "<button class='btn btn-del' onclick=\"post('bm_del_page:' + decodeURIComponent('"
                << html_escape(url_encode(p.url)) << "'))\">DELETE</button>"
                << "</div></div>"
                << "<div class='meta'>" << html_escape(p.url) << " &middot; saved " << html_escape(p.added_at) << "</div>"
                << "</div>";
        }
    }

    out << "</div></body></html>";
    return out.str();
}

} // namespace prowseir
