#pragma once

// BlameModel — headless `git blame --porcelain` parser for tortoiseblame.
//
// This class has no widget or git dependency: it turns the raw bytes of
//   git blame --porcelain [<rev>] -- <file>
// into per-line entries (line number, sha, author, date, summary, text)
// plus a map of full commit details, and it is robust against malformed,
// truncated or binary content — parsing never throws or crashes; problems
// are collected in `issues` (capped, with an overflow counter).
//
// The porcelain format as emitted by git (verified against git 2.47):
//   <full-hex-sha> <orig-line> <final-line> [<num-lines>]
//   <header lines: author / author-mail / author-time / author-tz /
//    committer* / summary / boundary / previous <sha> <file> / filename>
//   \t<line content>
// The commit header is emitted once per commit (first appearance); repeat
// groups carry no header at all. The first group line of a blame entry
// carries a 4th "entry size" field; subsequent lines of the same entry are
// separate group lines with only two numbers. Every group line is followed
// by exactly one content line (leading TAB stripped). Uncommitted lines
// carry the all-zero sha ("Not Committed Yet") — surfaced as the
// FakeAncestor marker. Boundary commits (blame range edge, typically the
// root commit of the repository) are marked via the `boundary` header.
//
// Lines are sorted by final line number; non-contiguous or duplicated line
// numbers (corrupt output) are reported as issues.

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

namespace blame {

struct CommitInfo
{
    QString sha;                ///< full hex sha; all-zero for uncommitted lines
    QString author;
    QString authorMail;        ///< angle brackets stripped
    qint64 authorTime = 0;     ///< unix seconds (author-time)
    QString authorTz;          ///< e.g. "+0200" / "-0500"
    QString committer;
    QString committerMail;
    qint64 committerTime = 0;
    QString committerTz;
    QString summary;
    QString filename;          ///< last filename seen for this sha
    bool boundary = false;     ///< "boundary" header (range edge commit)
    bool fakeAncestor = false; ///< all-zero sha: line not in any commit
    bool hasPrevious = false;  ///< "previous <sha> <file>" seen (rename source)
    QString previousSha;
    QString previousFile;

    QString shortSha(int length = 8) const;
    QString authorDateShort() const;  ///< "yyyy-MM-dd HH:mm" in the author tz
    QString authorDateFull() const;   ///< "yyyy-MM-dd HH:mm:ss <tz>"
    QString committerDateFull() const;
};

struct BlameLine
{
    int lineNumber = 0;        ///< 1-based final line number in the file
    int origLineNumber = 0;    ///< 1-based line number in the commit's version
    int groupSize = 0;         ///< blame entry size (4th header field, metadata)
    QString sha;               ///< full hex sha of the line's commit
    QString text;              ///< file content (NUL bytes stripped, CR stripped)
    // Denormalized commit data (filled in by parse()) for cheap column access.
    QString author;
    QString authorMail;
    QString summary;
    qint64 authorTime = 0;
    QString authorTz;
    bool boundary = false;
    bool fakeAncestor = false;
};

class BlameModel
{
public:
    /// Cap on the number of collected issue strings (mirrors port/udiff).
    enum { MaxIssues = 50 };

    /// Parses raw `git blame --porcelain` output. Never crashes; malformed
    /// content is reported through `issues` and whatever could be salvaged
    /// stays in `lines`.
    static BlameModel parse(const QByteArray &porcelainOutput);

    QVector<BlameLine> lines;           ///< sorted by lineNumber
    QHash<QString, CommitInfo> commits; ///< full sha -> commit details

    QStringList issues;                 ///< capped at MaxIssues
    int droppedIssues = 0;               ///< issues beyond the cap (count only)

    bool isEmpty() const { return lines.isEmpty(); }
    int lineCount() const { return lines.size(); }
    int commitCount() const { return commits.size(); }
    /// Shas in first-appearance order (deterministic; used for dumps/tests).
    QVector<QString> shaOrder() const;

    const CommitInfo *commitForSha(const QString &sha) const;
    /// Commit info for lines[index]; nullptr if unknown (should not happen).
    const CommitInfo *commitForLine(int index) const;

    /// All-zero sha ("Not Committed Yet" / fake ancestor).
    static bool isZeroSha(const QString &sha);
    /// Formats unix seconds in the given "+HHMM"/"-HHMM" tz offset:
    /// "yyyy-MM-dd HH:mm[:ss][ <tz>]". Unknown offsets are treated as UTC.
    static QString formatDate(qint64 timeSecs, const QString &tz,
                             bool withSeconds = false, bool withTz = false);
};

} // namespace blame
