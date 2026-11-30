#include "GraphDelegate.h"

#include <QPainter>
#include <QPainterPath>

#include "models/GraphModel.h"

GraphDelegate::GraphDelegate(GraphModel *model, QObject *parent)
    : QStyledItemDelegate(parent), m_model(model)
{
}

int GraphDelegate::graphColumnWidth() const
{
    return qMax(4, m_model ? m_model->laneCount() : 1) * LaneWidth + 2 * NodeRadius + 4;
}

QSize GraphDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    if (index.column() == GraphModel::ColGraph)
        size.setWidth(graphColumnWidth());
    return size;
}

void GraphDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const
{
    if (index.column() != GraphModel::ColGraph || !m_model) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    // The cell of row r covers [option.rect.top(), +height). With the uniform
    // row height of the graph table, the center of row s is at
    // rect.top() + (s - r) * rowHeight + rowHeight/2.
    const int row = index.row();
    const int rowHeight = option.rect.height();
    const auto centerOfRow = [rowHeight, row](int row_) { return rowHeight / 2.0
        + (row_ - row) * rowHeight; };   // relative to this cell's top
    const auto laneX = [](int lane) { return NodeRadius + 4 + lane * LaneWidth + LaneWidth / 2; };

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(option.rect);
    if (option.state & QStyle::State_Selected)
        painter->fillRect(option.rect, option.palette.color(QPalette::Highlight));

    const int lastRow = m_model->rowCount() - 1;
    const QList<GraphModel::Edge> edges = m_model->edges();
    for (const GraphModel::Edge &edge : edges) {
        const int endRow = edge.toRow < 0 ? lastRow + 1 : edge.toRow;
        if (row < edge.fromRow || row > endRow)
            continue;

        const double x1 = laneX(edge.fromLane);
        const double y1 = centerOfRow(edge.fromRow);
        const double x2 = laneX(edge.toLane);
        const double y2 = centerOfRow(endRow);
        // The line keeps the color of the lane it originates from; the
        // first-parent edge is the emphasized one (wider pen).
        QColor color = GraphModel::laneColor(edge.fromLane);
        color.setAlpha(edge.firstParent ? 230 : 170);
        QPen pen(color);
        pen.setWidthF(edge.firstParent ? 2.2 : 1.2);
        painter->setPen(pen);

        QPainterPath path;
        path.moveTo(x1, y1);
        if (qFuzzyCompare(x1, x2)) {
            path.lineTo(x2, y2);
        } else {
            const double midY = (y1 + y2) / 2.0;
            path.cubicTo(QPointF(x1, midY), QPointF(x2, midY), QPointF(x2, y2));
        }
        painter->drawPath(path);
    }

    // The commit node itself.
    const int lane = m_model->commitLane(row);
    if (lane >= 0) {
        const double x = laneX(lane);
        const double y = centerOfRow(row);
        const GitService::GraphCommit commit = m_model->commit(row);
        const QColor color = GraphModel::laneColor(lane);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        if (commit.parents.isEmpty()) {
            // Root / orphan commit: a small square, like upstream's terminus.
            painter->drawRect(QRectF(x - NodeRadius, y - NodeRadius, 2 * NodeRadius, 2 * NodeRadius));
        } else {
            painter->drawEllipse(QPointF(x, y), NodeRadius, NodeRadius);
        }
    }

    painter->restore();
}
