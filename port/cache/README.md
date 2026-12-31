# port/cache — `tgitcached` status cache daemon + `tgitcache` CLI

Cross-platform TortoiseGit port (Phase 2, Linux-first). This component is
the **TGitCache.exe equivalent**: a user-space status cache daemon that
watches registered git worktrees and answers status queries in
milliseconds, so that Wave B overlay icons (and anything else) never need
to run a full `git status` per folder.

It replaces upstream's `src/TGitCache` (Windows service + pipe protocol)
with a plain Linux process, a unix-domain socket under `XDG_RUNTIME_DIR`,
**inotify** for change detection and **libgit2** (via
[`libtgitcore`](../core), built from the same checkout — ROADMAP-PHASE2
§4) for status snapshots.

## Deliverables

| Binary | Role |
|---|---|
| `tgitcached` | the daemon: registry, watchers, snapshot cache, socket protocol |
| `tgitcache` | the client CLI — the binding query contract (§5.2) |

```
tgitcache CLI ──connect/spawn──▶ tgitcached ──inotify──▶ worktree
      ▲                              │
      └──── porcelain JSON ◀── libgit2 snapshots (libtgitcore)
```

## The binding query contract (ROADMAP-PHASE2.md §5.2)

```console
$ tgitcache status /path/to/repo
[
  {"path":"README.md","x":32,"y":109,"staged":false,"unmerged":false},
  {"path":"new.txt","x":63,"y":63,"staged":false,"unmerged":false}
]
```

* Prints the same porcelain-v2-equivalent JSON as `tgit status
  --porcelain` — a JSON array, **one object per line**, identical keys:
  `path`, `x`, `y` (porcelain codes as ASCII integers), optional
  `origPath`, `staged`, `unmerged`. A clean worktree prints `[]`.
  Entries are sorted by path, like `tgit`.
* Answered **from cache**; the daemon is spawned/started on demand when
  nobody is listening (socket under `XDG_RUNTIME_DIR`; `--socket`
  overrides).
* Exit codes: **0** ok, **1** not a worktree / error (unregistered or
  refresh failure), **2** usage error.

Status semantics are exactly `tgit status`'s (libtgit2 status via
libtgitcore): untracked files recursed and included, ignored files not
included, conflicts reported as `UU`. Staged renames appear as the
equivalent delete+add pair (libgit2's status semantics without rename
detection — identical to `tgit status --porcelain`).

Subcommands: `status <path>`, `register <path>`, `unregister <path>`,
`list [--porcelain]`, `stop`. `register`/`unregister`/`status` start the
daemon on demand; `list` reads the registry file and works offline;
`stop` is idempotent (exit 0 when nothing runs) and waits up to 5 seconds
for the daemon to exit before reporting success.

## Registration model

* **Explicit registration** — `tgitcache register <path>` (any path
  inside the worktree; the root is resolved via git discovery). Querying
  an unregistered worktree is the contract's exit-1 case: the CLI tells
  the user to register. Wave B overlays register the worktrees they
  render (they already run `git rev-parse` for worktree detection).
* **Persistent registry** — `$XDG_STATE_HOME/tgitcache/registry.json`
  (default `~/.local/state/...`). Survives daemon restarts and crashes;
  corrupted files are quarantined (`*.corrupt`) and rebuilt, so a broken
  state can never wedge the daemon.
* **Bounded memory** —
  * registry LRU cap: `--max-worktrees` (default 128) least-recently-used
    worktrees; `unregister` frees the watcher and the snapshot
    immediately.
  * snapshot LRU cap: `--max-snapshots` (default 16) resident status
    vectors; evicted worktrees keep their watcher and refresh on the next
    query.
  * inotify budget: `--max-watches` (default 10000 directories per
    worktree); when exceeded (or inotify is unavailable) the worktree
    degrades to **poll mode** (rescan every `--poll-fallback-ms`, default
    2 s — only in degraded mode; the daemon's event loop sleeps between
    rounds, there is no busy loop).

## Daemon design

Single-threaded `poll()` event loop:

```
poll() ──┬─ listen socket  → accept, read one JSON request line,
         │                   dispatch, write one JSON response, close
         ├─ inotify fds     → drain events → mark worktrees dirty
         ├─ signal pipe    → SIGTERM/SIGINT → graceful shutdown
         └─ timeout        → due refreshes (coalesced bursts / poll mode)
```

* **Snapshots**: a full libgit2 status per worktree
  (`tgitcore::status`, identical to `tgit`). The repository handle is
  re-opened per refresh, so index/HEAD changes are always observed.
* **Incremental refresh**: the watcher only decides *when* to recompute;
  filesystem events are debounced (change coalescing, below), and a query
  on a dirty worktree refreshes synchronously (bounded staleness, below).
  An idle daemon blocks in `poll()` — measured idle CPU is ~0 s over
  5 s (see benchmark).
* **Change coalescing** (`include/tgitcache/policy.hpp`): the first event
  arms a deadline `--debounce-ms` (default 150 ms) into the future;
  later events re-arm it, capped at `--max-wait-ms` (default 2000 ms)
  after the first event — so a checkout rewriting thousands of files
  costs one rescan, and a continuous event stream still refreshes.
* **Bounded staleness** (`--max-staleness-ms`, default 30000 ms): a
  snapshot is served from cache only while no events are pending **and**
  its age is within the bound; otherwise the query triggers an on-demand
  refresh. This bounds the worst case for changes inotify could not
  observe (e.g. network filesystems).
* **Single instance**: an exclusive `flock` on `<socket>.lock` plus a
  connect-probe of a pre-existing socket file. A crashed daemon leaves a
  stale socket file behind; the probe distinguishes live from stale and
  the lock makes concurrent auto-starts safe (losers wait for the
  winner's socket).
* **Graceful stop**: `tgitcache stop` (protocol op) or SIGTERM/SIGINT;
  the daemon flushes the registry, removes its socket and exits 0. The CLI
  waits for that exit, so callers can safely clean up its runtime state.

## Protocol

One connection per request: client connects, sends **one JSON line**,
reads **one JSON line**, closes. Compact UTF-8, `\n`-delimited.

Requests:

```json
{"op":"status","path":"/abs/path"}     {"op":"register","path":"/abs"}
{"op":"unregister","path":"/abs"}      {"op":"list"}
{"op":"ping"}                          {"op":"stop"}
```

Responses (`status` shown; `entries` uses the same object shape as the
CLI contract output):

```json
{"ok":true,"op":"status","root":"/abs","id":"0f4c1b1e9d2a4b77","count":2,
 "fromCache":true,"ageMs":42,"refreshMs":3,
 "entries":[{"path":"a.txt","x":32,"y":109,"staged":false,"unmerged":false}]}
```

Errors: `{"ok":false,"op":"status","kind":"notFound","error":"not a
registered worktree: …"}` with `kind` one of `generic`, `notFound`,
`invalidArgument`, `io`, `git`, `process`, `usage` (libtgitcore error
kinds). `register` echoes `already:true` for re-registration; `list`
carries `worktrees:[{id,path,addedAt,lastUsed}]`; `ping` carries `pid` and
`version`.

### Socket + file layout

| Path | Purpose |
|---|---|
| `$XDG_RUNTIME_DIR/tgitcache/daemon.sock` | daemon socket (fallback: `/tmp/tgitcache-$UID/…` when `XDG_RUNTIME_DIR` is unset — e.g. WSL without systemd) |
| `<socket>.lock` | single-instance flock |
| `$XDG_STATE_HOME/tgitcache/registry.json` | persistent worktree registry |
| `$XDG_STATE_HOME/tgitcache/daemon.log` | daemon log (auto-started instances log here; `--log -` goes to stderr) |

## Building

C++17, CMake ≥ 3.16. This is a standalone CMake project that builds
`port/core` **from the same checkout** as a subproject (port/core is used
as-is, never modified):

```bash
cmake -S port/cache -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Options: `TGITCACHE_BUILD_TESTS` (default ON), `TGITCACHE_BUILD_CORE_CLI`
(default OFF; ON builds core's `tgit` for the benchmark reference column).
Debian/Ubuntu packages (see TESTENV.md §2): `build-essential cmake
ninja-build pkg-config libgit2-dev catch2 git python3`. libgit2 is linked
via pkg-config (`PkgConfig::GIT2`) — TESTENV.md §2.1.

### WSL (local dev machine)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
  /mnt/d/Repos/tortoise_git/TortoiseGit_Agent7/port/cache/scripts/wsl-build-and-test.sh
```

Builds to `~/build/cache` at `-j6`, runs ctest; `TGIT_RUN_INTEGRATION=1`
also runs the integration script and the benchmark. Environment
overrides: `TGIT_BUILD_DIR`, `TGIT_BUILD_JOBS`, `TGIT_BUILD_TYPE`,
`TGIT_CXX`, `TGIT_CLEAN=1`.

### Optional systemd user unit

No hard systemd dependency — the CLI auto-starts the daemon. For an
always-on daemon install `systemd/tgitcached.service` into
`~/.config/systemd/user/` and `systemctl --user enable --now
tgitcached.service` (see the file header).

## Tests

* **Catch2 unit tests** (`ctest`, hermetic — temp dirs and a temp HOME
  only): JSON parse/serialize and byte-exact escaping; debounce/burst-cap
  coalescing; staleness boundaries; registry persistence, LRU eviction,
  corrupt-file recovery, longest-prefix lookup; contract output pinned
  byte-for-byte against `tgit --porcelain` strings; protocol round-trips.
* **In-process daemon integration tests**: a real daemon on a temp
  socket serving real temp repositories — registration, equivalence with
  a direct libtgitcore status, inotify-driven incremental refresh
  (write/stage/nested-dir/delete), staleness-forced refresh, snapshot
  LRU, restart resilience, stop op, malformed protocol handling.
* **CLI shutdown integration test** (`tests/integration_stop.py`, run by
  CTest): a fake daemon acknowledges `stop` before finishing its exit, and
  the test asserts that the CLI does not return until shutdown completes.
* **Shell integration script** (`scripts/integration.sh`, run by CI):
  creates a temp repo, registers it, and after each mutation (untracked
  files, modify, stage, staged rename, delete, staged delete, merge
  conflict) asserts that `tgitcache status` output is equivalent to a
  freshly parsed `git status --porcelain=v2 -z --untracked-files=all`
  (`scripts/porcelain_check.py`, which documents the two normalized
  representation differences: staged-rename expansion and `UU` conflict
  codes). Also exercises exit codes, the register/unregister lifecycle,
  `list --porcelain` shape, graceful restart and `kill -9` crash
  resilience (stale socket recovery).

```bash
TGITCACHE_BIN_DIR=build bash port/cache/scripts/integration.sh
```

## Benchmark

`scripts/benchmark.sh` (run by CI): temporary repo, median over 5–10 runs,
WSL2 Debian 13, gcc 14 `-O3` (Release), worktree on ext4.

| query | ~1000 files | ~5000 files |
|---|---|---|
| `tgitcache status` — **warm (cached)** | **~2 ms** | **~2 ms** |
| `tgitcache status` — cold (first snapshot) | ~8 ms | ~20 ms |
| `git status --porcelain=v2 -z` (fresh, reference) | ~4 ms | ~22 ms |
| `tgit status --porcelain` (libgit2, no cache) | ~10 ms | ~18 ms |
| idle CPU (registered daemon, 5 s window) | ≤0.01 s | 0.000 s |

The takeaway is the **warm** row: a cached answer is a socket round-trip
away (~2 ms) and stays constant as the worktree grows, while every
fresh-status path scales with the repo (≥10 ms at 5k files) — at 5000
files `tgitcache status` is ~10× faster than a fresh `git status`, and
the idle daemon consumes no measurable CPU (it blocks in `poll()`, no
polling loop while inotify is healthy). The script asserts the loose
bounds (warm < cold, warm < 500 ms, idle < 0.2 s) so CI stays green on
noisy runners, and prints the actual numbers above the assertions.
Reproduce with:

```bash
TGITCACHE_BIN_DIR=build bash port/cache/scripts/benchmark.sh
TGITCACHE_FILES=5000 TGITCACHE_BIN_DIR=build bash port/cache/scripts/benchmark.sh
```

## Troubleshooting

* **"cannot connect to tgitcached … / did not become ready"** — check
  `$XDG_STATE_HOME/tgitcache/daemon.log`; the most common cause is the
  binary not found (`TGITCACHE_DAEMON_PATH` overrides the auto-start
  lookup).
* **"another tgitcached instance owns …"** — a second daemon cannot start
  while one holds the lock; connect to it instead (that message from the
  CLI means the auto-start lost a legitimate race and will retry the
  connect, not an error you should see).
* **Stale socket after a crash** — automatic: the lock is gone, the
  connect probe fails, the stale socket file is unlinked and rebound on
  the next start.
* **High CPU on huge repos / network shares** — inotify unavailable or
  the watch budget exceeded degrade a worktree to poll mode (every
  `--poll-fallback-ms`); raise `--max-watches` or `--max-staleness-ms`
  to trade freshness for cost. Network filesystems under `/mnt/*` in WSL
  (9P/drvfs) do not emit reliable inotify events — keep worktrees in
  the Linux filesystem.
* **Registry problems** — `$XDG_STATE_HOME/tgitcache/registry.json` is
  plain JSON; a corrupt file is renamed `registry.json.corrupt` and the
  daemon continues with an empty registry.

## Ownership note

`port/cache/**` + `.github/workflows/port-cache.yml` (Wave A, cache
agent). Links `libtgitcore` from `port/core` as it exists on master —
built from the same checkout, never modified (ROADMAP-PHASE2.md §3/§4).
