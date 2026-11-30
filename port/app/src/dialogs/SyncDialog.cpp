#include "dialogs/SyncDialog.h"

#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>

#include "gitservice.h"

SyncDialog::SyncDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("syncDialog"));
    setWindowTitle(tr("TortoiseGit - Sync (%1)").arg(git->workDir()));
    resize(900, 550);

    auto *root = new QVBoxLayout(this);

    auto *topRow = new QHBoxLayout();
    topRow->addWidget(new QLabel(tr("Remote:"), this));
    m_remoteCombo = new QComboBox(this);
    m_remoteCombo->setObjectName(QStringLiteral("remoteCombo"));
    topRow->addWidget(m_remoteCombo, 1);

    m_branchLabel = new QLabel(this);
    m_branchLabel->setObjectName(QStringLiteral("branchLabel"));
    const QString branch = git->currentBranch();
    m_branchLabel->setText(branch.isEmpty() ? tr("Branch: (none)")
                                             : tr("Branch: %1").arg(branch));
    topRow->addWidget(m_branchLabel);
    topRow->addStretch(1);

    m_fetchButton = new QPushButton(tr("Fetch"), this);
    m_fetchButton->setObjectName(QStringLiteral("fetchButton"));
    m_pullButton = new QPushButton(tr("Pull"), this);
    m_pullButton->setObjectName(QStringLiteral("pullButton"));
    m_pushButton = new QPushButton(tr("Push"), this);
    m_pushButton->setObjectName(QStringLiteral("pushButton"));
    topRow->addWidget(m_fetchButton);
    topRow->addWidget(m_pullButton);
    topRow->addWidget(m_pushButton);
    root->addLayout(topRow);

    m_outputView = new QPlainTextEdit(this);
    m_outputView->setObjectName(QStringLiteral("outputView"));
    m_outputView->setReadOnly(true);
    m_outputView->setFont(QFont(QStringLiteral("monospace")));
    m_outputView->setPlaceholderText(tr("Output of git fetch / pull / push appears here"));
    root->addWidget(m_outputView, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    bool ok = false;
    QString error;
    const QStringList remotes = m_git->remotes(&ok, &error);
    if (ok) {
        m_remoteCombo->addItems(remotes);
        m_statusLabel->setText(remotes.isEmpty() ? tr("No remotes configured.")
                                                  : tr("Ready."));
    } else {
        m_statusLabel->setText(tr("git remote failed: %1").arg(error));
    }
    m_remoteCombo->setEnabled(m_remoteCombo->count() > 0);

    connect(m_fetchButton, &QPushButton::clicked, this, &SyncDialog::onFetchClicked);
    connect(m_pullButton, &QPushButton::clicked, this, &SyncDialog::onPullClicked);
    connect(m_pushButton, &QPushButton::clicked, this, &SyncDialog::onPushClicked);
    connect(m_git, &GitService::asyncOutput, this, &SyncDialog::onAsyncOutput);
    connect(m_git, &GitService::asyncFinished, this, &SyncDialog::onAsyncFinished);
}

void SyncDialog::startOperation(const QStringList &args)
{
    if (m_git->isAsyncRunning())
        return;
    const QString remote = m_remoteCombo->currentText().trimmed();
    if (remote.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"),
                                  tr("No git remote is configured for this repository."));
        return;
    }

    m_outputView->clear();
    m_outputView->appendPlainText(QStringLiteral("> git %1 %2\n").arg(args.first(), remote));
    setButtonsEnabled(false);
    m_statusLabel->setText(tr("Running git %1 %2...").arg(args.first(), remote));
    m_git->runAsync(args + QStringList{remote});
}

void SyncDialog::onFetchClicked()
{
    startOperation({QStringLiteral("fetch")});
}

void SyncDialog::onPullClicked()
{
    startOperation({QStringLiteral("pull")});
}

void SyncDialog::onPushClicked()
{
    startOperation({QStringLiteral("push")});
}

void SyncDialog::onAsyncOutput(const QString &chunk)
{
    m_outputView->moveCursor(QTextCursor::End);
    m_outputView->insertPlainText(chunk);
}

void SyncDialog::onAsyncFinished(const GitService::Result &result)
{
    setButtonsEnabled(true);
    m_outputView->appendPlainText(QStringLiteral("\n[exit code %1]\n").arg(result.exitCode));
    if (result.exitCode == 0)
        m_statusLabel->setText(tr("Done (exit code 0)."));
    else
        m_statusLabel->setText(tr("Failed (exit code %1).").arg(result.exitCode));
}

void SyncDialog::setButtonsEnabled(bool enabled)
{
    m_fetchButton->setEnabled(enabled);
    m_pullButton->setEnabled(enabled);
    m_pushButton->setEnabled(enabled);
}
