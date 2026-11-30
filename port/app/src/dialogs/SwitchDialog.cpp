#include "dialogs/SwitchDialog.h"

#include <QCheckBox>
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

namespace
{

// Refs are stored on the combo items: UserRole = ref name, UserRole+1 = type
// ("branch", "remote", "tag").
constexpr int RefNameRole = Qt::UserRole;
constexpr int RefTypeRole = Qt::UserRole + 1;

} // namespace

SwitchDialog::SwitchDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("switchDialog"));
    setWindowTitle(tr("TortoiseGit - Switch (%1)").arg(git->workDir()));
    resize(700, 460);

    auto *root = new QVBoxLayout(this);

    auto *refRow = new QHBoxLayout();
    refRow->addWidget(new QLabel(tr("Switch to:"), this));
    m_refCombo = new QComboBox(this);
    m_refCombo->setObjectName(QStringLiteral("refCombo"));
    refRow->addWidget(m_refCombo, 1);
    root->addLayout(refRow);

    auto *revRow = new QHBoxLayout();
    revRow->addWidget(new QLabel(tr("Revision (arbitrary):"), this));
    m_revEdit = new QLineEdit(this);
    m_revEdit->setObjectName(QStringLiteral("revEdit"));
    m_revEdit->setPlaceholderText(tr("e.g. a SHA or refs/heads/name; overrides the picker"));
    revRow->addWidget(m_revEdit, 1);
    root->addLayout(revRow);

    m_dirtyLabel = new QLabel(this);
    m_dirtyLabel->setObjectName(QStringLiteral("dirtyLabel"));
    root->addWidget(m_dirtyLabel);

    m_stashCheck = new QCheckBox(tr("Stash local changes and re-apply them after switching"), this);
    m_stashCheck->setObjectName(QStringLiteral("stashCheck"));
    root->addWidget(m_stashCheck);

    m_outputView = new QPlainTextEdit(this);
    m_outputView->setObjectName(QStringLiteral("outputView"));
    m_outputView->setReadOnly(true);
    m_outputView->setFont(QFont(QStringLiteral("monospace")));
    m_outputView->setPlaceholderText(tr("Progress of git checkout appears here"));
    root->addWidget(m_outputView, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_switchButton = new QPushButton(tr("Switch"), this);
    m_switchButton->setObjectName(QStringLiteral("switchButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_switchButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_switchButton, &QPushButton::clicked, this, &SwitchDialog::onSwitchClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_git, &GitService::asyncOutput, this, &SwitchDialog::onAsyncOutput);
    connect(m_git, &GitService::asyncFinished, this, &SwitchDialog::onAsyncFinished);

    refresh();
}

void SwitchDialog::refresh()
{
    populateRefs();
    bool ok = false;
    QString error;
    const bool dirty = m_git->isDirty(&ok, &error);
    if (!ok) {
        m_dirtyLabel->setText(tr("git status failed: %1").arg(error));
        m_stashCheck->setEnabled(false);
        return;
    }
    m_dirtyLabel->setText(dirty ? tr("The working tree has local changes.")
                                : tr("The working tree is clean."));
    m_stashCheck->setEnabled(dirty);
    m_stashCheck->setChecked(dirty);   // stashing around the switch is the safe default
}

void SwitchDialog::populateRefs()
{
    m_refCombo->blockSignals(true);
    m_refCombo->clear();
    bool ok = false;
    QString error;
    const QList<GitService::RefInfo> refs = m_git->refs(&ok, &error);
    if (ok) {
        for (const GitService::RefInfo &ref : refs) {
            QString text = ref.name;
            if (ref.type == QLatin1String("remote"))
                text += tr(" (creates local tracking branch)");
            else if (ref.type == QLatin1String("tag"))
                text += tr(" (tag)");
            else if (ref.current)
                text += tr(" (current)");
            m_refCombo->addItem(text);
            m_refCombo->setItemData(m_refCombo->count() - 1, ref.name, RefNameRole);
            m_refCombo->setItemData(m_refCombo->count() - 1, ref.type, RefTypeRole);
        }
    } else {
        m_statusLabel->setText(tr("git for-each-ref failed: %1").arg(error));
    }
    m_refCombo->blockSignals(false);
}

void SwitchDialog::onSwitchClicked()
{
    if (m_git->isAsyncRunning())
        return;

    QString ref = m_revEdit->text().trimmed();
    QString type = QStringLiteral("revision");
    if (ref.isEmpty()) {
        if (m_refCombo->count() == 0) {
            QMessageBox::information(this, tr("TortoiseGit"),
                                     tr("There is nothing to switch to: no refs found."));
            return;
        }
        ref = m_refCombo->currentData(RefNameRole).toString();
        type = m_refCombo->currentData(RefTypeRole).toString();
    } else {
        // The typed revision might still be a known branch.
        bool ok = false;
        const QList<GitService::RefInfo> refs = m_git->refs(&ok);
        if (ok) {
            for (const GitService::RefInfo &r : refs) {
                if (r.name == ref) {
                    type = r.type;
                    break;
                }
            }
        }
    }
    if (ref.isEmpty())
        return;

    m_stashedBeforeSwitch = false;
    // Dirty-worktree guard: stash around the switch when requested (the
    // stash is re-applied afterwards; it is kept in the stash list so a
    // failed apply never loses the changes).
    if (m_stashCheck->isEnabled() && m_stashCheck->isChecked()) {
        const GitService::Result stash = m_git->stashSave(
            QStringLiteral("tortoisegit auto-stash before switching to %1").arg(ref), false, false);
        if (!stash.ok()) {
            QMessageBox::warning(this, tr("Stash failed"),
                                  tr("Could not stash the local changes:\n%1").arg(stash.combinedError()));
            return;
        }
        m_stashedBeforeSwitch = true;
    }

    QStringList args;
    if (type == QLatin1String("remote"))
        args = {QStringLiteral("checkout"), QStringLiteral("-b"), ref.mid(ref.indexOf(QLatin1Char('/')) + 1),
                 QStringLiteral("--track"), ref};
    else if (type == QLatin1String("branch"))
        args = {QStringLiteral("checkout"), ref};
    else
        args = {QStringLiteral("checkout"), QStringLiteral("--detach"), ref};

    m_outputView->clear();
    m_outputView->appendPlainText(QStringLiteral("> git %1\n").arg(args.join(QLatin1Char(' '))));
    m_switchButton->setEnabled(false);
    m_statusLabel->setText(tr("Switching to %1...").arg(ref));
    m_git->runAsync(args);
}

void SwitchDialog::onAsyncOutput(const QString &chunk)
{
    m_outputView->moveCursor(QTextCursor::End);
    m_outputView->insertPlainText(chunk);
}

void SwitchDialog::onAsyncFinished(const GitService::Result &result)
{
    m_switchButton->setEnabled(true);
    m_outputView->appendPlainText(QStringLiteral("\n[exit code %1]\n").arg(result.exitCode));

    if (m_stashedBeforeSwitch) {
        // Re-apply the auto-stash; the stash entry is kept (git stash apply)
        // so the changes survive even when the apply hits conflicts.
        const GitService::Result apply = m_git->stashApply(0);
        if (!apply.ok())
            m_statusLabel->setText(tr("Switched, but re-applying the stash failed: %1")
                                        .arg(apply.combinedError()));
    }

    if (result.ok()) {
        m_statusLabel->setText(tr("Switched to '%1'.")
            .arg(m_git->currentBranch().isEmpty()
                 ? tr("(detached HEAD)") : m_git->currentBranch()));
        refresh();
    } else {
        m_statusLabel->setText(tr("Switch failed (exit code %1): see output above.")
                                    .arg(result.exitCode));
    }
}
