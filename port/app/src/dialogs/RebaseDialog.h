#pragma once

#include <QDialog>

#include "gitservice.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

// Rebase dialog: "rebase onto" ref picker with streaming progress and an
// abort action (git rebase --abort) for an interrupted rebase.
class RebaseDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RebaseDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onRebaseClicked();
    void onAbortClicked();
    void onAsyncOutput(const QString &chunk);
    void onAsyncFinished(const GitService::Result &result);

private:
    void populateRefs();

    GitService *m_git;
    QComboBox *m_ontoCombo;
    QLineEdit *m_ontoRevEdit;
    QPlainTextEdit *m_outputView;
    QPushButton *m_rebaseButton;
    QPushButton *m_abortButton;
    QLabel *m_statusLabel;
};
