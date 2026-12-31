#pragma once

#include <QDialog>

#include "gitservice.h"

class QLabel;
class QPushButton;
class QTableWidget;

// Resolve dialog: the list of unmerged paths with per-file actions to stage,
// unstage, mark resolved, open TortoiseMerge, or run the configured git
// mergetool.
class ResolveDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ResolveDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onStageClicked();
    void onUnstageClicked();
    void onMarkResolvedClicked();
    void onMergetoolClicked();
    void onTortoiseMergeClicked();
    void onAbortMergeClicked();
    void onAsyncFinished(const GitService::Result &result);

private:
    QString selectedPath() const;

    GitService *m_git;
    QTableWidget *m_conflictsTable;
    QPushButton *m_stageButton;
    QPushButton *m_unstageButton;
    QPushButton *m_resolveButton;
    QPushButton *m_mergetoolButton;
    QPushButton *m_tortoisemergeButton;
    QPushButton *m_abortButton;
    QLabel *m_statusLabel;
};
