# GEMINI.md — Prowseir Base (Tier 1 Free No-AI) Operating Manual for Gemini / Antigravity

## 1. Always-On Prowseir Launch Todo Reminder

IMPORTANT — ACTIVE USER REMINDER RULE:
Until the user explicitly tells you to stop reminding them:
1. Read `/home/noxer/gemini/prowseir/LAUNCH_TODO.md` (if present on disk and not already read in the current turn).
2. If any unchecked (`- [ ]`) items remain, ALWAYS include a concise **"Prowseir Launch Todo Reminder"** section at the end of every response listing the remaining unchecked items.
3. If the user reports completing an item, immediately update `/home/noxer/gemini/prowseir/LAUNCH_TODO.md` to mark it `[x]`.
4. Only remove this rule (from both `GEMINI.md` and `AGENTS.md` in `prowseir-base/` and `/home/noxer/gemini/prowseir/`) when the user explicitly asks to turn reminders off.

---

## 2. 5-Cycle Push/Update Approval Policy & Tracker

- Always run `make -j4 && make test` (`41/41` passing) before pushing.
- Check `/home/noxer/gemini/prowseir/.agent_push_state.json` (`push_count`, `ask_every = 5`):
  - Cycles **1–4** (`(push_count + 1) % 5 != 0`): pre-authorized to approve `git push` / `gh workflow run` and increment `push_count`.
  - Every **5th** cycle (`(push_count + 1) % 5 == 0`): **STOP and ask the user for explicit approval** first.
- Update `/home/noxer/gemini/prowseir/marketing/prowseir_tracker.csv` + `python3 /home/noxer/gemini/prowseir/scripts/tracker.py render` for Base milestones/marketing/ideas (Google Sheets sync is manual-only, never automatic).

---

## 3. Tier 1 (Prowseir Base) Scope & Cross-Platform Rules

- **Repo**: `botsConfig/prowseir-base` (PRIVATE) — Tier 1 Free (`$0`), **100% No-AI**.
- **Keep Base lean**: Do NOT add AI, Clearview Atlas, Tab Isolation, Tor Mode, Window Scale Changer, or JS Blocker here (those live in `../prowseir-privacy/` and `../prowseir-betarevision/`).
- **Cross-platform invariants**:
  - Keep `namespace prowseir` and `public: struct Impl;` in the `#else` branch of `src/browser_ui.hpp`.
  - Use `prowseir::platform::temp_root_dir()` in `tests/test_suite.cpp`.
  - Keep `scripts/installers/{prowseir.iss,build_macos_pkg.sh}` synced with `../scripts/installers/`.
  - Keep `.github/workflows/release.yml` on `macos-latest` (`arm64` + `x86_64` `.pkg`) and `windows-latest` (`Prowseir-Base-Setup-x64.exe`).
- **Verify**: `make -j4 && make test` (expect 0 warnings, `41/41` passing).
