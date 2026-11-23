#pragma once

#include "bookmarks.hpp"
#include "config.hpp"
#include "extensions_manager.hpp"
#include "notes_page.hpp"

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
        << "<a class=\"pill active\" href=\"prowseir://settings/\">SETTINGS &amp; THEMES</a>"
        << "<a class=\"pill\" href=\"prowseir://notes/\">NOTES &amp; MINDMAP</a>"
        << "<a class=\"pill\" href=\"prowseir://extensions/\">EXTENSIONS</a>"
        << "<a class=\"pill\" href=\"" << html_escape(cfg.extensions_store_url) << "\">EXTENSIONS STORE</a>"
        << "<a class=\"pill\" href=\"" << html_escape(cfg.forum_url) << "\">PROWSEIR FORUM</a>"
        << "<a class=\"pill\" href=\"prowseir://bookmarks/\">BOOKMARKS (" << bm.page_bookmarks().size() << ")</a>"
        << "<button type=\"button\" class=\"pill\" onclick=\"post('split_toggle')\">SPLIT SCREEN</button>"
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
        << "<div><kbd>:theme</kbd> Switch theme</div><div><kbd>:settings</kbd> Settings &amp; Ext</div>"
        << "<div><kbd>:split</kbd> Split-screen tabs</div><div><kbd>:q</kbd> Quit cleanly</div>"
        << "</div></div>"
        << "<div class=\"card\"><h2>Pure Privacy Browser (Zero AI)</h2>"
        << "<div style=\"font-size:12px;color:" << muted << ";\">Prowseir Base is a fast, distraction-free, <strong>100% AI-free</strong> native C++ web browser. "
        << "Click <strong>SETTINGS</strong> for config toggles, exportable config, all 7 themes, and live JS/CSS Extensions; click <strong>SPLIT</strong> to view two tabs side-by-side.</div>"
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

inline std::string build_settings_page_html(const UserConfig& cfg,
                                            const ExtensionsManager& exts,
                                            const std::string& initial_tab = "general") {
    ThemePalette pal = cfg.palette();
    int zoom_pct = static_cast<int>(std::round(cfg.default_zoom * 100.0));
    std::string cfg_export_text = cfg.export_config_text();

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>PROWSEIR BASE // Settings, Themes &amp; Extensions</title><style>"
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
        << "</style><script>"
        << "function post(m){try{window.webkit.messageHandlers.prowseir.postMessage(m);}catch(_){}}"
        << "const EXT_LIST = " << exts.export_all_json() << ";"
        << "function showTab(name){"
        << "  document.querySelectorAll('.pane').forEach(p=>p.classList.toggle('active',p.id==='pane-'+name));"
        << "  document.querySelectorAll('.tab-btn').forEach(b=>b.classList.toggle('active',b.dataset.tab===name));"
        << "}"
        << "function downloadConfigIni(){"
        << "  post('cfg_export');"
        << "  const txt=document.getElementById('cfg-export-box').value;"
        << "  const blob=new Blob([txt],{type:'text/plain;charset=utf-8'});"
        << "  const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download='prowseir-config.ini';a.click();"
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
        << "<div class=\"top\"><div><h1>PROWSEIR BASE // SETTINGS</h1>"
        << "<div class=\"muted\">Configure toggles &amp; options, export config, switch themes, and manage live extensions</div></div>"
        << "<div style=\"display:flex;align-items:center;gap:10px;flex-wrap:wrap;\">"
        << build_creator_arch_svg(pal.fg)
        << "<a class=\"btn\" href=\"prowseir://home/\">HOME</a>"
        << "</div></div>"
        << "<div class=\"tabs\">"
        << "<button class=\"tab-btn" << (initial_tab == "general" ? " active" : "") << "\" data-tab=\"general\" onclick=\"showTab('general')\">GENERAL &amp; CONFIG</button>"
        << "<button class=\"tab-btn" << (initial_tab == "themes" ? " active" : "") << "\" data-tab=\"themes\" onclick=\"showTab('themes')\">THEMES (7)</button>"
        << "<button class=\"tab-btn" << (initial_tab == "extensions" ? " active" : "") << "\" data-tab=\"extensions\" onclick=\"showTab('extensions')\">EXTENSIONS (" << exts.all().size() << ")</button>"
        << "</div>";

    // === PANE 1: GENERAL & CONFIG ===
    out << "<div id=\"pane-general\" class=\"pane" << (initial_tab == "general" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Browser Options &amp; Toggles</h2>"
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
        << "<div class=\"row\"><div><strong>Split-Screen Tabs</strong><div class=\"muted\">View two browser tabs side-by-side inside the workspace (or press Ctrl+\\ / :split)</div></div>"
        << "<button class=\"btn btn-accent\" onclick=\"post('split_toggle')\">TOGGLE SPLIT-SCREEN</button></div>"
        << "<div class=\"row\"><div><strong>Strict 3rd-Party Tracker Blocking on Start</strong><div class=\"muted\">Automatically enable ITP &amp; no-3P cookies on browser launch</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.strict_tracker_block_on_start ? " on" : "")
        << "\" onclick=\"post('cfg_strict_trk:" << (cfg.strict_tracker_block_on_start ? "0" : "1") << "')\">"
        << (cfg.strict_tracker_block_on_start ? "STRICT BLOCK: ON" : "STRICT BLOCK: OFF") << "</button></div>"
        << "<div class=\"row\"><div><strong>Vim-Style ':' Command Bar &amp; Keybinding (Extra Feature)</strong><div class=\"muted\">Disabled by default. Turn ON to show the ':' toolbar button and press ':' to run :rt, :rc, :s, :notes, :q commands</div></div>"
        << "<button class=\"btn btn-ok" << (cfg.vim_mode_enabled ? " on" : "")
        << "\" onclick=\"post('cfg_vim_mode:" << (cfg.vim_mode_enabled ? "0" : "1") << "')\">"
        << (cfg.vim_mode_enabled ? "VIM ':' MODE: ON" : "VIM ':' MODE: OFF (DEFAULT)") << "</button></div>"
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
        << "</div>"
        << "<div class=\"card\"><h2>Export &amp; Import Config (config.ini)</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:8px;\">Reflects every toggle and option above. Export to save/share your setup, or edit &amp; import to apply immediately.</div>"
        << "<textarea id=\"cfg-export-box\" style=\"min-height:150px;\">" << html_escape(cfg_export_text) << "</textarea>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;margin-top:10px;\">"
        << "<button class=\"btn btn-ok\" onclick=\"downloadConfigIni()\">EXPORT CONFIG (.INI)</button>"
        << "<button class=\"btn btn-accent\" onclick=\"importConfigIni()\">IMPORT / APPLY CONFIG</button>"
        << "<span class=\"muted\" style=\"align-self:center;\">Active file: " << html_escape(cfg.config_path()) << "</span>"
        << "</div></div></div>";

    // === PANE 2: THEMES (RELOCATED HERE) ===
    out << "<div id=\"pane-themes\" class=\"pane" << (initial_tab == "themes" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Prowseir High-Contrast Themes (Relocated to Settings)</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:14px;\">Your selected theme automatically styles the browser chrome, Settings, and syncs live to the Prowseir Extensions Store &amp; Prowseir Forum.</div>"
        << "<div class=\"theme-grid\">";
    for (const auto& [tk, tl] : UserConfig::all_themes()) {
        UserConfig tmp = cfg;
        tmp.set_theme_by_name(tk);
        ThemePalette tp = tmp.palette();
        bool active = (cfg.theme_name() == tk);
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
            << "<div class=\"muted\">Key: <code>" << tk << "</code></div>"
            << "</div>";
    }
    out << "</div></div></div>";

    // === PANE 3: EXTENSIONS ===
    out << "<div id=\"pane-extensions\" class=\"pane" << (initial_tab == "extensions" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Prowseir Extensions Bridge &amp; Community Store</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:12px;\">Extensions append live JS/CSS directly into websites without restarting. "
        << "Installing prompts whether to run <strong>Globally</strong> or on a <strong>Specific Website</strong>, and auto-imports into every future browser session.</div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<a class=\"btn btn-ok\" href=\"" << html_escape(cfg.extensions_store_url) << "\">OPEN PROWSEIR EXTENSIONS STORE</a>"
        << "<a class=\"btn btn-accent\" href=\"" << html_escape(cfg.forum_url) << "\">OPEN PROWSEIR FORUM</a>"
        << "<span class=\"muted\" style=\"align-self:center;\">Auto-import folder: " << html_escape(exts.storage_dir()) << "</span>"
        << "</div></div>"
        << "<div class=\"card\"><h2>Installed Extensions (" << exts.all().size() << ")</h2>";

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
        << "<div class=\"card\"><h2>Create &amp; Install Live Extension</h2>"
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
        << "<textarea id=\"nx-js\" placeholder=\"// Example: prowseirExt.appendCSS('body { outline: 2px solid #FFD400; }');\"></textarea></div>"
        << "<div style=\"margin-bottom:10px;\"><div class=\"muted\">CSS Code (optional)</div>"
        << "<textarea id=\"nx-css\" style=\"min-height:64px;\" placeholder=\"/* Optional live CSS */\" ></textarea></div>"
        << "<button class=\"btn btn-ok\" onclick=\"installLocalExt()\">INSTALL EXTENSION (PROMPT GLOBAL VS SITE)</button>"
        << "</div></div>"
        << "</div></body></html>";
    return out.str();
}

} // namespace prowseir
