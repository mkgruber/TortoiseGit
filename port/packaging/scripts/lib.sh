# lib.sh -- shared helpers for the TortoiseGit port packaging scripts.
#
# Sourced (not executed) by port/packaging/{deb,rpm,src}/build-*.sh.  POSIX
# shell only: the scripts are validated by shellcheck and run under plain
# /bin/sh in the distro containers (see port-shell CI and port/packaging/
# README.md).  The sourcing script must set SCRIPT_DIR (its own directory)
# before sourcing.
#
# shellcheck shell=sh

# --- repository root (port/packaging/<area> -> repo root) -----------------
if [ -z "${SCRIPT_DIR:-}" ]; then
    printf 'lib.sh: SCRIPT_DIR is not set (set it before sourcing)\n' >&2
    exit 1
fi
SRC_DIR=$(cd -- "$SCRIPT_DIR/../../.." && pwd)

# --- small helpers ---------------------------------------------------------
tgit_die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

# --- version ---------------------------------------------------------------
# The port version is defined by the two component CMake projects; they must
# agree.  Parsing it here (instead of duplicating it in the packaging) keeps
# the CMake projects the single source of truth.  The install-smoke test then
# asserts that the shipped binaries and package metadata carry this version.
tgit_port_version() {
    core=$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\)[[:space:]]*$/\1/p' \
        "$SRC_DIR/port/core/CMakeLists.txt" | sed -n '1p')
    app=$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\)[[:space:]]*$/\1/p' \
        "$SRC_DIR/port/app/CMakeLists.txt" | sed -n '1p')
    [ -n "$core" ] || tgit_die "cannot parse VERSION from $SRC_DIR/port/core/CMakeLists.txt"
    [ -n "$app" ] || tgit_die "cannot parse VERSION from $SRC_DIR/port/app/CMakeLists.txt"
    [ "$core" = "$app" ] || tgit_die "port/core ($core) and port/app ($app) versions disagree"
    printf '%s\n' "$core"
}

# --- work directories / parallelism ----------------------------------------
# Builds stay inside the Linux filesystem (TESTENV.md section 2): the
# default work dir is ~/build/tgit-pkg; CI overrides TGIT_PKG_WORKDIR.
# Job count is capped: the WSL VM is shared (TESTENV.md section 2).
tgit_setup_workdir() {
    TGIT_PKG_WORKDIR=${TGIT_PKG_WORKDIR:-$HOME/build/tgit-pkg}
    mkdir -p -- "$TGIT_PKG_WORKDIR" || tgit_die "cannot create work dir $TGIT_PKG_WORKDIR"
    TGIT_PKG_OUTPUT_DIR=${TGIT_PKG_OUTPUT_DIR:-$TGIT_PKG_WORKDIR/out}
    mkdir -p -- "$TGIT_PKG_OUTPUT_DIR" || tgit_die "cannot create output dir $TGIT_PKG_OUTPUT_DIR"
    TGIT_PKG_JOBS=${TGIT_PKG_JOBS:-$(nproc 2>/dev/null || echo 4)}
    case $TGIT_PKG_JOBS in
        *[!0-9]* | '') TGIT_PKG_JOBS=4 ;;
    esac
    [ "$TGIT_PKG_JOBS" -le 6 ] || TGIT_PKG_JOBS=6
}

# --- build the two CMake projects and stage the whole product ---------------
# $1: staging root (DESTDIR).  Produces the complete install layout of the
# port under $1/usr: the tortoisegit app (port/app), the tgit CLI plus
# libtgitcore (port/core), and the shell integration (port/shell +
# port/packaging via install.sh --system, i.e. exactly the layout the tested
# user-level installer produces).  Development-only files (headers, the
# unversioned libtgitcore.so symlink) are pruned: the release package is a
# product, not a -dev package.
tgit_build_and_stage() {
    staging=$1
    [ -n "$staging" ] || tgit_die "tgit_build_and_stage: missing staging dir"

    printf '== Building port/core (libtgitcore + tgit)\n'
    # BUILD_SHARED_LIBS=ON turns libtgitcore into the versioned shared
    # library the CMake project describes (VERSION/SOVERSION are already
    # set on the target): the package then ships libtgitcore.so.0.* and
    # tgit links it dynamically.  The default (static) build of port/core
    # is not affected.
    cmake -S "$SRC_DIR/port/core" -B "$TGIT_PKG_WORKDIR/build-core" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DBUILD_SHARED_LIBS=ON \
        -DTGITCORE_BUILD_TESTS=OFF \
        -DTGITCORE_BUILD_CLI=ON || return 1
    cmake --build "$TGIT_PKG_WORKDIR/build-core" --parallel "$TGIT_PKG_JOBS" || return 1

    printf '== Building port/app (tortoisegit)\n'
    cmake -S "$SRC_DIR/port/app" -B "$TGIT_PKG_WORKDIR/build-app" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DTORTOISEGIT_BUILD_TESTS=OFF || return 1
    cmake --build "$TGIT_PKG_WORKDIR/build-app" --parallel "$TGIT_PKG_JOBS" || return 1

    printf '== Staging into %s\n' "$staging"
    rm -rf -- "$staging"
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-core" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-app" || return 1

    # Shell integration + desktop entry + icon: reuse the tested installer
    # so the packaged layout and the manual layout can never diverge.
    sh "$SRC_DIR/port/packaging/install.sh" --system --prefix "$staging/usr" || return 1

    printf '== Pruning development-only files from the staging tree\n'
    rm -rf -- "$staging/usr/include"
    find "$staging/usr" -type l -name 'libtgitcore.so' -exec rm -f -- {} +
    # The static archive is of no use in a binary product package (and only
    # appears if someone overrides the shared build).
    find "$staging/usr" -type f -name 'libtgitcore.a' -exec rm -f -- {} +
    # install.sh's best-effort update-desktop-database may have written a
    # generated cache into the staging tree; it belongs to the target
    # system, not to the package.
    rm -f -- "$staging/usr/share/applications/mimeinfo.cache"

    # Sanity: the staged product must be complete before we package it.
    for f in \
        "$staging/usr/bin/tortoisegit" \
        "$staging/usr/bin/tgit" \
        "$staging/usr/bin/tortoisegit-menu.sh" \
        "$staging/usr/share/nautilus-python/extensions/tortoisegit_nautilus.py" \
        "$staging/usr/share/nemo-python/extensions/tortoisegit_nautilus.py" \
        "$staging/usr/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop" \
        "$staging/usr/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop" \
        "$staging/usr/share/applications/tortoisegit.desktop" \
        "$staging/usr/share/icons/hicolor/256x256/apps/tortoisegit.png"
    do
        [ -f "$f" ] || tgit_die "staged file missing after build/install: $f"
    done
    find "$staging/usr" \( -name 'libtgitcore.so.0*' \) -print | grep -q . \
        || tgit_die "libtgitcore.so.0 missing from the staging tree"
}
