#!/usr/bin/env bash
# TortoiseGit cross-platform port — build & test libtgitcore inside the
# Docker image built from port/docker/Dockerfile.build.
#
# Usage inside the container (see Dockerfile.build for the full recipe):
#   bash /src/port/docker/build-and-test.sh
#
# Environment overrides:
#   TGITCORE_SOURCE_DIR  source of port/core (default: /src/port/core)
#   TGITCORE_BUILD_DIR   build directory (default: /tmp/tgitcore-build)
#   TGITCORE_CXX         compiler (default: g++; e.g. clang++)
#   TGITCORE_JOBS        parallel jobs (default: nproc, capped at 6)

set -euo pipefail

SOURCE_DIR="${TGITCORE_SOURCE_DIR:-/src/port/core}"
BUILD_DIR="${TGITCORE_BUILD_DIR:-/tmp/tgitcore-build}"
CXX="${TGITCORE_CXX:-g++}"
JOBS="${TGITCORE_JOBS:-$(nproc)}"
if [[ "${JOBS}" -gt 6 ]]; then JOBS=6; fi

if [[ ! -f "${SOURCE_DIR}/CMakeLists.txt" ]]; then
    echo "error: ${SOURCE_DIR}/CMakeLists.txt not found" >&2
    echo "mount the repository at /src or set TGITCORE_SOURCE_DIR" >&2
    exit 2
fi

echo "== tgitcore build (docker) =="
cmake -S "${SOURCE_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="${CXX}" \
    -DTGITCORE_BUILD_TESTS=ON \
    -DTGITCORE_BUILD_CLI=ON

cmake --build "${BUILD_DIR}" -j "${JOBS}"

echo
echo "== tgitcore tests =="
ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo
echo "== OK: docker build and tests passed =="
