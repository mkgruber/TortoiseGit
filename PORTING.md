# TortoiseGit Cross-Platform Port — Shared Architecture (Phase 1)

> **How to use this file:** You are one of three agents working in parallel on three independent clones of this repository, each opening its own pull request against `master`. This file is shared verbatim across all three clones. Commit it **unmodified** as part of your first commit. Do not edit it on your branch.

## 1. Goal

Port TortoiseGit so it is runnable cross-platform, with **Linux as the primary Phase 1 target**. The Windows codebase (MFC/ATL/Win32, `src/**`, `Languages/**`, Visual Studio solutions) stays untouched and keeps building on Windows. All port work happens in a new, additive `port/` tree plus new CI workflow files.

## 2. Why a new `port/` tree

- Upstream is deeply tied to MFC/Win32 (shell extension, overlay icons, MSVC-only). Refactoring in place would break the Windows build and make parallel work impossible.
- An additive tree allows three parallel PRs with zero file overlap, each independently buildable and testable.
- After Phase 1 merges, later phases can consolidate shared code (see §9).

## 3. Component map (Windows → cross-platform)

Phase 1 mirrors the upstream architecture (read `architecture.txt` at the repo root): the shell layer implements no git features — it launches the GUI app with command-line commands, exactly as `TortoiseShell*.dll` launches `TortoiseProc.exe`. The GUI app shells out to `git` for repository operations, exactly as `TortoiseProc.exe` shells out to git.exe.

| Windows component | Role | Phase 1 replacement | Owner |
|---|---|---|---|
| `TortoiseProc.exe` | main GUI, all dialogs, calls git.exe | `port/app` — Qt 6 Widgets application `tortoisegit` | Agent 2 |
| `TortoiseShell*.dll` | Explorer context menu + overlays | `port/shell` — Nautilus/Nemo (nautilus-python) + Dolphin servicemenus | Agent 3 |
| `src/Git`, `src/Utils` logic | git plumbing, parsing, helpers | `port/core` — C++ library `libtgitcore` + CLI `tgit` | Agent 1 |
| `TGitCache.exe` | status cache | Phase 2 (inotify daemon / libgit2 status service) | — |
| `TortoiseMerge/Blame/IDiff/UDiff` | satellite tools | Phase 2+ | — |

## 4. File ownership (conflict-free parallel PRs)

| Path | Owner |
|---|---|
| `PORTING.md`, `TESTENV.md` | shared — committed **verbatim, identical content** by all three agents (clean add/add merge) |
| `port/core/**`, `port/docker/**`, `.github/workflows/port-core.yml` | Agent 1 |
| `port/app/**`, `.github/workflows/port-app.yml` | Agent 2 |
| `port/shell/**`, `port/packaging/**`, `docs/port/INSTALL-LINUX.md`, `.github/workflows/port-shell.yml` | Agent 3 |

Rules:
- Never modify files owned by another agent.
- Never modify anything outside your ownership table above (in particular: nothing in `src/**`, `Languages/**`, existing project files, or `master`).
- Keep your `TASK.md` out of git: run `echo "TASK.md" >> .git/info/exclude` in your clone (do **not** edit `.gitignore`).

## 5. The `tortoisegit` CLI contract (shell ↔ app interface)

Binary name: `tortoisegit` (built from `port/app`). It accepts **both** syntaxes:

- Windows-style, like TortoiseProc: `/command:commit /path:/home/user/repo`
- POSIX-style: `--command commit --path /home/user/repo`

Commands (Phase 1): `about`, `commit`, `log`, `sync`, `settings`.
No arguments → About dialog (mirrors TortoiseProc). `--help` → usage text. `--version` → version string. Exit codes: `0` success, `1` git/runtime error, `2` usage error.

Agent 3's shell integration targets this contract and degrades gracefully if the binary is not installed. If Agent 2 must deviate, the deviation and reason are documented in `port/app/README.md` — not in this shared file.

## 6. Git access strategy (Phase 1)

- The GUI app (`port/app`) invokes the `git` CLI via `QProcess`. This intentionally mirrors upstream (`TortoiseProc` calls git.exe). Credentials, ssh, hooks and aliases keep working unchanged.
- `port/core` uses **libgit2** for repository discovery, status, revwalk, index/commit and config, plus `git` CLI wrappers for fetch/pull/push and for anything where libgit2 semantics diverge (document each such choice in the header docs).
- The shell integration never implements git features; it only does worktree detection (`git rev-parse --show-toplevel`) and launching `tortoisegit`.

## 7. Build & test conventions

- C++17; CMake ≥ 3.16 (Debian/Ubuntu friendly). Each component is a **standalone CMake project**: `cmake -S port/<component> -B <builddir>`. There is **no** root-level CMake file in Phase 1.
- Qt 6 Widgets for the app (rationale: C++ like the MFC original, genuinely cross-platform including Windows/macOS for later phases, first-class CMake support).
- No third-party downloads at configure time; use system packages only (see `TESTENV.md`).
- Tests: Catch2 v3 (`port/core`), Qt Test with `QT_QPA_PLATFORM=offscreen` (`port/app`), pytest + shellcheck + desktop-file-utils (`port/shell`). Everything registers with CTest where applicable and passes headless (no X server).
- Build with `-Wall -Wextra`; do not enable warnings-as-errors.

## 8. Branch / PR workflow (all agents)

1. Work only in your own clone. Create your branch from `master`: `port/<component>-phase1`.
2. First commit: `PORTING.md` + `TESTENV.md` verbatim (and your component docs). Then your work, in clean, small commits.
3. Verify locally per `TESTENV.md` (WSL Debian 13) **before** pushing.
4. Push your branch to `origin` (the fork `mkgruber/TortoiseGit`). Never push `master`. Never force-push. Never touch another branch.
5. Open a PR: base `master`, head `port/<component>-phase1` — see `TESTENV.md` §4 for the exact procedure.
6. Your CI workflow must be green on the PR. If it fails, fix on your branch and push again (append commits, never rewrite history).

## 9. Phase 2+ roadmap (context only — out of scope now)

Status cache daemon (TGitCache port, inotify + libgit2), TortoiseMerge/Blame/UDiff ports (Qt), DBus IPC between shell and app, i18n reusing `Languages/*.po`, overlay icons (Nautilus emblem API), Windows/macOS builds of the new application, AppImage/Flatpak packaging, consolidating `port/app` and `port/shell` onto `libtgitcore`.
