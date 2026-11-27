#pragma once

#include "bookmarks.hpp"
#include "builtin_extra_pages.hpp"
#include "config.hpp"
#include "extensions_manager.hpp"
#include "notes_page.hpp"
#include "navigation.hpp"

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

inline std::string build_tor_blocked_page_html(const UserConfig& cfg) {
    return "<!doctype html><title>Tor Blocked (Fail-Closed)</title><style>body{background:#10141c;color:white;font:18px system-ui;max-width:680px;margin:12vh auto}button{padding:14px;margin:12px}</style><h1>Tor Blocked (Fail-Closed)</h1><p>The requested address has not been opened. Restore Tor and retry, or explicitly choose a clearnet connection.</p><button onclick=\"post('tor_retry')\">Retry Tor</button><button onclick=\"post('tor_direct')\">Open Directly (Clearnet)</button><script>function post(m){window.webkit.messageHandlers.prowseir.postMessage(" + ExtensionsManager::js_string_literal("@internal:" + cfg.bridge_token + ":") + "+m)}</script>";
}

inline std::string build_home_page_html(const BookmarkManager& bm,
                                        const UserConfig& cfg,
                                        const PrivacyManager* pm = nullptr,
                                        const AccountSession& acc = AccountSession()) {
    const auto pal = cfg.palette();
    const size_t saved_sites_cnt = pm ? pm->saved_sites().size() : 0;
    const size_t hist_cnt = pm ? pm->history().size() : 0;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>HOR EYE US // Workspace</title><style>:root{"
        << "--bg:" << pal.bg << ";--panel:" << pal.bar << ";--fg:" << pal.fg
        << ";--muted:" << pal.muted << ";--accent:" << pal.accent << ";--accent-fg:" << pal.accent_fg
        << ";--border:" << pal.border << ";--strong:" << pal.strong << ";--ok:" << pal.ok << ";}"
        << R"HOME(
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font-family:'DejaVu Sans',system-ui,sans-serif;line-height:1.5}
a{color:inherit;text-decoration:none}button,input{font:inherit}button,a,input{touch-action:manipulation}button{cursor:pointer}
:focus-visible{outline:2px solid var(--accent);outline-offset:4px}button{color:inherit}button:hover,a:hover{border-color:var(--accent)}
.shell{display:grid;grid-template-columns:214px minmax(0,1fr);max-width:1560px;min-height:100vh;margin:auto}
.rail{padding:32px 22px;border-right:1px solid var(--border);display:flex;flex-direction:column;gap:34px;background:var(--panel)}
.brand{display:flex;gap:11px;align-items:center;letter-spacing:2px;font-size:14px;font-weight:800}.brand img{width:38px;height:38px;background:#000}.edition{display:block;font:10px monospace;letter-spacing:1.2px;color:var(--muted);margin-top:2px}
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
</style><script>
)HOME"
        << "let engine=" << ExtensionsManager::js_string_literal(cfg.search_engine == "wiki" ? "wikipedia" : cfg.search_engine) << ";"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";";
    out << R"HOME(
function post(m){try{window.webkit.messageHandlers.prowseir.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function setEngine(e){engine=e;post('cfg_engine:'+e);document.querySelectorAll('[data-eng]').forEach(b=>{const active=b.dataset.eng===e;b.classList.toggle('active',active);b.setAttribute('aria-pressed',String(active));});}
function searchTarget(raw){
 const q=raw.trim();if(!q)return '';
 const low=q.toLowerCase();
 const pages=['home','bookmarks','settings','extensions','notes','downloads','history','account'];
 for(const p of pages)if(low==='about:'+p||low==='prowseir://'+p)return 'prowseir://'+p+'/';
 const map={ddg:'https://duckduckgo.com/?q=',wikipedia:'https://en.wikipedia.org/w/index.php?search=',scholar:'https://scholar.google.com/scholar?q=',brave:'https://search.brave.com/search?q=',startpage:'https://www.startpage.com/sp/search?query='};
 const bang=q.match(/^\?(w|s|b|ddg|sp)\s+([\s\S]*)$/i);
 if(bang){const keys={w:'wikipedia',s:'scholar',b:'brave',ddg:'ddg',sp:'startpage'};return map[keys[bang[1].toLowerCase()]]+encodeURIComponent(bang[2].trim()).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());}
 if(/^(https?:\/\/|file:\/\/|prowseir:\/\/)/i.test(q)||low==='about:blank')return q;
 const authority=low.split(/[/?#]/)[0];
 const match=authority.match(/^(localhost|127\.0\.0\.1|\[[0-9a-f:.]+\]|[a-z0-9-]+(?:\.[a-z0-9-]+)+)(?::([0-9]{1,5}))?$/i);
 if(match&&!/[\s<>"'\\]/.test(q)&&(!match[2]||(+match[2]>0&&+match[2]<=65535))&&validSearchHost(match[1])){const local=['localhost','127.0.0.1','[::1]'].includes(match[1]);return (local?'http://':'https://')+q;}
 return (map[engine]||map.ddg)+encodeURIComponent(q).replace(/[!'()*]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());
}
function validSearchHost(host){if(host==='localhost')return true;if(host.startsWith('[')){try{return host.includes(':')&&new URL('https://'+host).hostname.length>0;}catch(_){return false;}}return host.length<=253&&host.split('.').every(label=>label.length>0&&label.length<=63&&!label.startsWith('-')&&!label.endsWith('-'));}
function goSearch(){const target=searchTarget(document.getElementById('q').value);if(target)location.href=target;return false;}
function filterBookmarks(){const query=document.getElementById('bookmark-filter').value.trim().toLocaleLowerCase();let visible=0;document.querySelectorAll('[data-bookmark]').forEach(row=>{row.hidden=!row.textContent.toLocaleLowerCase().includes(query);if(!row.hidden)visible++;});document.getElementById('bookmark-count').textContent=visible+' shown';document.getElementById('no-matches').hidden=visible!==0;}
document.addEventListener('keydown',e=>{if(e.ctrlKey||e.metaKey||e.altKey||e.isComposing)return;const el=e.target;if(el.closest&&el.closest('input,textarea,select,[contenteditable="true"],button,a'))return;if(e.key==='/'){e.preventDefault();document.getElementById('q').focus();}});
</script></head><body><div class="shell"><aside class="rail"><a class="brand" href="prowseir://home/" aria-label="HOR EYE US home">)HOME"
        << build_horeyeus_mark_svg(44)
        << R"HOME(<div>HOR EYE US<span class="edition">BASE &middot; FREE &middot; NO AI</span></div></a><nav aria-label="Workspace">
<a aria-current="page" href="prowseir://home/"><span>01</span> Start page</a><a href="prowseir://downloads/"><span>02</span> Downloads</a><a href="prowseir://history/"><span>03</span> History ()HOME"
        << hist_cnt
        << R"HOME()</a><a href="prowseir://bookmarks/"><span>04</span> Bookmarks</a><a href="prowseir://notes/"><span>05</span> Notes &amp; mindmap</a><a href="prowseir://account/"><span>06</span> )HOME"
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username)) : std::string("Project Account"))
        << R"HOME(</a><a href="prowseir://extensions/"><span>07</span> Extensions</a><a href="prowseir://settings/"><span>08</span> Settings</a>
</nav><div class="rail-note"><strong><i class="status-dot" aria-hidden="true"></i>100% Free &amp; Built-In Privacy.</strong>Cache always auto-deletes on close. Saved sites ()HOME"
        << saved_sites_cnt << R"HOME(), Tab Isolation, Tor &amp; JS Blocker live in Settings.<a href="prowseir://account/" style="display:block;margin-top:10px;font:11px monospace;color:var(--accent);">)HOME"
        << (acc.is_signed_in() ? ("Signed in as @" + html_escape(acc.username) + " &rarr;") : "Sign in for Forum &amp; Store Sync &rarr;")
        << R"HOME(</a>
)HOME"
        << build_creator_arch_svg(pal.fg)
        << "</div></aside><main><header class=\"topline\"><span class=\"eyebrow\">HOR EYE US // Obsidian Sanctuary</span>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;align-items:center;\">"
        << "<a class=\"theme-link\" href=\"prowseir://account/\">"
        << (acc.is_signed_in() ? ("@" + html_escape(acc.username) + " &middot; Karma " + std::to_string(acc.karma)) : "SIGN IN / ACCOUNT")
        << "</a>"
        << "<a class=\"theme-link\" href=\"prowseir://settings/?tab=themes\">THEME / " << html_escape(cfg.theme_name()) << "</a></div></header>"
        << R"HOME(<section class="hero" aria-labelledby="welcome"><span class="eyebrow">Sacred Geometry &middot; Zero Telemetry</span><h1 id="welcome">Explore the web.<br><span>Keep your own perspective.</span></h1><p>A fast, high-contrast browser inspired by ancient clarity: every privacy control, per-site data saving toggle, download manager, and creative workspace is built right into Settings.</p></section>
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
<div class="section-head"><h2>Make room for your ideas</h2><span class="count">BUILT IN</span></div><section class="workspace-grid" aria-label="Workspace tools"><a class="workspace-card" href="prowseir://notes/"><span class="number">01 / THINK IT THROUGH</span><h3>Connect the dots.</h3><p>Notes, images, and red-string connections on an infinite canvas. Keep it local or export your board.</p><span class="cta">OPEN NOTES &amp; MINDMAP &rarr;</span></a><a class="workspace-card" href="prowseir://extensions/"><span class="number">02 / MAKE IT YOURS</span><h3>Your browser, your tools.</h3><p>Manage your extensions and choose which websites they run on.</p><span class="cta">MANAGE EXTENSIONS &rarr;</span></a></section>
<div class="section-head"><h2>Saved for later</h2><a href="prowseir://bookmarks/">Open library &rarr;</a></div><section class="library" aria-label="Saved bookmarks"><div class="library-tools"><label class="sr-only" for="bookmark-filter">Filter bookmarks by title or address</label><input id="bookmark-filter" type="search" placeholder="Find a bookmark by title or address" oninput="filterBookmarks()" onkeydown="if(event.key==='Escape'){this.value='';filterBookmarks();}"><span class="count" id="bookmark-count" role="status" aria-live="polite">)HOME"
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
        << "<span><kbd>Ctrl+M</kbd> Mute tab</span><a href=\"prowseir://settings/\"><kbd>Ctrl+,</kbd> Settings &rarr;</a>";
    out << "</div><footer><span>HOR EYE US &middot; 100% FREE DESKTOP BROWSER &middot; NO BUILT-IN AI</span>"
        << "<span>Copyright &copy; 2026 Roman A. S. Arco &middot; by roman a. s. arco &middot; All Rights Reserved</span>"
        << "</footer></main></div></body></html>";
    return out.str();
}

inline std::string build_bookmarks_page_html(const BookmarkManager& bm, const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>PROWSEIR BASE // Bookmarks</title><style>:root{--bg:" << pal.bg << ";--panel:" << pal.bar
        << ";--fg:" << pal.fg << ";--muted:" << pal.muted << ";--accent:" << pal.accent << ";--border:" << pal.border << ";--danger:" << pal.danger << ";}"
        << R"LIBRARY(
*{box-sizing:border-box}body{background:var(--bg);color:var(--fg);font-family:'DejaVu Sans',system-ui,sans-serif;padding:30px 22px;margin:0;line-height:1.5}.wrap{max-width:1050px;margin:auto}a{color:inherit;text-decoration:none}button,input,select{font:inherit}:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
.top{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:20px;border-bottom:1px solid var(--border);padding-bottom:24px;margin-bottom:30px}.eyebrow{font:11px monospace;color:var(--muted);letter-spacing:1.5px}h1{font-size:clamp(28px,4vw,42px);letter-spacing:-1px;margin:10px 0}h2{font-size:15px;margin:0 0 16px}.sub{font-size:13px;color:var(--muted);margin:0}.top-actions{display:flex;gap:8px;flex-wrap:wrap}.btn{background:var(--panel);color:var(--fg);border:1px solid var(--border);padding:9px 12px;font:11px monospace;cursor:pointer;display:inline-block}.btn:hover{border-color:var(--accent);color:var(--accent)}.btn-del{color:var(--danger)}
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;padding:14px;background:var(--panel);border:1px solid var(--border);margin:0 0 20px}.tools label{font:11px monospace;color:var(--muted)}input,select{color:var(--fg);background:var(--bg);border:1px solid var(--border);padding:10px;max-width:100%;min-width:0}input{flex:1;min-width:180px;font-size:13px}select{font-size:12px}.item{border:1px solid var(--border);padding:18px;margin-bottom:10px;background:var(--panel)}.item[hidden]{display:none}.row{display:flex;justify-content:space-between;align-items:center;gap:14px}.copy{min-width:0}.link{font-weight:600;overflow-wrap:anywhere;font-size:14px}.link:hover{color:var(--accent)}.url{font:11px monospace;color:var(--muted);overflow-wrap:anywhere;margin:6px 0}.meta{font:10px monospace;color:var(--muted)}.empty{padding:30px 20px;border:1px dashed var(--border);color:var(--muted);font-size:13px}.empty[hidden]{display:none}footer{margin-top:35px;border-top:1px solid var(--border);padding-top:18px;display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:15px;color:var(--muted);font:10px monospace}.creator-arch{width:180px;height:auto}.sr-only{position:absolute;width:1px;height:1px;padding:0;margin:-1px;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}@media(max-width:500px){body{padding:20px 16px}.tools{align-items:stretch}.tools input{flex-basis:100%}.item{padding:14px}.row{align-items:flex-start}.btn-del{padding:8px}}
</style><script>
)LIBRARY"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << R"LIBRARY(
function post(m){try{window.webkit.messageHandlers.prowseir.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function updateLibrary(){const q=document.getElementById('library-search').value.trim().toLocaleLowerCase();const mode=document.getElementById('library-sort').value;const rows=Array.from(document.querySelectorAll('[data-saved-page]'));rows.sort((a,b)=>mode==='title'?a.querySelector('.link').textContent.localeCompare(b.querySelector('.link').textContent):mode==='address'?a.querySelector('.url').textContent.localeCompare(b.querySelector('.url').textContent):Number(a.dataset.order)-Number(b.dataset.order));let shown=0;const list=document.getElementById('saved-pages');rows.forEach(row=>{list.appendChild(row);row.hidden=!row.querySelector('.copy').textContent.toLocaleLowerCase().includes(q);if(!row.hidden)shown++;});document.getElementById('library-status').textContent=shown+' of '+rows.length+' bookmarks';document.getElementById('library-empty').hidden=shown!==0;}
</script></head><body><main class="wrap"><header class="top"><div><span class="eyebrow">YOUR LOCAL LIBRARY</span><h1>SAVED BOOKMARKS</h1><p class="sub">The pages you want to come back to. Search by title or web address.</p></div><div class="top-actions"><a class="btn" href="prowseir://home/">&larr; START PAGE</a><button class="btn" onclick="post('bm_export')">EXPORT .TXT</button></div></header>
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

inline std::string build_settings_page_html(const UserConfig& cfg,
                                            const ExtensionsManager& exts,
                                            const std::string& initial_tab = "general",
                                            const PrivacyManager* pm = nullptr,
                                            const AccountSession& acc = AccountSession()) {
    ThemePalette pal = cfg.palette();
    int zoom_pct = static_cast<int>(std::round(cfg.default_zoom * 100.0));
    std::string cfg_export_text = cfg.export_config_text();
    std::string active_tab = initial_tab;
    if (active_tab != "general" && active_tab != "privacy" && active_tab != "account" &&
        active_tab != "themes" && active_tab != "extensions" && active_tab != "advanced") {
        active_tab = "general";
    }

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>HOR EYE US // Settings, Privacy, Account &amp; Extensions</title><style>"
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
        << "const BRIDGE_PREFIX = " << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.prowseir.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "const EXT_LIST = " << exts.export_all_json() << ";"
        << "const ACTIVE_THEME_SHARE = " << ExtensionsManager::js_string_literal(cfg.export_theme_share_code()) << ";"
        << "const ACTIVE_PTHEME_TEXT = " << ExtensionsManager::js_string_literal(cfg.export_ptheme_text()) << ";"
        << "const STORE_URL = " << ExtensionsManager::js_string_literal(cfg.extensions_store_url) << ";"
        << "function copyThemeCode(code,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText){navigator.clipboard.writeText(code);}else{const t=document.createElement('textarea');t.value=code;document.body.appendChild(t);t.select();document.execCommand('copy');t.remove();}if(btn){const o=btn.textContent;btn.textContent='COPIED!';setTimeout(()=>{btn.textContent=o;},1400);}}catch(_){}}"
        << "function exportPthemeFile(){post('notes_save:utf8:prowseir-theme.ptheme\\n'+ACTIVE_PTHEME_TEXT);const b=new Blob([ACTIVE_PTHEME_TEXT],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='prowseir-theme.ptheme';a.click();}"
        << "function exportThemeJsonFile(){const j=JSON.stringify({name:" << ExtensionsManager::js_string_literal(cfg.theme_display_label()) << ",share_code:ACTIVE_THEME_SHARE,bg:" << ExtensionsManager::js_string_literal(pal.bg) << ",bar:" << ExtensionsManager::js_string_literal(pal.bar) << ",fg:" << ExtensionsManager::js_string_literal(pal.fg) << ",accent:" << ExtensionsManager::js_string_literal(pal.accent) << ",ok:" << ExtensionsManager::js_string_literal(pal.ok) << ",danger:" << ExtensionsManager::js_string_literal(pal.danger) << ",border:" << ExtensionsManager::js_string_literal(pal.border) << "},null,2);post('notes_save:utf8:prowseir-theme.json\\n'+j);const b=new Blob([j],{type:'application/json;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='prowseir-theme.json';a.click();}"
        << "function loadConfigIniFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('cfg-export-box').value=String(r.result||'');importConfigIni();};r.readAsText(f);}"
        << "function buildPextContent(ext){return ['id='+(ext.id||'custom-ext'),'name='+(ext.name||'Custom Extension'),'version='+(ext.version||'1.0.0'),'author='+(ext.author||'local'),'description='+String(ext.description||'').replace(/\\r?\\n/g,' '),'site_pattern='+(ext.site_pattern||'*'),'global='+(ext.global?'1':'0'),'enabled='+(ext.enabled===false?'0':'1'),'---CODE---',ext.js_code||'','---CSS---',ext.css_code||''].join('\\n');}"
        << "function exportExtPext(id){const ext=EXT_LIST.find(e=>e.id===id);if(!ext)return;const txt=buildPextContent(ext);const fn=(ext.id||'extension')+'.pext';post('notes_save:utf8:'+fn+'\\n'+txt);const b=new Blob([txt],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=fn;a.click();}"
        << "function exportAllExtJson(){const txt=JSON.stringify(EXT_LIST,null,2);post('notes_save:utf8:prowseir-extensions.json\\n'+txt);const b=new Blob([txt],{type:'application/json;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download='prowseir-extensions.json';a.click();}"
        << "function exportDraftPext(){const nm=document.getElementById('nx-name').value.trim()||'Draft Extension';const id=(document.getElementById('nx-id').value.trim()||nm).toLowerCase().replace(/[^a-z0-9_-]+/g,'-').replace(/^-+|-+$/g,'')||'draft-ext';const site=document.getElementById('nx-site').value.trim()||'*';const txt=buildPextContent({id,name:nm,version:document.getElementById('nx-ver').value.trim()||'1.0.0',author:'local',description:document.getElementById('nx-desc').value.trim(),site_pattern:site,global:site==='*',enabled:true,js_code:document.getElementById('nx-js').value,css_code:document.getElementById('nx-css').value});post('notes_save:utf8:'+id+'.pext\\n'+txt);const b=new Blob([txt],{type:'text/plain;charset=utf-8'});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=id+'.pext';a.click();}"
        << "function importExtPextFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{const raw=String(r.result||'');if(raw.trim().startsWith('{')||raw.trim().startsWith('[')){try{const p=JSON.parse(raw);const arr=Array.isArray(p)?p:[p];arr.forEach(x=>post('ext_install:'+JSON.stringify(x)));return;}catch(_){}}const cm='\\n---CODE---\\n',sm='\\n---CSS---\\n',ci=raw.indexOf(cm);const hdr=ci<0?raw:raw.slice(0,ci),rest=ci<0?'':raw.slice(ci+cm.length),si=rest.indexOf(sm);const kv={};hdr.split(/\\r?\\n/).forEach(l=>{const eq=l.indexOf('=');if(eq>0)kv[l.slice(0,eq).trim()]=l.slice(eq+1).trim();});document.getElementById('nx-id').value=kv.id||'';document.getElementById('nx-name').value=kv.name||f.name.replace(/\\.pext$/i,'');document.getElementById('nx-ver').value=kv.version||'1.0.0';document.getElementById('nx-site').value=kv.site_pattern||'*';document.getElementById('nx-desc').value=kv.description||'';document.getElementById('nx-js').value=si<0?rest:rest.slice(0,si);document.getElementById('nx-css').value=si<0?'':rest.slice(si+sm.length);installLocalExt();};r.readAsText(f);}"
        << "function applySharedThemeInput(){const v=document.getElementById('theme-share-in').value.trim();if(v)post('theme_import:'+v);}"
        << "function loadPthemeFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{document.getElementById('theme-share-in').value=String(r.result||'');applySharedThemeInput();};r.readAsText(f);}"
        << "function saveCustomTheme(){const nm=(document.getElementById('ct-name').value.trim()||'Custom Shared').replace(/[|]/g,' ');const code=['PTHEME1:'+encodeURIComponent(nm),document.getElementById('ct-bg').value.slice(1),document.getElementById('ct-bar').value.slice(1),document.getElementById('ct-fg').value.slice(1),document.getElementById('ct-acc').value.slice(1),document.getElementById('ct-ok').value.slice(1),document.getElementById('ct-danger').value.slice(1),document.getElementById('ct-border').value.slice(1)].join('|');post('theme_import:'+code);}"
        << "function shareThemeToStore(){location.href=STORE_URL+(STORE_URL.includes('?')?'&':'?')+'share_theme='+encodeURIComponent(ACTIVE_THEME_SHARE);}"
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
        << "<div class=\"top\"><div style=\"display:flex;align-items:center;gap:14px;\">" << build_horeyeus_mark_svg(56)
        << "<div><h1>HOR EYE US // SETTINGS</h1>"
        << "<div class=\"muted\">Every browser, privacy, site-data, account, theme &amp; extension control built cleanly into one sanctuary</div></div></div>"
        << "<div style=\"display:flex;align-items:center;gap:10px;flex-wrap:wrap;\">"
        << build_creator_arch_svg(pal.fg)
        << "<a class=\"btn\" href=\"prowseir://downloads/\">&#8595; DOWNLOADS</a>"
        << "<a class=\"btn\" href=\"prowseir://history/\">HISTORY</a>"
        << "<a class=\"btn\" href=\"prowseir://home/\">&#8962; HOME</a>"
        << "</div></div>"
        << "<div class=\"tabs\">"
        << "<button class=\"tab-btn" << (active_tab == "general" ? " active" : "") << "\" data-tab=\"general\" onclick=\"showTab('general')\">GENERAL &amp; MEDIA</button>"
        << "<button class=\"tab-btn" << (active_tab == "privacy" ? " active" : "") << "\" data-tab=\"privacy\" onclick=\"showTab('privacy')\">PRIVACY &amp; SITE DATA</button>"
        << "<button class=\"tab-btn" << (active_tab == "account" ? " active" : "") << "\" data-tab=\"account\" onclick=\"showTab('account')\">ACCOUNT"
        << (acc.is_signed_in() ? (" (@" + html_escape(acc.username) + ")") : "") << "</button>"
        << "<button class=\"tab-btn" << (active_tab == "themes" ? " active" : "") << "\" data-tab=\"themes\" onclick=\"showTab('themes')\">THEMES (7)</button>"
        << "<button class=\"tab-btn" << (active_tab == "extensions" ? " active" : "") << "\" data-tab=\"extensions\" onclick=\"showTab('extensions')\">EXTENSIONS (" << exts.all().size() << ")</button>"
        << "<button class=\"tab-btn" << (active_tab == "advanced" ? " active" : "") << "\" data-tab=\"advanced\" onclick=\"showTab('advanced')\">ADVANCED</button>"
        << "</div>";

    // === PANE 1: GENERAL & MEDIA ===
    out << "<div id=\"pane-general\" class=\"pane" << (active_tab == "general" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Browser, Media &amp; Workspace Options</h2>"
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
        << "<a class=\"btn btn-ok\" href=\"prowseir://downloads/\">OPEN DOWNLOADS (Ctrl+J)</a>"
        << "<a class=\"btn\" href=\"prowseir://history/\">OPEN HISTORY (Ctrl+H)</a>"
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
        << "<div class=\"row\"><div><strong>Auto-Updating Launcher</strong><div class=\"muted\">Automatically verify SHA-256 and update HOR EYE US when launched via the desktop launcher</div></div>"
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
        << "<div class=\"card\"><h2>Opt-In Privacy &amp; Network Controls (All OFF by Default)</h2>"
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
    out << "</div></div></div></div>";

    // === PANE 3: ACCOUNT (UNIFIED FORUM & PROJECT ACCOUNT) ===
    out << "<div id=\"pane-account\" class=\"pane" << (active_tab == "account" ? " active" : "") << "\">"
        << "<div class=\"card\"><h2>Unified HOR EYE US Project &amp; Forum Account</h2>";
    if (acc.is_signed_in()) {
        out << "<div class=\"row\"><div><strong>Signed in as @" << html_escape(acc.username) << "</strong> "
            << "<span class=\"badge badge-ok\">ACTIVE SESSION</span> "
            << "<span class=\"badge badge-acc\">Karma: " << acc.karma << "</span>"
            << "<div class=\"muted\" style=\"margin-top:6px;\">Your account stays signed in across this Browser, the Website, Extensions Market, and Community Forum.</div></div>"
            << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
            << "<a class=\"btn btn-accent\" href=\"prowseir://account/\">MANAGE ACCOUNT</a>"
            << "<a class=\"btn btn-ok\" href=\"" << html_escape(cfg.forum_url) << "\">OPEN FORUM</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('account_signout:')\">SIGN OUT</button>"
            << "</div></div>";
    } else {
        out << "<div class=\"row\"><div><strong>Not signed in yet</strong>"
            << "<div class=\"muted\" style=\"margin-top:4px;\">Use your Forum username + password (no email or phone) across the whole project and inside HOR EYE US.</div></div>"
            << "<a class=\"btn btn-accent\" href=\"prowseir://account/\">SIGN IN OR CREATE ACCOUNT &rarr;</a></div>";
    }
    out << "</div></div>";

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
        << "<div class=\"card\"><h2>Prowseir High-Contrast &amp; Shareable Themes</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:14px;\">Click any theme to apply live, or copy its 1-line <code>PTHEME1:</code> code to share with anyone. Syncs to the Extensions &amp; Themes Market and Forum.</div>"
        << "<div class=\"theme-grid\">";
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
        << "<div class=\"card\"><h2>Prowseir Extensions Bridge &amp; Community Store</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:12px;\">Extensions append live JS/CSS directly into websites without restarting. "
        << "Installing prompts whether to run <strong>Globally</strong> or on a <strong>Specific Website</strong>, and auto-imports into every future browser session.</div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<a class=\"btn btn-ok\" href=\"" << html_escape(cfg.extensions_store_url) << "\">OPEN PROWSEIR EXTENSIONS STORE</a>"
        << "<a class=\"btn btn-accent\" href=\"" << html_escape(cfg.extensions_store_url) << "#docs\">DIRECT EXTENSION DOCS &amp; AI SCAFFOLD</a>"
        << "<a class=\"btn\" href=\"" << html_escape(cfg.forum_url) << "\">OPEN PROWSEIR FORUM</a>"
        << "<span class=\"muted\" style=\"align-self:center;\">Auto-import folder: " << html_escape(exts.storage_dir()) << "</span>"
        << "</div></div>"
        << "<div class=\"card\"><h2>Direct Extension API Quick-Reference (.pext)</h2>"
        << "<div class=\"muted\">Every <code>.pext</code> file in <code>" << html_escape(exts.storage_dir()) << "</code> auto-loads on startup and receives <code>prowseirExt</code>: "
        << "<code>prowseirExt.appendCSS(css)</code>, <code>prowseirExt.appendHTML(selector, html)</code>, <code>prowseirExt.onCleanup(fn)</code>, "
        << "plus <code>window.prowseirBridge.installExtension(obj)</code> and <code>window.prowseirBridge.installTheme(code)</code>. "
        << "Download the free <strong>Antigravity / Claude Code AI Scaffold (.zip)</strong> on the Extensions Store to generate extensions from plain English.</div></div>"
        << "<div class=\"card\"><div style=\"display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-bottom:8px;\"><h2 style=\"margin:0;\">Installed Extensions (" << exts.all().size() << ")</h2>"
        << "<div style=\"display:flex;gap:6px;flex-wrap:wrap;\">"
        << "<label class=\"btn btn-ok\" style=\"cursor:pointer;\">IMPORT .PEXT / .JSON<input type=\"file\" accept=\".pext,.json,.txt\" style=\"display:none;\" onchange=\"importExtPextFile(this)\"></label>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportAllExtJson()\">EXPORT ALL (.JSON)</button>"
        << "</div></div>";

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
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;\">"
        << "<button class=\"btn btn-ok\" onclick=\"installLocalExt()\">INSTALL EXTENSION (PROMPT GLOBAL VS SITE)</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"exportDraftPext()\">EXPORT DRAFT .PEXT</button>"
        << "<label class=\"btn btn-accent\" style=\"cursor:pointer;\">IMPORT .PEXT FILE<input type=\"file\" accept=\".pext,.json,.txt\" style=\"display:none;\" onchange=\"importExtPextFile(this)\"></label>"
        << "</div>"
        << "</div></div>"
        << "</div></body></html>";
    return out.str();
}

} // namespace prowseir
