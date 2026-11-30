#pragma once

// MergeLoader — widget-free assembly of a MergeSession from the §C1 CLI
// arguments: reads the input files (binary/encoding checks), picks a
// collision-free conflict marker size, runs the git merge engine and
// parses its output. Both the interactive main() and the --selftest hook
// go through this single production path, as do the tests.

#include <QString>

#include "mergemodel.h"

namespace merge {

class MergeLoader
{
public:
    /// Loads the three inputs and merges them.
    ///
    /// twoWay = true: 2-way mode (no base file) — the merge runs against an
    /// empty base, i.e. git union semantics: identical files merge cleanly,
    /// differing files produce conflict block(s) to resolve in the editor.
    /// basePath is ignored in that case.
    ///
    /// Returns false and fills *error when a file is unreadable or binary,
    /// git fails or the merge result cannot be parsed.
    static bool load(const QString &minePath, const QString &basePath,
                     const QString &theirsPath, const QString &mergedPath,
                     bool twoWay, MergeSession *session, QString *error);
};

} // namespace merge
