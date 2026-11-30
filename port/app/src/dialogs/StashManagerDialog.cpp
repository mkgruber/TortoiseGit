#include "dialogs/StashManagerDialog.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "gitservice.h"

StashManagerDialog::StashManagerDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("stashManagerDialog"));
    setWindowTitle(tr("TortoiseGit - Stashes (%1)").arg(git->workDir()));
    resize(720, 480);

    auto *root = new QVBoxLayout(this);

    m_stashTable = new QTableWidget(this);
    m_stashTable->setObjectName(QStringLiteral("stashTable"));
    m_stashTable->setColumnCount(3);
    m_stashTable->setHorizontalHeaderLabels({tr("Stash"), tr("Branch"), tr("Message")});
    m_stashTable->horizontalHeader()->setStretchLastSection(true);
    m_stashTable->verticalHeader()->hide();
    m_stashTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_stashTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_stashTable->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_stashTable, 1);

    auto *saveBox = new QGroupBox(tr("Save current changes as a stash"), this);
    saveBox->setObjectName(QStringLiteral("saveBox"));
    auto *form = new QFormLayout(saveBox);
    m_messageEdit = new QLineEdit(saveBox);
    m_messageEdit->setObjectName(QStringLiteral("messageEdit"));
    m_messageEdit->setPlaceholderText(tr("Stash message (optional)"));
    form->addRow(tr("Message:"), m_messageEdit);
    m_keepIndexCheck = new QCheckBox(tr("Keep staged changes in the index (keep-index)"), saveBox);
    m_keepIndexCheck->setObjectName(QStringLiteral("keepIndexCheck"));
    form->addRow(QString(), m_keepIndexCheck);
    m_includeUntrackedCheck = new QCheckBox(tr("Include untracked files"), saveBox);
    m_includeUntrackedCheck->setObjectName(QStringLiteral("includeUntrackedCheck"));
    form->addRow(QString(), m_includeUntrackedCheck);
    m_saveButton = new QPushButton(tr("Save"), saveBox);
    m_saveButton->setObjectName(QStringLiteral("saveButton"));
    form->addRow(QString(), m_saveButton);
    root->addWidget(saveBox);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_applyButton = new QPushButton(tr("Apply"), this);
    m_applyButton->setObjectName(QStringLiteral("applyButton"));
    m_popButton = new QPushButton(tr("Pop"), this);
    m_popButton->setObjectName(QStringLiteral("popButton"));
    m_dropButton = new QPushButton(tr("Drop"), this);
    m_dropButton->setObjectName(QStringLiteral("dropButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_applyButton);
    buttonRow->addWidget(m_popButton);
    buttonRow->addWidget(m_dropButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_saveButton, &QPushButton::clicked, this, &StashManagerDialog::onSaveClicked);
    connect(m_applyButton, &QPushButton::clicked, this, &StashManagerDialog::onApplyClicked);
    connect(m_popButton, &QPushButton::clicked, this, &StashManagerDialog::onPopClicked);
    connect(m_dropButton, &QPushButton::clicked, this, &StashManagerDialog::onDropClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    refresh();
}

void StashManagerDialog::refresh()
{
    bool ok = false;
    QString error;
    const QList<GitService::StashInfo> stashes = m_git->stashList(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git stash list failed: %1").arg(error));
        m_stashTable->setRowCount(0);
    } else {
        m_stashTable->setRowCount(stashes.size());
        for (int row = 0; row < stashes.size(); ++row) {
            const GitService::StashInfo &stash = stashes.at(row);
            m_stashTable->setItem(row, 0,
                new QTableWidgetItem(QStringLiteral("stash@{%1}").arg(stash.index)));
            m_stashTable->setItem(row, 1, new QTableWidgetItem(stash.branch));
            m_stashTable->setItem(row, 2, new QTableWidgetItem(stash.subject));
        }
    }
    const bool hasRows = m_stashTable->rowCount() > 0;
    m_applyButton->setEnabled(hasRows);
    m_popButton->setEnabled(hasRows);
    m_dropButton->setEnabled(hasRows);
}

int StashManagerDialog::selectedRow() const
{
    const int row = m_stashTable->currentRow();
    return (row >= 0 && row < m_stashTable->rowCount()) ? row : -1;
}

void StashManagerDialog::onSaveClicked()
{
    const GitService::Result r = m_git->stashSave(m_messageEdit->text(),
                                                  m_keepIndexCheck->isChecked(),
                                                  m_includeUntrackedCheck->isChecked());
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Stash failed"), r.combinedError());
        return;
    }
    m_messageEdit->clear();
    refresh();
    m_statusLabel->setText(tr("Saved as a new stash."));
}

void StashManagerDialog::runAction(int index, bool pop, bool drop)
{
    if (index < 0)
        return;
    GitService::Result r;
    if (pop)
        r = m_git->stashPop(index);
    else if (drop)
        r = m_git->stashDrop(index);
    else
        r = m_git->stashApply(index);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Stash action failed"), r.combinedError());
        return;
    }
    refresh();
    m_statusLabel->setText(pop ? tr("Popped stash@{%1}.").arg(index)
                          : drop ? tr("Dropped stash@{%1}.").arg(index)
                                 : tr("Applied stash@{%1}.").arg(index));
}

void StashManagerDialog::onApplyClicked()
{
    runAction(selectedRow(), false, false);
}

void StashManagerDialog::onPopClicked()
{
    runAction(selectedRow(), true, false);
}

void StashManagerDialog::onDropClicked()
{
    const int row = selectedRow();
    if (row < 0)
        return;
    if (QMessageBox::question(this, tr("Drop stash"),
            tr("Drop stash@{%1}? The stashed changes will be lost.").arg(row),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    runAction(row, false, true);
}
