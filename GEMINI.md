# GEMINI.md — Horeyeus Base (Tier 1 Free No-AI) Operating Manual for Gemini / Antigravity

## 1. Always-On Horeyeus Launch Todo Reminder

IMPORTANT — ACTIVE USER REMINDER RULE:
Until the user explicitly tells you to stop reminding them:
1. Read `/home/noxer/horeyeus/horeyeus/LAUNCH_TODO.md` (if present on disk and not already read in the current turn).
2. If any unchecked (`- [ ]`) items remain, ALWAYS include a concise **"Horeyeus Launch Todo Reminder"** section at the end of every response listing the remaining unchecked items.
3. If the user reports completing an item, immediately update `/home/noxer/horeyeus/horeyeus/LAUNCH_TODO.md` to mark it `[x]`.
4. Only remove this rule (from both `GEMINI.md` and `AGENTS.md` in `horeyeus-base/` and `/home/noxer/horeyeus/horeyeus/`) when the user explicitly asks to turn reminders off.

---

## 2. 5-Cycle Push/Update Approval Policy & Tracker

- Always run `make -j4 && make test` (`41/41` passing) before pushing.
- Check `/home/noxer/horeyeus/horeyeus/.agent_push_state.json` (`push_count`, `ask_every = 5`):
  - Cycles **1–4** (`(push_count + 1) % 5 != 0`): pre-authorized to approve `git push` / `gh workflow run` and increment `push_count`.
  - Every **5th** cycle (`(push_count + 1) % 5 == 0`): **STOP and ask the user for explicit approval** first.
- Update `/home/noxer/horeyeus/horeyeus/marketing/horeyeus_tracker.csv` + `python3 /home/noxer/horeyeus/horeyeus/scripts/tracker.py render` for Base milestones/marketing/ideas (Google Sheets sync is manual-only, never automatic).

---

## 3. Tier 1 (Horeyeus Base) Scope & Cross-Platform Rules

- **Repo**: `botsConfig/horeyeus-base` (PRIVATE) — Tier 1 Free (`$0`), **100% No-AI**.
- **Keep Base lean**: Do NOT add AI, Clearview Atlas, Tab Isolation, Tor Mode, Window Scale Changer, or JS Blocker here (those live in `../horeyeus-privacy/` and `../horeyeus-betarevision/`).
- **Cross-platform invariants**:
  - Keep `namespace horeyeus` and `public: struct Impl;` in the `#else` branch of `src/browser_ui.hpp`.
  - Use `horeyeus::platform::temp_root_dir()` in `tests/test_suite.cpp`.
  - Keep `scripts/installers/{horeyeus.iss,build_macos_pkg.sh}` synced with `../scripts/installers/`.
  - Keep `.github/workflows/release.yml` on `macos-latest` (`arm64` + `x86_64` `.pkg`) and `windows-latest` (`Horeyeus-Base-Setup-x64.exe`).
- **Verify**: `make -j4 && make test` (expect 0 warnings, `41/41` passing).
