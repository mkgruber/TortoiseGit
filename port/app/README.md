# port/app — `tortoisegit` (cross-platform TortoiseProc replacement)

A Qt 6 Widgets application that replaces `TortoiseProc.exe` on Linux and other
platforms. This is the phase 1 deliverable of the TortoiseGit cross-platform
port (see `PORTING.md` at the repository root): the dialogs mirror the behavior
of the upstream Windows originals (`src/TortoiseProc/CommitDlg.cpp`,
`LogDlg.cpp`, `SyncDlg.cpp`, `Settings/`), and all git access goes through the
`git` command line via `QProcess`, exactly like upstream calls `git.exe` —
credentials, ssh, hooks and aliases keep working unchanged.

- C++17, Qt 6 Widgets only (no QML), no third-party dependencies
- `git` must be installed and on `PATH`

## Layout

```
port/app/
  CMakeLists.txt          standalone CMake project (cmake -S port/app -B build)
  src/main.cpp            CLI parsing, command dispatch, exit codes
  src/cli.{h,cpp}         parser for both CLI syntaxes
  src/gitservice.{h,cpp}  QProcess wrapper around git + output parsers
  src/models/             StatusModel, LogModel (QAbstractTableModel)
  src/dialogs/            About, Commit, Log, Sync, Settings dialogs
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
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu), `git`.

Options:

- `TORTOISEGIT_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoisegit` binary into `bin/`.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent2/port/app/scripts/wsl-build-and-test.sh
```

The script configures into `~/build/app` (override with `TORTOISEGIT_BUILD_DIR`),
builds with `-j6` and runs the tests headless (`QT_QPA_PLATFORM=offscreen`).

## Usage — command-line contract (PORTING.md section 5)

The binary accepts both invocation styles:

```
tortoisegit /command:commit /path:/home/user/repo      # TortoiseProc style
tortoisegit --command commit --path /home/user/repo    # POSIX style
tortoisegit --command=commit --path=/home/user/repo    # = also accepted
```

| Invocation | Effect |
|---|---|
| `tortoisegit` | About dialog (default when no arguments are given) |
| `/command:about` / `--command about` | About dialog |
| `/command:commit /path:<dir>` | Commit dialog for the repository |
| `/command:log /path:<dir>` | Log dialog (revision history) |
| `/command:sync /path:<dir>` | Sync dialog (fetch / pull / push) |
| `/command:settings /path:<dir>` | Settings dialog (git config) |
| `--help` / `-h` | print usage, exit 0 |
| `--version` | print version, exit 0 |

Paths may be given quoted (`/path:"/home/my repo"`). Options and command names
are case-insensitive; if an option is repeated, the last value wins. In
POSIX style a value that itself starts with `--` is not accepted as a value
(reported as a missing-value usage error); use the `--path=<value>` form for
such paths.

**Exit codes:** `0` success, `1` git/runtime error, `2` usage error (unknown
command/option, missing `--path`, stray argument). `--version` and `--help`
print to stdout and exit 0. Errors print to stderr.

### `--headless` flag

`--headless` disables all GUI (for scripts and testing):

- `--headless [--command about]` prints the version to stdout and exits 0.
- With a command that needs a dialog (commit/log/sync/settings), the work tree
  is validated first: outside a git work tree the error goes to **stderr** and
  the exit code is `1`; inside a work tree the run fails with exit code `2`
  because a display is required.
- Without `--headless`, the same errors are shown in a message box.

Tests use this flag to verify the error paths without a screen.

## Dialogs

- **About** — application name/version, Qt runtime version, TortoiseGit
  lineage, GPLv2 license note, project URLs.
- **Commit** — left: working-tree changes (`path`, `X/Y` status, staged
  checkbox which runs `git add` / `git reset`); right: `git diff --no-color`
  (or `--cached`) of the selection, untracked files are diffed with
  `--no-index` against `/dev/null`; bottom: commit message editor,
  recent-message combo (history in QSettings, pre-filled from the last commit
  like upstream's `.git/COMMIT_EDITMSG`), amend checkbox, refresh, commit.
  Git errors open a message box; the status refreshes after each commit.
- **Log** — revision table (graph placeholder, SHA, refs/tags, author, date,
  message), last 500 entries with a "Load more" button; selecting a revision
  shows the message body and changed files (`git diff-tree --name-status`);
  context menu offers "Create branch at this revision" (`git branch`) and
  "Switch to this revision" (`git checkout --detach`).
- **Sync** — remote combo, fetch/pull/push buttons, an output pane streaming
  the combined stdout/stderr of the running git process, and exit-code
  feedback in the status line.
- **Settings** — General tab: edit `user.name` / `user.email` via
  `git config`; Advanced tab: searchable table of all config entries
  (`git config --list`) with editing of the selected value.

## Tests

Qt Test + CTest, fully headless (`QT_QPA_PLATFORM=offscreen` is forced per
test; no X server or Xvfb required):

- `tst_cli` — argument parser: both syntaxes, quoting, case handling,
  defaults, help/version, all usage-error cases.
- `tst_gitservice` — status/log parsing, commit round-trips (including amend
  and the unborn-HEAD unstage path), staging, config get/set/unset/list,
  changed-file parsing, remotes, branches, error handling — against fixture
  repositories created in `QTemporaryDir`.
- `tst_models` — StatusModel / LogModel row and column counts, data roles,
  header data, and the staged-toggle behavior against a temporary repository.
- `tst_dialogs` — constructs each dialog offscreen and verifies data wiring
  (model contents, widget lookup, diff loading, config filter).
- `tst_smoke` — runs the real binary in a child process: `--version`,
  `--help`, exit codes 2 (usage), 1 (outside a work tree, headless) and
  0 (headless about).

## Design notes

- The git access layer (`GitService`) contains no widget code and is unit
  testable without a display; the dialogs only orchestrate it.
- `QProcess` runs git with `LC_ALL=C` (locale-independent parseable output)
  and `GIT_TERMINAL_PROMPT=0` (no hidden credential prompts; ssh askpass and
  credential helpers keep working).
- Dialogs operate on the repository **toplevel**: a path inside the work tree
  (or a file inside it — its folder is used) is resolved with
  `git rev-parse --show-toplevel` first.
- The commit message history is stored with QSettings
  (organization `TortoiseGit`, application `tortoisegit`).

## Deviations from the CLI contract

None in phase 1: the contract of `PORTING.md` section 5 (both syntaxes, the
five commands, `--help`/`--version`, exit codes 0/1/2) is implemented as
specified. If a deviation ever becomes necessary, it must be documented in
this section (per `PORTING.md`).

## License

GPLv2, like TortoiseGit itself (see `LICENSE` at the repository root).
