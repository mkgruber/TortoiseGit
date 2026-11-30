# port/udiff — `tortoiseudiff` (cross-platform TortoiseUDiff)

A Qt 6 Widgets unified diff viewer, the replacement for Windows
`TortoiseUDiff.exe` in the cross-platform TortoiseGit port (phase 2, wave A).
It opens `.diff`/`.patch` files (or reads a patch from stdin) and displays
them with the familiar coloring: added/removed lines, hunk headers with old/new
line numbers, multi-file patches in one document, find, and hunk/file
navigation.

- C++17, Qt 6 Widgets only, no other dependencies
- All parsing lives in `DiffModel` — a widget-free, headless-testable class
- Robust against malformed/truncated input: parsing never crashes, problems
  are reported (status bar link → details), and unrecognized content stays
  visible instead of being dropped

## Layout

```
port/udiff/
  CMakeLists.txt              standalone CMake project (cmake -S port/udiff -B build)
  src/diffmodel.{h,cpp}       headless unified-diff parser (multi-file, malformed input)
  src/diffview.{h,cpp}        monospace view: colors, line-number gutter, hunk/file/find
  src/mainwindow.{h,cpp}      window: file list, toolbar, find bar, status bar
  src/main.cpp               CLI parsing, exit codes, offscreen --selftest hook
  tests/tst_diffmodel.cpp     parser tests (valid/CRLF/classic/malformed/empty/...)
  tests/tst_widget.cpp        offscreen widget construction + navigation tests
  tests/tst_smoke.cpp         runs the real binary (selftest, stdin, exit codes)
  tests/data/sample.diff      committed sample (modify/new/rename/binary)
  scripts/wsl-build-and-test.sh   WSL Debian 13 build+test+smoke cycle
```

## Build

```bash
cmake -S port/udiff -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# optional: run the tests right away
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Requirements: CMake >= 3.16, a C++17 compiler, Qt 6 Widgets and dev tools
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu).

Options:

- `TORTOISEUDIFF_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoiseudiff` binary into `bin/`.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent8/port/udiff/scripts/wsl-build-and-test.sh
```

The script configures into `~/build/udiff` (override with
`TORTOISEUDIFF_BUILD_DIR`), builds with `-j6` (override with
`TORTOISEUDIFF_BUILD_JOBS`), runs the tests headless
(`QT_QPA_PLATFORM=offscreen`) and smoke-runs the real binary in selftest
mode against the committed sample diff.

## Usage — launcher contract (ROADMAP-PHASE2.md section 5.3)

```
tortoiseudiff file.diff      display a .diff/.patch file
tortoiseudiff -              read the diff from standard input
tortoiseudiff                no arguments: show a file picker
```

Exit codes: `0` ok, `1` input error (unreadable file/stdin), `2` usage error.

Internal test hook (not part of the Wave-B launcher contract):
`--selftest [file|-]` parses the input, renders the window offscreen
(no event loop), prints a machine-readable model summary
(`files=… hunks=… lines=… issues=… first=…`) and exits 0/1. Used by
`tst_smoke` and CI to prove the real binary renders offscreen without a
display.

Keyboard: `F8`/`Shift+F8` next/previous hunk, `Ctrl+PgDown`/`Ctrl+PgUp`
next/previous file, `Ctrl+F` find, `Ctrl+O` open, `Ctrl+A` select all,
`Ctrl+C` copies the selection.

## Tests

Everything runs headless (`QT_QPA_PLATFORM=offscreen`), registered with CTest:

- `tst_diffmodel` — parser: multi-file git diff, CRLF vs LF, classic
  `diff -u` headers, default hunk counts, line numbers, `\ No newline`
  markers, binary sections (`Binary files … differ`, `GIT binary patch`
  payloads), renames, stat trailers, malformed garbage, truncated hunks,
  hunk interrupted by the next file, orphan hunks, malformed hunk headers,
  empty input, issue throttling.
- `tst_widget` — real `MainWindow`/`DiffView` offscreen: model loading, file
  selection, hunk/file navigation across files, find (across the whole
  patch), read-only view.
- `tst_smoke` — the real binary as a child process: `--selftest` on the
  sample file, stdin via `-`, embedded sample, missing file (exit 1),
  garbage input (issues reported, exit 0), usage errors (exit 2),
  `--help`/`--version` (exit 0).

## Notes & limitations

- The whole patch is rendered in one document (like upstream TortoiseUDiff);
  the file list jumps to a file, find searches the entire patch.
- Colors mirror upstream `src/TortoiseUDiff/UDiffColors.h`, with dark-theme
  variants selected from the palette.
- `diff --git` path parsing is heuristic for quoted names containing `" b/"`;
  the `---`/`+++` pair, when present, provides exact paths.
- Very large diffs are not virtualized; extra selections color whole lines
  like upstream.
