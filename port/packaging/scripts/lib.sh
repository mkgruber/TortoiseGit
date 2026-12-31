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
TGIT_LANGUAGES_FILE="$SRC_DIR/port/translations/languages.txt"

# --- small helpers ---------------------------------------------------------
tgit_die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

# --- version ---------------------------------------------------------------
# The port version is defined by the component CMake projects; every packaged
# component must carry the same version (the release workflow's version
# agreement check -- in Phase 1.5 only port/core and port/app were compared,
# v0.2.0 packages every component, so all seven must agree).  Parsing it here
# (instead of duplicating it in the packaging) keeps the CMake projects the
# single source of truth.  The install-smoke test then asserts that the
# shipped binaries and package metadata carry this version.
#
# (port/translations is deliberately not in this list: it is the .ts/.qm
# artifact pipeline, not a packaged binary, and keeps its own project version.)
tgit_port_version() {
    version=''
    for comp in core app udiff idiff blame merge cache; do
        v=$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\)[[:space:]]*$/\1/p' \
            "$SRC_DIR/port/$comp/CMakeLists.txt" | sed -n '1p')
        [ -n "$v" ] || tgit_die "cannot parse VERSION from $SRC_DIR/port/$comp/CMakeLists.txt"
        if [ -z "$version" ]; then
            version=$v
        elif [ "$version" != "$v" ]; then
            tgit_die "port/$comp ($v) and the other components ($version) versions disagree"
        fi
    done
    printf '%s\n' "$version"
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

# --- locate lrelease across distros ------------------------------------------
# The translations project searches PATH plus /usr/lib/qt6/{bin,tools} and
# /usr/libexec/qt6; Fedora keeps its lrelease in /usr/lib64/qt6/bin, which is
# outside that project's search paths.  Find the tool here (first match wins)
# so the .qm artifacts build on every supported distro.
tgit_find_lrelease() {
    if command -v lrelease6 >/dev/null 2>&1; then
        command -v lrelease6
        return 0
    fi
    # Prefer the real, versioned Qt 6 binaries over anything on PATH: on some
    # distros (e.g. Ubuntu 22.04) /usr/bin/lrelease is a qtchooser wrapper
    # that cannot resolve any Qt installation inside minimal containers
    # ("could not find a Qt installation of ''").
    for cand in \
        /usr/lib/qt6/bin/lrelease \
        /usr/lib/qt6/tools/lrelease \
        /usr/libexec/qt6/lrelease \
        /usr/lib64/qt6/bin/lrelease
    do
        if [ -x "$cand" ]; then
            printf '%s\n' "$cand"
            return 0
        fi
    done
    if command -v lrelease >/dev/null 2>&1; then
        command -v lrelease
        return 0
    fi
    return 1
}

tgit_find_msgfmt() {
    command -v msgfmt 2>/dev/null
}

# --- build one of the port's CMake component projects ------------------------
# $1: build dir name (under $TGIT_PKG_WORKDIR), $2: component directory name
# (under port/), $3...: extra CMake defines (the component's tests are always
# disabled by the caller: the release package pipeline builds the product,
# the per-component CI workflows run the test suites).
tgit_build_component() {
    bdir=$1
    comp=$2
    shift 2
    printf '== Building port/%s into %s\n' "$comp" "$bdir"
    cmake -S "$SRC_DIR/port/$comp" -B "$TGIT_PKG_WORKDIR/$bdir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        "$@" || return 1
    cmake --build "$TGIT_PKG_WORKDIR/$bdir" --parallel "$TGIT_PKG_JOBS" || return 1
}

# --- build the component projects and stage the whole product ---------------
# $1: staging root (DESTDIR).  Produces the complete install layout of the
# port under $1/usr: the tortoisegit app (port/app), the tgit CLI plus
# libtgitcore (port/core), the satellite tools (port/{udiff,idiff,blame,merge}),
# the status cache daemon + CLI (port/cache), the .qm/.mo translation artifacts
# (port/translations, section B2 install convention), and the shell
# integration (port/shell + port/packaging via install.sh --system, i.e.
# exactly the layout the tested user-level installer produces).
# Development-only files (headers, the unversioned libtgitcore.so symlink)
# are pruned: the release package is a product, not a -dev package.
tgit_build_and_stage() {
    staging=$1
    [ -n "$staging" ] || tgit_die "tgit_build_and_stage: missing staging dir"

    # port/core: BUILD_SHARED_LIBS=ON turns libtgitcore into the versioned
    # shared library the CMake project describes (VERSION/SOVERSION are
    # already set on the target): the package then ships libtgitcore.so.0.*
    # and tgit links it dynamically.  The default (static) build of port/core
    # is not affected.
    tgit_build_component build-core core \
        -DBUILD_SHARED_LIBS=ON -DTGITCORE_BUILD_TESTS=OFF -DTGITCORE_BUILD_CLI=ON || return 1
    tgit_build_component build-app app -DTORTOISEGIT_BUILD_TESTS=OFF || return 1
    tgit_build_component build-udiff udiff -DTORTOISEUDIFF_BUILD_TESTS=OFF || return 1
    tgit_build_component build-idiff idiff -DTORTOISEIDIFF_BUILD_TESTS=OFF || return 1
    tgit_build_component build-blame blame -DTORTOISEBLAME_BUILD_TESTS=OFF || return 1
    tgit_build_component build-merge merge -DTORTOISEMERGE_BUILD_TESTS=OFF || return 1
    # port/cache builds port/core from the same checkout as a subproject
    # (used as-is, never modified) and keeps its DEFAULT static helper
    # library: tgitcache/tgitcached statically embed libtgitcache +
    # libtgitcore and are self-contained (a shared build would create an
    # unversioned libtgitcache.so that no package ships).  The subproject's
    # own install rules only stage the identical static core archive --
    # pruned below -- so the package carries the two binaries.
    tgit_build_component build-cache cache -DTGITCACHE_BUILD_TESTS=OFF || return 1

    # port/translations: lrelease compiles the app QM catalogs and
    # po2shell/msgfmt compiles the shell MO catalogs. CMake also copies Qt's
    # own qtbase_<lang>.qm when the build distro provides them (section B2).
    # Missing tools fail the artifact checks below with a clear message.
    printf '== Building port/translations (lrelease .qm + msgfmt .mo artifacts)\n'
    lrelease_bin=''
    if lrelease_bin=$(tgit_find_lrelease); then
        printf '   using lrelease: %s\n' "$lrelease_bin"
    else
        printf '   lrelease not found by the packaging scripts; letting CMake search\n'
    fi
    msgfmt_bin=$(tgit_find_msgfmt) \
        || tgit_die "msgfmt not found (Debian/Ubuntu: gettext; Fedora: gettext)"
    printf '   using msgfmt: %s\n' "$msgfmt_bin"
    cmake -S "$SRC_DIR/port/translations" -B "$TGIT_PKG_WORKDIR/build-translations" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -DTORTOISEGIT_LRELEASE="$lrelease_bin" \
        -DTORTOISEGIT_MSGFMT="$msgfmt_bin" || return 1
    cmake --build "$TGIT_PKG_WORKDIR/build-translations" --parallel "$TGIT_PKG_JOBS" || return 1
    [ -r "$TGIT_LANGUAGES_FILE" ] || tgit_die "translation manifest missing: $TGIT_LANGUAGES_FILE"
    while IFS= read -r lang; do
        [ -n "$lang" ] || continue
        [ -s "$TGIT_PKG_WORKDIR/build-translations/qm/tortoisegit_$lang.qm" ] \
            || tgit_die "tortoisegit_$lang.qm was not built -- is lrelease installed? (Debian/Ubuntu: qt6-l10n-tools; Fedora: qt6-qttools)"
        [ -s "$TGIT_PKG_WORKDIR/build-translations/shell-i18n/mo/$lang/LC_MESSAGES/tortoisegit-shell.mo" ] \
            || tgit_die "tortoisegit-shell.mo was not built for $lang -- is msgfmt installed? (Debian/Ubuntu: gettext; Fedora: gettext)"
    done < "$TGIT_LANGUAGES_FILE"

    printf '== Staging into %s\n' "$staging"
    rm -rf -- "$staging"
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-core" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-app" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-udiff" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-idiff" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-blame" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-merge" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-cache" || return 1
    DESTDIR="$staging" cmake --install "$TGIT_PKG_WORKDIR/build-translations" || return 1

    # Shell integration + desktop entry + icon: reuse the tested installer
    # so the packaged layout and the manual layout can never diverge.
    sh "$SRC_DIR/port/packaging/install.sh" --system --prefix "$staging/usr" || return 1

    # Optional systemd user unit for tgitcached (port/cache ships it under
    # systemd/): the CLI auto-starts the daemon on demand, so no scriptlets
    # are needed -- users who want it always on run
    # `systemctl --user enable --now tgitcached.service`.  /usr/share/systemd/
    # user is the vendor location for user units.
    mkdir -p -- "$staging/usr/share/systemd/user"
    cp -- "$SRC_DIR/port/cache/systemd/tgitcached.service" \
        "$staging/usr/share/systemd/user/tgitcached.service" || return 1

    printf '== Pruning development-only files from the staging tree\n'
    rm -rf -- "$staging/usr/include"
    find "$staging/usr" -type l -name 'libtgitcore.so' -exec rm -f -- {} +
    # The static archive is of no use in a binary product package (and only
    # appears if someone overrides the shared build).
    find "$staging/usr" -type f -name 'libtgitcore.a' -exec rm -f -- {} +
    # install.sh's best-effort update-desktop-database / gtk-update-icon-cache
    # may have written generated caches into the staging tree; they belong to
    # the target system, not to the package.
    rm -f -- "$staging/usr/share/applications/mimeinfo.cache"
    rm -f -- "$staging/usr/share/icons/hicolor/icon-theme.cache"
    # Every component must stage below /usr (CMAKE_INSTALL_PREFIX); a stray
    # usr/local would silently vanish from the packaged layout.
    if [ -e "$staging/usr/local" ]; then
        tgit_die "a component staged files outside /usr (found $staging/usr/local)"
    fi

    # Sanity: the staged product must be complete before we package it.
    for f in \
        "$staging/usr/bin/tortoisegit" \
        "$staging/usr/bin/tgit" \
        "$staging/usr/bin/tortoiseudiff" \
        "$staging/usr/bin/tortoiseidiff" \
        "$staging/usr/bin/tortoiseblame" \
        "$staging/usr/bin/tortoisemerge" \
        "$staging/usr/bin/tgitcache" \
        "$staging/usr/bin/tgitcached" \
        "$staging/usr/bin/tortoisegit-menu.sh" \
        "$staging/usr/share/nautilus-python/extensions/tortoisegit_nautilus.py" \
        "$staging/usr/share/nautilus-python/extensions/tortoisegit_i18n.py" \
        "$staging/usr/share/nemo-python/extensions/tortoisegit_nautilus.py" \
        "$staging/usr/share/nemo-python/extensions/tortoisegit_i18n.py" \
        "$staging/usr/share/kio/servicemenus/org.tortoisegit.servicemenu.desktop" \
        "$staging/usr/share/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop" \
        "$staging/usr/share/applications/tortoisegit.desktop" \
        "$staging/usr/share/icons/hicolor/256x256/apps/tortoisegit.png" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-normal.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-modified.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-added.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-deleted.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-conflicted.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-untracked.svg" \
        "$staging/usr/share/icons/hicolor/scalable/emblems/tgit-repo-root.svg" \
        "$staging/usr/share/systemd/user/tgitcached.service"
    do
        [ -f "$f" ] || tgit_die "staged file missing after build/install: $f"
    done
    find "$staging/usr" \( -name 'libtgitcore.so.0*' \) -print | grep -q . \
        || tgit_die "libtgitcore.so.0 missing from the staging tree"
    # Translations (section B2): every manifest language must be staged;
    # Qt's own qtbase copies are optional per distro and only counted here.
    app_qm=0
    shell_mo=0
    while IFS= read -r lang; do
        [ -n "$lang" ] || continue
        [ -s "$staging/usr/share/tortoisegit/translations/tortoisegit_$lang.qm" ] \
            || tgit_die "staged translation missing: tortoisegit_$lang.qm"
        [ -s "$staging/usr/share/tortoisegit/shell-i18n/$lang/LC_MESSAGES/tortoisegit-shell.mo" ] \
            || tgit_die "staged shell translation missing for: $lang"
        app_qm=$((app_qm + 1))
        shell_mo=$((shell_mo + 1))
    done < "$TGIT_LANGUAGES_FILE"
    qtbase_qm=$(find "$staging/usr/share/tortoisegit/translations" -type f -name 'qtbase_*.qm' -print 2>/dev/null | wc -l)
    printf '   translations staged: %s app .qm + %s shell .mo + %s qtbase .qm copies\n' \
        "$app_qm" "$shell_mo" "$qtbase_qm"
}
