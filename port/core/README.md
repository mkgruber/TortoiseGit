# port/core — `libtgitcore` + `tgit` CLI

Cross-platform core library of the TortoiseGit port (Phase 1, Linux-first).
`libtgitcore` wraps [libgit2](https://libgit2.org) for the hot paths
(repository discovery, status, revwalk, index/commit, config) and the
`git` CLI where upstream TortoiseGit uses `git.exe` (network operations,
stash, branch checkout/delete, diff output) — see PORTING.md §6 for the
rationale: shelling out keeps ssh agents, credential helpers, hooks and
user config working unchanged.

The `tgit` CLI exposes the library over subcommands and doubles as the
integration-test surface. It is a foundation for the Qt GUI (`port/app`)
and later phases (status cache daemon, consolidating `port/shell` onto
this library).

## Building

C++17, CMake ≥ 3.16, libgit2 (via pkg-config), Catch2 v3 for the tests:

```bash
cmake -S port/core -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Options:
- `TGITCORE_BUILD_CLI` (default `ON`) — build the `tgit` executable
- `TGITCORE_BUILD_TESTS` (default `ON`) — build and register the Catch2 test suite

Debian/Ubuntu packages (as used by CI and the Docker image):

```
build-essential cmake ninja-build pkg-config libgit2-dev catch2 git
```

> **Note:** libgit2 must be linked via pkg-config
> (`pkg_check_modules(GIT2 REQUIRED IMPORTED_TARGET libgit2)` →
> `PkgConfig::GIT2`). `find_package(git2)` fails to link on Debian 13 and
> current ubuntu runners (missing unversioned `libgssapi_krb5.so`);
> see TESTENV.md §2.1.

### WSL (local dev machine)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
  /mnt/d/Repos/tortoise_git/TortoiseGit_Agent1/port/core/scripts/wsl-build-and-test.sh
```

The script configures, builds and runs ctest with the build directory at
`~/build/core2`, parallelism capped at `-j6` (shared VM). Environment
overrides: `TGIT_BUILD_DIR`, `TGIT_BUILD_JOBS`, `TGIT_BUILD_TYPE`,
`TGIT_CXX` (e.g. `clang++`), `TGIT_CLEAN=1`.

### Docker (reproducible build environment)

```bash
docker build -t tgitcore-build -f port/docker/Dockerfile.build port/docker
docker run --rm -v "$(pwd):/src:ro" tgitcore-build bash /src/port/docker/build-and-test.sh
```

The image is Debian 13 with the toolchain of TESTENV.md §2
(gcc/clang, CMake, Ninja, libgit2, Catch2, git). CI runs exactly this
in the `docker` job of `.github/workflows/port-core.yml`.

## Modules (public API in `include/tgitcore/`)

| Header | Contents |
|---|---|
| `error.hpp` | the error model (below) |
| `process.hpp` | run external programs, capture stdout/stderr/exit code |
| `repo.hpp` | repository init (worktree/bare + initial branch), worktree discovery + admin-dir helpers (ported from `src/Git/GitAdminDir.cpp`), `Repository` RAII wrapper |
| `index.hpp` | add, remove and reset via the git CLI, including recursive pathspecs and path-limited mixed reset |
| `status.hpp` | working tree + index status (libgit2 and porcelain-v2 CLI parser) |
| `log.hpp` | commit history (`RevisionEntry`, mirroring `src/Git/GitRev.h`) |
| `branch.hpp` | list/create (libgit2), switch/delete (git CLI) |
| `commit.hpp` | staging, commit, amend (libgit2) |
| `diff.hpp` | text diff and numstat via the git CLI |
| `config.hpp` | get/set/unset on repo & global config (libgit2) |
| `sync.hpp` | remotes, fetch/pull/push via the git CLI |
| `stash.hpp` | stash list/push/pop/apply/drop via the git CLI |
| `tag.hpp` | tags: list/create/delete (libgit2), verify (git CLI, gpg) |
| `reflog.hpp` | reflog of HEAD and per-ref (libgit2, newest first) |
| `refs.hpp` | all refs with kind + peeled targets (libgit2, `for-each-ref --peel` semantics) |
| `mv.hpp` | `git mv` wrapper + filesystem move for untracked paths |
| `ignore.hpp` | ignore patterns (.gitignore / .git/info/exclude) + `git check-ignore` queries |
| `export.hpp` | export a revision to a directory/tar/zip (`git archive`) |
| `clone.hpp` | clone: libgit2 for local sources, git CLI otherwise (ssh etc.) |
| `mergestate.hpp` | in-progress operation detection (MERGE_HEAD/rebase-*/…) + conflict enumeration (libgit2 index conflicts) |
| `cleanup.hpp` | `git clean` wrapper with dry-run listing (files/dirs/ignored split) |
| `submodule.hpp` | submodule list/status/summary/update/init via the git CLI |
| `worktree.hpp` | linked worktree listing (`git worktree list --porcelain`) |

Each header documents which side (libgit2 vs CLI) implements what and
why, where that mirrors an upstream `src/Git` component.

`repo::init` uses libgit2. `add_paths`, `remove_paths` and
`reset_repository` deliberately use the git CLI: this preserves Git's exact
recursive pathspec matching, unmatched-path errors, ignore rules, removal
safety checks and path-limited reset behavior. The existing `stage()` and
`commit()` hot paths remain libgit2-based. Removal requires `--recursive`
for directories, and only mixed reset accepts path filters. As with
`git reset --hard`, hard reset restores tracked content but does not delete
untracked files.

## Error model

The whole API uses one consistent pattern: no exceptions for expected
failures; every fallible operation returns `tgitcore::Result<T>`, which
holds either a value or a `tgitcore::Error{kind, code, message}`
(`include/tgitcore/error.hpp`):

```cpp
tgitcore::Result<tgitcore::Repository> repo = tgitcore::Repository::open(path);
if (!repo)
    std::cerr << repo.error().message << "\n";
else
    for (const auto& entry : tgitcore::status(repo.value()).value())
        std::cout << entry.x << entry.y << " " << entry.path << "\n";
```

- `Error::kind` — coarse category (`NotFound`, `GitError`, `ProcessError`, …)
- `Error::code` — libgit2 error code, process exit code or errno
- `Error::message` — human-readable, includes context ("git push origin failed: …")
- `Result<void>` is the natural specialization for operations without payload.
- The only exceptions that can escape are `std::bad_alloc` and
  `std::logic_error` from misusing a `Result` (programmer error).

The `tgit` CLI maps errors to exit codes: `0` success, `1` git/runtime
error, `2` usage error (see PORTING.md §5).

## CLI usage

```
tgit <command> [options] [--] [paths]
```

| Command | Purpose |
|---|---|
| `tgit init [path] [--bare] [--initial-branch <name>]` | create a worktree or bare repository |
| `tgit add --all`, `tgit add [--] <path>...` | stage new, modified and deleted paths (`-A` is the `--all` alias) |
| `tgit remove [--cached] [--force] [--recursive] [--] <path>...` | remove paths (`rm` alias); `--cached` keeps worktree files, directories require `--recursive`/`-r` |
| `tgit reset [--soft\|--mixed\|--hard] [target] [-- <path>...]` | reset (default mixed `HEAD`); only mixed mode accepts path filters |
| `tgit status [path]` | grouped human status listing |
| `tgit log [-n N] [--all] [--range A..B] [-- path]` | history, newest first |
| `tgit branch [--all]`, `--create`, `--switch`, `--delete [--force]` | branch management (`tgit switch <name>` is an alias) |
| `tgit commit -m <msg> [--amend] [--allow-empty] [-- paths]` | stage paths (if given) and commit |
| `tgit config get\|set\|unset <name> [value] [--global]` | config access (repository level by default) |
| `tgit diff [--cached] [--numstat] [-- paths]` | unified diff or per-file statistics |
| `tgit stash list\|push [-k] [-m msg] [-- paths]\|pop\|apply\|drop [stash@{n}]` | stash operations |
| `tgit remote` | list remotes |
| `tgit fetch\|pull\|push [remote [refspec...]]` | network operations via the git CLI |
| `tgit tag [list]`, `tag create <name> [-m msg] [target]`, `tag delete <name>`, `tag verify <name>` | tag management (annotated with `-m`, else lightweight) |
| `tgit reflog [ref] [-n N]` | reflog of HEAD or a ref, newest first |
| `tgit ref list` | all refs with kind and peeled targets |
| `tgit mv <from> <to> [--force]` | move/rename (`git mv`; untracked paths move on the filesystem) |
| `tgit ignore add\|list\|remove <pattern> [--exclude]`, `ignore check <path>...` | ignore patterns (`.gitignore`, or `.git/info/exclude` with `--exclude`) |
| `tgit export [--format dir\|tar\|zip] --output <path> [rev]` | export a revision (`git archive`) |
| `tgit clone <url> <path> [--recursive] [--branch b] [--depth n]` | clone (libgit2 locally, git CLI for ssh/https) |
| `tgit conflicts` | in-progress operation state + conflicted paths with stage hashes |
| `tgit cleanup [-n\|-f] [-d] [-x]` | remove untracked files (dry-run by default) |
| `tgit submodule list\|status [--recursive]\|summary\|update [--init]\|init [path]` | submodule basics |
| `tgit worktree list` | main + linked worktrees |
| `tgit version`, `--help`, `--version` | meta |

`--porcelain` switches any output to JSON: list commands print a JSON
array with one compact object per line; others print a single object.
Examples:

```bash
$ tgit status --porcelain
[
  {"path":"a.txt","x":32,"y":77,"staged":false,"unmerged":false},
  {"path":"new.txt","x":63,"y":63,"staged":false,"unmerged":false}]
```

(`x`/`y` are the porcelain status character codes, e.g. 32 = space,
77 = `M`, 63 = `?`.)

```bash
$ tgit log -n 1 --porcelain
[
  {"hash":"…","abbrev":"…","author":"T Git","refs":["HEAD","master"],…}]
```

## Tests

```bash
ctest --test-dir build --output-on-failure
```

- **Unit tests** (no repository needed): porcelain-v2 parser, numstat
  parser, log formatting helpers, admin-dir logic on synthetic
  directory structures, config key validation, JSON writer, clean-
  output and submodule status line parsers.
- **Integration tests**: real temporary repositories (libgit2 init):
  discovery, status transitions, conflicts, history, ranges, path
  filters, branch round trips, stage/commit/amend, diff/numstat,
  config levels, stash round trips, push/fetch/pull against a local
  bare repo (offline), plus CLI smoke tests via the built `tgit`.
  Phase-2 modules add: tag round trips (annotated/lightweight, push
  + clone visibility, unsigned-verify failure), reflog (HEAD + per-ref,
  limit), ref browsing (kinds, peeling, detached HEAD, bare),
  rename/move (tracked via `git mv`, directories, untracked on the
  filesystem), ignore round trips (`.gitignore` and
  `.git/info/exclude`, check-ignore), export (directory/tar/zip,
  rev selection), clone (local libgit2 with progress callback, CLI,
  dispatch, `--recursive` with a temp submodule source), merge/rebase/
  cherry-pick state detection and conflict enumeration (stage hashes
  verified against `git rev-parse :1/:2/:3`), cleanup (dry-run split,
  force, `-d`, `-x`), submodule list/deinit/init/update with local
  temp sources, and worktree listing (main, linked, detached, locked,
  bare).
- Repository init and index operations: nested worktree and bare init with
  initial branches, invalid branch names, recursive add with modifications
  and deletions, unmatched/unsafe pathspecs, cached/forced/recursive remove,
  soft/mixed/hard reset, path-limited mixed reset and CLI human/JSON output
  and exit codes.
- Hermetic: the suite redirects `HOME` to a temp directory and sets
  `GIT_CONFIG_NOSYSTEM=1`, so it never touches your real repositories
  or global git config. No network access needed (clone/fetch tests
  use local bare repositories only).

The git binary can be overridden with `TGIT_GIT_BINARY` (used by the
library) and `TGITCORE_CLI_PATH` (locates the CLI binary for the CLI
tests; defaults to `./tgit` in the CTest run directory).
