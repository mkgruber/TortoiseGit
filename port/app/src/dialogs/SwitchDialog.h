#pragma once

#include <QDialog>

#include "gitservice.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

// Switch dialog (checkout/switch): ref picker with local branches, remote
// branches (creating a local tracking branch), tags and an arbitrary
// revision field. A dirty working tree is detected at construction and the
// user can stash + re-apply the changes around the switch.
class SwitchDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SwitchDialog(GitService *git, QWidget *parent = nullptr);

    // Re-reads refs and the dirty state; also used after a switch.
    void refresh();

private slots:
    void onSwitchClicked();
    void onAsyncOutput(const QString &chunk);
    void onAsyncFinished(const GitService::Result &result);

private:
    void populateRefs();

    GitService *m_git;
    QComboBox *m_refCombo;
    QLineEdit *m_revEdit;
    QCheckBox *m_stashCheck;
    QLabel *m_dirtyLabel;
    QPlainTextEdit *m_outputView;
    QPushButton *m_switchButton;
    QLabel *m_statusLabel;
    bool m_stashedBeforeSwitch = false;
};
