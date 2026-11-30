#!/usr/bin/env bash
# Build, test and smoke-run port/udiff in the WSL Debian 13 environment
# (TESTENV.md section 2).
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent8/port/udiff/scripts/wsl-build-and-test.sh
#
# The build directory stays on the Linux filesystem (~/build/udiff) for speed;
# the sources are read from /mnt/d. The WSL VM is shared with the other
# agents, so parallelism is capped at 6 jobs. Tests run headless with the
# offscreen platform plugin; afterwards the real tortoiseudiff binary is
# smoke-run offscreen against the committed sample diff (selftest mode:
# parse + render + model dump, exit code checked).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEUDIFF_BUILD_DIR:-$HOME/build/udiff}"
JOBS="${TORTOISEUDIFF_BUILD_JOBS:-6}"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== Building (${JOBS} jobs)"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "== Testing (QT_QPA_PLATFORM=offscreen)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "== Smoke: tortoiseudiff --selftest on tests/data/sample.diff (offscreen render)"
QT_QPA_PLATFORM=offscreen "${BUILD_DIR}/src/tortoiseudiff" --selftest "${SRC_DIR}/tests/data/sample.diff"

echo "== Smoke: tortoiseudiff --selftest - reading the sample from stdin"
QT_QPA_PLATFORM=offscreen "${BUILD_DIR}/src/tortoiseudiff" --selftest - < "${SRC_DIR}/tests/data/sample.diff"

echo "== OK: build, tests and smoke runs passed"
