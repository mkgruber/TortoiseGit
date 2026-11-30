#pragma once

// Embedded `git blame --porcelain` sample used by `--selftest` when no file
// argument is given (and by the widget tests): it exercises every format
// feature without needing a git repository —
//   * a boundary root commit ("boundary" header),
//   * a rename source ("previous <sha> <file>"),
//   * a multi-line blame entry (4th group-size field + continuation groups
//     with only two numbers),
//   * two timezones, and per-commit filenames.
// It mirrors the byte layout captured from real `git blame --porcelain`
// (git 2.47); shas are synthetic.

namespace blame {

const char kSamplePorcelain[] =
    "1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d 1 1 2\n"
    "author Alice Dev\n"
    "author-mail <alice@example.com>\n"
    "author-time 1709280000\n"
    "author-tz +0200\n"
    "committer Alice Dev\n"
    "committer-mail <alice@example.com>\n"
    "committer-time 1709280000\n"
    "committer-tz +0200\n"
    "summary initial: two lines\n"
    "boundary\n"
    "filename file.txt\n"
    "\talpha\n"
    "1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d 2 2\n"
    "\tbeta\n"
    "cc0d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d 3 3 3\n"
    "author Bob Builder\n"
    "author-mail <bob@example.com>\n"
    "author-time 1712079000\n"
    "author-tz -0500\n"
    "committer Bob Builder\n"
    "committer-mail <bob@example.com>\n"
    "committer-time 1712079000\n"
    "committer-tz -0500\n"
    "summary append three lines\n"
    "previous 1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d file.txt\n"
    "filename file.txt\n"
    "\tnew line three\n"
    "cc0d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d 4 4\n"
    "\tline four\n"
    "cc0d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d 5 5\n"
    "\tline five\n";

} // namespace blame
