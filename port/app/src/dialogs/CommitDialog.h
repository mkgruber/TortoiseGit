#pragma once

#include <QDialog>

#include "bugtraq.h"
#include "gitservice.h"

class StatusModel;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableView;
class QWidget;

// Commit dialog: working-tree changes on the left (staged checkboxes), a diff
// of the selection on the right, message editor with recent-message history
// (CommitHistory, last 25 messages) and amend support at the bottom, plus a
// context menu on the file list to ignore files or extensions (mirrors the
// upstream CommitDlg).
//
// Wave B adds the satellite tools to that context menu: "View diff in
// TortoiseUDiff" (the staged or unstaged diff of the selected file, per its
// staged toggle) and, for image files, "Compare images"
// (tortoiseidiff <head> <worktree>).
//
// Wave C adds the bug-ID (bugtraq) row below the message editor: when
// tortoisegit.bugtraq.url/.logregex are configured, the IDs matched in the
// message are shown as links into the issue tracker (upstream CommitDlg's
// IBugTraqProvider area); the row is hidden when unconfigured.
class CommitDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CommitDialog(GitService *git, QWidget *parent = nullptr);

    StatusModel *statusModel() const { return m_model; }

    // Appends a bug ID to the commit message (the core of the "Insert bug
    // ID" helper; public so the tests can drive it without the modal
    // input dialog).
    void appendBugId(const QString &bugId);

private slots:
    void refreshStatus();
    void updateDiff();
    void onCommitClicked();
    void onAmendToggled(bool checked);
    void onRecentMessageChosen(int index);
    void onFileContextMenu(const QPoint &pos);
    void onIgnoreSelectedFile();
    void onIgnoreSelectedLocally();
    void onIgnoreByExtension();
    void onViewDiffInUdiff();
    void onCompareImages();
    void onInsertBugIdClicked();

private:
    void loadRecentMessages();
    void appendRecentMessage(const QString &message);
    GitService::StatusEntry selectedEntry() const;
    void runIgnore(const QString &pattern, bool localOnly);
    void showDiffInUdiff(const QString &diff, const QString &context);
    void updateBugIds();

    GitService *m_git;
    StatusModel *m_model;
    QTableView *m_fileTable;
    QPlainTextEdit *m_diffView;
    QPlainTextEdit *m_messageEdit;
    QComboBox *m_recentCombo;
    QCheckBox *m_amendCheck;
    QPushButton *m_commitButton;
    QPushButton *m_refreshButton;
    QLabel *m_statusLabel;

    // Bug-ID (bugtraq) row, hidden when unconfigured
    BugTraqConfig m_bugtraq;
    QWidget *m_bugtraqBox;
    QLabel *m_bugIdLabel;
    QLabel *m_bugUrlLabel;
    QPushButton *m_insertBugIdButton;
};
