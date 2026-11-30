#pragma once

#include <QAbstractTableModel>
#include <QList>

#include "gitservice.h"

// Table model over `git status --porcelain` output for the Commit dialog.
// Column 0 carries the "staged" checkbox; toggling it stages or unstages the
// file through the GitService and reloads the status.
class StatusModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column
    {
        ColStaged = 0,
        ColStatus,
        ColPath,
        ColumnCount
    };

    explicit StatusModel(GitService *git, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::CheckStateRole) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // Reloads the entries from `git status`. Returns false and fills errorString()
    // when git fails.
    bool refresh();

    GitService::StatusEntry entry(int row) const;
    int stagedCount() const;

    QString errorString() const { return m_error; }

private:
    GitService *m_git;
    QList<GitService::StatusEntry> m_entries;
    QString m_error;
};
