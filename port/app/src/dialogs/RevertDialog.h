#pragma once

#include <QDialog>
#include <QStringList>

class GitService;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Revert dialog: a status list of the tracked changes with checkboxes; the
// selected paths are restored from HEAD (default) or a specified revision
// via `git restore --worktree --staged`.
class RevertDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RevertDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onRevertClicked();

private:
    void refreshTable();

    GitService *m_git;
    QTableWidget *m_pathsTable;
    QLineEdit *m_sourceEdit;
    QPushButton *m_revertButton;
    QLabel *m_statusLabel;
};
