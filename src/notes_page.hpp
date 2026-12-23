#pragma once
// Built-in Notes board page (horeyeus://notes/): on-disk store helpers and the HTML/JS page builder.

#include "config.hpp"
#include "page_style.hpp"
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
    return s;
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
// Built-in Infinite Detective Mindmap & Notes Board (horeyeus://notes/)
// - Infinite canvas with sparse (x, y) distance-from-center storage (zero empty space saved)
// - Default low-contrast, non-blinding grid + changeable backgrounds (Soft Grid, Dots, Warm Paper,
//   Detective Corkboard/Brownboard, Matte Slate, Blueprint, Custom Color + Grid Opacity)
// - TV-show detective red-string connections with push-pins, mindmap curves, arrows & labels
// - Mindmap nodes with shapes, + Child Branch & Tidy Tree auto-layout
// - Selectable fonts (Sans, Mono, Serif, Typewriter, Handwritten) & font sizes
// - Importable images (file picker, drag-drop, Ctrl+V paste, URL) embedded compactly
// - Collapsible left-side menu for organizing & clicking through every element
// - Downloadable standalone interactive .html note page, sparse .pnote.json, .md outline, cropped .svg & .png
// - Native Prowseir bridge saves directly to ~/Downloads & persists sparse boards across sessions
// - Undo/Redo, Mini-Map radar, Multi-select, Checklists, Double-click quick note, Web-clip ?clip= support
//
// NOTE: Raw string literals are split into <10 KB chunks to satisfy MSVC C2026 limits on Windows.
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
<title>Prowseir // Infinite Detective Notes &amp; Mindmap Board</title>
<style>
)N1" << page_vars_css(p) << page_motion_css() << R"N1(
:root {
  --ui-bg: var(--bg);
  --ui-panel: var(--bar);
  --ui-panel-alt: var(--panel);
  --ui-fg: var(--fg);
  --ui-muted: var(--muted);
  --ui-border: var(--border);
  --ui-accent: var(--accent);
  --ui-ok: var(--ok);
  --ui-warn: var(--danger);
  --sidebar-w: 304px;
}
* { box-sizing: border-box; }
html, body {
  margin: 0; padding: 0; width: 100%; height: 100%; overflow: hidden;
  background: var(--bg); color: var(--ui-fg);
  font-family: var(--font);
  user-select: none;
}
#app { display: flex; width: 100%; height: 100%; position: relative; }

/* LEFT ORGANIZER SIDEBAR */
#sidebar {
  width: var(--sidebar-w); min-width: var(--sidebar-w); height: 100%;
  background: var(--ui-panel); border-right: 1px solid var(--ui-border);
  display: flex; flex-direction: column; z-index: 40;
  transition: margin-left 0.18s ease;
}
#sidebar.collapsed { margin-left: calc(var(--sidebar-w) * -1); }
.sb-head {
  padding: 10px 12px; border-bottom: 1px solid var(--ui-border);
  display: flex; align-items: center; justify-content: space-between; gap: 8px;
  background: var(--ui-bg);
}
.sb-brand { display: flex; align-items: center; gap: 8px; min-width: 0; }
.sb-brand-title { font-weight: 800; font-size: 13px; letter-spacing: 1px; color: var(--ui-accent); }
.sb-brand-sub { font-size: 10px; color: var(--ui-muted); display: block; }
.sb-scroll { flex: 1; overflow-y: auto; padding: 10px; display: flex; flex-direction: column; gap: 10px; }
.sb-sec {
  background: var(--ui-panel-alt); border: 1px solid var(--ui-border);
  border-radius: 6px; padding: 9px;
}
.sb-sec-title {
  font-size: 12px; font-weight: 600; letter-spacing: 0; 
  color: var(--ui-muted); margin: 0 0 7px 0; display: flex; justify-content: space-between; align-items: center;
}
.btn-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; }
.btn {
  background: var(--ui-bg); color: var(--ui-fg); border: 1px solid var(--ui-border);
  border-radius: 5px; padding: 6px 8px; font-size: 11px; font-weight: 600;
  cursor: pointer; text-align: center; transition: border-color 0.12s, background 0.12s;
  font-family: inherit;
}
.btn:hover { border-color: var(--ui-accent); }
.btn.active, .btn.primary { background: var(--ui-accent); color: var(--accent-fg); border-color: var(--ui-accent); font-weight: 600; }
.btn.ok { border-color: var(--ui-ok); color: var(--ui-ok); }
.btn.ok:hover { background: var(--ui-ok); color: var(--on-ok); }
.btn.danger { border-color: var(--ui-warn); color: var(--ui-warn); }
.btn.danger:hover { background: var(--ui-warn); color: var(--on-danger); }
.btn.sm { padding: 4px 6px; font-size: 10px; }
.row { display: flex; gap: 6px; align-items: center; }
.row-wrap { display: flex; gap: 5px; flex-wrap: wrap; align-items: center; }
.field { margin-bottom: 7px; }
.field:last-child { margin-bottom: 0; }
.field label { display: block; font-size: 10px; color: var(--ui-muted); margin-bottom: 3px; }
input[type="text"], input[type="number"], select, textarea {
  width: 100%; background: var(--ui-bg); color: var(--ui-fg);
  border: 1px solid var(--ui-border); border-radius: 4px; padding: 5px 7px;
  font-size: 11px; font-family: inherit;
}
input[type="range"] { width: 100%; accent-color: var(--ui-accent); }
input[type="color"] { width: 32px; height: 24px; padding: 0; border: 1px solid var(--ui-border); background: transparent; cursor: pointer; }
.swatch-row { display: flex; gap: 5px; flex-wrap: wrap; }
.swatch {
  width: 20px; height: 20px; border-radius: 4px; border: 2px solid transparent; cursor: pointer;
}
.swatch.active { border-color: #ffffff; box-shadow: 0 0 0 1px #000; }

/* ELEMENTS ORGANIZER LIST */
#el-list { display: flex; flex-direction: column; gap: 4px; max-height: 215px; overflow-y: auto; margin-top: 6px; }
.el-row {
  display: flex; align-items: center; justify-content: space-between; gap: 6px;
  padding: 5px 7px; border-radius: 4px; background: var(--ui-bg);
  border: 1px solid transparent; cursor: pointer; font-size: 11px;
}
.el-row:hover { border-color: var(--ui-border); }
.el-row.selected { border-color: var(--ui-accent); background: rgba(212, 175, 55, 0.12); }
.el-row-main { min-width: 0; flex: 1; }
.el-row-title { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; font-weight: 600; }
.el-row-meta { font-size: 9px; color: var(--ui-muted); font-family: monospace; }
.el-row-acts { display: flex; gap: 2px; }
.el-row-acts button {
  background: transparent; border: 1px solid var(--ui-border); color: var(--ui-muted);
  border-radius: 3px; width: 20px; height: 20px; font-size: 10px; cursor: pointer; padding: 0;
}
.el-row-acts button:hover { color: var(--ui-fg); border-color: var(--ui-accent); }

/* INFINITE STAGE */
#stage-wrap {
  flex: 1; position: relative; overflow: hidden; cursor: grab;
  background-color: #14171f;
}
#stage-wrap.panning { cursor: grabbing; }
#stage-wrap.connecting { cursor: crosshair; }
#bg-canvas { position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none; }
#world {
  position: absolute; left: 0; top: 0; width: 0; height: 0;
  transform-origin: 0 0; will-change: transform;
}
#links-svg {
  position: absolute; left: 0; top: 0; width: 1px; height: 1px;
  overflow: visible; pointer-events: none; z-index: 5;
}
.link-hit { pointer-events: stroke; cursor: pointer; stroke: transparent; stroke-width: 16; fill: none; }
.link-label-bg { fill: rgba(16, 19, 26, 0.88); stroke: rgba(255,255,255,0.18); stroke-width: 1; rx: 4; }
.link-label-txt { fill: #eef2ff; font-size: 11px; font-weight: 700; text-anchor: middle; dominant-baseline: central; pointer-events: none; }
#nodes-layer { position: absolute; left: 0; top: 0; z-index: 10; }
)N1";

    // ==================== CANVAS CSS AND TOP BAR MARKUP ====================
    out << R"N2(
/* ELEMENTS ON INFINITE CANVAS */
.el-card {
  position: absolute; border-radius: 6px; border: 1.5px solid rgba(255,255,255,0.14);
  box-shadow: 0 6px 20px rgba(0,0,0,0.34);
  display: flex; flex-direction: column; overflow: visible;
  transition: box-shadow 0.12s;
}
.el-card.selected {
  border-color: var(--ui-accent) !important;
  box-shadow: 0 0 0 2px var(--ui-accent), 0 10px 26px rgba(0,0,0,0.45);
}
.el-card.link-source {
  border-color: #ef4444 !important;
  box-shadow: 0 0 0 3px rgba(239, 68, 68, 0.55);
}
.el-card.shape-pill { border-radius: 999px; }
.el-card.shape-oval { border-radius: 50%; }
.el-card.shape-banner { border-left: 5px solid var(--ui-accent); border-radius: 3px; }
.el-card.shape-diamond { border-radius: 4px; clip-path: polygon(50% 0%, 100% 50%, 50% 100%, 0% 50%); }

.el-pin {
  position: absolute; top: -8px; left: 50%; transform: translateX(-50%);
  width: 15px; height: 15px; border-radius: 50%;
  background: radial-gradient(circle at 35% 35%, #ff8a8a, #c81e1e 65%, #690b0b);
  border: 1.5px solid rgba(255,255,255,0.6);
  box-shadow: 0 2px 5px rgba(0,0,0,0.6);
  cursor: crosshair; z-index: 15;
}
.el-pin:hover { transform: translateX(-50%) scale(1.22); }
.el-drag-bar {
  display: flex; align-items: center; justify-content: space-between; gap: 4px;
  padding: 5px 9px 4px; cursor: move; border-bottom: 1px solid rgba(255,255,255,0.08);
  font-size: 10px; opacity: 0.9;
}
.el-card.shape-pill .el-drag-bar,
.el-card.shape-oval .el-drag-bar,
.el-card.shape-diamond .el-drag-bar {
  border-bottom: none; justify-content: center; padding-bottom: 0;
}
.el-type-pill {
  font-size: 12px; font-weight: 600; letter-spacing: 0;
  opacity: 0.7; font-family: monospace;
}
.el-title-in {
  background: transparent !important; border: none !important; outline: none;
  color: inherit !important; font-weight: 700; font-size: 1em; width: 100%;
  padding: 2px 9px; user-select: text;
}
.el-body-in {
  flex: 1; background: transparent !important; border: none !important; outline: none;
  color: inherit !important; resize: none; padding: 4px 9px 9px;
  font-size: 0.92em; line-height: 1.45; user-select: text;
  overflow-y: auto;
}
.el-card.shape-pill .el-title-in,
.el-card.shape-oval .el-title-in,
.el-card.shape-diamond .el-title-in { text-align: center; }
.el-card.shape-pill .el-body-in,
.el-card.shape-oval .el-body-in,
.el-card.shape-diamond .el-body-in { text-align: center; }

.el-img-wrap { flex: 1; display: flex; flex-direction: column; overflow: hidden; padding: 4px 7px 7px; gap: 4px; }
.el-img-wrap img { width: 100%; flex: 1; min-height: 60px; object-fit: contain; border-radius: 3px; pointer-events: none; background: rgba(0,0,0,0.18); }
.el-check-list { flex: 1; overflow-y: auto; padding: 4px 9px 8px; display: flex; flex-direction: column; gap: 4px; }
.el-check-row { display: flex; align-items: center; gap: 6px; font-size: 0.9em; }
.el-check-row input[type="text"] {
  background: transparent; border: none; border-bottom: 1px solid rgba(255,255,255,0.12);
  color: inherit; padding: 2px 3px; font-size: inherit; user-select: text;
}
.el-check-row.done input[type="text"] { text-decoration: line-through; opacity: 0.55; }
.el-clip-link {
  display: block; padding: 3px 9px 6px; font-size: 10px; font-family: monospace;
  color: var(--ui-accent); text-decoration: underline; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
}
.el-resize {
  position: absolute; right: 2px; bottom: 2px; width: 14px; height: 14px;
  cursor: nwse-resize; opacity: 0.55;
  background: linear-gradient(135deg, transparent 50%, currentColor 50%, currentColor 65%, transparent 65%, transparent 80%, currentColor 80%);
}

/* FONT FAMILIES */
.font-sans { font-family: 'Inter', 'Segoe UI', system-ui, sans-serif; }
.font-mono { font-family: 'JetBrains Mono', 'Fira Code', 'Consolas', monospace; }
.font-serif { font-family: 'Georgia', 'Merriweather', 'Times New Roman', serif; }
.font-typewriter { font-family: 'Courier New', 'Liberation Mono', Courier, monospace; letter-spacing: 0.3px; }
.font-hand { font-family: 'Comic Sans MS', 'Bradley Hand', 'Segoe Print', cursive; }

/* FLOATING HUD & MINIMAP */
#hud-top {
  position: absolute; top: 10px; left: 10px; right: 10px; z-index: 30;
  display: flex; justify-content: space-between; align-items: center; pointer-events: none; gap: 8px;
}
.hud-group {
  display: flex; gap: 6px; align-items: center; pointer-events: auto;
  background: rgba(16, 19, 26, 0.88); border: 1px solid var(--ui-border);
  backdrop-filter: blur(6px); border-radius: 6px; padding: 5px 8px; font-size: 11px;
}
#hud-bottom {
  position: absolute; bottom: 10px; left: 10px; z-index: 30;
  background: rgba(16, 19, 26, 0.86); border: 1px solid var(--ui-border);
  border-radius: 6px; padding: 5px 9px; font-size: 10px; font-family: monospace; color: var(--ui-muted);
}
#minimap-wrap {
  position: absolute; bottom: 10px; right: 10px; z-index: 30;
  background: rgba(16, 19, 26, 0.88); border: 1px solid var(--ui-border);
  border-radius: 6px; padding: 5px;
}
#minimap { display: block; width: 170px; height: 112px; cursor: pointer; border-radius: 4px; }
#toast {
  position: absolute; top: 54px; left: 50%; transform: translateX(-50%); z-index: 60;
  background: #10131a; color: var(--ui-ok); border: 1px solid var(--ui-ok);
  border-radius: 6px; padding: 6px 14px; font-size: 11px; font-weight: 700;
  opacity: 0; pointer-events: none; transition: opacity 0.18s;
}
#toast.show { opacity: 1; }
#marquee {
  position: absolute; border: 1.5px dashed var(--ui-accent);
  background: rgba(212, 175, 55, 0.12); pointer-events: none; display: none; z-index: 25;
}
</style>
</head>
<body>
<div id="app">
  <!-- ORGANIZED LEFT SIDE MENU -->
  <aside id="sidebar">
    <div class="sb-head">
      <div class="sb-brand">
        <div>
          <span class="sb-brand-title">Prowseir NOTES</span>
          <span class="sb-brand-sub">Infinite Detective Board &amp; Mindmap</span>
        </div>
      </div>
      <a id="btn-home-link" class="btn sm" href="horeyeus://home/" title="Return to Prowseir Home">HOME</a>
    </div>

    <div class="sb-scroll">
      <!-- BOARDS -->
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Boards (Sparse Local)</span><span id="sparse-kb">0 B</span></div>
        <div class="row" style="margin-bottom:6px;">
          <select id="board-select" aria-label="Select Board"></select>
          <button id="btn-new-board" class="btn sm primary" type="button" title="New Board">+</button>
          <button id="btn-del-board" class="btn sm danger" type="button" title="Delete Board">X</button>
        </div>
        <input id="board-name-in" type="text" placeholder="Board title...">
      </div>

      <!-- CREATE ELEMENTS -->
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Add Elements</span><span>Shortcuts</span></div>
        <div class="btn-grid">
          <button id="btn-add-note" class="btn" type="button">+ Note (N)</button>
          <button id="btn-add-node" class="btn" type="button">+ Mindmap (M)</button>
          <button id="btn-add-img" class="btn" type="button">+ Image File</button>
          <button id="btn-add-img-url" class="btn" type="button">+ Image URL</button>
          <button id="btn-add-check" class="btn" type="button">+ Checklist</button>
          <button id="btn-add-clip" class="btn" type="button">+ Evidence Clip</button>
        </div>
        <div class="row" style="margin-top:6px;">
          <button id="btn-connect" class="btn" type="button" style="flex:1;">Connect (C): OFF</button>
          <select id="default-link-style" style="width:118px;" title="Default Connection Style">
            <option value="string">Red String</option>
            <option value="mindmap">Mindmap</option>
            <option value="arrow">Arrow</option>
            <option value="dashed">Dashed</option>
          </select>
        </div>
        <input id="img-file-in" type="file" accept="image/*" style="display:none;">
      </div>

      <!-- BACKGROUND & GRID (LOW CONTRAST DEFAULT) -->
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Canvas &amp; Background</span></div>
        <div class="field">
          <label>Theme Preset (Default: Low-Contrast Grid)</label>
          <select id="bg-preset">
            <option value="soft-grid">Soft Grid (Default · Low Contrast)</option>
            <option value="soft-dots">Soft Dot Grid (Low Contrast)</option>
            <option value="warm-paper">Warm Paper Grid (Light · Soft)</option>
            <option value="corkboard">Detective Corkboard / Brownboard</option>
            <option value="matte-slate">Matte Slate (No Grid)</option>
            <option value="blueprint">Muted Blueprint Grid</option>
            <option value="custom">Custom Background</option>
          </select>
        </div>
        <div class="row" style="margin-bottom:7px;">
          <input id="bg-color-in" type="color" value="#14171f" title="Custom Background Color">
          <select id="bg-pattern-in" aria-label="Grid Style">
            <option value="grid">Grid Lines</option>
            <option value="dots">Soft Dots</option>
            <option value="none">No Pattern</option>
          </select>
        </div>
        <div class="field">
          <label>Grid Contrast / Opacity: <span id="grid-op-val">7%</span> (gentle on eyes)</label>
          <input id="grid-op-in" type="range" min="0" max="25" value="7">
        </div>
        <div class="row" style="justify-content:space-between;">
          <label style="font-size:11px;display:flex;align-items:center;gap:5px;cursor:pointer;">
            <input id="snap-grid-in" type="checkbox"> Snap to Grid
          </label>
          <label style="font-size:11px;display:flex;align-items:center;gap:5px;cursor:pointer;">
            <input id="minimap-toggle-in" type="checkbox" checked> Mini-Map
          </label>
        </div>
      </div>
)N2";

    // ==================== SIDEBAR MARKUP AND PAGE DATA ====================
    out << R"N3(
      <!-- CONTEXTUAL INSPECTOR (ELEMENT OR CONNECTION) -->
      <div class="sb-sec" id="inspector-sec">
        <div class="sb-sec-title"><span>Inspector</span><span id="insp-badge">NONE</span></div>
        <div id="insp-empty" style="font-size:11px;color:var(--ui-muted);">
          Click any element or red-string connection on the canvas to style fonts, colors, mindmap branches, or labels.
        </div>

        <div id="insp-el" style="display:none;">
          <div class="field">
            <label>Font Family</label>
            <select id="el-font-in">
              <option value="sans">Sans (Clean Modern)</option>
              <option value="mono">Monospace (Technical)</option>
              <option value="serif">Serif (Editorial)</option>
              <option value="typewriter">Typewriter (Detective Dossier)</option>
              <option value="hand">Handwritten (Marker)</option>
            </select>
          </div>
          <div class="row" style="margin-bottom:7px;">
            <div style="flex:1;">
              <label style="font-size:10px;color:var(--ui-muted);display:block;">Size (<span id="el-fsize-val">14</span>px)</label>
              <input id="el-fsize-in" type="range" min="11" max="30" value="14">
            </div>
            <div style="width:110px;">
              <label style="font-size:10px;color:var(--ui-muted);display:block;">Shape</label>
              <select id="el-shape-in">
                <option value="box">Card / Box</option>
                <option value="pill">Mindmap Pill</option>
                <option value="oval">Oval</option>
                <option value="banner">Accent Banner</option>
                <option value="diamond">Diamond</option>
              </select>
            </div>
          </div>
          <div class="field">
            <label>Card / Node Color</label>
            <div class="swatch-row" id="el-swatches"></div>
          </div>
          <div class="btn-grid" style="margin-top:7px;">
            <button id="btn-child-branch" class="btn ok" type="button">+ Child Branch</button>
            <button id="btn-tidy-tree" class="btn" type="button">Tidy Tree</button>
            <button id="btn-dup-el" class="btn" type="button">Duplicate</button>
            <button id="btn-lock-el" class="btn" type="button">Lock Pos</button>
            <button id="btn-front-el" class="btn sm" type="button">Bring Front</button>
            <button id="btn-del-el" class="btn sm danger" type="button">Delete</button>
          </div>
        </div>

        <div id="insp-link" style="display:none;">
          <div class="field">
            <label>Connection Style</label>
            <select id="link-style-in">
              <option value="string">Detective Red String (Sag + Pins)</option>
              <option value="mindmap">Mindmap Smooth Curve</option>
              <option value="arrow">Directional Arrow</option>
              <option value="dashed">Dashed Speculative Line</option>
            </select>
          </div>
          <div class="field">
            <label>Thread / Line Color</label>
            <div class="swatch-row" id="link-swatches"></div>
          </div>
          <div class="field">
            <label>Connection Label (e.g. ALIBI, SOURCE, CONTRADICTS)</label>
            <input id="link-label-in" type="text" placeholder="Optional label...">
          </div>
          <button id="btn-del-link" class="btn danger" type="button" style="width:100%;">Remove Connection</button>
        </div>
      </div>

      <!-- ORGANIZE & CLICK THROUGH ELEMENTS -->
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Elements Organizer</span><span id="el-count">0</span></div>
        <input id="el-search-in" type="text" placeholder="Filter elements by title or text...">
        <div id="el-list"></div>
      </div>

      <!-- DOWNLOAD / EXPORT / IMPORT -->
      <div class="sb-sec">
        <div class="sb-sec-title"><span>Download &amp; Export</span><span>Zero Empty Space</span></div>
        <button id="btn-dl-html" class="btn primary" type="button" style="width:100%;margin-bottom:6px;">Download Note Page (.html)</button>
        <div class="btn-grid">
          <button id="btn-exp-json" class="btn" type="button">Export .pnote.json</button>
          <button id="btn-imp-json" class="btn" type="button">Import .json / .html</button>
          <button id="btn-exp-svg" class="btn" type="button">Export .svg</button>
          <button id="btn-exp-png" class="btn" type="button">Export .png</button>
        </div>
        <button id="btn-exp-md" class="btn" type="button" style="width:100%;margin-top:6px;">Export Outline (.md)</button>
        <input id="json-file-in" type="file" accept=".json,.pnote.json,.html,.htm,application/json,text/html" style="display:none;">
      </div>
    </div>
  </aside>

  <!-- INFINITE INTERACTIVE CANVAS -->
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
      <div class="hud-group">
        <button id="btn-toggle-sb" class="btn sm" type="button">MENU</button>
        <button id="btn-undo" class="btn sm" type="button" title="Undo (Ctrl+Z)">UNDO</button>
        <button id="btn-redo" class="btn sm" type="button" title="Redo (Ctrl+Y)">REDO</button>
      </div>
      <div class="hud-group">
        <button id="btn-zoom-out" class="btn sm" type="button">-</button>
        <span id="zoom-lbl" style="min-width:42px;text-align:center;font-family:monospace;">100%</span>
        <button id="btn-zoom-in" class="btn sm" type="button">+</button>
        <button id="btn-fit" class="btn sm" type="button" title="Fit All Elements (F)">FIT ALL</button>
        <button id="btn-origin" class="btn sm" type="button" title="Recenter (0,0)">(0,0)</button>
      </div>
    </div>

    <div id="hud-bottom">
      CENTER: (0, 0) &middot; CURSOR: <span id="cursor-xy">0, 0</span> &middot; Double-click canvas for Note &middot; Drag canvas to pan &middot; Drop/Paste images &middot; Click pins to string
    </div>

    <div id="minimap-wrap">
      <canvas id="minimap" width="170" height="112"></canvas>
    </div>

    <div id="toast"></div>
  </main>
</div>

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
  if (location.protocol !== 'horeyeus:' && !hasNativeBridge) {
    const hl = document.getElementById('btn-home-link');
    if (hl) hl.style.display = 'none';
  }
  const BG_PRESETS = {
    'soft-grid':  { bg: '#14171f', pattern: 'grid', opacity: 7,  gridRgb: '190,208,240', cork: false },
    'soft-dots':  { bg: '#14171f', pattern: 'dots', opacity: 10, gridRgb: '190,208,240', cork: false },
    'warm-paper': { bg: '#f2ede2', pattern: 'grid', opacity: 8,  gridRgb: '90,78,60',    cork: false },
    'corkboard':  { bg: '#5a3d26', pattern: 'dots', opacity: 8,  gridRgb: '255,226,184', cork: true  },
    'matte-slate':{ bg: '#161a22', pattern: 'none', opacity: 0,  gridRgb: '190,208,240', cork: false },
    'blueprint':  { bg: '#0f1c2e', pattern: 'grid', opacity: 9,  gridRgb: '125,211,252', cork: false },
    'custom':     { bg: '#14171f', pattern: 'grid', opacity: 7,  gridRgb: '190,208,240', cork: false }
  };
  const CARD_SWATCHES = [
    { bg: '#1e2432', fg: '#eaf0fb', name: 'Slate' },
    { bg: '#2b2416', fg: '#f7e7be', name: 'Amber Dark' },
    { bg: '#fef3c7', fg: '#1f2937', name: 'Sticky Yellow' },
    { bg: '#f5efe6', fg: '#1f1b16', name: 'Dossier Paper' },
    { bg: '#331a1f', fg: '#fde2e4', name: 'Evidence Red' },
    { bg: '#162b26', fg: '#d1fae5', name: 'Intel Green' },
    { bg: '#18243a', fg: '#dbeafe', name: 'Case Blue' },
    { bg: '#2c1e38', fg: '#f3e8ff', name: 'Violet' }
  ];
  const LINK_COLORS = ['#d63638', '#d4af37', '#38bdf8', '#34d399', '#e2e8f0', '#f97316'];

  function uid(p) { return (p || 'e') + '_' + Math.random().toString(36).slice(2, 9); }
  function clamp(v, a, b) { return Math.max(a, Math.min(b, v)); }
  function round1(n) { return Math.round(Number(n || 0) * 10) / 10; }
  function escHtml(s) { return String(s || '').replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;'); }

  function createStarterBoard() {
    const cId = uid('el'), n1 = uid('el'), n2 = uid('el'), n3 = uid('el');
    return {
      id: uid('brd'),
      name: 'Case Board #1',
      bgPreset: 'soft-grid',
      bgColor: '#14171f',
      bgPattern: 'grid',
      gridOpacity: 7,
      snapGrid: false,
      defaultFont: 'sans',
      elements: [
        { id: cId, type: 'mindmap', x: -120, y: -55, w: 240, h: 96, title: 'Central Investigation', body: 'Press Tab to spawn a child branch, or click red pins to link elements.', font: 'sans', fontSize: 14, shape: 'pill', bg: '#18243a', fg: '#dbeafe', z: 2, locked: false },
        { id: n1, type: 'note', x: -430, y: -150, w: 235, h: 155, title: 'Field Notes', body: 'Infinite canvas: only (x, y) distance from center (0,0) is saved — zero empty space stored.', font: 'typewriter', fontSize: 13, shape: 'box', bg: '#f5efe6', fg: '#1f1b16', z: 1, locked: false },
        { id: n2, type: 'checklist', x: 200, y: -145, w: 230, h: 155, title: 'Leads Checklist', items: [{ text: 'Drop or paste an image (Ctrl+V)', done: false }, { text: 'Try Detective Corkboard preset', done: false }, { text: 'Download standalone .html note page', done: false }], font: 'sans', fontSize: 13, shape: 'box', bg: '#1e2432', fg: '#eaf0fb', z: 1, locked: false },
        { id: n3, type: 'mindmap', x: -110, y: 120, w: 220, h: 86, title: 'Key Connection', body: 'Click red strings to edit labels or switch to Mindmap Curves.', font: 'serif', fontSize: 13, shape: 'banner', bg: '#331a1f', fg: '#fde2e4', z: 1, locked: false }
      ],
      links: [
        { id: uid('lk'), from: n1, to: cId, style: 'string', color: '#d63638', label: 'CLUE #1' },
        { id: uid('lk'), from: cId, to: n2, style: 'mindmap', color: '#d4af37', label: 'NEXT' },
        { id: uid('lk'), from: cId, to: n3, style: 'string', color: '#d63638', label: 'LINKED' }
      ]
    };
  }
)N3";

    // ==================== SCRIPT: STATE AND CORE RENDERING ====================
    out << R"N4(
  let store = { activeBoardId: null, boards: [] };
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
      b = store.boards[0] || createStarterBoard();
      if (!store.boards.length) store.boards.push(b);
      store.activeBoardId = b.id;
    }
    return b;
  }

  // Sparse serializer: saves ONLY each element's (x, y) distance from (0,0) and metadata — ZERO empty space!
  function serializeBoardSparse(b) {
    return {
      format: 'horeyeus-sparse-notes-v1',
      origin: [0, 0],
      id: b.id,
      name: b.name,
      bgPreset: b.bgPreset,
      bgColor: b.bgColor,
      bgPattern: b.bgPattern,
      gridOpacity: b.gridOpacity,
      snapGrid: !!b.snapGrid,
      defaultFont: b.defaultFont || 'sans',
      elements: b.elements.map((e) => {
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
      }),
      links: b.links.map((l) => ({
        id: l.id, from: l.from, to: l.to, style: l.style || 'string', color: l.color || '#d63638', label: l.label || ''
      }))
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
          z: clamp(Number(re.z) || 1, 1, 100000), locked: !!re.locked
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
          label: String(rl.label || '')
        });
      }
      boards.push({
        id: bid,
        name: String(rawB.name || 'Case Board').slice(0, 120),
        bgPreset: presetKey,
        bgColor: sanitizeColor(rawB.bgColor, BG_PRESETS[presetKey].bg),
        bgPattern: ['grid','dots','none'].includes(rawB.bgPattern) ? rawB.bgPattern : BG_PRESETS[presetKey].pattern,
        gridOpacity: clamp(Number(rawB.gridOpacity ?? BG_PRESETS[presetKey].opacity), 0, 25),
        snapGrid: !!rawB.snapGrid,
        defaultFont: ['sans','mono','serif','typewriter','hand'].includes(rawB.defaultFont) ? rawB.defaultFont : 'sans',
        elements: els,
        links
      });
    }
    if (!boards.length) return null;
    const act = boards.some((b) => b.id === parsed.activeBoardId) ? parsed.activeBoardId : boards[0].id;
    return { activeBoardId: act, boards };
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
    }
  }
  window.addEventListener('pagehide', flushNativeSync);
  window.addEventListener('beforeunload', flushNativeSync);

  function persist() {
    try {
      const compact = {
        activeBoardId: store.activeBoardId,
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

    // 2. Check native Prowseir disk-persisted multi-board store (survives auto-delete cache!)
    try {
      const stEl = document.getElementById('horeyeus-notes-store');
      if (stEl && stEl.textContent && stEl.textContent.trim() !== 'null') {
        const clean = sanitizeStore(JSON.parse(stEl.textContent));
        if (clean) {
          store = clean;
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
          return;
        }
      }
    } catch (_) {}

    const starter = createStarterBoard();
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
        title: clip.title || 'Web Evidence Clip',
        body: clip.body || '',
        url: clip.url || '',
        font: b.defaultFont || 'sans', fontSize: 13, shape: 'banner',
        bg: '#18243a', fg: '#dbeafe', z: ++maxZ, locked: false
      };
      b.elements.push(el);
      selectedIds = new Set([el.id]);
      persist();
      toast('Clipped webpage onto Notes Board!');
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
    const bgColor = b.bgColor || preset.bg;
    ctx.fillStyle = bgColor;
    ctx.fillRect(0, 0, w, h);

    // Subtle detective corkboard grain when corkboard preset is active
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

    // ==================== SCRIPT: MINIMAP AND EDITING ====================
    out << R"N5(
  function drawMinimap() {
    const wrap = document.getElementById('minimap-wrap');
    if (wrap.style.display === 'none') return;
    const b = board();
    const ctx = minimapCanvas.getContext('2d');
    const mw = minimapCanvas.width, mh = minimapCanvas.height;
    ctx.fillStyle = '#0e1118';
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
    ctx.strokeStyle = 'rgba(255,255,255,0.12)';
    ctx.beginPath(); ctx.moveTo(ox, 0); ctx.lineTo(ox, mh); ctx.moveTo(0, oy); ctx.lineTo(mw, oy); ctx.stroke();

    // Links
    b.links.forEach((l) => {
      const a = b.elements.find((e) => e.id === l.from);
      const c = b.elements.find((e) => e.id === l.to);
      if (!a || !c) return;
      ctx.strokeStyle = l.color || '#d63638';
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(ox + (a.x + a.w / 2) * scale, oy + (a.y + a.h / 2) * scale);
      ctx.lineTo(ox + (c.x + c.w / 2) * scale, oy + (c.y + c.h / 2) * scale);
      ctx.stroke();
    });

    // Elements
    b.elements.forEach((e) => {
      ctx.fillStyle = selectedIds.has(e.id) ? '#d4af37' : '#8fa3c7';
      ctx.fillRect(ox + e.x * scale, oy + e.y * scale, Math.max(3, e.w * scale), Math.max(3, e.h * scale));
    });

    // Viewport rectangle
    const r = stageWrap.getBoundingClientRect();
    const vx = (-r.width / 2 - cam.x) / cam.zoom;
    const vy = (-r.height / 2 - cam.y) / cam.zoom;
    const vw = r.width / cam.zoom;
    const vh = r.height / cam.zoom;
    ctx.strokeStyle = 'rgba(52, 211, 153, 0.85)';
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
      // Classic TV detective yarn sag (catenary approximation)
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
    pin.title = 'Click pin to connect red string to another element';
    pin.addEventListener('pointerdown', (ev) => {
      ev.stopPropagation();
      handlePinClick(el.id);
    });
    div.appendChild(pin);

    const bar = document.createElement('div');
    bar.className = 'el-drag-bar';
    bar.innerHTML = `<span class="el-type-pill">${escHtml(el.type)}${el.locked ? ' [LOCKED]' : ''}</span><span class="el-type-pill">(${Math.round(el.x)}, ${Math.round(el.y)})</span>`;
    div.appendChild(bar);

    const titleIn = document.createElement('input');
    titleIn.className = 'el-title-in';
    titleIn.value = el.title || '';
    titleIn.placeholder = el.type === 'mindmap' ? 'Mindmap concept...' : 'Title...';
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
      img.alt = el.title || 'Board Image';
      wrap.appendChild(img);
      const cap = document.createElement('input');
      cap.className = 'el-title-in';
      cap.style.fontSize = '0.82em';
      cap.style.fontWeight = '400';
      cap.value = el.body || '';
      cap.placeholder = 'Photo caption / detective note...';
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
          txt.type = 'text'; txt.value = it.text || '';
          txt.addEventListener('pointerdown', (e) => e.stopPropagation());
          txt.addEventListener('input', () => { it.text = txt.value; persist(); });
          const rm = document.createElement('button');
          rm.className = 'btn sm'; rm.textContent = 'x';
          rm.addEventListener('pointerdown', (e) => e.stopPropagation());
          rm.addEventListener('click', () => { pushUndo(); el.items.splice(idx, 1); persist(); renderItems(); });
          row.append(cb, txt, rm);
          list.appendChild(row);
        });
        const addBtn = document.createElement('button');
        addBtn.className = 'btn sm'; addBtn.textContent = '+ Add Task';
        addBtn.addEventListener('pointerdown', (e) => e.stopPropagation());
        addBtn.addEventListener('click', () => {
          pushUndo();
          if (!el.items) el.items = [];
          el.items.push({ text: 'New task', done: false });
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
      bodyIn.placeholder = el.type === 'mindmap' ? 'Details...' : 'Write your notes here...';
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
      toast('Now click another element (or its pin) to connect red string...');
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
    const style = (defStyleEl && defStyleEl.value) ? defStyleEl.value : 'string';
    const defColor = style === 'mindmap' ? '#d4af37' : (style === 'arrow' ? '#38bdf8' : '#d63638');
    const lk = { id: uid('lk'), from: connectFromId, to: elId, style, color: defColor, label: '' };
    b.links.push(lk);
    connectFromId = null;
    selectedIds.clear();
    selectedLinkId = lk.id;
    persist();
    renderLinks();
    renderSelectionOnly();
    drawMinimap();
    toast('Connected elements with detective string!');
  }

  function renderNodes() {
    const b = board();
    nodesLayer.innerHTML = '';
    b.elements.forEach((el) => {
      if ((el.z || 1) > maxZ) maxZ = el.z || 1;
      nodesLayer.appendChild(createElementDom(el));
    });
  }

  function renderOrganizerList() {
    const b = board();
    const q = (document.getElementById('el-search-in').value || '').trim().toLowerCase();
    const listEl = document.getElementById('el-list');
    document.getElementById('el-count').textContent = `${b.elements.length} el · ${b.links.length} lnk`;
    const filtered = b.elements.filter((e) =>
      !q || (e.title || '').toLowerCase().includes(q) || (e.body || '').toLowerCase().includes(q) || (e.type || '').includes(q)
    );
    listEl.innerHTML = filtered.map((e) => {
      const sel = selectedIds.has(e.id) ? ' selected' : '';
      return `<div class="el-row${sel}" data-nav-el="${e.id}">
        <div class="el-row-main">
          <div class="el-row-title">${escHtml(e.title || ('Untitled ' + e.type))}</div>
          <div class="el-row-meta">${escHtml(e.type.toUpperCase())} &middot; (${Math.round(e.x)}, ${Math.round(e.y)})</div>
        </div>
        <div class="el-row-acts">
          <button type="button" data-ord-up="${e.id}" title="Move Up">&uarr;</button>
          <button type="button" data-ord-dn="${e.id}" title="Move Down">&darr;</button>
        </div>
      </div>`;
    }).join('') || '<div style="font-size:11px;color:var(--ui-muted);padding:6px;">No matching elements.</div>';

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
        badge.textContent = 'STRING LINK';
        document.getElementById('link-style-in').value = lk.style || 'string';
        document.getElementById('link-label-in').value = lk.label || '';
        const sw = document.getElementById('link-swatches');
        sw.innerHTML = LINK_COLORS.map((c) => `<div class="swatch ${lk.color === c ? 'active' : ''}" style="background:${c}" data-lk-col="${c}"></div>`).join('');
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
      badge.textContent = selList.length > 1 ? `${selList.length} SELECTED` : el.type.toUpperCase();
      document.getElementById('el-font-in').value = el.font || 'sans';
      document.getElementById('el-fsize-in').value = el.fontSize || 14;
      document.getElementById('el-fsize-val').textContent = String(el.fontSize || 14);
      document.getElementById('el-shape-in').value = el.shape || 'box';
      document.getElementById('btn-lock-el').textContent = el.locked ? 'Unlock Pos' : 'Lock Pos';
      const sw = document.getElementById('el-swatches');
      sw.innerHTML = CARD_SWATCHES.map((c, idx) =>
        `<div class="swatch ${el.bg === c.bg ? 'active' : ''}" style="background:${c.bg}" title="${c.name}" data-el-sw="${idx}"></div>`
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
    badge.textContent = 'NONE';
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
      opt.textContent = x.name || 'Case Board';
      opt.selected = (x.id === b.id);
      sel.appendChild(opt);
    });
    document.getElementById('board-name-in').value = b.name || '';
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
      note:      { w: 240, h: 155, title: 'New Note', body: '', shape: 'box', bg: '#1e2432', fg: '#eaf0fb' },
      mindmap:   { w: 220, h: 86,  title: 'Mindmap Idea', body: '', shape: 'pill', bg: '#18243a', fg: '#dbeafe' },
      image:     { w: 270, h: 220, title: 'Evidence Photo', body: '', shape: 'box', bg: '#f5efe6', fg: '#1f1b16' },
      checklist: { w: 235, h: 165, title: 'Checklist', items: [{ text: 'First step', done: false }], shape: 'box', bg: '#1e2432', fg: '#eaf0fb' },
      clip:      { w: 275, h: 145, title: 'Evidence Clip', body: 'Paste source quote or summary...', url: 'https://', shape: 'banner', bg: '#331a1f', fg: '#fde2e4' }
    }[type] || { w: 230, h: 140, title: 'Note', body: '', shape: 'box', bg: '#1e2432', fg: '#eaf0fb' };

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
    if (!parent) { toast('Select a node first to spawn a child branch.'); return; }
    const existingChildren = b.links.filter((l) => l.from === parent.id).length;
    const angle = (-0.65 + existingChildren * 0.45);
    const nx = round1(parent.x + parent.w + 95);
    const ny = round1(parent.y + Math.sin(angle) * 165 + existingChildren * 36);
    const child = addElement('mindmap', {
      x: nx, y: ny, title: 'Branch ' + (existingChildren + 1),
      shape: parent.shape === 'box' ? 'pill' : parent.shape,
      bg: parent.bg, fg: parent.fg, font: parent.font
    });
    b.links.push({ id: uid('lk'), from: parent.id, to: child.id, style: 'mindmap', color: '#d4af37', label: '' });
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
    persist(); renderAll(); toast('Tidied connected mindmap branches!');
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
        toast('Image imported & embedded offline!');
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
    cam.zoom = clamp(Math.min(r.width / bw, r.height / bh), 0.2, 1.4);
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
    toast('Downloaded standalone interactive Note Page (.html)!');
  }

  function exportMarkdownOutline() {
    const b = board();
    const lines = ['# ' + (b.name || 'Prowseir Detective Notes'), '', '> Sparse coordinates relative to center `(0, 0)`', ''];
    b.elements.forEach((e) => {
      lines.push(`## [${(e.type || 'note').toUpperCase()}] ${e.title || 'Untitled'} — \`(${Math.round(e.x)}, ${Math.round(e.y)})\``);
      if (e.type === 'checklist' && Array.isArray(e.items)) {
        e.items.forEach((it) => lines.push(`- [${it.done ? 'x' : ' '}] ${it.text || ''}`));
      } else if (e.body) {
        lines.push(e.body);
      }
      if (e.url) lines.push(`- Source: ${e.url}`);
      lines.push('');
    });
    if (b.links.length) {
      lines.push('## Detective Connections');
      b.links.forEach((l) => {
        const a = b.elements.find((x) => x.id === l.from);
        const c = b.elements.find((x) => x.id === l.to);
        if (a && c) lines.push(`- **${a.title || a.id}** --(${l.label || l.style || 'string'})--> **${c.title || c.id}**`);
      });
    }
    triggerDownload(new Blob([lines.join('\n')], { type: 'text/markdown;charset=utf-8' }), safeSlug(b.name) + '.md');
    toast('Exported Markdown Outline (.md)!');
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
    let body = `<rect x="${minX}" y="${minY}" width="${vw}" height="${vh}" fill="${escHtml(b.bgColor || '#14171f')}"/>`;
    b.links.forEach((l) => {
      const a = b.elements.find((e) => e.id === l.from), c = b.elements.find((e) => e.id === l.to);
      if (!a || !c) return;
      const geo = linkPathData(a, c, l.style || 'string');
      const dash = l.style === 'dashed' ? 'stroke-dasharray="7 6"' : '';
      body += `<path d="${geo.d}" fill="none" stroke="${escHtml(l.color || '#d63638')}" stroke-width="2.6" ${dash}/>`;
      if (l.label) body += `<text x="${geo.lx}" y="${geo.ly - 4}" fill="#ffffff" font-size="11" font-family="sans-serif" text-anchor="middle">${escHtml(l.label)}</text>`;
    });
    b.elements.forEach((e) => {
      const rx = e.shape === 'pill' ? 32 : (e.shape === 'oval' ? e.w / 2 : 6);
      body += `<rect x="${e.x}" y="${e.y}" width="${e.w}" height="${e.h}" rx="${rx}" fill="${escHtml(e.bg || '#1e2432')}" stroke="rgba(255,255,255,0.22)"/>`;
      body += `<circle cx="${e.x + e.w / 2}" cy="${e.y - 1}" r="6" fill="#d63638" stroke="#fff" stroke-width="1"/>`;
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
    if (!built) { toast('Add at least one element first.'); return; }
    const img = new Image();
    img.onload = () => {
      const cv = document.createElement('canvas');
      cv.width = Math.min(4096, built.vw * 2); cv.height = Math.min(4096, built.vh * 2);
      const ctx = cv.getContext('2d');
      ctx.scale(cv.width / built.vw, cv.height / built.vh);
      ctx.drawImage(img, 0, 0);
      cv.toBlob((blob) => { if (blob) triggerDownload(blob, safeSlug(board().name) + '.png'); toast('Exported cropped PNG (zero empty space)!'); });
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
    nb.name = 'Board #' + (store.boards.length + 1);
    nb.elements = []; nb.links = [];
    store.boards.push(nb); store.activeBoardId = nb.id;
    selectedIds.clear(); selectedLinkId = null; cam = { x: 0, y: 0, zoom: 1 };
    persist(); renderAll(); toast('Created new infinite board!');
  });
  document.getElementById('btn-del-board').addEventListener('click', () => {
    if (store.boards.length <= 1) { toast('Cannot delete the only board.'); return; }
    store.boards = store.boards.filter((x) => x.id !== board().id);
    store.activeBoardId = store.boards[0].id;
    selectedIds.clear(); selectedLinkId = null;
    persist(); renderAll();
  });
  document.getElementById('board-select').addEventListener('change', (e) => {
    store.activeBoardId = e.target.value;
    selectedIds.clear(); selectedLinkId = null;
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
    const url = prompt('Enter Image URL (https://... or data:image/...):');
    if (url && url.trim()) addElement('image', { src: url.trim(), title: 'Linked Image' });
  });

  function setConnectMode(on) {
    connectMode = on; connectFromId = null;
    const btn = document.getElementById('btn-connect');
    btn.classList.toggle('active', on);
    btn.textContent = on ? 'Connect Red String (C): ON (Click 2 Items)' : 'Connect Red String (C): OFF';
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
    toast('Saved compact sparse .pnote.json!');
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
        persist(); renderAll(); fitAll(); toast('Imported board!');
      } catch (_) { toast('Invalid .pnote.json or .html note file.'); }
    };
    r.readAsText(f); e.target.value = '';
  });
  document.getElementById('btn-exp-svg').addEventListener('click', () => {
    const built = buildTightSvg();
    if (!built) { toast('Add at least one element first.'); return; }
    triggerDownload(new Blob([built.svg], { type: 'image/svg+xml' }), safeSlug(board().name) + '.svg');
    toast('Exported cropped SVG (zero empty space)!');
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
