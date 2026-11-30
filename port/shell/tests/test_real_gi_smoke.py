"""Smoke test against the REAL Nautilus 4.0 bindings.

Everything else in this suite runs against stubbed gi/Nautilus (headless CI).
This module goes further: it loads the extension with the real
``gi.require_version("Nautilus", "4.0")`` bindings (as shipped by
python3-nautilus on Debian 13 and verified importable in the WSL test
environment, TESTENV.md section 2), registers the provider class as a real
GObject implementing the Nautilus.MenuProvider interface, builds real
Nautilus.MenuItem/Menu objects and fires the real "activate" signal.

Skipped automatically where the typelib is not installed (GitHub Actions
ubuntu-latest does not install gir1.2-nautilus-4.0 on purpose: the CI matrix
validates the headless path; WSL validates the real path).
"""

from __future__ import annotations

import importlib.util

import pytest

from conftest import (
    EXTENSION_PATH,
    EXPECTED_COMMANDS,
    EXPECTED_LABELS,
    make_file_info,
)


def _typelib_available():
    try:
        import gi
    except ImportError:
        return False
    try:
        gi.require_version("Nautilus", "4.0")
    except Exception:
        return False
    try:
        from gi.repository import Nautilus  # noqa: F401
    except Exception:
        return False
    return True


def load_real_extension():
    spec = importlib.util.spec_from_file_location(
        "tortoisegit_nautilus_real_smoke", EXTENSION_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture
def real_extension(monkeypatch):
    module = load_real_extension()
    # Hermetic: a real tgitcache installed on the test machine must not
    # receive registrations from the smoke tests.
    monkeypatch.setattr(module, "TGITCACHE_BINARY",
                        "tgitcache-hermetic-suite-sentinel")
    return module


@pytest.fixture
def real_overlay_extension(real_extension, monkeypatch, fake_tgitcache):
    """The real-binding module with the fake tgitcache stub enabled."""
    monkeypatch.setattr(real_extension, "TGITCACHE_BINARY", "tgitcache")
    return real_extension


@pytest.mark.skipif(not _typelib_available(),
                    reason="real Nautilus 4.0 typelib not available")
class TestRealBindings:
    def test_provider_registers_as_gobject_interface(self, real_extension):
        from gi.repository import Nautilus
        provider = real_extension.TortoiseGitMenuProvider()
        assert isinstance(provider, Nautilus.MenuProvider)

    def test_menu_with_real_menu_items(self, real_extension, git_repo,
                                       fake_app):
        provider = real_extension.TortoiseGitMenuProvider()
        items = provider.get_file_items(
            [make_file_info(git_repo / "hello.txt")])
        assert len(items) == 1
        parent = items[0]
        assert parent.get_property("label") == "TortoiseGit"
        assert parent.get_property("name") == "TortoiseGit::Menu"
        assert parent.get_property("icon") == "tortoisegit"
        assert parent.get_property("sensitive") is True

        submenu = parent.get_property("menu")
        assert submenu is not None
        children = submenu.get_items()
        assert [c.get_property("name") for c in children] == \
            ["TortoiseGit::" + c for c in EXPECTED_COMMANDS]
        assert [c.get_property("label") for c in children] == EXPECTED_LABELS
        # single-file selection: every entry enabled (rename needs one)

    def test_activate_fires_real_signal_and_launches_app(
            self, real_extension, git_repo, fake_app):
        provider = real_extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items(
            [make_file_info(git_repo / "hello.txt")])[0]
        commit_item = parent.get_property("menu").get_items()[0]
        commit_item.activate()  # emits the real "activate" signal
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "commit", "--path", str(git_repo)]

    def test_real_disabled_state_when_app_missing(self, real_extension,
                                                  git_repo, app_missing):
        provider = real_extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items([make_file_info(git_repo)])[0]
        assert parent.get_property("sensitive") is True
        for child in parent.get_property("menu").get_items():
            assert child.get_property("sensitive") is False

    def test_no_menu_outside_worktree(self, real_extension, tmp_path,
                                      fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = real_extension.TortoiseGitMenuProvider()
        assert provider.get_file_items([make_file_info(plain)]) == []

    def test_real_clone_menu_on_non_worktree_background(self, real_extension,
                                                        tmp_path, fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = real_extension.TortoiseGitMenuProvider()
        items = provider.get_background_items(make_file_info(plain))
        assert len(items) == 1
        children = items[0].get_property("menu").get_items()
        assert [c.get_property("name") for c in children] == \
            ["TortoiseGit::clone", "TortoiseGit::about"]
        children[0].activate()
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "clone", "--path", str(plain)]


@pytest.mark.skipif(not _typelib_available(),
                    reason="real Nautilus 4.0 typelib not available")
class TestRealEmblemBindings:
    """Emblem API surface against the real Nautilus 4.0 bindings."""

    def test_info_provider_registers_as_gobject_interface(self,
                                                          real_extension):
        from gi.repository import Nautilus
        provider = real_extension.TortoiseGitInfoProvider()
        assert isinstance(provider, Nautilus.InfoProvider)

    def test_fileinfo_has_add_emblem(self, real_extension):
        from gi.repository import Nautilus
        assert hasattr(Nautilus.FileInfo, "add_emblem")

    def test_update_file_info_closure_shape_and_emblem(
            self, real_overlay_extension, fake_tgitcache, git_repo):
        # The B3 flow against the real bindings: the menu render registers
        # the toplevel (fire-and-forget), then a real-shaped
        # update_file_info(file, update_complete) call applies the emblem
        # from the cache answer.
        from gi.repository import Nautilus
        menu = real_overlay_extension.TortoiseGitMenuProvider()
        menu.get_file_items([make_file_info(git_repo)])
        assert fake_tgitcache.wait_for_register(1) == [str(git_repo)]
        fake_tgitcache.set_status(
            '[\n  {"path":"hello.txt","x":32,"y":77,'
            '"staged":false,"unmerged":false}\n]\n')
        provider = real_overlay_extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        # python3-nautilus 4.0.1 vfunc: (file, update_complete closure) ->
        # (OperationResult, handle)
        result = provider.update_file_info(file_info, lambda: None)
        assert result == (Nautilus.OperationResult.COMPLETE, None)
        assert file_info.emblems == [real_overlay_extension.EMBLEM_MODIFIED]

    def test_update_file_info_without_cache_degrades(self, real_extension,
                                                     git_repo):
        # No tgitcache on PATH: no emblems, no errors (hermetic sentinel).
        from gi.repository import Nautilus
        provider = real_extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        result = provider.update_file_info(file_info, lambda: None)
        assert result == (Nautilus.OperationResult.COMPLETE, None)
        assert file_info.emblems == []

    def test_update_file_info_cancel_update_noop(self, real_extension):
        # The 4.0 interface has a cancel_update vfunc; ours is a no-op
        # (updates complete synchronously).
        provider = real_extension.TortoiseGitInfoProvider()
        assert provider.cancel_update(None) is None
