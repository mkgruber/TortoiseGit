#pragma once

// DiffView — the read-only monospace diff pane used by tortoiseudiff.
//
// Renders the WHOLE parsed diff in one document (like upstream TortoiseUDiff,
// which shows the entire patch in a single editor), with full-width line
// colors (added/removed/hunk header), a two-column old/new line-number
// gutter, file/hunk navigation anchors and find. Everything renders fine
// under QT_QPA_PLATFORM=offscreen (no X server needed).

#include <QPlainTextEdit>
#include <QVector>

#include "diffmodel.h"

class DiffView : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit DiffView(QWidget *parent = nullptr);

    /// Rebuilds the document from the given model (nullptr clears the view).
    void setModel(const udiff::DiffModel *model);
    const udiff::DiffModel *currentModel() const { return m_model; }

    int fileCount() const { return m_fileStartBlocks.size(); }
    /// File whose start block is at or before the cursor.
    int currentFileIndex() const;
    bool gotoFile(int index);

    int hunkCount() const { return m_hunkBlocks.size(); }
    /// Index of the hunk at (or before) the cursor; -1 if before the first.
    int currentHunkIndex() const;
    bool gotoHunk(int index);

    /// Moves the cursor to the next match (wraps around). Returns false when
    /// the needle does not occur anywhere in the document.
    bool findText(const QString &needle, bool backward, bool caseSensitive,
                  bool *wrapped = nullptr);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    struct BlockNumbers {
        int oldNum = -1;
        int newNum = -1;
    };
    class GutterArea;

    void updateGutterGeometry();
    int gutterWidth() const;
    void gutterPaintEvent(QPaintEvent *event);

    const udiff::DiffModel *m_model = nullptr;
    QVector<BlockNumbers> m_blockNumbers;
    QVector<int> m_fileStartBlocks;
    QVector<int> m_hunkBlocks;
    GutterArea *m_gutter = nullptr;
};

/// Child widget painted over the viewport's left margin (line numbers).
class DiffView::GutterArea : public QWidget
{
public:
    explicit GutterArea(DiffView *view)
        : QWidget(view)
        , m_view(view)
    {
        setAutoFillBackground(false);
        setMouseTracking(false);
    }

    QSize sizeHint() const override { return QSize(m_view->gutterWidth(), 0); }

protected:
    void paintEvent(QPaintEvent *event) override { m_view->gutterPaintEvent(event); }

private:
    DiffView *m_view;
};
