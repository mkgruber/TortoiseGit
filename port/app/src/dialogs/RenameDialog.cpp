#include "dialogs/RenameDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "gitservice.h"

RenameDialog::RenameDialog(GitService *git, const QString &fromPrefill,
                           const QString &toPrefill, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("renameDialog"));
    setWindowTitle(tr("TortoiseGit - Rename (%1)").arg(git->workDir()));
    resize(560, 220);

    auto *root = new QVBoxLayout(this);

    auto *fromRow = new QHBoxLayout();
    fromRow->addWidget(new QLabel(tr("From:"), this));
    m_fromEdit = new QLineEdit(this);
    m_fromEdit->setObjectName(QStringLiteral("fromEdit"));
    // The prefill is an absolute path or a file inside the work tree; git mv
    // needs the repository-relative path.
    if (!fromPrefill.isEmpty()) {
        const QString relative = QDir(m_git->workDir()).relativeFilePath(fromPrefill);
        m_fromEdit->setText(relative.startsWith(QLatin1String("..")) ? fromPrefill : relative);
    }
    fromRow->addWidget(m_fromEdit, 1);
    auto *fromBrowse = new QPushButton(tr("Browse..."), this);
    fromBrowse->setObjectName(QStringLiteral("fromBrowseButton"));
    fromRow->addWidget(fromBrowse);
    root->addLayout(fromRow);

    auto *toRow = new QHBoxLayout();
    toRow->addWidget(new QLabel(tr("To:"), this));
    m_toEdit = new QLineEdit(this);
    m_toEdit->setObjectName(QStringLiteral("toEdit"));
    m_toEdit->setText(toPrefill);
    toRow->addWidget(m_toEdit, 1);
    auto *toBrowse = new QPushButton(tr("Browse..."), this);
    toBrowse->setObjectName(QStringLiteral("toBrowseButton"));
    toRow->addWidget(toBrowse);
    root->addLayout(toRow);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setText(tr("Paths are relative to the repository root."));
    root->addWidget(m_statusLabel);

    m_renameButton = new QPushButton(tr("Rename"), this);
    m_renameButton->setObjectName(QStringLiteral("renameButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_renameButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(fromBrowse, &QPushButton::clicked, this, &RenameDialog::onBrowseFromClicked);
    connect(toBrowse, &QPushButton::clicked, this, &RenameDialog::onBrowseToClicked);
    connect(m_renameButton, &QPushButton::clicked, this, &RenameDialog::onRenameClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
}

void RenameDialog::onBrowseFromClicked()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Choose the file to rename"));
    if (path.isEmpty())
        return;
    const QString relative = QDir(m_git->workDir()).relativeFilePath(path);
    m_fromEdit->setText(relative.startsWith(QLatin1String("..")) ? path : relative);
}

void RenameDialog::onBrowseToClicked()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Choose the new name"));
    if (path.isEmpty())
        return;
    const QString relative = QDir(m_git->workDir()).relativeFilePath(path);
    m_toEdit->setText(relative.startsWith(QLatin1String("..")) ? path : relative);
}

void RenameDialog::onRenameClicked()
{
    const QString from = m_fromEdit->text().trimmed();
    const QString to = m_toEdit->text().trimmed();
    if (from.isEmpty() || to.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"),
                                 tr("Both the source and the target path are required."));
        return;
    }
    if (QFileInfo(to).isAbsolute() != QFileInfo(from).isAbsolute()) {
        QMessageBox::information(this, tr("TortoiseGit"),
                                  tr("Use two repository-relative paths or two absolute paths."));
        return;
    }
    const GitService::Result r = m_git->move(from, to);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Rename failed"), r.combinedError());
        return;
    }
    m_statusLabel->setText(tr("Renamed '%1' to '%2'.").arg(from, to));
}
