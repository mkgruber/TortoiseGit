#pragma once

#include <QDialog>

class GitService;
class QLabel;
class QListWidget;
class QPushButton;

// Conflicts list dialog: the plain list of unmerged paths after a conflicted
// merge, with a button to open the Resolve dialog (stage / mergetool).
class ConflictListDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ConflictListDialog(GitService *git, QWidget *parent = nullptr);

    // Reloads the unmerged paths from git status.
    void refresh();

    QListWidget *conflictList() const { return m_list; }

private slots:
    void onOpenResolveClicked();

private:
    GitService *m_git;
    QListWidget *m_list;
    QPushButton *m_resolveButton;
    QLabel *m_statusLabel;
};
