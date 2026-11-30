#pragma once

#include <QDialog>

class GitService;
class QLabel;
class QLineEdit;
class QPushButton;

// Rename dialog: git mv with --from / --to prefill (ROADMAP-PHASE2.md 5.1).
class RenameDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RenameDialog(GitService *git, const QString &fromPrefill = QString(),
                           const QString &toPrefill = QString(), QWidget *parent = nullptr);

private slots:
    void onBrowseFromClicked();
    void onBrowseToClicked();
    void onRenameClicked();

private:
    GitService *m_git;
    QLineEdit *m_fromEdit;
    QLineEdit *m_toEdit;
    QPushButton *m_renameButton;
    QLabel *m_statusLabel;
};
