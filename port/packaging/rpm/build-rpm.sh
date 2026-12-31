#!/bin/sh
# build-rpm.sh -- build the TortoiseGit Linux port binary .rpm package for
# the Fedora/openSUSE release this script runs on.  Always run it inside
# the target distro (container or CI job): the binaries and the
# automatically generated dependency set then match that distro's ABI and
# package names by construction.
#
# The single package `tortoisegit` ships the whole product: the Qt 6
# tortoisegit app, the tgit CLI + libtgitcore, the satellite tools
# (tortoiseudiff, tortoiseidiff, tortoiseblame, tortoisemerge), the status
# cache (tgitcache CLI + tgitcached daemon, plus its optional systemd user
# unit), the app .qm and shell .mo translation artifacts, and
# the shell integration (Nautilus/Nemo extension, Dolphin servicemenus, menu
# helper, desktop entry, icon).
#
# Usage:  build-rpm.sh <distro-label>
#         e.g. build-rpm.sh fedora43
# Output: $TGIT_PKG_OUTPUT_DIR/tortoisegit-<version>-<label>.<arch>.rpm
# Env:    TGIT_PKG_WORKDIR     build dirs (default: ~/build/tgit-pkg)
#         TGIT_PKG_OUTPUT_DIR  output dir   (default: $TGIT_PKG_WORKDIR/out)
#         TGIT_PKG_JOBS        build jobs   (default: nproc, capped at 6)
#
# Requires: root (rpmbuild records the ownership of the staged files),
# rpmbuild (rpm-build), gcc-c++, cmake, ninja-build, pkg-config, python3,
# libgit2-devel, qt6-qtbase-devel, qt6-qttools-devel (lrelease for the
# .qm translations), gettext (msgfmt for the shell .mo translations),
# qt6-qttranslations (Qt's own qtbase_<lang>.qm copies) (see the CI
# workflow for the exact per-distro package sets).
#
# Note on openSUSE Leap 15: this script is distro-generic, but Leap 15.6
# publishes Qt6 *runtime* libraries only (libQt6Core6 6.6.3) and no Qt6
# development files, so the Qt 6 app cannot be built there from official
# repositories.  See port/packaging/README.md ("Distro matrix").
#
# shellcheck shell=sh

set -eu

SCRIPT_DIR=$(cd -- "$(dirname -- "$0")" && pwd)
# shellcheck source=/dev/null
. "$SCRIPT_DIR/../scripts/lib.sh"

usage() {
    cat <<'EOF'
Usage: build-rpm.sh <distro-label>

Builds the TortoiseGit .rpm package for the Fedora/openSUSE release this
script runs on.  The label (e.g. fedora43) only names the output file:
tortoisegit-<version>-<label>.<arch>.rpm.
EOF
}

label=${1:-}
[ -n "$label" ] || { usage >&2; exit 2; }
case $label in
    *[!a-zA-Z0-9.-]*) printf 'build-rpm.sh: invalid label: %s\n' "$label" >&2; exit 2 ;;
esac

command -v rpmbuild >/dev/null 2>&1 || tgit_die "rpmbuild not found (install rpm-build)"
command -v rpm >/dev/null 2>&1 || tgit_die "rpm not found"
[ "$(id -u)" -eq 0 ] || tgit_die "must run as root: rpmbuild records file ownership from the staging tree"

version=$(tgit_port_version)
arch=$(rpm --eval '%{_arch}')
tgit_setup_workdir

staging="$TGIT_PKG_WORKDIR/staging"
tgit_build_and_stage "$staging"

# --- spec + rpmbuild tree ---------------------------------------------------
printf '== Preparing the rpmbuild tree\n'
topdir="$TGIT_PKG_WORKDIR/rpm"
for d in BUILD BUILDROOT RPMS SOURCES SPECS SRPMS; do
    mkdir -p -- "$topdir/$d"
done
spec="$topdir/SPECS/tortoisegit.spec"
sed -e "s/@VERSION@/$version/" "$SCRIPT_DIR/tortoisegit.spec.in" > "$spec"

printf '== Building the RPM (rpmbuild -bb)\n'
set -- rpmbuild -bb "$spec" \
    --define "_topdir $topdir" \
    --define "_rpmdir $TGIT_PKG_WORKDIR/rpm-out" \
    --define "tgit_staging $staging"
# When this distro splits the Qt platform plugins into a separate
# qt6-qtbase-gui package (Fedora), the binary must require it: the plugins
# are dlopen'ed, so rpmbuild's ELF dependency generator does not see them.
if rpm -q qt6-qtbase-gui >/dev/null 2>&1; then
    printf '   adding Requires: qt6-qtbase-gui (separate plugin package on this distro)\n'
    set -- "$@" --define "tgit_qtgui_requires Requires: qt6-qtbase-gui"
fi
"$@"

built=$(find "$TGIT_PKG_WORKDIR/rpm-out" -type f -name '*.rpm' -print | sed -n '1p')
[ -n "$built" ] || tgit_die "rpmbuild produced no .rpm"

out="$TGIT_PKG_OUTPUT_DIR/tortoisegit-$version-$label.$arch.rpm"
printf '== Renaming to the release asset name\n'
rm -f -- "$out"
mv -f -- "$built" "$out"

printf '== Package summary\n'
rpm -qip "$out"
printf '== %s contains %s files:\n' "${out##*/}" "$(rpm -qlp "$out" | wc -l)"
rpm -qlp "$out"
printf '== Auto-generated requirements:\n'
rpm -qp --requires "$out" | sort -u

printf '== DONE: %s\n' "$out"
