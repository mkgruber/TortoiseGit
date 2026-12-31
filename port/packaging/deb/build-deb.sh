#!/bin/sh
# build-deb.sh -- build the TortoiseGit Linux port .deb package for the
# Debian/Ubuntu release this script runs on.  Always run it inside the
# target distro (container, VM or CI job): the binaries and the
# automatically computed dependency set then match that distro's ABI and
# package names by construction (TASK-RELEASE.md: "per-distro, so
# ABI/dependency names are always right").
#
# The single package `tortoisegit` ships the whole product: the Qt 6
# tortoisegit app, the tgit CLI + libtgitcore, the satellite tools
# (tortoiseudiff, tortoiseidiff, tortoiseblame, tortoisemerge), the status
# cache (tgitcache CLI + tgitcached daemon, plus its optional systemd user
# unit), the app .qm and shell .mo translation artifacts, and
# the shell integration (Nautilus/Nemo extension, Dolphin servicemenus, menu
# helper, desktop entry, icon) -- i.e. exactly what port/packaging/install.sh
# --system installs, plus the binaries from the port/ CMake projects.
#
# Usage:  build-deb.sh <distro-label>
#         e.g. build-deb.sh debian12   (labels: debian12, debian13,
#                                      ubuntu22.04, ubuntu24.04)
# Output: $TGIT_PKG_OUTPUT_DIR/tortoisegit-<version>-<label>_<arch>.deb
# Env:    TGIT_PKG_WORKDIR     build dirs (default: ~/build/tgit-pkg)
#         TGIT_PKG_OUTPUT_DIR  output dir   (default: $TGIT_PKG_WORKDIR/out)
#         TGIT_PKG_JOBS        build jobs   (default: nproc, capped at 6)
#
# Requires: build-essential, cmake, ninja-build, pkg-config, libgit2-dev,
# python3, qt6-base-dev, qt6-base-dev-tools, qt6-l10n-tools (lrelease for the .qm
# translations), gettext (msgfmt for the shell .mo translations),
# qt6-translations-l10n (Qt's own qtbase_<lang>.qm copies)
# and the X11/XKB dev set (TESTENV.md section 2), dpkg, binutils (objdump).
#
# shellcheck shell=sh

set -eu

SCRIPT_DIR=$(cd -- "$(dirname -- "$0")" && pwd)
# shellcheck source=/dev/null
. "$SCRIPT_DIR/../scripts/lib.sh"

usage() {
    cat <<'EOF'
Usage: build-deb.sh <distro-label>

Builds the TortoiseGit .deb package for the Debian/Ubuntu release this
script runs on.  The label (e.g. debian12, ubuntu22.04) only names the
output file: tortoisegit-<version>-<label>_<arch>.deb.
EOF
}

label=${1:-}
[ -n "$label" ] || { usage >&2; exit 2; }
case $label in
    *[!a-zA-Z0-9.-]*) printf 'build-deb.sh: invalid label: %s\n' "$label" >&2; exit 2 ;;
esac

command -v dpkg-deb >/dev/null 2>&1 || tgit_die "dpkg-deb not found (Debian/Ubuntu only)"
command -v objdump >/dev/null 2>&1 || tgit_die "objdump not found (install binutils)"
command -v dpkg >/dev/null 2>&1 || tgit_die "dpkg not found (Debian/Ubuntu only)"

version=$(tgit_port_version)
arch=$(dpkg --print-architecture)
tgit_setup_workdir

staging="$TGIT_PKG_WORKDIR/staging"
tgit_build_and_stage "$staging"

# --- Depends: map the ELF NEEDED sonames of everything we ship to the -----
# package names on *this* distro.  libtgitcore itself is provided by this
# package, so it is excluded from the mapping.
printf '== Computing Depends from the staged ELF binaries\n'
sonames=$(
    find "$staging/usr/bin" "$staging/usr/lib" -type f \( \
        -name 'tortoisegit' -o -name 'tgit' -o -name 'libtgitcore.so.0*' \
        -o -name 'tortoiseudiff' -o -name 'tortoiseidiff' -o -name 'tortoiseblame' \
        -o -name 'tortoisemerge' -o -name 'tgitcache' -o -name 'tgitcached' \) -print0 |
        xargs -0 -r objdump -p |
        sed -n 's/^[[:space:]]*NEEDED[[:space:]]\{1,\}\([^[:space:]]*\)[[:space:]]*$/\1/p' |
        sort -u |
        grep -v '^libtgitcore\.so'
) || tgit_die "failed to collect the NEEDED sonames"
[ -n "$sonames" ] || tgit_die "no ELF dependencies found -- did the binaries get staged?"

dep_pkgs=''
for soname in $sonames; do
    provider=$(dpkg -S "*/$soname" 2>/dev/null | sed -n '1p' | cut -d: -f1)
    [ -n "$provider" ] || tgit_die "no installed package provides $soname (cannot compute Depends)"
    dep_pkgs="$dep_pkgs $provider"
done
# (word splitting of dep_pkgs is the point here)
# shellcheck disable=SC2086
depends=$(printf '%s\n' $dep_pkgs | sort -u | paste -sd, -)
depends="${depends},git"

# The Qt platform plugins (offscreen, xcb) are dlopen'ed, so no ELF
# dependency records them; make sure the package that carries them on this
# distro is pulled in when it exists here.
if dpkg-query -W -f='${Status}' qt6-qpa-plugins 2>/dev/null | grep -q 'ok installed'; then
    depends="${depends},qt6-qpa-plugins"
fi
printf '   Depends: %s\n' "$depends"

# --- Recommends: the optional integration runtime bits ----------------------
recommends=''
for p in python3-nautilus libnotify-bin; do
    if apt-cache show "$p" >/dev/null 2>&1; then
        recommends="${recommends:+$recommends, }$p"
    fi
done
if [ -n "$recommends" ]; then
    printf '   Recommends: %s\n' "$recommends"
fi

# --- control file -----------------------------------------------------------
printf '== Writing the control file\n'
mkdir -p -- "$staging/DEBIAN"
control="$staging/DEBIAN/control"
sed -e "s/@VERSION@/$version/" \
    -e "s/@ARCH@/$arch/" \
    -e "s/@DEPENDS@/$depends/" \
    -e "s/@RECOMMENDS@/$recommends/" \
    "$SCRIPT_DIR/control.template" | sed -e '/^Recommends:  *$/d' > "$control"
chmod 0644 -- "$control"

# --- pack -------------------------------------------------------------------
out="$TGIT_PKG_OUTPUT_DIR/tortoisegit-$version-${label}_${arch}.deb"
printf '== Packing %s\n' "${out##*/}"
rm -f -- "$out"
dpkg-deb --root-owner-group --build "$staging" "$out"

printf '== Package summary\n'
dpkg-deb --info "$out"
printf '== %s contains %s files:\n' "${out##*/}" "$(dpkg-deb --contents "$out" | wc -l)"
dpkg-deb --contents "$out"

printf '== DONE: %s\n' "$out"
