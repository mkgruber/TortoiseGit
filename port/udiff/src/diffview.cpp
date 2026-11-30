#include "diffview.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QPainter>
#include <QTextBlock>

namespace {

struct DiffPalette
{
    QColor metaFore;      // 'diff --git', 'index', mode lines
    QColor hunkFore;      // '@@ ...' text
    QColor hunkBack;     // '@@ ...' background
    QColor addedBack;
    QColor removedBack;
    QColor commentFore;  // '\ No newline at end of file' and issue-ish lines
    QColor plainFore;    // unrecognized lines
    QColor gutterFore;
    QColor gutterBack;
    QColor gutterSeparator;
};

// Light/dark palettes mirror the upstream TortoiseUDiff colors
// (src/TortoiseUDiff/UDiffColors.h).
DiffPalette diffPalette()
{
    const QPalette pal = QGuiApplication::palette();
    const QColor window = pal.color(QPalette::Window);
    const QColor text = pal.color(QPalette::Text);
    DiffPalette p;
    p.gutterBack = window;
    p.gutterSeparator = pal.color(QPalette::Mid);
    p.gutterFore = pal.color(QPalette::PlaceholderText);
    if (window.lightness() < 120) { // dark theme
        p.metaFore = QColor(201, 226, 245);
        p.hunkFore = QColor(192, 0, 0);
        p.hunkBack = QColor(0x30, 0x30, 0x00);
        p.addedBack = QColor(0x10, 0x40, 0x10);
        p.removedBack = QColor(0x40, 0x20, 0x20);
        p.commentFore = QColor(0, 128, 0);
        p.plainFore = text;
    } else { // light theme
        p.metaFore = QColor(0x0A, 0x24, 0x36);
        p.hunkFore = QColor(0x80, 0x00, 0x00);
        p.hunkBack = QColor(0xFF, 0xFF, 0x80);
        p.addedBack = QColor(0xCC, 0xFF, 0xCC);
        p.removedBack = QColor(0xFF, 0xDD, 0xDD);
        p.commentFore = QColor(0x00, 0x80, 0x00);
        p.plainFore = text;
    }
    return p;
}

} // namespace

DiffView::DiffView(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setFrameShape(QFrame::NoFrame);
    m_gutter = new GutterArea(this);
    updateGutterGeometry();
}

void DiffView::setModel(const udiff::DiffModel *model)
{
    m_model = model;
    m_blockNumbers.clear();
    m_fileStartBlocks.clear();
    m_hunkBlocks.clear();

    document()->clear();
    setExtraSelections(QList<QTextEdit::ExtraSelection>());

    if (!model)
        return;

    const DiffPalette pal = diffPalette();
    QTextCursor cursor(document());
    bool firstLine = true;
    QVector<QColor> blockBackgrounds;

    auto appendLine = [&](const udiff::DiffLine &dl, bool fileStart, bool *hunkStart) {
        const int blockNumber = firstLine ? 0 : cursor.blockNumber() + 1;
        QTextBlockFormat blockFormat;
        QTextCharFormat charFormat;
        QColor background;
        switch (dl.kind) {
        case udiff::LineKind::Added:
            background = pal.addedBack;
            break;
        case udiff::LineKind::Removed:
            background = pal.removedBack;
            break;
        case udiff::LineKind::HunkHeader:
            background = pal.hunkBack;
            charFormat.setForeground(pal.hunkFore);
            charFormat.setFontWeight(QFont::Bold);
            break;
        case udiff::LineKind::FileHeader:
            charFormat.setForeground(pal.metaFore);
            break;
        case udiff::LineKind::Meta:
            charFormat.setForeground(pal.commentFore);
            break;
        case udiff::LineKind::Plain:
            charFormat.setForeground(pal.plainFore);
            break;
        case udiff::LineKind::Context:
            break;
        }
        if (firstLine) {
            cursor.setBlockFormat(blockFormat);
            cursor.setCharFormat(charFormat);
            firstLine = false;
        } else {
            cursor.insertBlock(blockFormat, charFormat);
        }
        cursor.insertText(dl.text);
        m_blockNumbers.append({dl.oldNumber, dl.newNumber});
        blockBackgrounds.append(background);
        if (fileStart)
            m_fileStartBlocks.append(blockNumber);
        if (hunkStart && *hunkStart) {
            m_hunkBlocks.append(blockNumber);
            *hunkStart = false;
        }
    };

    for (const udiff::FileDiff &file : model->files) {
        bool fileStart = true; // first rendered line of the file anchors it
        auto appendFileLine = [&](const udiff::DiffLine &dl, bool *hunkStart) {
            appendLine(dl, fileStart, hunkStart);
            fileStart = false;
        };
        for (const udiff::DiffLine &dl : file.headerLines)
            appendFileLine(dl, nullptr);
        for (const udiff::Hunk &hunk : file.hunks) {
            bool hunkStart = true;
            for (const udiff::DiffLine &dl : hunk.lines)
                appendFileLine(dl, &hunkStart);
        }
    }

    // Full-width line colors (mirrors upstream, which colors whole lines).
    QList<QTextEdit::ExtraSelection> selections;
    for (int b = 0; b < blockBackgrounds.size(); ++b) {
        const QColor &bg = blockBackgrounds.at(b);
        if (!bg.isValid())
            continue;
        QTextEdit::ExtraSelection sel;
        sel.format.setBackground(bg);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        sel.cursor = QTextCursor(document()->findBlockByNumber(b));
        selections.append(sel);
    }
    setExtraSelections(selections);

    setTextCursor(QTextCursor(document()->firstBlock()));
    updateGutterGeometry();
}

int DiffView::gutterWidth() const
{
    if (m_blockNumbers.isEmpty())
        return 0;
    int maxOld = 0;
    int maxNew = 0;
    for (const BlockNumbers &bn : m_blockNumbers) {
        maxOld = qMax(maxOld, bn.oldNum);
        maxNew = qMax(maxNew, bn.newNum);
    }
    const int digits = static_cast<int>(
        qMax(QString::number(maxOld).size(), QString::number(maxNew).size()));
    const int charW = fontMetrics().horizontalAdvance(QLatin1Char('9'));
    return 2 * (digits + 2) * charW;
}

void DiffView::updateGutterGeometry()
{
    setViewportMargins(gutterWidth(), 0, 0, 0);
    const QRect cr = contentsRect();
    m_gutter->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
}

void DiffView::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateGutterGeometry();
}

void DiffView::gutterPaintEvent(QPaintEvent *event)
{
    const DiffPalette pal = diffPalette();
    QPainter painter(m_gutter);
    painter.setFont(font());
    painter.fillRect(event->rect(), pal.gutterBack);
    painter.setPen(pal.gutterFore);

    const int width = m_gutter->width();
    const int charW = fontMetrics().horizontalAdvance(QLatin1Char('9'));
    const int col1Right = width - 3 * charW;        // old numbers, right-aligned
    const int col2Right = width - 1 * charW;        // new numbers, right-aligned
    const int ascent = fontMetrics().ascent();

    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom > event->rect().top()
            && blockNumber < m_blockNumbers.size()) {
            const BlockNumbers &bn = m_blockNumbers.at(blockNumber);
            const int y = top + ascent;
            if (bn.oldNum > 0) {
                const QString s = QString::number(bn.oldNum);
                painter.drawText(col1Right - fontMetrics().horizontalAdvance(s), y, s);
            }
            if (bn.newNum > 0) {
                const QString s = QString::number(bn.newNum);
                painter.drawText(col2Right - fontMetrics().horizontalAdvance(s), y, s);
            }
        }
        block = block.next();
        ++blockNumber;
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
    }

    painter.setPen(pal.gutterSeparator);
    painter.drawLine(width - 1, event->rect().top(), width - 1, event->rect().bottom());
}

int DiffView::currentFileIndex() const
{
    const int block = textCursor().blockNumber();
    int idx = -1;
    for (int k = 0; k < m_fileStartBlocks.size(); ++k) {
        if (m_fileStartBlocks.at(k) <= block)
            idx = k;
        else
            break;
    }
    return idx;
}

bool DiffView::gotoFile(int index)
{
    if (index < 0 || index >= m_fileStartBlocks.size())
        return false;
    QTextCursor cursor(document()->findBlockByNumber(m_fileStartBlocks.at(index)));
    setTextCursor(cursor);
    centerCursor();
    return true;
}

int DiffView::currentHunkIndex() const
{
    const int block = textCursor().blockNumber();
    int idx = -1;
    for (int k = 0; k < m_hunkBlocks.size(); ++k) {
        if (m_hunkBlocks.at(k) <= block)
            idx = k;
        else
            break;
    }
    return idx;
}

bool DiffView::gotoHunk(int index)
{
    if (index < 0 || index >= m_hunkBlocks.size())
        return false;
    QTextCursor cursor(document()->findBlockByNumber(m_hunkBlocks.at(index)));
    setTextCursor(cursor);
    centerCursor();
    return true;
}

bool DiffView::findText(const QString &needle, bool backward, bool caseSensitive,
                        bool *wrapped)
{
    if (wrapped)
        *wrapped = false;
    if (needle.isEmpty())
        return false;

    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;

    QTextDocument *doc = document();
    QTextCursor found = doc->find(needle, textCursor(), flags);
    if (found.isNull()) { // wrap around
        found = doc->find(needle,
                          backward ? QTextCursor(doc->lastBlock())
                                   : QTextCursor(doc->firstBlock()),
                          flags);
        if (!found.isNull() && wrapped)
            *wrapped = true;
    }
    if (found.isNull())
        return false;
    setTextCursor(found);
    ensureCursorVisible();
    return true;
}
