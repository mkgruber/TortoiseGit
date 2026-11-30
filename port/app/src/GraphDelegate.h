#pragma once

#include <QStyledItemDelegate>

class GraphModel;

// Paints the graph column of the Revision Graph dialog with QPainter: for
// every cell (row) it draws the pieces of all lane edges passing through that
// row as smooth bezier curves (clipped to the cell rectangle, so multi-row
// edges are composed seamlessly from the cells they cross), then the commit
// node in its lane color. First-parent edges are drawn with a wider pen
// (upstream revision graph look); a root/orphan node is drawn as a filled
// square, everything else as a circle. All other columns fall through to the
// default delegate painting.
class GraphDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    static constexpr int LaneWidth = 18;    // horizontal distance between two lanes
    static constexpr int NodeRadius = 4;   // commit node radius

    explicit GraphDelegate(GraphModel *model, QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // Width the graph column needs for the current lane count (horizontal
    // scrolling takes over when the table viewport is narrower).
    int graphColumnWidth() const;

private:
    GraphModel *m_model;
};
