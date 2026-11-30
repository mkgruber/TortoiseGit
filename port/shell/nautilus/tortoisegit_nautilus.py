"""TortoiseGit context-menu integration for GNOME Files (Nautilus) and Nemo.

This module is the Phase 1 Linux replacement for the Windows Explorer shell
extension (``TortoiseShell*.dll``, see ``architecture.txt``): it adds a
"TortoiseGit" submenu to the file manager's context menu with the Phase 1
commands About, Commit, Log, Sync and Settings.  Mirroring the Windows
architecture, the shell layer implements no git features itself: it only
detects whether the selection is inside a git worktree and then launches the
``tortoisegit`` GUI application with the CLI contract from PORTING.md section 5:

    tortoisegit --command <command> --path <worktree-root>

The application is built from ``port/app`` (a separate component of the port).

Loading: the module is loaded by nautilus-python (Python 3 + GObject
introspection, Nautilus 4.0 API, GNOME Files 43 and later) from

    ~/.local/share/nautilus-python/extensions/    (per-user install)
    /usr/local/share/nautilus-python/extensions/ (system-wide install)

If the Nautilus typelibs are unavailable, it falls back to the Nemo 3.0
bindings, so the same file also serves the Nemo file manager (nemo-python
loads it from ``nemo-python/extensions``).  ``port/packaging/install.sh``
installs this file into both locations; see ``docs/port/INSTALL-LINUX.md``.

Graceful degradation: if the ``tortoisegit`` binary is not on PATH the menu
entries are shown disabled instead of disappearing, so users can see that the
integration exists and only the application is missing.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import urllib.parse

__version__ = "0.1.0"

#: Name of the GUI application binary (CLI contract, PORTING.md section 5).
APP_BINARY = "tortoisegit"

#: Phase 1 commands shown in the submenu, in display order.
#: (command name passed to ``tortoisegit --command``, user visible label)
COMMANDS = (
    ("about", "About"),
    ("commit", "Commit..."),
    ("log", "Show Log..."),
    ("sync", "Sync..."),
    ("settings", "Settings..."),
)

#: Short timeout for the worktree probe: the context menu must never block
#: the file manager, even on slow/network mounts.
GIT_TIMEOUT_SECONDS = 5

#: Themed icon name installed by port/packaging (icons/hicolor).
ICON_NAME = "tortoisegit"

_MENU_ITEM_NAME = "TortoiseGit::Menu"


def _import_filemanager_module():
    """Return the file manager extension namespace (Nautilus or Nemo).

    Nautilus 4.0 is the primary target (GNOME Files 43+, verified on Debian 13
    with python3-nautilus 4.0.1).  Older Nautilus 3.x typelibs and Nemo 3.0
    (Cinnamon) expose the same provider API shape, so the same provider class
    works against all of them.  Raises ImportError when no binding is present.
    """
    import gi

    gi.require_version("GObject", "2.0")

    try:
        gi.require_version("Nautilus", "4.0")
        from gi.repository import Nautilus as module
    except (ImportError, ValueError):
        try:
            gi.require_version("Nautilus", "3.0")
            from gi.repository import Nautilus as module
        except (ImportError, ValueError):
            try:
                gi.require_version("Nemo", "3.0")
                from gi.repository import Nemo as module
            except (ImportError, ValueError) as exc:
                raise ImportError(
                    "tortoisegit_nautilus: neither Nautilus 4.0/3.0 nor Nemo 3.0 "
                    "typelibs are available; install python3-nautilus "
                    "(or python3-nemo)."
                ) from exc
    return module


FM = _import_filemanager_module()

from gi.repository import GObject  # noqa: E402  (requires the gi import above)


def _uri_to_path(uri):
    """Return the local filesystem path for a file:// URI, else None."""
    if not uri:
        return None
    parsed = urllib.parse.urlparse(uri)
    if parsed.scheme != "file" or parsed.netloc not in ("", "localhost"):
        return None
    return urllib.parse.unquote(parsed.path) or None


def worktree_for(directory):
    """Return the git worktree root containing *directory*, or None.

    Uses ``git rev-parse --show-toplevel`` (the shell integration must not
    implement git itself, PORTING.md section 6) with a short timeout.  Results
    are cached per real path so that repeated menu builds (every right click)
    do not spawn git processes.  Both positive and negative results are cached.
    """
    if not directory or not os.path.isdir(directory):
        return None
    key = os.path.realpath(directory)
    cache = _WORKTREE_CACHE
    if key in cache:
        return cache[key]
    root = None
    try:
        proc = subprocess.run(
            ["git", "-C", directory, "rev-parse", "--show-toplevel"],
            capture_output=True,
            text=True,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except (OSError, subprocess.TimeoutExpired):
        root = None
    else:
        if proc.returncode == 0 and proc.stdout.strip():
            root = os.path.normpath(proc.stdout.strip())
    if len(cache) >= 512:  # bound memory; menu builds are frequent
        cache.clear()
    cache[key] = root
    return root


_WORKTREE_CACHE = {}


def app_available():
    """Return True when the ``tortoisegit`` GUI binary is on PATH."""
    return shutil.which(APP_BINARY) is not None


def launch(command, worktree):
    """Start ``tortoisegit --command <command> --path <worktree>`` detached.

    Returns True when the process was started.  The GUI runs independently of
    the file manager: we detach (new session, redirected stdio) so it survives
    and never blocks the menu callback.
    """
    try:
        subprocess.Popen(
            [APP_BINARY, "--command", command, "--path", worktree],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=True,
        )
    except OSError as exc:
        print("tortoisegit_nautilus: could not start %s: %s" % (APP_BINARY, exc),
              file=sys.stderr)
        return False
    return True


class TortoiseGitMenuProvider(GObject.GObject, FM.MenuProvider):
    """Provides the "TortoiseGit" context submenu for files and folders."""

    def __init__(self):
        super().__init__()

    # -- Nautilus.MenuProvider API -------------------------------------
    # nautilus-python dispatches to get_file_items/get_background_items or
    # their *_full variants.  Nautilus 4.0 calls (files) / (folder) while
    # Nautilus 3.x and Nemo pass a window argument first; the *_full variants
    # additionally pass the provider.  In all supported shapes the list of
    # files (or the folder) is the *last* argument, hence *args with args[-1].

    def get_file_items(self, *args):
        return self._build_items(args[-1] if args else [])

    def get_file_items_full(self, *args):
        return self._build_items(args[-1] if args else [])

    def get_background_items(self, *args):
        return self._build_items([args[-1]] if args else [])

    def get_background_items_full(self, *args):
        return self._build_items([args[-1]] if args else [])

    # -- menu construction ----------------------------------------------

    def _build_items(self, files):
        """Return the menu item list for a selection (possibly empty)."""
        worktree = self._worktree_for_files(files)
        if worktree is None:
            return []
        enabled = app_available()
        menu = FM.Menu()
        for item in self._command_items(worktree, enabled):
            menu.append_item(item)
        parent = FM.MenuItem(
            name=_MENU_ITEM_NAME,
            label="TortoiseGit",
            tip="TortoiseGit for Linux" if enabled else (
                "tortoisegit is not installed or not on PATH "
                "(built from port/app)"),
            icon=ICON_NAME,
        )
        parent.set_submenu(menu)
        return [parent]

    def _command_items(self, worktree, enabled):
        """Build the five command entries of the submenu."""
        items = []
        for command, label in COMMANDS:
            item = FM.MenuItem(
                name="TortoiseGit::" + command,
                label=label,
                tip=self._tip(command, enabled),
                icon=ICON_NAME,
            )
            if not enabled:
                item.set_property("sensitive", False)
            item.connect("activate", self._on_activate, command, worktree)
            items.append(item)
        return items

    def _worktree_for_files(self, files):
        """Find the worktree for the first usable file in the selection."""
        for file_info in files:
            if file_info.is_gone():
                continue
            if file_info.get_uri_scheme() != "file":
                continue
            path = _uri_to_path(file_info.get_uri())
            if path is None:
                continue
            if not file_info.is_directory():
                path = os.path.dirname(path)
            worktree = worktree_for(path)
            if worktree is not None:
                return worktree
        return None

    # -- callbacks -------------------------------------------------------

    def _on_activate(self, menu_item, command, worktree):
        # The GUI app is responsible for everything from here on
        # (PORTING.md section 5).  Menu callbacks must not raise.
        launch(command, worktree)

    @staticmethod
    def _tip(command, enabled):
        action = {
            "about": "Show the About dialog",
            "commit": "Open the commit dialog for this worktree",
            "log": "Show the revision log of this worktree",
            "sync": "Pull, fetch and push this worktree",
            "settings": "Open the TortoiseGit settings",
        }.get(command, "Run tortoisegit " + command)
        if not enabled:
            action += " (disabled: tortoisegit not found on PATH)"
        return action
