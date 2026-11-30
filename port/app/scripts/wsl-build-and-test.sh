#!/usr/bin/env bash
# Build and test port/app in the WSL Debian 13 environment (TESTENV.md section 2).
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent15/port/app/scripts/wsl-build-and-test.sh
#
# The build directory stays on the Linux filesystem (~/build/app2c) for
# speed; the sources are read from /mnt/d. The WSL VM is shared, so
# parallelism is capped at 6 jobs. Tests run headless with the offscreen
# platform plugin.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEGIT_BUILD_DIR:-$HOME/build/app2c}"
JOBS="${TORTOISEGIT_BUILD_JOBS:-6}"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== Building (${JOBS} jobs)"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "== Testing (QT_QPA_PLATFORM=offscreen)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "== OK: build and tests passed"
