#pragma once

#include <QDialog>

#include "gitservice.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

// Clone dialog: repository URL, target directory, recursive-submodules
// checkbox and a streaming output pane (git clone --progress). The URL and
// target are prefilled from the CLI (--url / --path, section 5.1).
class CloneDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CloneDialog(GitService *git, const QString &urlPrefill = QString(),
                         const QString &targetPrefill = QString(), QWidget *parent = nullptr);

private slots:
    void onBrowseClicked();
    void onCloneClicked();
    void onAsyncOutput(const QString &chunk);
    void onAsyncFinished(const GitService::Result &result);

private:
    GitService *m_git;
    QLineEdit *m_urlEdit;
    QLineEdit *m_targetEdit;
    QCheckBox *m_recursiveCheck;
    QPlainTextEdit *m_outputView;
    QPushButton *m_cloneButton;
    QLabel *m_statusLabel;
};
