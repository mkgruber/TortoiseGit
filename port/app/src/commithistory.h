#pragma once

#include <QString>
#include <QStringList>

// Persistent commit-message history for the Commit dialog (phase 2).
//
// Messages are kept in a plain-text file under QStandardPaths
// AppConfigLocation ("~/.config/tortoisegit/commit-history.txt" on Linux),
// most recent first, one message per block separated by a blank line — so
// multi-line messages survive. The last CommitHistory::MaxEntries messages
// are kept. The file path can be overridden for tests.
class CommitHistory
{
public:
    static constexpr int MaxEntries = 25;

    static QString defaultFilePath();

    // Reads the history file (most recent first). A missing file is an empty
    // history, not an error.
    static QStringList load(const QString &filePath = QString());

    // Prepends the message (moving it to the front if already present) and
    // truncates the list to MaxEntries.
    static void append(const QString &message, const QString &filePath = QString());
};
