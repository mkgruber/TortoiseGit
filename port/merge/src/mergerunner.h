#pragma once

// MergeRunner — widget-free access to the git merge engine, plus the
// collision-free conflict marker size selection used by the strict parser.
//
// The port's architecture keeps git as THE merge engine (no vendored diff
// libraries): tortoisemerge shells out to
//   git merge-file -p --diff3 --marker-size=<n>
//       -L <mine> -L <base> -L <theirs> <mine> <base> <theirs>
// and parses the diff3 output (see MergeModel). Verified against git 2.47:
// exit code 0 = clean merge, 1..127 = number of conflicts (truncated),
// 255 = error (missing file, binary input, ...); markers are written with
// the content's line-ending style and carry the -L labels.

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace merge {

struct MergeRunResult
{
    bool ok = false;
    QString error;          ///< human-readable failure reason
    QByteArray rawOutput;  ///< stdout of git merge-file (undecoded bytes)
    int conflictCount = 0; ///< git's exit code — informational; the parsed
                           ///< MergeModel is the authoritative structure
};

class MergeRunner
{
public:
    /// Smallest marker size from {7, 14, 28, 56} such that no input line
    /// starts with that many consecutive '<', '>', '=' or '|' characters
    /// (one trailing '\r' tolerated). Keeps git's markers unambiguous
    /// against marker-looking content lines. Returns 0 when nothing fits
    /// (pathological input — the caller must fail with a clear message).
    static int chooseMarkerSize(const QVector<QStringList> &inputLineSets);

    /// Runs git merge-file on the three files (paths must exist; base may
    /// be a temporary empty file for 2-way mode). Labels are used for the
    /// conflict markers verbatim (-L).
    static MergeRunResult run(const QString &minePath, const QString &basePath,
                              const QString &theirsPath, int markerSize,
                              const QString &mineLabel, const QString &baseLabel,
                              const QString &theirsLabel);
};

} // namespace merge
