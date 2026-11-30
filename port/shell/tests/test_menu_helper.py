"""Functional tests for the shared launcher helper tortoisegit-menu.sh.

The helper is the single point that implements "resolve worktree, launch the
app" for the Dolphin/Konqueror servicemenus (and any other launcher).  These
tests exercise it end to end against real git repositories and a fake
``tortoisegit`` binary, via /bin/sh (POSIX) to catch bashisms.
"""

from __future__ import annotations

import os
import subprocess

import pytest

from conftest import MENU_HELPER


def run_helper(*args, cwd=None, extra_path=None):
    env = dict(os.environ)
    if extra_path is not None:
        env["PATH"] = extra_path
    return subprocess.run(
        ["/bin/sh", MENU_HELPER] + [str(a) for a in args],
        cwd=str(cwd) if cwd else None,
        env=env, capture_output=True, text=True, timeout=60)


class TestHappyPath:
    def test_commit_in_worktree(self, git_repo, fake_app):
        result = run_helper("commit", git_repo)
        assert result.returncode == 0, result.stderr
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "commit", "--path", str(git_repo)]

    def test_all_five_commands(self, git_repo, fake_app):
        for command in ("about", "commit", "log", "sync", "settings"):
            result = run_helper(command, git_repo)
            assert result.returncode == 0, result.stderr
        argvs = fake_app.wait_for(5)
        # Launches are detached; compare order-independent.
        assert {argv[1] for argv in argvs} == \
            {"about", "commit", "log", "sync", "settings"}
        for argv in argvs:
            assert argv[0] == "--command"
            assert argv[2:4] == ["--path", str(git_repo)]

    def test_file_path_resolved_to_worktree(self, git_repo, fake_app):
        result = run_helper("log", git_repo / "hello.txt")
        assert result.returncode == 0, result.stderr
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "log", "--path", str(git_repo)]

    def test_subdirectory_resolved_to_worktree(self, git_repo, fake_app):
        sub = git_repo / "sub"
        sub.mkdir()
        result = run_helper("sync", sub)
        assert result.returncode == 0, result.stderr
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "sync", "--path", str(git_repo)]

    def test_default_path_is_cwd(self, git_repo, fake_app):
        result = run_helper("about", cwd=git_repo)
        assert result.returncode == 0, result.stderr
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "about", "--path", str(git_repo)]

    def test_relative_path(self, git_repo, fake_app, tmp_path):
        result = run_helper("commit", "repo", cwd=tmp_path)
        assert result.returncode == 0, result.stderr
        argv = fake_app.wait_for(1)[0]
        assert argv == ["--command", "commit", "--path", str(git_repo)]

    def test_duplicate_worktrees_launch_once(self, git_repo, fake_app):
        result = run_helper("commit", git_repo, git_repo / "sub",
                            git_repo / "hello.txt")
        assert result.returncode == 0, result.stderr
        argvs = fake_app.wait_for(1)
        assert len(argvs) == 1, argvs
        assert argvs[0] == ["--command", "commit", "--path", str(git_repo)]

    def test_two_worktrees_launch_twice(self, tmp_path, fake_app):
        repos = []
        for name in ("one", "two"):
            repo = tmp_path / name
            repo.mkdir()
            subprocess.run(["git", "-C", str(repo), "-c",
                            "user.email=t@e.com", "-c", "user.name=t",
                            "init", "-q"], check=True)
            repos.append(repo)
        result = run_helper("commit", *repos)
        assert result.returncode == 0, result.stderr
        argvs = fake_app.wait_for(2)
        assert len(argvs) == 2
        paths = {argv[3] for argv in argvs}
        assert paths == {str(r.resolve()) for r in repos}


class TestDegradation:
    def test_not_a_worktree(self, tmp_path, fake_app):
        plain = tmp_path / "plain"
        plain.mkdir()
        result = run_helper("commit", plain)
        assert result.returncode == 1
        assert "not inside a git worktree" in result.stderr
        assert fake_app.invocations() == []

    def test_app_missing(self, git_repo):
        import shutil
        git_dir = os.path.dirname(shutil.which("git"))
        result = run_helper("commit", git_repo, extra_path=git_dir)
        assert result.returncode == 1
        assert "not installed or not on PATH" in (result.stderr + result.stdout)

    def test_missing_path_skipped(self, tmp_path, fake_app):
        missing = tmp_path / "no-such-dir"
        result = run_helper("commit", missing)
        assert result.returncode == 1
        assert "skipping missing path" in result.stderr

    def test_no_worktree_in_selection(self, tmp_path, fake_app):
        plain = tmp_path / "also-plain"
        plain.mkdir()
        result = run_helper("sync", plain)
        assert result.returncode == 1


class TestUsage:
    def test_no_arguments(self):
        result = run_helper()
        assert result.returncode == 2
        assert "Usage" in result.stderr

    def test_unknown_command(self, git_repo):
        result = run_helper("frobnicate", git_repo)
        assert result.returncode == 2
        assert "unknown command" in result.stderr

    def test_help(self):
        result = run_helper("--help")
        assert result.returncode == 0
        assert "Usage" in result.stdout
        for command in ("about", "commit", "log", "sync", "settings"):
            assert command in result.stdout

    def test_version(self):
        result = run_helper("--version")
        assert result.returncode == 0
        assert "tortoisegit-menu.sh" in result.stdout
