# port/shell — Linux shell integration (Wave B)

This component replaces the Windows Explorer shell integration
(`TortoiseShell*.dll` + `TortoiseGitStub*.dll`, see the repo-root
`architecture.txt`).  Exactly as on Windows, the shell layer implements
**no git features**: it detects whether the selected item is inside a git
worktree (`git rev-parse --show-toplevel`), launches the `tortoisegit`
GUI app with the CLI contracts (PORTING.md section 5 +
ROADMAP-PHASE2.md section 5.1), and — new in Wave B — applies per-file
overlay icons (Nautilus emblems) fed by the `tgitcache` status cache
(ROADMAP-PHASE2.md section 5.2, the binding B3 overlay flow).

Commands (Wave B): `clone` (background of non-worktree directories only)
plus the worktree commands `commit`, `log`, `revisiongraph`, `sync`,
`switch`, `merge`, `rebase`, `revert`, `cleanup`, `resolve`, `tag`, `stash`,
`rename`, `ignore`, `export`, `settings`, `about`.

## What is in here

| Path | Purpose |
|---|---|
| `nautilus/tortoisegit_nautilus.py` | nautilus-python (GObject introspection, **Nautilus 4.0**) extension for GNOME Files; also loads under Nemo via its Nemo 3.0 typelibs. Provides the "TortoiseGit" context submenu (MenuProvider) and the per-file overlay emblems (InfoProvider). |
| `nautilus/tortoisegit_i18n.py` | gettext runtime for Nautilus/Nemo: repository/global `tortoisegit.language` lookup, system-locale fallback, XDG catalog search, modifier-language mapping and translator caching. |
| `i18n/labels.json` | canonical command identifiers, English action labels and upstream lookup aliases shared with the PO/MO and Dolphin generators. |
| `icons/hicolor/scalable/emblems/tgit-*.svg` | the seven overlay emblems (normal/modified/added/deleted/conflicted/untracked/repo-root), installed into the XDG icon dirs by `port/packaging/install.sh`. |
| `servicemenus/org.tortoisegit.servicemenu.desktop` | XDG/KDE servicemenu for Dolphin and Konqueror: a `TortoiseGit` submenu (`X-KDE-Submenu`, `X-KDE-Priority=TopLevel`) with the same commands for directories. |
| `bin/tortoisegit-menu.sh` | shared POSIX launcher helper: resolves the worktree(s) for the given path(s) and starts `tortoisegit`; used by the servicemenu and usable by any other launcher. shellcheck-clean. |
| `scripts/wsl-run-tests.sh` | runs the full local test cycle inside the WSL Debian 13 test machine (TESTENV.md section 2.2). |
| `tests/` | pytest suite (headless, stubbed gi/Nautilus, fake `tgitcache` per the 5.2 contract) + a smoke test against the real Nautilus 4.0 bindings when available. |

## How it works

### Context menu

* **Nautilus/Nemo** (`tortoisegit_nautilus.py`): implements
  `Nautilus.MenuProvider` — `get_file_items` / `get_background_items` (and the
  `_full` variants nautilus-python dispatches to; Nautilus 4.0 passes
  `(files)` / `(folder)`, older bindings pass a window argument first, which
  is why the methods use `*args` and take the last argument).  The submenu is
  built from `Nautilus.MenuItem`/`Nautilus.Menu` model objects in the
  upstream-flavored order (nautilus-python exposes no menu separators, so the
  upstream separator groups appear as ordered blocks).  Activating an entry
  starts the app detached (`subprocess.Popen(..., start_new_session=True)`).
  * **Clone...** appears only on the *background* of a directory that is not
    a worktree (`--command clone --path <clicked-directory>`; the clone
    dialog needs no repository).  A plain file selection outside worktrees
    shows no menu, as in Phase 1.
  * **Rename...** requires exactly one selected file (shown disabled
    otherwise) and passes it via `--from <repo-relative path>`; **Ignore...**
    passes a selected file via `--pattern` (the section 5.1 prefill flags —
    hints, not headless automation).
  * Worktree detection runs `git -C <dir> rev-parse --show-toplevel` with a
    5 s timeout and caches the result per directory (positive and negative),
    so right-clicks never block the file manager.  If `tortoisegit` is not on
    PATH the entries are shown **disabled** instead of disappearing (graceful
    degradation — the app comes from `port/app`).
* **Dolphin/Konqueror** (servicemenu): servicemenus are static XDG entries and
  cannot check for worktrees, so they appear for every directory; the
  `Exec=tortoisegit-menu.sh <command> %F` actions perform the worktree check
  at click time and report through `notify-send` (or stderr) when a path is
  not a worktree or the app is missing.  `clone` skips the worktree check
  (the clicked directory is the clone target).

### Menu languages

The 18 action labels have canonical English msgids in `i18n/labels.json`.
`port/translations/scripts/po2shell.py` imports matching upstream translations,
removes mnemonics, normalizes ellipses and leaves fuzzy, empty, obsolete,
plural or unmatched entries as English fallback. Normal translation builds
produce one `tortoisegit-shell.mo` per manifest language; the explicit
`update_shell_desktop` target regenerates Dolphin's localized `Name[<lang>]`
entries. Command identifiers and launch argv never change.

Nautilus/Nemo read `tortoisegit.language` through `git -C <selected-path>
config --get`, so repository and global settings merge as they do in the app.
An unset, invalid or unavailable selection falls back to the system locale and
then English. Catalogs are searched below `tortoisegit/shell-i18n/` in
`XDG_DATA_HOME` and each `XDG_DATA_DIRS` entry; `Latn`/`Cyrl` locales map to
`@latin`/`@Cyrl`. Translators are cached per process, so restart the file
manager after changing the language. `TORTOISEGIT_SHELL_I18N_DIR` overrides
the catalog root for tests and relocatable setups.

Dolphin servicemenu files are static desktop entries: KDE selects the
`Name[<lang>]` matching its own locale. They do not dynamically read the app's
`tortoisegit.language` override. Missing translations are written as English
localized values, matching the gettext fallback.

### Overlay icons (Wave B — Nautilus emblems)

The binding **B3 overlay flow** (all consumption via the `tgitcache` CLI
only, ROADMAP-PHASE2.md section 5.2):

1. **Registration from the menu-render path.** Rendering the TortoiseGit
   menu inside a worktree spawns `tgitcache register <toplevel>`
   (fire-and-forget, so the menu never waits for the daemon cold start).
   The registration is idempotent on both sides: at most one register
   process per worktree per session.  Emblems therefore activate for
   worktrees the user has opened the TortoiseGit menu in — mirroring the
   upstream status cache, which watches the repositories TortoiseGit has
   been used with.
2. **Per-file emblem queries.** Nautilus asks the `InfoProvider` for file
   info; the provider answers emblems from `tgitcache status <toplevel>` —
   one short-lived snapshot per worktree (`STATUS_TTL_SECONDS`, bounded
   staleness, at most one cache call per info batch).  Emblem refresh
   piggybacks on Nautilus's own info requests: the extension starts no
   watchers, threads or polling loops of its own.
3. **Graceful degradation.** If `tgitcache` is absent, or the worktree is
   not registered (the CLI's exit-1 case): **no overlays, no errors** — the
   emblems simply do not appear, exactly like the disabled menu entries
   when the app is missing.

Emblem mapping (porcelain x/y codes of the cache answer, same semantics as
`tgit status --porcelain`; worst state wins for composite codes and for the
recursive directory aggregation):

| State | Emblem | Codes |
|---|---|---|
| conflicted | `tgit-conflicted` | `UU`, `AA`, `DD` / `unmerged` |
| deleted | `tgit-deleted` | `D` in x or y |
| added (staged, incl. renames/copies) | `tgit-added` | `A`, `R`, `C` in x |
| modified | `tgit-modified` | `M` in x or y |
| untracked | `tgit-untracked` | `??` |
| clean / normal | `tgit-normal` | everything else / not in the answer |
| worktree root | `tgit-repo-root` | the toplevel directory itself |

Ignored files cannot be distinguished from clean ones (the cache contract,
like `git status`, excludes ignored files) and carry the normal emblem.

**Honest scope note:** overlay icons are supported on Nautilus/Nemo
(emblems).  Dolphin overlay icons (a KIO slave) are **out of scope for this
wave** — Dolphin keeps the context menu only.

### Install locations

user `~/.local/share/nautilus-python/extensions/` (Nautilus),
`~/.local/share/nemo-python/extensions/` (Nemo), including the sibling
`tortoisegit_i18n.py` runtime, `~/.local/share/kio/servicemenus/` (Plasma 6)
and `~/.local/share/dolphin/servicemenus/` (Dolphin >= 20.04), plus
`~/.local/share/icons/hicolor/scalable/emblems/` (the `tgit-*` overlay
icons). Shell catalogs install to
`~/.local/share/tortoisegit/shell-i18n/<lang>/LC_MESSAGES/` when the
translations CMake project is installed with the same prefix. System-wide
equivalents live below `/usr/local/share/`. `port/packaging/install.sh` copies
the integration files; `cmake --install` for `port/translations` installs the
catalogs.

## Install / uninstall

See `port/packaging/install.sh` (`--system` for a system-wide install) and
the end-user guide `docs/port/INSTALL-LINUX.md`.

## Build & test

There is nothing to compile — this component is pure Python 3 / shell / XDG
data. The translation tests generate real MO fixtures and therefore require
`msgfmt` (Debian/Ubuntu and Fedora package: `gettext`). To run the full test
cycle (shellcheck, `sh -n`, `desktop-file-validate`, pytest) on the local WSL
Debian 13 machine:

    MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent10/port/shell/scripts/wsl-run-tests.sh

From any other Linux shell: `sh port/shell/scripts/wsl-run-tests.sh`.
The same checks run in CI (`.github/workflows/port-shell.yml`).

The pytest suite is headless: `gi`/`Nautilus` are injected as fakes
(`tests/conftest.py`), and the cache side is covered by a fake `tgitcache`
stub implementing the section 5.2 contract (`register` recorded, `status`
from a configurable answer, exit 1 = unregistered), so it needs no GNOME
installation and no real cache daemon.  When the real Nautilus 4.0
typelibs *are* present (as in the WSL test machine),
`tests/test_real_gi_smoke.py` additionally exercises the extension against
the real bindings: real `GObject` interface registration of both providers,
real `Nautilus.MenuItem`/`Menu` construction, the real `activate` signal,
and the real `update_file_info(file, update_complete)` vfunc shape
returning `(OperationResult, handle)` — verified with python3-nautilus
4.0.1 on Debian 13.

Test focus: menu construction for the eighteen commands (labels, order,
enable states, selections), worktree detection against real fixture
repositories, the CLI-conform launch argv (incl. the rename/ignore
prefill flags), the B3 overlay flow (registration idempotence, per-file
emblem queries, TTL bounds, graceful degradation without the cache),
the emblem mapping for every status code (incl. renames and unmerged
conflicts), the launcher helper end to end, the packaging scripts
(sandboxed HOME / `--prefix`, incl. the emblem icons), and structural
validation of the .desktop files (`desktop-file-validate` applies to the
application entry; KDE `Type=Service` servicemenus are KDE extensions
outside the Desktop Entry Specification and are validated structurally).
Translation coverage includes configured and system languages, modifier
locales, XDG/override search, missing/corrupt catalogs, translator caching,
real MO lookups and unchanged launch argv under translated labels.

## Scope limits (Wave B)

* Dolphin overlay icons (KIO slave) are not implemented — Nautilus/Nemo
  emblems cover the overlay feature this wave.
* No DBus IPC between shell and app — the CLI contract is sufficient.
* Shell action labels are localized; the longer hover tooltips are still
  English and remain a separate translation increment.
* The status cache daemon itself comes from `port/cache`; this component
  only consumes its CLI (`register`, `status`).
