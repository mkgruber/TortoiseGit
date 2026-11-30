"""Coverage honesty tests: the numbers published in COVERAGE.md and the README
coverage table must match what the committed .ts catalogs actually contain.
"""

import os
import re
import xml.etree.ElementTree as ET

import pytest

from conftest import COMPONENT_DIR, LANGUAGES

COVERAGE_MD = os.path.join(COMPONENT_DIR, "COVERAGE.md")
README_MD = os.path.join(COMPONENT_DIR, "README.md")

TABLE_HEADER = (
    "| Language | Messages | Translated | Fuzzy skipped | "
    "Untranslated upstream | No upstream match | Coverage |"
)


def recompute(ts_path):
    """Recompute the per-language counters straight from a .ts catalog."""
    root = ET.parse(ts_path).getroot()
    stats = dict(total=0, translated=0, fuzzy=0, po_untranslated=0, unmatched=0)
    for _context in root.findall("context"):
        for message in _context.findall("message"):
            stats["total"] += 1
            translation = message.find("translation")
            forms = translation.findall("numerusform") if translation is not None else []
            finished = translation is not None and "type" not in translation.attrib and (
                (forms and any((f.text or "").strip() for f in forms))
                or ((translation.text or "").strip() != "")
            )
            todo = None
            for comment in message.findall("translatorcomment"):
                if (comment.text or "").startswith("TODO:"):
                    todo = comment.text
            if finished:
                assert todo is None, "finished message still carries a TODO marker"
                stats["translated"] += 1
            elif todo is None:
                raise AssertionError(
                    "unfinished message without TODO marker in %s: %r"
                    % (ts_path, message.findtext("source"))
                )
            elif "fuzzy" in todo:
                stats["fuzzy"] += 1
                assert (translation.text or "").strip() == "", "fuzzy-skipped message kept text"
            elif "untranslated in the upstream" in todo:
                stats["po_untranslated"] += 1
                assert (translation.text or "").strip() == ""
            elif "no upstream" in todo:
                stats["unmatched"] += 1
                assert (translation.text or "").strip() == ""
            else:
                raise AssertionError("unknown TODO marker: %r" % todo)
    return stats


def parse_table(path, header):
    """Parse a markdown coverage table into {lang: (row values)}."""
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    try:
        start = lines.index(header)
    except ValueError:
        pytest.fail("coverage table header not found in %s:\n%s" % (path, header))
    rows = {}
    for line in lines[start + 2:]:
        if not line.startswith("|"):
            break
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) != 7:
            break
        rows[cells[0]] = cells[1:]
    return rows


@pytest.mark.parametrize("lang", LANGUAGES)
def test_coverage_md_matches_catalog(ts_files, lang):
    path = ts_files[lang]
    stats = recompute(path)
    rows = parse_table(COVERAGE_MD, TABLE_HEADER)
    assert lang in rows, "language %s missing from COVERAGE.md table" % lang
    messages, translated, fuzzy, po_untranslated, unmatched, coverage = rows[lang]
    assert int(messages) == stats["total"]
    assert int(translated) == stats["translated"]
    assert int(fuzzy) == stats["fuzzy"]
    assert int(po_untranslated) == stats["po_untranslated"]
    assert int(unmatched) == stats["unmatched"]
    reported = float(coverage.rstrip("%"))
    actual = 100.0 * stats["translated"] / stats["total"] if stats["total"] else 0.0
    assert abs(reported - actual) < 0.05, "coverage %s%% reported, %s%% actual" % (reported, actual)
    # per-language section exists as documentation
    with open(COVERAGE_MD, encoding="utf-8") as f:
        text = f.read()
    assert "## %s " % lang in text, "missing per-language section for %s in COVERAGE.md" % lang


def test_readme_table_matches_coverage_md():
    """The README coverage table must say exactly what COVERAGE.md says."""
    readme_rows = parse_table(README_MD, TABLE_HEADER)
    coverage_rows = parse_table(COVERAGE_MD, TABLE_HEADER)
    assert set(readme_rows) == set(LANGUAGES)
    for lang in LANGUAGES:
        assert readme_rows[lang] == coverage_rows.get(lang), (
            "README coverage row for %s diverges from COVERAGE.md" % lang
        )


def test_counts_add_up(ts_files):
    for lang, path in ts_files.items():
        stats = recompute(path)
        accounted = (
            stats["translated"] + stats["fuzzy"]
            + stats["po_untranslated"] + stats["unmatched"]
        )
        assert accounted == stats["total"], (
            "accounted %d of %d messages for %s" % (accounted, stats["total"], lang)
        )
        assert 0 < stats["total"]
        assert stats["translated"] > 0
