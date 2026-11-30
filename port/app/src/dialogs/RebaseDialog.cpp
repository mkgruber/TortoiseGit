#include "dialogs/RebaseDialog.h"

#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>

#include "gitservice.h"

RebaseDialog::RebaseDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("rebaseDialog"));
    setWindowTitle(tr("TortoiseGit - Rebase (%1)").arg(git->workDir()));
    resize(700, 460);

    auto *root = new QVBoxLayout(this);

    auto *ontoRow = new QHBoxLayout();
    ontoRow->addWidget(new QLabel(tr("Rebase onto:"), this));
    m_ontoCombo = new QComboBox(this);
    m_ontoCombo->setObjectName(QStringLiteral("ontoCombo"));
    ontoRow->addWidget(m_ontoCombo, 1);
    root->addLayout(ontoRow);

    auto *revRow = new QHBoxLayout();
    revRow->addWidget(new QLabel(tr("Revision (arbitrary):"), this));
    m_ontoRevEdit = new QLineEdit(this);
    m_ontoRevEdit->setObjectName(QStringLiteral("ontoRevEdit"));
    m_ontoRevEdit->setPlaceholderText(tr("e.g. a SHA; overrides the picker"));
    revRow->addWidget(m_ontoRevEdit, 1);
    root->addLayout(revRow);

    m_outputView = new QPlainTextEdit(this);
    m_outputView->setObjectName(QStringLiteral("outputView"));
    m_outputView->setReadOnly(true);
    m_outputView->setFont(QFont(QStringLiteral("monospace")));
    m_outputView->setPlaceholderText(tr("Progress of git rebase appears here"));
    root->addWidget(m_outputView, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_rebaseButton = new QPushButton(tr("Rebase"), this);
    m_rebaseButton->setObjectName(QStringLiteral("rebaseButton"));
    m_abortButton = new QPushButton(tr("Abort rebase"), this);
    m_abortButton->setObjectName(QStringLiteral("abortButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addWidget(m_abortButton);
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_rebaseButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_rebaseButton, &QPushButton::clicked, this, &RebaseDialog::onRebaseClicked);
    connect(m_abortButton, &QPushButton::clicked, this, &RebaseDialog::onAbortClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_git, &GitService::asyncOutput, this, &RebaseDialog::onAsyncOutput);
    connect(m_git, &GitService::asyncFinished, this, &RebaseDialog::onAsyncFinished);

    refresh();
}

void RebaseDialog::refresh()
{
    m_ontoCombo->blockSignals(true);
    m_ontoCombo->clear();
    bool ok = false;
    QString error;
    const QList<GitService::RefInfo> refs = m_git->refs(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git for-each-ref failed: %1").arg(error));
    } else {
        for (const GitService::RefInfo &ref : refs) {
            if (ref.current)
                continue;   // rebasing onto HEAD is a no-op; skip it
            m_ontoCombo->addItem(ref.name, ref.name);
        }
    }
    m_ontoCombo->blockSignals(false);
    m_abortButton->setEnabled(m_git->rebaseInProgress());
}

void RebaseDialog::onRebaseClicked()
{
    if (m_git->isAsyncRunning())
        return;
    QString onto = m_ontoRevEdit->text().trimmed();
    if (onto.isEmpty()) {
        if (m_ontoCombo->count() == 0) {
            QMessageBox::information(this, tr("TortoiseGit"),
                                     tr("There is no ref to rebase onto."));
            return;
        }
        onto = m_ontoCombo->currentData().toString();
    }
    if (onto.isEmpty())
        return;

    const QStringList args{QStringLiteral("rebase"), onto};
    m_outputView->clear();
    m_outputView->appendPlainText(QStringLiteral("> git %1\n").arg(args.join(QLatin1Char(' '))));
    m_rebaseButton->setEnabled(false);
    m_statusLabel->setText(tr("Rebasing onto %1...").arg(onto));
    m_git->runAsync(args);
}

void RebaseDialog::onAbortClicked()
{
    const GitService::Result r = m_git->rebaseAbort();
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Abort rebase failed"), r.combinedError());
        return;
    }
    m_outputView->appendPlainText(tr("[rebase aborted]\n"));
    refresh();
}

void RebaseDialog::onAsyncOutput(const QString &chunk)
{
    m_outputView->moveCursor(QTextCursor::End);
    m_outputView->insertPlainText(chunk);
}

void RebaseDialog::onAsyncFinished(const GitService::Result &result)
{
    m_rebaseButton->setEnabled(true);
    m_outputView->appendPlainText(QStringLiteral("\n[exit code %1]\n").arg(result.exitCode));

    bool ok = false;
    const QList<GitService::StatusEntry> unmerged = m_git->unmergedFiles(&ok);
    if (result.ok() && (unmerged.isEmpty() || !ok)) {
        m_statusLabel->setText(tr("Rebase finished."));
    } else if (!unmerged.isEmpty()) {
        m_statusLabel->setText(tr("The rebase stopped: %1 conflicted file(s) remain. "
                                  "Resolve them (Resolve command), then continue in a terminal, "
                                  "or abort the rebase.").arg(unmerged.size()));
    } else {
        m_statusLabel->setText(tr("Rebase failed (exit code %1): see output above.")
                                    .arg(result.exitCode));
    }
    refresh();
}
