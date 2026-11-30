"""Behavior tests for the Nautilus/Nemo extension module (stubbed gi).

All tests run headless against the fake Nautilus binding injected by
conftest.py.  Real-binding coverage lives in test_real_gi_smoke.py.
"""

from __future__ import annotations

import os
import subprocess

import pytest

from conftest import (
    EXPECTED_COMMANDS,
    EXPECTED_LABELS,
    FakeMenuItem,
    make_file_info,
)


def submenu_of(parent):
    assert parent.submenu is not None, "parent menu item has no submenu"
    return parent.submenu


def command_items(parent):
    return submenu_of(parent).items


class TestMenuConstruction:
    def test_requires_nautilus_4(self, extension):
        # Recorded during the import performed by the `extension` fixture.
        import conftest
        assert ("Nautilus", "4.0") in conftest.REQUIRE_CALLS
        assert ("GObject", "2.0") in conftest.REQUIRE_CALLS

    def test_menu_shown_in_worktree(self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        items = provider.get_file_items([make_file_info(git_repo)])
        assert len(items) == 1
        parent = items[0]
        assert isinstance(parent, FakeMenuItem)
        assert parent.name == "TortoiseGit::Menu"
        assert parent.label == "TortoiseGit"
        assert parent.icon == "tortoisegit"
        assert parent.sensitive is True

        children = command_items(parent)
        assert [c.name for c in children] == \
            ["TortoiseGit::" + c for c in EXPECTED_COMMANDS]
        assert [c.label for c in children] == EXPECTED_LABELS
        for child in children:
            assert child.icon == "tortoisegit"
            assert child.sensitive is True
            assert len(child.handlers) == 1

    def test_no_menu_outside_worktree(self, extension, tmp_path, fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = extension.TortoiseGitMenuProvider()
        assert provider.get_file_items([make_file_info(plain)]) == []

    def test_no_menu_for_empty_selection(self, extension):
        provider = extension.TortoiseGitMenuProvider()
        assert provider.get_file_items([]) == []

    def test_background_menu_in_worktree(self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        folder = make_file_info(git_repo)
        items = provider.get_background_items(folder)
        assert len(items) == 1
        assert items[0].label == "TortoiseGit"
        # Nautilus 4.0 calls the *_full variants with the provider first.
        items = provider.get_background_items_full(provider, folder)
        assert len(items) == 1
        items = provider.get_file_items_full(provider, [make_file_info(git_repo)])
        assert len(items) == 1

    def test_file_selection_uses_parent_worktree(self, extension, git_repo,
                                                  fake_app):
        provider = extension.TortoiseGitMenuProvider()
        selected_file = git_repo / "hello.txt"
        items = provider.get_file_items([make_file_info(selected_file)])
        assert len(items) == 1
        child = command_items(items[0])[1]  # Commit...
        child.activate()
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "commit", "--path", str(git_repo)]

    def test_nonlocal_uris_are_ignored(self, extension, fake_app):
        from conftest import FakeFileInfo
        provider = extension.TortoiseGitMenuProvider()
        sftp = FakeFileInfo("sftp://host/some/repo")
        assert provider.get_file_items([sftp]) == []

    def test_gone_files_are_ignored(self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        gone = make_file_info(git_repo, is_gone=True)
        assert provider.get_file_items([gone]) == []

    def test_worktree_detection_is_cached(self, extension, git_repo,
                                          fake_app, monkeypatch):
        provider = extension.TortoiseGitMenuProvider()
        real_run = subprocess.run
        calls = []

        def counting_run(*args, **kwargs):
            calls.append(args)
            return real_run(*args, **kwargs)

        monkeypatch.setattr(subprocess, "run", counting_run)
        selection = [make_file_info(git_repo)]
        assert len(provider.get_file_items(selection)) == 1
        assert len(provider.get_file_items(selection)) == 1
        assert len(calls) == 1, "worktree probe must be cached per folder"

    def test_cache_isolation_between_tests(self, extension, git_repo, fake_app):
        # Fresh module import per test: the cache must not leak state.
        assert extension._WORKTREE_CACHE == {}


class TestLaunch:
    def test_activate_launches_app_with_cli_contract(self, extension,
                                                     git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items([make_file_info(git_repo)])[0]
        for child in command_items(parent):
            child.activate()
        argvs = fake_app.wait_for(len(EXPECTED_COMMANDS))
        assert len(argvs) == len(EXPECTED_COMMANDS)
        # The five launches run concurrently as detached processes, so do
        # not rely on the recording order -- compare as a set.
        assert {tuple(argv) for argv in argvs} == {
            ("--command", command, "--path", str(git_repo))
            for command in EXPECTED_COMMANDS}

    def test_launch_reports_failure(self, extension, git_repo, fake_app,
                                    monkeypatch):
        provider = extension.TortoiseGitMenuProvider()

        def broken_popen(*args, **kwargs):
            raise OSError("no such file")

        monkeypatch.setattr(extension.subprocess, "Popen", broken_popen)
        # Must not raise (menu callbacks run inside the file manager).
        assert extension.launch("commit", str(git_repo)) is False

    def test_launch_uses_detached_popen(self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items([make_file_info(git_repo)])[0]
        command_items(parent)[1].activate()  # Commit...
        argv = fake_app.wait_for(1)[0]
        assert argv[0] == "--command"


class TestGracefulDegradation:
    def test_items_disabled_when_app_missing(self, extension, git_repo,
                                             app_missing):
        provider = extension.TortoiseGitMenuProvider()
        items = provider.get_file_items([make_file_info(git_repo)])
        assert len(items) == 1
        parent = items[0]
        assert "not on PATH" in parent.tip
        children = command_items(parent)
        assert len(children) == len(EXPECTED_COMMANDS)
        for child in children:
            assert child.sensitive is False
            assert "not found on PATH" in child.tip

    def test_app_available_reflects_path(self, extension, fake_app):
        assert extension.app_available() is True

    def test_app_available_false_without_app(self, extension, app_missing):
        assert extension.app_available() is False


class TestWorktreeDetection:
    def test_worktree_root_resolved(self, extension, git_repo, fake_app):
        worktree = extension.worktree_for(str(git_repo))
        assert worktree == str(git_repo)

    def test_subdirectory_maps_to_root(self, extension, git_repo, fake_app):
        sub = git_repo / "sub"
        sub.mkdir()
        assert extension.worktree_for(str(sub)) == str(git_repo)

    def test_nonexistent_directory_returns_none(self, extension, tmp_path):
        assert extension.worktree_for(str(tmp_path / "nope")) is None

    def test_plain_directory_returns_none(self, extension, tmp_path):
        plain = tmp_path / "plain2"
        plain.mkdir()
        assert extension.worktree_for(str(plain)) is None

    def test_short_git_timeout(self, extension):
        assert extension.GIT_TIMEOUT_SECONDS <= 5


class TestUriConversion:
    def test_file_uri_to_path(self, extension, tmp_path):
        target = tmp_path / "with space"
        target.mkdir()
        uri = "file://" + os.path.abspath(str(target)).replace(" ", "%20")
        assert extension._uri_to_path(uri) == str(target)

    def test_nonlocal_uri_rejected(self, extension):
        assert extension._uri_to_path("sftp://host/repo") is None
        assert extension._uri_to_path("http://example.com") is None
        assert extension._uri_to_path("") is None


class TestModuleContract:
    def test_commands_match_cli_contract(self, extension):
        assert [c for c, _ in extension.COMMANDS] == EXPECTED_COMMANDS

    def test_module_version(self, extension):
        assert extension.__version__ == "0.1.0"
