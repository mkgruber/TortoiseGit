#!/usr/bin/env python3
"""Equivalence checker: `tgitcache status` JSON vs fresh `git status --porcelain=v2 -z`.

Usage:
    porcelain_check.py <repo_dir> <status_json_file>

Compares the daemon's porcelain-v2-equivalent JSON (contract ROADMAP-PHASE2
md 5.2 — same shape as `tgit status --porcelain`) against a freshly parsed
`git status --porcelain=v2 -z --untracked-files=all`. Exits 0 when the two
carry identical information, 1 with a printed diff otherwise.

Known representation differences (documented, by design):
* git detects staged renames by default (status.renames) and emits "2 R"
  records. The daemon — like `tgit status`, libtgitcore and upstream
  TGitCache on libgit2 — reports a staged rename as the equivalent
  delete+add pair, so git "2 R" records are expanded into D <orig> plus
  A <path> before comparison.
* git's porcelain v2 prints two records for "staged delete + file kept in
  the worktree" (`git rm --cached` of a modified file): one "1 D" record
  and one "?" untracked record for the same path. The daemon — like
  `tgit status` — combines them into a single "D?" entry; the checker
  merges the git-side pair before comparison.
* git's unmerged "u" records carry stage-specific XY codes (AA, DU, ...);
  the daemon reports conflicts as "UU" (libgit2 GIT_DELTA_CONFLICTED),
  matching `tgit status --porcelain`. Unmerged records are normalized
  to U/U before comparison.
* git's porcelain v2 marks an unchanged side with '.', the daemon uses
  ' ' (space) — normalized like libtgitcore's own parser.
"""

import json
import subprocess
import sys


def git_porcelain_entries(repo_dir):
    """Runs git status --porcelain=v2 -z and returns normalized entries."""
    proc = subprocess.run(
        ["git", "-C", repo_dir, "status", "--porcelain=v2", "-z",
         "--untracked-files=all"],
        check=True, capture_output=True,
    )
    tokens = proc.stdout.split(b"\0")
    entries = []
    index = 0
    while index < len(tokens):
        token = tokens[index].decode("utf-8", "surrogateescape")
        if not token:
            index += 1
            continue
        record = token.split(" ")
        kind = record[0]
        if kind == "1":
            # 1 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <path>
            x, y = _xy(record[1])
            entries.append(_entry(record[8], x, y))
        elif kind == "2":
            # 2 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <X><score> <path> NUL <origPath>
            x, y = _xy(record[1])
            path = record[9]
            orig = tokens[index + 1].decode("utf-8", "surrogateescape") \
                if index + 1 < len(tokens) else ""
            index += 1
            if "R" in record[8]:
                # staged rename: the daemon reports the delete+add pair,
                # keeping the worktree state (y) of the new path
                entries.append(_entry(orig, "D", " "))
                entries.append(_entry(path, "A", y))
            else:
                entries.append(_entry(path, x, y))
        elif kind == "u":
            # u <XY> <sub> <m1> <m2> <m3> <mW> <h1> <h2> <h3> <path>
            entries.append(_entry(record[10], "U", "U", unmerged=True))
        elif kind in ("?", "!"):
            entries.append(_entry(record[1], kind, kind))
        else:
            raise SystemExit(f"unexpected porcelain record: {token!r}")
        index += 1

    return _merge_split_deletes(entries)


def _merge_split_deletes(entries):
    """Merges git's "staged delete + untracked worktree copy" pair.

    git porcelain v2 prints "1 D <path>" and "? <path>" separately; the
    daemon (libgit2, like `tgit status`) reports one combined "D?" entry.
    """
    untracked = {e[0] for e in entries if e[1] == "?" and e[2] == "?"}
    merged = []
    for entry in entries:
        if entry[1] == "D" and entry[2] == " " and entry[0] in untracked:
            # staged deletion whose file still exists untracked
            merged.append(_entry(entry[0], "D", "?"))
        elif entry[1] == "?" and entry[2] == "?" and entry[0] in {e[0] for e in entries if e[1] == "D" and e[2] == " "}:
            continue  # consumed by the merged entry above
        else:
            merged.append(entry)
    return sorted(merged)


def _xy(code):
    """git's '.' means unchanged — the daemon uses a space there."""
    return code[0].replace(".", " "), code[1].replace(".", " ")


def _entry(path, x, y, orig="", unmerged=None):
    if unmerged is None:
        unmerged = x == "U" or y == "U" or (x, y) in (("A", "A"), ("D", "D"))
    staged = x not in (" ", "?", "!")
    return (path, x, y, orig, staged, unmerged)


def daemon_entries(json_path):
    """Parses the tgitcache status output and validates the contract shape."""
    with open(json_path, "r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, list):
        raise SystemExit("status output is not a JSON array")

    entries = []
    for item in data:
        keys = set(item.keys())
        allowed = {"path", "x", "y", "staged", "unmerged"}
        with_orig = allowed | {"origPath"}
        if keys not in (allowed, with_orig):
            raise SystemExit(f"unexpected key set: {sorted(keys)}")
        if not isinstance(item["x"], int) or not isinstance(item["y"], int):
            raise SystemExit("x/y must be integers (ASCII codes)")
        if not isinstance(item["staged"], bool) or not isinstance(item["unmerged"], bool):
            raise SystemExit("staged/unmerged must be booleans")
        entries.append((
            item["path"],
            chr(item["x"]),
            chr(item["y"]),
            item.get("origPath", ""),
            item["staged"],
            item["unmerged"],
        ))
    return sorted(entries)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    repo_dir, json_path = sys.argv[1], sys.argv[2]

    expected = git_porcelain_entries(repo_dir)
    actual = daemon_entries(json_path)

    if expected == actual:
        print(f"equivalence OK ({len(actual)} entries)")
        return 0

    expected_set, actual_set = set(expected), set(actual)
    print("EQUIVALENCE FAILED")
    for missing in sorted(expected_set - actual_set):
        print(f"  missing from cache: {missing}")
    for extra in sorted(actual_set - expected_set):
        print(f"  extra in cache:     {extra}")
    if len(expected) != len(actual) and not (expected_set - actual_set) and not (actual_set - expected_set):
        print("  (same entries, different multiplicity)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
