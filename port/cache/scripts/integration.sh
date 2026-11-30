#!/usr/bin/env bash
# TortoiseGit cross-platform port — status cache (libtgitcache)
#
# Shell-level integration test for the tgitcache/tgitcached pair:
# creates a temporary git repository, registers it with the daemon,
# mutates it and asserts after every step that `tgitcache status` output
# is equivalent to a freshly parsed `git status --porcelain=v2 -z`
# (scripts/porcelain_check.py). Also exercises the register/unregister
# lifecycle, exit codes and daemon restart/crash resilience.
#
# Hermetic: everything (repo, daemon socket, registry, log) lives in a
# mktemp directory; XDG_RUNTIME_DIR/XDG_STATE_HOME are redirected.
#
# Environment:
#   TGITCACHE_BIN_DIR   directory holding tgitcache + tgitcached
#                       (default: current directory)

set -euo pipefail

BIN_DIR="${TGITCACHE_BIN_DIR:-.}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TMP="$(mktemp -d)"
FAILURES=0

export XDG_RUNTIME_DIR="$TMP/run"
export XDG_STATE_HOME="$TMP/state"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_STATE_HOME"
export PATH="$BIN_DIR:$PATH"

cleanup()
{
    "$BIN_DIR/tgitcache" stop >/dev/null 2>&1 || true
    rm -rf "$TMP"
}
trap cleanup EXIT

say()    { printf '\n== %s ==\n' "$*"; }
pass()   { printf 'PASS: %s\n' "$*"; }
fail_test()
{
    printf 'FAIL: %s\n' "$*"
    FAILURES=$((FAILURES + 1))
}

expect_exit()
{
    local expected="$1"
    shift
    local output
    set +e
    output="$("$@" 2>&1)"
    local actual=$?
    set -e
    if [[ "$actual" == "$expected" ]]; then
        pass "$* -> exit $actual"
    else
        fail_test "$* -> exit $actual (expected $expected); output: $output"
    fi
}

# checks status equivalence between tgitcache and fresh git porcelain v2
check_equivalence()
{
    local label="$1"
    local repo="$2"
    local out="$TMP/status.json"
    "$BIN_DIR/tgitcache" status "$repo" > "$out"
    if python3 "$SCRIPT_DIR/porcelain_check.py" "$repo" "$out"; then
        pass "status equivalence: $label"
    else
        fail_test "status equivalence: $label"
    fi
}

# ----------------------------------------------------------------------------
say "setup: temporary repository"

REPO="$TMP/repo"
git init -q "$REPO"
git -C "$REPO" config user.name "T Git"
git -C "$REPO" config user.email "tgit@example.com"
git -C "$REPO" config commit.gpgsign false
echo "base" > "$REPO/a.txt"
mkdir -p "$REPO/dir"
echo "nested" > "$REPO/dir/b.txt"
git -C "$REPO" add -A
git -C "$REPO" commit -qm "initial"

say "daemon auto-start + registration"

expect_exit 0 "$BIN_DIR/tgitcache" register "$REPO"
if "$BIN_DIR/tgitcache" list | grep -qF "$REPO"; then
    pass "list shows the registered worktree"
else
    fail_test "list shows the registered worktree"
fi
# registering again is idempotent
expect_exit 0 "$BIN_DIR/tgitcache" register "$REPO"

say "equivalence: clean worktree"
check_equivalence "clean" "$REPO"

say "equivalence: mutations (untracked, modify, stage, rename, delete)"

# untracked file in a new nested directory
mkdir -p "$REPO/new/deep"
echo "untracked" > "$REPO/new/deep/file.txt"
sleep 0.3
check_equivalence "untracked file" "$REPO"

# modify a tracked file
echo "changed" > "$REPO/a.txt"
sleep 0.3
check_equivalence "modified file" "$REPO"

# stage the modification (index rewrite under .git/)
git -C "$REPO" add a.txt
sleep 0.3
check_equivalence "staged modification" "$REPO"

# staged rename (git detects R; the daemon reports delete+add —
# porcelain_check.py normalizes both sides; see its docstring)
git -C "$REPO" mv dir/b.txt dir/renamed.txt
sleep 0.3
check_equivalence "staged rename" "$REPO"

# unstaged delete of a tracked file
rm "$REPO/dir/renamed.txt"
sleep 0.3
check_equivalence "deleted file" "$REPO"

# staged delete
git -C "$REPO" rm -q --cached a.txt
sleep 0.3
check_equivalence "staged deletion" "$REPO"

say "equivalence: merge conflict"

git -C "$REPO" reset -q --hard HEAD
git -C "$REPO" clean -qfd
INITIAL_COMMIT="$(git -C "$REPO" rev-parse HEAD)"

# branch 1: add both.txt with one content
git -C "$REPO" checkout -q -B feature "$INITIAL_COMMIT"
echo "feature" > "$REPO/both.txt"
git -C "$REPO" add both.txt
git -C "$REPO" commit -qm "feature change"

# branch 2: add both.txt with another content (same new file)
git -C "$REPO" checkout -q -B conflicting "$INITIAL_COMMIT"
echo "conflicting" > "$REPO/both.txt"
git -C "$REPO" add both.txt
git -C "$REPO" commit -qm "conflicting change"

set +e
git -C "$REPO" merge -q feature >/dev/null 2>&1
merge_rc=$?
set -e
if [[ "$merge_rc" -ne 0 ]]; then
    sleep 0.3
    check_equivalence "merge conflict" "$REPO"
    pass "merge produced a conflict as expected"
else
    fail_test "expected a merge conflict, but the merge succeeded"
fi
git -C "$REPO" merge --abort >/dev/null 2>&1 || true
git -C "$REPO" reset -q --hard "$INITIAL_COMMIT"
git -C "$REPO" clean -qfd
sleep 0.3
check_equivalence "after conflict resolution" "$REPO"

say "status from a subdirectory resolves to the worktree"

SUBDIR_OUT="$TMP/subdir.json"
"$BIN_DIR/tgitcache" status "$REPO/dir" > "$SUBDIR_OUT"
if python3 "$SCRIPT_DIR/porcelain_check.py" "$REPO" "$SUBDIR_OUT"; then
    pass "subdirectory query returns the worktree status"
else
    fail_test "subdirectory query returns the worktree status"
fi

say "warm queries are served from the cache"

"$BIN_DIR/tgitcache" status "$REPO" > "$TMP/warm.json"
if python3 "$SCRIPT_DIR/porcelain_check.py" "$REPO" "$TMP/warm.json"; then
    pass "warm query stays equivalent"
else
    fail_test "warm query stays equivalent"
fi

say "exit codes"

expect_exit 2 "$BIN_DIR/tgitcache"
expect_exit 2 "$BIN_DIR/tgitcache" definitely-not-a-command
expect_exit 2 "$BIN_DIR/tgitcache" status
expect_exit 1 "$BIN_DIR/tgitcache" status "$TMP/not-a-repo"
mkdir -p "$TMP/not-a-repo"
expect_exit 1 "$BIN_DIR/tgitcache" status "$TMP/not-a-repo"
expect_exit 1 "$BIN_DIR/tgitcache" unregister "$TMP/not-a-repo"

say "list --porcelain is valid JSON with the contract keys"

if "$BIN_DIR/tgitcache" list --porcelain | python3 -c '
import json, sys
data = json.load(sys.stdin)
assert isinstance(data, list), "not a list"
for item in data:
    assert set(item.keys()) == {"id", "path", "addedAt", "lastUsed"}, item
    assert isinstance(item["id"], str) and len(item["id"]) == 16
print("list --porcelain OK")
'; then
    pass "list --porcelain shape"
else
    fail_test "list --porcelain shape"
fi

say "register/unregister lifecycle"

out="$("$BIN_DIR/tgitcache" unregister "$REPO")"
if [[ "$out" == "unregistered: $REPO" ]]; then
    pass "unregister echoes the exact worktree path"
else
    fail_test "unregister output corrupted: '$out'"
fi
expect_exit 1 "$BIN_DIR/tgitcache" status "$REPO"
out="$("$BIN_DIR/tgitcache" register "$REPO")"
if [[ "$out" == "registered: $REPO" ]]; then
    pass "register echoes the exact worktree path"
else
    fail_test "register output corrupted: '$out'"
fi
expect_exit 0 "$BIN_DIR/tgitcache" status "$REPO"

say "graceful stop and restart resilience"

expect_exit 0 "$BIN_DIR/tgitcache" stop
expect_exit 0 "$BIN_DIR/tgitcache" stop   # idempotent
# the registry survives the stop; the next query auto-starts the daemon
if "$BIN_DIR/tgitcache" list | grep -qF "$REPO"; then
    pass "registry survives the daemon stop"
else
    fail_test "registry survives the daemon stop"
fi
check_equivalence "after graceful restart" "$REPO"

say "crash resilience (kill -9, stale socket file)"

DAEMON_PID="$(pgrep -f "tgitcached.*$TMP" | head -1 || true)"
if [[ -n "${DAEMON_PID}" ]]; then
    kill -9 "$DAEMON_PID"
    sleep 0.2
    # the stale socket file is cleaned up and a fresh daemon takes over
    check_equivalence "after crash (stale socket)" "$REPO"
else
    fail_test "could not locate the daemon process for the crash test"
fi

# ----------------------------------------------------------------------------
say "summary"

if [[ "$FAILURES" -eq 0 ]]; then
    printf '\nALL INTEGRATION TESTS PASSED\n'
    exit 0
fi
printf '\n%d FAILURE(S)\n' "$FAILURES"
exit 1
