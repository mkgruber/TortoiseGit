#pragma once

#include <QDialog>

#include "gitservice.h"

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

// Sync dialog: remote selection plus fetch/pull/push; the output pane streams
// the combined stdout/stderr of the running git process and the status line
// reports its exit code (mirrors the upstream SyncDlg).
class SyncDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SyncDialog(GitService *git, QWidget *parent = nullptr);

private slots:
    void onFetchClicked();
    void onPullClicked();
    void onPushClicked();
    void onAsyncOutput(const QString &chunk);
    void onAsyncFinished(const GitService::Result &result);

private:
    void startOperation(const QStringList &args);
    void setButtonsEnabled(bool enabled);

    GitService *m_git;
    QComboBox *m_remoteCombo;
    QLabel *m_branchLabel;
    QPlainTextEdit *m_outputView;
    QPushButton *m_fetchButton;
    QPushButton *m_pullButton;
    QPushButton *m_pushButton;
    QLabel *m_statusLabel;
};
