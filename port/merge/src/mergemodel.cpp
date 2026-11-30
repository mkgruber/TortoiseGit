// MergeModel implementation — see mergemodel.h for the format documentation.

#include "mergemodel.h"

#include <QtGlobal>

namespace merge {

QString resolutionName(Resolution resolution)
{
    switch (resolution) {
    case Resolution::Unresolved: return QStringLiteral("unresolved");
    case Resolution::Mine: return QStringLiteral("mine");
    case Resolution::Theirs: return QStringLiteral("theirs");
    case Resolution::Base: return QStringLiteral("base");
    case Resolution::Manual: return QStringLiteral("manual");
    }
    return QStringLiteral("unresolved");
}

QStringList MergeModel::splitLines(const QString &text, bool *endsWithNewline)
{
    if (endsWithNewline)
        *endsWithNewline = true;
    if (text.isEmpty())
        return {};
    const bool ends = text.endsWith(QLatin1Char('\n'));
    if (endsWithNewline)
        *endsWithNewline = ends;
    QStringList lines = text.split(QLatin1Char('\n'));
    if (ends)
        lines.removeLast(); // the split produced a trailing empty element
    return lines;
}

bool MergeModel::isMarkerLine(const QString &line, QChar markerChar, int markerSize)
{
    if (markerSize < 1 || line.size() < markerSize)
        return false;
    for (int k = 0; k < markerSize; ++k) {
        if (line.at(k) != markerChar)
            return false;
    }
    return true;
}

namespace {

/// Marker label: everything after the markerSize characters, with one
/// leading space and one trailing '\r' removed.
QString markerLabel(const QString &line, int markerSize)
{
    QString label = line.mid(markerSize);
    if (label.startsWith(QLatin1Char(' ')))
        label.remove(0, 1);
    if (label.endsWith(QLatin1Char('\r')))
        label.chop(1);
    return label;
}

/// Line content for comparisons: one trailing '\r' removed.
QString comparisonLine(const QString &line)
{
    QString text = line;
    if (text.endsWith(QLatin1Char('\r')))
        text.chop(1);
    return text;
}

} // namespace

bool MergeModel::parseBlock(const QStringList &blockLines, int markerSize,
                            Conflict *out, QString *error)
{
    const int size = blockLines.size();
    if (size < 2) {
        *error = QStringLiteral("conflict block has %1 line(s), expected at least a "
                                "start and an end marker")
                      .arg(size);
        return false;
    }
    const QString &startLine = blockLines.first();
    if (!isMarkerLine(startLine, QLatin1Char('<'), markerSize)) {
        *error = QStringLiteral("conflict block does not start with a '<<<<<<<' marker");
        return false;
    }
    const QString &endLine = blockLines.last();
    if (!isMarkerLine(endLine, QLatin1Char('>'), markerSize)) {
        *error = QStringLiteral("conflict block does not end with a '>>>>>>>' marker");
        return false;
    }

    // Locate the section separators strictly: the first '=======' after the
    // (optional) '|||||||' base separator. Anything else is content.
    int baseSep = -1;
    for (int k = 1; k < size - 1; ++k) {
        if (isMarkerLine(blockLines.at(k), QLatin1Char('|'), markerSize)) {
            baseSep = k;
            break;
        }
    }
    const int sepFrom = baseSep >= 0 ? baseSep + 1 : 1;
    int sep = -1;
    for (int k = sepFrom; k < size - 1; ++k) {
        if (isMarkerLine(blockLines.at(k), QLatin1Char('='), markerSize)) {
            sep = k;
            break;
        }
    }
    if (sep < 0) {
        *error = QStringLiteral("conflict block is missing its '=======' separator");
        return false;
    }
    if (baseSep > sep) {
        *error = QStringLiteral("conflict block has '|||||||' after '======='");
        return false;
    }

    out->mineLabel = markerLabel(startLine, markerSize);
    out->baseLabel = baseSep >= 0 ? markerLabel(blockLines.at(baseSep), markerSize)
                                  : QString();
    out->theirsLabel = markerLabel(endLine, markerSize);
    out->mineLines = blockLines.mid(1, (baseSep >= 0 ? baseSep : sep) - 1);
    out->baseLines = baseSep >= 0 ? blockLines.mid(baseSep + 1, sep - baseSep - 1)
                                  : QStringList();
    out->theirsLines = blockLines.mid(sep + 1, size - sep - 2);
    out->rawBlock = blockLines;
    out->resolution = Resolution::Unresolved;
    out->manualLines.clear();
    return true;
}

bool MergeModel::parseBlock(const QStringList &blockLines, int markerSize,
                            QStringList *mineLines, QStringList *baseLines,
                            QStringList *theirsLines, QString *error)
{
    Conflict parsed;
    if (!parseBlock(blockLines, markerSize, &parsed, error))
        return false;
    *mineLines = parsed.mineLines;
    *baseLines = parsed.baseLines;
    *theirsLines = parsed.theirsLines;
    return true;
}

bool MergeModel::parse(const QString &raw, int markerSize, MergeModel *out,
                       QString *error)
{
    out->m_pieces.clear();
    out->m_conflicts.clear();
    if (markerSize < 1) {
        *error = QStringLiteral("invalid conflict marker size %1").arg(markerSize);
        return false;
    }
    out->m_markerSize = markerSize;

    bool endsWithNewline = true;
    const QStringList lines = splitLines(raw, &endsWithNewline);
    out->m_finalNewline = endsWithNewline;

    int crlfLines = 0;
    int lfLines = 0;
    for (const QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            ++crlfLines;
        else
            ++lfLines;
    }
    out->m_eol = crlfLines > lfLines ? EolStyle::Crlf : EolStyle::Lf;

    const QChar lessThan('<');
    const QChar greaterThan('>');
    const QChar pipe('|');
    const QChar equals('=');

    int i = 0;
    while (i < lines.size()) {
        const QString &line = lines.at(i);
        if (isMarkerLine(line, lessThan, markerSize)) {
            int j = i + 1;
            bool closed = false;
            while (j < lines.size()) {
                if (isMarkerLine(lines.at(j), greaterThan, markerSize)) {
                    closed = true;
                    break;
                }
                ++j;
            }
            if (!closed) {
                *error = QStringLiteral("unterminated conflict block starting at line %1")
                             .arg(i + 1);
                return false;
            }
            Conflict conflict;
            if (!parseBlock(lines.mid(i, j - i + 1), markerSize, &conflict, error)) {
                *error = QStringLiteral("line %1: %2").arg(i + 1).arg(*error);
                return false;
            }
            conflict.index = out->m_conflicts.size();
            conflict.rawStart = i;
            out->m_conflicts.append(conflict);
            Piece piece;
            piece.isConflict = true;
            piece.conflictIndex = conflict.index;
            out->m_pieces.append(piece);
            i = j + 1;
        } else if (isMarkerLine(line, greaterThan, markerSize)
                   || isMarkerLine(line, pipe, markerSize)
                   || isMarkerLine(line, equals, markerSize)) {
            *error = QStringLiteral("unexpected conflict marker at line %1").arg(i + 1);
            return false;
        } else {
            Piece piece;
            while (i < lines.size()) {
                const QString &runLine = lines.at(i);
                if (isMarkerLine(runLine, lessThan, markerSize)
                    || isMarkerLine(runLine, greaterThan, markerSize)
                    || isMarkerLine(runLine, pipe, markerSize)
                    || isMarkerLine(runLine, equals, markerSize)) {
                    break;
                }
                piece.lines.append(runLine);
                ++i;
            }
            out->m_pieces.append(piece);
        }
    }
    return true;
}

int MergeModel::unresolvedCount() const
{
    int count = 0;
    for (const Conflict &conflict : m_conflicts) {
        if (conflict.resolution == Resolution::Unresolved)
            ++count;
    }
    return count;
}

bool MergeModel::allResolved() const
{
    return m_conflicts.isEmpty() || unresolvedCount() == 0;
}

void MergeModel::setResolution(int index, Resolution resolution)
{
    if (index < 0 || index >= m_conflicts.size())
        return;
    m_conflicts[index].resolution = resolution;
    if (resolution != Resolution::Manual)
        m_conflicts[index].manualLines.clear();
}

void MergeModel::setManualLines(int index, const QStringList &lines)
{
    if (index < 0 || index >= m_conflicts.size())
        return;
    m_conflicts[index].resolution = Resolution::Manual;
    m_conflicts[index].manualLines = lines;
}

QString MergeModel::mergedText() const
{
    QStringList out;
    out.reserve(256);
    for (const Piece &piece : m_pieces) {
        if (!piece.isConflict) {
            out << piece.lines;
            continue;
        }
        const Conflict &conflict = m_conflicts.at(piece.conflictIndex);
        switch (conflict.resolution) {
        case Resolution::Unresolved:
            out << conflict.rawBlock;
            break;
        case Resolution::Mine:
            out << conflict.mineLines;
            break;
        case Resolution::Theirs:
            out << conflict.theirsLines;
            break;
        case Resolution::Base:
            out << conflict.baseLines;
            break;
        case Resolution::Manual:
            out << conflict.manualLines;
            break;
        }
    }
    if (out.isEmpty())
        return QString();
    QString text = out.join(QLatin1Char('\n'));
    if (m_finalNewline)
        text += QLatin1Char('\n');
    return text;
}

QString MergeModel::normalizedMergedText() const
{
    return mergedText().replace(QLatin1String("\r\n"), QLatin1String("\n"));
}

int MergeModel::findSpanStart(const QStringList &originalLines,
                              const QStringList &sectionLines, int fromLine)
{
    if (sectionLines.isEmpty())
        return -1;
    const int count = sectionLines.size();
    const int start = qMax(0, fromLine);
    for (int s = start; s + count <= originalLines.size(); ++s) {
        bool matches = true;
        for (int k = 0; k < count; ++k) {
            if (comparisonLine(originalLines.at(s + k))
                != comparisonLine(sectionLines.at(k))) {
                matches = false;
                break;
            }
        }
        if (matches)
            return s;
    }
    return -1;
}

} // namespace merge
