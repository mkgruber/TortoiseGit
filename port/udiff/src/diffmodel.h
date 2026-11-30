#pragma once

// DiffModel — headless unified-diff parser for tortoiseudiff.
//
// This class has no widget dependency: it can be linked into any tool or test
// binary and fed a diff as plain text (see TASK-PHASE2: "the parsing lives in
// a separate DiffModel class (no widget dependency — headless-testable)").
//
// Supported input (robust against malformed/truncated content — parsing never
// throws or crashes; problems are reported through `issues`):
//   * git-style multi-file diffs   (diff --git / index / --- a / +++ b / @@)
//   * plain `diff -u` headers      (--- path<TAB>timestamp, +++ path)
//   * binary markers               (Binary files ... differ, GIT binary patch)
//   * hunks without a file header  (kept in a synthetic "(no file header)" file)
//   * unrecognized content        (kept in a synthetic "(unrecognized lines)"
//                                  file so nothing the user sees is dropped)
//
// Line numbers: every content line carries its 1-based old/new line number
// (per the hunk headers), or -1 where not applicable.

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace udiff {

enum class LineKind {
    Context,     ///< ' ' context line (present in old and new file)
    Added,       ///< '+' line (new file only)
    Removed,     ///< '-' line (old file only)
    HunkHeader,  ///< '@@ -a,b +c,d @@ ...' line
    FileHeader,  ///< '--- path' / '+++ path' / 'diff ...' lines
    Meta,        ///< index/mode/rename/... preamble and '\ No newline' lines
    Plain,       ///< unrecognized line kept for display
};

struct DiffLine {
    LineKind kind = LineKind::Plain;
    QString text;          ///< original line without the trailing newline
    int oldNumber = -1;    ///< 1-based old-file line number, -1 if N/A
    int newNumber = -1;    ///< 1-based new-file line number, -1 if N/A
};

struct Hunk {
    QString header;        ///< full '@@ ... @@' line
    QString sectionHeading;///< trailing function context after the second @@
    int oldStart = 0;
    int oldCount = 0;
    int newStart = 0;
    int newCount = 0;
    QVector<DiffLine> lines; ///< lines[0] is the HunkHeader line itself
};

struct FileDiff {
    QString oldPath;        ///< raw path from '---' or the diff command line
    QString newPath;        ///< raw path from '+++' or the diff command line
    QString displayPath;   ///< human-readable, computed by the parser
    bool isBinary = false;  ///< "Binary files ... differ" / GIT binary patch
    bool isRename = false;  ///< rename/copy or differing a/ b/ paths
    bool synthetic = false; ///< created for content outside any file header
    bool oldIsDevNull = false; ///< old side is /dev/null (new file)
    bool newIsDevNull = false; ///< new side is /dev/null (deleted file)
    bool newFileMode = false;
    bool deletedFileMode = false;
    QString renameFrom;
    QString renameTo;
    QVector<DiffLine> headerLines; ///< preamble before the first hunk
    QVector<Hunk> hunks;

    int lineCount() const
    {
        int n = headerLines.size();
        for (const Hunk &h : hunks)
            n += h.lines.size();
        return n;
    }
};

class DiffModel
{
public:
    /// Cap on the number of collected issue strings (further ones are counted
    /// and summarized; a pathological input cannot balloon the issue list).
    enum { MaxIssues = 50 };

    /// Parse a diff. CRLF line endings are tolerated. Invalid UTF-8 bytes
    /// become replacement characters (the diff text is only ever displayed).
    static DiffModel parse(const QString &text);
    static DiffModel parse(const QByteArray &raw);

    /// Parsed file sections, in input order.
    QVector<FileDiff> files;
    /// Human-readable parse problems ("line N: ..."), capped at MaxIssues.
    QStringList issues;

    bool isEmpty() const { return files.isEmpty(); }
    int fileCount() const { return files.size(); }
    int hunkCount() const;
    int lineCount() const;
};

} // namespace udiff
