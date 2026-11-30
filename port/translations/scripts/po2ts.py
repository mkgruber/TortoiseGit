#!/usr/bin/env python3
"""po2ts — import upstream TortoiseGit .po translations into the port's Qt .ts catalogs.

The TortoiseGit cross-platform port keeps its UI strings in Qt source code
(port/app, port/udiff, port/idiff); `lupdate` extracts them into
ts/tortoisegit_<lang>.ts catalogs.  Upstream TortoiseGit for Windows ships
its translations as gettext catalogs in Languages/Tortoise_<lang>.po.

This script matches the port's source strings against the upstream .po
msgid entries (flat, no gettext contexts) and fills the .ts translation
elements for every exact match.  Port strings with no upstream counterpart
stay untranslated and are marked with a TODO translator comment (the Qt
"unfinished" state is the TODO marker shown by Qt Linguist).

Matching rules (deliberately strict — wrong translations are worse than
untranslated ones):
  * The source string and the .po msgid must be equal after canonicalization:
      - "\\r\\n" and "\\r" line endings are folded to "\\n" (upstream .rc-era
        strings and CRLF .po files),
      - the Unicode ellipsis U+2026 and "..." are treated as equivalent
        (the port uses U+2026, upstream resources use ASCII dots).
  * printf/MFC-style placeholders (%s, %1!d!) are NOT rewritten to Qt %N —
    wording differences make this unsafe; such strings simply do not match.
  * Fuzzy .po entries are skipped (left unfinished) and counted.
  * Entries with an empty msgstr are skipped (left unfinished) and counted.
  * Accelerator-key pseudo entries (msgid "ID:<num>:VACS+X") and obsolete
    entries (#~) are skipped and counted.
  * Duplicate msgids: the first non-fuzzy, non-empty entry wins; duplicates
    are counted.
  * A .po plural entry (msgid + msgid_plural + msgstr[0..n-1]) fills a Qt
    numerus message; a singular entry filling a numerus message (or vice
    versa) is filled with the best available form and counted as adapted.

Usage:
  po2ts.py --po Languages/Tortoise_de.po --ts ts/tortoisegit_de.ts [--lang de]
  po2ts.py --po-dir Languages --ts-dir ts --languages de es fr ru \
           [--report COVERAGE.md] [--keep-existing]

The .ts files are rewritten in place with the same XML formatting that
lupdate6 produces (UTF-8, LF, 4-space indent, no locations), so importing
keeps diffs minimal.  The run is idempotent: repeated imports do not change
a fully imported file.

Exit codes: 0 on success, 2 on usage/IO/parse errors.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
import xml.etree.ElementTree as ET

# Accelerator-key pseudo entries from the upstream .po files:
#   msgid "ID:220:V C +G"  ->  Ctrl+Shift+G for menu ID 220
ACCELERATOR_RE = re.compile(r"^ID:\d+:[VACS ]*\+[A-Z]$")
TODO_PREFIX = "TODO:"

MSGID_RE = re.compile(r"^(#~\s*)?msgid\s+(.*)$")
MSGID_PLURAL_RE = re.compile(r"^(#~\s*)?msgid_plural\s+(.*)$")
MSGSTR_RE = re.compile(r"^(#~\s*)?msgstr(\[\d+\])?\s+(.*)$")


class ConverterError(Exception):
    """Fatal converter error (bad usage, unreadable input, malformed po)."""


class PoEntry:
    """One gettext catalogue entry (header entry has msgid == '')."""

    __slots__ = ("msgid", "msgid_plural", "msgstrs", "flags", "obsolete")

    def __init__(self, msgid, msgid_plural, msgstrs, flags, obsolete):
        self.msgid = msgid
        self.msgid_plural = msgid_plural
        self.msgstrs = msgstrs
        self.flags = flags
        self.obsolete = obsolete

    @property
    def is_fuzzy(self):
        return "fuzzy" in self.flags

    @property
    def is_empty(self):
        return not any(s.strip() for s in self.msgstrs)


def _po_unescape(s):
    """Resolve gettext string escapes (\\n \\t \\r \\\" \\\\)."""
    out = []
    j = 0
    while j < len(s):
        c = s[j]
        if c == "\\" and j + 1 < len(s):
            n = s[j + 1]
            if n == "n":
                out.append("\n")
                j += 2
                continue
            if n == "t":
                out.append("\t")
                j += 2
                continue
            if n == "r":
                out.append("\r")
                j += 2
                continue
            if n == '"':
                out.append('"')
                j += 2
                continue
            if n == "\\":
                out.append("\\")
                j += 2
                continue
        out.append(c)
        j += 1
    return "".join(out)


def _string_literal(frag):
    """Return the inner text of a po string literal line, or None."""
    frag = frag.strip()
    if len(frag) >= 2 and frag.startswith('"') and frag.endswith('"'):
        return frag[1:-1]
    return None


def parse_po(path):
    """Parse a .po file.

    Returns (entries, header) where entries is a list of PoEntry (the first
    entry, with msgid == '', is the header — also returned separately as a
    dict) and header is that dict ("Plural-Forms: ..." etc.).

    Tolerates CRLF/CR line endings.  Raises ConverterError on malformed
    files.
    """
    try:
        with open(path, "rb") as f:
            raw = f.read()
    except OSError as e:
        raise ConverterError("cannot read po file %s: %s" % (path, e))
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as e:
        raise ConverterError("po file %s is not valid UTF-8: %s" % (path, e))
    lines = text.split("\n")
    # CRLF/CR tolerance: strip trailing \r from physical lines.  A literal
    # carriage return inside a po string is escaped as \r, never raw.
    lines = [ln[:-1] if ln.endswith("\r") else ln for ln in lines]

    entries = []

    def collect(start, pending_flags):
        msgid_frags = []
        plural_frags = []
        msgstrs = []
        cur = None
        flags = set(pending_flags)
        obsolete = False
        i = start
        while i < len(lines):
            line = lines[i].rstrip("\r")
            if line.startswith("#"):
                if line.startswith("#,"):
                    flags |= {f.strip() for f in line[2:].split(",")}
                elif line.startswith("#~"):
                    obsolete = True
                i += 1
                continue
            m = MSGID_RE.match(line)
            if m and cur is None:
                obsolete = obsolete or m.group(1) is not None
                v = _string_literal(m.group(2))
                if v is None:
                    raise ConverterError("%s:%d: malformed msgid line" % (path, i + 1))
                cur = "msgid"
                msgid_frags.append(v)
                i += 1
                continue
            m = MSGID_PLURAL_RE.match(line)
            if m:
                v = _string_literal(m.group(2))
                if v is None:
                    raise ConverterError("%s:%d: malformed msgid_plural line" % (path, i + 1))
                cur = "plural"
                plural_frags.append(v)
                i += 1
                continue
            m = MSGSTR_RE.match(line)
            if m:
                v = _string_literal(m.group(3))
                if v is None:
                    raise ConverterError("%s:%d: malformed msgstr line" % (path, i + 1))
                cur = "msgstr"
                msgstrs.append(v)
                i += 1
                continue
            if line.startswith('"'):
                v = _string_literal(line)
                if v is None:
                    raise ConverterError("%s:%d: malformed string continuation" % (path, i + 1))
                if cur == "msgid":
                    msgid_frags.append(v)
                elif cur == "plural":
                    plural_frags.append(v)
                elif cur == "msgstr":
                    msgstrs[-1] += v
                else:
                    raise ConverterError("%s:%d: string before msgid" % (path, i + 1))
                i += 1
                continue
            break
        msgid = _po_unescape("".join(msgid_frags))
        plural = _po_unescape("".join(plural_frags)) if plural_frags else None
        strs = [_po_unescape(s) for s in msgstrs]
        return PoEntry(msgid, plural, strs, flags, obsolete), i

    i = 0
    pending_flags = set()
    while i < len(lines):
        line = lines[i].rstrip("\r")
        if line == "":
            i += 1
            continue
        if line.startswith("#,"):
            pending_flags |= {f.strip() for f in line[2:].split(",")}
            i += 1
            continue
        if line.startswith("#~"):
            entry, i = collect(i, pending_flags)
            pending_flags = set()
            entries.append(entry)
            continue
        if MSGID_RE.match(line):
            entry, i = collect(i, pending_flags)
            pending_flags = set()
            entries.append(entry)
            continue
        if line.startswith("#"):
            # translator/reference comments — not needed for matching
            i += 1
            continue
        raise ConverterError("%s:%d: unexpected line in po file: %r" % (path, i + 1, line[:60]))

    header = {}
    if entries and entries[0].msgid == "":
        for part in entries[0].msgstrs:
            for ln in part.split("\n"):
                if ":" in ln:
                    k, v = ln.split(":", 1)
                    header[k.strip()] = v.strip()
    return entries, header


def canonicalize(s):
    """Canonical form used to match a .ts source string against a .po msgid.

    Folds \\r\\n / \\r to \\n and treats U+2026 ("…") and "..." as equal.
    """
    s = s.replace("\r\n", "\n").replace("\r", "\n")
    return s.replace("\u2026", "...")


def sanitize_output(s):
    """Clean a po translation before it is written into a .ts file."""
    return s.replace("\r\n", "\n").replace("\r", "\n")


def build_map(entries):
    """Build msgid(canonical) -> PoEntry for non-obsolete, non-accelerator entries.

    Preference order on duplicate msgids: non-fuzzy+non-empty, then non-empty,
    then non-fuzzy, then first come.  Returns (map, duplicates).
    """
    map_ = {}
    duplicates = 0
    for e in entries:
        if e.obsolete or e.msgid == "":
            continue
        if ACCELERATOR_RE.match(e.msgid):
            continue
        key = canonicalize(e.msgid)
        if key not in map_:
            map_[key] = e
            continue
        duplicates += 1
        old = map_[key]
        new_better = (not e.is_empty, not e.is_fuzzy) > (not old.is_empty, not old.is_fuzzy)
        if new_better:
            map_[key] = e
    return map_, duplicates


# ---------------------------------------------------------------------------
# .ts writing (byte-compatible with lupdate6 output: UTF-8, LF, 4-space indent,
# & < > " ' escaped in text, explicit close tags)
# ---------------------------------------------------------------------------

def _esc_text(s):
    return (
        s.replace("&", "&amp;")
        .replace("<", "&lt;")
        .replace(">", "&gt;")
        .replace('"', "&quot;")
        .replace("'", "&apos;")
    )


def _esc_attr(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def _serialize(elem, level, out, top=False):
    indent = "    " * level
    attrs = "".join(
        ' %s="%s"' % (k, _esc_attr(v)) for k, v in elem.attrib.items()
    )
    children = list(elem)
    if not children:
        text = elem.text or ""
        if text == "":
            out.append("%s<%s%s></%s>" % (indent, elem.tag, attrs, elem.tag))
        else:
            out.append("%s<%s%s>%s</%s>" % (indent, elem.tag, attrs, _esc_text(text), elem.tag))
        return
    if elem.tag == "translation":
        # <translation> children (plural <numerusform> forms) stay inline on
        # one line: line breaks around an indented child would leave
        # translation.text holding that whitespace after a re-parse, which
        # the honesty checks reject for unfinished entries.
        inline = "".join(
            "<%s>%s</%s>" % (ch.tag, _esc_text(ch.text or ""), ch.tag)
            for ch in children
        )
        out.append("%s<%s%s>%s</%s>" % (indent, elem.tag, attrs, inline, elem.tag))
        return
    out.append("%s<%s%s>" % (indent, elem.tag, attrs))
    # lupdate does not indent <context> below <TS>: children of the root
    # element stay on the root's own level.
    child_level = level if top else level + 1
    for ch in children:
        _serialize(ch, child_level, out)
    out.append("%s</%s>" % (indent, elem.tag))


def write_ts(root, path):
    out = ['<?xml version="1.0" encoding="utf-8"?>', "<!DOCTYPE TS>"]
    _serialize(root, 0, out, top=True)
    data = "\n".join(out) + "\n"
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(data)


# ---------------------------------------------------------------------------
# po -> ts conversion
# ---------------------------------------------------------------------------

class PoStats:
    """Counters for one po -> ts import run."""

    def __init__(self, lang, po_path, ts_path):
        self.lang = lang
        self.po_path = po_path
        self.ts_path = ts_path
        self.ts_messages = 0
        self.translated = 0          # finished translations after the run
        self.filled_now = 0          # translations written from the po this run
        self.kept_existing = 0       # already-finished translations left alone
        self.fuzzy_skipped = 0       # po entry matched but fuzzy
        self.po_untranslated = 0     # po entry matched but msgstr empty
        self.unmatched = 0           # no po entry for this source string
        self.plural_adapted = 0      # numerus<->singular adaptation
        self.po_entries = 0          # entries in the po (incl. header)
        self.po_accelerator = 0      # accelerator-key pseudo entries
        self.po_obsolete = 0         # obsolete (#~) entries
        self.po_duplicates = 0      # duplicate msgids
        self.po_matched_entries = 0  # distinct upstream entries used
        self.po_nplurals = None
        self.unmatched_samples = []  # (context, source)

    @property
    def coverage_pct(self):
        if self.ts_messages == 0:
            return 0.0
        return 100.0 * self.translated / self.ts_messages


def _remove_todo_comments(message):
    for c in message.findall("translatorcomment"):
        if (c.text or "").startswith(TODO_PREFIX):
            message.remove(c)


def _set_unfinished(message, translation, reason):
    translation.attrib.clear()
    translation.attrib["type"] = "unfinished"
    translation.text = ""
    for child in list(translation):
        translation.remove(child)
    if message.get("numerus") == "yes":
        # A numerus message must keep at least one <numerusform> element
        # (Qt Linguist and the ts-validity test expect the plural form
        # container even for unfinished translations).
        ET.SubElement(translation, "numerusform")
    comment = ET.Element("translatorcomment")
    comment.text = "TODO: " + reason
    source = message.find("source")
    idx = list(message).index(source) + 1 if source is not None else 0
    message.insert(idx, comment)


def _apply_singular(translation, text):
    translation.attrib.pop("type", None)
    for child in list(translation):
        translation.remove(child)
    translation.text = text


def _apply_numerus(translation, forms, default_count):
    """Write <numerusform> elements (one per plural form)."""
    translation.attrib.pop("type", None)
    for child in list(translation):
        translation.remove(child)
    translation.text = None
    if not forms:
        forms = [""] * default_count
    for value in forms:
        node = ET.SubElement(translation, "numerusform")
        node.text = value


def convert_file(po_path, ts_path, lang=None, keep_existing=False, verbose=True):
    """Import one .po file into one .ts catalog.  Rewrites the .ts in place.

    Returns a PoStats object.
    """
    entries, header = parse_po(po_path)
    map_, duplicates = build_map(entries)
    nplurals = None
    m = re.search(r"nplurals\s*=\s*(\d+)", header.get("Plural-Forms", ""))
    if m:
        nplurals = int(m.group(1))

    try:
        tree = ET.parse(ts_path)
    except (OSError, ET.ParseError) as e:
        raise ConverterError("cannot parse ts file %s: %s" % (ts_path, e))
    root = tree.getroot()
    if root.tag != "TS":
        raise ConverterError("%s: root element is <%s>, expected <TS>" % (ts_path, root.tag))

    stats = PoStats(lang or os.path.splitext(os.path.basename(ts_path))[0], po_path, ts_path)
    stats.po_entries = len(entries)
    stats.po_accelerator = sum(1 for e in entries if not e.obsolete and e.msgid and ACCELERATOR_RE.match(e.msgid))
    stats.po_obsolete = sum(1 for e in entries if e.obsolete)
    stats.po_duplicates = duplicates
    stats.po_nplurals = nplurals

    used_keys = set()

    for context in root.findall("context"):
        cname = context.findtext("name") or ""
        for message in context.findall("message"):
            stats.ts_messages += 1
            source = message.findtext("source")
            if source is None:
                raise ConverterError("%s: <message> without <source> in context %r" % (ts_path, cname))
            _remove_todo_comments(message)
            translation = message.find("translation")
            if translation is None:
                translation = ET.SubElement(message, "translation")

            is_numerus = message.get("numerus") == "yes"
            existing_forms = translation.findall("numerusform")
            existing_finished = "type" not in translation.attrib and (
                (is_numerus and any((nf.text or "").strip() for nf in existing_forms))
                or (not is_numerus and (translation.text or "").strip() != "")
            )
            if keep_existing and existing_finished:
                stats.kept_existing += 1
                stats.translated += 1
                continue

            entry = map_.get(canonicalize(source))
            if entry is None:
                stats.unmatched += 1
                if len(stats.unmatched_samples) < 40:
                    stats.unmatched_samples.append((cname, source))
                _set_unfinished(message, translation, "no upstream .po match for this source string")
                continue
            used_keys.add(canonicalize(source))
            if entry.is_fuzzy:
                stats.fuzzy_skipped += 1
                _set_unfinished(message, translation, "upstream .po entry is fuzzy — needs review")
                continue
            if entry.is_empty:
                stats.po_untranslated += 1
                _set_unfinished(message, translation, "untranslated in the upstream .po file")
                continue

            forms = [sanitize_output(f) for f in entry.msgstrs]
            if is_numerus:
                if entry.msgid_plural is not None:
                    _apply_numerus(translation, forms, nplurals or len(forms))
                else:
                    # Singular po entry filling a numerus message: use the one
                    # form for every plural form of the target language.
                    count = len(existing_forms) or nplurals or 1
                    _apply_numerus(translation, forms * count, count)
                    stats.plural_adapted += 1
            else:
                if entry.msgid_plural is not None:
                    _apply_singular(translation, forms[0] if forms else "")
                    stats.plural_adapted += 1
                else:
                    _apply_singular(translation, forms[0] if forms else "")
            stats.filled_now += 1
            stats.translated += 1

    stats.po_matched_entries = len(used_keys)

    if lang and not root.get("language"):
        root.set("language", lang)

    write_ts(root, ts_path)
    if verbose:
        print(
            "%s: %d/%d translated (%.1f%%), fuzzy-skipped %d, po-untranslated %d, "
            "unmatched %d (po: %d entries, %d accelerator, %d obsolete, %d duplicates)"
            % (
                stats.lang,
                stats.translated,
                stats.ts_messages,
                stats.coverage_pct,
                stats.fuzzy_skipped,
                stats.po_untranslated,
                stats.unmatched,
                stats.po_entries,
                stats.po_accelerator,
                stats.po_obsolete,
                stats.po_duplicates,
            )
        )
    return stats


# ---------------------------------------------------------------------------
# coverage report
# ---------------------------------------------------------------------------

def _fmt_pct(v):
    return "%.1f%%" % v


def write_report(stats_list, path, template_note):
    """Write the COVERAGE.md report (full overwrite)."""
    lines = []
    lines.append("# Translation coverage (generated)")
    lines.append("")
    lines.append("> Generated by `scripts/po2ts.py` — do not edit by hand.")
    lines.append("> Regenerated by the `import_po` CMake target; commit together with the `ts/` files.")
    lines.append("")
    lines.append(template_note)
    lines.append("")
    lines.append("| Language | Messages | Translated | Fuzzy skipped | Untranslated upstream | No upstream match | Coverage |")
    lines.append("|---|---|---|---|---|---|---|")
    for s in stats_list:
        lines.append(
            "| %s | %d | %d | %d | %d | %d | %s |"
            % (s.lang, s.ts_messages, s.translated, s.fuzzy_skipped, s.po_untranslated, s.unmatched, _fmt_pct(s.coverage_pct))
        )
    lines.append("")
    for s in stats_list:
        po_unused = s.po_entries - s.po_accelerator - s.po_obsolete - 1 - s.po_matched_entries
        lines.append("## %s — `Languages/Tortoise_%s.po` → `ts/tortoisegit_%s.ts`" % (s.lang, s.lang, s.lang))
        lines.append("")
        lines.append("- port messages: %d; translated from upstream: %d (%s coverage)" % (s.ts_messages, s.translated, _fmt_pct(s.coverage_pct)))
        lines.append("- untranslated port strings: %d (marked `unfinished` + TODO in the .ts file)" % (s.ts_messages - s.translated))
        lines.append("  - fuzzy upstream entries skipped: %d" % s.fuzzy_skipped)
        lines.append("  - untranslated upstream entries: %d" % s.po_untranslated)
        lines.append("  - no upstream counterpart: %d" % s.unmatched)
        if s.plural_adapted:
            lines.append("  - plural-form adaptations: %d" % s.plural_adapted)
        if s.po_nplurals:
            lines.append("- upstream plural forms (nplurals): %d" % s.po_nplurals)
        lines.append(
            "- upstream po entries: %d (%d accelerator-only, %d obsolete, %d duplicates); "
            "used by the port: %d; not used by the port: %d"
            % (s.po_entries, s.po_accelerator, s.po_obsolete, s.po_duplicates, s.po_matched_entries, po_unused)
        )
        if s.unmatched_samples:
            lines.append("- sample of port strings without an upstream counterpart:")
            for cname, src in s.unmatched_samples[:25]:
                text = src.replace("\n", "\\n")
                if len(text) > 80:
                    text = text[:77] + "..."
                lines.append("  - `%s`: %s" % (cname, text))
            if s.unmatched > len(s.unmatched_samples):
                lines.append("  - … %d more — see the TODO markers in the .ts file" % (s.unmatched - len(s.unmatched_samples)))
        lines.append("")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="po2ts.py",
        description="Import upstream TortoiseGit .po translations into the port's Qt .ts catalogs.",
    )
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--po", help="single-file mode: path to Tortoise_<lang>.po")
    mode.add_argument("--po-dir", help="batch mode: directory containing Tortoise_<lang>.po files")
    parser.add_argument("--ts", help="single-file mode: path to tortoisegit_<lang>.ts (rewritten in place)")
    parser.add_argument("--ts-dir", help="batch mode: directory containing tortoisegit_<lang>.ts files")
    parser.add_argument("--lang", help="single-file mode: language code (e.g. de)")
    parser.add_argument(
        "--languages",
        nargs="+",
        metavar="LANG",
        help="batch mode: language codes to import (e.g. de es fr ru)",
    )
    parser.add_argument("--report", metavar="FILE.md", help="write the coverage report to this file")
    parser.add_argument(
        "--keep-existing",
        action="store_true",
        help="keep already-finished .ts translations; only fill unfinished ones",
    )
    parser.add_argument(
        "--template-note",
        default="",
        help="one-line note about the lupdate template, used in the report header",
    )
    args = parser.parse_args(argv)

    try:
        if args.po:
            if not args.ts:
                parser.error("--ts is required in single-file mode")
            lang = args.lang or os.path.splitext(os.path.basename(args.ts))[0].replace("tortoisegit_", "")
            stats_list = [convert_file(args.po, args.ts, lang=lang, keep_existing=args.keep_existing)]
            if args.report:
                write_report(stats_list, args.report, args.template_note or "Template: %s" % args.ts)
        else:
            if not (args.ts_dir and args.languages):
                parser.error("batch mode requires --ts-dir and --languages")
            if not os.path.isdir(args.po_dir):
                raise ConverterError("po directory not found: %s" % args.po_dir)
            stats_list = []
            for lang in args.languages:
                po = os.path.join(args.po_dir, "Tortoise_%s.po" % lang)
                ts = os.path.join(args.ts_dir, "tortoisegit_%s.ts" % lang)
                if not os.path.isfile(po):
                    raise ConverterError("no upstream po file for language %r: %s" % (lang, po))
                if not os.path.isfile(ts):
                    raise ConverterError("no ts catalog for language %r: %s (run lupdate/update_ts first)" % (lang, ts))
                stats_list.append(convert_file(po, ts, lang=lang, keep_existing=args.keep_existing))
            if args.report:
                write_report(stats_list, args.report, args.template_note or "")
        return 0
    except ConverterError as e:
        print("po2ts: error: %s" % e, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
