#!/usr/bin/env bash
# Maintenance run for port/translations in the WSL Debian 13 environment
# (TESTENV.md section 2): refresh the .ts catalogs with lupdate and re-import
# the upstream .po translations, regenerating COVERAGE.md.
#
# Usage (from Windows, Git Bash):
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent13/port/translations/scripts/wsl-update-translations.sh
#
# Unlike wsl-build-and-test.sh, this script WRITES to the source tree
# (ts/*.ts, COVERAGE.md and the Dolphin servicemenu are committed artifacts).
# Review the diff and commit it together with the source change that introduced
# new strings.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${TORTOISEGIT_TRANSLATIONS_BUILD_DIR:-$HOME/build/translations}"
JOBS="${TORTOISEGIT_TRANSLATIONS_BUILD_JOBS:-6}"

echo "== Configuring ${SRC_DIR} into ${BUILD_DIR}"
cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release

echo "== lupdate: refreshing ts/ catalogs from the port's Qt sources"
cmake --build "${BUILD_DIR}" --target update_ts --parallel "${JOBS}"

echo "== po2ts: re-importing Languages/Tortoise_<lang>.po (+ COVERAGE.md)"
cmake --build "${BUILD_DIR}" --target import_po --parallel "${JOBS}"

echo "== po2shell: regenerating localized Dolphin action names"
cmake --build "${BUILD_DIR}" --target update_shell_desktop --parallel "${JOBS}"

echo "== Sanity: the .qm and shell .mo files still build after the refresh"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo ""
echo "== Changed files (review and commit):"
cd "${SRC_DIR}"
git status --short -- ts COVERAGE.md ../shell/servicemenus/org.tortoisegit.servicemenu.desktop 2>/dev/null || git status --short
git diff --stat -- ts COVERAGE.md ../shell/servicemenus/org.tortoisegit.servicemenu.desktop 2>/dev/null || true
echo ""
echo "== OK: translation maintenance run finished"
