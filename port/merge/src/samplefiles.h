#pragma once

// Embedded --selftest sample (no git repository needed — the files are
// written to a temporary directory and merged by the real git merge-file).
// Deliberately contains a line that looks like a conflict marker so every
// selftest run exercises the collision-free marker-size selection
// (marker size 14 for this sample) and the strict parser.

#include <QByteArray>

namespace merge {

inline namespace samplefiles {

inline constexpr const char *kSampleBase =
    "line one\n"
    "======= fake marker line\n"
    "line three\n"
    "line four base\n"
    "line five\n"
    "line six\n";

inline constexpr const char *kSampleMine =
    "line one\n"
    "======= fake marker line\n"
    "line three\n"
    "line four MINE\n"
    "line five\n"
    "line six added by mine\n";

inline constexpr const char *kSampleTheirs =
    "line one\n"
    "======= fake marker line\n"
    "line three\n"
    "line four THEIRS\n"
    "line five\n"
    "line six added by theirs\n";

inline constexpr const char *kSampleBaseName = "sample-base.txt";
inline constexpr const char *kSampleMineName = "sample-mine.txt";
inline constexpr const char *kSampleTheirsName = "sample-theirs.txt";
inline constexpr const char *kSampleMergedName = "sample-merged.txt";

} // namespace samplefiles
} // namespace merge
