# HOREYEUS BASE — Free No-AI High-Contrast C++ Browser

`by roman a. s. arco`

**Horeyeus Base** is the free, fast, **100% AI-free** base browser edition of Horeyeus, built on the scalable Horeyeus Beta UI architecture with zero AI modules, zero Clearview Atlas telemetry/taxonomies, and zero paywalls.

## Features

- **100% No AI**: Completely stripped of all local AI engines, fact-checkers, DOM scrapers, and external HTTP API clients (does not even link `libcurl`).
- **7 High-Contrast Themes**: Live switching between `obsidian`, `oled`, `light`, `cyberpunk`, `solarized`, `emerald`, and `crimson` via `:theme`, the `THEME` toolbar button, the `SHIELD` sidebar, or the Home page — persisted in `~/.local/share/horeyeus-base/config.ini`.
- **Ephemeral Privacy Shield & Auto-Delete Cache**:
  - Every session runs in an isolated runtime directory (`/tmp/horeyeus-base-session-<pid>`).
  - **Cache ALWAYS auto-deletes on close/exit/signal** (and on demand via `:c`).
  - Live `SHIELD T:x C:y` toolbar button + toggleable Privacy & Theme sidebar.
- **Vim-Style `:` Bottom Command Prompt**:
  - `:s` — Save browsing data (cookies, storage, tabs) without saving cache
  - `:rt` — Remove trackers only (tracker cookies, tracker storage, DOM trackers) & enable ITP + 3rd-party cookie blocking
  - `:rc` — Remove all cookies across every domain
  - `:c` — Purge cache immediately
  - `:theme [name]` — Cycle or select any of the 7 themes
  - `:engine <ddg|wikipedia|scholar|brave|startpage>` — Change default search engine
  - `:b` / `:bms` — Bookmark current page / open Bookmarks (`horeyeus://bookmarks/`)
  - `:find <text>` — Find in page (`Ctrl+F`)
  - `:zoom <pct>` — Set per-tab zoom (`Ctrl++` / `Ctrl+-` / `Ctrl+0`)
  - `:q` — Quit cleanly and auto-delete cache
- **Everyday Browser Usability**:
  - Scrollable multi-tab strip, reopen closed tab (`Ctrl+Shift+T`), `Ctrl+Tab` / `Ctrl+1..9` navigation.
  - Native Find-in-Page (`Ctrl+F`), HTTPS/LOCAL security badge, smart omnibox search bangs (`?w`, `?s`, `?b`, `?ddg`).
  - Cross-platform native engines: **Linux** (GTK3 + WebKit2GTK 4.1), **macOS** (Cocoa + WKWebView), and **Windows** (Win32 + WebView2).

## Build, Test & Run (Linux)

```bash
make -j4
make test
./horeyeus-base
```

To build a portable release tarball:

```bash
make package VERSION=2.2.0   # needs Go (go:// and goudp:// parts)
```

## Finding code

`make legend` (needs GHC) builds `build/legend`, a map of the code read from the source on every run:

```bash
build/legend                   # every file: number, lines, what it is for
build/legend P1                # sections of a file with line ranges (P1..P14 or part of a path)
build/legend P1 bookmarks      # functions and types of matching sections; `all` = whole file
build/legend find tor proxy    # files, sections and symbols whose name or description has every word
make legend-check              # fails when a symbol has no description or a description has no code
```

Descriptions live in `scripts/legend/Descriptions/*.hs`, keyed by symbol name; `build/legend missing` lists what
still needs one. Section markers in the source have one form: `// ==================== NAME ====================`.

## License

Freeware for personal & non-commercial use ($0) — Copyright © 2026 Roman A. S. Arco (`by roman a. s. arco`). See [LICENSE](LICENSE) for full terms and Author's Rights clause.
