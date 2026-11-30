# port/blame — `tortoiseblame` (cross-platform TortoiseGitBlame)

A Qt 6 Widgets git blame viewer, the replacement for Windows
`TortoiseGitBlame.exe` in the cross-platform TortoiseGit port (phase 2,
wave B). It runs `git blame --porcelain` for a file at a revision and
presents the familiar blame layout: a monospace table of
`Line | Commit | Author | Date | Text`, stable per-author colors, commit
shading, a commit-info panel for the current line, search and read-only
copy.

- C++17, Qt 6 Widgets only, no other dependencies (git binary at runtime)
- All porcelain parsing lives in `BlameModel` — a widget-free,
  headless-testable class; git access lives in the widget-free `BlameRunner`
- Robust against malformed/truncated/binary porcelain output: parsing never
  crashes, problems are reported through capped `issues` (+ overflow count)

## §B1 CLI contract (binding)

```
tortoiseblame <file> [--rev <rev>] [--line <n>]
```

- Blames `<file>` at revision `<rev>`; **default revision is HEAD** (the
  committed state — uncommitted working-tree changes are not blamed).
- `<file>`: path inside a git repository, absolute or relative to the CWD.
  The file does not need to exist in the working tree (deleted files can be
  blamed at a revision).
- `--rev <rev>`: any revision accepted by git (`HEAD~1`, branch, tag, sha…).
- `--line <n>`: scroll to and highlight line `n` (1-based; clamped to the
  last line with a status-bar note when out of range).
- If `<file>` is **unmerged/conflicted at HEAD and no `--rev` is given**,
  the tool exits **1** with a clear message (git itself would blame the
  conflict markers as "Not Committed Yet"). With an explicit `--rev` the
  conflicted file is blamable at that revision.

Exit codes: `0` success, `1` git/runtime error (not a repository, bad
revision, path not in the revision, unmerged at HEAD, git failure),
`2` usage error.

### Additive test hook (documented deviation)

`tortoiseblame --selftest [file]` (precedent: the port/udiff tools) parses
and renders the window **offscreen** (`QT_QPA_PLATFORM=offscreen`), prints
a deterministic model summary (`blame-selftest: …` lines) instead of
running the event loop and exits 0/1 — it proves the real binary renders
without a display in CI. Without a file argument it uses an embedded
porcelain sample (no repository needed); with a file argument it runs the
complete git pipeline (honoring `--rev`/`--line`). `--help` and `--version`
are supported; `--` ends option parsing.

## Layout

```
port/blame/
  CMakeLists.txt              standalone CMake project (cmake -S port/blame -B build)
  src/blamemodel.{h,cpp}      headless `git blame --porcelain` parser
  src/gitblamerunner.{h,cpp}  widget-free git access (rev discovery, unmerged
                              check, blame, rev-list --count)
  src/authorcolors.{h,cpp}    stable author → color mapping (FNV-1a hash)
  src/sampleporcelain.h       embedded porcelain sample for --selftest
  src/blameview.{h,cpp}       blame table: model, delegate (colors, shading,
                              --line highlight, match tint), copy
  src/mainwindow.{h,cpp}      window: find bar, info panel, status bar
  src/main.cpp                §B1 CLI parsing, exit codes, --selftest hook
  tests/fixture.{h,cpp}       hermetic temporary git repos (no user config)
  tests/tst_blamemodel.cpp    parser tests (valid/CRLF/NUL/garbage/…)
                              + real-git fixture-repo runner tests
  tests/tst_widget.cpp        offscreen widget construction/navigation tests
  tests/tst_smoke.cpp         real binary: selftest, §B1 exit codes, alive-render
  scripts/wsl-build-and-test.sh  WSL Debian 13 build+test+smoke cycle
```

## Build

```bash
cmake -S port/blame -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# optional: run the tests right away
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Requirements: CMake >= 3.16, a C++17 compiler, Qt 6 Widgets and dev tools
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu) and `git` on PATH at
runtime. No libgit2 — the tool drives the `git` CLI, mirroring upstream
TortoiseGitBlame (credentials, hooks and aliases keep working).

Options:

- `TORTOISEBLAME_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoiseblame` binary into `bin/`.

## Usage

```bash
tortoiseblame file.txt                    # blame file.txt at HEAD
tortoiseblame file.txt --rev HEAD~3      # blame an older revision
tortoiseblame src/main.cpp --line 42      # scroll to + highlight line 42
tortoiseblame file.txt --rev v1.2 --line 10
```

Viewer features:

- Line / Commit (short sha) / Author / Date / Text columns, monospace font.
- Author color coding: each author name deterministically maps to one
  color (stable across runs and machines); boundary and uncommitted lines
  are rendered dimmed/italic like upstream.
- Click a line (or move with the keyboard) → the right panel shows the full
  commit details for that line: subject, sha, author + email, author and
  committer dates (with timezone), boundary marker, rename source
  (`previous`), file name, original line number.
- `--line` target is highlighted and scrolled into view.
- Search (Ctrl+F, F3 / Shift+F3, return, case toggle) across text, author,
  sha, summary and date, with match tinting and wrap-around.
- Read-only: Ctrl+C copies the selected rows as
  `line\tsha\tauthor\tdate\ttext`.

The status bar shows file, revision, line count, distinct commits and the
file's revision-history count (`git rev-list --count <rev> -- <file>`),
plus a link with parse issues (if any).

## Tests

```bash
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

- `tst_blamemodel` — pure parser tests (well-formed porcelain, continuation
  groups, boundary/previous metadata, all-zero "Not Committed Yet" sha,
  rename filenames, empty output, CRLF/NUL stripping, malformed garbage →
  issues instead of crashes, issue cap, unsorted line numbers, gaps,
  date/timezone formatting) **plus** real-git tests through `BlameRunner`
  against temporary fixture repositories: normal blame, old revision,
  unmerged-without-`--rev` → `UnmergedAtHead` message, unmerged-with-`--rev`
  works, binary file, empty committed file, nonexistent path, bad revision,
  not-a-repository, untracked file, revision-history count.
- `tst_widget` — offscreen widget construction and navigation: model rows,
  headers, author color stability, `--line` highlight + clamping, search
  (find next/prev, wrap-around, case sensitivity, no match), info panel
  contents (commit data, boundary, uncommitted), clipboard copy, empty
  model, parse-issue status.
- `tst_smoke` — runs the real binary: embedded `--selftest` (exit 0,
  deterministic summary), `--selftest <file>` on a fixture repo (with
  `--rev`/`--line`), a plain GUI launch that renders offscreen and stays
  alive, unmerged-without-`--rev` → exit 1 + message, unmerged-with-`--rev`
  → exit 0, nonexistent path → exit 1, bad revision → exit 1, usage errors
  (missing file, two files, unknown option, `--line 0/abc/-3`,
  missing `--rev`/`--line` value) → exit 2, `--help`/`--version` → exit 0.

All tests are hermetic: fixture repositories are created on the fly in
temporary directories with the user's git config ignored
(`GIT_CONFIG_GLOBAL`/`GIT_CONFIG_SYSTEM` → `/dev/null`) and explicit commit
identities; nothing touches the network or any shared state.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
  /mnt/d/Repos/tortoise_git/TortoiseGit_Agent12/port/blame/scripts/wsl-build-and-test.sh
```

builds into `~/build/blame` ( Ninja, `-j6`), runs the offscreen test suite
and then smoke-runs the real binary against a freshly created fixture
repository in a temp dir (embedded selftest, real blame selftest with
`--rev`/`--line`, a plain launch that must render and stay alive, unmerged
→ exit 1, nonexistent → exit 1, usage error → exit 2).
