#!/bin/sh
# wsl-run-tests.sh -- run the complete local test cycle for the port/shell
# and port/packaging components inside the WSL Debian 13 test machine
# (TESTENV.md section 2.2).
#
# From Windows (Git Bash), execute exactly like this (never pass $vars or
# complex quoting inline to wsl.exe -- it mangles them):
#
#   MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent3/port/shell/scripts/wsl-run-tests.sh
#
# Works from any other Linux shell as well: bash port/shell/scripts/wsl-run-tests.sh
#
# Runs: shellcheck, sh -n syntax checks, desktop-file-validate (where it
# applies), the pytest suite (headless stubs; the real-Nautilus smoke test
# runs automatically because python3-nautilus is installed in WSL).
#
# shellcheck shell=sh

set -eu

ROOT=$(cd -P -- "$(dirname -- "$0")/../../.." && pwd)
cd "$ROOT"

# Keep the checkout clean: no bytecode caches while testing from /mnt/d.
export PYTHONDONTWRITEBYTECODE=1

echo "=== port/shell + port/packaging test cycle ==="
echo "repo root: $ROOT"
echo

echo "--- shellcheck (all shipped scripts) ---"
find port/shell port/packaging -type f -name '*.sh' -print0 \
    | xargs -0 shellcheck
echo "shellcheck: OK"
echo

echo "--- sh -n (syntax) ---"
find port/shell port/packaging -type f -name '*.sh' -exec /bin/sh -n {} \;
echo "sh -n: OK"
echo

echo "--- desktop-file-validate (application entry) ---"
if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate port/packaging/tortoisegit.desktop
    echo "desktop-file-validate: OK"
else
    echo "desktop-file-validate not found -- SKIPPED (install desktop-file-utils)"
fi
echo

echo "--- pytest (headless suite + real-Nautilus smoke) ---"
python3 -m pytest port/shell/tests -v -p no:cacheprovider
echo

echo "=== ALL TESTS GREEN ==="
