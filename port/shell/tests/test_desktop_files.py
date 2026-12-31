"""Tests for the .desktop files (app entry + KDE servicemenu).

``desktop-file-validate`` applies to the application entry only: KDE
servicemenu files use ``Type=Service`` with KDE-specific keys
(``X-KDE-Submenu`` etc.), which the Desktop Entry Specification (and
therefore desktop-file-validate) does not cover -- verified on
desktop-file-utils 0.28, which rejects ``MimeType``/``Actions`` for
``Type=Service``.  The servicemenu is therefore validated structurally here:
required keys, action wiring against the CLI contract, identifier syntax
(alphanumeric plus '-', per desktop-file-validate's own rule) and the launch
command for every action.
"""

from __future__ import annotations

import configparser
import json
import os
import re
import shutil
import subprocess

import pytest

from conftest import (
    EXPECTED_CLONE_COMMAND,
    EXPECTED_CLONE_LABEL,
    EXPECTED_COMMANDS,
    EXPECTED_LABELS,
    PACKAGING,
    SERVICEMENU,
    load_extension,
)

APP_DESKTOP = os.path.join(PACKAGING, "tortoisegit.desktop")


def read_ini(path):
    # RawConfigParser: desktop files contain literal '%' (e.g. the %F field
    # codes in servicemenu Exec= lines) which ConfigParser's interpolation
    # would reject.
    parser = configparser.RawConfigParser(strict=True)
    with open(path, encoding="utf-8") as handle:
        parser.read_file(handle)
    return parser


class TestApplicationEntry:
    def test_required_keys(self):
        parser = read_ini(APP_DESKTOP)
        entry = parser["Desktop Entry"]
        assert entry["Type"] == "Application"
        assert entry["Name"] == "TortoiseGit"
        # CLI contract (PORTING.md section 5): `--command about` opens the
        # About dialog. The bare positional form "tortoisegit about" is a
        # usage error in the app's CLI (exit 2), so it must not appear here;
        # the argument-less `tortoisegit` would be equally valid.
        assert entry["Exec"] == "tortoisegit --command about"
        assert entry["Icon"] == "tortoisegit"
        assert entry["Terminal"] == "false"
        assert "Development" in entry["Categories"]
        assert "RevisionControl" in entry["Categories"]
        assert entry.getboolean("StartupNotify") is True

    def test_desktop_file_validate(self):
        if shutil.which("desktop-file-validate") is None:
            pytest.skip("desktop-file-validate not installed "
                        "(expected: CI installs desktop-file-utils)")
        result = subprocess.run(
            ["desktop-file-validate", APP_DESKTOP],
            capture_output=True, text=True)
        assert result.returncode == 0, \
            "desktop-file-validate failed: %s%s" % (result.stdout,
                                                     result.stderr)

    def test_icon_file_shipped(self):
        icon = os.path.join(PACKAGING, "icons", "hicolor", "256x256", "apps",
                            "tortoisegit.png")
        assert os.path.isfile(icon), "missing app icon: %s" % icon
        with open(icon, "rb") as handle:
            assert handle.read(8) == b"\x89PNG\r\n\x1a\n", "not a valid PNG"


class TestServicemenu:
    def test_servicemenu_structure(self):
        parser = read_ini(SERVICEMENU)
        entry = parser["Desktop Entry"]
        assert entry["Type"] == "Service"
        assert entry["MimeType"] == "inode/directory;"
        # X-KDE-ServiceTypes is only required for the legacy kservices5
        # location but kept for portability (harmless in current locations).
        assert entry["X-KDE-ServiceTypes"] == "KonqPopupMenu/Plugin"
        assert entry["X-KDE-Submenu"] == "TortoiseGit"
        assert entry["X-KDE-Priority"] == "TopLevel"
        assert entry["Icon"] == "tortoisegit"

        actions = [a for a in entry["Actions"].split(";") if a]
        # Clone first (it needs no worktree), then the worktree commands.
        assert actions == \
            ["tgit-" + EXPECTED_CLONE_COMMAND] + \
            ["tgit-" + c for c in EXPECTED_COMMANDS]

        commands = [EXPECTED_CLONE_COMMAND] + EXPECTED_COMMANDS
        labels = [EXPECTED_CLONE_LABEL] + EXPECTED_LABELS
        for action, command, label in zip(actions, commands, labels):
            section = parser["Desktop Action " + action]
            # Identifiers: only alphanumeric and '-' (same rule
            # desktop-file-validate enforces for Actions).
            assert re.fullmatch(r"[A-Za-z0-9-]+", action), action
            assert section["Name"] == label
            assert section["Exec"] == "tortoisegit-menu.sh %s %%F" % command
            assert section["Icon"] == "tortoisegit"

    def test_servicemenu_commands_match_nautilus_module(self, monkeypatch):
        """Single source of truth: the servicemenu offers exactly the commands
        the Nautilus extension offers (clone first, then the worktree
        commands; same order, same labels)."""
        module = load_extension(monkeypatch)
        commands = [module.CLONE_COMMAND[0]] + [c for c, _ in module.COMMANDS]
        labels = [module.CLONE_COMMAND[1]] + [l for _, l in module.COMMANDS]
        assert commands == \
            [EXPECTED_CLONE_COMMAND] + EXPECTED_COMMANDS
        assert labels == [EXPECTED_CLONE_LABEL] + EXPECTED_LABELS
        labels_path = os.path.join(os.path.dirname(SERVICEMENU), "..",
                                   "i18n", "labels.json")
        with open(labels_path, encoding="utf-8") as handle:
            manifest = json.load(handle)
        assert [(item["command"], item["label"])
                for item in manifest["commands"]] == [module.CLONE_COMMAND] + list(module.COMMANDS)

        parser = read_ini(SERVICEMENU)
        actions = [a for a in parser["Desktop Entry"]["Actions"].split(";")
                   if a]
        assert [a[len("tgit-"):] for a in actions] == commands
        for action, label in zip(actions, labels):
            assert parser["Desktop Action " + action]["Name"] == label

    def test_servicemenu_comments_document_paths(self):
        with open(SERVICEMENU, encoding="utf-8") as handle:
            content = handle.read()
        # The install locations must be documented in the file header
        # (researched current paths; see docs/port/INSTALL-LINUX.md).
        for fragment in ("kio/servicemenus", "dolphin/servicemenus",
                         "kservices5/ServiceMenus"):
            assert fragment in content
