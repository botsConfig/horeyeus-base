#pragma once
// Prowseir start page layouts of the reskins (by roman a. s. arco).
// The start page is one HTML skeleton (build_home_page_html in builtin_pages.hpp). A reskin only adds the body
// class "hl layout-<name>" and one of the arrangements below, so reading and focus order never change.

#include <string>

namespace horeyeus {

// Rules every arrangement shares, plus the one asked for ("" for the classic page and unknown names).
inline std::string home_layout_css(const std::string& layout) {
    static const char* kShared = R"CSS(
.hl .home-top,.hl .home-main,.hl .home-foot{width:100%;max-width:var(--home-w);margin-left:auto;margin-right:auto}
.hl .home-main>*,.hl .home-cards>*{min-width:0}
.hl .home-cards{margin-top:0;grid-template-columns:repeat(auto-fit,minmax(min(100%,300px),1fr))}
.hl .home-cards>.prog{margin:0;grid-column:1/-1}
.hl .home-ext .row{flex-wrap:wrap}
.hl .tiles{margin:0;max-width:none}
.hl .searchpill{max-width:none;margin-left:0;margin-right:0}
.hl .hero-art{margin:0 0 8px;grid-column:1/-1}.layout-board .hero-art{display:none}.layout-desk .hero-art{width:104px}
)CSS";
    static const char* kDesk = R"CSS(
.layout-desk{--home-w:1264px}
.layout-desk .home-main{display:grid;grid-template-columns:minmax(0,1fr);gap:16px;align-content:start;padding-top:8px}
.layout-desk .hero,.layout-desk .tiles{background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card)}
.layout-desk .hero{padding:32px;text-align:left}
.layout-desk .searchpill{background:var(--bg)}
.layout-desk .tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(80px,1fr));justify-items:center;align-content:center;gap:16px 8px;padding:24px}
.layout-desk .home-cards{align-items:stretch}
@media(min-width:1000px){
.layout-desk .home-main{grid-template-columns:repeat(3,minmax(0,1fr))}
.layout-desk .hero{grid-column:span 2;padding:48px 32px}
.layout-desk .home-cards,.layout-desk .hero:not(:has(+.tiles)),.layout-desk .tiles:first-child{grid-column:1/-1}}
@media(max-width:640px){.layout-desk .hero,.layout-desk .tiles{padding:16px}}
)CSS";
    static const char* kStage = R"CSS(
.layout-stage{--home-w:704px}
.layout-stage .home-main{display:flex;flex-direction:column;gap:32px}
.layout-stage .hero{display:flex;flex-direction:column;justify-content:flex-end;min-height:42vh;padding-top:32px;text-align:left}
.layout-stage .hero h1{font-weight:400}
.layout-stage .searchpill{width:100%}
.layout-stage .tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(136px,1fr));gap:8px}
.layout-stage .tile{width:auto;gap:4px}
.layout-stage .tile-icon{width:100%;height:auto;aspect-ratio:3/2}
.layout-stage .tile-label{width:100%;max-width:100%;text-align:left}
.layout-stage .home-cards{grid-template-columns:minmax(0,1fr);gap:0}
.layout-stage .home-cards>.card{padding:16px 0;background:transparent;border-width:0 0 1px;border-radius:0}
.layout-stage .home-cards>.prog{padding:0 0 24px;background:transparent;border-width:0 0 1px;border-radius:0;box-shadow:none}
.layout-stage .ring::before{background:var(--bg)}
)CSS";
    static const char* kShelf = R"CSS(
.layout-shelf{--home-w:1344px}
.layout-shelf .home-main{display:flex;flex-direction:column;gap:24px}
.layout-shelf .hero{display:grid;grid-template-columns:minmax(0,1fr);gap:12px 48px;align-items:center;padding-top:max(32px,12vh);text-align:left}
.layout-shelf .searchpill{margin-top:0}
.layout-shelf .hint{margin:0}
.layout-shelf .tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(80px,1fr));justify-items:center;gap:16px 8px;padding:24px;background:var(--panel);border:1px solid var(--border);border-bottom-width:4px;border-radius:var(--r-card)}
.layout-shelf .tile-icon{background:var(--card)}
.layout-shelf .home-cards{gap:24px;grid-template-columns:repeat(auto-fit,minmax(min(100%,320px),1fr))}
@media(min-width:900px){
.layout-shelf .hero:has(h1):has(.searchpill){grid-template-columns:minmax(0,2fr) minmax(0,3fr)}
.layout-shelf .hero:has(h1) .hint{grid-column:2}}
@media(max-width:640px){.layout-shelf .tiles{padding:16px}}
)CSS";
    static const char* kBoard = R"CSS(
.layout-board{--home-w:1504px}
.layout-board .home-main{display:grid;grid-template-columns:minmax(0,1fr);gap:16px 1px;align-content:start}
.layout-board .hero{grid-column:1/-1;padding-top:8px;text-align:left}
.layout-board .hero h1{font:600 var(--t-h2)/1.2 ui-monospace,'DejaVu Sans Mono',monospace;letter-spacing:0}
.layout-board .searchpill{margin-top:12px;height:48px;padding:0 4px;border-radius:var(--r-ctl)}
.layout-board .eng-badge,.layout-board .go{border-radius:var(--r-ctl)}
.layout-board .tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:0;align-content:start;padding:8px 0;background:var(--panel);box-shadow:0 0 0 1px var(--border)}
.layout-board .tile{flex-direction:row;width:auto;min-width:0;min-height:44px;gap:12px;padding:0 12px}
.layout-board .tile:hover{background:var(--card)}
.layout-board .tile-icon{flex:none;width:32px;height:32px;font-size:14px;border-radius:var(--r-ctl)}
.layout-board .tile-label{max-width:none;min-width:0;text-align:left;color:var(--fg)}
.layout-board .home-cards{gap:1px;align-items:stretch;grid-template-columns:repeat(auto-fit,minmax(min(100%,320px),1fr))}
.layout-board .home-cards>.card,.layout-board .home-cards>.prog{border:0;border-radius:0;box-shadow:0 0 0 1px var(--border)}
.layout-board details.card>summary{font:600 13px ui-monospace,'DejaVu Sans Mono',monospace}
@media(min-width:900px){
.layout-board .home-main:has(>.tiles):has(>.home-cards){grid-template-columns:240px minmax(0,1fr)}
.layout-board .home-main:has(>.home-cards)>.tiles{grid-template-columns:minmax(0,1fr)}}
)CSS";
    static const char* kRail = R"CSS(
.layout-rail{--home-w:none}
.layout-rail .home-main{display:grid;grid-template-columns:minmax(0,1fr);gap:32px;align-content:start}
.layout-rail .hero,.layout-rail .tiles{width:100%;max-width:640px;margin-left:auto;margin-right:auto}
.layout-rail .hero{padding-top:max(32px,16vh);text-align:left}
.layout-rail .tiles{justify-content:flex-start;gap:24px 16px}
@media(min-width:1100px){
.layout-rail .home-main:has(>.home-cards){grid-template-columns:minmax(0,1fr) 392px;grid-template-rows:auto 1fr;align-content:stretch;gap:32px 0;padding:0}
.layout-rail .home-main:has(>.home-cards)>.hero,.layout-rail .home-main:has(>.home-cards)>.tiles{grid-column:1;max-width:704px;padding-left:32px;padding-right:32px}
.layout-rail .home-cards{grid-column:2;grid-row:1/span 2;grid-template-columns:minmax(0,1fr);align-content:start;padding:24px;background:var(--bar);border-left:1px solid var(--border)}
.layout-rail .rings{grid-template-columns:minmax(0,1fr)}}
)CSS";
    const char* own = layout == "desk" ? kDesk : layout == "stage" ? kStage : layout == "shelf" ? kShelf
                    : layout == "board" ? kBoard : layout == "rail" ? kRail : nullptr;
    return own ? std::string(kShared) + own : std::string();
}

}  // namespace horeyeus
