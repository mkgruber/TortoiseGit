#!/usr/bin/env bash
# Build and test port/translations in the WSL Debian 13 environment
# (TESTENV.md section 2).
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent13/port/translations/scripts/wsl-build-and-test.sh
#
# The build directory stays on the Linux filesystem (~/build/translations);
# the sources are read from /mnt/d. The WSL VM is shared with the other
# agents, so parallelism is capped at 6 jobs.
#
# This script never modifies the source tree: it configures the CMake
# project, builds the .qm artifacts with lrelease (including the qtbase_*.qm
# copies when the system provides them), runs the pytest suite via CTest,
# and finally exercises the install convention ($XDG_DATA_DIRS →
# share/tortoisegit/translations) into a staging prefix.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEGIT_TRANSLATIONS_BUILD_DIR:-$HOME/build/translations}"
JOBS="${TORTOISEGIT_TRANSLATIONS_BUILD_JOBS:-6}"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== Building .qm artifacts (lrelease + qtbase copies)"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "== Checking artifacts (B2 contract: tortoisegit_<lang>.qm)"
while IFS= read -r lang; do
    [[ -n "${lang}" ]] || continue
    qm="${BUILD_DIR}/qm/tortoisegit_${lang}.qm"
    if [[ ! -s "${qm}" ]]; then
        echo "FAIL: missing or empty ${qm}" >&2
        exit 1
    fi
    echo "  ok: tortoisegit_${lang}.qm ($(stat -c%s "${qm}") bytes)"
    if [[ -s "${BUILD_DIR}/qm/qtbase_${lang}.qm" ]]; then
        echo "  ok: qtbase_${lang}.qm system copy present"
    else
        echo "  note: no system qtbase_${lang}.qm (apt install qt6-translations-l10n)"
    fi
done < "${SRC_DIR}/languages.txt"

echo "== Testing (pytest via CTest)"
ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "== Smoke: install into a staging prefix (XDG_DATA_DIRS convention)"
STAGE="$(mktemp -d)/usr"
cmake --install "${BUILD_DIR}" --prefix "${STAGE}"
find "${STAGE}/share/tortoisegit/translations" -name '*.qm' -printf '%f\n' | sort
count="$(find "${STAGE}/share/tortoisegit/translations" -name 'tortoisegit_*.qm' | wc -l)"
expected="$(grep -c . "${SRC_DIR}/languages.txt")"
if [[ "${count}" -ne "${expected}" ]]; then
    echo "FAIL: expected ${expected} tortoisegit_*.qm below share/tortoisegit/translations, found ${count}" >&2
    exit 1
fi

echo "== OK: build, artifacts, tests and install smoke passed"
