#pragma once

// BlameView — the monospace blame table used by tortoiseblame.
//
// Columns: Line | SHA (short) | Author | Date | Text.
//   * Author and SHA columns are painted in a stable per-author color
//     (AuthorColors); boundary commits are dimmed/italic like upstream.
//   * Runs of consecutive lines from the same commit get an alternating
//     background shade (commit blocks).
//   * The --line target row is highlighted strongly and scrolled into view.
//   * Search matches are tinted; find next/prev moves the selection.
//   * Read-only: Ctrl+C copies the selected rows as
//     "line\tsha\tauthor\tdate\ttext".
// Everything renders fine under QT_QPA_PLATFORM=offscreen (no X server).

#include <QSet>
#include <QStyledItemDelegate>
#include <QTableView>

#include "blamemodel.h"

class BlameTableModel;

class BlameView : public QTableView
{
    Q_OBJECT

public:
    explicit BlameView(QWidget *parent = nullptr);

    /// Takes a parsed model (not owned) and rebuilds the table.
    void setBlameModel(const blame::BlameModel *model);
    const blame::BlameModel *blameModel() const;
    BlameTableModel *tableModel() const { return m_tableModel; }

    /// 1-based file line of the current row; 0 if no selection.
    int currentLineNumber() const;
    /// Selects the row for line n (no-op when the line has no blame entry).
    void setCurrentLineNumber(int lineNumber);

    /// The --line target: highlighted + scrolled into view.
    int targetLine() const { return m_targetLine; }
    void setTargetLine(int lineNumber);

    /// Search match tinting (line numbers).
    void setMatchLines(const QSet<int> &lineNumbers);
    void clearMatches();
    bool isMatch(int lineNumber) const { return m_matchLines.contains(lineNumber); }
    int matchCount() const { return m_matchLines.size(); }

    /// Row index for a 1-based line number; -1 when not present.
    int rowForLineNumber(int lineNumber) const;

    /// "line\tsha\tauthor\tdate\ttext" per selected row, joined by \n.
    QString copySelection() const;

signals:
    /// Emitted when the clicked/current line changed (0 = none).
    void currentLineChanged(int lineNumber);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void onCurrentRowChanged(const QModelIndex &current, const QModelIndex &previous);

private:
    void applyColumnWidths();

    BlameTableModel *m_tableModel = nullptr;
    int m_targetLine = 0;
    QSet<int> m_matchLines;
};

/// QAbstractTableModel wrapper: 5 columns over the BlameLine vector.
class BlameTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        LineColumn = 0,
        ShaColumn = 1,
        AuthorColumn = 2,
        DateColumn = 3,
        TextColumn = 4,
        ColumnCount = 5,
    };

    explicit BlameTableModel(QObject *parent = nullptr);

    void setBlameModel(const blame::BlameModel *model);
    const blame::BlameModel *blameModel() const { return m_model; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    blame::BlameLine lineAt(int row) const;
    int lineNumberAt(int row) const;
    int rowForLineNumber(int lineNumber) const;
    /// True when the row's commit run should get the alternating shade.
    bool rowShaded(int row) const;
    /// Text shown in the SHA column (8 hex chars, "(no commit)" for fake).
    QString shortShaAt(int row) const;
    /// Short date shown in the Date column.
    QString dateAt(int row) const;
    void refresh();

private:
    void rebuildRunParity();
    QFont optionFont() const;

    const blame::BlameModel *m_model = nullptr;
    QVector<quint8> m_runParity; ///< per-row commit-run parity (shading)
};

/// Paints author colors, commit-run shading, boundary dimming, match tint
/// and the target-line highlight.
class BlameDelegate : public QStyledItemDelegate
{
public:
    explicit BlameDelegate(BlameView *view)
        : m_view(view)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

private:
    bool sameCommitAsPrevious(int row) const;
    BlameView *m_view;
};
