# AGENTS.md — Horeyeus Base (Tier 1 Free No-AI) Operating Manual for Codex / GPT

## 1. MANDATORY: Always-On Horeyeus Launch Todo Reminder

**ACTIVE USER RULE — APPLY ON EVERY TURN UNTIL EXPLICITLY DISABLED:**
1. If `/home/noxer/horeyeus/horeyeus/LAUNCH_TODO.md` exists on disk, read it at the start of your session.
2. If any unchecked (`- [ ]`) items remain, **ALWAYS** include a concise **"Horeyeus Launch Todo Reminder"** section at the end of **every** response listing the remaining unchecked items.
3. If the user says they completed one or more items, immediately mark them `[x]` in `/home/noxer/horeyeus/horeyeus/LAUNCH_TODO.md`.
4. Only disable/remove this rule (in both `AGENTS.md` and `GEMINI.md` here and in `/home/noxer/horeyeus/horeyeus/`) when the user explicitly tells you to stop reminding them.

---

## 2. MANDATORY: 5-Cycle Push/Update Approval Policy & Tracker

- Always compile and pass `make -j4 && make test` (41/41 tests) before any push.
- Check `/home/noxer/horeyeus/horeyeus/.agent_push_state.json` (`push_count`, `ask_every = 5`):
  - On cycles **1–4** (`(push_count + 1) % 5 != 0`), you may self-approve `git push` / `gh workflow run` and increment `push_count`.
  - On every **5th** cycle (`(push_count + 1) % 5 == 0`), **STOP and ask the user for explicit approval** first.
- Log finished Base milestones, marketing todos, or explored ideas in `/home/noxer/horeyeus/horeyeus/marketing/horeyeus_tracker.csv` and run `python3 /home/noxer/horeyeus/horeyeus/scripts/tracker.py render` (NEVER auto-sync to Google Sheets).

---

## 3. Tier 1 (Horeyeus Base) Strict Scope & Invariants

- **Repository**: Private repo `botsConfig/horeyeus-base` (Tier 1 — **FREE / $0**).
- **100% No-AI & Base-Only**:
  - Includes: 7 high-contrast themes, multi-tab strip, reopen closed tabs, bookmarks, Find-in-Page, auto-delete cache on exit, Vim `:` privacy prompt (`:s`, `:rt`, `:rc`, `:c`, `:b`), 5 search engines + omnibox bangs.
  - **NEVER** add AI/Clearview Atlas modules or Privacy Tier extras (Tab Isolation, Tor Mode, Window Scale Changer, JS Blocker) here; those belong in `../horeyeus-privacy/` and `../horeyeus-betarevision/`.
- **Cross-Platform Build Invariants**:
  - `src/browser_ui.hpp` (`#else` non-Linux branch) MUST stay inside `namespace horeyeus { ... }` with `struct Impl;` under `public:`.
  - `tests/test_suite.cpp` MUST use `horeyeus::platform::temp_root_dir()` (no hardcoded `/tmp` paths).
  - Keep `scripts/installers/horeyeus.iss` and `scripts/installers/build_macos_pkg.sh` mirrored with the parent `horeyeus` repo.
  - `.github/workflows/release.yml` uses `ubuntu-24.04`, `macos-latest` (`arm64` + `x86_64` `.pkg`), and `windows-latest` (Inno Setup 6 `Horeyeus-Base-Setup-x64.exe`).

## 4. Verification Commands

```bash
make -j4 && make test          # Expect 0 warnings and all 41 unit tests passing
./horeyeus-base                # Local Linux desktop preview
```
