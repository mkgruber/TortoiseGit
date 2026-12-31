#!/bin/sh
# install.sh -- user-level installer for the TortoiseGit Linux port
# (shell integration + packaging).
#
# Installs, by default for the current user:
#   * the Nautilus/Nemo context-menu extension
#       -> $XDG_DATA_HOME/nautilus-python/extensions/tortoisegit_nautilus.py
#       -> $XDG_DATA_HOME/nemo-python/extensions/tortoisegit_nautilus.py
#   * the Dolphin/Konqueror servicemenu (Plasma 6 and KF5 locations)
#       -> $XDG_DATA_HOME/kio/servicemenus/org.tortoisegit.servicemenu.desktop
#       -> $XDG_DATA_HOME/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop
#   * the application menu entry and icon
#       -> $XDG_DATA_HOME/applications/tortoisegit.desktop
#       -> $XDG_DATA_HOME/icons/hicolor/256x256/apps/tortoisegit.png
#   * the tgit-* overlay emblem icons (Nautilus context emblems, Wave B)
#       -> $XDG_DATA_HOME/icons/hicolor/scalable/emblems/tgit-*.svg
#   * the shared launcher helper
#       -> $XDG_BIN_HOME/tortoisegit-menu.sh
#
# Options:
#   --system       install system-wide below /usr/local (needs sudo)
#   --prefix DIR   with --system: use DIR instead of /usr/local (packagers)
#
# The tortoisegit GUI app itself is built from port/app (separate component);
# the integration degrades gracefully when it is missing.  See
# docs/port/INSTALL-LINUX.md for the full end-user guide.
#
# shellcheck shell=sh

set -eu

SCRIPT_DIR=$(cd -P -- "$(dirname -- "$0")" && pwd)
SHELL_DIR=$SCRIPT_DIR/../shell

usage() {
    cat <<'EOF'
Usage: install.sh [--system] [--prefix DIR]

Installs the TortoiseGit shell integration for the current user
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
            [ $# -ge 2 ] || { printf 'install.sh: --prefix needs a value\n' >&2; exit 2; }
            prefix=$2
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf 'install.sh: unknown option: %s\n' "$1" >&2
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
        printf 'install.sh: HOME is not set\n' >&2
        exit 1
    fi
    DATA_DIR=${XDG_DATA_HOME:-$HOME/.local/share}
    BIN_DIR=${XDG_BIN_HOME:-$HOME/.local/bin}
fi

EXTENSION=$SHELL_DIR/nautilus/tortoisegit_nautilus.py
I18N_MODULE=$SHELL_DIR/nautilus/tortoisegit_i18n.py
SERVICEMENU=$SHELL_DIR/servicemenus/org.tortoisegit.servicemenu.desktop
MENU_HELPER=$SHELL_DIR/bin/tortoisegit-menu.sh
EMBLEM_DIR=$SHELL_DIR/icons/hicolor/scalable/emblems
APP_DESKTOP=$SCRIPT_DIR/tortoisegit.desktop
APP_ICON=$SCRIPT_DIR/icons/hicolor/256x256/apps/tortoisegit.png

for f in "$EXTENSION" "$I18N_MODULE" "$SERVICEMENU" "$MENU_HELPER" "$APP_DESKTOP" "$APP_ICON"; do
    if [ ! -f "$f" ]; then
        printf 'install.sh: missing source file: %s\n' "$f" >&2
        exit 1
    fi
done
EMBLEMS='
tgit-normal
tgit-modified
tgit-added
tgit-deleted
tgit-conflicted
tgit-untracked
tgit-repo-root
'
for emblem in $EMBLEMS; do
    if [ ! -f "$EMBLEM_DIR/$emblem.svg" ]; then
        printf 'install.sh: missing emblem icon: %s.svg\n' "$emblem" >&2
        exit 1
    fi
done

install_file() {
    src=$1
    dst=$2
    perms=${3:-0644}
    mkdir -p -- "$(dirname -- "$dst")"
    cp -- "$src" "$dst"
    chmod "$perms" "$dst"
    printf '  installed %s\n' "$dst"
}

printf 'Installing TortoiseGit shell integration (%s mode)\n' "$mode"

install_file "$EXTENSION" "$DATA_DIR/nautilus-python/extensions/tortoisegit_nautilus.py"
install_file "$EXTENSION" "$DATA_DIR/nemo-python/extensions/tortoisegit_nautilus.py"
install_file "$I18N_MODULE" "$DATA_DIR/nautilus-python/extensions/tortoisegit_i18n.py"
install_file "$I18N_MODULE" "$DATA_DIR/nemo-python/extensions/tortoisegit_i18n.py"
install_file "$SERVICEMENU" "$DATA_DIR/kio/servicemenus/org.tortoisegit.servicemenu.desktop"
install_file "$SERVICEMENU" "$DATA_DIR/dolphin/servicemenus/org.tortoisegit.servicemenu.desktop"
install_file "$APP_DESKTOP" "$DATA_DIR/applications/tortoisegit.desktop"
install_file "$APP_ICON" "$DATA_DIR/icons/hicolor/256x256/apps/tortoisegit.png"
for emblem in $EMBLEMS; do
    install_file "$EMBLEM_DIR/$emblem.svg" \
        "$DATA_DIR/icons/hicolor/scalable/emblems/$emblem.svg"
done
install_file "$MENU_HELPER" "$BIN_DIR/tortoisegit-menu.sh" 0755

# Best-effort cache refreshes; failures are not fatal.
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DATA_DIR/applications" || :
fi
# Refresh the icon cache so freshly installed emblems resolve immediately
# (GTK also scans the directories when no cache exists).
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f -t "$DATA_DIR/icons/hicolor" || :
elif command -v update-icon-caches >/dev/null 2>&1; then
    update-icon-caches "$DATA_DIR/icons/hicolor" || :
fi
for builder in kbuildsycoca6 kbuildsycoca5; do
    if command -v "$builder" >/dev/null 2>&1; then
        "$builder" >/dev/null 2>&1 || :
        break
    fi
done

cat <<EOF

Done. To activate:

  * Nautilus: restart Files ("nautilus -q", or log out and back in).
  * Nemo: restart Nemo ("nemo -q").
  * Dolphin/Konqueror: restart the file manager (or log out and back in).
  * Make sure $BIN_DIR is in PATH (the servicemenu runs
    tortoisegit-menu.sh from there).

The TortoiseGit submenu appears on right click inside git worktrees.  It
requires the tortoisegit app (built from port/app); without it the entries
are shown disabled (Nautilus) or report that the app is missing.

The tgit-* overlay emblems (Nautilus/Nemo) appear on registered worktrees
and require the tgitcache status cache CLI (built from port/cache): the
extension registers a worktree with the cache the first time the TortoiseGit
menu is opened in it.  Without tgitcache there are simply no emblems.
EOF
