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
  src/toollauncher.{h,cpp} satellite tool launchers (diff/image/blame/merge argv, startDetached)
  src/apptranslations.{h,cpp} section-B2 catalog discovery + QTranslator install
  src/bugtraq.{h,cpp}   bug-ID (bugtraq) config parsing and matching
  src/hookscatalog.{h,cpp} hooks directory enumeration for the Settings tab
  src/commithistory.{h,cpp}  persistent commit-message history (last 25)
  src/models/             StatusModel, LogModel, GraphModel (QAbstractTableModel)
  src/GraphDelegate.{h,cpp}  QPainter painting of the graph column
  src/dialogs/            About, Commit, Log, RevisionGraph, Sync, Settings +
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
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent11/port/app/scripts/wsl-build-and-test.sh
```

The script configures into `~/build/app2b` (override with `TORTOISEGIT_BUILD_DIR`),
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
| `/command:revisiongraph /path:<dir>` | Revision Graph window (all refs, lane graph) — v2.1 addition |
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
  stash/rename/ignore/export) and the **v2.1** `revisiongraph` command:
  **no `--headless` variant is implemented** — they fail with exit code `1`
  (after the same work-tree validation; `clone` needs no work tree). The
  wave documents that explicitly per ROADMAP-PHASE2.md section 5.1
  (`revisiongraph` extends the same semantics as a documented v2.1 CLI
  addition).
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
  commit. The file context menu offers the ignore actions plus
  "View diff in TortoiseUDiff" (staged or unstaged diff per the row's staged
  toggle) and, for image files (png/jpg/jpeg/bmp/webp/gif) that exist in
  HEAD, "Compare images" (HEAD vs working tree in TortoiseIDiff) — see the
  launchers section. Below the message editor the **bug-ID (bugtraq) row**
  (Wave C) appears when `tortoisegit.bugtraq.url` (with `%BUGID%`) and
  `tortoisegit.bugtraq.logregex` are configured in git config: the IDs
  matched live over the message are shown as links into the issue tracker
  (opened through QDesktopServices → `xdg-open`), with the resolved URL
  preview for the first ID and an "Insert bug ID" helper; see the
  bugtraq section for the exact matching semantics.
- **Log** — revision table (graph placeholder, SHA, refs/tags, author, date,
  message), last 500 entries with a "Load more" button; selecting a revision
  shows the message body and changed files (`git diff-tree --name-status`);
  the context menu offers "Create branch at this revision" (`git branch`),
  "Create tag at this revision" (`git tag`, annotated when a message is
  given), "Checkout this revision" (`git checkout --detach`), "Show changes
  (unified diff)" (the revision diff opened in TortoiseUDiff), "Revision
  graph" (opens the Revision Graph window at that revision) and
  "Copy SHA" (clipboard). The changed-files pane has its own context menu
  with "Blame" (`tortoiseblame <file> --rev <rev>`) and "Show changes
  (unified diff)" for that file in that revision (see the launchers section).
- **Sync** — remote combo, fetch/pull/push buttons, an output pane streaming
  the combined stdout/stderr of the running git process, and exit-code
  feedback in the status line.
- **Settings** — General tab: edit `user.name` / `user.email` via
  `git config` plus the **Language** combo (Wave C, see the
  internationalization section); **External tools** tab (phase 2): edit
  `diff.tool`, `difftool.<tool>.path` / `.cmd`, `merge.tool`,
  `mergetool.<tool>.path` / `.cmd` and `mergetool.keepBackup`; every save
  is validated with a `git config` round-trip (write, read back, compare).
  **Hooks** tab (Wave C): enumerates the repository's hook scripts
  (`.git/hooks`, or `core.hooksPath` when configured) with git's own
  activation rules — `*.sample` files are shipped templates (inactive),
  any other script is active only with the executable bit — a read-only
  content view of the selection and "Open in system editor"
  (QDesktopServices → `xdg-open`); a missing hooks directory is marked as
  such. Advanced tab: searchable table of all config entries
  (`git config --list`) with editing of the selected value.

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
  "Open in TortoiseMerge", "open in merge tool" — which launches
  `git mergetool --no-prompt -- <path>` honoring the `merge.tool` configured
  in Settings — and "Abort merge".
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

### TortoiseMerge integration

The Resolve dialog's **Open in TortoiseMerge** action launches the existing
`port/merge` editor as
`tortoisemerge --base <base> --mine <mine> --theirs <theirs> --merged <merged>`.
The app extracts index stages 1, 2 and 3 as the base, local and remote inputs
without converting their bytes through text, and passes the conflicted
working-tree file as `<merged>`. Saving in TortoiseMerge therefore updates the
working-tree file directly. The app does not auto-stage the path or claim the
conflict is resolved: after saving and closing the editor, review the result
and use **Mark resolved** (or **Stage**) explicitly.

Conflicts without all three stages (for example add/add) or without an
existing working-tree file (for example some delete/modify conflicts) are
rejected with an explanatory error instead of substituting invented content.
The existing **Open in merge tool** action remains available for those cases
and for the merge tool configured in Settings.

### Revision graph (Wave B, v2.1)

`/command:revisiongraph` (and the Log dialog's "Revision graph" action) opens
the Revision Graph window: the whole repository (`git log --all
--topo-order`), newest first, with the lane graph painted into the first
column.

- `GraphModel` (`src/models/GraphModel.{h,cpp}`) is widget-free and computes
  the lanes from the parent lists in one pass: a commit lands on the lowest
  lane awaiting it; the first parent keeps the lane (that edge is drawn
  emphasized), merge parents fan out into new (lowest free) lanes; freed
  lanes are reused lowest-first. The assignment is a pure function of the
  commit order, so lanes are identical across reloads. The palette
  (`laneColor(lane)`) is a deterministic golden-angle walk, stable per lane
  index.
- Edges are recorded node-to-node (`Edge{fromRow, fromLane, toRow, toLane,
  firstParent}`); parents outside the loaded window keep `toRow == -1` and
  are drawn as lines continuing below.
- `GraphDelegate` (`src/GraphDelegate.{h,cpp}`) paints every cell of the
  graph column with QPainter: the pieces of all edges crossing that row
  (bezier curves, clipped to the cell) plus the commit node in its lane
  color (a square for root commits). The column width follows the lane
  count; the table scrolls horizontally when it does not fit.
- Selecting a revision shows the Log-style details pane: message body and
  changed files (`git diff-tree --name-status`).
- The first load is capped at `GraphModel::DefaultMaxCommits` (2000)
  revisions; visual polish beyond clean rendering is out of scope for this
  wave.

### Satellite tool launchers (Wave B)

The satellite tools are wired into the dialogs through `ToolLauncher`
(`src/toollauncher.{h,cpp}`), which owns the exact argv of the contracts and
the mechanics (PATH resolution, detached start, missing-tool error). The
app launches the tools with `QProcess::startDetached` and never blocks the
UI on a tool's exit; a tool that cannot be resolved on PATH produces an
error dialog.

| Action | Menu | argv (binding contract) |
|---|---|---|
| Blame | Log dialog, changed-files context menu | `tortoiseblame <file> --rev <rev>` (§B1; the working directory is the repo root, `<file>` is the repo-relative path, `<rev>` the selected revision) |
| Show changes (revision) | Log dialog, revision context menu | `tortoiseudiff <temp .diff file>` (§5.3 `tortoiseudiff [file|-]`) |
| Show changes (file in revision) | Log dialog, changed-files context menu | same as above, diff limited to `-- <path>` |
| View diff in TortoiseUDiff | Commit dialog, file context menu | `tortoiseudiff <temp .diff file>` (staged `--cached` or unstaged diff, per the row's staged toggle) |
| Compare images | Commit dialog, file context menu (image files in HEAD) | `tortoiseidiff <head> <worktree>` (§5.3; `<head>` is the `git show HEAD:<path>` content in a temp file, `<worktree>` the working-tree file) |
| Open in TortoiseMerge | Resolve dialog, selected conflict | `tortoisemerge --base <stage-1> --mine <stage-2> --theirs <stage-3> --merged <worktree>` (§C1; stages are binary-safe temp files) |

**Diff transport — documented choice.** `tortoiseudiff -` (stdin form) cannot
be combined with `startDetached`: Qt hands a detached child a pipe on stdin
that the launching process has no API to write to, so the tool would wait
forever (verified against Qt 6.8 on the WSL Debian 13 build machine). The
app therefore writes the `git diff` output to a temp `.diff` file and
launches the file form of the contract, which §5.3 allows. Temp files live
in one per-run directory `<temp>/tortoisegit-diffs-<pid>/`; directories of
runs older than a day are swept on the next launch, because the detached
tool's lifetime is unknown to the app. `tortoiseblame` and `tortoiseidiff`
take plain file arguments and need no transport.

### Internationalization (Wave C)

The app consumes the artifacts of the `port/translations` pipeline: at
startup — before the first dialog is created — `AppTranslations`
(`src/apptranslations.{h,cpp}`) installs a `QTranslator` per the pipeline's
§B2 artifact contract:

- `tortoisegit_<lang>.qm` (application strings) is required for a language
  to activate; `qtbase_<lang>.qm` (Qt's own strings) is loaded alongside
  when present and silently skipped otherwise.
- Load locations, in order: `$XDG_DATA_HOME/tortoisegit/translations/`,
  every `$XDG_DATA_DIRS` entry + `tortoisegit/translations/` (the default
  `/usr/local/share:/usr/share` covers `cmake --install --prefix /usr` and
  `/usr/local`), plus the relocatable `<appdir>/../share/tortoisegit/
  translations/` and `<appdir>/translations/` next to the binary.

The language resolves as: `git config tortoisegit.language` (merged
repo+global — repo-local overrides global, like every other Settings
value) when its catalog exists, otherwise the system locale's first
language with an available catalog; the untranslated English source is the
fallback. Gettext modifier catalogs such as `sr@Cyrl` and `sr@latin` are
supported; locale scripts `Cyrl` and `Latn` select their corresponding
modifier catalog before trying a generic language catalog. The Settings →
General "Language" combo enumerates the installed catalogs ("System default"
= config unset), persists the choice into
`tortoisegit.language` through `git config` and shows the restart hint —
the translation is applied on the next start, matching the upstream
TortoiseGit behavior (no live retranslation of open dialogs).

### Bug-ID / bugtraq integration (Wave C)

The simplified port of upstream's `IBugTraqProvider` support
(`src/TortoiseProc/ProjectProperties.{h,cpp}`); `BugTraqConfig`
(`src/bugtraq.{h,cpp}`) reads two git config keys:

- `tortoisegit.bugtraq.url` — the tracker URL template containing the
  `%BUGID%` placeholder (a URL without it is used as-is);
- `tortoisegit.bugtraq.logregex` — a **single** regex; capture group 1 is
  the bug ID (the whole match when the pattern has no group). Upstream's
  multi-pattern logregex (two newline-separated regexes) is **out of
  scope** for this wave, as are the provider-specific options
  (`warnifnoissue`, number-only `checkre`, message-append templates).

The commit dialog re-runs the match live over the message: matched IDs
appear (unique, in order of first appearance) as links with the ID
percent-encoded into the URL, opened through `QDesktopServices` →
`xdg-open`; the resolved URL of the first ID is previewed next to them and
"Insert bug ID" appends a typed ID to the message. The whole row is hidden
when the feature is unconfigured — including an invalid regex, which
disables it rather than silently mis-matching.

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
  (include-untracked) and an explicit keep-index test asserting that
  `--keep-index` leaves the staged content intact in index and work tree
  while the unstaged delta goes into the stash, rename, ignore writes,
  glob-pattern matching, tar/zip/directory export and a `git mergetool`
  round-trip with a fake merge tool — against fixture repositories created in
  `QTemporaryDir`.
- `tst_models` — StatusModel / LogModel row and column counts, data roles,
  header data, and the staged-toggle behavior against a temporary repository.
- `tst_graphmodel` — the revision-graph lane layout: injected synthetic
  topological orders (linear chain, branch/merge, octopus merge, orphan
  chains, off-window parents, first-parent emphasis) with exact lane/edge
  expectations, plus fixture repositories through the real
  `git log --all --topo-order` load path (linear, branch/merge, octopus,
  orphan root, empty repo, lane stability across reloads) and the table
  model roles.
- `tst_launcher` — the tool launcher contracts with fake binaries on PATH:
  exact argv per §B1/§5.3/§C1 (`tortoiseblame <file> --rev <rev>`,
  `tortoiseudiff <file>`, `tortoiseidiff <left> <right>` and the
  `tortoisemerge` three-way form), working directory, PATH resolution, the
  missing-binary error path, the non-blocking detached start, the diff
  temp-file lifecycle, binary-safe HEAD extraction and conflict-stage
  extraction (including missing-stage and missing-worktree-file errors).
- `tst_dialogs` — constructs each phase-1 dialog offscreen and verifies data
  wiring (model contents, widget lookup, diff loading, config filter).
- `tst_dialogs2` — constructs every phase-2 dialog offscreen against fixture
  repositories: prefills (clone/rename/ignore), an end-to-end streamed clone
  and an end-to-end conflicted merge through the dialog (conflicts dialog
  opens and lists the unmerged path), mark-resolved in the Resolve dialog,
  tag create through the Tag manager, stash save through the Stash manager
  (including an end-to-end keep-index run asserting the staged content
  survives in index and work tree), revert/rename/ignore/export through
  their dialogs, the Resolve dialog's TortoiseMerge action availability,
  the cleanup preview tree, the Settings "External tools" round-trip, the CommitHistory file
  (dedupe, 25-entry cap) and the Log dialog's "Copy SHA" action.
- `tst_dialogs3` — the Wave-B wiring offscreen: the Revision Graph dialog
  (model/lanes/delegate column, start revision, details pane, empty repo)
  and the context-menu launcher actions against fake tools on PATH: Log
  dialog Blame/revision diff/file diff/revision-graph action, Commit dialog
  TortoiseUDiff (staged and unstaged), Compare-images with the extracted
  HEAD image, and the Resolve dialog's TortoiseMerge launch with exact stage
  contents and no implicit staging.
- `tst_wavec` — the Wave-C features offscreen: the bugtraq regex parsing
  matrix (capture-group/whole-match fallback, anchors, case sensitivity,
  dedupe order, `%BUGID%` percent-encoding) and config resolution
  (no-config/invalid-regex → hidden, live links + URL preview + insert
  helper through the Commit dialog); the §B2 catalog discovery and
  translator wiring with a temp dir as `XDG_DATA_HOME` (search dirs, catalog
  listing with noise, install + retranslate round-trip against a committed
  one-message `.qm` fixture, optional `qtbase` copy, missing-catalog
  fallback, `tortoisegit.language` config round-trip and the Settings
  Language combo incl. "System default" unsetting the key); and the hooks
  catalog (sample/execute-bit detection, missing dir, `core.hooksPath`
  override) plus the Settings Hooks tab against fixture hooks directories
  (states, read-only content view, missing-dir marking).
- `tst_smoke` — runs the real binary in a child process: `--version`,
  `--help` (including the phase-2 commands and `revisiongraph`), exit codes
  2 (usage), 1 (outside a work tree, headless), 2 (phase-1 command inside a
  work tree, headless), 1 (phase-2/v2.1 commands headless — no `--headless`
  variant implemented) and 0 (headless about).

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
commands keep their phase-1 exit code `2`). The Wave-B **v2.1** addition
(`revisiongraph`) follows the same semantics.

Wave B adds two documented choices (details above):

- `revisiongraph` is a **v2.1 CLI addition** (both syntaxes, `--path`
  required, headless exit `1`) — it extends the phase-2 headless semantics.
- The `tortoiseudiff` launcher uses the **file form** of §5.3's
  `tortoiseudiff [file|-]` (temp `.diff` file) because `startDetached`
  cannot feed stdin; this is within the contract and required by the
  launcher mechanics ("never block the UI on tool exit").

## License

GPLv2, like TortoiseGit itself (see `LICENSE` at the repository root).
