#!/bin/sh
# smoke-test-installed.sh -- post-install smoke test for the TortoiseGit
# Linux port package (TASK-RELEASE.md: every CI build job must smoke-test
# the package inside the build container BEFORE uploading it).
#
# Runs against a package that has just been installed on the live system
# (apt/dpkg on Debian and Ubuntu, dnf on Fedora, zypper on openSUSE) and
# verifies that installing it yields a working product end to end:
#
#   1. the package is registered and its version is consistent across
#      package metadata, the tortoisegit app, the tgit CLI and the menu
#      helper,
#   2. tortoisegit runs headless (offscreen Qt platform) and reports its
#      version,
#   3. tgit exercises libgit2 (libtgitcore) on a real temporary git repo,
#   4. every shell-integration file is present at its install path and the
#      desktop entry passes desktop-file-validate.
#
# Usage: smoke-test-installed.sh [expected-version]
#
# The expected version is optional; when given it must match the version
# recorded in the installed package.  Exits non-zero on the first failure.
#
# shellcheck shell=sh

set -eu

fail() {
    printf 'smoke-test: FAIL: %s\n' "$*" >&2
    exit 1
}
pass() {
    printf 'smoke-test: ok  - %s\n' "$*"
}

[ $# -le 1 ] || { printf 'usage: smoke-test-installed.sh [expected-version]\n' >&2; exit 2; }
expected=${1:-}

# --- 1. package registered + version consistent ---------------------------
ver=''
if command -v dpkg-query >/dev/null 2>&1 \
    && ver=$(dpkg-query -W -f'${Version}' tortoisegit 2>/dev/null) \
    && [ -n "$ver" ]; then
    pkg_manager=dpkg
elif command -v rpm >/dev/null 2>&1 \
    && ver=$(rpm -q --qf '%{VERSION}' tortoisegit 2>/dev/null) \
    && [ -n "$ver" ]; then
    pkg_manager=rpm
else
    fail "the tortoisegit package is not installed (no dpkg or rpm record)"
fi
if [ -n "$expected" ] && [ "$expected" != "$ver" ]; then
    fail "installed package version '$ver' does not match expected '$expected'"
fi
pass "package tortoisegit $ver registered with $pkg_manager"

# --- 2. the tortoisegit app runs headless -----------------------------------
[ -x /usr/bin/tortoisegit ] || fail "/usr/bin/tortoisegit is missing or not executable"
app_out=$(QT_QPA_PLATFORM=offscreen /usr/bin/tortoisegit --version)
[ "$app_out" = "tortoisegit $ver" ] || fail "unexpected 'tortoisegit --version' output: '$app_out'"
pass "tortoisegit --version (offscreen Qt platform): '$app_out'"

# --- 3. the tgit CLI exercises libgit2 on a real repo ----------------------
[ -x /usr/bin/tgit ] || fail "/usr/bin/tgit is missing or not executable"
cli_out=$(/usr/bin/tgit --version)
case $cli_out in
    *"(libtgitcore) $ver"*) ;;
    *) fail "unexpected 'tgit --version' output: '$cli_out'" ;;
esac
pass "tgit --version: '$cli_out'"

repo=$(mktemp -d "${TMPDIR:-/tmp}/tgit-smoke.XXXXXX")
trap 'rm -rf -- "$repo"' EXIT HUP INT TERM
git -C "$repo" init -q --initial-branch=trunk
git -C "$repo" -c user.name='tgit smoke test' -c user.email=smoke@example.invalid \
    commit -q --allow-empty -m 'smoke test base commit'
echo answer 42 > "$repo/untracked-file.txt"
status_out=$(/usr/bin/tgit status "$repo")
case $status_out in
    *"On branch trunk"*) ;;
    *) fail "'tgit status' does not report the branch; output was: $status_out" ;;
esac
case $status_out in
    *untracked-file.txt*) ;;
    *) fail "'tgit status' does not list the untracked file; output was: $status_out" ;;
esac
pass "tgit status on a fresh git worktree (libgit2 via libtgitcore)"

# --- 4. integration files at their install paths ----------------------------
for f in \
    /usr/bin/tortoisegit-menu.sh \
    /usr/share/nautilus-python/extensions/tortoisegit_nautilus.py \
    /usr/share/nemo-python/extensions/tortoisegit_nautilus.py \
    /usr/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop \
    /usr/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop \
    /usr/share/applications/tortoisegit.desktop \
    /usr/share/icons/hicolor/256x256/apps/tortoisegit.png
do
    [ -f "$f" ] || fail "installed integration file missing: $f"
done
pass "all shell-integration files present at their install paths"

lib=$(find /usr/lib /usr/lib64 -name 'libtgitcore.so.0*' -print 2>/dev/null | sed -n '1p')
[ -n "$lib" ] || fail "libtgitcore.so.0* not found under /usr/lib or /usr/lib64"
if command -v ldconfig >/dev/null 2>&1; then
    ldconfig -p 2>/dev/null | grep -q 'libtgitcore' \
        || fail "libtgitcore is not in the ldconfig cache (was ldconfig run by the package?)"
    pass "libtgitcore registered in the dynamic linker cache"
else
    pass "libtgitcore present at '$lib' (ldconfig not available to verify the cache)"
fi

menu_out=$(/usr/bin/tortoisegit-menu.sh --version)
[ "$menu_out" = "tortoisegit-menu.sh $ver" ] \
    || fail "unexpected 'tortoisegit-menu.sh --version' output: '$menu_out'"
pass "tortoisegit-menu.sh --version: '$menu_out'"

command -v desktop-file-validate >/dev/null 2>&1 \
    || fail "desktop-file-validate is required (install desktop-file-utils)"
desktop-file-validate /usr/share/applications/tortoisegit.desktop
pass "desktop-file-validate on the installed desktop entry"

# Syntax-check the Nautilus/Nemo extension when python3 is available
# (the module itself needs the file-manager GObject typelibs at runtime;
# a byte-compile is possible without them).
if command -v python3 >/dev/null 2>&1; then
    python3 -c 'import py_compile, sys; py_compile.compile(sys.argv[1], cfile="/tmp/tgit-smoke.pyc", doraise=True)' \
        /usr/share/nautilus-python/extensions/tortoisegit_nautilus.py \
        || fail "the installed Nautilus extension does not byte-compile"
    rm -f /tmp/tgit-smoke.pyc
    pass "installed Nautilus extension byte-compiles"
fi

printf 'smoke-test: ALL CHECKS PASSED (tortoisegit %s)\n' "$ver"
