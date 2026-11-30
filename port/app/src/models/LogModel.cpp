#include "models/LogModel.h"

LogModel::LogModel(GitService *git, QObject *parent)
    : QAbstractTableModel(parent), m_git(git)
{
}

int LogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

int LogModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant LogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size() || index.column() >= ColumnCount)
        return {};
    const GitService::LogEntry &e = m_entries.at(index.row());

    if (role == Qt::UserRole)
        return e.sha;

    switch (index.column()) {
    case ColGraph:
        if (role == Qt::DisplayRole)
            return QStringLiteral("*");
        break;
    case ColSha:
        if (role == Qt::DisplayRole)
            return e.sha.left(8);
        if (role == Qt::ToolTipRole || role == Qt::UserRole)
            return e.sha;
        break;
    case ColRefs:
        if (role == Qt::DisplayRole)
            return e.refs;
        break;
    case ColAuthor:
        if (role == Qt::DisplayRole)
            return e.author;
        break;
    case ColDate:
        if (role == Qt::DisplayRole)
            return e.date;
        break;
    case ColMessage:
        if (role == Qt::DisplayRole)
            return e.subject;
        if (role == Qt::ToolTipRole)
            return e.body.isEmpty() ? e.subject : e.subject + QStringLiteral("\n\n") + e.body;
        break;
    }
    return {};
}

QVariant LogModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case ColGraph: return tr("Graph");
    case ColSha: return tr("SHA");
    case ColRefs: return tr("Refs");
    case ColAuthor: return tr("Author");
    case ColDate: return tr("Date");
    case ColMessage: return tr("Message");
    }
    return {};
}

bool LogModel::reload()
{
    bool ok = false;
    QString error;
    const QList<GitService::LogEntry> entries = m_git->log(m_pageSize, 0, &ok, &error);

    beginResetModel();
    m_entries = entries;
    endResetModel();

    m_error = ok ? QString() : error;
    return ok;
}

bool LogModel::loadMore()
{
    bool ok = false;
    QString error;
    const QList<GitService::LogEntry> entries = m_git->log(m_pageSize, m_entries.size(), &ok, &error);

    m_error = ok ? QString() : error;
    if (!ok || entries.isEmpty())
        return false;

    const int first = m_entries.size();
    const int last = first + entries.size() - 1;
    beginInsertRows(QModelIndex(), first, last);
    m_entries.append(entries);
    endInsertRows();
    return true;
}

GitService::LogEntry LogModel::entry(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return GitService::LogEntry();
    return m_entries.at(row);
}
