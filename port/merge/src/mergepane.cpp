// MergePane implementation — see mergepane.h.

#include "mergepane.h"

#include <QFont>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextEdit>
#include <QVBoxLayout>

namespace merge {

MergePane::MergePane(const QString &title, bool readOnly, QWidget *parent)
    : QFrame(parent)
{
    setFrameShape(QFrame::StyledPanel);
    setMinimumWidth(200);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 3, 6, 3);
    layout->setSpacing(2);

    m_title = new QLabel(title, this);
    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);

    m_editor = new QPlainTextEdit(this);
    m_editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_editor->setReadOnly(readOnly);
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editor->setTabChangesFocus(!readOnly);

    layout->addWidget(m_title);
    layout->addWidget(m_editor, 1);
}

void MergePane::setContent(const QString &text)
{
    m_editor->setPlainText(text);
    m_editor->document()->clearUndoRedoStacks();
    m_editor->document()->setModified(false);
}

QString MergePane::content() const
{
    return m_editor->toPlainText();
}

void MergePane::highlightLines(int startLine, int lineCount)
{
    if (startLine < 0 || lineCount <= 0) {
        clearHighlight();
        return;
    }
    QTextDocument *document = m_editor->document();
    const QTextBlock first = document->findBlockByNumber(startLine);
    const QTextBlock last = document->findBlockByNumber(startLine + lineCount - 1);
    if (!first.isValid() || !last.isValid()) {
        clearHighlight();
        return;
    }
    QTextCursor cursor(document);
    cursor.setPosition(first.position());
    cursor.setPosition(last.position() + last.text().length(), QTextCursor::KeepAnchor);

    QTextEdit::ExtraSelection selection;
    selection.cursor = cursor;
    selection.format.setBackground(QColor(255, 236, 153));
    selection.format.setProperty(QTextFormat::FullWidthSelection, true);
    m_editor->setExtraSelections({selection});
}

void MergePane::clearHighlight()
{
    m_editor->setExtraSelections({});
}

void MergePane::setPathTooltip(const QString &path)
{
    setToolTip(path);
}

} // namespace merge
