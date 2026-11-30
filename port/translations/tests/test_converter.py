"""po2ts converter tests: round-trip losslessness, matching rules, and the
robustness requirements from the wave-B brief — CRLF .po files, fuzzy
entries (skip + count) and gettext plural forms mapped onto Qt numerus.
"""

import os
import subprocess
import sys
import xml.etree.ElementTree as ET

import pytest

from conftest import DATA_DIR, SCRIPTS_DIR

PO2TS = os.path.join(SCRIPTS_DIR, "po2ts.py")

# what the synthetic fixture must produce (source -> translation)
EXPECTED_SINGULAR = {
    "Commit": "Eintragen (Test)",
    "Browse\u2026": "Durchsuchen\u2026",
    "Line one\nLine two": "Zeile eins\nZeile zwei",
    "Switch to revision": "Wechsel zu Revision",
    "Quote's & <markup>": "Zitat's & <Auszeichnung> mit \u201eAnf\u00fchrungszeichen\u201c\nund\tTab",
}
EXPECTED_NUMERUS = {
    "%n file(s)": ["%n Datei", "%n Dateien"],
    "Stash": ["Ablage", "Ablage"],
}


def translations_of(ts_path):
    """(source -> translation text | list of numerus forms) for one context."""
    root = ET.parse(str(ts_path)).getroot()
    result = {}
    for context in root.findall("context"):
        for message in context.findall("message"):
            source = message.findtext("source")
            translation = message.find("translation")
            forms = translation.findall("numerusform")
            if message.get("numerus") == "yes":
                result[source] = [f.text or "" for f in forms]
            else:
                result[source] = translation.text or ""
    return result


def todo_comment(ts_path, source):
    root = ET.parse(str(ts_path)).getroot()
    for context in root.findall("context"):
        for message in context.findall("message"):
            if message.findtext("source") == source:
                for comment in message.findall("translatorcomment"):
                    if (comment.text or "").startswith("TODO:"):
                        return comment.text
    return None


def run_convert(po2ts, po_path, ts_path, **kw):
    return po2ts.convert_file(str(po_path), str(ts_path), lang="de", **kw)


def test_roundtrip_lossless_for_matched_entries(po2ts, template_small, sample_po):
    """po -> ts -> parse must reproduce the .po msgstr exactly."""
    stats = run_convert(po2ts, sample_po, template_small)
    got = translations_of(template_small)
    for source, expected in EXPECTED_SINGULAR.items():
        assert got[source] == expected, "lossy conversion for %r: %r != %r" % (
            source, got[source], expected)
    for source, expected in EXPECTED_NUMERUS.items():
        assert got[source] == expected, "numerus mismatch for %r: %r != %r" % (
            source, got[source], expected)
    # stats consistency
    assert stats.ts_messages == 13
    assert stats.translated == 8
    assert stats.filled_now == 8
    assert stats.fuzzy_skipped == 1
    assert stats.po_untranslated == 1
    assert stats.unmatched == 3
    assert stats.plural_adapted == 2
    assert stats.po_accelerator == 1
    assert stats.po_obsolete == 1
    assert stats.po_duplicates == 1
    # same source in two contexts is filled in both
    text = ET.parse(str(template_small)).getroot()
    commits = [
        m for c in text.findall("context") for m in c.findall("message")
        if m.findtext("source") == "Commit"
    ]
    assert len(commits) == 2
    for m in commits:
        assert m.find("translation").text == "Eintragen (Test)"
        assert "type" not in m.find("translation").attrib


def test_fuzzy_entries_are_skipped_and_counted(po2ts, template_small, sample_po):
    run_convert(po2ts, sample_po, template_small)
    got = translations_of(template_small)
    assert got.get("Fuzzy &Match") == ""  # not imported
    translation = todo_comment(template_small, "Fuzzy &Match")
    assert translation and "fuzzy" in translation, "missing fuzzy TODO marker"
    # the fuzzy text must not leak into the catalog anywhere
    data = open(template_small, encoding="utf-8").read()
    assert "Unscharfe" not in data


def test_empty_msgstr_skipped_and_counted(po2ts, template_small, sample_po):
    stats = run_convert(po2ts, sample_po, template_small)
    assert stats.po_untranslated == 1
    assert translations_of(template_small).get("Untranslated entry") == ""
    assert todo_comment(template_small, "Untranslated entry")


def test_unmatched_strings_get_todo_marker(po2ts, template_small, sample_po):
    run_convert(po2ts, sample_po, template_small)
    for source in ("Never matches anything", "Only here", "Unmatched numerus"):
        assert todo_comment(template_small, source), "missing TODO marker for %r" % source
        root = ET.parse(str(template_small)).getroot()
        for _c in root.findall("context"):
            for m in _c.findall("message"):
                if m.findtext("source") == source:
                    tr = m.find("translation")
                    assert tr.get("type") == "unfinished"
                    # numerus translations carry inter-element whitespace
                    assert (tr.text or "").strip() == ""


def test_unmatched_numerus_keeps_placeholders(po2ts, template_small, sample_po):
    """Regression: a numerus message that stays untranslated must keep the
    empty <numerusform> placeholders lupdate created (they must not be
    stripped when the TODO marker is written)."""
    run_convert(po2ts, sample_po, template_small)
    got = translations_of(template_small)
    assert got["Unmatched numerus"] == ["", ""], (
        "numerus placeholders were dropped from an untranslated message"
    )


def test_crlf_po_files(po2ts, template_small, sample_po, tmp_path):
    """A CRLF .po file must produce the same catalog as the LF one."""
    with open(sample_po, "rb") as f:
        lf = f.read()
    assert b"\r\n" not in lf
    crlf_path = tmp_path / "Tortoise_crlf.po"
    crlf_path.write_bytes(lf.replace(b"\n", b"\r\n"))

    ts_lf = tmp_path / "out_lf.ts"
    ts_crlf = tmp_path / "out_crlf.ts"
    for dst in (ts_lf, ts_crlf):
        with open(os.path.join(DATA_DIR, "template_small.ts"), "rb") as f:
            dst.write_bytes(f.read())

    run_convert(po2ts, sample_po, ts_lf)
    run_convert(po2ts, crlf_path, ts_crlf)
    assert ts_lf.read_bytes() == ts_crlf.read_bytes(), (
        "CRLF po handling diverges from LF handling"
    )
    assert translations_of(ts_crlf)["Commit"] == "Eintragen (Test)"


def test_plural_forms_mapped_to_qt_numerus(po2ts, template_small, tmp_path):
    """A 3-form Russian-style po entry fills a Qt numerus message in order."""
    ts = tmp_path / "tortoisegit_ru.ts"
    with open(os.path.join(DATA_DIR, "template_small.ts"), "rb") as f:
        ts.write_bytes(f.read())
    po = os.path.join(DATA_DIR, "sample_ru.po")
    stats = po2ts.convert_file(po, str(ts), lang="ru")
    got = translations_of(ts)
    assert got["%n file(s)"] == ["%n файл", "%n файла", "%n файлов"]
    assert stats.translated == 1
    assert stats.ts_messages == 13


def test_idempotent(po2ts, template_small, sample_po):
    run_convert(po2ts, sample_po, template_small)
    first = template_small.read_bytes()
    run_convert(po2ts, sample_po, template_small)
    assert template_small.read_bytes() == first, "converter is not idempotent"


def test_keep_existing(po2ts, template_small, sample_po):
    """--keep-existing preserves hand-finished translations."""
    import xml.etree.ElementTree as ET

    run_convert(po2ts, sample_po, template_small)
    # hand-finish one entry
    root = ET.parse(str(template_small)).getroot()
    for context in root.findall("context"):
        for message in context.findall("message"):
            if message.findtext("source") == "Commit" and context.findtext("name") == "TestDialog":
                tr = message.find("translation")
                tr.attrib.clear()
                tr.text = "Handübersetzt"
    po2ts.write_ts(root, str(template_small))

    stats = po2ts.convert_file(str(sample_po), str(template_small), lang="de", keep_existing=True)
    assert stats.kept_existing >= 1
    # TestDialog's hand translation kept, OtherContext refilled from po
    root = ET.parse(str(template_small)).getroot()
    values = {}
    for context in root.findall("context"):
        for message in context.findall("message"):
            if message.findtext("source") == "Commit":
                values[context.findtext("name")] = message.find("translation").text
    assert values["TestDialog"] == "Handübersetzt"
    assert values["OtherContext"] == "Eintragen (Test)"

    # without the flag the po wins again
    po2ts.convert_file(str(sample_po), str(template_small), lang="de")
    root = ET.parse(str(template_small)).getroot()
    for context in root.findall("context"):
        for message in context.findall("message"):
            if message.findtext("source") == "Commit":
                assert message.find("translation").text == "Eintragen (Test)"


def run_cli(args, cwd=None):
    return subprocess.run(
        [sys.executable, PO2TS] + args,
        capture_output=True, text=True, timeout=300, cwd=cwd,
    )


def test_cli_single_file_mode(template_small, sample_po):
    r = run_cli(["--po", str(sample_po), "--ts", str(template_small), "--lang", "de"])
    assert r.returncode == 0, r.stderr
    assert translations_of(template_small)["Commit"] == "Eintragen (Test)"


def test_cli_batch_mode_and_report(tmp_path, sample_po):
    po_dir = tmp_path / "po"
    ts_dir = tmp_path / "ts"
    po_dir.mkdir()
    ts_dir.mkdir()
    (po_dir / "Tortoise_xx.po").write_bytes(sample_po.read_bytes())
    with open(os.path.join(DATA_DIR, "template_small.ts"), "rb") as f:
        (ts_dir / "tortoisegit_xx.ts").write_bytes(f.read())
    report = tmp_path / "COVERAGE.md"
    r = run_cli([
        "--po-dir", str(po_dir), "--ts-dir", str(ts_dir),
        "--languages", "xx",
        "--report", str(report),
    ])
    assert r.returncode == 0, r.stderr
    text = report.read_text(encoding="utf-8")
    assert "| xx | 13 | 8 |" in text
    assert "tortoisegit_xx.ts" in text


def test_cli_missing_po_errors_out(tmp_path):
    po_dir = tmp_path / "po"
    ts_dir = tmp_path / "ts"
    po_dir.mkdir()
    ts_dir.mkdir()
    with open(os.path.join(DATA_DIR, "template_small.ts"), "rb") as f:
        (ts_dir / "tortoisegit_zz.ts").write_bytes(f.read())
    r = run_cli([
        "--po-dir", str(po_dir), "--ts-dir", str(ts_dir), "--languages", "zz",
    ])
    assert r.returncode == 2
    assert "error" in r.stderr.lower()


def test_cli_malformed_po_errors_out(tmp_path, template_small):
    bad = tmp_path / "Tortoise_bad.po"
    bad.write_text('msgid "unterminated\n', encoding="utf-8")
    r = run_cli(["--po", str(bad), "--ts", str(template_small)])
    assert r.returncode == 2
    assert "error" in r.stderr.lower()


def test_cli_requires_arguments():
    r = run_cli([])
    assert r.returncode == 2
