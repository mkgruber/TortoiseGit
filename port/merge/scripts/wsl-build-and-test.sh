#!/usr/bin/env bash
# Build, test and smoke-run port/merge in the WSL Debian 13 environment
# (TESTENV.md section 2).
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent14/port/merge/scripts/wsl-build-and-test.sh
#
# The build directory stays on the Linux filesystem (~/build/merge) for
# speed; the sources are read from /mnt/d. The WSL VM is shared with the
# other agents, so parallelism is capped at 6 jobs. Tests run headless with
# the offscreen platform plugin; afterwards the REAL tortoisemerge binary
# runs against a freshly created 3-way conflict fixture in a temp dir:
# the full C1 exit-code matrix (save -> 0 with the expected resolution
# content, abort-without-save -> 1, binary -> 1, usage -> 2), the embedded
# selftest, marker-collision handling and a plain interactive launch that
# must render and stay alive.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEMERGE_BUILD_DIR:-$HOME/build/merge}"
JOBS="${TORTOISEMERGE_BUILD_JOBS:-6}"
BIN="${BUILD_DIR}/src/tortoisemerge"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== Building (${JOBS} jobs)"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "== Testing (QT_QPA_PLATFORM=offscreen)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "== Smoke: tortoisemerge --selftest (embedded sample, offscreen render)"
QT_QPA_PLATFORM=offscreen "${BIN}" --selftest
# The embedded sample contains a marker-looking content line: the loader
# must have bumped the marker size to 14.
QT_QPA_PLATFORM=offscreen "${BIN}" --selftest | grep -q "marker-size=14" \
  || { echo "FAIL: expected marker-size=14 for the collision sample" >&2; exit 1; }

echo "== Smoke: real 3-way run on a temp fixture (C1 exit-code matrix)"
FIXTURE="$(mktemp -d)"
trap 'rm -rf "${FIXTURE}"' EXIT
(
  cd "${FIXTURE}"
  export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
  printf 'l1\nl2 base\nl3\nl4\n' > base.txt
  printf 'l1\nl2 mine\nl3\nl4\n'   > mine.txt
  printf 'l1\nl2 theirs\nl3\nl4\n' > theirs.txt
  # A file with a NUL byte (binary) for the refusal check.
  printf 'a\0b\n' > bin.txt
)

run_case() {
  local expected="$1"; shift
  set +e
  QT_QPA_PLATFORM=offscreen "${BIN}" "$@" > "${FIXTURE}/case-out.txt" 2> "${FIXTURE}/case-err.txt"
  local rc=$?
  set -e
  if [ "${rc}" -ne "${expected}" ]; then
    echo "FAIL: '$*' exited ${rc}, expected ${expected}" >&2
    cat "${FIXTURE}/case-err.txt" >&2
    exit 1
  fi
  echo "   '$*' -> exit ${rc} (as expected)"
}

echo "-- C1: save the resolution (pick mine) -> exit 0"
rm -f "${FIXTURE}/out.txt"
run_case 0 --selftest --base "${FIXTURE}/base.txt" --mine "${FIXTURE}/mine.txt" \
  --theirs "${FIXTURE}/theirs.txt" --merged "${FIXTURE}/out.txt" --pick mine --save
if [ "$(cat "${FIXTURE}/out.txt")" != "$(printf 'l1\nl2 mine\nl3\nl4')" ]; then
  echo "FAIL: saved resolution has unexpected content:" >&2
  cat "${FIXTURE}/out.txt" >&2
  exit 1
fi
echo "   out.txt contains the expected resolution"

echo "-- C1: abort without saving -> exit 1 + 'aborted, resolution not saved'"
rm -f "${FIXTURE}/out.txt"
run_case 1 --selftest --base "${FIXTURE}/base.txt" --mine "${FIXTURE}/mine.txt" \
  --theirs "${FIXTURE}/theirs.txt" --merged "${FIXTURE}/out.txt" --abort
grep -q "aborted, resolution not saved" "${FIXTURE}/case-err.txt" \
  || { echo "FAIL: abort status line missing" >&2; cat "${FIXTURE}/case-err.txt" >&2; exit 1; }
[ ! -e "${FIXTURE}/out.txt" ] || { echo "FAIL: abort wrote the merged file" >&2; exit 1; }
echo "   nothing written, status line present"

echo "-- C1: binary input -> exit 1 with a clear message"
run_case 1 --selftest --base "${FIXTURE}/base.txt" --mine "${FIXTURE}/mine.txt" \
  --theirs "${FIXTURE}/bin.txt" --merged "${FIXTURE}/out.txt"
grep -qi "binary" "${FIXTURE}/case-err.txt" \
  || { echo "FAIL: binary refusal message missing" >&2; cat "${FIXTURE}/case-err.txt" >&2; exit 1; }
echo "   binary refusal message present"

echo "-- C1: usage error -> exit 2"
run_case 2
run_case 2 --mine "${FIXTURE}/mine.txt"
echo "-- missing input file -> exit 1"
run_case 1 --selftest --base "${FIXTURE}/base.txt" --mine "${FIXTURE}/missing.txt" \
  --theirs "${FIXTURE}/theirs.txt" --merged "${FIXTURE}/out.txt"

echo "-- marker-looking content: collision-free marker size + clean resolution"
printf 'line one\n======= fake marker line\nline three\nline four base\n' > "${FIXTURE}/coll-base.txt"
printf 'line one\n======= fake marker line\nline three\nline four MINE\n'  > "${FIXTURE}/coll-mine.txt"
printf 'line one\n======= fake marker line\nline three\nline four THEIRS\n' > "${FIXTURE}/coll-theirs.txt"
rm -f "${FIXTURE}/coll-out.txt"
run_case 0 --selftest --base "${FIXTURE}/coll-base.txt" --mine "${FIXTURE}/coll-mine.txt" \
  --theirs "${FIXTURE}/coll-theirs.txt" --merged "${FIXTURE}/coll-out.txt" --pick theirs --save
grep -q "marker-size=14" "${FIXTURE}/case-out.txt" \
  || { echo "FAIL: expected marker-size=14 for the marker-collision fixture" >&2
       cat "${FIXTURE}/case-out.txt" >&2; exit 1; }
if [ "$(cat "${FIXTURE}/coll-out.txt")" != "$(printf 'line one\n======= fake marker line\nline three\nline four THEIRS')" ]; then
  echo "FAIL: collision fixture resolution has unexpected content:" >&2
  cat "${FIXTURE}/coll-out.txt" >&2
  exit 1
fi
echo "   marker size bumped to 14, resolution saved as expected"

echo "-- plain interactive launch: must render and stay alive (killed by timeout)"
set +e
( cd "${FIXTURE}" && QT_QPA_PLATFORM=offscreen timeout 6 \
    "${BIN}" --base base.txt --mine mine.txt --theirs theirs.txt --merged out-live.txt )
rc=$?
set -e
if [ "${rc}" -ne 124 ]; then
  echo "FAIL: plain launch exited with ${rc} (expected 124 = still alive until timeout)" >&2
  exit 1
fi
echo "   (still rendering after 6s, as expected)"

echo "== OK: build, tests and smoke runs passed"
