#!/usr/bin/env bash
# TortoiseGit cross-platform port — core library (libtgitcore)
#
# Builds libtgitcore + the tgit CLI and runs the test suite in the WSL
# Debian 13 environment. Run it from Windows via the script-file pattern
# (TESTENV.md §2.2):
#
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
#     /mnt/d/Repos/tortoise_git/TortoiseGit_Agent1/port/core/scripts/wsl-build-and-test.sh
#
# Environment overrides:
#   TGIT_BUILD_DIR      build directory (default: ~/build/core2)
#   TGIT_BUILD_JOBS     parallel jobs  (default: 6 — shared VM, keep it low)
#   TGIT_BUILD_TYPE     CMake build type (default: Release)
#   TGIT_CXX            compiler (default: g++; e.g. clang++)
#   TGIT_CLEAN          "1" = wipe the build dir first

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TGIT_BUILD_DIR:-$HOME/build/core2}"
JOBS="${TGIT_BUILD_JOBS:-6}"
BUILD_TYPE="${TGIT_BUILD_TYPE:-Release}"
CXX="${TGIT_CXX:-g++}"

echo "== tgitcore build =="
echo "source: ${SOURCE_DIR}"
echo "build:  ${BUILD_DIR} (-j${JOBS}, ${BUILD_TYPE}, CXX=${CXX})"

if [[ "${TGIT_CLEAN:-}" == "1" ]]; then
    rm -rf "${BUILD_DIR}"
fi

cmake -S "${SOURCE_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_CXX_COMPILER="${CXX}" \
    -DTGITCORE_BUILD_TESTS=ON \
    -DTGITCORE_BUILD_CLI=ON

cmake --build "${BUILD_DIR}" -j "${JOBS}"

echo
echo "== tgitcore tests =="
ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo
echo "== OK: build and tests passed =="
