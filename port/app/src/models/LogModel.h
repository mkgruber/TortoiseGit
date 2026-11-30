#pragma once

#include <QAbstractTableModel>
#include <QList>

#include "gitservice.h"

// Table model over `git log` output for the Log dialog. The first page is
// loaded with reload(); loadMore() appends the next page ("load more").
class LogModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column
    {
        ColGraph = 0,   // placeholder for the revision graph (phase 2)
        ColSha,
        ColRefs,
        ColAuthor,
        ColDate,
        ColMessage,
        ColumnCount
    };

    explicit LogModel(GitService *git, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    bool reload();     // load the first page; false + errorString() on git failure
    bool loadMore();   // append the next page; false when there is nothing more

    GitService::LogEntry entry(int row) const;
    int pageSize() const { return m_pageSize; }
    void setPageSize(int size) { m_pageSize = size; }

    QString errorString() const { return m_error; }

private:
    GitService *m_git;
    QList<GitService::LogEntry> m_entries;
    int m_pageSize = 500;
    QString m_error;
};
