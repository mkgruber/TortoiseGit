"""Tests for the Wave B overlay-emblem flow (B3 / ROADMAP-PHASE2.md 5.2).

The binding overlay flow:

* the menu-render path registers the worktree toplevel with the cache
  (``tgitcache register <toplevel>``, idempotent — asserted here with a fake
  tgitcache stub: exactly one register call per worktree);
* per-file emblem queries go through ``tgitcache status <toplevel>``
  (short-lived per-worktree snapshot, bounded: at most one query per batch
  and no watchers of its own);
* absent CLI or unregistered worktree (exit 1): no emblems, no errors.

The emblem mapping covers every status code of the cache contract,
including staged renames and unmerged conflicts.
"""

from __future__ import annotations

import json
import os
import subprocess
import time

import pytest

from conftest import EMBLEM_ICON_DIR, EXTENSION_PATH, make_file_info


def entry(path, x, y, orig=None):
    """Build a cache-contract status entry (x/y as ASCII codes)."""
    item = {"path": path, "x": ord(x), "y": ord(y),
            "staged": x not in " ?!", "unmerged": False}
    if orig:
        item["origPath"] = orig
    return item


def conflict(path, x="U", y="U"):
    return {"path": path, "x": ord(x), "y": ord(y), "staged": True,
            "unmerged": True}


def status_json(entries):
    """Render entries like ``tgitcache status`` does (one object per line)."""
    if not entries:
        return "[]\n"
    lines = "".join("  %s,\n" % json.dumps(e) for e in entries)
    return "[\n" + lines[:-2] + "\n]\n"


@pytest.fixture
def cache_extension(extension, monkeypatch, fake_tgitcache):
    """The extension module with the fake tgitcache stub enabled.

    The ``extension`` fixture neutralizes the cache binary name for
    hermeticity (no real tgitcache on the test machine may receive
    registrations); the overlay tests re-enable the real name against the
    stub binary the ``fake_tgitcache`` fixture put on PATH.
    """
    monkeypatch.setattr(extension, "TGITCACHE_BINARY", "tgitcache")
    return extension


def render_menu(module, path):
    """Render the TortoiseGit menu once (the B3 registration point)."""
    provider = module.TortoiseGitMenuProvider()
    provider.get_file_items([make_file_info(path)])


class TestEmblemMapping:
    """emblem_for_entry / entry_rank: all status codes incl. rename/unmerged."""

    def test_modified(self, extension):
        assert extension.emblem_for_entry(entry("a", " ", "M")) == \
            extension.EMBLEM_MODIFIED
        assert extension.emblem_for_entry(entry("a", "M", " ")) == \
            extension.EMBLEM_MODIFIED

    def test_added_including_renames(self, extension):
        assert extension.emblem_for_entry(entry("a", "A", " ")) == \
            extension.EMBLEM_ADDED
        # staged rename: the new path is a staged add (origPath kept)
        assert extension.emblem_for_entry(
            entry("new.txt", "R", " ", orig="old.txt")) == \
            extension.EMBLEM_ADDED
        assert extension.emblem_for_entry(entry("a", "C", " ")) == \
            extension.EMBLEM_ADDED

    def test_deleted(self, extension):
        assert extension.emblem_for_entry(entry("a", "D", " ")) == \
            extension.EMBLEM_DELETED
        assert extension.emblem_for_entry(entry("a", " ", "D")) == \
            extension.EMBLEM_DELETED

    def test_unmerged_conflicts(self, extension):
        assert extension.emblem_for_entry(conflict("a")) == \
            extension.EMBLEM_CONFLICTED
        # both-added / both-deleted count as conflicts (tgit semantics)
        assert extension.emblem_for_entry(conflict("a", "A", "A")) == \
            extension.EMBLEM_CONFLICTED
        assert extension.emblem_for_entry(conflict("a", "D", "D")) == \
            extension.EMBLEM_CONFLICTED

    def test_untracked(self, extension):
        assert extension.emblem_for_entry(entry("a", "?", "?")) == \
            extension.EMBLEM_UNTRACKED

    def test_ignored_has_no_emblem(self, extension):
        assert extension.emblem_for_entry(entry("a", "!", "!")) is None

    def test_composite_codes_worst_state_wins(self, extension):
        # staged add with unstaged modification: still "added"
        assert extension.emblem_for_entry(entry("a", "A", "M")) == \
            extension.EMBLEM_ADDED
        # staged modification, deleted in the worktree: "deleted"
        assert extension.emblem_for_entry(entry("a", "M", "D")) == \
            extension.EMBLEM_DELETED

    def test_clean(self, extension):
        assert extension.emblem_for_entry(None) == extension.EMBLEM_NORMAL
        assert extension.emblem_for_entry(entry("a", " ", " ")) == \
            extension.EMBLEM_NORMAL

    def test_emblems_use_the_tgit_prefix(self, extension):
        for emblem in extension.EMBLEMS:
            assert emblem.startswith("tgit-"), emblem
        for emblem in (extension.EMBLEM_NORMAL, extension.EMBLEM_MODIFIED,
                       extension.EMBLEM_ADDED, extension.EMBLEM_DELETED,
                       extension.EMBLEM_CONFLICTED,
                       extension.EMBLEM_UNTRACKED,
                       extension.EMBLEM_REPO_ROOT):
            assert emblem in extension.EMBLEMS

    def test_emblem_icons_are_shipped(self):
        for emblem in ("tgit-normal", "tgit-modified", "tgit-added",
                       "tgit-deleted", "tgit-conflicted", "tgit-untracked",
                       "tgit-repo-root"):
            icon = os.path.join(EMBLEM_ICON_DIR, emblem + ".svg")
            assert os.path.isfile(icon), "missing emblem icon: %s" % icon


class TestStatusParsing:
    def test_parse_contract_shaped_answer(self, extension):
        text = status_json([entry("hello.txt", " ", "M"),
                            entry("new.txt", "A", " ")])
        status = extension.parse_status_json(text)
        assert status is not None
        assert status.entry_for("hello.txt")["y"] == ord("M")
        assert status.entry_for("new.txt")["staged"] is True
        assert status.entry_for("clean.txt") is None

    def test_clean_worktree_answer(self, extension):
        status = extension.parse_status_json("[]\n")
        assert status is not None
        assert status.entries == []
        assert status.entry_for("anything") is None

    def test_malformed_answers_degrade_to_none(self, extension):
        assert extension.parse_status_json("not json {") is None
        assert extension.parse_status_json('{"path": "a"}') is None
        # non-dict items are skipped, the rest survives
        status = extension.parse_status_json(
            '["junk", {"path": "a", "x": 32, "y": 77}]')
        assert status is not None
        assert status.entry_for("a") is not None


class TestEmblemForPath:
    def _status(self, extension, entries):
        return extension.parse_status_json(status_json(entries))

    def test_clean_file_is_normal(self, extension, git_repo):
        status = self._status(extension, [])
        assert extension.emblem_for_path(
            str(git_repo / "hello.txt"), str(git_repo), status) == \
            extension.EMBLEM_NORMAL

    def test_modified_file(self, extension, git_repo):
        status = self._status(extension, [entry("hello.txt", " ", "M")])
        assert extension.emblem_for_path(
            str(git_repo / "hello.txt"), str(git_repo), status) == \
            extension.EMBLEM_MODIFIED

    def test_worktree_root_marker(self, extension, git_repo):
        status = self._status(extension, [entry("hello.txt", " ", "M")])
        assert extension.emblem_for_path(
            str(git_repo), str(git_repo), status, is_directory=True) == \
            extension.EMBLEM_REPO_ROOT

    def test_directory_aggregates_worst_child(self, extension, git_repo):
        status = self._status(extension, [
            entry("sub/keep.txt", " ", " "),
            conflict("sub/broken.txt"),
            entry("sub/dirty.txt", " ", "M"),
        ])
        assert extension.emblem_for_path(
            str(git_repo / "sub"), str(git_repo), status, is_directory=True)\
            == extension.EMBLEM_CONFLICTED

    def test_directory_with_untracked_only(self, extension, git_repo):
        status = self._status(extension, [entry("sub/new.txt", "?", "?")])
        assert extension.emblem_for_path(
            str(git_repo / "sub"), str(git_repo), status, is_directory=True)\
            == extension.EMBLEM_UNTRACKED

    def test_empty_directory_is_normal(self, extension, git_repo):
        status = self._status(extension, [])
        assert extension.emblem_for_path(
            str(git_repo / "sub"), str(git_repo), status, is_directory=True)\
            == extension.EMBLEM_NORMAL

    def test_path_outside_worktree(self, extension, git_repo, tmp_path):
        status = self._status(extension, [])
        outside = tmp_path / "elsewhere.txt"
        outside.write_text("x\n")
        assert extension.emblem_for_path(
            str(outside), str(git_repo), status) is None

    def test_unavailable_status_means_no_emblem(self, extension, git_repo):
        assert extension.emblem_for_path(
            str(git_repo / "hello.txt"), str(git_repo), None) is None


class TestRegistrationFlow:
    """B3: the menu-render path registers toplevels, idempotently."""

    def test_register_called_exactly_once_per_worktree(
            self, cache_extension, fake_tgitcache, git_repo):
        provider = cache_extension.TortoiseGitMenuProvider()
        # Several menu renders (file items, background, full variants).
        provider.get_file_items([make_file_info(git_repo)])
        provider.get_file_items([make_file_info(git_repo)])
        provider.get_background_items(make_file_info(git_repo))
        provider.get_file_items_full(
            provider, [make_file_info(git_repo / "hello.txt")])
        # Exactly one `register <toplevel>` per worktree, ever.
        paths = fake_tgitcache.wait_for_register(1)
        time.sleep(0.25)  # any spurious extra spawn would have landed here
        assert fake_tgitcache.registered_paths() == [str(git_repo)]

    def test_each_worktree_registered_once(self, cache_extension,
                                           fake_tgitcache, git_repo,
                                           tmp_path):
        other = tmp_path / "other-repo"
        other.mkdir()
        subprocess.run(["git", "-C", str(other), "init", "-q"], check=True,
                       capture_output=True)
        provider = cache_extension.TortoiseGitMenuProvider()
        provider.get_file_items([make_file_info(git_repo)])
        provider.get_file_items([make_file_info(other)])
        fake_tgitcache.wait_for_register(2)
        time.sleep(0.25)
        assert sorted(fake_tgitcache.registered_paths()) == \
            sorted([str(git_repo), str(other.resolve())])

    def test_register_argument_is_the_toplevel(self, cache_extension,
                                               fake_tgitcache, git_repo):
        provider = cache_extension.TortoiseGitMenuProvider()
        sub = git_repo / "sub"
        sub.mkdir()
        provider.get_file_items([make_file_info(sub)])
        assert fake_tgitcache.wait_for_register(1) == [str(git_repo)]

    def test_no_registration_without_menu_render(self, cache_extension,
                                                 fake_tgitcache, git_repo):
        # The info provider (emblem queries) never registers: B3 places
        # registration in the menu-render path only.
        info = cache_extension.TortoiseGitInfoProvider()
        info.update_file_info(make_file_info(git_repo / "hello.txt"))
        assert fake_tgitcache.registered_paths(timeout=0.3) == []

    def test_no_registration_without_tgitcache(self, extension, git_repo):
        # The `extension` fixture neutralizes the cache binary name: an
        # absent CLI means no register spawn, no error, menus unaffected.
        provider = extension.TortoiseGitMenuProvider()
        assert len(provider.get_file_items([make_file_info(git_repo)])) == 1
        assert extension._REGISTERED_WORKTREES == {}

    def test_registration_state_isolated_per_module(self, extension):
        assert extension._REGISTERED_WORKTREES == {}


class TestPerFileEmblems:
    """update_file_info: per-file emblems from the cache answer (B3)."""

    def _info_provider(self, module, fake_tgitcache, git_repo):
        render_menu(module, git_repo)
        fake_tgitcache.wait_for_register(1)
        return module.TortoiseGitInfoProvider()

    def test_modified_file_gets_emblem(self, cache_extension, fake_tgitcache,
                                       git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status(status_json(
            [entry("hello.txt", " ", "M")]))
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)
        assert file_info.emblems == [cache_extension.EMBLEM_MODIFIED]

    def test_conflicted_file_gets_emblem(self, cache_extension,
                                         fake_tgitcache, git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status(status_json([conflict("hello.txt")]))
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)
        assert file_info.emblems == [cache_extension.EMBLEM_CONFLICTED]

    def test_clean_file_gets_normal_emblem(self, cache_extension,
                                           fake_tgitcache, git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status("[]\n")
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)
        assert file_info.emblems == [cache_extension.EMBLEM_NORMAL]

    def test_worktree_root_gets_repo_root_emblem(self, cache_extension,
                                                 fake_tgitcache, git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status("[]\n")
        file_info = make_file_info(git_repo)
        info.update_file_info(file_info)
        assert file_info.emblems == [cache_extension.EMBLEM_REPO_ROOT]

    def test_directory_gets_aggregated_emblem(self, cache_extension,
                                               fake_tgitcache, git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status(status_json(
            [entry("sub/dirty.txt", " ", "M")]))
        sub = git_repo / "sub"
        sub.mkdir()
        file_info = make_file_info(sub)
        info.update_file_info(file_info)
        assert file_info.emblems == [cache_extension.EMBLEM_MODIFIED]

    def test_one_query_per_batch(self, cache_extension, fake_tgitcache,
                                 git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status(status_json(
            [entry("a.txt", " ", "M"), entry("b.txt", "?", "?")]))
        infos = [make_file_info(git_repo / name)
                 for name in ("hello.txt", "a.txt", "b.txt", "c.txt")]
        info.update_file_info(*infos)
        assert {tuple(f.emblems) for f in infos} == {
            (cache_extension.EMBLEM_NORMAL,),
            (cache_extension.EMBLEM_MODIFIED,),
            (cache_extension.EMBLEM_UNTRACKED,),
        }
        assert fake_tgitcache.status_queries() == [str(git_repo)]

    def test_snapshot_reused_within_ttl(self, cache_extension, fake_tgitcache,
                                        git_repo, monkeypatch):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status("[]\n")
        info.update_file_info(make_file_info(git_repo / "hello.txt"))
        info.update_file_info(make_file_info(git_repo / "hello.txt"))
        assert len(fake_tgitcache.status_queries()) == 1
        # After the TTL a fresh batch re-queries the cache (bounded
        # staleness; the refresh piggybacks on Nautilus's info requests).
        monkeypatch.setattr(cache_extension, "STATUS_TTL_SECONDS", 0.0)
        info.update_file_info(make_file_info(git_repo / "hello.txt"))
        assert len(fake_tgitcache.status_queries()) == 2

    def test_gone_and_nonlocal_files_skipped(self, cache_extension,
                                             fake_tgitcache, git_repo):
        from conftest import FakeFileInfo
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status("[]\n")
        gone = make_file_info(git_repo / "hello.txt", is_gone=True)
        remote = FakeFileInfo("sftp://host/repo/hello.txt")
        info.update_file_info(gone, remote)
        assert gone.emblems == []
        assert remote.emblems == []
        # no usable local file -> no status query at all
        assert fake_tgitcache.status_queries() == []

    def test_update_file_info_full_variant(self, cache_extension,
                                           fake_tgitcache, git_repo):
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status(status_json([conflict("hello.txt")]))
        provider = cache_extension.TortoiseGitMenuProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        # Older bindings dispatch the *_full variant (provider first).
        result = info.update_file_info_full(provider, file_info, None)
        assert result is None  # the stubbed binding has no OperationResult
        assert file_info.emblems == [cache_extension.EMBLEM_CONFLICTED]

    def test_closure_shape_returns_result_tuple(self, cache_extension,
                                                fake_tgitcache, git_repo):
        # Nautilus 4.0 (python3-nautilus 4.0.1) dispatches
        # update_file_info(file, update_complete) and expects a
        # (OperationResult, handle) tuple back.
        info = self._info_provider(cache_extension, fake_tgitcache, git_repo)
        fake_tgitcache.set_status("[]\n")
        file_info = make_file_info(git_repo / "hello.txt")
        result = info.update_file_info(file_info, lambda: None)
        assert result == (None, None)  # stubbed binding: no OperationResult
        assert file_info.emblems == [cache_extension.EMBLEM_NORMAL]


class TestGracefulDegradation:
    """B3: absent CLI or unregistered worktree -> no overlays, no errors."""

    def test_without_tgitcache_no_emblems_no_errors(self, extension,
                                                    git_repo):
        info = extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        # Must not raise; simply no emblems.
        info.update_file_info(file_info)
        assert file_info.emblems == []

    def test_unregistered_worktree_no_emblems(self, cache_extension,
                                              fake_tgitcache, git_repo):
        # No menu rendered yet -> the stub answers exit 1 (unregistered).
        info = cache_extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)
        assert file_info.emblems == []
        assert fake_tgitcache.status_queries() == [str(git_repo)]

    def test_malformed_cache_answer_no_emblems_no_errors(
            self, cache_extension, fake_tgitcache, git_repo):
        render_menu(cache_extension, git_repo)
        fake_tgitcache.wait_for_register(1)
        fake_tgitcache.set_status("{ broken json")
        info = cache_extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)
        assert file_info.emblems == []

    def test_cache_timeout_no_errors(self, cache_extension, fake_tgitcache,
                                     git_repo, monkeypatch):
        render_menu(cache_extension, git_repo)
        fake_tgitcache.wait_for_register(1)
        fake_tgitcache.set_status("[]\n")

        def hanging_run(*args, **kwargs):
            raise subprocess.TimeoutExpired("tgitcache", 2)

        monkeypatch.setattr(subprocess, "run", hanging_run)
        info = cache_extension.TortoiseGitInfoProvider()
        file_info = make_file_info(git_repo / "hello.txt")
        info.update_file_info(file_info)  # must not raise
        assert file_info.emblems == []

    def test_outside_worktree_no_queries(self, cache_extension,
                                         fake_tgitcache, tmp_path):
        plain = tmp_path / "plain"
        plain.mkdir()
        info = cache_extension.TortoiseGitInfoProvider()
        info.update_file_info(make_file_info(plain))
        assert fake_tgitcache.status_queries() == []


class TestBoundsAndHonesty:
    def test_no_watchers_in_extension_source(self):
        with open(EXTENSION_PATH, encoding="utf-8") as handle:
            source = handle.read()
        # B3: the emblem refresh piggybacks on Nautilus's own info
        # requests -- the extension must not run threads or loops of its
        # own.
        for forbidden in ("import threading", "threading.Thread", "Timer(",
                          "GLib.timeout", "while True:"):
            assert forbidden not in source, forbidden

    def test_bounded_configuration(self, extension):
        assert 0 < extension.STATUS_TTL_SECONDS <= 5
        assert extension.STATUS_CACHE_MAX_WORKTREES <= 512
        assert extension.REGISTER_MAX_WORKTREES <= 512
        assert extension.TGITCACHE_TIMEOUT_SECONDS <= 5
        assert extension.GIT_TIMEOUT_SECONDS <= 5
