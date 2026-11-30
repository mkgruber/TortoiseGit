#pragma once

#include <QDialog>

class GitService;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

// Cleanup dialog: a preview of what `git clean` would remove, grouped into
// untracked files, untracked directories and ignored files, with checkboxes
// per entry; the checked entries are removed via git clean -ffd (-X for the
// ignored group).
class CleanupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CleanupDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onCleanClicked();
    void onGroupToggled(QTreeWidgetItem *group, int column);

private:
    QTreeWidgetItem *ensureGroup(const QString &title, int kind);

    GitService *m_git;
    QTreeWidget *m_tree;
    QLabel *m_statusLabel;
};
