"""TS catalog validity tests.

The committed ts/tortoisegit_<lang>.ts catalogs must be valid Qt Linguist
XML with a consistent context/message structure.  When lupdate is available
the committed catalogs are additionally compared against a fresh extraction
of the port's Qt sources — documented tolerance: zero (the catalogs must be
regenerated whenever a UI string changes; the CI workflow enforces this).
"""

import os
import subprocess
import xml.etree.ElementTree as ET

import pytest

from conftest import LANGUAGES, LANGUAGES_FILE, PO_DIR

ALLOWED_TRANSLATION_TYPES = {None, "unfinished", "vanished", "obsolete"}


def load_ts(path):
    return ET.parse(path).getroot()


def iter_messages(root):
    for context in root.findall("context"):
        name = context.findtext("name")
        for message in context.findall("message"):
            yield name, message


def message_key(context_name, message):
    return (context_name, message.findtext("source"), message.get("numerus") == "yes")


def all_keys(root):
    return sorted(message_key(c, m) for c, m in iter_messages(root))


def test_language_manifest_matches_upstream_catalogs():
    with open(LANGUAGES_FILE, "rb") as manifest:
        assert b"\r" not in manifest.read(), "manifest must use LF line endings for POSIX readers"
    expected = sorted(
        name[len("Tortoise_"):-len(".po")]
        for name in os.listdir(PO_DIR)
        if name.startswith("Tortoise_") and name.endswith(".po")
    )
    assert LANGUAGES == expected
    assert len(LANGUAGES) == len(set(LANGUAGES))


def test_committed_ts_are_valid_xml(ts_files):
    for lang, path in ts_files.items():
        root = load_ts(path)
        assert root.tag == "TS", "%s: root element <%s>" % (path, root.tag)
        assert root.get("version"), "%s: missing TS version attribute" % path
        language = root.get("language")
        assert language, "%s: missing TS language attribute" % path
        base_language = lang.split("@", 1)[0]
        assert language == lang or language.startswith(base_language + "_") or language.startswith(base_language + "-"), (
            "%s: language attribute %r does not match file name" % (path, language)
        )
        seen = set()
        for context_name, message in iter_messages(root):
            assert context_name, "%s: context without <name>" % path
            assert message.find("source") is not None, "%s: <message> without <source>" % path
            translation = message.find("translation")
            assert translation is not None, "%s: <message> without <translation>" % path
            ttype = translation.get("type")
            assert ttype in ALLOWED_TRANSLATION_TYPES, "%s: unexpected translation type %r" % (path, ttype)
            numerus = message.get("numerus") == "yes"
            forms = translation.findall("numerusform")
            if numerus:
                assert len(forms) >= 1, "%s: numerus message without <numerusform>" % path
            else:
                assert not forms, "%s: non-numerus message with <numerusform>" % path
            key = message_key(context_name, message)
            assert key not in seen, "%s: duplicate (context, source) %r" % (path, key)
            seen.add(key)


def test_contexts_consistent_across_languages(ts_files):
    """All manifest languages must carry the same source contexts/strings."""
    reference = None
    for lang in LANGUAGES:
        keys = all_keys(load_ts(ts_files[lang]))
        if reference is None:
            reference = keys
        else:
            assert keys == reference, (
                "ts/tortoisegit_%s.ts diverges from the other catalogs "
                "(regenerate with lupdate/update_ts)" % lang
            )


@pytest.mark.parametrize("lang", LANGUAGES)
def test_matches_fresh_lupdate_template(lang, lupdate, port_source_dirs, ts_files, tmp_path):
    """Fresh lupdate extraction must equal the committed catalog exactly.

    Tolerance: 0 — the committed catalogs are generated artifacts and must
    be refreshed (update_ts + import_po) together with any UI string change.
    """
    fresh = tmp_path / ("fresh_%s.ts" % lang)
    cmd = [lupdate] + list(port_source_dirs) + [
        "-locations", "none",
        "-no-obsolete",
        "-ts", str(fresh),
    ]
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, "lupdate failed:\n%s\n%s" % (result.stdout, result.stderr)
    assert os.path.isfile(fresh)

    committed_keys = all_keys(load_ts(ts_files[lang]))
    fresh_keys = all_keys(load_ts(str(fresh)))
    assert committed_keys == fresh_keys, (
        "ts/tortoisegit_%s.ts is out of date with the port's Qt sources — "
        "run cmake --build <build> --target update_ts (and import_po), then commit" % lang
    )
