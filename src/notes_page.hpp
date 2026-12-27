#pragma once
// Built-in Notes board page (perow://notes/): on-disk store helpers and the HTML/JS page builder.

#include "config.hpp"
#include "page_art.hpp"
#include "page_style.hpp"
#include "legacy_names.hpp"
#include "platform.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace horeyeus {

// ==================== NOTES STORE ON DISK ====================
inline std::filesystem::path notes_store_file_path() {
    return std::filesystem::path(UserConfig::data_root_dir()) / "notes_boards.json";
}

inline std::string notes_escape_json_for_script(const std::string& raw) {
    if (raw.empty()) return "null";
    std::string out;
    out.reserve(raw.size() + 32);
    for (unsigned char uc : raw) {
        if (uc == '<') out += "\\u003c";
        else if (uc == '>') out += "\\u003e";
        else if (uc == '&') out += "\\u0026";
        else out.push_back(static_cast<char>(uc));
    }
    return out;
}

inline std::string load_notes_store_json(const std::filesystem::path& override_path = {}) {
    std::filesystem::path p = override_path.empty() ? notes_store_file_path() : override_path;
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return {};
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    if (s.size() < 2 || s.front() != '{') return {};
    return migrate_legacy_board_ids(std::move(s));
}

inline bool save_notes_store_json(const std::string& json_str, const std::filesystem::path& override_path = {}) {
    if (json_str.size() < 2 || json_str.size() > (16u * 1024u * 1024u)) return false;
    const size_t a = json_str.find_first_not_of(" \t\r\n");
    const size_t b = json_str.find_last_not_of(" \t\r\n");
    if (a == std::string::npos || b == std::string::npos) return false;
    if (json_str[a] != '{' || json_str[b] != '}' || json_str.find("\"boards\"") == std::string::npos) {
        return false;
    }
    std::filesystem::path p = override_path.empty() ? notes_store_file_path() : override_path;
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::filesystem::path tmp = p;
    tmp += ".tmp." + std::to_string(platform::current_pid());
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(json_str.data(), static_cast<std::streamsize>(json_str.size()));
        out.flush();
        if (!out.good()) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    platform::atomic_replace_file(tmp, p, ec); // std::filesystem::rename on POSIX
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

// ==================== SAVE FILE FROM THE PAGE ====================
// Parses "utf8:<filename>\n<payload>" or "base64:<filename>\n<payload>" from JS bridge
// and writes the file into Downloads (or override_dir for tests). Returns saved path or empty.
inline std::string handle_notes_save_file_message(const std::string& body,
                                                  const std::filesystem::path& override_dir = {}) {
    size_t nl = body.find('\n');
    if (nl == std::string::npos) return {};
    std::string header = body.substr(0, nl);
    std::string data = body.substr(nl + 1);
    size_t colon = header.find(':');
    if (colon == std::string::npos) return {};
    std::string enc = header.substr(0, colon);
    std::string fname = header.substr(colon + 1);
    if (enc != "base64" && enc != "utf8") return {};
    bool is_b64 = (enc == "base64");
    return platform::save_download_file(fname, data, is_b64, override_dir);
}

// ==================== NOTES PAGE HTML ====================
// Notes page (perow://notes/): infinite canvas, mindmaps, red-string links, checklists.
// Sparse (x, y) distance-from-center storage; empty space is not saved.
// Themes and backgrounds: soft grid, dots, paper, corkboard, slate, blueprint, custom color.
// Exports: standalone .html, .pnote.json, .md outline, .svg and .png.
// Raw string literals are split into <10 KB chunks for MSVC C2026 limits.
inline std::string build_notes_page_html(const UserConfig& cfg,
                                         const std::string& initial_clip_json = "") {
    const ThemePalette p = cfg.palette();
    const std::string saved_store = load_notes_store_json();
    std::ostringstream out;

    // ==================== PAGE HEAD AND BASE CSS ====================
    out << R"N1(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Notes // PEROW</title>
<style>
)N1" << page_vars_css(p) << page_motion_css() << R"N1(
:root{--sidebar-w:296px;--line:var(--border);--float:0 1px 2px rgba(0,0,0,.12),0 8px 24px rgba(0,0,0,.16)}
*{box-sizing:border-box}
html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;background:var(--bg);color:var(--fg);font:400 13px/1.45 var(--font);user-select:none;-webkit-font-smoothing:antialiased}
[hidden]{display:none!important}
:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
#app{display:flex;width:100%;height:100%;position:relative}
.ic{width:16px;height:16px;flex:none;fill:none;stroke:currentColor;stroke-width:1.75;stroke-linecap:round;stroke-linejoin:round}
/* SIDEBAR */
#sidebar{width:var(--sidebar-w);min-width:var(--sidebar-w);height:100%;background:var(--panel);border-right:1px solid var(--line);display:flex;flex-direction:column;z-index:40;transition:margin-left .18s ease-out}
#sidebar.collapsed{margin-left:calc(var(--sidebar-w) * -1);visibility:hidden}
.sb-head{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:12px 16px 4px}
.sb-brand-title{font-size:20px;font-weight:600;letter-spacing:-.01em}
.sb-scroll{flex:1;overflow-y:auto;padding:0 16px 24px}
.sb-sec{padding:16px 0;border-bottom:1px solid var(--line)}
.sb-sec:last-child{border-bottom:0}
.sb-sec-title{display:flex;justify-content:space-between;align-items:center;gap:8px;margin:0 0 8px;font-size:13px;font-weight:600}
.sb-sec-title span+span,.sb-note{font-size:12px;font-weight:400;color:var(--muted)}
.sb-note{margin:8px 0 0}
details.sb-sec>summary{display:flex;align-items:center;justify-content:space-between;min-height:28px;font-weight:600;cursor:pointer;list-style:none;border-radius:8px}
details.sb-sec>summary::-webkit-details-marker{display:none}
details.sb-sec>summary::after{content:"";width:7px;height:7px;margin-right:4px;border-right:1.75px solid var(--muted);border-bottom:1.75px solid var(--muted);transform:rotate(45deg)}
details.sb-sec[open]>summary::after{transform:rotate(-135deg)}
details.sb-sec[open]>summary{margin-bottom:8px}
/* CONTROLS */
.btn-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.btn{display:inline-flex;align-items:center;justify-content:center;gap:8px;min-height:36px;padding:0 12px;background:var(--card);color:var(--fg);border:1px solid var(--line);border-radius:8px;font:500 13px var(--font);text-decoration:none;white-space:nowrap;cursor:pointer;transition:background-color .12s ease-out,border-color .12s ease-out}
.btn:hover{border-color:var(--strong)}
.btn.primary{background:var(--accent);border-color:var(--accent);color:var(--accent-fg)}
.btn.primary:hover{filter:brightness(1.08)}
.btn.danger{background:transparent;color:var(--danger)}
.btn.danger:hover{background:var(--danger);border-color:var(--danger);color:var(--on-danger)}
.btn.wide{width:100%}
.btn.icon{width:36px;padding:0;flex:none}
.btn.quiet{background:transparent;border-color:transparent}
.btn.quiet:hover{background:var(--card)}
.btn.active{background:var(--accent);border-color:var(--accent);color:var(--accent-fg)}
.row{display:flex;gap:8px;align-items:center}
.row>select,.row>input[type="text"]{flex:1;min-width:0}
.field{margin-bottom:12px}.field:last-child{margin-bottom:0}
.field label,.lab{display:block;font-size:12px;color:var(--muted);margin-bottom:4px}
.check{display:flex;align-items:center;gap:8px;min-height:32px;cursor:pointer}
input[type="text"],input[type="number"],select,textarea{width:100%;min-height:36px;background:var(--bg);color:var(--fg);border:1px solid var(--line);border-radius:8px;padding:0 12px;font:400 13px var(--font)}
select{appearance:none;-webkit-appearance:none;padding:0 32px 0 12px;background-image:linear-gradient(45deg,transparent 50%,var(--muted) 50%),linear-gradient(135deg,var(--muted) 50%,transparent 50%);background-position:calc(100% - 17px) 50%,calc(100% - 12px) 50%;background-size:5px 5px,5px 5px;background-repeat:no-repeat}
input[type="text"]:focus,select:focus{outline:0;border-color:var(--accent);box-shadow:0 0 0 3px color-mix(in srgb,var(--accent) 24%,transparent)}
input::placeholder,textarea::placeholder{color:inherit;opacity:.55}
input[type="range"]{width:100%;accent-color:var(--accent)}
input[type="checkbox"]{width:16px;height:16px;margin:0;accent-color:var(--accent)}
input[type="color"]{width:36px;height:36px;flex:none;padding:3px;border:1px solid var(--line);border-radius:8px;background:var(--bg);cursor:pointer}
.swatch-row{display:flex;gap:8px;flex-wrap:wrap}
.swatch{width:28px;height:28px;padding:0;border-radius:50%;border:1px solid var(--strong);cursor:pointer}
.swatch.active{outline:2px solid var(--accent);outline-offset:2px}
/* ITEM LIST */
#el-list{display:flex;flex-direction:column;gap:2px;max-height:280px;overflow-y:auto;margin:8px -8px 0}
.el-row{display:flex;align-items:center;justify-content:space-between;gap:8px;min-height:44px;padding:4px 8px;border-radius:8px;cursor:pointer}
.el-row:hover{background:var(--card)}
.el-row.selected{background:color-mix(in srgb,var(--accent) 16%,transparent)}
.el-row-main{min-width:0;flex:1}
.el-row-title{white-space:nowrap;overflow:hidden;text-overflow:ellipsis;font-weight:500}
.el-row-meta{font-size:12px;color:var(--muted)}
.el-row-acts{display:flex;gap:2px;opacity:0}
.el-row:hover .el-row-acts,.el-row:focus-within .el-row-acts{opacity:1}
.el-row-acts button{width:28px;height:28px;padding:0;border:0;border-radius:8px;background:transparent;color:var(--muted);font:500 13px var(--font);cursor:pointer}
.el-row-acts button:hover{background:var(--bg);color:var(--fg)}
.list-empty{padding:8px;color:var(--muted)}
)N1";

    // ==================== CANVAS CSS AND TOP BAR MARKUP ====================
    out << R"N2(
/* STAGE */
#stage-wrap{flex:1;min-width:0;position:relative;overflow:hidden;cursor:grab;background:var(--bg)}
#stage-wrap.panning{cursor:grabbing}
#stage-wrap.connecting,#stage-wrap.connecting .el-drag-bar{cursor:crosshair}
#bg-canvas{position:absolute;inset:0;width:100%;height:100%;pointer-events:none}
#world{position:absolute;left:0;top:0;width:0;height:0;transform-origin:0 0;will-change:transform}
#links-svg{position:absolute;left:0;top:0;width:1px;height:1px;overflow:visible;pointer-events:none;z-index:5}
.link-hit{pointer-events:stroke;cursor:pointer;stroke:transparent;stroke-width:16;fill:none}
.link-label-bg{fill:var(--panel);stroke:var(--line);stroke-width:1;rx:11}
.link-label-txt{fill:var(--fg);font:500 12px var(--font);text-anchor:middle;dominant-baseline:central;pointer-events:none}
#nodes-layer{position:absolute;left:0;top:0;z-index:10}
/* CARDS: lines use the card's own text colour, so they work on light and dark cards */
.el-card{position:absolute;display:flex;flex-direction:column;overflow:visible;border:1px solid color-mix(in srgb,currentColor 18%,transparent);border-radius:12px;box-shadow:0 1px 2px rgba(0,0,0,.12),0 4px 12px rgba(0,0,0,.12);transition:box-shadow .12s ease-out}
.el-card:hover{box-shadow:0 2px 4px rgba(0,0,0,.14),0 8px 20px rgba(0,0,0,.18)}
.el-card.selected{box-shadow:0 0 0 2px var(--accent),0 8px 20px rgba(0,0,0,.18)}
.el-card.link-source{box-shadow:0 0 0 2px var(--ok),0 8px 20px rgba(0,0,0,.18)}
.el-card.shape-pill{border-radius:999px}
.el-card.shape-oval{border-radius:50%}
.el-card.shape-banner{border-left:4px solid var(--accent);border-radius:8px}
.el-card.shape-diamond{border-radius:4px;clip-path:polygon(50% 0%,100% 50%,50% 100%,0% 50%)}
.el-pin{position:absolute;top:-8px;left:50%;width:16px;height:16px;margin-left:-8px;border-radius:50%;border:3px solid var(--panel);background:var(--accent);box-shadow:0 1px 3px rgba(0,0,0,.3);cursor:crosshair;z-index:15;opacity:0;transition:opacity .12s ease-out,transform .12s ease-out}
.el-card:hover>.el-pin,.el-card.selected>.el-pin,.el-card.link-source>.el-pin,.connecting .el-pin{opacity:1}
.el-pin:hover{transform:scale(1.25)}
.el-drag-bar{display:flex;align-items:center;min-height:24px;padding:6px 12px 0;cursor:move}
.el-type-pill{font-size:12px;font-weight:500;opacity:.7}
.el-type-pill+.el-type-pill{display:none}
.el-card.shape-pill .el-drag-bar,.el-card.shape-oval .el-drag-bar,.el-card.shape-diamond .el-drag-bar{justify-content:center;min-height:16px}
.el-card.shape-pill .el-type-pill,.el-card.shape-oval .el-type-pill,.el-card.shape-diamond .el-type-pill{display:none}
.el-card .el-title-in{min-height:0;width:100%;padding:2px 12px;border:0;border-radius:0;outline:0;box-shadow:none;background:transparent;color:inherit;font-family:inherit;font-size:1.05em;font-weight:600;user-select:text}
.el-body-in{flex:1;min-height:0;width:100%;padding:4px 12px 12px;border:0;outline:0;resize:none;background:transparent;color:inherit;font-family:inherit;font-size:.95em;line-height:1.5;overflow-y:auto;user-select:text}
.el-card.shape-pill .el-title-in,.el-card.shape-oval .el-title-in,.el-card.shape-diamond .el-title-in,.el-card.shape-pill .el-body-in,.el-card.shape-oval .el-body-in,.el-card.shape-diamond .el-body-in{text-align:center;padding-left:24px;padding-right:24px}
.el-img-wrap{flex:1;min-height:0;display:flex;flex-direction:column;overflow:hidden;padding:4px 12px 8px;gap:4px}
.el-img-wrap img{width:100%;flex:1;min-height:60px;object-fit:contain;border-radius:8px;pointer-events:none;background:color-mix(in srgb,currentColor 8%,transparent)}
.el-img-wrap .el-title-in{padding:2px 0}
.el-check-list{flex:1;min-height:0;overflow-y:auto;padding:4px 12px 12px;display:flex;flex-direction:column;gap:2px}
.el-check-row{display:flex;align-items:center;gap:8px;font-size:.95em}
.el-check-row input[type="text"]{flex:1;min-width:0;min-height:28px;padding:0;border:0;border-radius:0;box-shadow:none;background:transparent;color:inherit;font-family:inherit;font-size:inherit;user-select:text}
.el-check-row.done input[type="text"]{text-decoration:line-through;opacity:.6}
.el-mini{flex:none;min-width:24px;min-height:24px;padding:0 4px;border:0;border-radius:6px;background:transparent;color:inherit;font:500 12px var(--font);opacity:.65;cursor:pointer}
.el-mini:hover{opacity:1;background:color-mix(in srgb,currentColor 12%,transparent)}
.el-mini.add{align-self:flex-start;padding:0 8px;margin-left:-8px}
.el-check-row .el-mini{opacity:0}.el-check-row:hover .el-mini,.el-check-row .el-mini:focus-visible{opacity:.8}
.el-clip-link{display:block;padding:0 12px 12px;font-size:12px;color:inherit;opacity:.8;text-decoration:underline;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.el-resize{position:absolute;right:4px;bottom:4px;width:12px;height:12px;cursor:nwse-resize;opacity:0;border-right:2px solid currentColor;border-bottom:2px solid currentColor;border-radius:0 0 6px 0}
.el-card:hover>.el-resize,.el-card.selected>.el-resize{opacity:.5}
/* NOTE FONTS */
.font-sans{font-family:var(--font)}
.font-mono{font-family:'JetBrains Mono','Fira Code','DejaVu Sans Mono',monospace}
.font-serif{font-family:Georgia,'Noto Serif','DejaVu Serif',serif}
.font-typewriter{font-family:'Courier New','Liberation Mono',monospace}
.font-hand{font-family:'Comic Sans MS','Comic Neue','Segoe Print',cursive}
/* FLOATING TOOLBARS */
#hud-top{position:absolute;top:12px;left:12px;right:12px;z-index:30;display:flex;justify-content:space-between;align-items:flex-start;gap:8px;pointer-events:none}
.hud-group,#minimap-wrap,#hud-bottom{background:var(--panel);border:1px solid var(--line);border-radius:12px;box-shadow:var(--float)}
.hud-group{display:flex;flex-wrap:wrap;gap:2px;align-items:center;padding:4px;pointer-events:auto}
.hud-group .btn{background:transparent;border-color:transparent;padding:0 10px}
.hud-group .btn:hover{background:var(--card)}
.hud-group .btn.icon{padding:0}
.hud-group .btn.active{background:var(--accent);color:var(--accent-fg)}
.hud-sep{width:1px;height:20px;margin:0 4px;background:var(--line)}
#zoom-lbl{min-width:44px;text-align:center;font-variant-numeric:tabular-nums}
#hud-bottom{position:absolute;bottom:12px;left:12px;z-index:30;max-width:calc(100% - 220px);padding:8px 12px;font-size:12px;color:var(--muted);pointer-events:none}
#minimap-wrap{position:absolute;bottom:12px;right:12px;z-index:30;padding:4px}
#minimap{display:block;width:170px;height:112px;cursor:pointer;border-radius:8px}
#stage-empty{position:absolute;inset:0;z-index:20;display:flex;align-items:center;justify-content:center;text-align:center;pointer-events:none;color:var(--muted)}
#stage-empty>div{padding:16px 24px;border:1px solid var(--line);border-radius:12px;background:var(--panel)}
#stage-empty strong{display:block;font-size:16px;font-weight:600;color:var(--fg)}
#stage-empty .art{width:144px;height:auto;margin:0 auto 8px;display:block}
#toast{position:absolute;bottom:64px;left:50%;transform:translateX(-50%);z-index:60;padding:10px 16px;background:var(--panel);color:var(--fg);border:1px solid var(--line);border-radius:12px;box-shadow:var(--float);font-weight:500;opacity:0;pointer-events:none;transition:opacity .18s ease-out}
#toast.show{opacity:1}
#marquee{position:absolute;display:none;z-index:25;pointer-events:none;border:1px solid var(--accent);border-radius:4px;background:color-mix(in srgb,var(--accent) 12%,transparent)}
@media(max-width:1320px){.hud-group .lbl{display:none}.hud-group .btn:has(.lbl){width:36px;padding:0}}
@media(max-width:760px){#sidebar{position:absolute;box-shadow:var(--float)}#hud-bottom{display:none}}
@media(prefers-reduced-motion:reduce){*{transition:none!important}}
</style>
</head>
<body>
)N2";

    // ==================== SIDEBAR MARKUP AND PAGE DATA ====================
    out << R"N3(
<svg width="0" height="0" style="position:absolute" aria-hidden="true"><defs>
<symbol id="i-panel" viewBox="0 0 24 24"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M9 4v16"/></symbol>
<symbol id="i-undo" viewBox="0 0 24 24"><path d="M9 14 4 9l5-5"/><path d="M4 9h10a6 6 0 0 1 0 12h-3"/></symbol>
<symbol id="i-redo" viewBox="0 0 24 24"><path d="m15 14 5-5-5-5"/><path d="M20 9H10a6 6 0 0 0 0 12h3"/></symbol>
<symbol id="i-note" viewBox="0 0 24 24"><path d="M5 3h14a2 2 0 0 1 2 2v10l-6 6H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2Z"/><path d="M15 21v-6h6M8 8h8M8 12h4"/></symbol>
<symbol id="i-topic" viewBox="0 0 24 24"><rect x="2" y="9" width="8" height="6" rx="3"/><rect x="15" y="3" width="7" height="5" rx="2.5"/><rect x="15" y="16" width="7" height="5" rx="2.5"/><path d="M10 12h2c2 0 1-6.5 3-6.5M12 12c2 0 1 6.5 3 6.5"/></symbol>
<symbol id="i-check" viewBox="0 0 24 24"><path d="m3 6 1.5 1.5 3-3M3 13l1.5 1.5 3-3M3 20l1.5 1.5 3-3M12 6h9M12 13h9M12 20h9"/></symbol>
<symbol id="i-image" viewBox="0 0 24 24"><rect x="3" y="4" width="18" height="16" rx="2"/><circle cx="8.5" cy="9.5" r="1.5"/><path d="m3 17 5-4 4 3 4-5 5 5"/></symbol>
<symbol id="i-link" viewBox="0 0 24 24"><path d="M10 13a5 5 0 0 0 7.5.5l3-3a5 5 0 0 0-7-7L12 5"/><path d="M14 11a5 5 0 0 0-7.5-.5l-3 3a5 5 0 0 0 7 7L12 19"/></symbol>
<symbol id="i-clip" viewBox="0 0 24 24"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M3 9h18M7 13h10M7 16.5h6"/></symbol>
<symbol id="i-connect" viewBox="0 0 24 24"><circle cx="5" cy="18" r="3"/><circle cx="19" cy="6" r="3"/><path d="M8 18c7 0 1-12 8-12"/></symbol>
<symbol id="i-minus" viewBox="0 0 24 24"><path d="M5 12h14"/></symbol>
<symbol id="i-plus" viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></symbol>
<symbol id="i-fit" viewBox="0 0 24 24"><path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5"/></symbol>
<symbol id="i-center" viewBox="0 0 24 24"><circle cx="12" cy="12" r="6"/><path d="M12 2v4M12 18v4M2 12h4M18 12h4"/></symbol>
<symbol id="i-trash" viewBox="0 0 24 24"><path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v5M14 11v5"/></symbol>
<symbol id="i-home" viewBox="0 0 24 24"><path d="m3 11 9-8 9 8M5 9.5V20h5v-6h4v6h5V9.5"/></symbol>
</defs></svg>
<div id="app">
  <aside id="sidebar" aria-label="Notes panel">
    <div class="sb-head">
      <span class="sb-brand-title">Notes</span>
      <a id="btn-home-link" class="btn icon quiet" href="perow://home/" title="Start page" aria-label="Start page"><svg class="ic"><use href="#i-home"/></svg></a>
    </div>
    <div class="sb-scroll">
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Board</span></div>
        <div class="row" style="margin-bottom:8px">
          <select id="board-select" aria-label="Choose a board"></select>
          <button id="btn-new-board" class="btn icon" type="button" title="New board" aria-label="New board"><svg class="ic"><use href="#i-plus"/></svg></button>
          <button id="btn-del-board" class="btn icon danger" type="button" title="Delete this board" aria-label="Delete this board"><svg class="ic"><use href="#i-trash"/></svg></button>
        </div>
        <input id="board-name-in" type="text" placeholder="Board name" aria-label="Board name">
        <p class="sb-note">Saved on this computer, <span id="sparse-kb">0 B</span></p>
      </div>
      <div class="sb-sec" id="inspector-sec">
        <div class="sb-sec-title"><span>Selection</span><span id="insp-badge">None</span></div>
        <div id="insp-empty" class="sb-note" style="margin:0">Select an item or a line to change its font, colour, shape or label.</div>
        <div id="insp-el" style="display:none">
          <div class="field"><span class="lab">Colour</span><div class="swatch-row" id="el-swatches"></div></div>
          <div class="row" style="margin-bottom:12px;align-items:flex-start">
            <div style="flex:1;min-width:0"><label class="lab" for="el-font-in">Font</label>
              <select id="el-font-in"><option value="sans">Sans</option><option value="serif">Serif</option><option value="mono">Monospace</option><option value="typewriter">Typewriter</option><option value="hand">Handwritten</option></select></div>
            <div style="flex:1;min-width:0"><label class="lab" for="el-shape-in">Shape</label>
              <select id="el-shape-in"><option value="box">Card</option><option value="pill">Pill</option><option value="oval">Oval</option><option value="banner">Banner</option><option value="diamond">Diamond</option></select></div>
          </div>
          <div class="field"><label for="el-fsize-in">Text size: <span id="el-fsize-val">14</span> px</label><input id="el-fsize-in" type="range" min="11" max="30" value="14"></div>
          <div class="btn-grid">
            <button id="btn-child-branch" class="btn" type="button" title="Tab">Add branch</button>
            <button id="btn-tidy-tree" class="btn" type="button">Tidy branches</button>
            <button id="btn-dup-el" class="btn" type="button">Duplicate</button>
            <button id="btn-lock-el" class="btn" type="button">Lock</button>
            <button id="btn-front-el" class="btn" type="button">Bring to front</button>
            <button id="btn-del-el" class="btn danger" type="button">Delete</button>
          </div>
        </div>
        <div id="insp-link" style="display:none">
          <div class="field"><label for="link-label-in">Label</label><input id="link-label-in" type="text" placeholder="For example: source, supports, next"></div>
          <div class="field"><label for="link-style-in">Line</label><select id="link-style-in"><option value="mindmap">Curve</option><option value="arrow">Arrow</option><option value="dashed">Dashed</option><option value="string">String</option></select></div>
          <div class="field"><span class="lab">Colour</span><div class="swatch-row" id="link-swatches"></div></div>
          <button id="btn-del-link" class="btn danger wide" type="button">Remove line</button>
        </div>
      </div>
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Items</span><span id="el-count">0</span></div>
        <input id="el-search-in" type="text" placeholder="Search this board" aria-label="Search this board">
        <div id="el-list"></div>
      </div>
      <details class="sb-sec">
        <summary>Canvas</summary>
        <div class="field"><label for="bg-preset">Background</label>
          <select id="bg-preset"><option value="theme">Match the theme (default)</option><option value="soft-grid">Soft grid</option><option value="soft-dots">Soft dots</option><option value="warm-paper">Warm paper</option><option value="corkboard">Corkboard</option><option value="matte-slate">Plain slate</option><option value="blueprint">Blueprint</option><option value="custom">Custom</option></select></div>
        <div class="row" style="margin-bottom:12px">
          <input id="bg-color-in" type="color" value="#14171f" title="Background colour" aria-label="Background colour">
          <select id="bg-pattern-in" aria-label="Pattern"><option value="grid">Grid lines</option><option value="dots">Dots</option><option value="none">No pattern</option></select>
        </div>
        <div class="field"><label for="grid-op-in">Pattern strength: <span id="grid-op-val">7%</span></label><input id="grid-op-in" type="range" min="0" max="25" value="7"></div>
        <div class="field"><label for="default-link-style">New lines</label><select id="default-link-style"><option value="mindmap">Curve</option><option value="arrow">Arrow</option><option value="dashed">Dashed</option><option value="string">String</option></select></div>
        <label class="check"><input id="snap-grid-in" type="checkbox"> Snap to grid</label>
        <label class="check"><input id="minimap-toggle-in" type="checkbox" checked> Show overview map</label>
      </details>
      <details class="sb-sec">
        <summary>Export and import</summary>
        <button id="btn-dl-html" class="btn wide" type="button" style="margin-bottom:8px">Save as web page (.html)</button>
        <div class="btn-grid">
          <button id="btn-exp-png" class="btn" type="button">Image (.png)</button>
          <button id="btn-exp-svg" class="btn" type="button">Vector (.svg)</button>
          <button id="btn-exp-md" class="btn" type="button">Outline (.md)</button>
          <button id="btn-exp-json" class="btn" type="button">Backup (.json)</button>
        </div>
        <button id="btn-imp-json" class="btn wide" type="button" style="margin-top:8px">Import a board</button>
        <input id="json-file-in" type="file" accept=".json,.pnote.json,.html,.htm,application/json,text/html" style="display:none">
      </details>
    </div>
  </aside>
)N3";

    // ==================== STAGE AND HUD MARKUP ====================
    out << R"N8(
  <main id="stage-wrap">
    <canvas id="bg-canvas"></canvas>
    <div id="world">
      <svg id="links-svg">
        <defs>
          <marker id="arrowhead" markerWidth="10" markerHeight="7" refX="9" refY="3.5" orient="auto">
            <polygon points="0 0, 10 3.5, 0 7" fill="context-stroke"></polygon>
          </marker>
        </defs>
        <g id="links-g"></g>
      </svg>
      <div id="nodes-layer"></div>
    </div>
    <div id="marquee"></div>

    <div id="hud-top">
      <div class="hud-group" role="toolbar" aria-label="Board tools">
        <button id="btn-toggle-sb" class="btn icon" type="button" title="Show or hide the panel" aria-label="Show or hide the panel"><svg class="ic"><use href="#i-panel"/></svg></button>
        <button id="btn-undo" class="btn icon" type="button" title="Undo (Ctrl+Z)" aria-label="Undo"><svg class="ic"><use href="#i-undo"/></svg></button>
        <button id="btn-redo" class="btn icon" type="button" title="Redo (Ctrl+Y)" aria-label="Redo"><svg class="ic"><use href="#i-redo"/></svg></button>
        <span class="hud-sep"></span>
        <button id="btn-add-note" class="btn" type="button" title="Add a note (N)" aria-label="Add a note"><svg class="ic"><use href="#i-note"/></svg><span class="lbl">Note</span></button>
        <button id="btn-add-node" class="btn" type="button" title="Add a topic (M)" aria-label="Add a topic"><svg class="ic"><use href="#i-topic"/></svg><span class="lbl">Topic</span></button>
        <button id="btn-add-check" class="btn" type="button" title="Add a checklist" aria-label="Add a checklist"><svg class="ic"><use href="#i-check"/></svg><span class="lbl">Checklist</span></button>
        <button id="btn-add-clip" class="btn" type="button" title="Add a web clip" aria-label="Add a web clip"><svg class="ic"><use href="#i-clip"/></svg><span class="lbl">Clip</span></button>
        <button id="btn-add-img" class="btn" type="button" title="Add an image from this computer" aria-label="Add an image"><svg class="ic"><use href="#i-image"/></svg><span class="lbl">Image</span></button>
        <button id="btn-add-img-url" class="btn icon" type="button" title="Add an image from a web address" aria-label="Add an image from a web address"><svg class="ic"><use href="#i-link"/></svg></button>
        <span class="hud-sep"></span>
        <button id="btn-connect" class="btn" type="button" aria-pressed="false" title="Connect items (C)" aria-label="Connect items"><svg class="ic"><use href="#i-connect"/></svg><span class="lbl">Connect</span></button>
        <input id="img-file-in" type="file" accept="image/*" style="display:none">
      </div>
      <div class="hud-group" role="group" aria-label="Zoom" style="flex-wrap:nowrap">
        <button id="btn-zoom-out" class="btn icon" type="button" title="Zoom out" aria-label="Zoom out"><svg class="ic"><use href="#i-minus"/></svg></button>
        <span id="zoom-lbl">100%</span>
        <button id="btn-zoom-in" class="btn icon" type="button" title="Zoom in" aria-label="Zoom in"><svg class="ic"><use href="#i-plus"/></svg></button>
        <button id="btn-fit" class="btn icon" type="button" title="Show everything (F)" aria-label="Show everything"><svg class="ic"><use href="#i-fit"/></svg></button>
        <button id="btn-origin" class="btn icon" type="button" title="Back to the centre (0)" aria-label="Back to the centre"><svg class="ic"><use href="#i-center"/></svg></button>
      </div>
    </div>
    <div id="stage-empty" hidden><div>)N8" << art::img("mascot/inspired", p.is_light, 144, 117) << R"N8(<strong>This board is empty</strong>Double-click anywhere to add a note, or pick a tool above.</div></div>
    <div id="hud-bottom">Double-click to add a note. Drag to move around. Scroll to zoom.<span id="cursor-xy" hidden></span></div>
    <div id="minimap-wrap"><canvas id="minimap" width="170" height="112" aria-label="Overview map"></canvas></div>
    <div id="toast" role="status" aria-live="polite"></div>
  </main>
</div>
)N8";
    out << R"N3(

<script id="horeyeus-notes-bootstrap" type="application/json">null</script>
<script id="horeyeus-notes-store" type="application/json">)N3" << notes_escape_json_for_script(saved_store) << R"N3(</script>
<script id="horeyeus-notes-clip" type="application/json">)N3" << notes_escape_json_for_script(initial_clip_json) << R"N3(</script>
<script id="horeyeus-notes-token" type="application/json">)N3" << notes_escape_json_for_script("\"" + cfg.bridge_token + "\"") << R"N3(</script>
<script>
(function() {
  const STORAGE_KEY = 'horeyeus_infinite_notes_v1';
  const hasNativeBridge = !!(window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.horeyeus);
  const bridgeToken = (() => {
    try {
      const tEl = document.getElementById('horeyeus-notes-token');
      const v = tEl && tEl.textContent ? JSON.parse(tEl.textContent) : '';
      return typeof v === 'string' ? v : '';
    } catch (_) { return ''; }
  })();
  let isStandaloneExport = false;
  let nativeSyncTimer = null;
  let pendingSyncRaw = null;
  function postNative(msg) {
    if (!hasNativeBridge || isStandaloneExport) return;
    try {
      const wire = bridgeToken ? ('@internal:' + bridgeToken + ':' + msg) : msg;
      window.webkit.messageHandlers.horeyeus.postMessage(wire);
    } catch (_) {}
  }
  if (location.protocol !== 'perow:' && !hasNativeBridge) {
    const hl = document.getElementById('btn-home-link');
    if (hl) hl.style.display = 'none';
  }
  const cssVar = (n, d) => (getComputedStyle(document.documentElement).getPropertyValue(n) || '').trim() || d;
  const LIGHT_THEME = (getComputedStyle(document.documentElement).colorScheme || '').indexOf('light') >= 0;
  const THEME_BG = cssVar('--bg', '#14171f'), THEME_PANEL = cssVar('--panel', '#1b1f29'), THEME_LINE = cssVar('--border', '#3a4154');
  const THEME_MUTED = cssVar('--muted', '#8fa3c7'), THEME_ACCENT = cssVar('--accent', '#d4af37');
  const NOTE_BG = LIGHT_THEME ? '#ffffff' : '#1e2432', NOTE_FG = LIGHT_THEME ? '#1f2937' : '#eaf0fb';
  const TOPIC_BG = LIGHT_THEME ? '#dbeafe' : '#18243a', TOPIC_FG = LIGHT_THEME ? '#1e2a44' : '#dbeafe';
  const LINE_COLOR = '#7484a3';
  const TYPE_LABELS = { note: 'Note', mindmap: 'Topic', image: 'Image', checklist: 'Checklist', clip: 'Web clip' };
  const typeLabel = (t) => TYPE_LABELS[t] || 'Note';
  const BG_PRESETS = {
    'theme': { bg: THEME_BG, pattern: 'dots', opacity: 12, gridRgb: LIGHT_THEME ? '40,48,66' : '190,208,240', cork: false },
    'soft-grid':  { bg: '#14171f', pattern: 'grid', opacity: 7,  gridRgb: '190,208,240', cork: false },
    'soft-dots':  { bg: '#14171f', pattern: 'dots', opacity: 10, gridRgb: '190,208,240', cork: false },
    'warm-paper': { bg: '#f2ede2', pattern: 'grid', opacity: 8,  gridRgb: '90,78,60',    cork: false },
    'corkboard':  { bg: '#5a3d26', pattern: 'dots', opacity: 8,  gridRgb: '255,226,184', cork: true  },
    'matte-slate':{ bg: '#161a22', pattern: 'none', opacity: 0,  gridRgb: '190,208,240', cork: false },
    'blueprint':  { bg: '#0f1c2e', pattern: 'grid', opacity: 9,  gridRgb: '125,211,252', cork: false },
    'custom':     { bg: '#14171f', pattern: 'grid', opacity: 7,  gridRgb: '190,208,240', cork: false }
  };
  const boardBg = (b) => b.bgPreset === 'theme' ? THEME_BG : (b.bgColor || (BG_PRESETS[b.bgPreset] || BG_PRESETS['soft-grid']).bg);
  const CARD_SWATCHES = [
    { bg: '#ffffff', fg: '#1f2937', name: 'White' },
    { bg: '#1e2432', fg: '#eaf0fb', name: 'Slate' },
    { bg: '#2b2416', fg: '#f7e7be', name: 'Amber' },
    { bg: '#fef3c7', fg: '#1f2937', name: 'Yellow' },
    { bg: '#f5efe6', fg: '#1f1b16', name: 'Paper' },
    { bg: '#331a1f', fg: '#fde2e4', name: 'Red' },
    { bg: '#162b26', fg: '#d1fae5', name: 'Green' },
    { bg: '#18243a', fg: '#dbeafe', name: 'Blue' },
    { bg: '#2c1e38', fg: '#f3e8ff', name: 'Violet' },
    { bg: '#dbeafe', fg: '#1e2a44', name: 'Light blue' },
    { bg: '#dcfce7', fg: '#14321f', name: 'Light green' },
    { bg: '#fee2e2', fg: '#4a1518', name: 'Light red' }
  ];
  const LINK_COLORS = [LINE_COLOR, '#d63638', '#d4af37', '#38bdf8', '#34d399', '#e2e8f0', '#f97316'];
  const LINK_NAMES = ['Slate', 'Red', 'Gold', 'Blue', 'Green', 'Light grey', 'Orange'];

  function uid(p) { return (p || 'e') + '_' + Math.random().toString(36).slice(2, 9); }
  function clamp(v, a, b) { return Math.max(a, Math.min(b, v)); }
  function round1(n) { return Math.round(Number(n || 0) * 10) / 10; }
  function escHtml(s) { return String(s || '').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;'); }

  // fixedIds: the first-launch starter board gets the same ids in every tab, so two tabs that both start from nothing
  // merge into one board instead of two. Boards the user creates get random ids.
  function createStarterBoard(fixedIds) {
    const fx = (name, p) => fixedIds ? name : uid(p);
    const cId = fx('el_start_main', 'el'), n1 = fx('el_start_welcome', 'el'), n2 = fx('el_start_try', 'el'), n3 = fx('el_start_second', 'el');
    return {
      id: fx('brd_start', 'brd'),
      name: 'My board',
      bgPreset: 'theme',
      bgColor: THEME_BG,
      bgPattern: 'dots',
      gridOpacity: 12,
      snapGrid: false,
      defaultFont: 'sans',
      elements: [
        { id: cId, type: 'mindmap', x: -120, y: -55, w: 240, h: 96, title: 'Main topic', body: 'Press Tab to add a branch.', font: 'sans', fontSize: 14, shape: 'pill', bg: TOPIC_BG, fg: TOPIC_FG, z: 2, locked: false },
        { id: n1, type: 'note', x: -430, y: -150, w: 235, h: 155, title: 'Welcome to Notes', body: 'Drag cards to arrange them. Everything is saved on this computer as you type.', font: 'sans', fontSize: 13, shape: 'box', bg: NOTE_BG, fg: NOTE_FG, z: 1, locked: false },
        { id: n2, type: 'checklist', x: 200, y: -145, w: 230, h: 190, title: 'Try this', items: [{ text: 'Paste an image with Ctrl+V', done: false }, { text: 'Connect two items with C', done: false }, { text: 'Save the board as a web page', done: false }], font: 'sans', fontSize: 13, shape: 'box', bg: NOTE_BG, fg: NOTE_FG, z: 1, locked: false },
        { id: n3, type: 'mindmap', x: -110, y: 120, w: 220, h: 86, title: 'Second topic', body: 'Select a line to give it a label.', font: 'sans', fontSize: 13, shape: 'banner', bg: NOTE_BG, fg: NOTE_FG, z: 1, locked: false }
      ],
      links: [
        { id: fx('lk_start_1', 'lk'), from: n1, to: cId, style: 'mindmap', color: LINE_COLOR, label: '' },
        { id: fx('lk_start_2', 'lk'), from: cId, to: n2, style: 'mindmap', color: LINE_COLOR, label: '' },
        { id: fx('lk_start_3', 'lk'), from: cId, to: n3, style: 'mindmap', color: LINE_COLOR, label: '' }
      ]
    };
  }
)N3";

    // ==================== SCRIPT: STATE AND CORE RENDERING ====================
    out << R"N4(
  let store = { activeBoardId: null, boards: [] };
  let baseRev = 0;                 // stored revision this tab has merged with (sent with every save)
  let tomb = Object.create(null);  // id -> time (ms) the board/card/line was deleted
  let cam = { x: 0, y: 0, zoom: 1 };
  let selectedIds = new Set();
  let selectedLinkId = null;
  let connectMode = false;
  let connectFromId = null;
  let undoStack = [];
  let redoStack = [];
  let maxZ = 10;

  const stageWrap = document.getElementById('stage-wrap');
  const bgCanvas = document.getElementById('bg-canvas');
  const worldEl = document.getElementById('world');
  const linksG = document.getElementById('links-g');
  const nodesLayer = document.getElementById('nodes-layer');
  const minimapCanvas = document.getElementById('minimap');
  const marqueeEl = document.getElementById('marquee');

  function toast(msg) {
    const t = document.getElementById('toast');
    t.textContent = msg;
    t.classList.add('show');
    clearTimeout(toast._tid);
    toast._tid = setTimeout(() => t.classList.remove('show'), 2200);
  }

  function board() {
    let b = store.boards.find((x) => x.id === store.activeBoardId);
    if (!b) {
      b = store.boards[0] || createStarterBoard(true);
      if (!store.boards.length) store.boards.push(b);
      store.activeBoardId = b.id;
    }
    return b;
  }

  // Sparse serializer: saves ONLY each element's (x, y) distance from (0,0) and metadata — ZERO empty space!
  // mt = time (ms) of the last change, 0 for notes saved by an older version (see stampStore / mergeNotesStores).
  function serEl(e) {
    const o = {
      id: e.id, type: e.type,
      x: round1(e.x), y: round1(e.y), w: round1(e.w), h: round1(e.h),
      title: e.title || '', font: e.font || 'sans', fontSize: e.fontSize || 14,
      shape: e.shape || 'box', bg: e.bg, fg: e.fg, z: e.z || 1, locked: !!e.locked
    };
    if (e.body !== undefined) o.body = e.body;
    if (e.src !== undefined) o.src = e.src;
    if (e.url !== undefined) o.url = e.url;
    if (e.items !== undefined) o.items = e.items;
    return o;
  }
  function serLink(l) {
    return { id: l.id, from: l.from, to: l.to, style: l.style || 'string', color: l.color || '#d63638', label: l.label || '' };
  }
  function serBoardMeta(b) {
    return {
      id: b.id,
      name: b.name,
      bgPreset: b.bgPreset,
      bgColor: b.bgColor,
      bgPattern: b.bgPattern,
      gridOpacity: b.gridOpacity,
      snapGrid: !!b.snapGrid,
      defaultFont: b.defaultFont || 'sans'
    };
  }
  function serializeBoardSparse(b) {
    return {
      format: 'horeyeus-sparse-notes-v1',
      origin: [0, 0],
      ...serBoardMeta(b),
      mt: b.mt || 0,
      elements: b.elements.map((e) => Object.assign(serEl(e), { mt: e.mt || 0 })),
      links: b.links.map((l) => Object.assign(serLink(l), { mt: l.mt || 0 }))
    };
  }

  function sanitizeId(v, p) {
    const s = String(v || '').replace(/[^a-zA-Z0-9_-]/g, '');
    return s ? s.slice(0, 64) : uid(p);
  }
  function sanitizeColor(v, fallback) {
    const s = String(v || '').trim();
    return /^#[0-9a-fA-F]{3,8}$/.test(s) ? s : fallback;
  }
  function isSafeImgSrc(v) {
    const s = String(v || '').trim();
    return /^https?:\/\//i.test(s) || /^data:image\/(?:png|jpeg|jpg|gif|webp);base64,[A-Za-z0-9+/=]+$/i.test(s);
  }
  function isSafeLinkUrl(v) {
    const s = String(v || '').trim();
    return /^https?:\/\//i.test(s);
  }
  function sanitizeMt(v) { const n = Number(v); return Number.isFinite(n) && n > 0 ? Math.round(n) : 0; }
  function sanitizeTomb(t) {
    const out = Object.create(null);
    if (t && typeof t === 'object' && !Array.isArray(t)) {
      for (const k of Object.keys(t)) { const n = sanitizeMt(t[k]); if (n > 0 && /^[a-zA-Z0-9_-]{1,64}$/.test(k)) out[k] = n; }
    }
    return out;
  }
  function sanitizeStore(parsed) {
    if (!parsed || !Array.isArray(parsed.boards) || !parsed.boards.length) return null;
    const boards = [];
    for (const rawB of parsed.boards) {
      if (!rawB || typeof rawB !== 'object') continue;
      const bid = sanitizeId(rawB.id, 'brd');
      const presetKey = Object.prototype.hasOwnProperty.call(BG_PRESETS, rawB.bgPreset) ? rawB.bgPreset : 'soft-grid';
      const rawEls = Array.isArray(rawB.elements) ? rawB.elements : [];
      const els = [];
      const validIds = new Set();
      for (const re of rawEls) {
        if (!re || typeof re !== 'object') continue;
        const eid = sanitizeId(re.id, 'el');
        if (validIds.has(eid)) continue;
        validIds.add(eid);
        const type = ['note','mindmap','image','checklist','clip'].includes(re.type) ? re.type : 'note';
        const font = ['sans','mono','serif','typewriter','hand'].includes(re.font) ? re.font : 'sans';
        const shape = ['box','pill','oval','banner','diamond'].includes(re.shape) ? re.shape : 'box';
        const o = {
          id: eid, type,
          x: Number.isFinite(Number(re.x)) ? Number(re.x) : 0,
          y: Number.isFinite(Number(re.y)) ? Number(re.y) : 0,
          w: clamp(Number(re.w) || 240, 90, 2400),
          h: clamp(Number(re.h) || 140, 60, 2400),
          title: String(re.title || ''),
          font, fontSize: clamp(Number(re.fontSize) || 14, 10, 42), shape,
          bg: sanitizeColor(re.bg, '#1e2432'), fg: sanitizeColor(re.fg, '#eaf0fb'),
          z: clamp(Number(re.z) || 1, 1, 100000), locked: !!re.locked, mt: sanitizeMt(re.mt)
        };
        if (re.body !== undefined) o.body = String(re.body);
        if (type === 'image' && re.src && isSafeImgSrc(re.src)) o.src = String(re.src).trim();
        if (re.url && isSafeLinkUrl(re.url)) o.url = String(re.url).trim();
        if (Array.isArray(re.items)) {
          o.items = re.items.slice(0, 200).map((it) => ({
            text: String(it && it.text !== undefined ? it.text : ''),
            done: !!(it && it.done)
          }));
        }
        els.push(o);
      }
      const rawLinks = Array.isArray(rawB.links) ? rawB.links : [];
      const links = [];
      for (const rl of rawLinks) {
        if (!rl || typeof rl !== 'object') continue;
        const from = sanitizeId(rl.from, '');
        const to = sanitizeId(rl.to, '');
        if (!validIds.has(from) || !validIds.has(to) || from === to) continue;
        links.push({
          id: sanitizeId(rl.id, 'lk'),
          from, to,
          style: ['string','mindmap','arrow','dashed'].includes(rl.style) ? rl.style : 'string',
          color: sanitizeColor(rl.color, '#d63638'),
          label: String(rl.label || ''),
          mt: sanitizeMt(rl.mt)
        });
      }
      boards.push({
        id: bid,
        name: String(rawB.name || 'Untitled board').slice(0, 120),
        bgPreset: presetKey,
        bgColor: sanitizeColor(rawB.bgColor, BG_PRESETS[presetKey].bg),
        bgPattern: ['grid','dots','none'].includes(rawB.bgPattern) ? rawB.bgPattern : BG_PRESETS[presetKey].pattern,
        gridOpacity: clamp(Number(rawB.gridOpacity ?? BG_PRESETS[presetKey].opacity), 0, 25),
        snapGrid: !!rawB.snapGrid,
        defaultFont: ['sans','mono','serif','typewriter','hand'].includes(rawB.defaultFont) ? rawB.defaultFont : 'sans',
        mt: sanitizeMt(rawB.mt),
        elements: els,
        links
      });
    }
    if (!boards.length) return null;
    const act = boards.some((b) => b.id === parsed.activeBoardId) ? parsed.activeBoardId : boards[0].id;
    return { activeBoardId: act, boards, rev: sanitizeMt(parsed.rev), tomb: sanitizeTomb(parsed.tomb) };
  }

  function flushNativeSync() {
    if (nativeSyncTimer) {
      clearTimeout(nativeSyncTimer);
      nativeSyncTimer = null;
    }
    if (pendingSyncRaw && hasNativeBridge && !isStandaloneExport) {
      const payload = pendingSyncRaw;
      pendingSyncRaw = null;
      postNative('notes_sync:' + payload);
      // baseRev is NOT raised here: it only follows what the host reports (horeyeusNotesAdopt), so a save made on a
      // stale revision always goes through the host's merge.
    }
  }
  window.addEventListener('pagehide', flushNativeSync);
  window.addEventListener('beforeunload', flushNativeSync);

  function persist() {
    try {
      stampStore();
      pruneTombs();
      const compact = {
        activeBoardId: store.activeBoardId,
        rev: baseRev,
        tomb: tomb,
        boards: store.boards.map(serializeBoardSparse)
      };
      const raw = JSON.stringify(compact);
      try { localStorage.setItem(STORAGE_KEY, raw); } catch (_) {}
      if (hasNativeBridge && !isStandaloneExport) {
        pendingSyncRaw = raw;
        clearTimeout(nativeSyncTimer);
        nativeSyncTimer = setTimeout(flushNativeSync, 180);
      }
      const bytes = new Blob([JSON.stringify(serializeBoardSparse(board()))]).size;
      document.getElementById('sparse-kb').textContent = bytes > 1024 ? (bytes / 1024).toFixed(1) + ' KB' : bytes + ' B';
    } catch (_) {}
  }

  function pushUndo() {
    undoStack.push(JSON.stringify(serializeBoardSparse(board())));
    if (undoStack.length > 40) undoStack.shift();
    redoStack = [];
  }

  function applySnapshot(jsonStr) {
    const parsed = JSON.parse(jsonStr);
    const clean = sanitizeStore({ activeBoardId: parsed.id, boards: [parsed] });
    if (!clean || !clean.boards.length) return;
    const idx = store.boards.findIndex((x) => x.id === board().id);
    if (idx >= 0) store.boards[idx] = clean.boards[0];
    selectedIds.clear();
    selectedLinkId = null;
    persist();
    renderAll();
  }

  function loadInitial() {
    // 1. Check embedded standalone exported HTML bootstrap
    try {
      const bootEl = document.getElementById('horeyeus-notes-bootstrap');
      if (bootEl && bootEl.textContent && bootEl.textContent.trim() !== 'null') {
        const b = JSON.parse(bootEl.textContent);
        const clean = sanitizeStore({ activeBoardId: b && b.id, boards: [b] });
        if (clean) {
          isStandaloneExport = true;
          store = clean;
          return;
        }
      }
    } catch (_) {}

    // 2. Check native PEROW disk-persisted multi-board store (survives auto-delete cache!)
    try {
      const stEl = document.getElementById('horeyeus-notes-store');
      if (stEl && stEl.textContent && stEl.textContent.trim() !== 'null') {
        const clean = sanitizeStore(JSON.parse(stEl.textContent));
        if (clean) {
          store = clean;
          baseRev = clean.rev; tomb = clean.tomb;
          return;
        }
      }
    } catch (_) {}

    // 3. Load from localStorage (standalone browser fallback)
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      if (raw) {
        const clean = sanitizeStore(JSON.parse(raw));
        if (clean) {
          store = clean;
          tomb = clean.tomb; // baseRev stays 0: the next save is merged with whatever the file holds
          return;
        }
      }
    } catch (_) {}

    const starter = createStarterBoard(true);
    store = { activeBoardId: starter.id, boards: [starter] };
  }

  function handleUrlClip() {
    try {
      let clip = null;
      const clipEl = document.getElementById('horeyeus-notes-clip');
      if (clipEl && clipEl.textContent && clipEl.textContent.trim() !== 'null') {
        clip = JSON.parse(clipEl.textContent);
      }
      if (!clip) {
        const q = new URLSearchParams(location.search);
        const clipRaw = q.get('clip');
        if (clipRaw) {
          try { clip = JSON.parse(clipRaw); } catch (_) { clip = JSON.parse(decodeURIComponent(clipRaw)); }
        }
      }
      if (!clip || typeof clip !== 'object') return;
      const b = board();
      const offset = (b.elements.length % 7) * 28;
      const el = {
        id: uid('el'), type: 'clip',
        x: -130 + offset, y: -80 + offset, w: 280, h: 155,
        title: clip.title || 'Web clip',
        body: clip.body || '',
        url: clip.url || '',
        font: b.defaultFont || 'sans', fontSize: 13, shape: 'banner',
        bg: NOTE_BG, fg: NOTE_FG, z: ++maxZ, locked: false
      };
      b.elements.push(el);
      selectedIds = new Set([el.id]);
      persist();
      toast('Page added to this board.');
    } catch (_) {}
  }

  function screenToWorld(sx, sy) {
    const r = stageWrap.getBoundingClientRect();
    return {
      x: (sx - r.left - r.width / 2 - cam.x) / cam.zoom,
      y: (sy - r.top - r.height / 2 - cam.y) / cam.zoom
    };
  }

  function worldToScreen(wx, wy) {
    const r = stageWrap.getBoundingClientRect();
    return {
      x: wx * cam.zoom + r.width / 2 + cam.x,
      y: wy * cam.zoom + r.height / 2 + cam.y
    };
  }

  function updateWorldTransform() {
    const r = stageWrap.getBoundingClientRect();
    const tx = r.width / 2 + cam.x;
    const ty = r.height / 2 + cam.y;
    worldEl.style.transform = `translate(${tx}px, ${ty}px) scale(${cam.zoom})`;
    document.getElementById('zoom-lbl').textContent = Math.round(cam.zoom * 100) + '%';
    drawBackground();
    drawMinimap();
  }

  function drawBackground() {
    const b = board();
    const dpr = window.devicePixelRatio || 1;
    const w = stageWrap.clientWidth || 800;
    const h = stageWrap.clientHeight || 600;
    if (bgCanvas.width !== Math.round(w * dpr) || bgCanvas.height !== Math.round(h * dpr)) {
      bgCanvas.width = Math.round(w * dpr);
      bgCanvas.height = Math.round(h * dpr);
    }
    const ctx = bgCanvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    const preset = BG_PRESETS[b.bgPreset] || BG_PRESETS['soft-grid'];
    const bgColor = boardBg(b);
    ctx.fillStyle = bgColor;
    ctx.fillRect(0, 0, w, h);

    // Grain for the corkboard background
    if (preset.cork) {
      ctx.fillStyle = 'rgba(255, 224, 178, 0.035)';
      const step = 48 * cam.zoom;
      const ox = ((w / 2 + cam.x) % step + step) % step;
      const oy = ((h / 2 + cam.y) % step + step) % step;
      for (let gx = ox - step; gx < w + step; gx += step) {
        for (let gy = oy - step; gy < h + step; gy += step) {
          ctx.fillRect(gx + 6, gy + 11, 3, 2);
          ctx.fillRect(gx + 27, gy + 31, 2, 3);
        }
      }
    }

    const pattern = b.bgPattern || preset.pattern;
    const op = clamp(Number(b.gridOpacity ?? preset.opacity), 0, 25) / 100;
    if (pattern !== 'none' && op > 0.001) {
      let cell = 40 * cam.zoom;
      while (cell < 18) cell *= 2;
      while (cell > 110) cell /= 2;
      const cx = w / 2 + cam.x;
      const cy = h / 2 + cam.y;
      const startX = ((cx % cell) + cell) % cell;
      const startY = ((cy % cell) + cell) % cell;
      const rgb = preset.gridRgb || '190,208,240';

      if (pattern === 'grid') {
        ctx.strokeStyle = `rgba(${rgb}, ${op.toFixed(3)})`;
        ctx.lineWidth = 1;
        ctx.beginPath();
        for (let x = startX; x < w; x += cell) {
          ctx.moveTo(Math.round(x) + 0.5, 0); ctx.lineTo(Math.round(x) + 0.5, h);
        }
        for (let y = startY; y < h; y += cell) {
          ctx.moveTo(0, Math.round(y) + 0.5); ctx.lineTo(w, Math.round(y) + 0.5);
        }
        ctx.stroke();

        // Subtle origin crosshair at (0,0)
        ctx.strokeStyle = `rgba(${rgb}, ${Math.min(0.24, op * 2.2).toFixed(3)})`;
        ctx.beginPath();
        ctx.moveTo(cx, 0); ctx.lineTo(cx, h);
        ctx.moveTo(0, cy); ctx.lineTo(w, cy);
        ctx.stroke();
      } else if (pattern === 'dots') {
        ctx.fillStyle = `rgba(${rgb}, ${Math.min(0.32, op * 1.6).toFixed(3)})`;
        for (let x = startX; x < w; x += cell) {
          for (let y = startY; y < h; y += cell) {
            ctx.fillRect(x - 1, y - 1, 2, 2);
          }
        }
      }
    }
  }
)N4";

    // ==================== SCRIPT: SAFE SAVES (revisions, merge, other tabs) ====================
    // A tab only ever holds a copy of the notes. Every board, card and line carries mt (time of its last change), deletions
    // are remembered in tomb, and the whole document carries rev. mergeNotesStores() joins two copies without losing
    // anything either copy has; the same rule runs on the host (notes_merge_stores in src/ai_notes_board.hpp).
    out << R"N9(
  const TOMB_MAX_AGE_MS = 180 * 24 * 3600 * 1000, TOMB_MAX = 5000;
  const stampSigs = new Map();
  let lastStamp = 0;
  function hashStr(s) { // cyrb53: a change of an image or text must change the signature without keeping a copy of it
    let h1 = 0xdeadbeef, h2 = 0x41c6ce57;
    for (let i = 0; i < s.length; i++) { const ch = s.charCodeAt(i); h1 = Math.imul(h1 ^ ch, 2654435761); h2 = Math.imul(h2 ^ ch, 1597334677); }
    h1 = Math.imul(h1 ^ (h1 >>> 16), 2246822507) ^ Math.imul(h2 ^ (h2 >>> 13), 3266489909);
    h2 = Math.imul(h2 ^ (h2 >>> 16), 2246822507) ^ Math.imul(h1 ^ (h1 >>> 13), 3266489909);
    return (4294967296 * (2097151 & h2) + (h1 >>> 0)).toString(36) + ':' + s.length;
  }
  // Records what changed since the last call: changed or new items get mt = now, items that vanished become tombstones.
  // prime = true only learns the current state (after loading or adopting), it changes nothing.
  function stampStore(prime) {
    const now = Math.max(Date.now(), lastStamp + 1);
    const seen = new Set();
    let used = false;
    const visit = (o, sigObj) => {
      seen.add(o.id);
      const sig = hashStr(JSON.stringify(sigObj));
      const prev = stampSigs.get(o.id);
      if (prev !== sig) {
        if (!prime) { o.mt = now; used = true; if (prev === undefined) delete tomb[o.id]; }
        stampSigs.set(o.id, sig);
      }
    };
    for (const b of store.boards) {
      visit(b, serBoardMeta(b));
      for (const e of b.elements) visit(e, serEl(e));
      for (const l of b.links) visit(l, serLink(l));
    }
    for (const id of Array.from(stampSigs.keys())) {
      if (seen.has(id)) continue;
      stampSigs.delete(id);
      if (!prime) { tomb[id] = now; used = true; }
    }
    if (used) lastStamp = now;
  }
  function pruneTombs() {
    const cutoff = Date.now() - TOMB_MAX_AGE_MS;
    const ids = Object.keys(tomb);
    for (const k of ids) if (tomb[k] < cutoff) delete tomb[k];
    const left = Object.keys(tomb);
    if (left.length > TOMB_MAX) {
      left.sort((x, y) => tomb[x] - tomb[y]);
      for (let i = 0; i < left.length - TOMB_MAX; i++) delete tomb[left[i]];
    }
  }

  // Pure merge of two store documents { activeBoardId, rev, tomb, boards }. a = this tab, b = the stored copy.
  // - a board/card/line that exists in only one copy is kept
  // - in both: the newer mt wins (a tie keeps a)
  // - a tombstone removes the item unless it changed after the deletion
  // - a board goes only when its tombstone is newer than the board and everything on it; the last board never goes
  function mergeNotesStores(a, b, nowMs) {
    const mt = (o) => (o && Number(o.mt)) || 0;
    const tm = Object.create(null);
    for (const src of [b && b.tomb, a && a.tomb]) {
      if (!src) continue;
      for (const k of Object.keys(src)) { const t = Number(src[k]) || 0; if (t > 0 && !(tm[k] >= t)) tm[k] = t; }
    }
    if (nowMs) for (const k of Object.keys(tm)) if (tm[k] < nowMs - TOMB_MAX_AGE_MS) delete tm[k];
    const left = Object.keys(tm);
    if (left.length > TOMB_MAX) { left.sort((x, y) => tm[x] - tm[y]); for (let i = 0; i < left.length - TOMB_MAX; i++) delete tm[left[i]]; }
    const gone = (o) => o.id in tm && tm[o.id] >= mt(o);
    function mergeList(la, lb) {
      const out = [], at = new Map();
      for (const o of (la || [])) { if (!o || at.has(o.id)) continue; at.set(o.id, out.length); out.push(o); }
      for (const o of (lb || [])) {
        if (!o) continue;
        if (at.has(o.id)) { if (mt(o) > mt(out[at.get(o.id)])) out[at.get(o.id)] = o; }
        else { at.set(o.id, out.length); out.push(o); }
      }
      return out.filter((o) => !gone(o));
    }
    const activity = (bd) => Math.max(mt(bd), ...bd.elements.map(mt), ...bd.links.map(mt));
    const order = [], sides = new Map();
    [(a && a.boards) || [], (b && b.boards) || []].forEach((list, i) => {
      for (const bd of list) {
        if (!bd || !bd.id) continue;
        if (!sides.has(bd.id)) { sides.set(bd.id, [null, null]); order.push(bd.id); }
        sides.get(bd.id)[i] = bd;
      }
    });
    const kept = [], dropped = [];
    for (const id of order) {
      const [pa, pb] = sides.get(id);
      const base = pa && pb ? (mt(pb) > mt(pa) ? pb : pa) : (pa || pb);
      const elements = mergeList(pa && pa.elements, pb && pb.elements);
      const have = new Set(elements.map((e) => e.id));
      const links = mergeList(pa && pa.links, pb && pb.links).filter((l) => have.has(l.from) && have.has(l.to));
      const merged = Object.assign({}, base, { elements, links });
      (id in tm && tm[id] >= activity(merged) ? dropped : kept).push(merged);
    }
    if (!kept.length && dropped.length) {
      dropped.sort((x, y) => activity(y) - activity(x));
      delete tm[dropped[0].id];
      kept.push(dropped[0]);
    }
    const has = (id) => kept.some((bd) => bd.id === id);
    const act = a && has(a.activeBoardId) ? a.activeBoardId : (b && has(b.activeBoardId) ? b.activeBoardId : (kept[0] && kept[0].id));
    return { activeBoardId: act, rev: Math.max((a && a.rev) || 0, (b && b.rev) || 0), tomb: tm, boards: kept };
  }
  // Order-independent, so two tabs that list the same items in another order do not keep re-saving each other.
  function docSignature(d) {
    const byId = (x, y) => (x.id < y.id ? -1 : x.id > y.id ? 1 : 0);
    const boards = d.boards.map(serializeBoardSparse).sort(byId);
    boards.forEach((bd) => { bd.elements.sort(byId); bd.links.sort(byId); });
    return JSON.stringify([boards, Object.keys(d.tomb).sort()]);
  }

  // Takes a stored document (from another tab through localStorage, or from the host) into what this tab shows.
  // Returns true when the view changed. quiet = the user is typing in this tab: apply it as soon as they stop.
  let pendingAdopt = null;
  function adoptRemoteStore(raw, fromHost, quiet) {
    if (isStandaloneExport || !store.boards.length) return false;
    let clean = null;
    try { clean = sanitizeStore(typeof raw === 'string' ? JSON.parse(raw) : raw); } catch (_) { return false; }
    if (!clean) return false;
    const ae = document.activeElement;
    if (quiet && ae && (ae.tagName === 'INPUT' || ae.tagName === 'TEXTAREA')) { pendingAdopt = { raw, fromHost }; return false; }
    pendingAdopt = null;
    stampStore();
    const local = { activeBoardId: store.activeBoardId, rev: baseRev, tomb: tomb, boards: store.boards };
    const merged = mergeNotesStores(local, clean, Date.now());
    const changed = docSignature(merged) !== docSignature(local);
    const ahead = docSignature(merged) !== docSignature(clean); // this tab has something the stored copy lacks
    if (fromHost) baseRev = Math.max(baseRev, clean.rev);
    if (changed) {
      store.boards = merged.boards;
      store.activeBoardId = merged.activeBoardId;
      tomb = merged.tomb;
      stampStore(true);
      const ids = new Set();
      store.boards.forEach((bd) => bd.elements.forEach((e) => ids.add(e.id)));
      selectedIds = new Set(Array.from(selectedIds).filter((id) => ids.has(id)));
      undoStack = []; redoStack = []; // a snapshot taken before the merge would bring the old content back
      renderAll();
      toast('Notes updated from another tab.');
    }
    if (ahead) persist();
    return changed;
  }
  window.horeyeusNotesAdopt = (raw) => adoptRemoteStore(raw, true, false);

  // Looks for newer data: the copy another tab left in localStorage, and the file (through the host's reply to a save).
  function refreshFromOutside(quiet) {
    if (isStandaloneExport) return;
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      if (raw) adoptRemoteStore(raw, false, quiet);
    } catch (_) {}
    // Saving the current copy makes the host merge it with the file and answer with the stored document
    // (horeyeusNotesAdopt), so a change the companion or another window wrote to the file shows up here too.
    if (hasNativeBridge) persist();
  }
  window.addEventListener('focus', () => refreshFromOutside(false));
  document.addEventListener('visibilitychange', () => { if (!document.hidden) refreshFromOutside(false); });
  window.addEventListener('pageshow', () => refreshFromOutside(false));
  window.addEventListener('storage', (e) => { if (e.key === STORAGE_KEY && e.newValue) adoptRemoteStore(e.newValue, false, true); });
  document.addEventListener('focusout', () => { if (pendingAdopt) setTimeout(() => { if (pendingAdopt) adoptRemoteStore(pendingAdopt.raw, pendingAdopt.fromHost, true); }, 0); });
)N9";

    // ==================== SCRIPT: MINIMAP AND EDITING ====================
    out << R"N5(
  function drawMinimap() {
    const wrap = document.getElementById('minimap-wrap');
    if (wrap.style.display === 'none') return;
    const b = board();
    const ctx = minimapCanvas.getContext('2d');
    const mw = minimapCanvas.width, mh = minimapCanvas.height;
    ctx.fillStyle = THEME_PANEL;
    ctx.fillRect(0, 0, mw, mh);

    let minX = -400, maxX = 400, minY = -300, maxY = 300;
    b.elements.forEach((e) => {
      minX = Math.min(minX, e.x - 120); maxX = Math.max(maxX, e.x + e.w + 120);
      minY = Math.min(minY, e.y - 120); maxY = Math.max(maxY, e.y + e.h + 120);
    });
    const spanX = Math.max(600, maxX - minX);
    const spanY = Math.max(400, maxY - minY);
    const scale = Math.min((mw - 12) / spanX, (mh - 12) / spanY);
    const ox = mw / 2 - ((minX + maxX) / 2) * scale;
    const oy = mh / 2 - ((minY + maxY) / 2) * scale;

    // Origin cross
    ctx.strokeStyle = THEME_LINE;
    ctx.beginPath(); ctx.moveTo(ox, 0); ctx.lineTo(ox, mh); ctx.moveTo(0, oy); ctx.lineTo(mw, oy); ctx.stroke();

    // Links
    b.links.forEach((l) => {
      const a = b.elements.find((e) => e.id === l.from);
      const c = b.elements.find((e) => e.id === l.to);
      if (!a || !c) return;
      ctx.strokeStyle = l.color || LINE_COLOR;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(ox + (a.x + a.w / 2) * scale, oy + (a.y + a.h / 2) * scale);
      ctx.lineTo(ox + (c.x + c.w / 2) * scale, oy + (c.y + c.h / 2) * scale);
      ctx.stroke();
    });

    // Elements
    b.elements.forEach((e) => {
      ctx.fillStyle = selectedIds.has(e.id) ? THEME_ACCENT : THEME_MUTED;
      ctx.fillRect(ox + e.x * scale, oy + e.y * scale, Math.max(3, e.w * scale), Math.max(3, e.h * scale));
    });

    // Viewport rectangle
    const r = stageWrap.getBoundingClientRect();
    const vx = (-r.width / 2 - cam.x) / cam.zoom;
    const vy = (-r.height / 2 - cam.y) / cam.zoom;
    const vw = r.width / cam.zoom;
    const vh = r.height / cam.zoom;
    ctx.strokeStyle = THEME_ACCENT;
    ctx.lineWidth = 1.2;
    ctx.strokeRect(ox + vx * scale, oy + vy * scale, vw * scale, vh * scale);
    minimapCanvas._map = { ox, oy, scale };
  }

  function anchorOf(el, style) {
    if (style === 'string') return { x: el.x + el.w / 2, y: el.y - 1 };
    return { x: el.x + el.w / 2, y: el.y + el.h / 2 };
  }

  function linkPathData(a, b, style) {
    const p1 = anchorOf(a, style), p2 = anchorOf(b, style);
    const dx = p2.x - p1.x, dy = p2.y - p1.y;
    const dist = Math.hypot(dx, dy);
    if (style === 'string') {
      // Sagging string curve
      const sag = Math.min(115, Math.max(24, dist * 0.16));
      const mx = (p1.x + p2.x) / 2;
      const my = (p1.y + p2.y) / 2 + sag;
      return { d: `M ${p1.x} ${p1.y} Q ${mx} ${my} ${p2.x} ${p2.y}`, lx: mx, ly: (p1.y + p2.y) / 2 + sag * 0.5, p1, p2 };
    }
    if (style === 'mindmap') {
      const c = Math.max(48, Math.abs(dx) * 0.45);
      const sx = dx >= 0 ? 1 : -1;
      return {
        d: `M ${p1.x} ${p1.y} C ${p1.x + c * sx} ${p1.y}, ${p2.x - c * sx} ${p2.y}, ${p2.x} ${p2.y}`,
        lx: (p1.x + p2.x) / 2, ly: (p1.y + p2.y) / 2, p1, p2
      };
    }
    return { d: `M ${p1.x} ${p1.y} L ${p2.x} ${p2.y}`, lx: (p1.x + p2.x) / 2, ly: (p1.y + p2.y) / 2, p1, p2 };
  }

  function renderLinks() {
    const b = board();
    const parts = [];
    b.links.forEach((l) => {
      const a = b.elements.find((e) => e.id === l.from);
      const c = b.elements.find((e) => e.id === l.to);
      if (!a || !c) return;
      const style = l.style || 'string';
      const color = l.color || '#d63638';
      const geo = linkPathData(a, c, style);
      const isSel = l.id === selectedLinkId;
      const dash = style === 'dashed' ? 'stroke-dasharray="7 6"' : '';
      const marker = style === 'arrow' ? 'marker-end="url(#arrowhead)"' : '';
      const shadow = style === 'string' ? `<path d="${geo.d}" fill="none" stroke="rgba(0,0,0,0.45)" stroke-width="${isSel ? 5 : 3.5}" transform="translate(0,3)"></path>` : '';
      parts.push(
        `<g data-link-id="${l.id}">` +
        shadow +
        `<path d="${geo.d}" fill="none" stroke="${color}" stroke-width="${isSel ? 4 : (style === 'string' ? 2.6 : 2.3)}" ${dash} ${marker} stroke-linecap="round"></path>` +
        `<path class="link-hit" d="${geo.d}" data-hit-link="${l.id}"></path>` +
        (l.label
          ? `<rect class="link-label-bg" x="${geo.lx - Math.max(30, l.label.length * 4.2)}" y="${geo.ly - 11}" width="${Math.max(60, l.label.length * 8.4)}" height="22"></rect>` +
            `<text class="link-label-txt" x="${geo.lx}" y="${geo.ly}">${escHtml(l.label)}</text>`
          : '') +
        `</g>`
      );
    });
    linksG.innerHTML = parts.join('');
    linksG.querySelectorAll('[data-hit-link]').forEach((el) => {
      el.addEventListener('pointerdown', (ev) => {
        ev.stopPropagation();
        selectedIds.clear();
        selectedLinkId = el.getAttribute('data-hit-link');
        renderSelectionOnly();
      });
    });
  }

  function createElementDom(el) {
    const div = document.createElement('div');
    div.className = `el-card font-${el.font || 'sans'} shape-${el.shape || 'box'}`;
    if (selectedIds.has(el.id)) div.classList.add('selected');
    if (connectFromId === el.id) div.classList.add('link-source');
    div.dataset.elId = el.id;
    div.style.left = el.x + 'px';
    div.style.top = el.y + 'px';
    div.style.width = el.w + 'px';
    div.style.height = el.h + 'px';
    div.style.background = el.bg || '#1e2432';
    div.style.color = el.fg || '#eaf0fb';
    div.style.fontSize = (el.fontSize || 14) + 'px';
    div.style.zIndex = String(el.z || 1);

    const pin = document.createElement('div');
    pin.className = 'el-pin';
    pin.title = 'Connect to another item';
    pin.addEventListener('pointerdown', (ev) => {
      ev.stopPropagation();
      handlePinClick(el.id);
    });
    div.appendChild(pin);

    const bar = document.createElement('div');
    bar.className = 'el-drag-bar';
    bar.innerHTML = `<span class="el-type-pill">${typeLabel(el.type)}${el.locked ? ', locked' : ''}</span><span class="el-type-pill">(${Math.round(el.x)}, ${Math.round(el.y)})</span>`;
    div.appendChild(bar);

    const titleIn = document.createElement('input');
    titleIn.className = 'el-title-in';
    titleIn.value = el.title || '';
    titleIn.placeholder = el.type === 'mindmap' ? 'Topic' : 'Title';
    titleIn.addEventListener('pointerdown', (e) => e.stopPropagation());
    titleIn.addEventListener('input', () => {
      el.title = titleIn.value;
      persist();
      renderOrganizerList();
    });
    div.appendChild(titleIn);

    if (el.type === 'image') {
      const wrap = document.createElement('div');
      wrap.className = 'el-img-wrap';
      const img = document.createElement('img');
      img.src = el.src || '';
      img.alt = el.title || 'Image';
      wrap.appendChild(img);
      const cap = document.createElement('input');
      cap.className = 'el-title-in';
      cap.style.fontSize = '0.82em';
      cap.style.fontWeight = '400';
      cap.value = el.body || '';
      cap.placeholder = 'Caption';
      cap.addEventListener('pointerdown', (e) => e.stopPropagation());
      cap.addEventListener('input', () => { el.body = cap.value; persist(); });
      wrap.appendChild(cap);
      div.appendChild(wrap);
    } else if (el.type === 'checklist') {
      const list = document.createElement('div');
      list.className = 'el-check-list';
      const renderItems = () => {
        list.innerHTML = '';
        (el.items || []).forEach((it, idx) => {
          const row = document.createElement('div');
          row.className = 'el-check-row' + (it.done ? ' done' : '');
          const cb = document.createElement('input');
          cb.type = 'checkbox'; cb.checked = !!it.done;
          cb.addEventListener('pointerdown', (e) => e.stopPropagation());
          cb.addEventListener('change', () => { it.done = cb.checked; row.classList.toggle('done', it.done); persist(); });
          const txt = document.createElement('input');
          txt.type = 'text'; txt.value = it.text || ''; txt.setAttribute('aria-label', 'Task');
          txt.addEventListener('pointerdown', (e) => e.stopPropagation());
          txt.addEventListener('input', () => { it.text = txt.value; persist(); });
          const rm = document.createElement('button');
          rm.className = 'el-mini'; rm.textContent = '\u00d7'; rm.setAttribute('aria-label', 'Remove task');
          rm.addEventListener('pointerdown', (e) => e.stopPropagation());
          rm.addEventListener('click', () => { pushUndo(); el.items.splice(idx, 1); persist(); renderItems(); });
          row.append(cb, txt, rm);
          list.appendChild(row);
        });
        const addBtn = document.createElement('button');
        addBtn.className = 'el-mini add'; addBtn.textContent = 'Add task';
        addBtn.addEventListener('pointerdown', (e) => e.stopPropagation());
        addBtn.addEventListener('click', () => {
          pushUndo();
          if (!el.items) el.items = [];
          el.items.push({ text: '', done: false });
          persist(); renderItems();
        });
        list.appendChild(addBtn);
      };
      renderItems();
      div.appendChild(list);
    } else {
      const bodyIn = document.createElement('textarea');
      bodyIn.className = 'el-body-in';
      bodyIn.value = el.body || '';
      bodyIn.placeholder = el.type === 'mindmap' ? 'Details' : 'Write a note';
      bodyIn.addEventListener('pointerdown', (e) => e.stopPropagation());
      bodyIn.addEventListener('input', () => { el.body = bodyIn.value; persist(); });
      div.appendChild(bodyIn);
      if (el.type === 'clip' && el.url) {
        const a = document.createElement('a');
        a.className = 'el-clip-link';
        a.href = el.url; a.target = '_blank'; a.rel = 'noopener';
        a.textContent = el.url;
        a.addEventListener('pointerdown', (e) => e.stopPropagation());
        div.appendChild(a);
      }
    }

    const rsz = document.createElement('div');
    rsz.className = 'el-resize';
    rsz.addEventListener('pointerdown', (ev) => {
      ev.stopPropagation();
      if (el.locked) return;
      pushUndo();
      const sx = ev.clientX, sy = ev.clientY, sw = el.w, sh = el.h;
      const onMove = (me) => {
        el.w = Math.max(130, sw + (me.clientX - sx) / cam.zoom);
        el.h = Math.max(66, sh + (me.clientY - sy) / cam.zoom);
        if (board().snapGrid) { el.w = Math.round(el.w / 20) * 20; el.h = Math.round(el.h / 20) * 20; }
        div.style.width = el.w + 'px'; div.style.height = el.h + 'px';
        renderLinks(); drawMinimap();
      };
      const onUp = () => {
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
        persist();
      };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    });
    div.appendChild(rsz);

    // Select & Drag element (supports multi-select group drag!)
    div.addEventListener('pointerdown', (ev) => {
      if (ev.button !== 0) return;
      ev.stopPropagation();
      if (connectMode) {
        handlePinClick(el.id);
        return;
      }
      selectedLinkId = null;
      if (ev.shiftKey) {
        if (selectedIds.has(el.id)) selectedIds.delete(el.id);
        else selectedIds.add(el.id);
      } else if (!selectedIds.has(el.id)) {
        selectedIds = new Set([el.id]);
      }
      el.z = ++maxZ;
      div.style.zIndex = String(el.z);
      renderSelectionOnly();

      const dragList = board().elements.filter((x) => selectedIds.has(x.id) && !x.locked);
      if (!dragList.length) return;
      const sx = ev.clientX, sy = ev.clientY;
      const starts = dragList.map((x) => ({ el: x, x0: x.x, y0: x.y, dom: nodesLayer.querySelector(`[data-el-id="${x.id}"]`) }));
      let moved = false;

      const onMove = (me) => {
        const dx = (me.clientX - sx) / cam.zoom;
        const dy = (me.clientY - sy) / cam.zoom;
        if (!moved && (Math.abs(dx) > 2 || Math.abs(dy) > 2)) { pushUndo(); moved = true; }
        if (!moved) return;
        starts.forEach((s) => {
          let nx = s.x0 + dx, ny = s.y0 + dy;
          if (board().snapGrid) { nx = Math.round(nx / 20) * 20; ny = Math.round(ny / 20) * 20; }
          s.el.x = nx; s.el.y = ny;
          if (s.dom) {
            s.dom.style.left = nx + 'px'; s.dom.style.top = ny + 'px';
            const pills = s.dom.querySelectorAll('.el-drag-bar .el-type-pill');
            if (pills[1]) pills[1].textContent = `(${Math.round(nx)}, ${Math.round(ny)})`;
          }
        });
        renderLinks(); drawMinimap();
      };
      const onUp = () => {
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
        if (moved) { persist(); renderOrganizerList(); }
      };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    });

    return div;
  }
)N5";

    // ==================== SCRIPT: CONNECTIONS AND IMAGES ====================
    out << R"N6(
  function handlePinClick(elId) {
    if (!connectFromId) {
      connectFromId = elId;
      toast('Now click the item to connect to.');
      renderSelectionOnly();
      return;
    }
    if (connectFromId === elId) {
      connectFromId = null;
      renderSelectionOnly();
      return;
    }
    const b = board();
    pushUndo();
    const defStyleEl = document.getElementById('default-link-style');
    const style = (defStyleEl && defStyleEl.value) ? defStyleEl.value : 'mindmap';
    const defColor = style === 'string' ? '#d63638' : LINE_COLOR;
    const lk = { id: uid('lk'), from: connectFromId, to: elId, style, color: defColor, label: '' };
    b.links.push(lk);
    connectFromId = null;
    selectedIds.clear();
    selectedLinkId = lk.id;
    persist();
    renderLinks();
    renderSelectionOnly();
    drawMinimap();
    toast('Connected.');
  }

  function renderNodes() {
    const b = board();
    nodesLayer.innerHTML = '';
    b.elements.forEach((el) => {
      if ((el.z || 1) > maxZ) maxZ = el.z || 1;
      nodesLayer.appendChild(createElementDom(el));
    });
    document.getElementById('stage-empty').hidden = b.elements.length > 0;
  }

  function renderOrganizerList() {
    const b = board();
    const q = (document.getElementById('el-search-in').value || '').trim().toLowerCase();
    const listEl = document.getElementById('el-list');
    document.getElementById('el-count').textContent = b.elements.length === 1 ? '1 item' : b.elements.length + ' items';
    const filtered = b.elements.filter((e) =>
      !q || (e.title || '').toLowerCase().includes(q) || (e.body || '').toLowerCase().includes(q) || (e.type || '').includes(q)
    );
    listEl.innerHTML = filtered.map((e) => {
      const sel = selectedIds.has(e.id) ? ' selected' : '';
      return `<div class="el-row${sel}" data-nav-el="${e.id}">
        <div class="el-row-main">
          <div class="el-row-title">${escHtml(e.title || ('Untitled ' + typeLabel(e.type).toLowerCase()))}</div>
          <div class="el-row-meta">${escHtml(typeLabel(e.type))}</div>
        </div>
        <div class="el-row-acts">
          <button type="button" data-ord-up="${e.id}" title="Move up" aria-label="Move up">&uarr;</button>
          <button type="button" data-ord-dn="${e.id}" title="Move down" aria-label="Move down">&darr;</button>
        </div>
      </div>`;
    }).join('') || `<div class="list-empty">${q ? 'Nothing matches.' : 'No items yet.'}</div>`;

    listEl.querySelectorAll('[data-nav-el]').forEach((row) => {
      row.addEventListener('click', (ev) => {
        if (ev.target.tagName === 'BUTTON') return;
        const id = row.getAttribute('data-nav-el');
        const el = b.elements.find((x) => x.id === id);
        if (!el) return;
        selectedLinkId = null;
        selectedIds = new Set([el.id]);
        cam.x = -(el.x + el.w / 2) * cam.zoom;
        cam.y = -(el.y + el.h / 2) * cam.zoom;
        updateWorldTransform();
        renderSelectionOnly();
      });
    });
    listEl.querySelectorAll('[data-ord-up]').forEach((btn) => {
      btn.addEventListener('click', (ev) => {
        ev.stopPropagation();
        const id = btn.getAttribute('data-ord-up');
        const i = b.elements.findIndex((x) => x.id === id);
        if (i > 0) { pushUndo(); [b.elements[i - 1], b.elements[i]] = [b.elements[i], b.elements[i - 1]]; persist(); renderOrganizerList(); }
      });
    });
    listEl.querySelectorAll('[data-ord-dn]').forEach((btn) => {
      btn.addEventListener('click', (ev) => {
        ev.stopPropagation();
        const id = btn.getAttribute('data-ord-dn');
        const i = b.elements.findIndex((x) => x.id === id);
        if (i >= 0 && i < b.elements.length - 1) { pushUndo(); [b.elements[i + 1], b.elements[i]] = [b.elements[i], b.elements[i + 1]]; persist(); renderOrganizerList(); }
      });
    });
  }

  function renderInspector() {
    const b = board();
    const empty = document.getElementById('insp-empty');
    const elPane = document.getElementById('insp-el');
    const lkPane = document.getElementById('insp-link');
    const badge = document.getElementById('insp-badge');

    if (selectedLinkId) {
      const lk = b.links.find((x) => x.id === selectedLinkId);
      if (lk) {
        empty.style.display = 'none'; elPane.style.display = 'none'; lkPane.style.display = 'block';
        badge.textContent = 'Line';
        document.getElementById('link-style-in').value = lk.style || 'string';
        document.getElementById('link-label-in').value = lk.label || '';
        const sw = document.getElementById('link-swatches');
        sw.innerHTML = LINK_COLORS.map((c, i) => `<button type="button" class="swatch ${lk.color === c ? 'active' : ''}" style="background:${c}" title="${LINK_NAMES[i]}" aria-label="${LINK_NAMES[i]}" data-lk-col="${c}"></button>`).join('');
        sw.querySelectorAll('[data-lk-col]').forEach((s) => s.addEventListener('click', () => {
          pushUndo(); lk.color = s.getAttribute('data-lk-col'); persist(); renderLinks(); renderInspector(); drawMinimap();
        }));
        return;
      }
    }

    const selList = b.elements.filter((x) => selectedIds.has(x.id));
    if (selList.length > 0) {
      const el = selList[0];
      empty.style.display = 'none'; lkPane.style.display = 'none'; elPane.style.display = 'block';
      badge.textContent = selList.length > 1 ? `${selList.length} selected` : typeLabel(el.type);
      document.getElementById('el-font-in').value = el.font || 'sans';
      document.getElementById('el-fsize-in').value = el.fontSize || 14;
      document.getElementById('el-fsize-val').textContent = String(el.fontSize || 14);
      document.getElementById('el-shape-in').value = el.shape || 'box';
      document.getElementById('btn-lock-el').textContent = el.locked ? 'Unlock' : 'Lock';
      const sw = document.getElementById('el-swatches');
      sw.innerHTML = CARD_SWATCHES.map((c, idx) =>
        `<button type="button" class="swatch ${el.bg === c.bg ? 'active' : ''}" style="background:${c.bg}" title="${c.name}" aria-label="${c.name}" data-el-sw="${idx}"></button>`
      ).join('');
      sw.querySelectorAll('[data-el-sw]').forEach((s) => s.addEventListener('click', () => {
        const c = CARD_SWATCHES[Number(s.getAttribute('data-el-sw'))];
        pushUndo();
        selList.forEach((item) => { item.bg = c.bg; item.fg = c.fg; });
        persist(); renderNodes(); renderInspector();
      }));
      return;
    }

    empty.style.display = 'block'; elPane.style.display = 'none'; lkPane.style.display = 'none';
    badge.textContent = 'None';
  }

  function renderSelectionOnly() {
    nodesLayer.querySelectorAll('.el-card').forEach((n) => {
      const id = n.dataset.elId;
      n.classList.toggle('selected', selectedIds.has(id));
      n.classList.toggle('link-source', connectFromId === id);
    });
    renderLinks();
    renderInspector();
    renderOrganizerList();
    drawMinimap();
  }

  function renderBoardsUi() {
    const b = board();
    const sel = document.getElementById('board-select');
    sel.innerHTML = '';
    store.boards.forEach((x) => {
      const opt = document.createElement('option');
      opt.value = x.id;
      opt.textContent = x.name || 'Untitled board';
      opt.selected = (x.id === b.id);
      sel.appendChild(opt);
    });
    if (document.activeElement !== document.getElementById('board-name-in')) document.getElementById('board-name-in').value = b.name || '';
    document.getElementById('bg-preset').value = b.bgPreset || 'soft-grid';
    document.getElementById('bg-color-in').value = b.bgColor || '#14171f';
    document.getElementById('bg-pattern-in').value = b.bgPattern || 'grid';
    document.getElementById('grid-op-in').value = b.gridOpacity ?? 7;
    document.getElementById('grid-op-val').textContent = (b.gridOpacity ?? 7) + '%';
    document.getElementById('snap-grid-in').checked = !!b.snapGrid;
  }

  function renderAll() {
    renderBoardsUi();
    renderNodes();
    renderLinks();
    renderInspector();
    renderOrganizerList();
    updateWorldTransform();
  }

  function addElement(type, extra = {}) {
    const b = board();
    pushUndo();
    const r = stageWrap.getBoundingClientRect();
    const center = screenToWorld(r.left + r.width / 2, r.top + r.height / 2);
    const jitter = ((b.elements.length * 29) % 120) - 60;
    const defaults = {
      note:      { w: 240, h: 155, title: '', body: '', shape: 'box', bg: NOTE_BG, fg: NOTE_FG },
      mindmap:   { w: 220, h: 86,  title: 'New topic', body: '', shape: 'pill', bg: TOPIC_BG, fg: TOPIC_FG },
      image:     { w: 270, h: 220, title: 'Image', body: '', shape: 'box', bg: NOTE_BG, fg: NOTE_FG },
      checklist: { w: 235, h: 165, title: 'Checklist', items: [{ text: '', done: false }], shape: 'box', bg: NOTE_BG, fg: NOTE_FG },
      clip:      { w: 275, h: 145, title: 'Web clip', body: '', url: 'https://', shape: 'banner', bg: NOTE_BG, fg: NOTE_FG }
    }[type] || { w: 230, h: 140, title: '', body: '', shape: 'box', bg: NOTE_BG, fg: NOTE_FG };

    const el = Object.assign({
      id: uid('el'), type,
      x: round1(center.x - defaults.w / 2 + jitter),
      y: round1(center.y - defaults.h / 2 + jitter),
      font: b.defaultFont || 'sans', fontSize: 14, z: ++maxZ, locked: false
    }, defaults, extra);

    b.elements.push(el);
    selectedLinkId = null;
    selectedIds = new Set([el.id]);
    persist();
    renderAll();
    return el;
  }

  function addChildBranch() {
    const b = board();
    const parent = b.elements.find((x) => selectedIds.has(x.id));
    if (!parent) { toast('Select an item first.'); return; }
    const existingChildren = b.links.filter((l) => l.from === parent.id).length;
    const angle = (-0.65 + existingChildren * 0.45);
    const nx = round1(parent.x + parent.w + 95);
    const ny = round1(parent.y + Math.sin(angle) * 165 + existingChildren * 36);
    const child = addElement('mindmap', {
      x: nx, y: ny, title: 'New topic',
      shape: parent.shape === 'box' ? 'pill' : parent.shape,
      bg: parent.bg, fg: parent.fg, font: parent.font
    });
    b.links.push({ id: uid('lk'), from: parent.id, to: child.id, style: 'mindmap', color: LINE_COLOR, label: '' });
    persist(); renderLinks(); drawMinimap();
  }

  function tidyTree() {
    const b = board();
    const root = b.elements.find((x) => selectedIds.has(x.id)) || b.elements[0];
    if (!root) return;
    pushUndo();
    const visited = new Set([root.id]);
    const queue = [{ id: root.id, depth: 0 }];
    const byDepth = new Map();
    while (queue.length) {
      const cur = queue.shift();
      if (!byDepth.has(cur.depth)) byDepth.set(cur.depth, []);
      byDepth.get(cur.depth).push(cur.id);
      b.links.forEach((l) => {
        const nxt = l.from === cur.id ? l.to : (l.to === cur.id ? l.from : null);
        if (nxt && !visited.has(nxt)) { visited.add(nxt); queue.push({ id: nxt, depth: cur.depth + 1 }); }
      });
    }
    byDepth.forEach((ids, depth) => {
      if (depth === 0) return;
      const totalH = (ids.length - 1) * 145;
      ids.forEach((id, idx) => {
        const el = b.elements.find((x) => x.id === id);
        if (!el || el.locked) return;
        el.x = round1(root.x + depth * 310);
        el.y = round1(root.y - totalH / 2 + idx * 145);
      });
    });
    persist(); renderAll(); toast('Branches tidied.');
  }
)N6";

    // ==================== SCRIPT: STAGE, MENU, EXPORT AND IMPORT ====================
    out << R"N7(
  function compressAndAddImage(file, dropWorldPos) {
    if (!file || !file.type.startsWith('image/')) return;
    const reader = new FileReader();
    reader.onload = () => {
      const img = new Image();
      img.onload = () => {
        const maxSide = 1280;
        let w = img.width, h = img.height;
        if (w > maxSide || h > maxSide) {
          const s = maxSide / Math.max(w, h);
          w = Math.round(w * s); h = Math.round(h * s);
        }
        const cv = document.createElement('canvas');
        cv.width = w; cv.height = h;
        cv.getContext('2d').drawImage(img, 0, 0, w, h);
        const dataUrl = cv.toDataURL('image/jpeg', 0.84);
        const aspect = w / Math.max(1, h);
        const cardW = clamp(Math.round(280), 180, 360);
        const cardH = clamp(Math.round(cardW / aspect + 74), 160, 360);
        const extra = { src: dataUrl, title: (file.name || 'Imported Image').replace(/\.[^.]+$/, ''), w: cardW, h: cardH };
        if (dropWorldPos) { extra.x = round1(dropWorldPos.x - cardW / 2); extra.y = round1(dropWorldPos.y - cardH / 2); }
        addElement('image', extra);
        toast('Image added.');
      };
      img.src = reader.result;
    };
    reader.readAsDataURL(file);
  }

  function fitAll() {
    const b = board();
    if (!b.elements.length) { cam = { x: 0, y: 0, zoom: 1 }; updateWorldTransform(); return; }
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    b.elements.forEach((e) => {
      minX = Math.min(minX, e.x); minY = Math.min(minY, e.y);
      maxX = Math.max(maxX, e.x + e.w); maxY = Math.max(maxY, e.y + e.h);
    });
    const r = stageWrap.getBoundingClientRect();
    const bw = Math.max(200, maxX - minX + 120);
    const bh = Math.max(160, maxY - minY + 120);
    cam.zoom = clamp(Math.min(r.width / bw, r.height / bh), 0.2, 1);
    cam.x = -((minX + maxX) / 2) * cam.zoom;
    cam.y = -((minY + maxY) / 2) * cam.zoom;
    updateWorldTransform();
  }

  function triggerDownload(blob, filename) {
    if (hasNativeBridge) {
      const isBinary = blob.type && blob.type.indexOf('image/png') === 0;
      const reader = new FileReader();
      reader.onload = () => {
        try {
          if (isBinary) {
            const res = String(reader.result || '');
            const comma = res.indexOf(',');
            const b64 = comma >= 0 ? res.slice(comma + 1) : res;
            postNative('notes_save:base64:' + filename + '\n' + b64);
          } else {
            postNative('notes_save:utf8:' + filename + '\n' + String(reader.result || ''));
          }
        } catch (_) {}
      };
      if (isBinary) reader.readAsDataURL(blob);
      else reader.readAsText(blob);
      return;
    }
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url; a.download = filename;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
  }

  function safeSlug(s) { return String(s || 'horeyeus-notes').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'horeyeus-notes'; }

  function safeJsonForHtml(obj) {
    return JSON.stringify(obj).replace(/</g, '\\u003c').replace(/>/g, '\\u003e').replace(/&/g, '\\u0026').replace(/\u2028/g, '\\u2028').replace(/\u2029/g, '\\u2029');
  }

  // Download 100% self-contained offline interactive .html note page (embeds ONLY sparse JSON)
  function downloadStandaloneHtml() {
    const b = serializeBoardSparse(board());
    const clone = document.documentElement.cloneNode(true);
    const boot = clone.querySelector('#horeyeus-notes-bootstrap');
    if (boot) boot.textContent = safeJsonForHtml(b);
    const st = clone.querySelector('#horeyeus-notes-store'); if (st) st.textContent = 'null';
    const cl = clone.querySelector('#horeyeus-notes-clip'); if (cl) cl.textContent = 'null';
    const tk = clone.querySelector('#horeyeus-notes-token'); if (tk) tk.textContent = 'null';
    // Clear live DOM children inside dynamic containers so exported HTML stays lean
    const nl = clone.querySelector('#nodes-layer'); if (nl) nl.innerHTML = '';
    const lg = clone.querySelector('#links-g'); if (lg) lg.innerHTML = '';
    const elL = clone.querySelector('#el-list'); if (elL) elL.innerHTML = '';
    const htmlStr = '<!doctype html>\n' + clone.outerHTML;
    triggerDownload(new Blob([htmlStr], { type: 'text/html;charset=utf-8' }), safeSlug(b.name) + '.html');
    toast('Saved as a web page.');
  }

  function exportMarkdownOutline() {
    const b = board();
    const lines = ['# ' + (b.name || 'Notes'), ''];
    b.elements.forEach((e) => {
      lines.push(`## ${e.title || typeLabel(e.type)}`);
      if (e.type === 'checklist' && Array.isArray(e.items)) {
        e.items.forEach((it) => lines.push(`- [${it.done ? 'x' : ' '}] ${it.text || ''}`));
      } else if (e.body) {
        lines.push(e.body);
      }
      if (e.url) lines.push(`- Source: ${e.url}`);
      lines.push('');
    });
    if (b.links.length) {
      lines.push('## Connections');
      b.links.forEach((l) => {
        const a = b.elements.find((x) => x.id === l.from);
        const c = b.elements.find((x) => x.id === l.to);
        if (a && c) lines.push(`- **${a.title || a.id}** --(${l.label || l.style || 'string'})--> **${c.title || c.id}**`);
      });
    }
    triggerDownload(new Blob([lines.join('\n')], { type: 'text/markdown;charset=utf-8' }), safeSlug(b.name) + '.md');
    toast('Outline saved.');
  }

  function buildTightSvg() {
    const b = board();
    if (!b.elements.length) return null;
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    b.elements.forEach((e) => {
      minX = Math.min(minX, e.x - 40); minY = Math.min(minY, e.y - 40);
      maxX = Math.max(maxX, e.x + e.w + 40); maxY = Math.max(maxY, e.y + e.h + 40);
    });
    const vw = Math.round(maxX - minX), vh = Math.round(maxY - minY);
    let body = `<rect x="${minX}" y="${minY}" width="${vw}" height="${vh}" fill="${escHtml(boardBg(b))}"/>`;
    b.links.forEach((l) => {
      const a = b.elements.find((e) => e.id === l.from), c = b.elements.find((e) => e.id === l.to);
      if (!a || !c) return;
      const geo = linkPathData(a, c, l.style || 'string');
      const dash = l.style === 'dashed' ? 'stroke-dasharray="7 6"' : '';
      body += `<path d="${geo.d}" fill="none" stroke="${escHtml(l.color || LINE_COLOR)}" stroke-width="2.6" ${dash}/>`;
      if (l.label) body += `<text x="${geo.lx}" y="${geo.ly - 4}" fill="${escHtml(THEME_MUTED)}" font-size="11" font-family="sans-serif" text-anchor="middle">${escHtml(l.label)}</text>`;
    });
    b.elements.forEach((e) => {
      const rx = e.shape === 'pill' ? 32 : (e.shape === 'oval' ? e.w / 2 : 12);
      body += `<rect x="${e.x}" y="${e.y}" width="${e.w}" height="${e.h}" rx="${rx}" fill="${escHtml(e.bg || '#1e2432')}" stroke="rgba(255,255,255,0.22)"/>`;
      body += `<text x="${e.x + 12}" y="${e.y + 26}" fill="${escHtml(e.fg || '#eaf0fb')}" font-size="${e.fontSize || 14}" font-weight="700" font-family="sans-serif">${escHtml(e.title || '')}</text>`;
      if (e.type === 'image' && e.src) {
        body += `<image href="${escHtml(e.src)}" x="${e.x + 8}" y="${e.y + 34}" width="${e.w - 16}" height="${Math.max(40, e.h - 46)}" preserveAspectRatio="xMidYMid meet"/>`;
      } else {
        const lines = String(e.body || (e.items ? e.items.map((i) => (i.done ? '[x] ' : '[ ] ') + i.text).join('\n') : '')).split('\n').slice(0, 8);
        lines.forEach((ln, idx) => {
          body += `<text x="${e.x + 12}" y="${e.y + 48 + idx * 17}" fill="${escHtml(e.fg || '#eaf0fb')}" font-size="12" font-family="sans-serif">${escHtml(ln.slice(0, 48))}</text>`;
        });
      }
    });
    return { svg: `<svg xmlns="http://www.w3.org/2000/svg" width="${vw}" height="${vh}" viewBox="${minX} ${minY} ${vw} ${vh}">${body}</svg>`, vw, vh };
  }

  function exportPng() {
    const built = buildTightSvg();
    if (!built) { toast('Add an item first.'); return; }
    const img = new Image();
    img.onload = () => {
      const cv = document.createElement('canvas');
      cv.width = Math.min(4096, built.vw * 2); cv.height = Math.min(4096, built.vh * 2);
      const ctx = cv.getContext('2d');
      ctx.scale(cv.width / built.vw, cv.height / built.vh);
      ctx.drawImage(img, 0, 0);
      cv.toBlob((blob) => { if (blob) triggerDownload(blob, safeSlug(board().name) + '.png'); toast('Image saved.'); });
    };
    img.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(built.svg);
  }

  // ==================== STAGE PAN, ZOOM, MARQUEE, DROP & PASTE ====================
  let spaceDown = false;
  stageWrap.addEventListener('pointerdown', (ev) => {
    if (ev.button === 1 || (ev.button === 0 && !ev.shiftKey)) {
      if (ev.button === 0 && !spaceDown) {
        selectedIds.clear(); selectedLinkId = null; connectFromId = null;
        renderSelectionOnly();
      }
      stageWrap.classList.add('panning');
      const sx = ev.clientX, sy = ev.clientY, cx0 = cam.x, cy0 = cam.y;
      const onMove = (me) => { cam.x = cx0 + (me.clientX - sx); cam.y = cy0 + (me.clientY - sy); updateWorldTransform(); };
      const onUp = () => { stageWrap.classList.remove('panning'); window.removeEventListener('pointermove', onMove); window.removeEventListener('pointerup', onUp); };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    } else if (ev.button === 0 && ev.shiftKey) {
      // Shift+drag marquee multi-select
      const r = stageWrap.getBoundingClientRect();
      const x0 = ev.clientX - r.left, y0 = ev.clientY - r.top;
      marqueeEl.style.display = 'block';
      const onMove = (me) => {
        const x1 = me.clientX - r.left, y1 = me.clientY - r.top;
        const lx = Math.min(x0, x1), ty = Math.min(y0, y1), mw = Math.abs(x1 - x0), mh = Math.abs(y1 - y0);
        marqueeEl.style.left = lx + 'px'; marqueeEl.style.top = ty + 'px'; marqueeEl.style.width = mw + 'px'; marqueeEl.style.height = mh + 'px';
        const w1 = screenToWorld(lx + r.left, ty + r.top), w2 = screenToWorld(lx + mw + r.left, ty + mh + r.top);
        selectedIds.clear();
        board().elements.forEach((e) => {
          if (e.x + e.w >= w1.x && e.x <= w2.x && e.y + e.h >= w1.y && e.y <= w2.y) selectedIds.add(e.id);
        });
        renderSelectionOnly();
      };
      const onUp = () => { marqueeEl.style.display = 'none'; window.removeEventListener('pointermove', onMove); window.removeEventListener('pointerup', onUp); };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    }
  });

  stageWrap.addEventListener('dblclick', (ev) => {
    if (ev.target !== stageWrap && ev.target !== bgCanvas && ev.target !== worldEl) return;
    const pos = screenToWorld(ev.clientX, ev.clientY);
    addElement('note', { x: round1(pos.x - 120), y: round1(pos.y - 75) });
  });

  stageWrap.addEventListener('pointermove', (ev) => {
    const w = screenToWorld(ev.clientX, ev.clientY);
    document.getElementById('cursor-xy').textContent = `${Math.round(w.x)}, ${Math.round(w.y)}`;
  });

  stageWrap.addEventListener('wheel', (ev) => {
    ev.preventDefault();
    const r = stageWrap.getBoundingClientRect();
    const mx = ev.clientX - r.left - r.width / 2;
    const my = ev.clientY - r.top - r.height / 2;
    const factor = ev.deltaY < 0 ? 1.1 : 0.9;
    const nextZoom = clamp(cam.zoom * factor, 0.15, 3.0);
    const ratio = nextZoom / cam.zoom;
    cam.x = mx - (mx - cam.x) * ratio;
    cam.y = my - (my - cam.y) * ratio;
    cam.zoom = nextZoom;
    updateWorldTransform();
  }, { passive: false });

  stageWrap.addEventListener('dragover', (e) => e.preventDefault());
  stageWrap.addEventListener('drop', (e) => {
    e.preventDefault();
    const pos = screenToWorld(e.clientX, e.clientY);
    if (e.dataTransfer && e.dataTransfer.files) {
      Array.from(e.dataTransfer.files).forEach((f) => compressAndAddImage(f, pos));
    }
  });

  window.addEventListener('paste', (e) => {
    const items = e.clipboardData && e.clipboardData.items;
    if (!items) return;
    for (const it of items) {
      if (it.type && it.type.startsWith('image/')) {
        compressAndAddImage(it.getAsFile(), null);
        e.preventDefault();
        return;
      }
    }
  });

  minimapCanvas.addEventListener('pointerdown', (ev) => {
    if (!minimapCanvas._map) return;
    const r = minimapCanvas.getBoundingClientRect();
    const wx = (ev.clientX - r.left - minimapCanvas._map.ox) / minimapCanvas._map.scale;
    const wy = (ev.clientY - r.top - minimapCanvas._map.oy) / minimapCanvas._map.scale;
    cam.x = -wx * cam.zoom; cam.y = -wy * cam.zoom;
    updateWorldTransform();
  });

  // ==================== LEFT MENU & HUD WIRING ====================
  document.getElementById('btn-toggle-sb').addEventListener('click', () => {
    document.getElementById('sidebar').classList.toggle('collapsed');
    setTimeout(updateWorldTransform, 200);
  });
  document.getElementById('btn-new-board').addEventListener('click', () => {
    const nb = createStarterBoard();
    nb.name = 'Board ' + (store.boards.length + 1);
    nb.elements = []; nb.links = [];
    store.boards.push(nb); store.activeBoardId = nb.id;
    selectedIds.clear(); selectedLinkId = null; cam = { x: 0, y: 0, zoom: 1 };
    undoStack = []; redoStack = [];
    persist(); renderAll(); toast('New board created.');
  });
  document.getElementById('btn-del-board').addEventListener('click', () => {
    if (store.boards.length <= 1) { toast('This is your only board, so it cannot be deleted.'); return; }
    if (board().elements.length && !confirm('Delete the board "' + board().name + '"? This cannot be undone.')) return;
    store.boards = store.boards.filter((x) => x.id !== board().id);
    store.activeBoardId = store.boards[0].id;
    selectedIds.clear(); selectedLinkId = null;
    undoStack = []; redoStack = [];
    persist(); renderAll();
  });
  document.getElementById('board-select').addEventListener('change', (e) => {
    store.activeBoardId = e.target.value;
    selectedIds.clear(); selectedLinkId = null;
    undoStack = []; redoStack = [];
    persist(); renderAll(); fitAll();
  });
  document.getElementById('board-name-in').addEventListener('input', (e) => {
    board().name = e.target.value; persist(); renderBoardsUi();
  });

  document.getElementById('btn-add-note').addEventListener('click', () => addElement('note'));
  document.getElementById('btn-add-node').addEventListener('click', () => addElement('mindmap'));
  document.getElementById('btn-add-check').addEventListener('click', () => addElement('checklist'));
  document.getElementById('btn-add-clip').addEventListener('click', () => addElement('clip'));
  document.getElementById('btn-add-img').addEventListener('click', () => document.getElementById('img-file-in').click());
  document.getElementById('img-file-in').addEventListener('change', (e) => {
    Array.from(e.target.files || []).forEach((f) => compressAndAddImage(f, null));
    e.target.value = '';
  });
  document.getElementById('btn-add-img-url').addEventListener('click', () => {
    const url = prompt('Image address (https://...)');
    if (url && url.trim()) addElement('image', { src: url.trim(), title: 'Linked Image' });
  });

  function setConnectMode(on) {
    connectMode = on; connectFromId = null;
    const btn = document.getElementById('btn-connect');
    btn.classList.toggle('active', on);
    btn.setAttribute('aria-pressed', String(on));
    if (on) toast('Click two items to connect them.');
    stageWrap.classList.toggle('connecting', on);
    renderSelectionOnly();
  }
  document.getElementById('btn-connect').addEventListener('click', () => setConnectMode(!connectMode));

  document.getElementById('bg-preset').addEventListener('change', (e) => {
    const b = board();
    const k = e.target.value;
    const p = BG_PRESETS[k] || BG_PRESETS['soft-grid'];
    b.bgPreset = k; b.bgColor = p.bg; b.bgPattern = p.pattern; b.gridOpacity = p.opacity;
    persist(); renderBoardsUi(); drawBackground();
  });
  document.getElementById('bg-color-in').addEventListener('input', (e) => {
    const b = board(); b.bgPreset = 'custom'; b.bgColor = e.target.value; persist(); renderBoardsUi(); drawBackground();
  });
  document.getElementById('bg-pattern-in').addEventListener('change', (e) => {
    board().bgPattern = e.target.value; persist(); drawBackground();
  });
  document.getElementById('grid-op-in').addEventListener('input', (e) => {
    board().gridOpacity = Number(e.target.value);
    document.getElementById('grid-op-val').textContent = e.target.value + '%';
    persist(); drawBackground();
  });
  document.getElementById('snap-grid-in').addEventListener('change', (e) => { board().snapGrid = e.target.checked; persist(); });
  document.getElementById('minimap-toggle-in').addEventListener('change', (e) => {
    document.getElementById('minimap-wrap').style.display = e.target.checked ? 'block' : 'none';
    drawMinimap();
  });

  // Inspector controls
  document.getElementById('el-font-in').addEventListener('change', (e) => {
    pushUndo(); board().elements.filter((x) => selectedIds.has(x.id)).forEach((x) => x.font = e.target.value);
    board().defaultFont = e.target.value; persist(); renderNodes();
  });
  document.getElementById('el-fsize-in').addEventListener('input', (e) => {
    const sz = Number(e.target.value);
    document.getElementById('el-fsize-val').textContent = String(sz);
    board().elements.filter((x) => selectedIds.has(x.id)).forEach((x) => x.fontSize = sz);
    persist(); renderNodes();
  });
  document.getElementById('el-shape-in').addEventListener('change', (e) => {
    pushUndo(); board().elements.filter((x) => selectedIds.has(x.id)).forEach((x) => x.shape = e.target.value);
    persist(); renderNodes();
  });
  document.getElementById('btn-child-branch').addEventListener('click', addChildBranch);
  document.getElementById('btn-tidy-tree').addEventListener('click', tidyTree);
  document.getElementById('btn-dup-el').addEventListener('click', () => {
    const b = board();
    const sel = b.elements.filter((x) => selectedIds.has(x.id));
    if (!sel.length) return;
    pushUndo();
    const nextSel = new Set();
    sel.forEach((x) => {
      const cp = JSON.parse(JSON.stringify(x));
      cp.id = uid('el'); cp.x += 28; cp.y += 28; cp.z = ++maxZ;
      b.elements.push(cp); nextSel.add(cp.id);
    });
    selectedIds = nextSel; persist(); renderAll();
  });
  document.getElementById('btn-lock-el').addEventListener('click', () => {
    pushUndo(); board().elements.filter((x) => selectedIds.has(x.id)).forEach((x) => x.locked = !x.locked);
    persist(); renderNodes(); renderInspector();
  });
  document.getElementById('btn-front-el').addEventListener('click', () => {
    board().elements.filter((x) => selectedIds.has(x.id)).forEach((x) => x.z = ++maxZ);
    persist(); renderNodes();
  });
  function deleteSelected() {
    const b = board();
    if (selectedLinkId) {
      pushUndo(); b.links = b.links.filter((l) => l.id !== selectedLinkId); selectedLinkId = null;
      persist(); renderAll(); return;
    }
    if (!selectedIds.size) return;
    pushUndo();
    b.elements = b.elements.filter((e) => !selectedIds.has(e.id));
    b.links = b.links.filter((l) => !selectedIds.has(l.from) && !selectedIds.has(l.to));
    selectedIds.clear(); persist(); renderAll();
  }
  document.getElementById('btn-del-el').addEventListener('click', deleteSelected);
  document.getElementById('btn-del-link').addEventListener('click', deleteSelected);

  document.getElementById('link-style-in').addEventListener('change', (e) => {
    const lk = board().links.find((x) => x.id === selectedLinkId);
    if (!lk) return; pushUndo(); lk.style = e.target.value; persist(); renderLinks();
  });
  document.getElementById('link-label-in').addEventListener('input', (e) => {
    const lk = board().links.find((x) => x.id === selectedLinkId);
    if (!lk) return; lk.label = e.target.value; persist(); renderLinks();
  });

  document.getElementById('el-search-in').addEventListener('input', renderOrganizerList);
  document.getElementById('btn-dl-html').addEventListener('click', downloadStandaloneHtml);
  document.getElementById('btn-exp-json').addEventListener('click', () => {
    const b = serializeBoardSparse(board());
    triggerDownload(new Blob([JSON.stringify(b, null, 2)], { type: 'application/json' }), safeSlug(b.name) + '.pnote.json');
    toast('Backup saved.');
  });
  document.getElementById('btn-imp-json').addEventListener('click', () => document.getElementById('json-file-in').click());
  document.getElementById('json-file-in').addEventListener('change', (e) => {
    const f = e.target.files && e.target.files[0]; if (!f) return;
    const r = new FileReader();
    r.onload = () => {
      try {
        let rawText = String(r.result || '');
        const bootMatch = /<script\s+id=["']horeyeus-notes-bootstrap["'][^>]*>([\s\S]*?)<\/script>/i.exec(rawText);
        if (bootMatch && bootMatch[1] && bootMatch[1].trim() !== 'null') rawText = bootMatch[1];
        const parsed = JSON.parse(rawText);
        const rawBoards = Array.isArray(parsed && parsed.boards) ? parsed.boards : [parsed];
        const clean = sanitizeStore({ activeBoardId: rawBoards[0] && rawBoards[0].id, boards: rawBoards });
        if (!clean || !clean.boards.length) throw new Error('Invalid');
        const nb = clean.boards[0];
        nb.id = uid('brd');
        store.boards.push(nb); store.activeBoardId = nb.id;
        undoStack = []; redoStack = [];
        persist(); renderAll(); fitAll(); toast('Board imported.');
      } catch (_) { toast('This file is not a notes board.'); }
    };
    r.readAsText(f); e.target.value = '';
  });
  document.getElementById('btn-exp-svg').addEventListener('click', () => {
    const built = buildTightSvg();
    if (!built) { toast('Add an item first.'); return; }
    triggerDownload(new Blob([built.svg], { type: 'image/svg+xml' }), safeSlug(board().name) + '.svg');
    toast('Vector image saved.');
  });
  document.getElementById('btn-exp-png').addEventListener('click', exportPng);
  document.getElementById('btn-exp-md')?.addEventListener('click', exportMarkdownOutline);

  document.getElementById('btn-undo').addEventListener('click', () => {
    if (!undoStack.length) return;
    redoStack.push(JSON.stringify(serializeBoardSparse(board())));
    applySnapshot(undoStack.pop());
  });
  document.getElementById('btn-redo').addEventListener('click', () => {
    if (!redoStack.length) return;
    undoStack.push(JSON.stringify(serializeBoardSparse(board())));
    applySnapshot(redoStack.pop());
  });
  document.getElementById('btn-zoom-in').addEventListener('click', () => { cam.zoom = clamp(cam.zoom * 1.18, 0.15, 3); updateWorldTransform(); });
  document.getElementById('btn-zoom-out').addEventListener('click', () => { cam.zoom = clamp(cam.zoom / 1.18, 0.15, 3); updateWorldTransform(); });
  document.getElementById('btn-fit').addEventListener('click', fitAll);
  document.getElementById('btn-origin').addEventListener('click', () => { cam = { x: 0, y: 0, zoom: 1 }; updateWorldTransform(); });

  window.addEventListener('keydown', (e) => {
    if (e.code === 'Space') spaceDown = true;
    const typing = ['INPUT', 'TEXTAREA', 'SELECT'].includes(document.activeElement && document.activeElement.tagName);
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z') {
      if (!typing) { e.preventDefault(); document.getElementById('btn-undo').click(); }
      return;
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'y') {
      if (!typing) { e.preventDefault(); document.getElementById('btn-redo').click(); }
      return;
    }
    if (typing) return;
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const k = e.key.toLowerCase();
    if (k === 'n') { e.preventDefault(); addElement('note'); }
    else if (k === 'm') { e.preventDefault(); addElement('mindmap'); }
    else if (k === 'c') { e.preventDefault(); setConnectMode(!connectMode); }
    else if (k === 'f') { e.preventDefault(); fitAll(); }
    else if (k === '0') { e.preventDefault(); cam = { x: 0, y: 0, zoom: 1 }; updateWorldTransform(); }
    else if (e.key === 'Tab' && selectedIds.size === 1) { e.preventDefault(); addChildBranch(); }
    else if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); deleteSelected(); }
    else if (e.key === 'Escape') { setConnectMode(false); selectedIds.clear(); selectedLinkId = null; renderSelectionOnly(); }
  });
  window.addEventListener('keyup', (e) => { if (e.code === 'Space') spaceDown = false; });
  window.addEventListener('resize', updateWorldTransform);

  loadInitial();
  stampStore(true);
  handleUrlClip();
  persist();
  renderAll();
  fitAll();
})();
</script>
</body>
</html>
)N7";

    return out.str();
}

} // namespace horeyeus
