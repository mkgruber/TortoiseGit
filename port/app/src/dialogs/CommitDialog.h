#pragma once

#include <QDialog>

class GitService;
class StatusModel;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableView;

// Commit dialog: working-tree changes on the left (staged checkboxes), a diff
// of the selection on the right, message editor with recent-message history and
// amend support at the bottom (mirrors the upstream CommitDlg).
class CommitDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CommitDialog(GitService *git, QWidget *parent = nullptr);

    StatusModel *statusModel() const { return m_model; }

private slots:
    void refreshStatus();
    void updateDiff();
    void onCommitClicked();
    void onAmendToggled(bool checked);
    void onRecentMessageChosen(int index);

private:
    void loadRecentMessages();
    void appendRecentMessage(const QString &message);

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
};
