#!/bin/sh
# uninstall.sh -- removes the TortoiseGit Phase 1 Linux shell integration
# installed by install.sh (user mode by default; pass --system to remove the
# system-wide installation, and --prefix DIR if a custom prefix was used).
#
# Idempotent: removing files that are not there is not an error.
#
# shellcheck shell=sh

set -eu

usage() {
    cat <<'EOF'
Usage: uninstall.sh [--system] [--prefix DIR]

Removes the TortoiseGit shell integration for the current user
(~/.local/share, ~/.local/bin) or, with --system, below /usr/local
(usually needs sudo).  --prefix DIR overrides the system prefix.
EOF
}

mode=user
prefix=/usr/local
while [ $# -gt 0 ]; do
    case "$1" in
        --system)
            mode=system
            ;;
        --prefix)
            [ $# -ge 2 ] || { printf 'uninstall.sh: --prefix needs a value\n' >&2; exit 2; }
            prefix=$2
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf 'uninstall.sh: unknown option: %s\n' "$1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

if [ "$mode" = "system" ]; then
    DATA_DIR=$prefix/share
    BIN_DIR=$prefix/bin
else
    if [ -z "${HOME:-}" ]; then
        printf 'uninstall.sh: HOME is not set\n' >&2
        exit 1
    fi
    DATA_DIR=${XDG_DATA_HOME:-$HOME/.local/share}
    BIN_DIR=${XDG_BIN_HOME:-$HOME/.local/bin}
fi

FILES='
nautilus-python/extensions/tortoisegit_nautilus.py
nemo-python/extensions/tortoisegit_nautilus.py
kio/servicemenus/org.tortoisegit.servicemenu.desktop
dolphin/servicemenus/org.tortoisegit.servicemenu.desktop
applications/tortoisegit.desktop
icons/hicolor/256x256/apps/tortoisegit.png
'

printf 'Removing TortoiseGit shell integration (%s mode)\n' "$mode"

for rel in $FILES; do
    dst=$DATA_DIR/$rel
    if [ -f "$dst" ]; then
        rm -f -- "$dst"
        printf '  removed %s\n' "$dst"
    fi
done
if [ -f "$BIN_DIR/tortoisegit-menu.sh" ]; then
    rm -f -- "$BIN_DIR/tortoisegit-menu.sh"
    printf '  removed %s\n' "$BIN_DIR/tortoisegit-menu.sh"
fi

# Best-effort: drop the directories this integration created when they are
# empty now (never removes directories that contain other files).
for dir in \
    nautilus-python/extensions \
    nemo-python/extensions \
    kio/servicemenus \
    dolphin/servicemenus \
    icons/hicolor/256x256/apps \
    icons/hicolor/256x256 \
    icons/hicolor; do
    rmdir "$DATA_DIR/$dir" 2>/dev/null || :
done

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DATA_DIR/applications" || :
fi
for builder in kbuildsycoca6 kbuildsycoca5; do
    if command -v "$builder" >/dev/null 2>&1; then
        "$builder" >/dev/null 2>&1 || :
        break
    fi
done

cat <<'EOF'

Done. Restart the file managers (nautilus -q / nemo -q / restart Dolphin)
for the menus to disappear.
EOF
