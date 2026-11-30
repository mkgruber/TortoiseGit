#include "dialogs/TagManagerDialog.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "gitservice.h"

TagManagerDialog::TagManagerDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("tagManagerDialog"));
    setWindowTitle(tr("TortoiseGit - Tags (%1)").arg(git->workDir()));
    resize(720, 480);

    auto *root = new QVBoxLayout(this);

    m_tagTable = new QTableWidget(this);
    m_tagTable->setObjectName(QStringLiteral("tagTable"));
    m_tagTable->setColumnCount(3);
    m_tagTable->setHorizontalHeaderLabels({tr("Tag"), tr("Target"), tr("Type")});
    m_tagTable->horizontalHeader()->setStretchLastSection(true);
    m_tagTable->verticalHeader()->hide();
    m_tagTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tagTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tagTable->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_tagTable, 1);

    auto *createBox = new QGroupBox(tr("Create tag"), this);
    createBox->setObjectName(QStringLiteral("createBox"));
    auto *form = new QFormLayout(createBox);
    m_nameEdit = new QLineEdit(createBox);
    m_nameEdit->setObjectName(QStringLiteral("nameEdit"));
    form->addRow(tr("Name:"), m_nameEdit);
    m_revEdit = new QLineEdit(createBox);
    m_revEdit->setObjectName(QStringLiteral("revEdit"));
    m_revEdit->setText(QStringLiteral("HEAD"));
    form->addRow(tr("At revision:"), m_revEdit);
    m_annotatedCheck = new QCheckBox(tr("Annotated tag"), createBox);
    m_annotatedCheck->setObjectName(QStringLiteral("annotatedCheck"));
    form->addRow(QString(), m_annotatedCheck);
    m_messageEdit = new QPlainTextEdit(createBox);
    m_messageEdit->setObjectName(QStringLiteral("messageEdit"));
    m_messageEdit->setPlaceholderText(tr("Tag message (annotated tags only)"));
    m_messageEdit->setEnabled(false);
    form->addRow(tr("Message:"), m_messageEdit);
    m_createButton = new QPushButton(tr("Create"), createBox);
    m_createButton->setObjectName(QStringLiteral("createButton"));
    form->addRow(QString(), m_createButton);
    root->addWidget(createBox);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_deleteButton = new QPushButton(tr("Delete selected"), this);
    m_deleteButton->setObjectName(QStringLiteral("deleteButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_deleteButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_annotatedCheck, &QCheckBox::toggled, m_messageEdit, &QPlainTextEdit::setEnabled);
    connect(m_createButton, &QPushButton::clicked, this, &TagManagerDialog::onCreateClicked);
    connect(m_deleteButton, &QPushButton::clicked, this, &TagManagerDialog::onDeleteClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    refresh();
}

void TagManagerDialog::refresh()
{
    bool ok = false;
    QString error;
    const QList<GitService::TagInfo> tags = m_git->tags(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git for-each-ref failed: %1").arg(error));
        m_tagTable->setRowCount(0);
    } else {
        m_tagTable->setRowCount(tags.size());
        for (int row = 0; row < tags.size(); ++row) {
            const GitService::TagInfo &tag = tags.at(row);
            m_tagTable->setItem(row, 0, new QTableWidgetItem(tag.name));
            m_tagTable->setItem(row, 1, new QTableWidgetItem(tag.target.left(8)));
            m_tagTable->setItem(row, 2, new QTableWidgetItem(
                tag.annotated ? tr("Annotated") : tr("Lightweight")));
        }
    }
    m_deleteButton->setEnabled(m_tagTable->rowCount() > 0);
}

void TagManagerDialog::onCreateClicked()
{
    const QString name = m_nameEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("Please enter a tag name."));
        return;
    }
    const QString message = m_annotatedCheck->isChecked() ? m_messageEdit->toPlainText() : QString();
    const GitService::Result r = m_git->createTag(name, m_revEdit->text().trimmed(), message);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Create tag failed"), r.combinedError());
        return;
    }
    m_nameEdit->clear();
    m_messageEdit->clear();
    refresh();
    m_statusLabel->setText(tr("Created tag '%1'.").arg(name));
}

void TagManagerDialog::onDeleteClicked()
{
    const int row = m_tagTable->currentRow();
    if (row < 0)
        return;
    const QTableWidgetItem *item = m_tagTable->item(row, 0);
    const QString name = item ? item->text() : QString();
    if (name.isEmpty())
        return;

    if (QMessageBox::question(this, tr("Delete tag"),
            tr("Delete tag '%1'?").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    const GitService::Result r = m_git->deleteTag(name);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Delete tag failed"), r.combinedError());
        return;
    }
    refresh();
    m_statusLabel->setText(tr("Deleted tag '%1'.").arg(name));
}
