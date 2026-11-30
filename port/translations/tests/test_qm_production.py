"""QM production tests (require lrelease; skipped with a warning otherwise)."""

import subprocess

import pytest

from conftest import LANGUAGES


@pytest.mark.parametrize("lang", LANGUAGES)
def test_lrelease_produces_qm(lang, lrelease, ts_files, tmp_path):
    """Every starting language must produce a tortoisegit_<lang>.qm artifact."""
    qm = tmp_path / ("tortoisegit_%s.qm" % lang)
    result = subprocess.run(
        [lrelease, str(ts_files[lang]), "-qm", str(qm)],
        capture_output=True,
        text=True,
        timeout=300,
    )
    assert result.returncode == 0, "lrelease failed:\n%s\n%s" % (result.stdout, result.stderr)
    assert qm.is_file(), "no .qm produced: %s" % qm
    assert qm.stat().st_size > 0, "empty .qm produced: %s" % qm


def test_qm_contains_the_imported_translations(lrelease, ts_files, tmp_path, po2ts):
    """The compiled .qm must be larger than one built from a fully
    untranslated (stripped) catalog — proves the po imports reach the
    compiled artifact."""
    import xml.etree.ElementTree as ET

    # compile the committed catalog
    qm_full = tmp_path / "tortoisegit_de_full.qm"
    r = subprocess.run(
        [lrelease, str(ts_files["de"]), "-qm", str(qm_full)],
        capture_output=True, text=True, timeout=300,
    )
    assert r.returncode == 0, r.stderr

    # strip every translation from a copy of the catalog, then compile it
    stripped = tmp_path / "tortoisegit_de_stripped.ts"
    root = ET.parse(str(ts_files["de"])).getroot()
    translated = 0
    for _context in root.findall("context"):
        for message in _context.findall("message"):
            translation = message.find("translation")
            if translation is None:
                continue
            if "type" not in translation.attrib and (
                translation.text or "").strip():
                translated += 1
            translation.attrib.clear()
            translation.set("type", "unfinished")
            translation.text = ""
            for child in list(translation):
                translation.remove(child)
            for comment in message.findall("translatorcomment"):
                message.remove(comment)
    assert translated > 0, "expected some finished translations in the committed de catalog"
    po2ts.write_ts(root, str(stripped))

    qm_stripped = tmp_path / "tortoisegit_de_stripped.qm"
    r = subprocess.run(
        [lrelease, str(stripped), "-qm", str(qm_stripped)],
        capture_output=True, text=True, timeout=300,
    )
    assert r.returncode == 0, r.stderr

    assert qm_full.stat().st_size > qm_stripped.stat().st_size, (
        "compiled .qm (%d bytes) is not larger than the untranslated "
        "control (%d bytes) — the po imports are not reaching the .qm"
        % (qm_full.stat().st_size, qm_stripped.stat().st_size)
    )
