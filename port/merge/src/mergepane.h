#pragma once

// MergePane — one editor pane of the tortoisemerge viewer: a bold title
// label above a monospace QPlainTextEdit. Base/Mine/Theirs panes are
// read-only; the Merged pane is editable. Conflict regions are marked
// with a full-width extra selection.

#include <QFrame>

class QLabel;
class QPlainTextEdit;

namespace merge {

class MergePane : public QFrame
{
    Q_OBJECT

public:
    explicit MergePane(const QString &title, bool readOnly, QWidget *parent = nullptr);

    QPlainTextEdit *editor() const { return m_editor; }

    /// Replaces the content and clears the undo/redo stacks.
    void setContent(const QString &text);
    QString content() const;

    /// Highlights [startLine, startLine + lineCount) (0-based, full width).
    /// A non-positive count clears the highlight.
    void highlightLines(int startLine, int lineCount);
    void clearHighlight();

    void setPathTooltip(const QString &path);

private:
    QLabel *m_title = nullptr;
    QPlainTextEdit *m_editor = nullptr;
};

} // namespace merge
