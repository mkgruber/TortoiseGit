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

# The five Phase 1 commands in display order (PORTING.md section 5).
EXPECTED_COMMANDS = ["about", "commit", "log", "sync", "settings"]
EXPECTED_LABELS = ["About", "Commit...", "Show Log...", "Sync...", "Settings..."]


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


class FakeGObjectBase:
    """Stand-in for GObject.GObject."""


class FakeFileInfo:
    """Duck-typed stand-in for Nautilus.FileInfo backed by a URI."""

    def __init__(self, uri, is_directory=True, is_gone=False):
        self._uri = uri
        self._is_directory = is_directory
        self._is_gone = is_gone

    def get_uri(self):
        return self._uri

    def get_uri_scheme(self):
        return urllib.parse.urlparse(self._uri).scheme

    def is_directory(self):
        return self._is_directory

    def is_gone(self):
        return self._is_gone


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

@pytest.fixture
def extension(monkeypatch):
    """The extension module imported against the stubbed Nautilus binding."""
    return load_extension(monkeypatch)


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
