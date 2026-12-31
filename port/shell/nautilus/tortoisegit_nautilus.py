"""TortoiseGit context-menu + overlay-emblem integration for GNOME Files (Nautilus) and Nemo.

This module is the Linux replacement for the Windows Explorer shell
extension (``TortoiseShell*.dll``, see ``architecture.txt``).  It adds a
"TortoiseGit" submenu to the file manager's context menu and, since Wave B,
per-file overlay icons (Nautilus emblems) fed by the ``tgitcache`` status
cache.  Mirroring the Windows architecture, the shell layer implements no
git features itself: worktree detection runs ``git rev-parse
--show-toplevel``, menus launch the ``tortoisegit`` GUI application
(PORTING.md section 5 / ROADMAP-PHASE2.md section 5.1), and overlays only
consume the cache CLI (ROADMAP-PHASE2.md section 5.2).

Context menu
------------

The "TortoiseGit" submenu offers eighteen total commands: seventeen
worktree commands in ``COMMANDS`` plus ``CLONE_COMMAND``, ordered in the
same groups upstream TortoiseProc uses (nautilus-python exposes no menu
separators, so the upstream separator groups appear as ordered blocks):

    Commit...      Show Log...   Revision Graph...  Sync...
    Switch/Checkout...  Merge...  Rebase...  Revert...  Cleanup
    Resolve...     Tag...        Stash...
    Rename...      Ignore...     Export...
    Settings...    About

"Clone..." appears only on the background of a directory that is *not* a git
worktree (the clone dialog needs no repository; ``--path`` is the clicked
directory).  ``Rename...`` needs exactly one selected file and prefills it
via ``--from``; ``Ignore...`` prefills a selected file via ``--pattern``
(ROADMAP-PHASE2.md section 5.1 prefill flags).  If the ``tortoisegit``
binary is not on PATH the entries are shown disabled instead of
disappearing, so users can see that the integration exists.

Overlay icons (Wave B, ROADMAP-PHASE2.md section B3 / cache section 5.2)
-------------------------------------------------------------------------

The binding overlay flow, exactly as specified for Wave B:

1. The menu-render path (``_build_items``) registers the worktree toplevel
   with the status cache: ``tgitcache register <toplevel>`` (idempotent;
   at most one register process per worktree per session, fire-and-forget
   so menu rendering never blocks on the daemon cold start).
2. Per-file emblem queries go through ``tgitcache status <toplevel>``
   (Nautilus asks for file info; the extension answers from a short-lived
   per-worktree snapshot — emblems piggyback on Nautilus's own info
   requests, the extension never starts watchers or busy loops).
3. If ``tgitcache`` is absent, or the worktree is not registered (exit 1):
   no emblems, no errors (graceful degradation, same as the app).

Emblems are applied per file according to the git status codes of the cache
answer (porcelain x/y, identical to ``tgit status --porcelain``): unmerged
files are "conflicted", deleted, added (incl. staged renames/copies),
modified, untracked and clean files get their ``tgit-*`` emblem; the
worktree root directory carries a repo-root marker.  Directories aggregate
the worst status of the files they contain (upstream's recursive overlays).
Ignored files cannot be distinguished from clean ones (the cache contract,
like git status, excludes ignored files) and show the "normal" emblem.
The ``tgit-*`` emblem icons are installed by ``port/packaging/install.sh``
from ``port/shell/icons/hicolor/scalable/emblems/``.

Honest scope note: this covers Nautilus (4.0/3.0 typelibs) and Nemo.
Dolphin overlay icons (a KIO slave) are out of scope for this wave.

Loading: the module is loaded by nautilus-python (Python 3 + GObject
introspection, Nautilus 4.0 API, GNOME Files 43 and later) from

    ~/.local/share/nautilus-python/extensions/    (per-user install)
    /usr/local/share/nautilus-python/extensions/  (system-wide install)

and by nemo-python from ``nemo-python/extensions``;
``port/packaging/install.sh`` installs this file into both locations; see
``docs/port/INSTALL-LINUX.md``.
"""

from __future__ import annotations

import importlib.util
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.parse

__version__ = "0.2.0"

#: Name of the GUI application binary (CLI contract, PORTING.md section 5).
APP_BINARY = "tortoisegit"

#: Name of the status cache client binary (ROADMAP-PHASE2.md section 5.2).
TGITCACHE_BINARY = "tgitcache"

_I18N_SPEC = importlib.util.spec_from_file_location(
    "tortoisegit_shell_i18n_runtime",
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "tortoisegit_i18n.py"),
)
_I18N_RUNTIME = importlib.util.module_from_spec(_I18N_SPEC)
_I18N_SPEC.loader.exec_module(_I18N_RUNTIME)
_SHELL_I18N = _I18N_RUNTIME.ShellI18n()


def _translate(label, path):
    return _SHELL_I18N.for_path(path).gettext(label)


#: Commands shown in the submenu inside a git worktree, in display order.
#: (command name passed to ``tortoisegit --command``, user visible label).
COMMANDS = (
    ("commit", "Commit..."),
    ("log", "Show Log..."),
    ("revisiongraph", "Revision Graph..."),
    ("sync", "Sync..."),
    ("switch", "Switch/Checkout..."),
    ("merge", "Merge..."),
    ("rebase", "Rebase..."),
    ("revert", "Revert..."),
    ("cleanup", "Cleanup"),
    ("resolve", "Resolve..."),
    ("tag", "Tag..."),
    ("stash", "Stash..."),
    ("rename", "Rename..."),
    ("ignore", "Ignore..."),
    ("export", "Export..."),
    ("settings", "Settings..."),
    ("about", "About"),
)

#: Clone needs no worktree: offered on the background of non-worktree
#: directories only, with the clicked directory as the dialog's path.
CLONE_COMMAND = ("clone", "Clone...")

#: Short timeout for the worktree probe: the context menu must never block
#: the file manager, even on slow/network mounts.
GIT_TIMEOUT_SECONDS = 5

#: Short timeout for ``tgitcache status`` queries (emblem updates run inside
#: the file manager's info requests and must never block it).
TGITCACHE_TIMEOUT_SECONDS = 2

#: How long a worktree status snapshot may be reused before the next emblem
#: batch re-queries the cache.  Bounded staleness, mirroring the daemon's
#: own --max-staleness-ms bound; refresh piggybacks on Nautilus's own info
#: requests (no polling of our own).
STATUS_TTL_SECONDS = 2.0

#: Bound the per-worktree snapshot cache (memory safety).
STATUS_CACHE_MAX_WORKTREES = 64

#: Bound the set of worktrees we ever register in one session.
REGISTER_MAX_WORKTREES = 512

#: Themed icon name installed by port/packaging (icons/hicolor).
ICON_NAME = "tortoisegit"

# -- Emblems (overlay icons), installed as tgit-* to avoid collisions ----

EMBLEM_NORMAL = "tgit-normal"
EMBLEM_MODIFIED = "tgit-modified"
EMBLEM_ADDED = "tgit-added"
EMBLEM_DELETED = "tgit-deleted"
EMBLEM_CONFLICTED = "tgit-conflicted"
EMBLEM_UNTRACKED = "tgit-untracked"
EMBLEM_REPO_ROOT = "tgit-repo-root"

#: All emblems this extension may apply (icons ship in
#: port/shell/icons/hicolor/scalable/emblems/, installed by install.sh).
EMBLEMS = (
    EMBLEM_NORMAL,
    EMBLEM_MODIFIED,
    EMBLEM_ADDED,
    EMBLEM_DELETED,
    EMBLEM_CONFLICTED,
    EMBLEM_UNTRACKED,
    EMBLEM_REPO_ROOT,
)

# Emblem priority when statuses combine (worst wins), used for single files
# with composite x/y codes and for the recursive directory aggregation.
_RANK_NORMAL, _RANK_UNTRACKED, _RANK_MODIFIED, _RANK_ADDED, \
    _RANK_DELETED, _RANK_CONFLICTED = range(6)

_RANK_EMBLEM = {
    _RANK_NORMAL: EMBLEM_NORMAL,
    _RANK_UNTRACKED: EMBLEM_UNTRACKED,
    _RANK_MODIFIED: EMBLEM_MODIFIED,
    _RANK_ADDED: EMBLEM_ADDED,
    _RANK_DELETED: EMBLEM_DELETED,
    _RANK_CONFLICTED: EMBLEM_CONFLICTED,
}

_TIPS = {
    "about": "Show the About dialog",
    "commit": "Open the commit dialog for this worktree",
    "log": "Show the revision log of this worktree",
    "revisiongraph": "Show the revision graph of this worktree",
    "sync": "Pull, fetch and push this worktree",
    "settings": "Open the TortoiseGit settings",
    "clone": "Clone a repository into this folder",
    "switch": "Switch to or check out a branch",
    "merge": "Merge a branch into the current one",
    "rebase": "Rebase this branch onto another branch",
    "revert": "Revert changes in this worktree",
    "cleanup": "Clean up the working copy",
    "resolve": "Resolve conflicted files",
    "tag": "Create and manage tags",
    "stash": "Manage the stashes of this worktree",
    "rename": "Rename the selected file",
    "ignore": "Add the selected file or a pattern to .gitignore",
    "export": "Export files from this worktree",
}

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
    and emblem batches (every folder view) do not spawn git processes.  Both
    positive and negative results are cached.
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
    if len(cache) >= 512:  # bound memory; menu builds and emblem batches are frequent
        cache.clear()
    cache[key] = root
    return root


_WORKTREE_CACHE = {}


def app_available():
    """Return True when the ``tortoisegit`` GUI binary is on PATH."""
    return shutil.which(APP_BINARY) is not None


def launch(command, worktree, extra_args=()):
    """Start ``tortoisegit --command <command> --path <worktree>`` detached.

    *extra_args* carries the Wave-A prefill flags (``--from`` for rename,
    ``--pattern`` for ignore; ROADMAP-PHASE2.md section 5.1).  Returns True
    when the process was started.  The GUI runs independently of the file
    manager: we detach (new session, redirected stdio) so it survives and
    never blocks the menu callback.
    """
    argv = [APP_BINARY, "--command", command, "--path", worktree]
    argv.extend(extra_args)
    try:
        subprocess.Popen(
            argv,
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


# ---------------------------------------------------------------------------
# Status cache access (B3 overlay flow; ROADMAP-PHASE2.md section 5.2)
# ---------------------------------------------------------------------------

_REGISTERED_WORKTREES = {}
_STATUS_CACHE = {}


def ensure_registered(worktree):
    """Register *worktree* with the status cache (binding B3 flow).

    Called from the menu-render path only.  ``tgitcache register`` is
    idempotent on the cache side; this side also guards with an in-memory
    set, so at most one register process is spawned per worktree per
    session.  The spawn is fire-and-forget: rendering the menu must never
    wait for the cache daemon (which cold-starts on demand).  When the
    ``tgitcache`` CLI is absent nothing happens at all (graceful
    degradation: no overlays, no errors).
    """
    if worktree in _REGISTERED_WORKTREES:
        return
    if shutil.which(TGITCACHE_BINARY) is None:
        return
    try:
        subprocess.Popen(
            [TGITCACHE_BINARY, "register", worktree],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=True,
        )
    except OSError as exc:
        print("tortoisegit_nautilus: could not start %s: %s"
              % (TGITCACHE_BINARY, exc), file=sys.stderr)
        return
    if len(_REGISTERED_WORKTREES) >= REGISTER_MAX_WORKTREES:
        _REGISTERED_WORKTREES.clear()
    _REGISTERED_WORKTREES[worktree] = True


def _status_code(value):
    """Return the porcelain status character for a JSON x/y value."""
    if isinstance(value, bool):  # guard: bool is an int subclass
        return " "
    if isinstance(value, int):
        return chr(value) if 0 <= value < 256 else " "
    if isinstance(value, str) and value:
        return value[0]
    return " "


class WorktreeStatus:
    """Parsed answer of ``tgitcache status <toplevel>`` (section 5.2)."""

    def __init__(self, entries):
        #: list of entry dicts (keys path, x, y, [origPath], staged, unmerged)
        self.entries = entries
        self.by_path = {}
        for entry in entries:
            path = entry.get("path")
            if isinstance(path, str) and path:
                self.by_path[path] = entry

    def entry_for(self, relpath):
        """Return the status entry for a repository-relative path, or None."""
        return self.by_path.get(relpath)

    def aggregate_rank(self, relpath):
        """Return the worst status rank among the files below *relpath*/."""
        prefix = relpath + "/"
        best = _RANK_NORMAL
        for entry in self.entries:
            path = entry.get("path")
            if isinstance(path, str) and path.startswith(prefix):
                rank = entry_rank(entry)
                if rank > best:
                    best = rank
        return best


def entry_rank(entry):
    """Rank one status entry by emblem priority (worst wins).

    conflicted > deleted > added/renamed/copied > modified > untracked >
    normal; ignored entries rank below normal (no emblem at all).
    """
    x = _status_code(entry.get("x"))
    y = _status_code(entry.get("y"))
    if entry.get("unmerged") or "U" in (x, y) \
            or (x == "A" and y == "A") or (x == "D" and y == "D"):
        return _RANK_CONFLICTED
    if x == "?" and y == "?":
        return _RANK_UNTRACKED
    if x == "!" and y == "!":
        return -1  # ignored: no emblem (not served by the cache contract either)
    if "D" in (x, y):
        return _RANK_DELETED
    if x in ("A", "R", "C"):
        return _RANK_ADDED
    if "M" in (x, y):
        return _RANK_MODIFIED
    return _RANK_NORMAL


def emblem_for_entry(entry):
    """Return the tgit-* emblem for one status entry (None for ignored)."""
    if entry is None:
        return EMBLEM_NORMAL
    rank = entry_rank(entry)
    if rank < 0:
        return None  # ignored
    return _RANK_EMBLEM[rank]


def _repo_relative(worktree, path):
    """Return *path* relative to *worktree* ('/'-separated), or None when
    *path* is not inside the worktree."""
    try:
        rel = os.path.relpath(os.path.realpath(path), worktree)
    except (OSError, ValueError):
        return None
    if rel == ".." or rel.startswith(".." + os.sep):
        return None
    if os.sep != "/":
        rel = rel.replace(os.sep, "/")
    return rel


def emblem_for_path(path, worktree, status, is_directory=False):
    """Return the tgit-* emblem for *path* inside *worktree*, or None.

    The worktree toplevel itself carries the repo-root marker.  Files are
    looked up by repository-relative path in the status snapshot; directories
    aggregate the worst status of the files they contain (upstream's
    recursive overlays).  A None *status* means "cache unavailable" and
    yields no emblem at all (no overlays, no errors).
    """
    if status is None:
        return None
    rel = _repo_relative(worktree, path)
    if rel is None:
        return None
    if rel == ".":
        return EMBLEM_REPO_ROOT
    if is_directory:
        return _RANK_EMBLEM[status.aggregate_rank(rel)]
    return emblem_for_entry(status.entry_for(rel))


def parse_status_json(text):
    """Parse a ``tgitcache status`` answer into a WorktreeStatus, or None.

    Defensive by design: any malformed answer degrades to "no overlays"
    instead of raising into the file manager.
    """
    try:
        data = json.loads(text)
    except (TypeError, ValueError):
        return None
    if not isinstance(data, list):
        return None
    entries = []
    for item in data:
        if not isinstance(item, dict):
            continue
        path = item.get("path")
        if not isinstance(path, str) or not path:
            continue
        entries.append(item)
    return WorktreeStatus(entries)


def _query_status(worktree):
    """One ``tgitcache status <toplevel>`` query; None when unavailable.

    Exit 1 (not a worktree / unregistered) and any error count as
    "unavailable": no overlays, no errors (B3).
    """
    if shutil.which(TGITCACHE_BINARY) is None:
        return None
    try:
        proc = subprocess.run(
            [TGITCACHE_BINARY, "status", worktree],
            capture_output=True,
            text=True,
            timeout=TGITCACHE_TIMEOUT_SECONDS,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    if proc.returncode != 0:
        return None
    return parse_status_json(proc.stdout)


def cached_status(worktree):
    """Return a short-lived status snapshot for *worktree* (None=absent).

    Emblem updates piggyback on Nautilus's own info requests: each batch
    needs at most one fresh ``tgitcache status`` call per worktree, and a
    snapshot is reused for STATUS_TTL_SECONDS.  "Unavailable" results are
    also cached for the TTL so unregistered worktrees do not spawn a cache
    process per file.  No polling, no watchers, no busy loops.
    """
    now = time.monotonic()
    hit = _STATUS_CACHE.get(worktree)
    if hit is not None and (now - hit[0]) < STATUS_TTL_SECONDS:
        return hit[1]
    snapshot = _query_status(worktree)
    if len(_STATUS_CACHE) >= STATUS_CACHE_MAX_WORKTREES:
        _STATUS_CACHE.clear()
    _STATUS_CACHE[worktree] = (now, snapshot)
    return snapshot


def _update_emblems(files):
    """Apply emblems for a batch of file-manager file objects (never raises).

    Files are grouped by worktree; each group needs at most one cache query
    (via cached_status).  Files outside worktrees, non-local URIs and gone
    files are skipped silently.
    """
    groups = {}
    for file_info in files:
        if file_info.is_gone():
            continue
        if file_info.get_uri_scheme() != "file":
            continue
        path = _uri_to_path(file_info.get_uri())
        if path is None:
            continue
        is_dir = bool(file_info.is_directory())
        worktree = worktree_for(path if is_dir else os.path.dirname(path))
        if worktree is None:
            continue
        groups.setdefault(worktree, []).append((file_info, path, is_dir))
    for worktree, batch in groups.items():
        status = cached_status(worktree)
        if status is None:
            continue  # B3: no cache CLI or unregistered worktree -> nothing
        for file_info, path, is_dir in batch:
            emblem = emblem_for_path(path, worktree, status, is_dir)
            if emblem is not None:
                file_info.add_emblem(emblem)


# ---------------------------------------------------------------------------
# Menu provider (context menu)
# ---------------------------------------------------------------------------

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
        return self._build_items(args[-1] if args else [], background=False)

    def get_file_items_full(self, *args):
        return self._build_items(args[-1] if args else [], background=False)

    def get_background_items(self, *args):
        return self._build_items([args[-1]] if args else [], background=True)

    def get_background_items_full(self, *args):
        return self._build_items([args[-1]] if args else [], background=True)

    # -- menu construction ----------------------------------------------

    def _build_items(self, files, background):
        """Return the menu item list for a selection (possibly empty).

        Inside a worktree: the full TortoiseGit submenu, and the binding B3
        overlay flow registers the toplevel with the status cache (menu
        render is the registration point, idempotent).  On the background of
        a non-worktree directory: the Clone menu.  Otherwise: no menu.
        """
        selection = self._local_selection(files)
        worktree = self._worktree_for_selection(selection)
        if worktree is not None:
            ensure_registered(worktree)
            return [self._worktree_menu(worktree, selection)]
        if background and selection:
            return [self._clone_menu(selection[0][0])]
        return []

    def _local_selection(self, files):
        """Return [(path, is_directory)] for the usable local selection."""
        items = []
        for file_info in files:
            if file_info.is_gone():
                continue
            if file_info.get_uri_scheme() != "file":
                continue
            path = _uri_to_path(file_info.get_uri())
            if path is None:
                continue
            items.append((path, bool(file_info.is_directory())))
        return items

    def _worktree_for_selection(self, selection):
        """Find the worktree for the first usable item in the selection."""
        for path, is_dir in selection:
            worktree = worktree_for(path if is_dir else os.path.dirname(path))
            if worktree is not None:
                return worktree
        return None

    def _worktree_menu(self, worktree, selection):
        enabled = app_available()
        menu = FM.Menu()
        for item in self._command_items(worktree, enabled, selection):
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
        return parent

    def _clone_menu(self, directory):
        """The reduced menu for the background of a non-worktree directory."""
        enabled = app_available()
        menu = FM.Menu()
        for command, label in (CLONE_COMMAND, ("about", "About")):
            item = FM.MenuItem(
                name="TortoiseGit::" + command,
                label=_translate(label, directory),
                tip=self._tip(command, enabled),
                icon=ICON_NAME,
            )
            if not enabled:
                item.set_property("sensitive", False)
            item.connect("activate", self._on_activate, command, directory, ())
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
        return parent

    def _command_items(self, worktree, enabled, selection):
        """Build the worktree submenu entries (COMMANDS, display order)."""
        single_file = None
        if len(selection) == 1 and not selection[0][1]:
            single_file = selection[0][0]
        items = []
        for command, label in COMMANDS:
            sensitive = enabled
            extra = ()
            if command == "rename":
                if single_file is None:
                    # Rename acts on one file (5.1): without a single-file
                    # selection the entry stays visible but disabled.
                    sensitive = False
                else:
                    extra = ("--from", _repo_relative(worktree, single_file)
                             or single_file)
            elif command == "ignore" and single_file is not None:
                extra = ("--pattern", _repo_relative(worktree, single_file)
                         or single_file)
            item = FM.MenuItem(
                name="TortoiseGit::" + command,
                label=_translate(label, worktree),
                tip=self._tip(command, enabled),
                icon=ICON_NAME,
            )
            if not sensitive:
                item.set_property("sensitive", False)
            item.connect("activate", self._on_activate, command, worktree,
                         extra)
            items.append(item)
        return items

    # -- callbacks -------------------------------------------------------

    def _on_activate(self, menu_item, command, path, extra):
        # The GUI app is responsible for everything from here on
        # (PORTING.md section 5, prefill flags ROADMAP-PHASE2.md 5.1).
        # Menu callbacks must not raise.
        launch(command, path, extra)

    @staticmethod
    def _tip(command, enabled):
        action = _TIPS.get(command, "Run tortoisegit " + command)
        if not enabled:
            action += " (disabled: tortoisegit not found on PATH)"
        return action


# ---------------------------------------------------------------------------
# Info provider (overlay emblems)
# ---------------------------------------------------------------------------

def _operation_complete():
    """Nautilus.OperationResult.COMPLETE where the binding defines it."""
    result_type = getattr(FM, "OperationResult", None)
    if result_type is None:
        return None
    return result_type.COMPLETE


def _parse_update_args(args):
    """Split update_file_info arguments into (files, update_complete).

    The InfoProvider vfunc shape differs across the supported bindings:
    Nautilus 4.0 (Debian 13, python3-nautilus 4.0.1) passes
    ``(file_info, update_complete_closure)`` and expects an
    ``(OperationResult, handle)`` tuple; other Nautilus 4.x builds pass a
    list of files; Nautilus 3.x / Nemo pass a single file and expect a bare
    OperationResult.  Nautilus file objects are recognized duck-typed (the
    test suite substitutes fakes), the GClosure is whatever is neither a
    list nor a file.
    """
    files = []
    closure = None
    for arg in args:
        if isinstance(arg, (list, tuple)):
            files.extend(arg)
        elif hasattr(arg, "get_uri"):
            files.append(arg)
        else:
            closure = arg
    return files, closure


class TortoiseGitInfoProvider(GObject.GObject, FM.InfoProvider):
    """Provides per-file emblems (the TortoiseShell overlay equivalent).

    Implements the binding B3 overlay flow: per-file emblem queries via the
    ``tgitcache`` status CLI only; absent CLI or unregistered worktrees mean
    no emblems and no errors.
    """

    def __init__(self):
        super().__init__()

    # -- Nautilus.InfoProvider API ---------------------------------------

    def update_file_info(self, *args):
        files, closure = _parse_update_args(args)
        self._apply_emblems(files)
        if closure is not None:
            # Nautilus 4.0 vfunc: returns (OperationResult, handle)
            return (_operation_complete(), None)
        return _operation_complete()

    def update_file_info_full(self, *args):
        # Older bindings may dispatch the *_full variant (provider first).
        files, _closure = _parse_update_args(args)
        self._apply_emblems(files)
        return _operation_complete()

    def cancel_update(self, handle=None):
        # Updates always complete synchronously; there is nothing to cancel.
        return None

    # -- emblem application ----------------------------------------------

    def _apply_emblems(self, files):
        try:
            _update_emblems(files)
        except Exception as exc:  # never propagate into the file manager
            print("tortoisegit_nautilus: emblem update failed: %s" % exc,
                  file=sys.stderr)
