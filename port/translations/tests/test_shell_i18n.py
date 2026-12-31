from __future__ import annotations

import configparser
import gettext
import json
import os
from pathlib import Path

import pytest

from conftest import LANGUAGES, PO_DIR, REPO_ROOT

LABELS = os.path.join(REPO_ROOT, "port", "shell", "i18n", "labels.json")
SERVICEMENU = os.path.join(REPO_ROOT, "port", "shell", "servicemenus",
                           "org.tortoisegit.servicemenu.desktop")


def load_commands(po2shell):
    _domain, commands = po2shell.load_labels(LABELS)
    return commands


def read_desktop(path):
    parser = configparser.RawConfigParser(strict=True)
    parser.optionxform = str
    with open(path, encoding="utf-8") as handle:
        parser.read_file(handle)
    return parser


def test_lookup_normalizes_mnemonics_ellipsis_and_aliases(po2shell, tmp_path):
    commands = [
        {"command": "log", "label": "Show Log...", "aliases": ["Show log"]},
        {"command": "cleanup", "label": "Cleanup", "aliases": ["Clean up"]},
        {"command": "revisiongraph", "label": "Revision Graph...", "aliases": []},
    ]
    po_path = tmp_path / "Tortoise_test.po"
    po_path.write_text(
        'msgid ""\n'
        'msgstr ""\n'
        '"Content-Type: text/plain; charset=UTF-8\\n"\n\n'
        'msgid "Show &log..."\n'
        'msgstr "Zeige &Log…"\n\n'
        'msgid "&Clean up..."\n'
        'msgstr "&Aufräumen…"\n\n'
        'msgid "Revision graph"\n'
        'msgstr "Revisjonsgraf…"\n',
        encoding="utf-8",
    )
    translations, _header = po2shell.load_translation(po_path, commands)
    assert [item["msgstr"] for item in translations] == [
        "Zeige Log...", "Aufräumen", "Revisjonsgraf..."
    ]


def test_fuzzy_empty_obsolete_plural_and_unmatched_use_english(po2shell, tmp_path):
    commands = [
        {"command": "commit", "label": "Commit...", "aliases": []},
        {"command": "merge", "label": "Merge...", "aliases": []},
        {"command": "tag", "label": "Tag...", "aliases": []},
        {"command": "stash", "label": "Stash...", "aliases": []},
        {"command": "rename", "label": "Rename...", "aliases": []},
    ]
    po_path = tmp_path / "Tortoise_test.po"
    po_path.write_text(
        'msgid ""\n'
        'msgstr ""\n'
        '"Content-Type: text/plain; charset=UTF-8\\n"\n\n'
        '#, fuzzy\n'
        'msgid "Commit..."\n'
        'msgstr "Fuzzy translation"\n\n'
        'msgid "Merge..."\n'
        'msgstr ""\n\n'
        '#~ msgid "Tag..."\n'
        '#~ msgstr "Obsolete translation"\n\n'
        'msgid "Stash"\n'
        'msgid_plural "Stashes"\n'
        'msgstr[0] "Plural translation"\n'
        'msgstr[1] "Plural translations"\n',
        encoding="utf-8",
    )
    translations, _header = po2shell.load_translation(po_path, commands)
    assert [item["msgstr"] for item in translations] == ["", "", "", "", ""]
    assert not any(item["translated"] for item in translations)
    rendered = po2shell.render_po("test", "tortoisegit-shell", translations, {})
    assert 'msgid "Commit..."\nmsgstr ""' in rendered
    assert "Fuzzy translation" not in rendered
    assert "Obsolete translation" not in rendered
    assert "Plural translation" not in rendered


def test_every_manifest_language_compiles_to_readable_mo(po2shell, msgfmt, tmp_path):
    args = po2shell.parse_args([
        "--labels", LABELS,
        "--po-dir", PO_DIR,
        "--output-dir", str(tmp_path),
        "--languages", *LANGUAGES,
        "--msgfmt", msgfmt,
    ])
    catalogs = po2shell.generate(args)
    _domain, commands = po2shell.load_labels(LABELS)
    assert len(catalogs) == len(LANGUAGES)
    assert any(item["translated"] for _lang, items, _header in catalogs for item in items)
    for language, items, _header in catalogs:
        assert len(items) == len(commands)
        po_path = tmp_path / "po" / ("tortoisegit-shell_%s.po" % language)
        mo_path = tmp_path / "mo" / language / "LC_MESSAGES" / "tortoisegit-shell.mo"
        assert po_path.is_file()
        assert mo_path.stat().st_size > 0
        with mo_path.open("rb") as handle:
            catalog = gettext.GNUTranslations(handle)
        for item in commands:
            value = catalog.gettext(item["label"])
            assert value
            assert "&" not in value
            assert "\u2026" not in value
        parsed, _header = po2shell.parse_po(str(po_path))
        generated = {entry.msgid: entry for entry in parsed if entry.msgid}
        assert set(generated) == {item["label"] for item in commands}
        assert all(not entry.is_fuzzy for entry in generated.values())


def test_committed_dolphin_catalog_is_regenerated_byte_for_byte(po2shell, tmp_path):
    _domain, commands = po2shell.load_labels(LABELS)
    catalogs = []
    for language in LANGUAGES:
        translations, header = po2shell.load_translation(
            Path(PO_DIR) / ("Tortoise_%s.po" % language), commands)
        catalogs.append((language, translations, header))
    regenerated = tmp_path / "servicemenu.desktop"
    regenerated.write_bytes(Path(SERVICEMENU).read_bytes())
    first = po2shell.render_desktop(regenerated, commands, catalogs)
    regenerated.write_text(first, encoding="utf-8", newline="\n")
    second = po2shell.render_desktop(regenerated, commands, catalogs)
    assert first == second
    assert regenerated.read_bytes() == Path(SERVICEMENU).read_bytes()

    before = read_desktop(SERVICEMENU)
    after = read_desktop(regenerated)
    actions = [action for action in before["Desktop Entry"]["Actions"].split(";") if action]
    assert len(actions) == len(commands)
    for action, item in zip(actions, commands):
        section = "Desktop Action " + action
        assert action == "tgit-" + item["command"]
        assert after[section]["Name"] == item["label"]
        assert after[section]["Exec"] == before[section]["Exec"]
        assert after[section]["Exec"] == "tortoisegit-menu.sh %s %%F" % item["command"]
        for language, translations, _header in catalogs:
            key = "Name[%s]" % language
            assert key in after[section]
            assert after[section][key]
            assert "&" not in after[section][key]


def test_non_object_label_manifest_is_rejected(po2shell, tmp_path):
    path = tmp_path / "labels.json"
    path.write_text("[]", encoding="utf-8")
    with pytest.raises(po2shell.ShellConverterError):
        po2shell.load_labels(path)


def test_label_manifest_is_canonical_and_unique(po2shell):
    domain, commands = po2shell.load_labels(LABELS)
    assert domain == "tortoisegit-shell"
    assert len(commands) == 18
    assert len({item["command"] for item in commands}) == len(commands)
    assert len({item["label"] for item in commands}) == len(commands)
    assert [item["command"] for item in commands] == [
        "clone", "commit", "log", "revisiongraph", "sync", "switch",
        "merge", "rebase", "revert", "cleanup", "resolve", "tag",
        "stash", "rename", "ignore", "export", "settings", "about",
    ]
    raw = Path(LABELS).read_bytes()
    assert b"\r" not in raw
    assert json.loads(raw)["domain"] == domain
