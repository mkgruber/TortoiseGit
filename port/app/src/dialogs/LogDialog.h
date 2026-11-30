#pragma once

#include <QDialog>

#include "gitservice.h"

class LogModel;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTableView;

// Log dialog: revision table (graph placeholder, SHA, refs, author, date,
// message) with paging ("load more"), a details pane with message body and
// changed files, and a context menu to create a branch or tag at a
// revision, checkout a revision and copy its SHA (mirrors the upstream LogDlg).
//
// Wave B adds the satellite-tool launchers: the revision menu gains
// "Show changes (unified diff)" (tortoiseudiff via a temp diff file) and
// "Revision graph" (opens the Revision Graph window at that revision); the
// changed-files menu offers "Blame" (tortoiseblame <file> --rev <rev>) and
// the unified diff of that file in that revision.
class LogDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LogDialog(GitService *git, QWidget *parent = nullptr);

    LogModel *logModel() const { return m_model; }

    // Current status line (for tests; the dialog reports action results there).
    QString statusLabelText() const;

private slots:
    void onRevisionSelected();
    void onLoadMore();
    void onContextMenu(const QPoint &pos);
    void onFileContextMenu(const QPoint &pos);
    void onCreateBranchAtRevision();
    void onSwitchToRevision();
    void onCreateTagAtRevision();
    void onCopySha();
    void onShowChangesUnified();
    void onOpenRevisionGraph();
    void onBlameFile();
    void onShowFileChangesUnified();

private:
    void showDiffInUdiff(const QString &diff, const QString &context);

    GitService *m_git;
    LogModel *m_model;
    QTableView *m_logTable;
    QPlainTextEdit *m_messageView;
    QTableWidget *m_changesTable;
    QPushButton *m_loadMoreButton;
    QLabel *m_statusLabel;
    // State of the details pane for the file context menu actions.
    QString m_currentSha;
    QList<GitService::FileChange> m_currentChanges;
};
