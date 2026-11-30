#include "diffmodel.h"

#include <QRegularExpression>

namespace udiff {
namespace {

const QRegularExpression &hunkHeaderRegex()
{
    // "@@ -l,s +l,s @@ optional section heading"  (counts default to 1)
    static const QRegularExpression re(
        QStringLiteral("^@@ -([0-9]+)(?:,([0-9]+))? \\+([0-9]+)(?:,([0-9]+))? @@ ?(.*)$"));
    return re;
}

const QRegularExpression &summaryRegex()
{
    // git stat trailer, e.g. " 1 file changed, 2 insertions(+), 1 deletion(-)"
    static const QRegularExpression re(QStringLiteral("^[[:space:]]*[0-9]+ files? changed(,|$)"));
    return re;
}

bool looksLikeHunkHeader(const QString &line)
{
    return hunkHeaderRegex().match(line).hasMatch();
}

bool isFilePair(const QStringList &lines, int i)
{
    return i + 1 < lines.size()
        && lines.at(i).startsWith(QLatin1String("--- "))
        && lines.at(i + 1).startsWith(QLatin1String("+++ "));
}

QString stripQuotes(QString p)
{
    if (p.size() >= 2 && p.startsWith(QLatin1Char('"')) && p.endsWith(QLatin1Char('"')))
        p = p.mid(1, p.size() - 2);
    return p;
}

/// Path field of a "--- path" / "+++ path" line; plain `diff -u` appends a
/// tab-separated timestamp which is not part of the name.
QString headerPath(const QString &line)
{
    QString p = line.mid(4);
    const int tab = p.indexOf(QLatin1Char('\t'));
    if (tab >= 0)
        p.truncate(tab);
    return stripQuotes(p);
}

/// Strip the usual git "a/" and "b/" prefixes; /dev/null maps to empty.
QString cleanPath(const QString &raw)
{
    if (raw.isEmpty() || raw == QLatin1String("/dev/null"))
        return QString();
    if (raw.startsWith(QLatin1String("a/")))
        return raw.mid(2);
    if (raw.startsWith(QLatin1String("b/")))
        return raw.mid(2);
    return raw;
}

bool isSectionMeta(const QString &line)
{
    static const char *const prefixes[] = {
        "index ", "old mode ", "new mode ", "new file mode", "deleted file mode",
        "rename from ", "rename to ", "copy from ", "copy to ",
        "similarity index ", "dissimilarity index ",
    };
    for (const char *p : prefixes)
        if (line.startsWith(QLatin1String(p)))
            return true;
    return false;
}

/// A line that ends binary-patch payload consumption or starts a new section.
bool isStructuralLine(const QString &line)
{
    return line.startsWith(QLatin1String("diff "))
        || looksLikeHunkHeader(line)
        || isSectionMeta(line)
        || line.startsWith(QLatin1String("Binary files "))
        || line == QLatin1String("GIT binary patch");
}

struct Parser
{
    DiffModel *model = nullptr;
    int issueCount = 0;

    void issue(int lineNumber, const QString &message)
    {
        ++issueCount;
        if (model->issues.size() < DiffModel::MaxIssues)
            model->issues.append(QStringLiteral("line %1: %2").arg(lineNumber).arg(message));
    }

    int newFile(bool synthetic, const QString &label)
    {
        FileDiff f;
        f.synthetic = synthetic;
        f.displayPath = label;
        model->files.append(f);
        return model->files.size() - 1;
    }

    /// "diff --git a/x b/x" or "diff -u x y": best-effort path extraction.
    /// (Paths containing " b/" or spaces in git-quoted names are a documented
    /// limitation; the ---/+++ pair, when present, provides exact paths.)
    void parseDiffCommandLine(const QString &line, QString *oldPath, QString *newPath)
    {
        QString rest = line.mid(5);
        if (rest.startsWith(QLatin1String("--git "))) {
            rest = rest.mid(6);
            static const QRegularExpression rx(QStringLiteral("^a/(.*?) b/(.*)$"));
            const QRegularExpressionMatch m = rx.match(rest);
            if (m.hasMatch()) {
                *oldPath = m.captured(1);
                *newPath = m.captured(2);
            }
            return;
        }
        // plain "diff [-flags] old new": take the last two tokens
        const QStringList tokens = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (tokens.size() >= 2) {
            *oldPath = tokens.at(tokens.size() - 2);
            *newPath = tokens.last();
        }
    }

    /// Consumes one hunk starting at lines[headerIndex] (a valid @@ header).
    /// Returns the number of input lines consumed (>= 1).
    int parseHunk(const QStringList &lines, int headerIndex, Hunk *h)
    {
        const QRegularExpressionMatch m = hunkHeaderRegex().match(lines.at(headerIndex));
        if (!m.hasMatch())
            return 0;
        h->header = lines.at(headerIndex);
        h->oldStart = m.captured(1).toInt();
        h->oldCount = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
        h->newStart = m.captured(3).toInt();
        h->newCount = m.captured(4).isEmpty() ? 1 : m.captured(4).toInt();
        h->sectionHeading = m.captured(5).trimmed();
        h->lines.append(DiffLine{LineKind::HunkHeader, h->header, -1, -1});

        const int n = lines.size();
        int i = headerIndex + 1;
        int oldUsed = 0;
        int newUsed = 0;
        bool countsExceededReported = false;

        auto needsMore = [&]() {
            return oldUsed < h->oldCount || newUsed < h->newCount;
        };

        while (i < n) {
            const QString line = lines.at(i);
            if (line.startsWith(QLatin1Char('\\'))) { // "\ No newline at end of file"
                h->lines.append(DiffLine{LineKind::Meta, line, -1, -1});
                ++i;
                continue;
            }
            if (!needsMore())
                break;
            const QChar c = line.isEmpty() ? QLatin1Char(' ') : line.at(0);
            if (c == QLatin1Char(' ')) {
                if (oldUsed < h->oldCount && newUsed < h->newCount) {
                    h->lines.append(DiffLine{LineKind::Context, line,
                                             h->oldStart + oldUsed, h->newStart + newUsed});
                    ++oldUsed;
                    ++newUsed;
                } else {
                    reportCountsExceeded(headerIndex, &countsExceededReported);
                    h->lines.append(DiffLine{LineKind::Context, line, -1, -1});
                }
                ++i;
            } else if (c == QLatin1Char('+')) {
                if (newUsed < h->newCount) {
                    h->lines.append(DiffLine{LineKind::Added, line, -1, h->newStart + newUsed});
                    ++newUsed;
                } else {
                    reportCountsExceeded(headerIndex, &countsExceededReported);
                    h->lines.append(DiffLine{LineKind::Added, line, -1, -1});
                }
                ++i;
            } else if (c == QLatin1Char('-')) {
                if (oldUsed < h->oldCount) {
                    h->lines.append(DiffLine{LineKind::Removed, line, h->oldStart + oldUsed, -1});
                    ++oldUsed;
                } else {
                    reportCountsExceeded(headerIndex, &countsExceededReported);
                    h->lines.append(DiffLine{LineKind::Removed, line, -1, -1});
                }
                ++i;
            } else {
                break; // not hunk content: leave the line to the main loop
            }
        }

        // trailing "\ No newline" markers after the declared counts
        while (i < n && lines.at(i).startsWith(QLatin1Char('\\'))) {
            h->lines.append(DiffLine{LineKind::Meta, lines.at(i), -1, -1});
            ++i;
        }

        if (needsMore()) {
            issue(headerIndex + 1, QStringLiteral("truncated hunk: %1 of %2 line(s) missing")
                                         .arg((h->oldCount - oldUsed) + (h->newCount - newUsed))
                                         .arg(h->oldCount + h->newCount));
        }
        return i - headerIndex;
    }

    void reportCountsExceeded(int headerIndex, bool *reported)
    {
        if (!*reported) {
            *reported = true;
            issue(headerIndex + 1,
                  QStringLiteral("hunk contains more lines than its header declares"));
        }
    }

    void finalize()
    {
        if (issueCount > model->issues.size()) {
            model->issues.append(
                QStringLiteral("(%1 further parse issues suppressed)")
                    .arg(issueCount - model->issues.size()));
        }
        for (FileDiff &f : model->files) {
            if (!f.displayPath.isEmpty()) // synthetic labels are already final
                continue;
            const QString oldC = cleanPath(f.oldPath);
            const QString newC = cleanPath(f.newPath);
            if (f.oldIsDevNull || (f.newFileMode && oldC.isEmpty())) {
                f.displayPath = newC.isEmpty() ? QStringLiteral("(new file)") : newC;
            } else if (f.newIsDevNull || (f.deletedFileMode && newC.isEmpty())) {
                f.displayPath = oldC.isEmpty() ? QStringLiteral("(deleted file)") : oldC;
            } else if (!oldC.isEmpty() && !newC.isEmpty() && oldC != newC) {
                f.displayPath = oldC + QStringLiteral(" => ") + newC;
                f.isRename = true;
            } else if (!newC.isEmpty()) {
                f.displayPath = newC;
            } else if (!oldC.isEmpty()) {
                f.displayPath = oldC;
            } else {
                f.displayPath = QStringLiteral("(unknown)");
            }
        }
    }

    void run(const QStringList &lines)
    {
        const int n = lines.size();
        int i = 0;
        int current = -1;          // index into model->files (never a pointer:
                                  // QVector reallocation invalidates pointers)
        bool currentFromDiffHeader = false;
        bool currentSeenPair = false;
        int looseSink = -1;        // synthetic file collecting unrecognized lines
        int lastLooseIssue = -2;

        while (i < n) {
            const QString line = lines.at(i);

            // New file section: "diff --git a/x b/x" or "diff -u x y"
            if (line.startsWith(QLatin1String("diff "))) {
                QString oldP;
                QString newP;
                parseDiffCommandLine(line, &oldP, &newP);
                current = newFile(false, QString());
                FileDiff &f = model->files[current];
                f.oldPath = oldP;
                f.newPath = newP;
                f.headerLines.append(DiffLine{LineKind::FileHeader, line, -1, -1});
                currentFromDiffHeader = true;
                currentSeenPair = false;
                ++i;
                continue;
            }

            // "--- path" + "+++ path" pair (git or classic unified diff)
            if (isFilePair(lines, i)) {
                const QString oldRaw = headerPath(lines.at(i));
                const QString newRaw = headerPath(lines.at(i + 1));
                const bool attach = current >= 0 && currentFromDiffHeader && !currentSeenPair;
                if (!attach)
                    current = newFile(false, QString());
                FileDiff &f = model->files[current];
                f.oldPath = oldRaw;
                f.newPath = newRaw;
                f.oldIsDevNull = (oldRaw == QLatin1String("/dev/null"));
                f.newIsDevNull = (newRaw == QLatin1String("/dev/null"));
                f.headerLines.append(DiffLine{LineKind::FileHeader, lines.at(i), -1, -1});
                f.headerLines.append(DiffLine{LineKind::FileHeader, lines.at(i + 1), -1, -1});
                currentFromDiffHeader = attach ? currentFromDiffHeader : false;
                currentSeenPair = true;
                i += 2;
                continue;
            }

            // Hunk
            if (looksLikeHunkHeader(line)) {
                if (current < 0) {
                    current = newFile(true, QStringLiteral("(no file header)"));
                    issue(i + 1, QStringLiteral("hunk without a file header"));
                }
                model->files[current].hunks.append(Hunk());
                const int consumed = parseHunk(lines, i, &model->files[current].hunks.last());
                i += qMax(consumed, 1);
                continue;
            }

            // Binary markers
            if (line == QLatin1String("GIT binary patch")) {
                if (current < 0) {
                    current = newFile(true, QStringLiteral("(binary patch)"));
                    issue(i + 1, QStringLiteral("binary patch without a file header"));
                }
                FileDiff &f = model->files[current];
                f.isBinary = true;
                f.headerLines.append(DiffLine{LineKind::Meta, line, -1, -1});
                ++i;
                while (i < n && !isStructuralLine(lines.at(i))) {
                    f.headerLines.append(DiffLine{LineKind::Meta, lines.at(i), -1, -1});
                    ++i;
                }
                continue;
            }
            if (line.startsWith(QLatin1String("Binary files "))
                && line.endsWith(QLatin1String(" differ"))) {
                if (current < 0) {
                    current = newFile(true, QStringLiteral("(binary files)"));
                    issue(i + 1, QStringLiteral("binary marker without a file header"));
                }
                FileDiff &f = model->files[current];
                f.isBinary = true;
                f.headerLines.append(DiffLine{LineKind::Meta, line, -1, -1});
                const QString body = line.mid(13, line.size() - 13 - 7); // drop the fixed parts
                const int andIdx = body.indexOf(QLatin1String(" and "));
                if (andIdx > 0 && !currentSeenPair) {
                    f.oldPath = body.left(andIdx);
                    f.newPath = body.mid(andIdx + 5);
                    f.oldIsDevNull = (f.oldPath == QLatin1String("/dev/null"));
                    f.newIsDevNull = (f.newPath == QLatin1String("/dev/null"));
                }
                ++i;
                continue;
            }

            // git preamble lines belonging to the current section
            if (current >= 0 && model->files[current].hunks.isEmpty() && isSectionMeta(line)) {
                FileDiff &f = model->files[current];
                f.headerLines.append(DiffLine{LineKind::Meta, line, -1, -1});
                if (line.startsWith(QLatin1String("rename from "))) {
                    f.isRename = true;
                    f.renameFrom = line.mid(12);
                } else if (line.startsWith(QLatin1String("rename to "))) {
                    f.isRename = true;
                    f.renameTo = line.mid(10);
                } else if (line.startsWith(QLatin1String("copy from "))) {
                    f.isRename = true;
                    f.renameFrom = line.mid(10);
                } else if (line.startsWith(QLatin1String("copy to "))) {
                    f.isRename = true;
                    f.renameTo = line.mid(8);
                } else if (line.startsWith(QLatin1String("new file mode"))) {
                    f.newFileMode = true;
                    f.oldIsDevNull = true;
                } else if (line.startsWith(QLatin1String("deleted file mode"))) {
                    f.deletedFileMode = true;
                    f.newIsDevNull = true;
                }
                ++i;
                continue;
            }

            // git stat trailer (" 1 file changed, ...") — attach, not an issue
            if (summaryRegex().match(line).hasMatch()) {
                if (!model->files.isEmpty())
                    model->files.last().headerLines.append(DiffLine{LineKind::Meta, line, -1, -1});
                ++i;
                continue;
            }

            // Something that looks like a hunk header but is malformed
            if (line.startsWith(QLatin1String("@@")))
                issue(i + 1, QStringLiteral("malformed hunk header"));

            // Unrecognized content: keep it visible in a synthetic file
            if (looseSink < 0)
                looseSink = newFile(true, QStringLiteral("(unrecognized lines)"));
            model->files[looseSink].headerLines.append(DiffLine{LineKind::Plain, line, -1, -1});
            if (i != lastLooseIssue + 1) {
                issue(i + 1, QStringLiteral("unrecognized diff content"));
                lastLooseIssue = i;
            }
            ++i;
        }

        finalize();
    }
};

QStringList splitLines(const QString &text)
{
    QStringList lines;
    if (text.isEmpty())
        return lines;
    const int len = text.size();
    int pos = 0;
    for (;;) {
        const int nl = text.indexOf(QLatin1Char('\n'), pos);
        QString chunk = (nl == -1) ? text.mid(pos) : text.mid(pos, nl - pos);
        if (chunk.endsWith(QLatin1Char('\r')))
            chunk.chop(1);
        lines.append(chunk);
        if (nl == -1)
            break;
        pos = nl + 1;
        if (pos >= len)
            break;
    }
    return lines;
}

} // namespace

DiffModel DiffModel::parse(const QByteArray &raw)
{
    return parse(QString::fromUtf8(raw));
}

DiffModel DiffModel::parse(const QString &text)
{
    DiffModel model;
    Parser parser;
    parser.model = &model;
    parser.run(splitLines(text));
    return model;
}

int DiffModel::hunkCount() const
{
    int n = 0;
    for (const FileDiff &f : files)
        n += f.hunks.size();
    return n;
}

int DiffModel::lineCount() const
{
    int n = 0;
    for (const FileDiff &f : files)
        n += f.lineCount();
    return n;
}

} // namespace udiff
