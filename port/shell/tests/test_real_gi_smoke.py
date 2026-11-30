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
def real_extension():
    return load_real_extension()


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
        items = provider.get_file_items([make_file_info(git_repo)])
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

    def test_activate_fires_real_signal_and_launches_app(
            self, real_extension, git_repo, fake_app):
        provider = real_extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items([make_file_info(git_repo)])[0]
        commit_item = parent.get_property("menu").get_items()[1]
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

    def test_no_menu_outside_worktree(self, real_extension, tmp_path, fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = real_extension.TortoiseGitMenuProvider()
        assert provider.get_file_items([make_file_info(plain)]) == []
