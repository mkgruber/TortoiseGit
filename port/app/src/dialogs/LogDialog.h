#pragma once

#include <QDialog>

class GitService;
class LogModel;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTableView;

// Log dialog: revision table (graph placeholder, SHA, refs, author, date,
// message) with paging ("load more"), a details pane with message body and
// changed files, and a context menu to create a branch at / switch to a
// revision (mirrors the upstream LogDlg).
class LogDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LogDialog(GitService *git, QWidget *parent = nullptr);

    LogModel *logModel() const { return m_model; }

private slots:
    void onRevisionSelected();
    void onLoadMore();
    void onContextMenu(const QPoint &pos);
    void onCreateBranchAtRevision();
    void onSwitchToRevision();

private:
    GitService *m_git;
    LogModel *m_model;
    QTableView *m_logTable;
    QPlainTextEdit *m_messageView;
    QTableWidget *m_changesTable;
    QPushButton *m_loadMoreButton;
    QLabel *m_statusLabel;
};
