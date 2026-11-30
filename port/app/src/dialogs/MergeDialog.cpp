#include "dialogs/MergeDialog.h"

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

#include "ConflictListDialog.h"
#include "gitservice.h"

MergeDialog::MergeDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("mergeDialog"));
    setWindowTitle(tr("TortoiseGit - Merge (%1)").arg(git->workDir()));
    resize(700, 480);

    auto *root = new QVBoxLayout(this);

    auto *refRow = new QHBoxLayout();
    refRow->addWidget(new QLabel(tr("Merge:"), this));
    m_refCombo = new QComboBox(this);
    m_refCombo->setObjectName(QStringLiteral("refCombo"));
    refRow->addWidget(m_refCombo, 1);
    root->addLayout(refRow);

    auto *revRow = new QHBoxLayout();
    revRow->addWidget(new QLabel(tr("Revision (arbitrary):"), this));
    m_revEdit = new QLineEdit(this);
    m_revEdit->setObjectName(QStringLiteral("revEdit"));
    m_revEdit->setPlaceholderText(tr("e.g. a SHA; overrides the picker"));
    revRow->addWidget(m_revEdit, 1);
    root->addLayout(revRow);

    auto *strategyRow = new QHBoxLayout();
    strategyRow->addWidget(new QLabel(tr("Strategy:"), this));
    m_strategyCombo = new QComboBox(this);
    m_strategyCombo->setObjectName(QStringLiteral("strategyCombo"));
    m_strategyCombo->addItem(tr("Default (fast-forward when possible)"),
                             int(GitService::MergeStrategy::Default));
    m_strategyCombo->addItem(tr("Fast-forward only"), int(GitService::MergeStrategy::FastForwardOnly));
    m_strategyCombo->addItem(tr("No fast-forward (merge commit)"), int(GitService::MergeStrategy::NoFastForward));
    m_strategyCombo->addItem(tr("Squash"), int(GitService::MergeStrategy::Squash));
    strategyRow->addWidget(m_strategyCombo, 1);
    root->addLayout(strategyRow);

    m_outputView = new QPlainTextEdit(this);
    m_outputView->setObjectName(QStringLiteral("outputView"));
    m_outputView->setReadOnly(true);
    m_outputView->setFont(QFont(QStringLiteral("monospace")));
    m_outputView->setPlaceholderText(tr("Progress of git merge appears here"));
    root->addWidget(m_outputView, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_mergeButton = new QPushButton(tr("Merge"), this);
    m_mergeButton->setObjectName(QStringLiteral("mergeButton"));
    m_abortButton = new QPushButton(tr("Abort merge"), this);
    m_abortButton->setObjectName(QStringLiteral("abortButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addWidget(m_abortButton);
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_mergeButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_mergeButton, &QPushButton::clicked, this, &MergeDialog::onMergeClicked);
    connect(m_abortButton, &QPushButton::clicked, this, &MergeDialog::onAbortClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_git, &GitService::asyncOutput, this, &MergeDialog::onAsyncOutput);
    connect(m_git, &GitService::asyncFinished, this, &MergeDialog::onAsyncFinished);

    refresh();
}

void MergeDialog::refresh()
{
    populateRefs();
    m_abortButton->setEnabled(m_git->mergeInProgress());
}

void MergeDialog::populateRefs()
{
    m_refCombo->blockSignals(true);
    m_refCombo->clear();
    bool ok = false;
    QString error;
    const QList<GitService::RefInfo> refs = m_git->refs(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git for-each-ref failed: %1").arg(error));
    } else {
        for (const GitService::RefInfo &ref : refs) {
            QString text = ref.name;
            if (ref.current)
                text += tr(" (current)");
            m_refCombo->addItem(text, ref.name);
        }
    }
    m_refCombo->blockSignals(false);
}

void MergeDialog::onMergeClicked()
{
    if (m_git->isAsyncRunning())
        return;
    QString ref = m_revEdit->text().trimmed();
    if (ref.isEmpty()) {
        if (m_refCombo->count() == 0) {
            QMessageBox::information(this, tr("TortoiseGit"),
                                     tr("There is nothing to merge: no refs found."));
            return;
        }
        ref = m_refCombo->currentData().toString();
    }
    if (ref.isEmpty())
        return;

    const auto strategy = static_cast<GitService::MergeStrategy>(m_strategyCombo->currentData().toInt());
    const QStringList args = m_git->mergeArgs(ref, strategy);
    m_outputView->clear();
    m_outputView->appendPlainText(QStringLiteral("> git %1\n").arg(args.join(QLatin1Char(' '))));
    m_mergeButton->setEnabled(false);
    m_statusLabel->setText(tr("Merging %1...").arg(ref));
    m_git->runAsync(args);
}

void MergeDialog::onAbortClicked()
{
    const GitService::Result r = m_git->mergeAbort();
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Abort merge failed"), r.combinedError());
        return;
    }
    m_outputView->appendPlainText(tr("[merge aborted]\n"));
    refresh();
}

void MergeDialog::onAsyncOutput(const QString &chunk)
{
    m_outputView->moveCursor(QTextCursor::End);
    m_outputView->insertPlainText(chunk);
}

void MergeDialog::onAsyncFinished(const GitService::Result &result)
{
    m_mergeButton->setEnabled(true);
    m_outputView->appendPlainText(QStringLiteral("\n[exit code %1]\n").arg(result.exitCode));

    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> unmerged = m_git->unmergedFiles(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("Merge finished, but git status failed: %1").arg(error));
        refresh();
        return;
    }

    if (result.ok() && unmerged.isEmpty()) {
        m_statusLabel->setText(tr("Merged successfully."));
    } else if (!unmerged.isEmpty()) {
        m_statusLabel->setText(tr("The merge resulted in %1 conflicted file(s).")
                                    .arg(unmerged.size()));
        reviewConflicts();
    } else {
        m_statusLabel->setText(tr("Merge failed (exit code %1): see output above.")
                                    .arg(result.exitCode));
    }
    refresh();
}

void MergeDialog::reviewConflicts()
{
    if (!m_conflictsDialog) {
        m_conflictsDialog = new ConflictListDialog(m_git, this);
        m_conflictsDialog->setObjectName(QStringLiteral("conflictsDialog"));
    }
    m_conflictsDialog->refresh();
    m_conflictsDialog->show();
}
