#!/usr/bin/env bash
# TortoiseGit cross-platform port — status cache (libtgitcache)
#
# Builds port/cache (tgitcached + tgitcache; building port/core from the
# same checkout as a subproject) and runs the test suite in the WSL
# Debian 13 environment. Run it from Windows via the script-file pattern
# (TESTENV.md §2.2):
#
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash \
#     /mnt/d/Repos/tortoise_git/TortoiseGit_Agent7/port/cache/scripts/wsl-build-and-test.sh
#
# Environment overrides:
#   TGIT_BUILD_DIR      build directory (default: ~/build/cache)
#   TGIT_BUILD_JOBS     parallel jobs  (default: 6 — shared VM, keep it low)
#   TGIT_BUILD_TYPE     CMake build type (default: Release)
#   TGIT_CXX            compiler (default: g++; e.g. clang++)
#   TGIT_CLEAN          "1" = wipe the build dir first
#   TGIT_RUN_INTEGRATION "1" = also run scripts/integration.sh + benchmark.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TGIT_BUILD_DIR:-$HOME/build/cache}"
JOBS="${TGIT_BUILD_JOBS:-6}"
BUILD_TYPE="${TGIT_BUILD_TYPE:-Release}"
CXX="${TGIT_CXX:-g++}"

echo "== tgitcache build =="
echo "source: ${SOURCE_DIR}"
echo "build:  ${BUILD_DIR} (-j${JOBS}, ${BUILD_TYPE}, CXX=${CXX})"

if [[ "${TGIT_CLEAN:-}" == "1" ]]; then
    rm -rf "${BUILD_DIR}"
fi

cmake -S "${SOURCE_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_CXX_COMPILER="${CXX}" \
    -DTGITCACHE_BUILD_TESTS=ON \
    -DTGITCACHE_BUILD_CORE_CLI=ON

cmake --build "${BUILD_DIR}" -j "${JOBS}"

echo
echo "== tgitcache tests =="
ctest --test-dir "${BUILD_DIR}" --output-on-failure

if [[ "${TGIT_RUN_INTEGRATION:-}" == "1" ]]; then
    echo
    echo "== integration script =="
    TGITCACHE_BIN_DIR="${BUILD_DIR}" bash "${SOURCE_DIR}/scripts/integration.sh"

    echo
    echo "== benchmark =="
    TGITCACHE_BIN_DIR="${BUILD_DIR}" bash "${SOURCE_DIR}/scripts/benchmark.sh"
fi

echo
echo "== OK: build and tests passed =="
