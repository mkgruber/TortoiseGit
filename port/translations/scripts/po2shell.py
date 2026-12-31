from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

from po2ts import ConverterError, parse_po

LANGUAGE_RE = re.compile(r"^[A-Za-z0-9_-]+(?:@[A-Za-z0-9_-]+)?$")
ACTION_RE = re.compile(r"^Desktop Action tgit-([A-Za-z0-9-]+)$")


class ShellConverterError(Exception):
    pass


def load_labels(path):
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise ShellConverterError("cannot load shell labels %s: %s" % (path, exc)) from exc
    if not isinstance(data, dict):
        raise ShellConverterError("invalid shell label definition: %s" % path)
    domain = data.get("domain")
    commands = data.get("commands")
    if not isinstance(domain, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9-]*", domain) \
            or not isinstance(commands, list) or not commands:
        raise ShellConverterError("invalid shell label definition: %s" % path)
    result = []
    seen = set()
    for item in commands:
        if not isinstance(item, dict):
            raise ShellConverterError("invalid shell command entry in %s" % path)
        command = item.get("command")
        label = item.get("label")
        aliases = item.get("aliases", [])
        if not isinstance(command, str) or not re.fullmatch(r"[a-z0-9-]+", command):
            raise ShellConverterError("invalid shell command identifier: %r" % command)
        if command in seen:
            raise ShellConverterError("duplicate shell command identifier: %s" % command)
        if not isinstance(label, str) or not label or "\n" in label or "\r" in label:
            raise ShellConverterError("invalid label for shell command %s" % command)
        if not isinstance(aliases, list) or any(not isinstance(alias, str) for alias in aliases):
            raise ShellConverterError("invalid aliases for shell command %s" % command)
        seen.add(command)
        result.append({"command": command, "label": label, "aliases": aliases})
    return domain, result


def lookup_key(text):
    text = text.replace("&", "").replace("\u2026", "...").strip()
    while text.endswith("..."):
        text = text[:-3].rstrip()
    return " ".join(text.split()).casefold()


def display_label(text, canonical):
    if any(ord(char) < 32 for char in text):
        return None
    text = text.replace("&", "").replace("\u2026", "...").strip()
    while text.endswith("..."):
        text = text[:-3].rstrip()
    text = " ".join(text.split())
    if not text:
        return None
    return text + ("..." if canonical.endswith("...") else "")


def upstream_lookup(entries):
    lookup = {}
    for entry in entries:
        if entry.obsolete or entry.msgid_plural is not None or entry.is_fuzzy or entry.is_empty:
            continue
        if len(entry.msgstrs) != 1:
            continue
        key = lookup_key(entry.msgid)
        if key and key not in lookup:
            lookup[key] = entry.msgstrs[0]
    return lookup


def translate_entries(commands, entries):
    lookup = upstream_lookup(entries)
    translated = []
    for item in commands:
        canonical = item["label"]
        value = None
        for candidate in [canonical] + item["aliases"]:
            source = lookup.get(lookup_key(candidate))
            if source is None:
                continue
            value = display_label(source, canonical)
            if value is not None:
                break
        translated.append({
            "command": item["command"],
            "msgid": canonical,
            "msgstr": value or "",
            "translated": value is not None,
        })
    return translated


def load_translation(po_path, commands):
    try:
        entries, header = parse_po(str(po_path))
    except ConverterError as exc:
        raise ShellConverterError(str(exc)) from exc
    return translate_entries(commands, entries), header


def po_quote(text):
    return '"%s"' % (text.replace("\\", "\\\\")
                     .replace('"', '\\"')
                     .replace("\t", "\\t")
                     .replace("\r", "\\r")
                     .replace("\n", "\\n"))


def render_po(language, domain, translations, header):
    lines = [
        "msgid \"\"",
        "msgstr \"\"",
        po_quote("Project-Id-Version: TortoiseGit Linux shell\n"),
        po_quote("PO-Revision-Date: %s\n" % header.get("PO-Revision-Date", "1970-01-01 00:00+0000")),
        po_quote("Last-Translator: %s\n" % header.get("Last-Translator", "TortoiseGit contributors")),
        po_quote("Language-Team: %s\n" % header.get("Language-Team", "TortoiseGit")),
        po_quote("MIME-Version: 1.0\n"),
        po_quote("Content-Type: text/plain; charset=UTF-8\n"),
        po_quote("Content-Transfer-Encoding: 8bit\n"),
        po_quote("Language: %s\n" % language),
        po_quote("X-Generator: po2shell.py\n"),
    ]
    for item in translations:
        lines.extend(["", "msgid %s" % po_quote(item["msgid"]),
                      "msgstr %s" % po_quote(item["msgstr"])])
    return "\n".join(lines) + "\n"


def desktop_escape(text):
    return (text.replace("\\", "\\\\")
            .replace("\n", "\\n")
            .replace("\r", "\\r")
            .replace("\t", "\\t"))


def render_desktop(source, commands, catalogs):
    lines = Path(source).read_text(encoding="utf-8").splitlines()
    by_command = {item["command"]: item for item in commands}
    found = set()
    output = []
    section = ""
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            section = stripped[1:-1]
        match = ACTION_RE.fullmatch(section)
        if match and line.startswith("Name["):
            continue
        output.append(line)
        if not match or not line.startswith("Name="):
            continue
        command = match.group(1)
        if command not in by_command:
            raise ShellConverterError("unknown Dolphin action: %s" % command)
        item = by_command[command]
        if line != "Name=%s" % item["label"]:
            raise ShellConverterError("Dolphin label mismatch for %s: %s" % (command, line))
        found.add(command)
        for language, translations, _header in catalogs:
            translation = next(entry for entry in translations
                               if entry["command"] == command)
            value = translation["msgstr"] or item["label"]
            output.append("Name[%s]=%s" % (language, desktop_escape(value)))
    missing = set(by_command) - found
    if missing:
        raise ShellConverterError("Dolphin actions missing: %s" % ", ".join(sorted(missing)))
    return "\n".join(output) + "\n"


def compile_po(po_path, mo_path, msgfmt):
    mo_path.parent.mkdir(parents=True, exist_ok=True)
    result = subprocess.run(
        [msgfmt, "--check", "--output-file", str(mo_path), str(po_path)],
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        raise ShellConverterError("msgfmt failed for %s:\n%s%s" %
                                  (po_path, result.stdout, result.stderr))
    if result.stderr:
        sys.stderr.write(result.stderr)


def generate(args):
    domain, commands = load_labels(args.labels)
    output_dir = Path(args.output_dir)
    po_dir = output_dir / "po"
    mo_dir = output_dir / "mo"
    po_dir.mkdir(parents=True, exist_ok=True)
    catalogs = []
    for language in args.languages:
        if not LANGUAGE_RE.fullmatch(language):
            raise ShellConverterError("invalid language code: %s" % language)
        po_path = Path(args.po_dir) / ("Tortoise_%s.po" % language)
        translations, header = load_translation(po_path, commands)
        catalogs.append((language, translations, header))
        generated_po = po_dir / ("%s_%s.po" % (domain, language))
        generated_po.write_text(render_po(language, domain, translations, header),
                                encoding="utf-8", newline="\n")
        if not args.skip_mo:
            mo_path = mo_dir / language / "LC_MESSAGES" / (domain + ".mo")
            compile_po(generated_po, mo_path, args.msgfmt)
    if args.desktop_file:
        desktop = Path(args.desktop_file)
        desktop.write_text(render_desktop(desktop, commands, catalogs),
                           encoding="utf-8", newline="\n")
    return catalogs


def parse_args(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--labels", required=True)
    parser.add_argument("--po-dir", required=True)
    parser.add_argument("--output-dir", required=True)
    parser.add_argument("--languages", nargs="+", required=True)
    parser.add_argument("--msgfmt", default=shutil.which("msgfmt") or "msgfmt")
    parser.add_argument("--desktop-file")
    parser.add_argument("--skip-mo", action="store_true")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    try:
        catalogs = generate(args)
    except (OSError, ShellConverterError) as exc:
        print("po2shell: %s" % exc, file=sys.stderr)
        return 2
    matched = sum(item["translated"] for _lang, items, _header in catalogs for item in items)
    total = sum(len(items) for _lang, items, _header in catalogs)
    print("po2shell: %d/%d shell labels translated; English fallback for the rest" %
          (matched, total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
