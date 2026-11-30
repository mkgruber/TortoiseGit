# port/merge — `tortoisemerge` (cross-platform TortoiseMerge)

A Qt 6 Widgets 3-way merge conflict editor, the replacement for Windows
`TortoiseMerge.exe` in the cross-platform TortoiseGit port (phase 2,
wave C). It merges Base/Mine/Theirs, shows the diff3 conflicts in a
4-pane viewer, lets you resolve each conflict with a button or by hand,
and writes the resolution to the merged output file with the exit code
git's `mergetool` protocol expects.

- C++17, Qt 6 Widgets only, no other dependencies — **git is the merge
  engine** (no vendored diff libraries), mirroring the port's git-CLI
  architecture: the merge result comes from
  `git merge-file -p --diff3 --marker-size=<n> -L <mine> -L <base> -L <theirs> <mine> <base> <theirs>`
- All diff3 parsing/composition lives in `MergeModel` — a widget-free,
  headless-testable class; file I/O rules live in widget-free `mergeio`;
  the git invocation lives in widget-free `MergeRunner`/`MergeLoader`
- Robust by design: collision-free marker sizes for marker-looking
  content, CRLF round trips, byte-preserving Latin-1 fallback for
  non-UTF-8 input, binary refusal, strict structural parsing that never
  confuses content with markers

## §C1 CLI contract (binding)

```
tortoisemerge --base <base> --mine <mine> --theirs <theirs> --merged <merged>
tortoisemerge <left> <right> --merged <merged>                  (2-way mode)
```

- 3-way conflict resolution: the merge is computed by git; conflicts are
  resolved in the editor; **Save writes the resolution to `<merged>`**.
- 2-way mode: no base file (and no Base pane) — the merge runs against an
  empty base, i.e. git **union semantics**: identical files merge cleanly,
  differing files produce conflict block(s) spanning the differences, to
  resolve with Use mine / Use theirs / manual editing.

Exit codes:

| Code | Meaning |
|---|---|
| 0 | resolution saved to `<merged>` |
| 1 | error **or user aborted without saving** — for `git mergetool` with `trustExitCode=true`, non-zero means "unresolved" |
| 2 | usage error |

Notes on the semantics:

- Closing the window without saving — with or without edits — exits **1**
  and prints `tortoisemerge: aborted, resolution not saved` to stderr.
  Saving (and not editing afterwards) exits **0** on close. The
  unsaved-changes guard offers Save / Discard / Cancel on interactive
  close.
- Saving is always allowed (even with markers left in the text — the
  user decides what the resolution looks like); the status bar reports
  how many conflict blocks remain.
- Binary input files (NUL byte) are refused: exit **1** with a clear
  message, no binary merging.

### git mergetool integration

```bash
git config merge.tool tortoisemerge
git config mergetool.tortoisemerge.cmd \
  'tortoisemerge --base "$BASE" --mine "$LOCAL" --theirs "$REMOTE" --merged "$MERGED"'
git config mergetool.tortoisemerge.trustExitCode true
```

With `trustExitCode=true`, git checks the exit code: 0 marks the conflict
resolved, 1 keeps it unresolved (the §C1 exit-code table above is exactly
that protocol).

> **Caution:** saving is permitted even while conflict markers remain in
> the text — and with `trustExitCode=true`, git then treats the conflict
> as resolved and stages the file *with the markers still in it*. Resolve
> or remove every conflict block (the status bar counts them) before
> saving, or re-run `git mergetool` afterwards.

### Additive test hook (documented deviation)

`tortoisemerge --selftest [...]` (precedent: the port/udiff and
port/blame tools) runs the complete pipeline **offscreen**
(`QT_QPA_PLATFORM=offscreen`), prints a deterministic summary
(`merge-selftest: ...` lines) instead of running the event loop, and
exits 0/1. Without input files it uses an embedded sample (written to a
temp dir, merged by the real `git merge-file`; the sample contains a
marker-looking line, so every run proves the collision-free marker-size
strategy). With §C1 arguments it runs the full pipeline on those files.
Three additional scripting flags are valid only together with
`--selftest`: `--pick mine|theirs|base` (resolve every conflict that way,
driving the same code path as the toolbar buttons), `--save` (the real
save-and-close path → exit 0/1) and `--abort` (the real
close-without-saving path → exit 1). The summary cross-checks the model
composition against the editor pane (sha1 prefixes) and fails on any
mismatch. `--help` and `--version` are supported; `--` ends option
parsing.

## How it works

- **Marker sizes.** `git merge-file` writes diff3 conflict blocks with
  `<<<<<<<`/`|||||||`/`=======`/`>>>>>>>` markers (default size 7). The
  loader picks the smallest size from {7, 14, 28, 56} such that **no
  input line starts with that many consecutive `<`, `>`, `=` or `|`
  characters**, and passes it via `--marker-size=<n>`. The parser then
  matches markers strictly (exact size at line start, one trailing `\r`
  tolerated), so git's output can never be ambiguous against
  marker-looking content lines.
- **MergeModel** parses the raw diff3 output into ordered pieces —
  auto-merged context plus conflict regions (mine/base/theirs sections,
  labels, verbatim marker block). While all conflicts are unresolved,
  `mergedText()` reproduces git's output byte for byte; resolutions
  (mine/theirs/base/manual) compose the final merged output. The viewer
  re-derives the conflict list from the editable Merged text by the same
  strict marker test, so manual edits can never desynchronize navigation.
- **Viewer**: Base/Mine/Theirs read-only panes + editable Merged pane
  (monospace, synchronized scrolling); conflict combo box with
  prev/next navigation (Ctrl+PgUp/Ctrl+PgDown); per-conflict buttons
  (Use mine / Use theirs / Use base / Manual edit); conflict-region
  highlighting in all panes; status bar (conflict count, resolved count,
  unsaved state); Save (Ctrl+S, atomic write via QSaveFile);
  close-with-unsaved-changes guard (Save / Discard / Cancel).
- **Line endings & encoding**: pane content is LF-normalized; the output
  is written with the dominant line-ending style of the merge result
  (LF or CRLF, so CRLF files round-trip byte-identically via the
  session's EolStyle). Input is decoded UTF-8 when all three files are
  valid UTF-8, else Latin-1 (1:1 byte-preserving) and saved back the same
  way. Lone CR bytes cannot be represented in the Qt text editor and are
  dropped on save.

## Layout

```
port/merge/
  CMakeLists.txt              standalone CMake project (cmake -S port/merge -B build)
  src/mergemodel.{h,cpp}      headless diff3 parser + resolution composer
  src/mergerunner.{h,cpp}     git merge-file invocation, marker-size selection
  src/mergeloader.{h,cpp}     widget-free session assembly (binary/encoding
                              checks, labels, pane texts, parse)
  src/mergeio.{h,cpp}         byte-exact file read/write (UTF-8/Latin-1, LF/CRLF,
                              QSaveFile, NUL detection)
  src/mergepane.{h,cpp}       pane widget: title + monospace editor + highlight
  src/mainwindow.{h,cpp}      4-pane viewer, navigation, buttons, save/close paths
  src/samplefiles.h           embedded --selftest sample (marker-collision line)
  src/main.cpp                §C1 CLI parsing, exit codes, --selftest hook
  tests/fixture.{h,cpp}       hermetic temp-dir + real-binary runner helpers
  tests/tst_mergemodel.cpp    parser/composition tests (handcrafted byte-exact
                              fixtures + real git merge-file fixtures)
  tests/tst_widget.cpp       offscreen viewer construction/interaction tests
  tests/tst_smoke.cpp         real binary: §C1 exit-code matrix, selftest,
                              collision handling, alive interactive launch
  scripts/wsl-build-and-test.sh  WSL Debian 13 build+test+smoke cycle
```

## Build

```bash
cmake -S port/merge -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# optional: run the tests right away
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Requirements: CMake >= 3.16, a C++17 compiler, Qt 6 Widgets and dev tools
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu) and `git` on PATH at
runtime (the merge engine; no repository needed — `git merge-file` works
on plain files). No libgit2.

Options:

- `TORTOISEMERGE_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoisemerge` binary into `bin/`.

## Usage

```bash
# as a git mergetool (see the integration snippet above):
git config merge.tool tortoisemerge
git merge            # a conflict opens the editor automatically

# manual invocation:
tortoisemerge --base base.txt --mine mine.txt --theirs theirs.txt --merged out.txt
# 2-way (union) mode:
tortoisemerge left.txt right.txt --merged out.txt
```

Resolve each conflict with the toolbar buttons (Use mine / Use theirs /
Use base / Manual edit), navigate with the combo box or Ctrl+PgUp/PgDown,
edit the Merged pane freely, then Save (Ctrl+S) and close — exit 0 means
the resolution landed in `<merged>`.

## Tests

```bash
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

- `tst_mergemodel` — pure parser tests (single/multi conflict, clean
  merge, byte-exact raw reproduction, CRLF raw, missing final newline,
  no-base-separator blocks, trailing-`\r` markers, malformed input:
  unterminated/missing separator/stray markers → error message with line
  number, invalid marker size, marker-line strictness) plus resolution
  composition (mine/theirs/base/manual/mixed, bookkeeping) and real-git
  pipeline tests through `MergeRunner`/`MergeLoader` (clean merge, exit
  code == conflict count, missing-file error, marker-size collision 7→14
  and 14→28, CRLF byte-exact round trip incl. save, binary refusal for
  mine and theirs, missing input, 2-way union semantics, marker-looking
  content end-to-end).
- `tst_widget` — offscreen viewer tests: pane contents and read-only
  flags, navigation (cursor, wrap-around), per-conflict splices
  (mine/theirs/base, delete-vs-change), manual edit focus, dirty
  tracking, save writes LF and CRLF, save failure keeps the window open,
  close-without-save → Aborted, save-and-close → Saved,
  discard-and-close → Aborted, 2-way hides the Base pane, highlighting in
  all panes (and cleared when resolved), synchronized scrolling, and the
  real `MergeLoader` pipeline resolve+save.
- `tst_smoke` — runs the real binary: embedded selftest (marker size 14
  sample, model/pane sha agreement), fixture selftest, save → 0 with the
  expected resolution content, clean-merge save → 0, abort → 1 + status
  line + nothing written, pick-theirs content, marker-collision
  end-to-end, binary → 1 + message, missing input → 1, 2-way selftest
  save, plain interactive launch renders and stays alive, usage matrix
  (12 cases) → 2, `--help`/`--version` → 0.

All tests are hermetic: fixture files live in per-test temporary
directories, the user's git config is never consulted
(`GIT_CONFIG_GLOBAL`/`GIT_CONFIG_SYSTEM` → `/dev/null`), nothing touches
the network, and git-dependent tests skip gracefully when the `git`
binary is missing.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
  /mnt/d/Repos/tortoise_git/TortoiseGit_Agent14/port/merge/scripts/wsl-build-and-test.sh
```

builds into `~/build/merge` (Ninja, `-j6`), runs the offscreen test suite
and then smoke-runs the real binary against a freshly created 3-way
conflict fixture in a temp dir: the embedded selftest (marker size 14),
the §C1 exit-code matrix (save → 0 with content check, abort → 1 with
status line and no file, binary → 1, usage → 2, missing input → 1),
marker-collision handling, and a plain launch that must render and stay
alive.
