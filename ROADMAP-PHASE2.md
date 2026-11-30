# TortoiseGit Port — Phase 2 Roadmap & Contracts (Feature Parity)

> **How to use this file:** You are one of several agents working in parallel on independent clones of this repository, each opening its own pull request against `master`. This file is the shared Phase-2 contract. Commit it **verbatim, unmodified** as part of your first commit. Do not edit it on your branch. Your detailed scope is in your clone's `TASK-PHASE2.md` (untracked, never committed).

## 1. Goal

Gradually reach feature parity with TortoiseGit for Windows, Linux-first, without regressing anything from Phase 1. Phase 1 delivered: `port/core` (libtgitcore + `tgit`), `port/app` (Qt6 `tortoisegit`, commands about/commit/log/sync/settings), `port/shell` + `port/packaging` (Nautilus/Nemo/Dolphin menus, distro packages, release automation).

## 2. Parity gap → wave map

| Windows feature | Phase 1 state | Wave |
|---|---|---|
| TortoiseProc: clone, switch/checkout, merge, rebase, revert, cleanup, resolve, tags, stash, rename, ignore, add/remove, export, submodule basics | missing | **A** (app expansion) |
| src/Git + TortoiseProc git plumbing for the above (tags, reflog, refs, mv, ignore, export, clone, merge/rebase state, conflicts, submodules, worktrees) | missing | **A** (core expansion) |
| TortoiseUDiff.exe (unified diff viewer) | missing | **A** (tools) |
| TortoiseIDiff.exe (image diff) | missing | **A** (tools) |
| TGitCache.exe status cache daemon | missing | **A** (cache daemon) |
| Nautilus overlay icons (TortoiseShell overlays) | missing | **B** (needs cache) |
| Shell menu expansion to new commands | 5 commands | **B** |
| Revision graph dialog (log graph lanes) | table only | **B** |
| TortoiseBlame.exe blame viewer + app integration | missing | **B** |
| App integration of udiff/idiff/blame launchers | missing | **B** |
| i18n (Languages/*.po → Qt translations, language setting) | English only | **B/C** |
| TortoiseMerge.exe (merge/conflict editor) | missing | **C** |
| IBugTraqProvider bug-tracker hooks in commit dialog | missing | **C** |
| Settings breadth parity (hooks UI, log cache, overlays tuning) | partial | **C** |
| Packages shipping the new binaries; AppImage; openSUSE when Qt6 devel ships | packages cover phase-1 set | **C** |
| Windows/macOS CI builds of the Qt app + core (cross-platform promise) | CI is Linux-only | **C** (stretch) |
| GitWCRev, TortoisePlink/SshAskPass, crash reporting | N/A on Linux (native ssh) / skipped — documented, not ported | — |

Waves run sequentially (A, then B, then C); tasks inside a wave run in parallel. Wave B/C briefs will be issued when Wave A merges.

## 3. Wave A ownership (conflict-free parallel PRs)

| Path | Owner |
|---|---|
| `ROADMAP-PHASE2.md` | shared — committed verbatim by all (identical content → clean add/add merge) |
| `port/core/**`, `.github/workflows/port-core.yml` | Core agent |
| `port/cache/**`, `.github/workflows/port-cache.yml` | Cache agent |
| `port/udiff/**`, `port/idiff/**`, `.github/workflows/port-tools.yml` | Tools agent |
| `port/app/**`, `.github/workflows/port-app.yml` | App agent |

Rules: never modify another owner's paths; nothing in `src/**`, `Languages/**`, existing project files, `.gitignore`, `docs/port/**`, `port/shell/**`, `port/packaging/**` (those are Wave B/C). `PORTING.md`/`TESTENV.md` stay unchanged.

## 4. Dependency & branching rules (differs from Phase 1 — read carefully)

- All Wave-A branches fork from current `master` (tip `65f8fe5a070dfc936c94692772dfd69a30282873` or later): `git checkout -b port/<component>-phase2 origin/master`.
- **You may BUILD AGAINST components already merged on master** (e.g., the cache daemon links `libtgitcore` from `port/core` on master; the app keeps using the `git` CLI directly). You may NOT depend on another Wave-A PR's unmerged changes.
- Branch names: `port/core-phase2`, `port/cache-phase2`, `port/tools-phase2`, `port/app-phase2`.
- The app (`port/app`) keeps git access via `QProcess` CLI only (Phase-1 architecture decision, mirrors upstream). New commands extend `GitService` + dialogs. Do NOT switch the app onto libgit2.
- New binaries keep upstream-style lowercase names: `tortoiseudiff`, `tortoiseidiff`, `tgitcache`, and the cache daemon process `tgitcached`.

## 5. Contracts

### 5.1 `tortoisegit` CLI contract v2 (app, Phase 2)

Extends PORTING.md §5 (both syntaxes, exit codes 0/1/2, `--headless`). New commands: `clone` (opens clone dialog; `--url`/`--path` may prefill), `switch` (checkout/switch picker), `merge`, `rebase`, `revert`, `cleanup`, `resolve`, `tag` (tag manager), `stash` (stash manager), `rename` (`--from`/`--to` prefill), `ignore` (`--pattern` prefill), `export`. Prefill flags are a hint, not headless automation: without a display the dialog-capable commands fail with exit 1 unless a `--headless` variant is implemented for them (document which).

### 5.2 Cache query contract (cache agent)

`tgitcache status <path>` prints the same porcelain-v2-equivalent JSON as `tgit status --porcelain` (one object per line, identical keys), but answered from cache (spawns/starts the daemon on demand, XDG_RUNTIME_DIR socket). Exit codes: 0 ok, 1 not a worktree/error, 2 usage. Consumers (Wave B overlays) rely only on this CLI shape.

### 5.3 Tool launcher contract (tools agent)

`tortoiseudiff [file|-]` — unified diff viewer; reads a .diff/.patch file or stdin, exit 0/1/2. `tortoiseidiff <left> <right>` — image comparison. Phase A does NOT wire them into `port/app`/`port/shell` (Wave B does, via these signatures).

### 5.4 Core library growth rules (core agent)

Append-only where feasible: keep existing `libtgitcore` API stable (Phase-1 consumers must not break); new modules use the same `Result<T>` error model; each module documented in headers + README; CLI `tgit` gains matching subcommands.

## 6. Build, test & verification (unchanged from Phase 1 — TESTENV.md still applies)

- WSL Debian 13 via the script-file pattern (LF scripts; `MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/…`); build dirs in `~/build/<component>`; `-j6` cap (up to four agents share the VM).
- libgit2 via pkg-config (`pkg_check_modules(… IMPORTED_TARGET libgit2)` → `PkgConfig::GIT2`); Qt 6 Widgets; Catch2 v3 / Qt Test offscreen; no X server needed.
- Each component: standalone CMake project, README with build/usage/test, deliverable `scripts/wsl-*.sh`, own CI workflow, tests hermetic (temp repos only, local bare `origin` for clone/fetch tests).
- GitHub: `gh` CLI is authenticated and is the write route (connector is read-only on this fork). PR against `master` with What/Why/How-tested. CI must be green on the PR head.
- Reviewer gate: a separate reviewer agent reviews (ownership, contracts, real tests, README) and merges each PR (regular merge commits). The merge guard (author session idle + checks green) applies.

## 7. Versioning & releases during Phase 2

Do not tag releases in Waves A/B. When Wave C lands (new binaries packaged, release workflow matrix extended), the orchestrator will publish `v0.2.0`. Package version strings inside components may carry the target `0.2.0` only if the packaging agent (Wave C) coordinates it — until then keep `0.1.0` untouched.
