#pragma once

#include <QDialog>

class GitService;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Stash manager: list of stashes (index, branch, message) with save (message,
// keep-index, include-untracked options), apply, pop and drop.
class StashManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StashManagerDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onSaveClicked();
    void onApplyClicked();
    void onPopClicked();
    void onDropClicked();

private:
    int selectedRow() const;
    void runAction(int index, bool pop, bool drop);

    GitService *m_git;
    QTableWidget *m_stashTable;
    QLineEdit *m_messageEdit;
    QCheckBox *m_keepIndexCheck;
    QCheckBox *m_includeUntrackedCheck;
    QPushButton *m_saveButton;
    QPushButton *m_applyButton;
    QPushButton *m_popButton;
    QPushButton *m_dropButton;
    QLabel *m_statusLabel;
};
