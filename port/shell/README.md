# port/shell — Linux shell integration (Phase 1)

This component replaces the Windows Explorer shell integration
(`TortoiseShell*.dll` + `TortoiseGitStub*.dll`, see the repo-root
`architecture.txt`) for the Phase 1 Linux port.  Exactly as on Windows, the
shell layer implements **no git features**: it detects whether the selected
item is inside a git worktree (`git rev-parse --show-toplevel`) and launches
the `tortoisegit` GUI app with the CLI contract from PORTING.md section 5:

    tortoisegit --command <command> --path <worktree-root>

Phase 1 commands: `about`, `commit`, `log`, `sync`, `settings`.

## What is in here

| Path | Purpose |
|---|---|
| `nautilus/tortoisegit_nautilus.py` | nautilus-python (GObject introspection, **Nautilus 4.0**) context-menu extension for GNOME Files; also loads under Nemo via its Nemo 3.0 typelibs. Adds a "TortoiseGit" submenu to the file and background context menus, only inside git worktrees. |
| `servicemenus/org.tortoisegit.servicemenu.desktop` | XDG/KDE servicemenu for Dolphin and Konqueror: a `TortoiseGit` submenu (`X-KDE-Submenu`, `X-KDE-Priority=TopLevel`) with the same five commands for directories. |
| `bin/tortoisegit-menu.sh` | shared POSIX launcher helper: resolves the worktree(s) for the given path(s) and starts `tortoisegit`; used by the servicemenu and usable by any other launcher. shellcheck-clean. |
| `scripts/wsl-run-tests.sh` | runs the full local test cycle inside the WSL Debian 13 test machine (TESTENV.md section 2.2). |
| `tests/` | pytest suite (headless, stubbed gi/Nautilus) + a smoke test against the real Nautilus 4.0 bindings when available. |

## How it works

* **Nautilus/Nemo** (`tortoisegit_nautilus.py`): implements
  `Nautilus.MenuProvider` — `get_file_items` / `get_background_items` (and the
  `_full` variants nautilus-python dispatches to; Nautilus 4.0 passes
  `(files)` / `(folder)`, older bindings pass a window argument first, which
  is why the methods use `*args` and take the last argument).  The submenu is
  built from `Nautilus.MenuItem`/`Nautilus.Menu` model objects; activating an
  entry starts the app detached (`subprocess.Popen(..., start_new_session=True)`).
  Worktree detection runs `git -C <dir> rev-parse --show-toplevel` with a 5 s
  timeout and caches the result per directory (positive and negative), so
  right-clicks never block the file manager.  If `tortoisegit` is not on PATH
  the entries are shown **disabled** instead of disappearing (graceful
  degradation — the app comes from `port/app`, a separate PR).
* **Dolphin/Konqueror** (servicemenu): servicemenus are static XDG entries and
  cannot check for worktrees, so they appear for every directory; the
  `Exec=tortoisegit-menu.sh <command> %F` actions perform the worktree check
  at click time and report through `notify-send` (or stderr) when a path is
  not a worktree or the app is missing.
* **Install locations** (researched, current): user
  `~/.local/share/nautilus-python/extensions/` (Nautilus),
  `~/.local/share/nemo-python/extensions/` (Nemo),
  `~/.local/share/kio/servicemenus/` (Plasma 6) and
  `~/.local/share/dolphin/servicemenus/` (Dolphin >= 20.04); system-wide
  equivalents live below `/usr/local/share/`.  The legacy
  `~/.local/share/kservices5/ServiceMenus/` location (KDE < 20.04) is why the
  file keeps `X-KDE-ServiceTypes=KonqPopupMenu/Plugin`.
  `port/packaging/install.sh` copies everything into place.

## Install / uninstall

See `port/packaging/install.sh` (`--system` for a system-wide install) and the
end-user guide `docs/port/INSTALL-LINUX.md`.

## Build & test

There is nothing to compile — this component is pure Python 3 / shell / XDG
data.  To run the full test cycle (shellcheck, `sh -n`,
`desktop-file-validate`, pytest) on the local WSL Debian 13 machine:

    MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent3/port/shell/scripts/wsl-run-tests.sh

From any other Linux shell: `sh port/shell/scripts/wsl-run-tests.sh`.
The same checks run in CI (`.github/workflows/port-shell.yml`).

The pytest suite is headless: `gi`/`Nautilus` are injected as fakes
(`tests/conftest.py`), so it needs no GNOME installation.  When the real
Nautilus 4.0 typelibs *are* present (as in the WSL test machine),
`tests/test_real_gi_smoke.py` additionally exercises the extension against
the real bindings: real `GObject` interface registration, real
`Nautilus.MenuItem`/`Menu` construction, real `activate` signal and a real
`git` worktree probe, launching a stub `tortoisegit` binary from `PATH`.

Test focus: menu construction (labels, order, enable state), worktree
detection against real fixture repositories, the CLI-conform launch argv,
graceful degradation without the app, the launcher helper end to end, the
packaging scripts (sandboxed HOME / `--prefix`), and structural validation of
the .desktop files (`desktop-file-validate` applies to the application entry;
KDE `Type=Service` servicemenus are KDE extensions outside the Desktop Entry
Specification and are validated structurally — verified with
desktop-file-utils 0.28).

## Scope limits (Phase 1)

* No overlay icons (upstream: TGitCache.exe) — Phase 2.
* No status cache daemon, no DBus IPC — Phase 2.
* No i18n of the menu labels — reusing `Languages/*.po` is a later phase.
* Only the five Phase 1 commands; the app itself comes from `port/app`.
