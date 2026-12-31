"""Shared fixtures for the port/shell test suite.

The tests run headless: the real ``gi``/``Nautilus`` bindings are NOT
required.  Instead, a fake ``gi`` module with a fake ``Nautilus`` namespace is
injected into ``sys.modules`` before the extension module is imported, so the
suite works in plain CI containers (TASK.md deliverable 6).  A separate smoke
test (``test_real_gi_smoke.py``) exercises the real Nautilus 4.0 bindings when
they are available (WSL Debian 13).
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import time
import types
import urllib.parse
from types import SimpleNamespace

import pytest

TESTS_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(TESTS_DIR)))
PORT_SHELL = os.path.join(REPO_ROOT, "port", "shell")
EXTENSION_PATH = os.path.join(PORT_SHELL, "nautilus", "tortoisegit_nautilus.py")
MENU_HELPER = os.path.join(PORT_SHELL, "bin", "tortoisegit-menu.sh")
SERVICEMENU = os.path.join(PORT_SHELL, "servicemenus",
                            "org.tortoisegit.servicemenu.desktop")
PACKAGING = os.path.join(REPO_ROOT, "port", "packaging")
#: Source dir of the tgit-* emblem icons (installed by install.sh).
EMBLEM_ICON_DIR = os.path.join(PORT_SHELL, "icons", "hicolor", "scalable",
                               "emblems")

# The seventeen worktree commands of the submenu in display order, plus
# Clone which is offered on the background of non-worktree directories.
EXPECTED_COMMANDS = [
    "commit", "log", "revisiongraph", "sync", "switch", "merge", "rebase",
    "revert", "cleanup", "resolve", "tag", "stash", "rename", "ignore",
    "export", "settings", "about",
]
EXPECTED_LABELS = [
    "Commit...", "Show Log...", "Revision Graph...", "Sync...",
    "Switch/Checkout...", "Merge...", "Rebase...", "Revert...", "Cleanup",
    "Resolve...", "Tag...", "Stash...", "Rename...", "Ignore...", "Export...",
    "Settings...", "About",
]
EXPECTED_CLONE_COMMAND = "clone"
EXPECTED_CLONE_LABEL = "Clone..."


# --------------------------------------------------------------------------
# Fake Nautilus binding (stubbed gi)
# --------------------------------------------------------------------------

class FakeMenuItem:
    """Stand-in for Nautilus.MenuItem (records instead of rendering)."""

    def __init__(self, name="", label="", tip="", icon="", **kwargs):
        if kwargs:
            raise TypeError("unexpected MenuItem kwargs: %r" % sorted(kwargs))
        self.name = name
        self.label = label
        self.tip = tip
        self.icon = icon
        self.sensitive = True
        self.submenu = None
        self.handlers = []

    def connect(self, signal, callback, *user_args):
        if signal != "activate":
            raise ValueError("unexpected signal: %s" % signal)
        self.handlers.append((callback, user_args))
        return len(self.handlers)

    def set_submenu(self, menu):
        self.submenu = menu

    def set_property(self, name, value):
        if name == "sensitive":
            self.sensitive = bool(value)
        else:  # pragma: no cover - only 'sensitive' is used by the extension
            raise AttributeError("no property %r" % name)

    def get_property(self, name):
        if name == "sensitive":
            return self.sensitive
        if name in ("name", "label", "tip", "icon"):
            return getattr(self, name)
        raise AttributeError("no property %r" % name)

    def activate(self):
        """Simulate the user clicking the item."""
        for callback, user_args in list(self.handlers):
            callback(self, *user_args)


class FakeMenu:
    """Stand-in for Nautilus.Menu."""

    def __init__(self):
        self.items = []

    def append_item(self, item):
        self.items.append(item)

    def get_items(self):
        return list(self.items)


class FakeMenuProvider:
    """Stand-in for the Nautilus.MenuProvider interface."""


class FakeInfoProvider:
    """Stand-in for the Nautilus.InfoProvider interface."""


class FakeGObjectBase:
    """Stand-in for GObject.GObject."""


class FakeFileInfo:
    """Duck-typed stand-in for Nautilus.FileInfo backed by a URI."""

    def __init__(self, uri, is_directory=True, is_gone=False):
        self._uri = uri
        self._is_directory = is_directory
        self._is_gone = is_gone
        self.emblems = []

    def get_uri(self):
        return self._uri

    def get_uri_scheme(self):
        return urllib.parse.urlparse(self._uri).scheme

    def is_directory(self):
        return self._is_directory

    def is_gone(self):
        return self._is_gone

    def add_emblem(self, emblem_name):
        """Record an emblem like Nautilus.FileInfo.add_emblem."""
        self.emblems.append(emblem_name)


def make_file_info(path, is_directory=None, is_gone=False):
    """Build a FakeFileInfo for a local path."""
    path = os.path.abspath(str(path))
    if is_directory is None:
        is_directory = os.path.isdir(path)
    return FakeFileInfo("file://" + urllib.parse.quote(path),
                        is_directory=is_directory, is_gone=is_gone)


def install_stub_gi(monkeypatch):
    """Inject a fake gi/Nautilus into sys.modules.

    The require_version calls made during module import are recorded in the
    module-level REQUIRE_CALLS list (cleared on each call).
    """
    del REQUIRE_CALLS[:]

    gi = types.ModuleType("gi")

    def require_version(namespace, version):
        REQUIRE_CALLS.append((namespace, version))

    gi.require_version = require_version

    repository = types.ModuleType("gi.repository")
    nautilus = types.ModuleType("gi.repository.Nautilus")
    nautilus.MenuItem = FakeMenuItem
    nautilus.Menu = FakeMenu
    nautilus.MenuProvider = FakeMenuProvider
    nautilus.InfoProvider = FakeInfoProvider
    gobject = types.ModuleType("gi.repository.GObject")
    gobject.GObject = FakeGObjectBase
    repository.Nautilus = nautilus
    repository.GObject = gobject
    gi.repository = repository

    monkeypatch.setitem(sys.modules, "gi", gi)
    monkeypatch.setitem(sys.modules, "gi.repository", repository)
    return SimpleNamespace(require_calls=REQUIRE_CALLS)


#: require_version calls recorded by the most recent stub installation.
REQUIRE_CALLS = []


_MODULE_COUNTER = [0]


def load_extension(monkeypatch):
    """Import the extension module fresh (with the stub gi installed).

    Each call loads a new module object, so per-module state (the worktree
    cache) is isolated between tests.
    """
    import importlib.util

    install_stub_gi(monkeypatch)
    _MODULE_COUNTER[0] += 1
    name = "tortoisegit_nautilus_under_test_%d" % _MODULE_COUNTER[0]
    spec = importlib.util.spec_from_file_location(name, EXTENSION_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# --------------------------------------------------------------------------
# Fixtures
# --------------------------------------------------------------------------

@pytest.fixture(autouse=True)
def hermetic_shell_i18n(monkeypatch, tmp_path):
    monkeypatch.setenv("TORTOISEGIT_SHELL_I18N_DIR",
                       str(tmp_path / "missing-shell-i18n"))


@pytest.fixture
def extension(monkeypatch):
    """The extension module imported against the stubbed Nautilus binding.

    Hermetic by default: the module's cache binary name is redirected to a
    sentinel that is never on PATH, so overlay/menu tests cannot spawn a
    real ``tgitcache`` that happens to be installed on the test machine.
    Overlay tests install the ``fake_tgitcache`` stub and re-enable the
    real name (see test_overlays.py).
    """
    module = load_extension(monkeypatch)
    monkeypatch.setattr(module, "TGITCACHE_BINARY",
                        "tgitcache-hermetic-suite-sentinel")
    return module


@pytest.fixture
def git_repo(tmp_path):
    """A real git worktree with one tracked file, on the local filesystem."""
    repo = tmp_path / "repo"
    repo.mkdir()
    (repo / "hello.txt").write_text("hello\n")

    def run_git(*args):
        subprocess.run(
            ["git", "-C", str(repo), "-c", "user.email=tgit@example.com",
             "-c", "user.name=TortoiseGit Tests"] + list(args),
            check=True, capture_output=True, text=True)

    run_git("init", "-q")
    run_git("add", "hello.txt")
    run_git("commit", "-q", "-m", "initial")
    return repo.resolve()


@pytest.fixture
def fake_app(tmp_path, monkeypatch):
    """A fake ``tortoisegit`` binary on PATH that records its argv."""
    bindir = tmp_path / "fake-bin"
    bindir.mkdir()
    args_file = tmp_path / "tortoisegit-args.log"
    script = bindir / "tortoisegit"
    # NOTE: the printf formats below are shell, not Python: build the stub
    # by plain concatenation so no %-interpolation is involved.  A single
    # printf records argv and separator atomically enough that concurrent
    # invocations cannot interleave.
    args_path = str(args_file)
    script.write_text(
        "#!/bin/sh\n"
        "printf '%s\\n' \"$@\" '@@@EOC@@@' >> '" + args_path + "'\n")
    script.chmod(0o755)
    monkeypatch.setenv("PATH",
                       str(bindir) + os.pathsep + os.environ.get("PATH", ""))

    def invocations(timeout=5.0):
        """List of recorded argv lists; waits until at least one exists."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            if args_file.exists():
                text = args_file.read_text()
                if text.strip():
                    break
            time.sleep(0.05)
        if not args_file.exists():
            return []
        blocks = [b for b in args_file.read_text().split("@@@EOC@@@\n")
                  if b.strip()]
        return [b.strip("\n").split("\n") for b in blocks]

    def wait_for(count, timeout=5.0):
        deadline = time.time() + timeout
        result = []
        while time.time() < deadline:
            result = invocations(timeout=0)
            if len(result) >= count:
                return result
            time.sleep(0.05)
        return result

    return SimpleNamespace(path=script, invocations=invocations,
                           wait_for=wait_for)


@pytest.fixture
def app_missing(monkeypatch):
    """PATH containing the real git but no tortoisegit binary."""
    git = shutil.which("git")
    assert git, "git must be available for these tests"
    monkeypatch.setenv("PATH", os.path.dirname(git))
    assert shutil.which("tortoisegit") is None


def _read_log_lines(path):
    if not path.exists():
        return []
    return [line for line in path.read_text().split("\n") if line]


@pytest.fixture
def fake_tgitcache(tmp_path, monkeypatch):
    """A fake ``tgitcache`` binary on PATH implementing the section 5.2 query
    contract (ROADMAP-PHASE2.md):

    * ``register <path>``   -> recorded, exit 0 (idempotent server side)
    * ``status <path>``     -> recorded; prints the JSON array from the
      status file when the worktree is "registered" (the file exists),
      exit 1 otherwise ("not a worktree / unregistered")
    * anything else         -> exit 2 (usage)

    The register spawn from the extension is fire-and-forget, so the fixture
    exposes polling accessors like ``fake_app``.
    """
    bindir = tmp_path / "fake-tgitcache-bin"
    bindir.mkdir()
    logdir = tmp_path / "tgitcache-logs"
    logdir.mkdir()
    register_log = logdir / "register.log"
    status_log = logdir / "status.log"
    status_file = logdir / "status.json"
    stub = bindir / "tgitcache"
    # NOTE: built by plain concatenation (no %-interpolation): the shell
    # script below is data, not a format string.  Paths are single-quoted.
    stub.write_text(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "  register)\n"
        "    shift\n"
        "    printf '%s\\n' \"$*\" >> '" + str(register_log) + "'\n"
        "    exit 0\n"
        "    ;;\n"
        "  status)\n"
        "    shift\n"
        "    printf '%s\\n' \"$*\" >> '" + str(status_log) + "'\n"
        "    if [ -f '" + str(status_file) + "' ]; then\n"
        "      cat '" + str(status_file) + "'\n"
        "      exit 0\n"
        "    fi\n"
        "    exit 1\n"
        "    ;;\n"
        "  *)\n"
        "    exit 2\n"
        "    ;;\n"
        "esac\n")
    stub.chmod(0o755)
    monkeypatch.setenv("PATH",
                       str(bindir) + os.pathsep + os.environ.get("PATH", ""))

    def set_status(json_text):
        """Make `status` answer with *json_text* (worktree registered)."""
        status_file.write_text(json_text)

    def make_unregistered():
        """Make `status` exit 1 (not a worktree / unregistered)."""
        if status_file.exists():
            status_file.unlink()

    def registered_paths(timeout=5.0):
        deadline = time.time() + timeout
        lines = _read_log_lines(register_log)
        while time.time() < deadline and not lines:
            time.sleep(0.05)
            lines = _read_log_lines(register_log)
        return lines

    def wait_for_register(count=1, timeout=5.0):
        """Poll until *count* register calls were recorded."""
        deadline = time.time() + timeout
        lines = _read_log_lines(register_log)
        while time.time() < deadline and len(lines) < count:
            time.sleep(0.05)
            lines = _read_log_lines(register_log)
        return lines

    def status_queries():
        return _read_log_lines(status_log)

    return SimpleNamespace(
        path=stub,
        status_file=status_file,
        set_status=set_status,
        make_unregistered=make_unregistered,
        registered_paths=registered_paths,
        wait_for_register=wait_for_register,
        status_queries=status_queries,
    )
