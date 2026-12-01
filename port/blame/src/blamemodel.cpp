#include "blamemodel.h"

#include <QDateTime>
#include <QTimeZone>

#include <algorithm>
#include <utility>

namespace blame {

namespace {

// NUL bytes never reach the QString content (binary files); strip them
// early, like the upstream TortoiseGitBlame parser does.
QByteArray stripNul(const QByteArray &bytes)
{
    QByteArray out;
    out.reserve(bytes.size());
    for (char c : bytes) {
        if (c != '\0')
            out.append(c);
    }
    return out;
}

bool isHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// A group header sha: full hex sha (40 chars for SHA-1 repos, 64 for SHA-256).
bool isGroupSha(const QByteArray &token)
{
    if (token.size() < 40 || token.size() > 64)
        return false;
    for (char c : token) {
        if (!isHexDigit(c))
            return false;
    }
    return true;
}

// git C-quotes filenames with special characters; unquote for display.
QString unquoteFilename(const QByteArray &raw)
{
    if (raw.size() < 2 || raw.at(0) != '"')
        return QString::fromUtf8(raw);
    QByteArray inner = raw.mid(1);
    if (inner.endsWith('"'))
        inner.chop(1);
    QByteArray out;
    out.reserve(inner.size());
    for (qsizetype k = 0; k < inner.size(); ++k) {
        if (inner.at(k) == '\\' && k + 1 < inner.size()) {
            const char next = inner.at(k + 1);
            ++k;
            switch (next) {
            case '\\': out.append('\\'); break;
            case '"': out.append('"'); break;
            case 'n': out.append('\n'); break;
            case 't': out.append('\t'); break;
            case 'r': out.append('\r'); break;
            default:
                out.append('\\');
                out.append(next);
                break;
            }
        } else {
            out.append(inner.at(k));
        }
    }
    return QString::fromUtf8(out);
}

QString angleStripped(const QByteArray &raw)
{
    QByteArray v = raw;
    if (v.startsWith('<'))
        v.remove(0, 1);
    if (v.endsWith('>'))
        v.chop(1);
    return QString::fromUtf8(v);
}

int tzOffsetSeconds(const QString &tz)
{
    if (tz.size() < 5)
        return 0;
    const int sign = (tz.at(0) == QLatin1Char('-')) ? -1 : 1;
    bool okH = false, okM = false;
    const int hh = QStringView{tz}.mid(1, 2).toInt(&okH);
    const int mm = QStringView{tz}.mid(3, 2).toInt(&okM);
    if (!okH || !okM)
        return 0;
    return sign * (hh * 3600 + mm * 60);
}

struct ParseState
{
    BlameModel *model = nullptr;

    QString currentSha;
    QString currentFilename;
    int currentOrigLine = 0;
    int currentFinalLine = 0;
    int entryRemaining = 0; ///< >0: continuation groups expected (no 4th field)
    int entrySize = 0;      ///< size of the current blame entry (metadata)
    bool haveGroup = false; ///< a group header was parsed
    bool groupHasContent = false; ///< the current group saw its content line
    bool expectHash = true;  ///< next non-content line must be a group header
    QHash<QString, QString> shaToFilename;
    QHash<QString, bool> missingInfoReported;

    CommitInfo &currentCommit(QString *issue = nullptr)
    {
        auto it = model->commits.find(currentSha);
        if (it != model->commits.end())
            return it.value();
        CommitInfo ci;
        ci.sha = currentSha;
        ci.fakeAncestor = BlameModel::isZeroSha(currentSha);
        if (issue && !currentSha.isEmpty())
            *issue = currentSha;
        return model->commits.insert(currentSha, ci).value();
    }

    void addIssue(const QString &message)
    {
        if (model->issues.size() >= BlameModel::MaxIssues)
            ++model->droppedIssues;
        else
            model->issues.append(message);
    }
};

void handleHeaderLine(ParseState &st, QByteArray line)
{
    const auto starts = [&line](const char *prefix, qsizetype prefixLen) {
        return line.size() > prefixLen && line.startsWith(prefix);
    };
    // "author-mail " must be tested before "author " etc.
    if (starts("author-mail ", 12)) {
        st.currentCommit().authorMail = angleStripped(line.mid(12));
    } else if (starts("author-time ", 12)) {
        st.currentCommit().authorTime = line.mid(12).toLongLong();
    } else if (starts("author-tz ", 10)) {
        st.currentCommit().authorTz = QString::fromLatin1(line.mid(10));
    } else if (starts("author ", 7)) {
        st.currentCommit().author = QString::fromUtf8(line.mid(7));
    } else if (starts("committer-mail ", 15)) {
        st.currentCommit().committerMail = angleStripped(line.mid(15));
    } else if (starts("committer-time ", 15)) {
        st.currentCommit().committerTime = line.mid(15).toLongLong();
    } else if (starts("committer-tz ", 13)) {
        st.currentCommit().committerTz = QString::fromLatin1(line.mid(13));
    } else if (starts("committer ", 10)) {
        st.currentCommit().committer = QString::fromUtf8(line.mid(10));
    } else if (starts("summary ", 8)) {
        st.currentCommit().summary = QString::fromUtf8(line.mid(8));
    } else if (starts("filename ", 9)) {
        const QString file = unquoteFilename(line.mid(9));
        st.currentFilename = file;
        st.currentCommit().filename = file;
        st.shaToFilename.insert(st.currentSha, file);
    } else if (starts("previous ", 9)) {
        const QByteArray rest = line.mid(9);
        const int space = rest.indexOf(' ');
        if (space > 0) {
            const QByteArray sha = rest.left(space);
            if (isGroupSha(sha)) {
                CommitInfo &ci = st.currentCommit();
                ci.hasPrevious = true;
                ci.previousSha = QString::fromLatin1(sha);
                ci.previousFile = unquoteFilename(rest.mid(space + 1));
            } else {
                st.addIssue(QStringLiteral("malformed 'previous' header"));
            }
        } else {
            st.addIssue(QStringLiteral("malformed 'previous' header"));
        }
    } else if (line == "boundary") {
        st.currentCommit().boundary = true;
    } else if (line == "fake ancestor") {
        st.currentCommit().fakeAncestor = true;
    } else {
        st.addIssue(QStringLiteral("unrecognized header line: %1")
                       .arg(QString::fromUtf8(line.left(60))));
    }
}

} // namespace

QString CommitInfo::shortSha(int length) const
{
    return sha.left(qMin(length, sha.size()));
}

QString CommitInfo::authorDateShort() const
{
    return BlameModel::formatDate(authorTime, authorTz, false, false);
}

QString CommitInfo::authorDateFull() const
{
    return BlameModel::formatDate(authorTime, authorTz, true, true);
}

QString CommitInfo::committerDateFull() const
{
    return BlameModel::formatDate(committerTime, committerTz, true, true);
}

bool BlameModel::isZeroSha(const QString &sha)
{
    for (const QChar c : sha) {
        if (c != QLatin1Char('0'))
            return false;
    }
    return !sha.isEmpty();
}

QString BlameModel::formatDate(qint64 timeSecs, const QString &tz,
                               bool withSeconds, bool withTz)
{
    QDateTime dt = QDateTime::fromSecsSinceEpoch(timeSecs, QTimeZone::utc());
    dt = dt.addSecs(tzOffsetSeconds(tz));
    QString format = QStringLiteral("yyyy-MM-dd HH:mm");
    if (withSeconds)
        format += QStringLiteral(":ss");
    QString result = dt.toString(format);
    if (withTz && !tz.isEmpty())
        result += QLatin1Char(' ') + tz;
    return result;
}

BlameModel BlameModel::parse(const QByteArray &porcelainOutput)
{
    BlameModel model;
    ParseState st;
    st.model = &model;

    qsizetype pos = 0;
    const qsizetype total = porcelainOutput.size();
    while (pos < total) {
        qsizetype end = porcelainOutput.indexOf('\n', pos);
        const qsizetype lineEnd = (end < 0) ? total : end;
        QByteArray line = stripNul(porcelainOutput.mid(pos, lineEnd - pos));
        pos = (end < 0) ? total : end + 1;
        if (line.endsWith('\r'))
            line.chop(1);

        if (line.startsWith('\t')) {
            // Content line: one per group line.
            BlameLine entry;
            entry.sha = st.currentSha;
            entry.origLineNumber = st.currentOrigLine;
            entry.lineNumber = st.currentFinalLine;
            entry.groupSize = st.entrySize;
            entry.text = QString::fromUtf8(line.mid(1));
            model.lines.append(entry);
            if (st.entryRemaining > 0)
                --st.entryRemaining;
            st.expectHash = true;
            st.groupHasContent = true;
            continue;
        }

        if (st.expectHash) {
            st.expectHash = false;
            const QList<QByteArray> tokens = line.split(' ');
            if (tokens.size() >= 3 && isGroupSha(tokens.at(0))) {
                if (st.haveGroup && !st.groupHasContent)
                    st.addIssue(QStringLiteral("group header without a following content line"));
                st.haveGroup = true;
                st.groupHasContent = false;
                bool okOrig = false, okFinal = false;
                const int orig = tokens.at(1).toInt(&okOrig);
                const int final = tokens.at(2).toInt(&okFinal);
                if (!okOrig || !okFinal || orig < 1 || final < 1) {
                    st.addIssue(QStringLiteral("malformed line numbers in group header: %1")
                                   .arg(QString::fromLatin1(line.left(60))));
                } else {
                    st.currentOrigLine = orig;
                    st.currentFinalLine = final;
                }
                st.currentSha = QString::fromLatin1(tokens.at(0));
                if (st.entryRemaining > 0) {
                    // Continuation group of a multi-line entry: no 4th field.
                    if (tokens.size() > 3)
                        st.addIssue(QStringLiteral("unexpected extra field on continuation group line"));
                } else {
                    int n = 1;
                    if (tokens.size() > 3) {
                        bool okN = false;
                        n = tokens.at(3).toInt(&okN);
                        if (!okN || n < 1) {
                            st.addIssue(QStringLiteral("malformed group size field"));
                            n = 1;
                        } else if (tokens.size() > 4) {
                            st.addIssue(QStringLiteral("trailing garbage after group size field"));
                        }
                    }
                    st.entryRemaining = n;
                    st.entrySize = n;
                }
                const auto it = st.shaToFilename.constFind(st.currentSha);
                st.currentFilename = (it != st.shaToFilename.constEnd())
                                         ? it.value() : QString();
                st.currentCommit(); // ensure the commit entry exists
            } else if (!line.isEmpty()) {
                st.addIssue(QStringLiteral("expected '<sha> <line> <line>' group header, got: %1")
                               .arg(QString::fromUtf8(line.left(60))));
                // Lenient like the upstream parser: keep the previous group
                // state so following content lines still attach somewhere.
            }
            continue;
        }

        handleHeaderLine(st, line);
    }

    if (st.haveGroup && !st.groupHasContent)
        st.addIssue(QStringLiteral("truncated porcelain output: group header without a content line"));

    // Sort by final line number (git may emit groups out of order when the
    // file has merge markers); stable, so duplicates keep their input order.
    std::stable_sort(model.lines.begin(), model.lines.end(),
                     [](const BlameLine &a, const BlameLine &b) {
                         return a.lineNumber < b.lineNumber;
                     });

    // Line number sanity: 1..N contiguous. Real porcelain always is;
    // anything else is corruption the user must be told about.
    if (!model.lines.isEmpty()) {
        int expected = model.lines.first().lineNumber;
        for (const BlameLine &entry : std::as_const(model.lines)) {
            if (entry.lineNumber != expected) {
                st.addIssue(QStringLiteral("line numbers not contiguous: expected %1, got %2")
                               .arg(expected).arg(entry.lineNumber));
                expected = entry.lineNumber; // report each gap once
            }
            ++expected;
        }
    }

    // Denormalize commit data onto the lines for cheap column access.
    for (BlameLine &entry : model.lines) {
        auto it = model.commits.find(entry.sha);
        if (it == model.commits.end()) {
            st.addIssue(QStringLiteral("no commit header seen for sha %1")
                           .arg(entry.sha.left(8)));
            continue;
        }
        const CommitInfo &ci = it.value();
        entry.author = ci.author;
        entry.authorMail = ci.authorMail;
        entry.summary = ci.summary;
        entry.authorTime = ci.authorTime;
        entry.authorTz = ci.authorTz;
        entry.boundary = ci.boundary;
        entry.fakeAncestor = ci.fakeAncestor;
        if (ci.author.isEmpty() && !ci.fakeAncestor
            && !st.missingInfoReported.value(entry.sha, false)) {
            st.missingInfoReported.insert(entry.sha, true);
            st.addIssue(QStringLiteral("missing author details for sha %1")
                           .arg(entry.sha.left(8)));
        }
    }

    return model;
}

QVector<QString> BlameModel::shaOrder() const
{
    QVector<QString> order;
    order.reserve(commits.size());
    for (const BlameLine &entry : lines) {
        if (!order.contains(entry.sha))
            order.append(entry.sha);
    }
    for (auto it = commits.constBegin(); it != commits.constEnd(); ++it) {
        if (!order.contains(it.key()))
            order.append(it.key());
    }
    return order;
}

const CommitInfo *BlameModel::commitForSha(const QString &sha) const
{
    auto it = commits.constFind(sha);
    return (it != commits.constEnd()) ? &it.value() : nullptr;
}

const CommitInfo *BlameModel::commitForLine(int index) const
{
    if (index < 0 || index >= lines.size())
        return nullptr;
    return commitForSha(lines.at(index).sha);
}

} // namespace blame
