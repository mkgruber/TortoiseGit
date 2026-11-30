#!/usr/bin/env bash
# Build, test and smoke-run port/blame in the WSL Debian 13 environment
# (TESTENV.md section 2).
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent12/port/blame/scripts/wsl-build-and-test.sh
#
# The build directory stays on the Linux filesystem (~/build/blame) for
# speed; the sources are read from /mnt/d. The WSL VM is shared with the
# other agents, so parallelism is capped at 6 jobs. Tests run headless with
# the offscreen platform plugin; afterwards the REAL tortoiseblame binary
# is smoke-run against a fixture repository created on the fly in a temp
# dir (embedded --selftest, full-pipeline --selftest with --rev/--line, a
# plain launch that must render and stay alive, and the §B1 exit codes).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEBLAME_BUILD_DIR:-$HOME/build/blame}"
JOBS="${TORTOISEBLAME_BUILD_JOBS:-6}"
BIN="${BUILD_DIR}/src/tortoiseblame"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== Building (${JOBS} jobs)"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "== Testing (QT_QPA_PLATFORM=offscreen)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "== Smoke 1: tortoiseblame --selftest (embedded sample, offscreen render)"
QT_QPA_PLATFORM=offscreen "${BIN}" --selftest

echo "== Smoke 2: real git pipeline on a fixture repo in a temp dir"
FIXTURE="$(mktemp -d)"
trap 'rm -rf "${FIXTURE}"' EXIT
(
  cd "${FIXTURE}"
  export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
  git init -q -b tgmain
  git config user.name "Alice Dev"
  git config user.email "alice@example.com"
  printf 'alpha\nbeta\ngamma\n' > file.txt
  git add file.txt
  GIT_AUTHOR_DATE="2024-03-01T10:00:00 +0200" GIT_COMMITTER_DATE="2024-03-01T10:00:00 +0200" \
    git commit -q --no-gpg-sign -m "initial: three lines"
  printf 'alpha\nbeta changed\ngamma\ndelta\nepsilon\n' > file.txt
  GIT_AUTHOR_NAME="Bob Builder" GIT_AUTHOR_EMAIL="bob@example.com" \
  GIT_COMMITTER_NAME="Bob Builder" GIT_COMMITTER_EMAIL="bob@example.com" \
  GIT_AUTHOR_DATE="2024-04-02T12:30:00 -0500" GIT_COMMITTER_DATE="2024-04-02T12:30:00 -0500" \
    git commit -q --no-gpg-sign -a -m "append three lines"
)
echo "-- full pipeline: --selftest file.txt --line 2 (offscreen render)"
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" --selftest file.txt --line 2 )

echo "-- older revision: --selftest file.txt --rev HEAD~1"
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" --selftest file.txt --rev HEAD~1 )

echo "-- plain launch: must render and stay alive (killed by timeout)"
set +e
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen timeout 6 "${BIN}" file.txt --line 3 )
rc=$?
set -e
if [ "${rc}" -ne 124 ]; then
  echo "FAIL: plain launch exited with ${rc} (expected 124 = still alive until timeout)" >&2
  exit 1
fi
echo "   (still rendering after 6s, as expected)"

echo "-- unmerged at HEAD without --rev: exit 1 + message"
(
  cd "${FIXTURE}"
  git checkout -q -b side
  printf 'alpha!\nbeta changed\ngamma\ndelta\nepsilon\n' > file.txt
  git commit -q --no-gpg-sign -a -m "side edit"
  git checkout -q tgmain
  printf 'alpha?\nbeta changed\ngamma\ndelta\nepsilon\n' > file.txt
  git commit -q --no-gpg-sign -a -m "main edit"
  git merge side >/dev/null 2>&1 || true
)
set +e
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" --selftest file.txt ) 2> /tmp/blame-smoke-err.txt
rc=$?
set -e
grep -qi "unmerged" /tmp/blame-smoke-err.txt || { echo "FAIL: unmerged message missing"; cat /tmp/blame-smoke-err.txt; exit 1; }
[ "${rc}" -eq 1 ] || { echo "FAIL: unmerged run exited ${rc}, expected 1"; exit 1; }
echo "   exit 1 with unmerged message, as expected"
set +e
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" --selftest file.txt --rev HEAD >/dev/null )
rc=$?
set -e
[ "${rc}" -eq 0 ] || { echo "FAIL: unmerged with --rev HEAD exited ${rc}, expected 0"; exit 1; }
echo "   unmerged with --rev HEAD: exit 0, as expected"

echo "-- §B1 exit codes: nonexistent path -> 1, usage error -> 2"
set +e
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" --selftest no-such-file.txt >/dev/null 2>&1 )
rc_missing=$?
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen "${BIN}" >/dev/null 2>&1 )
rc_usage=$?
set -e
[ "${rc_missing}" -eq 1 ] || { echo "FAIL: nonexistent path exited ${rc_missing}, expected 1"; exit 1; }
[ "${rc_usage}" -eq 2 ] || { echo "FAIL: missing file usage exited ${rc_usage}, expected 2"; exit 1; }
echo "   exit codes 1 and 2, as expected"

echo "== OK: build, tests and smoke runs passed"
