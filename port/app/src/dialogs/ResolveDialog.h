#pragma once

#include <QDialog>

#include "gitservice.h"

class QLabel;
class QPushButton;
class QTableWidget;

// Resolve dialog: the list of unmerged paths with per-file actions —
// stage (git add), unstage (git restore --staged), mark resolved (git add),
// and "open in merge tool", which launches `git mergetool --no-prompt` with
// the merge.tool configured in Settings. TortoiseMerge itself is Wave C
// (see README); until then external / git mergetool tools are used.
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
    QPushButton *m_abortButton;
    QLabel *m_statusLabel;
};
