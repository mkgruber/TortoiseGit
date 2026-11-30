#include "models/StatusModel.h"

StatusModel::StatusModel(GitService *git, QObject *parent)
    : QAbstractTableModel(parent), m_git(git)
{
}

int StatusModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

int StatusModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant StatusModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size() || index.column() >= ColumnCount)
        return {};
    const GitService::StatusEntry &e = m_entries.at(index.row());

    switch (index.column()) {
    case ColStaged:
        if (role == Qt::CheckStateRole)
            return e.staged() ? Qt::Checked : Qt::Unchecked;
        if (role == Qt::DisplayRole)
            return e.statusText();
        break;
    case ColStatus:
        if (role == Qt::DisplayRole)
            return e.xyString();
        if (role == Qt::ToolTipRole)
            return tr("Index status: %1, work tree status: %2").arg(e.x, e.y);
        break;
    case ColPath:
        if (role == Qt::DisplayRole)
            return e.path;
        if (role == Qt::ToolTipRole) {
            if (!e.oldPath.isEmpty())
                return tr("Renamed from %1").arg(e.oldPath);
            return e.path;
        }
        break;
    }
    return {};
}

bool StatusModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || index.row() >= m_entries.size() || index.column() != ColStaged)
        return false;
    if (role != Qt::CheckStateRole)
        return false;

    const GitService::StatusEntry e = m_entries.at(index.row());
    const bool checked = (value.value<Qt::CheckState>() == Qt::Checked) || value.toBool();

    const GitService::Result r = checked ? m_git->stage(e.path) : m_git->unstage(e.path);
    if (!r.ok()) {
        m_error = r.combinedError();
        return false;
    }
    refresh();
    return true;
}

QVariant StatusModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case ColStaged: return tr("Staged");
    case ColStatus: return tr("X/Y");
    case ColPath: return tr("Path");
    }
    return {};
}

Qt::ItemFlags StatusModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.isValid() && index.column() == ColStaged)
        f |= Qt::ItemIsUserCheckable;
    return f;
}

bool StatusModel::refresh()
{
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> entries = m_git->status(&ok, &error);

    beginResetModel();
    m_entries = entries;
    endResetModel();

    m_error = ok ? QString() : error;
    return ok;
}

GitService::StatusEntry StatusModel::entry(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return GitService::StatusEntry();
    return m_entries.at(row);
}

int StatusModel::stagedCount() const
{
    int count = 0;
    for (const GitService::StatusEntry &e : m_entries) {
        if (e.staged())
            ++count;
    }
    return count;
}
