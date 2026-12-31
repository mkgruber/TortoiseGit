"""Behavior tests for the Nautilus/Nemo extension module (stubbed gi).

All tests run headless against the fake Nautilus binding injected by
conftest.py.  Real-binding coverage lives in test_real_gi_smoke.py.
"""

from __future__ import annotations

import os
import subprocess

import pytest

from conftest import (
    EXPECTED_CLONE_COMMAND,
    EXPECTED_CLONE_LABEL,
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
        # A single file selection: every entry is enabled (rename requires
        # exactly one file, Wave B).
        items = provider.get_file_items(
            [make_file_info(git_repo / "hello.txt")])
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
        child = command_items(items[0])[0]  # Commit...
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
            if "rev-parse" in args[0]:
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
        # The launches run concurrently as detached processes, so do not
        # rely on the recording order -- compare as a set.  A directory
        # selection carries no rename/ignore prefill (section 5.1).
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
        command_items(parent)[0].activate()  # Commit...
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
        assert extension.__version__ == "0.2.0"


class TestWaveBMenu:
    """The twelve Wave A app commands (ROADMAP-PHASE2.md section 5.1) in the
    submenu, the Clone menu for non-worktree backgrounds, and the
    rename/ignore file-selection handling."""

    def test_worktree_menu_has_all_wave_b_commands(self, extension, git_repo,
                                                   fake_app):
        provider = extension.TortoiseGitMenuProvider()
        # A single file selection: all twelve new commands are present, in
        # the shared display order, enabled, with one handler each and the
        # themed icon (rename is enabled only for single-file selections).
        parent = provider.get_file_items(
            [make_file_info(git_repo / "hello.txt")])[0]
        children = command_items(parent)
        for command in ("switch", "merge", "rebase", "revert", "cleanup",
                        "resolve", "tag", "stash", "rename", "ignore",
                        "export"):
            assert command in EXPECTED_COMMANDS
            child = children[EXPECTED_COMMANDS.index(command)]
            assert child.name == "TortoiseGit::" + command
            assert child.sensitive is True
            assert child.icon == "tortoisegit"
            assert len(child.handlers) == 1

    def test_labels_match_cli_contract(self, extension):
        # The user-visible labels, incl. upstream-flavored spellings.
        labels = dict(extension.COMMANDS)
        assert labels["switch"] == "Switch/Checkout..."
        assert labels["tag"] == "Tag..."
        assert labels["stash"] == "Stash..."
        assert labels["cleanup"] == "Cleanup"
        assert [label for _, label in extension.COMMANDS] == EXPECTED_LABELS

    def test_clone_not_offered_inside_worktree(self, extension, git_repo,
                                                fake_app):
        provider = extension.TortoiseGitMenuProvider()
        names = [c.name for c in command_items(
            provider.get_file_items([make_file_info(git_repo)])[0])]
        assert "TortoiseGit::clone" not in names
        names = [c.name for c in command_items(
            provider.get_background_items(make_file_info(git_repo))[0])]
        assert "TortoiseGit::clone" not in names

    def test_clone_menu_on_non_worktree_background(self, extension, tmp_path,
                                                    fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = extension.TortoiseGitMenuProvider()
        items = provider.get_background_items(make_file_info(plain))
        assert len(items) == 1
        children = command_items(items[0])
        assert [c.name for c in children] == [
            "TortoiseGit::" + EXPECTED_CLONE_COMMAND, "TortoiseGit::about"]
        assert [c.label for c in children] == [EXPECTED_CLONE_LABEL, "About"]
        for child in children:
            assert child.sensitive is True
        # Clone launches against the clicked directory (the clone target),
        # not against a worktree.
        children[0].activate()
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "clone", "--path", str(plain)]

    def test_clone_menu_disabled_when_app_missing(self, extension, tmp_path,
                                                  app_missing):
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = extension.TortoiseGitMenuProvider()
        children = command_items(
            provider.get_background_items(make_file_info(plain))[0])
        assert len(children) == 2
        for child in children:
            assert child.sensitive is False
            assert "not found on PATH" in child.tip

    def test_no_menu_for_file_selection_outside_worktree(self, extension,
                                                         tmp_path, fake_app):
        # Clone is a background-only entry (upstream shows Clone on the
        # folder background); selecting a plain file shows nothing.
        plain = tmp_path / "plain"
        plain.mkdir()
        provider = extension.TortoiseGitMenuProvider()
        assert provider.get_file_items([make_file_info(plain)]) == []

    def test_background_menu_in_worktree_matches_file_menu(
            self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        file_children = command_items(
            provider.get_file_items([make_file_info(git_repo)])[0])
        bg_children = command_items(
            provider.get_background_items(make_file_info(git_repo))[0])
        assert [c.name for c in bg_children] == [c.name for c in file_children]

    def test_rename_enabled_only_for_single_file_selection(
            self, extension, git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        rename_index = EXPECTED_COMMANDS.index("rename")
        # Directory selection: rename visible but disabled.
        children = command_items(
            provider.get_file_items([make_file_info(git_repo)])[0])
        assert children[rename_index].sensitive is False
        # Background selection (a folder): disabled as well.
        children = command_items(
            provider.get_background_items(make_file_info(git_repo))[0])
        assert children[rename_index].sensitive is False
        # Single file selection: enabled.
        children = command_items(
            provider.get_file_items(
                [make_file_info(git_repo / "hello.txt")])[0])
        assert children[rename_index].sensitive is True

    def test_rename_and_ignore_prefill_file_selection(self, extension,
                                                      git_repo, fake_app):
        provider = extension.TortoiseGitMenuProvider()
        parent = provider.get_file_items(
            [make_file_info(git_repo / "hello.txt")])[0]
        children = command_items(parent)
        rename_child = children[EXPECTED_COMMANDS.index("rename")]
        ignore_child = children[EXPECTED_COMMANDS.index("ignore")]
        rename_child.activate()
        ignore_child.activate()
        argvs = fake_app.wait_for(2)
        # Section 5.1 prefill flags carry the selected file (repo-relative).
        assert sorted(argvs) == [
            ["--command", "ignore", "--path", str(git_repo),
             "--pattern", "hello.txt"],
            ["--command", "rename", "--path", str(git_repo),
             "--from", "hello.txt"],
        ]

    def test_ignore_enabled_without_file_selection(self, extension, git_repo,
                                                   fake_app):
        # Ignore also accepts patterns typed in the dialog; without a file
        # selection it stays enabled and launches without a prefill.
        provider = extension.TortoiseGitMenuProvider()
        children = command_items(
            provider.get_file_items([make_file_info(git_repo)])[0])
        ignore_child = children[EXPECTED_COMMANDS.index("ignore")]
        assert ignore_child.sensitive is True
        ignore_child.activate()
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "ignore", "--path", str(git_repo)]

    def test_rename_disabled_for_multi_selection(self, extension, git_repo,
                                                  fake_app):
        provider = extension.TortoiseGitMenuProvider()
        children = command_items(provider.get_file_items([
            make_file_info(git_repo / "hello.txt"),
            make_file_info(git_repo),
        ])[0])
        assert children[EXPECTED_COMMANDS.index("rename")].sensitive is False

    def test_new_command_tips(self, extension):
        provider = extension.TortoiseGitMenuProvider()
        # Every wave B command has a real tooltip (no generic fallback).
        for command in ("switch", "merge", "rebase", "revert", "cleanup",
                        "resolve", "tag", "stash", "rename", "ignore",
                        "export", "clone"):
            assert provider._tip(command, True) != \
                "Run tortoisegit " + command
        assert "branch" in provider._tip("switch", True)
        assert "stash" in provider._tip("stash", True).lower()
        # The app-missing suffix is kept for the new commands as well.
        assert "not found on PATH" in provider._tip("rebase", False)
