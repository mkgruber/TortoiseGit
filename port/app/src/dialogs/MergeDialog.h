#pragma once

#include <QDialog>

#include "gitservice.h"

class ConflictListDialog;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

// Merge dialog: ref picker, merge strategy (default / fast-forward only /
// no fast-forward / squash) and a streaming output pane. When the merge
// stops with conflicts, the conflicted paths are listed in a conflicts
// dialog afterwards (from where the Resolve dialog can be opened).
class MergeDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MergeDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

    // Lists the current unmerged paths in a (non-modal) conflicts dialog;
    // called after a conflicted merge and directly by tests.
    void reviewConflicts();

    ConflictListDialog *conflictsDialog() const { return m_conflictsDialog; }

private slots:
    void onMergeClicked();
    void onAbortClicked();
    void onAsyncOutput(const QString &chunk);
    void onAsyncFinished(const GitService::Result &result);

private:
    void populateRefs();

    GitService *m_git;
    QComboBox *m_refCombo;
    QLineEdit *m_revEdit;
    QComboBox *m_strategyCombo;
    QPlainTextEdit *m_outputView;
    QPushButton *m_mergeButton;
    QPushButton *m_abortButton;
    QLabel *m_statusLabel;
    ConflictListDialog *m_conflictsDialog = nullptr;
};
