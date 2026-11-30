# port/app — `tortoisegit` (cross-platform TortoiseProc replacement)

A Qt 6 Widgets application that replaces `TortoiseProc.exe` on Linux and other
platforms. This is the phase 1 + phase 2 deliverable of the TortoiseGit
cross-platform port (see `PORTING.md` and `ROADMAP-PHASE2.md` at the repository
root): the dialogs mirror the behavior of the upstream Windows originals
(`src/TortoiseProc/CommitDlg.cpp`, `LogDlg.cpp`, `SyncDlg.cpp`, `Settings/`,
`SwitchDlg.cpp`, `MergeDlg.cpp`, `RebaseDlg.cpp`, `CleanDlg.cpp`,
`ResolveDlg.cpp`, `TagDlg.cpp`/`StashDlg.cpp`/`RenameDlg`/`IgnoreDlg`/
`ExportDlg`), and all git access goes through the `git` command line via
`QProcess`, exactly like upstream calls `git.exe` — credentials, ssh, hooks
and aliases keep working unchanged.

- C++17, Qt 6 Widgets only (no QML), no third-party dependencies
- `git` must be installed and on `PATH` (the directory export also uses `tar`)

## Layout

```
port/app/
  CMakeLists.txt          standalone CMake project (cmake -S port/app -B build)
  src/main.cpp            CLI parsing, command dispatch, exit codes
  src/cli.{h,cpp}         parser for both CLI syntaxes (incl. prefill options)
  src/gitservice.{h,cpp}  QProcess wrapper around git + output parsers
  src/commithistory.{h,cpp}  persistent commit-message history (last 25)
  src/models/             StatusModel, LogModel (QAbstractTableModel)
  src/dialogs/            About, Commit, Log, Sync, Settings +
                          Clone, Switch, Merge, Rebase, Revert, Cleanup,
                          Resolve, ConflictList, TagManager, StashManager,
                          Rename, Ignore, Export dialogs
  tests/                  Qt Test suite (headless, QT_QPA_PLATFORM=offscreen)
  scripts/wsl-build-and-test.sh   WSL Debian 13 build+test cycle
```

## Build

```bash
cmake -S port/app -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# optional: ctest right away
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Requirements: CMake >= 3.16, a C++17 compiler, Qt 6 Widgets and dev tools
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu), `git` (and `tar` for
directory exports).

Options:

- `TORTOISEGIT_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoisegit` binary into `bin/`.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent9/port/app/scripts/wsl-build-and-test.sh
```

The script configures into `~/build/app2` (override with `TORTOISEGIT_BUILD_DIR`),
builds with `-j6` and runs the tests headless (`QT_QPA_PLATFORM=offscreen`).

## Usage — command-line contract (PORTING.md section 5 + ROADMAP-PHASE2.md section 5.1)

The binary accepts both invocation styles:

```
tortoisegit /command:commit /path:/home/user/repo      # TortoiseProc style
tortoisegit --command commit --path /home/user/repo    # POSIX style
tortoisegit --command=commit --path=/home/user/repo    # = also accepted
```

| Invocation | Effect |
|---|---|
| `tortoisegit` | About dialog (default when no arguments are given) |
| `/command:about` | About dialog |
| `/command:commit /path:<dir>` | Commit dialog for the repository |
| `/command:log /path:<dir>` | Log dialog (revision history) |
| `/command:sync /path:<dir>` | Sync dialog (fetch / pull / push) |
| `/command:settings /path:<dir>` | Settings dialog (git config, external tools) |
| `/command:clone` | Clone dialog (`--url`, `--path` prefill URL/target) |
| `/command:switch /path:<dir>` | Switch dialog (checkout/switch, tracking branches) |
| `/command:merge /path:<dir>` | Merge dialog (strategies, conflicts list) |
| `/command:rebase /path:<dir>` | Rebase dialog (onto a ref, abort) |
| `/command:revert /path:<dir>` | Revert dialog (restore selected paths) |
| `/command:cleanup /path:<dir>` | Cleanup dialog (preview + `git clean`) |
| `/command:resolve /path:<dir>` | Resolve dialog (conflicts, stage, `git mergetool`) |
| `/command:tag /path:<dir>` | Tag manager (list / create / delete) |
| `/command:stash /path:<dir>` | Stash manager (save / apply / pop / drop) |
| `/command:rename /path:<dir>` | Rename dialog (`--from` / `--to` prefill, `git mv`) |
| `/command:ignore /path:<dir>` | Ignore dialog (`--pattern` prefill, preview) |
| `/command:export /path:<dir>` | Export dialog (`git archive`: tar / zip / directory) |
| `--help` / `-h` | print usage, exit 0 |
| `--version` | print version, exit 0 |

Paths may be given quoted (`/path:"/home/my repo"`). Options and command names
are case-insensitive; if an option is repeated, the last value wins. In
POSIX style a value that itself starts with `--` is not accepted as a value
(reported as a missing-value usage error); use the `--path=<value>` form for
such paths.

**Prefill options** (phase 2): `--url`/`--from`/`--to`/`--pattern` (and the
`/url:`-style equivalents) pre-populate the matching dialog — they are a hint,
not headless automation (ROADMAP-PHASE2.md section 5.1).

**Exit codes:** `0` success, `1` git/runtime error, `2` usage error (unknown
command/option, missing `--path`, stray argument). `--version` and `--help`
print to stdout and exit 0. Errors print to stderr.

### `--headless` flag

`--headless` disables all GUI (for scripts and testing):

- `--headless [--command about]` prints the version to stdout and exits 0.
- Phase-1 commands (commit/log/sync/settings): the work tree is validated
  first — outside a git work tree the error goes to **stderr** and the exit
  code is `1`; inside a work tree the run fails with exit code `2` because a
  display is required.
- Phase-2 commands (clone/switch/merge/rebase/revert/cleanup/resolve/tag/
  stash/rename/ignore/export): **no `--headless` variant is implemented** —
  they fail with exit code `1` (after the same work-tree validation; `clone`
  needs no work tree). This wave documents that explicitly per
  ROADMAP-PHASE2.md section 5.1.
- Without `--headless`, the same errors are shown in a message box.

Tests use this flag to verify the error paths without a screen.

## Dialogs

### Phase 1

- **About** — application name/version, Qt runtime version, TortoiseGit
  lineage, GPLv2 license note, project URLs.
- **Commit** — left: working-tree changes (`path`, `X/Y` status, staged
  checkbox which runs `git add` / `git reset`); right: `git diff --no-color`
  (or `--cached`) of the selection, untracked files are diffed with
  `--no-index` against `/dev/null`; bottom: commit message editor with the
  persistent recent-message combo (see below), amend checkbox, refresh,
  commit. Git errors open a message box; the status refreshes after each
  commit.
- **Log** — revision table (graph placeholder, SHA, refs/tags, author, date,
  message), last 500 entries with a "Load more" button; selecting a revision
  shows the message body and changed files (`git diff-tree --name-status`);
  the context menu offers "Create branch at this revision" (`git branch`),
  "Create tag at this revision" (`git tag`, annotated when a message is
  given), "Checkout this revision" (`git checkout --detach`) and
  "Copy SHA" (clipboard).
- **Sync** — remote combo, fetch/pull/push buttons, an output pane streaming
  the combined stdout/stderr of the running git process, and exit-code
  feedback in the status line.
- **Settings** — General tab: edit `user.name` / `user.email` via
  `git config`; **External tools** tab (phase 2): edit `diff.tool`,
  `difftool.<tool>.path` / `.cmd`, `merge.tool`, `mergetool.<tool>.path` /
  `.cmd` and `mergetool.keepBackup`; every save is validated with a
  `git config` round-trip (write, read back, compare). Advanced tab:
  searchable table of all config entries (`git config --list`) with editing
  of the selected value.

### Phase 2 (working-copy & branch commands)

- **Clone** — URL, target directory, recursive-submodules checkbox; the
  progress streams the combined output of `git clone --progress`.
- **Switch** — ref picker (local branches, remote branches — checked out as
  new local **tracking** branches via `git checkout -b <name> --track`, tags)
  plus an arbitrary-revision field; a dirty working tree is detected and the
  changes can be stashed around the switch (`git stash push` before,
  `git stash apply` after — the stash entry is kept so nothing is lost).
- **Merge** — ref picker and strategy (default / fast-forward only /
  no fast-forward / squash) with streamed progress; when the merge stops with
  conflicts, the unmerged paths (from `git status`) are listed in a conflicts
  dialog afterwards, from which the Resolve dialog opens; "Abort merge"
  runs `git merge --abort`.
- **Rebase** — "onto" ref picker with streamed progress and
  "Abort rebase" (`git rebase --abort`).
- **Revert** — status list of the tracked changes with checkboxes; the
  selected paths are restored with
  `git restore --worktree --staged [--source=<rev>]` (HEAD by default).
- **Cleanup** — preview of what `git clean` would remove, grouped into
  untracked files, untracked directories and ignored files
  (`git clean -nd` / `-ndX` dry runs), checkboxes per entry and per group;
  "Clean" executes `git clean -ffd` (`-X` for the ignored group).
- **Resolve** — list of unmerged paths with per-file actions: stage
  (`git add`), unstage (`git restore --staged`), mark resolved (`git add`),
  "open in merge tool" — which launches `git mergetool --no-prompt -- <path>`
  honoring the `merge.tool` configured in Settings — and "Abort merge".
- **Tag manager** — list (name, target, annotated/lightweight from
  `git for-each-ref`), create lightweight or annotated tags (with message)
  at a revision, delete.
- **Stash manager** — list (`stash@{N}`, branch parsed from the subject,
  message from `git stash list`), save with options (message, keep-index,
  include-untracked), apply, pop, drop.
- **Rename** — from/to paths (`--from`/`--to` prefill), `git mv`.
- **Ignore** — pattern editor with target choice (`.gitignore` vs
  `.git/info/exclude`) and a live preview of the untracked paths the pattern
  would cover (approximate gitignore-style glob matching).
- **Export** — revision (default HEAD), format tar / zip / directory
  (`git archive`, directory via `git archive` + `tar -x`), target path.

### Persistent commit-message history

The Commit dialog remembers the last 25 messages (most recent first) in a
plain-text file under `QStandardPaths` AppConfigLocation —
`~/.config/tortoisegit/commit-history.txt` on Linux — one message per block
separated by a blank line, so multi-line messages survive
(`src/commithistory.{h,cpp}`). Re-committing a message moves it to the front.

### TortoiseMerge note

The built-in merge/conflict editor (TortoiseMerge) is planned for Wave C of
the phase-2 roadmap (ROADMAP-PHASE2.md). Until it exists, the Resolve dialog
launches the merge tool configured in git (`merge.tool`, editable in the
Settings "External tools" tab) through `git mergetool --no-prompt`.

## Tests

Qt Test + CTest, fully headless (`QT_QPA_PLATFORM=offscreen` is forced per
test; no X server or Xvfb required):

- `tst_cli` — argument parser: both syntaxes, quoting, case handling,
  defaults, help/version, all usage-error cases, the phase-2 command set and
  its prefill options (`--url`, `--from`, `--to`, `--pattern`).
- `tst_gitservice` — status/log parsing, commit round-trips (including amend
  and the unborn-HEAD unstage path), staging, config get/set/unset/list,
  changed-file parsing, remotes, branches — plus the phase-2 operations:
  clone from a local bare fixture, refs listing, dirty-state detection,
  switch + tracking-branch creation, merge fast-forward / conflict / abort
  (unmerged files, MERGE_HEAD state), rebase conflict / abort, revert from
  HEAD and a specific revision, cleanup dry-run + `git clean`, tag
  list/create/delete (lightweight + annotated), stash save/apply/pop/drop
  (keep-index, include-untracked), rename, ignore writes, glob-pattern
  matching, tar/zip/directory export and a `git mergetool` round-trip with a
  fake merge tool — against fixture repositories created in `QTemporaryDir`.
- `tst_models` — StatusModel / LogModel row and column counts, data roles,
  header data, and the staged-toggle behavior against a temporary repository.
- `tst_dialogs` — constructs each phase-1 dialog offscreen and verifies data
  wiring (model contents, widget lookup, diff loading, config filter).
- `tst_dialogs2` — constructs every phase-2 dialog offscreen against fixture
  repositories: prefills (clone/rename/ignore), an end-to-end streamed clone
  and an end-to-end conflicted merge through the dialog (conflicts dialog
  opens and lists the unmerged path), mark-resolved in the Resolve dialog,
  tag create through the Tag manager, stash save through the Stash manager,
  revert/rename/ignore/export through their dialogs, the cleanup preview
  tree, the Settings "External tools" round-trip, the CommitHistory file
  (dedupe, 25-entry cap) and the Log dialog's "Copy SHA" action.
- `tst_smoke` — runs the real binary in a child process: `--version`,
  `--help` (including the phase-2 commands), exit codes 2 (usage), 1 (outside
  a work tree, headless), 2 (phase-1 command inside a work tree, headless),
  1 (phase-2 commands headless — no `--headless` variant implemented) and
  0 (headless about).

Modal confirmation boxes (cleanup, stash drop, tag delete) are deliberately
not driven from the dialog tests; the destructive operations they guard are
covered at the service layer in `tst_gitservice`.

## Design notes

- The git access layer (`GitService`) contains no widget code and is unit
  testable without a display; the dialogs only orchestrate it. New dialogs
  are likewise widget-only and all their git knowledge goes through
  `GitService`.
- `QProcess` runs git with `LC_ALL=C` (locale-independent parseable output)
  and `GIT_TERMINAL_PROMPT=0` (no hidden credential prompts; ssh askpass and
  credential helpers keep working).
- Dialogs operate on the repository **toplevel**: a path inside the work tree
  (or a file inside it — its folder is used) is resolved with
  `git rev-parse --show-toplevel` first. The Clone dialog is the exception:
  there is no work tree yet, so it runs the clone in the target's parent
  directory.
- `git for-each-ref` output is parsed line-by-line with tab-separated fields
  (ref names cannot contain tabs or newlines); commit/tag subjects are always
  requested as the last field so a stray tab inside a subject cannot corrupt
  the other fields.
- The ignore-pattern preview uses an approximate gitignore-style glob
  translation (`*` per component, `**` across components, `?` one character,
  no-slash patterns match at any depth, a slash anchors at the root, a
  trailing slash matches directories). Writing the pattern delegates to git
  itself (`.gitignore` / `.git/info/exclude`), so the actual ignore behavior
  is always git's.
- Directory exports use `git archive --format=tar --output=<tmp>` plus
  `tar -x -C <target>` (there is no single git command that unpacks into a
  directory); the temporary archive is deleted afterwards.

## Deviations from the CLI contract

None in phase 1: the contract of `PORTING.md` section 5 (both syntaxes, the
five commands, `--help`/`--version`, exit codes 0/1/2) is implemented as
specified. If a deviation ever becomes necessary, it must be documented in
this section (per `PORTING.md`).

Phase 2 implements `ROADMAP-PHASE2.md` section 5.1 as specified; one detail is
worth calling out: the phase-2 dialog commands have **no `--headless`
variant**, so under `--headless` inside a work tree they exit `1` (the phase-1
commands keep their phase-1 exit code `2`).

## License

GPLv2, like TortoiseGit itself (see `LICENSE` at the repository root).
