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
#      package metadata, the tortoisegit app, the tgit CLI, the satellite
#      tools (tortoiseudiff/idiff/blame/merge), the cache daemon + CLI and
#      the menu helper,
#   2. tortoisegit runs headless (offscreen Qt platform) and reports its
#      version,
#   3. tgit exercises libgit2 (libtgitcore) on a real temporary git repo,
#   4. the satellite tools are on PATH, run headless and agree on the
#      version; tortoisemerge --help exits 0,
#   5. tgitcache answers queries from the cache daemon (register/status/
#      list on a temporary git repo, then unregister/stop),
#   6. every shell-integration file is present at its install path, the
#      desktop entry passes desktop-file-validate, the translation
#      artifacts are installed at the section-B2 location, and the
#      optional tgitcached systemd user unit is shipped.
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
script_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
languages_file="$script_dir/../../translations/languages.txt"
[ -r "$languages_file" ] || fail "translation manifest missing: $languages_file"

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

# --- 4. the satellite tools are installed and agree on the version ---------
for tool in tortoiseudiff tortoiseidiff tortoiseblame tortoisemerge; do
    [ -x "/usr/bin/$tool" ] || fail "/usr/bin/$tool is missing or not executable"
    QT_QPA_PLATFORM=offscreen "/usr/bin/$tool" --help >/dev/null 2>&1 \
        || fail "'$tool --help' did not exit 0"
    tool_out=$(QT_QPA_PLATFORM=offscreen "/usr/bin/$tool" --version)
    [ "$tool_out" = "$tool $ver" ] \
        || fail "unexpected '$tool --version' output: '$tool_out' (expected '$tool $ver')"
done
pass "tortoiseudiff/tortoiseidiff/tortoiseblame/tortoisemerge on PATH, --help exit 0"
pass "satellite tools --version all report $ver (version agreement)"

# The status cache: CLI + daemon binaries, versions, and the binding
# query contract (ROADMAP-PHASE2.md section 5.2) end to end on a temp repo.
for tool in tgitcache tgitcached; do
    [ -x "/usr/bin/$tool" ] || fail "/usr/bin/$tool is missing or not executable"
    tool_out=$("/usr/bin/$tool" --version)
    [ "$tool_out" = "$tool $ver" ] \
        || fail "unexpected '$tool --version' output: '$tool_out' (expected '$tool $ver')"
done
pass "tgitcache/tgitcached on PATH, --version reports $ver"

cache_repo=$(mktemp -d "${TMPDIR:-/tmp}/tgitcache-smoke.XXXXXX")
trap 'rm -rf -- "$repo" "$cache_repo"' EXIT HUP INT TERM
git -C "$cache_repo" init -q --initial-branch=trunk
git -C "$cache_repo" -c user.name='tgit smoke test' -c user.email=smoke@example.invalid \
    commit -q --allow-empty -m 'tgitcache smoke base commit'
echo cached > "$cache_repo/cached-file.txt"
/usr/bin/tgitcache register "$cache_repo" \
    || fail "'tgitcache register' did not exit 0"
cache_status=$(/usr/bin/tgitcache status "$cache_repo") \
    || fail "'tgitcache status' did not exit 0 (daemon auto-start failed?)"
case $cache_status in
    \[*\]) ;;
    *) fail "'tgitcache status' did not answer a JSON array; output was: $cache_status" ;;
esac
case $cache_status in
    *cached-file.txt*) ;;
    *) fail "'tgitcache status' does not list the untracked file; output was: $cache_status" ;;
esac
cache_list=$(/usr/bin/tgitcache list) \
    || fail "'tgitcache list' did not exit 0"
case $cache_list in
    *"$cache_repo"*) ;;
    *) fail "'tgitcache list' does not list the registered temp repo; output was: $cache_list" ;;
esac
pass "tgitcache register/status/list on a temp repo (auto-started daemon)"

# Leave the system as we found it: the daemon gets no worktrees -> it is
# stopped; the persistent registry drops our temp repo.
/usr/bin/tgitcache unregister "$cache_repo" \
    || fail "'tgitcache unregister' did not exit 0"
/usr/bin/tgitcache stop || fail "'tgitcache stop' did not exit 0"
rm -rf -- "$cache_repo"
pass "tgitcache unregister/stop (daemon shut down cleanly)"

# --- 5. integration files at their install paths ----------------------------
for f in \
    /usr/bin/tortoisegit-menu.sh \
    /usr/share/nautilus-python/extensions/tortoisegit_nautilus.py \
    /usr/share/nautilus-python/extensions/tortoisegit_i18n.py \
    /usr/share/nemo-python/extensions/tortoisegit_nautilus.py \
    /usr/share/nemo-python/extensions/tortoisegit_i18n.py \
    /usr/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop \
    /usr/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop \
    /usr/share/applications/tortoisegit.desktop \
    /usr/share/icons/hicolor/256x256/apps/tortoisegit.png \
    /usr/share/icons/hicolor/scalable/emblems/tgit-normal.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-modified.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-added.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-deleted.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-conflicted.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-untracked.svg \
    /usr/share/icons/hicolor/scalable/emblems/tgit-repo-root.svg \
    /usr/share/systemd/user/tgitcached.service
do
    [ -f "$f" ] || fail "installed integration file missing: $f"
done
pass "all shell-integration files present at their install paths (incl. the tgit-* emblems and the systemd user unit)"

# Translations (section B2 contract): every manifest language must be
# installed where the app's language picker discovers them; Qt's own qtbase
# copies ride along when the build distro had them.
translations_dir=/usr/share/tortoisegit/translations
shell_translations_dir=/usr/share/tortoisegit/shell-i18n
app_qm_count=0
shell_mo_count=0
while IFS= read -r lang; do
    [ -n "$lang" ] || continue
    [ -s "$translations_dir/tortoisegit_$lang.qm" ] \
        || fail "app translation missing: $translations_dir/tortoisegit_$lang.qm"
    [ -s "$shell_translations_dir/$lang/LC_MESSAGES/tortoisegit-shell.mo" ] \
        || fail "shell translation missing for: $lang"
    app_qm_count=$((app_qm_count + 1))
    shell_mo_count=$((shell_mo_count + 1))
done < "$languages_file"
installed_app_count=$(find "$translations_dir" -type f -name 'tortoisegit_*.qm' -print | wc -l)
[ "$installed_app_count" -eq "$app_qm_count" ] \
    || fail "expected $app_qm_count app translations, found $installed_app_count"
installed_shell_count=$(find "$shell_translations_dir" -type f -name 'tortoisegit-shell.mo' -print 2>/dev/null | wc -l)
[ "$installed_shell_count" -eq "$shell_mo_count" ] \
    || fail "expected $shell_mo_count shell translations, found $installed_shell_count"
qm_count=$(find "$translations_dir" -type f -name '*.qm' -print | wc -l)
pass "$app_qm_count app translations and $qm_count total .qm files installed under $translations_dir"
pass "$shell_mo_count shell translations installed under $shell_translations_dir"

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

if command -v python3 >/dev/null 2>&1; then
    python3 - "$languages_file" <<'PY' || fail "an installed shell MO catalog does not parse"
import gettext
from pathlib import Path
import sys

root = Path("/usr/share/tortoisegit/shell-i18n")
languages = [line.strip() for line in Path(sys.argv[1]).read_text().splitlines() if line.strip()]
for language in languages:
    path = root / language / "LC_MESSAGES" / "tortoisegit-shell.mo"
    with path.open("rb") as handle:
        catalog = gettext.GNUTranslations(handle)
    if not catalog.gettext("Commit..."):
        raise RuntimeError("empty Commit... lookup in %s" % path)
PY
    for module in \
        /usr/share/nautilus-python/extensions/tortoisegit_nautilus.py \
        /usr/share/nautilus-python/extensions/tortoisegit_i18n.py \
        /usr/share/nemo-python/extensions/tortoisegit_nautilus.py \
        /usr/share/nemo-python/extensions/tortoisegit_i18n.py
    do
        python3 -c 'import py_compile, sys; py_compile.compile(sys.argv[1], cfile="/tmp/tgit-smoke.pyc", doraise=True)' \
            "$module" || fail "the installed module does not byte-compile: $module"
    done
    rm -f /tmp/tgit-smoke.pyc
    pass "all installed shell MO catalogs parse and all Python modules byte-compile"
fi

printf 'smoke-test: ALL CHECKS PASSED (tortoisegit %s)\n' "$ver"
