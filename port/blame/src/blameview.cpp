#include "blameview.h"

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPainter>
#include <QHeaderView>
#include <QItemSelectionModel>

#include "authorcolors.h"

namespace {

const int kShortShaLength = 8;

} // namespace

// ---------------------------------------------------------------------------
// BlameTableModel

BlameTableModel::BlameTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void BlameTableModel::setBlameModel(const blame::BlameModel *model)
{
    beginResetModel();
    m_model = model;
    rebuildRunParity();
    endResetModel();
}

void BlameTableModel::refresh()
{
    // Repaint only (match tint / target highlight): a full reset would
    // clear the current selection, so dataChanged is used instead.
    if (!m_model || m_model->isEmpty())
        return;
    const QModelIndex topLeft = index(0, 0);
    const QModelIndex bottomRight = index(rowCount() - 1, columnCount() - 1);
    if (topLeft.isValid() && bottomRight.isValid())
        emit dataChanged(topLeft, bottomRight);
}

void BlameTableModel::rebuildRunParity()
{
    m_runParity.clear();
    if (!m_model || m_model->isEmpty())
        return;
    const auto &lines = m_model->lines;
    m_runParity.resize(lines.size());
    m_runParity[0] = 0;
    for (int row = 1; row < lines.size(); ++row)
        m_runParity[row] = (lines.at(row).sha == lines.at(row - 1).sha)
                               ? m_runParity[row - 1]
                               : quint8(m_runParity[row - 1] ^ 1);
}

int BlameTableModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_model ? m_model->lineCount() : 0;
}

int BlameTableModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return ColumnCount;
}

blame::BlameLine BlameTableModel::lineAt(int row) const
{
    if (!m_model || row < 0 || row >= m_model->lineCount())
        return blame::BlameLine();
    return m_model->lines.at(row);
}

int BlameTableModel::lineNumberAt(int row) const
{
    return lineAt(row).lineNumber;
}

int BlameTableModel::rowForLineNumber(int lineNumber) const
{
    if (!m_model)
        return -1;
    const auto &lines = m_model->lines;
    for (int row = 0; row < lines.size(); ++row) {
        if (lines.at(row).lineNumber == lineNumber)
            return row;
        if (lines.at(row).lineNumber > lineNumber)
            break; // sorted by line number
    }
    return -1;
}

bool BlameTableModel::rowShaded(int row) const
{
    if (row < 0 || row >= m_runParity.size())
        return false;
    return m_runParity.at(row) != 0;
}

QString BlameTableModel::shortShaAt(int row) const
{
    const blame::BlameLine line = lineAt(row);
    if (line.sha.isEmpty())
        return QString();
    if (line.fakeAncestor)
        return QStringLiteral("(no commit)");
    return QStringView{line.sha}.left(kShortShaLength).toString();
}

QString BlameTableModel::dateAt(int row) const
{
    const blame::BlameLine line = lineAt(row);
    if (line.authorTime == 0)
        return QString();
    return blame::BlameModel::formatDate(line.authorTime, line.authorTz);
}

QVariant BlameTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || !m_model)
        return QVariant();
    const blame::BlameLine line = lineAt(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case LineColumn: return line.lineNumber;
        case ShaColumn: return shortShaAt(index.row());
        case AuthorColumn: return line.author;
        case DateColumn: return dateAt(index.row());
        case TextColumn: return line.text;
        }
        return QVariant();
    }
    if (role == Qt::TextAlignmentRole) {
        if (index.column() == LineColumn || index.column() == ShaColumn)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    if (role == Qt::ToolTipRole) {
        if (index.column() == ShaColumn) {
            return line.fakeAncestor
                ? QStringLiteral("Line not in any commit (uncommitted)")
                : line.sha;
        }
        if (index.column() == AuthorColumn)
            return line.author;
        if (index.column() == TextColumn)
            return line.text;
    }
    if (role == Qt::FontRole) {
        // Boundary and uncommitted lines are rendered italic.
        if ((line.boundary || line.fakeAncestor)
            && index.column() != TextColumn) {
            QFont font = optionFont();
            font.setItalic(true);
            return font;
        }
    }
    return QVariant();
}

QFont BlameTableModel::optionFont() const
{
    return QApplication::font();
}

QVariant BlameTableModel::headerData(int section, Qt::Orientation orientation,
                                     int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QAbstractTableModel::headerData(section, orientation, role);
    switch (section) {
    case LineColumn: return QStringLiteral("Line");
    case ShaColumn: return QStringLiteral("Commit");
    case AuthorColumn: return QStringLiteral("Author");
    case DateColumn: return QStringLiteral("Date");
    case TextColumn: return QStringLiteral("Text");
    }
    return QVariant();
}

// ---------------------------------------------------------------------------
// BlameDelegate

void BlameDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const
{
    painter->save();
    const bool selected = option.state & QStyle::State_Selected;

    // Background: commit-run shading < search match tint < target line
    // highlight < selection (strongest wins).
    QColor background;
    if (m_view->tableModel()->rowShaded(index.row()))
        background = QColor(247, 247, 249);
    if (m_view->isMatch(m_view->tableModel()->lineNumberAt(index.row())))
        background = QColor(255, 250, 205, 150);
    if (m_view->tableModel()->lineNumberAt(index.row()) == m_view->targetLine())
        background = QColor(255, 224, 130, 210);
    if (selected)
        background = option.palette.highlight().color();

    painter->fillRect(option.rect, background);

    if (!selected
        && m_view->tableModel()->lineNumberAt(index.row()) == m_view->targetLine()) {
        painter->setPen(QColor(200, 155, 0));
        painter->drawLine(option.rect.topLeft(), option.rect.topRight());
        painter->drawLine(option.rect.bottomLeft(), option.rect.bottomRight());
    }

    const BlameTableModel *model = m_view->tableModel();
    const blame::BlameLine line = model ? model->lineAt(index.row())
                                        : blame::BlameLine();
    const bool boundary = line.boundary || line.fakeAncestor;

    QString text;
    QColor textColor = option.palette.text().color();
    QFont font = option.font;
    if (boundary)
        font.setItalic(true);

    switch (index.column()) {
    case BlameTableModel::LineColumn:
        text = QString::number(line.lineNumber);
        textColor = QColor(120, 120, 120);
        break;
    case BlameTableModel::ShaColumn:
        text = model ? model->shortShaAt(index.row()) : QString();
        textColor = QColor(110, 110, 110);
        break;
    case BlameTableModel::AuthorColumn:
        text = line.author;
        if (!line.author.isEmpty()) {
            textColor = blame::AuthorColors::textColor(line.author);
            font.setBold(true);
            if (boundary)
                textColor = textColor.darker();
        }
        break;
    case BlameTableModel::DateColumn:
        text = model ? model->dateAt(index.row()) : QString();
        break;
    default:
        text = line.text;
        break;
    }

    painter->setFont(font);
    painter->setPen(selected ? option.palette.highlightedText().color()
                             : textColor);
    const Qt::Alignment align = (index.column() == BlameTableModel::LineColumn
                                 || index.column() == BlameTableModel::ShaColumn)
        ? (Qt::AlignRight | Qt::AlignVCenter)
        : (Qt::AlignLeft | Qt::AlignVCenter);
    const QRect textRect = option.rect.adjusted(6, 0, -6, 0);
    painter->drawText(textRect, align, text);
    painter->restore();
}

// ---------------------------------------------------------------------------
// BlameView

BlameView::BlameView(QWidget *parent)
    : QTableView(parent)
{
    m_tableModel = new BlameTableModel(this);
    setModel(m_tableModel);
    setItemDelegate(new BlameDelegate(this));

    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::MultiSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setTabKeyNavigation(false);
    setAlternatingRowColors(false);
    setShowGrid(false);
    setWordWrap(false);

    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    setFont(mono);
    verticalHeader()->setVisible(false);
    verticalHeader()->setDefaultSectionSize(fontMetrics().height() + 4);

    horizontalHeader()->setStretchLastSection(false);
    horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    applyColumnWidths();

    connect(selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            &BlameView::onCurrentRowChanged);
}

void BlameView::applyColumnWidths()
{
    const int charWidth = fontMetrics().horizontalAdvance(QLatin1Char('M'));
    setColumnWidth(BlameTableModel::LineColumn, charWidth * 8);
    setColumnWidth(BlameTableModel::ShaColumn, charWidth * 11);
    setColumnWidth(BlameTableModel::AuthorColumn, charWidth * 20);
    setColumnWidth(BlameTableModel::DateColumn, charWidth * 18);
    setColumnWidth(BlameTableModel::TextColumn, charWidth * 40);
}

void BlameView::setBlameModel(const blame::BlameModel *model)
{
    m_targetLine = 0;
    m_matchLines.clear();
    m_tableModel->setBlameModel(model);
    applyColumnWidths();
    if (model && !model->isEmpty())
        setCurrentIndex(m_tableModel->index(0, 0));
}

const blame::BlameModel *BlameView::blameModel() const
{
    return m_tableModel->blameModel();
}

int BlameView::currentLineNumber() const
{
    const QModelIndex current = currentIndex();
    return current.isValid() ? m_tableModel->lineNumberAt(current.row()) : 0;
}

void BlameView::setCurrentLineNumber(int lineNumber)
{
    const int row = rowForLineNumber(lineNumber);
    if (row < 0)
        return;
    setCurrentIndex(m_tableModel->index(row, 0));
    scrollTo(m_tableModel->index(row, 0), QAbstractItemView::PositionAtCenter);
}

void BlameView::setTargetLine(int lineNumber)
{
    m_targetLine = lineNumber;
    m_tableModel->refresh(); // repaint
    if (lineNumber > 0)
        setCurrentLineNumber(lineNumber);
}

void BlameView::setMatchLines(const QSet<int> &lineNumbers)
{
    m_matchLines = lineNumbers;
    m_tableModel->refresh();
}

void BlameView::clearMatches()
{
    m_matchLines.clear();
    m_tableModel->refresh();
}

int BlameView::rowForLineNumber(int lineNumber) const
{
    return m_tableModel->rowForLineNumber(lineNumber);
}

QString BlameView::copySelection() const
{
    QStringList rows;
    const QModelIndexList selected = selectionModel()->selectedRows();
    for (const QModelIndex &index : selected) {
        const blame::BlameLine line = m_tableModel->lineAt(index.row());
        rows.append(QStringList{QString::number(line.lineNumber),
                                m_tableModel->shortShaAt(index.row()),
                                line.author,
                                m_tableModel->dateAt(index.row()),
                                line.text}
                        .join(QLatin1Char('\t')));
    }
    return rows.join(QLatin1Char('\n'));
}

void BlameView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy)) {
        const QString text = copySelection();
        if (!text.isEmpty()) {
            QApplication::clipboard()->setText(text);
            event->accept();
            return;
        }
    }
    QTableView::keyPressEvent(event);
}

void BlameView::onCurrentRowChanged(const QModelIndex &current,
                                    const QModelIndex &previous)
{
    Q_UNUSED(previous);
    emit currentLineChanged(current.isValid()
                                ? m_tableModel->lineNumberAt(current.row())
                                : 0);
}
