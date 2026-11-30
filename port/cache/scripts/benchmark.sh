#!/usr/bin/env bash
# TortoiseGit cross-platform port — status cache (libtgitcache)
#
# Documented benchmark: cold vs warm `tgitcache status` latency on a
# temporary repository with ~1000 tracked files, compared with a fresh
# `git status --porcelain=v2` (and `tgit status --porcelain` when the
# core CLI was built). Also verifies the "no busy loops" requirement:
# an idle registered daemon must consume ~0 CPU.
#
# Hermetic: temp repo, redirected XDG dirs; the daemon is stopped and
# the temp tree removed on exit.
#
# Environment:
#   TGITCACHE_BIN_DIR  directory holding tgitcache + tgitcached (default: .)
#   TGITCACHE_FILES     file count of the benchmark repo   (default: 1000)
#   TGITCACHE_WARM_RUNS measured warm query count          (default: 10)

set -euo pipefail

BIN_DIR="${TGITCACHE_BIN_DIR:-.}"
FILE_COUNT="${TGITCACHE_FILES:-1000}"
WARM_RUNS="${TGITCACHE_WARM_RUNS:-10}"
TMP="$(mktemp -d)"

export XDG_RUNTIME_DIR="$TMP/run"
export XDG_STATE_HOME="$TMP/state"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_STATE_HOME"

cleanup()
{
    "$BIN_DIR/tgitcache" stop >/dev/null 2>&1 || true
    rm -rf "$TMP"
}
trap cleanup EXIT

# elapsed milliseconds for a command, with its stdout discarded
time_ms()
{
    local start end
    start=$(date +%s%N)
    "$@" >/dev/null
    end=$(date +%s%N)
    echo $(( (end - start) / 1000000 ))
}

median()
{
    # integer median (halves round to nearest — bash arithmetic needs integers)
    printf '%s\n' "$@" | sort -n | awk '{ a[NR]=$1 } END { if (NR % 2 == 1) printf "%.0f", a[(NR+1)/2]; else printf "%.0f", (a[NR/2]+a[NR/2+1])/2 }'
}

printf '== tgitcache benchmark ==\n'
printf 'repo: %d files in %s\n\n' "$FILE_COUNT" "$TMP/repo"

# ---------------------------------------------------------------- setup
REPO="$TMP/repo"
git init -q "$REPO"
git -C "$REPO" config user.name "T Git"
git -C "$REPO" config user.email "tgit@example.com"
git -C "$REPO" config commit.gpgsign false

mkdir -p "$REPO/src/gen"
for i in $(seq 1 "$FILE_COUNT"); do
    printf 'file %d\nline 2\nline 3\n' "$i" > "$REPO/src/gen/file$i.txt"
done
echo "readme" > "$REPO/README.md"
git -C "$REPO" add -A
git -C "$REPO" commit -qm "benchmark repo"

# ------------------------------------------------------ measured queries
"$BIN_DIR/tgitcache" register "$REPO" >/dev/null

# cold: the first status must compute a fresh libgit2 snapshot
COLD_MS=$(time_ms "$BIN_DIR/tgitcache" status "$REPO")

# warm: answered from the cached snapshot
warm_samples=()
for i in $(seq 1 "$WARM_RUNS"); do
    warm_samples+=("$(time_ms "$BIN_DIR/tgitcache" status "$REPO")")
done
WARM_MS=$(median "${warm_samples[@]}")

# reference: a fresh `git status` per invocation
git_samples=()
for i in $(seq 1 5); do
    git_samples+=("$(time_ms git -C "$REPO" status --porcelain=v2 -z)")
done
GIT_MS=$(median "${git_samples[@]}")

# optional reference: the tgit core CLI (same libgit2 status, no cache)
TGIT_NOTE="not built"
TGIT_BIN="${TGIT_TGIT_BIN:-}"
if [[ -z "$TGIT_BIN" ]]; then
    for candidate in "$BIN_DIR/tgit" "$BIN_DIR/tgitcore/tgit" "$(command -v tgit || true)"; do
        if [[ -n "$candidate" && -x "$candidate" ]]; then
            TGIT_BIN="$candidate"
            break
        fi
    done
fi
if [[ -n "$TGIT_BIN" ]]; then
    tgit_samples=()
    for i in $(seq 1 5); do
        tgit_samples+=("$(time_ms "$TGIT_BIN" status --porcelain "$REPO")")
    done
    TGIT_NOTE="$(median "${tgit_samples[@]}")"
fi

# ------------------------------------------------------------ idle CPU
DAEMON_PID="$(pgrep -f "tgitcached.*$TMP" | head -1 || true)"
IDLE_NOTE="daemon pid not found"
IDLE_OK="unknown"
if [[ -n "${DAEMON_PID}" ]]; then
    CLK_TCK=$(getconf CLK_TCK)
    read -r _ _ _ _ _ _ _ _ _ _ _ _ _ utime0 stime0 _ < "/proc/$DAEMON_PID/stat" 2>/dev/null || true
    sleep 5
    read -r _ _ _ _ _ _ _ _ _ _ _ _ _ utime1 stime1 _ < "/proc/$DAEMON_PID/stat" 2>/dev/null || true
    if [[ -n "${utime1:-}" && -n "${stime1:-}" ]]; then
        idle_ticks=$(( (utime1 + stime1) - (utime0 + stime0) ))
        idle_seconds=$(awk -v t="$idle_ticks" -v c="$CLK_TCK" 'BEGIN { printf "%.3f", t / c }')
        IDLE_NOTE="${idle_seconds} s CPU over 5 s idle"
        IDLE_OK="ok"
        if awk -v s="$idle_seconds" 'BEGIN { exit !(s < 0.2) }'; then
            IDLE_OK="ok"
        else
            IDLE_OK="BUSY"
        fi
    fi
fi

# ------------------------------------------------------------- report
printf '\n| query                                     | median latency |\n'
printf '|-------------------------------------------|----------------|\n'
printf '| tgitcache status (cold: first snapshot)   | %13s ms |\n' "$COLD_MS"
printf '| tgitcache status (warm)                   | %13s ms |\n' "$WARM_MS"
printf '| git status --porcelain=v2 -z (fresh)      | %13s ms |\n' "$GIT_MS"
printf '| tgit status --porcelain (reference)       | %13s ms |\n' "${TGIT_NOTE:-not built}"
printf '\nidle CPU (registered, no changes, 5 s): %s [%s]\n' "$IDLE_NOTE" "$IDLE_OK"

# sanity assertions (loose bounds — CI runners are noisy)
status=0
if (( WARM_MS < COLD_MS )); then
    printf 'PASS: warm (%s ms) is faster than cold (%s ms)\n' "$WARM_MS" "$COLD_MS"
else
    printf 'FAIL: warm (%s ms) is not faster than cold (%s ms)\n' "$WARM_MS" "$COLD_MS"
    status=1
fi
if (( WARM_MS < 500 )); then
    printf 'PASS: warm latency %s ms < 500 ms\n' "$WARM_MS"
else
    printf 'FAIL: warm latency %s ms >= 500 ms\n' "$WARM_MS"
    status=1
fi
if [[ "$IDLE_OK" == "ok" ]]; then
    printf 'PASS: idle daemon consumes ~0 CPU\n'
else
    printf 'FAIL: idle daemon check: %s\n' "$IDLE_OK"
    status=1
fi

exit "$status"
