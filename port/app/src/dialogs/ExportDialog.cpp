#include "dialogs/ExportDialog.h"

#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "gitservice.h"

ExportDialog::ExportDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("exportDialog"));
    setWindowTitle(tr("TortoiseGit - Export (%1)").arg(git->workDir()));
    resize(560, 260);

    auto *root = new QVBoxLayout(this);

    auto *revRow = new QHBoxLayout();
    revRow->addWidget(new QLabel(tr("Revision:"), this));
    m_revEdit = new QLineEdit(this);
    m_revEdit->setObjectName(QStringLiteral("revEdit"));
    m_revEdit->setText(QStringLiteral("HEAD"));
    m_revEdit->setPlaceholderText(tr("HEAD, branch, tag or SHA"));
    revRow->addWidget(m_revEdit, 1);
    root->addLayout(revRow);

    auto *formatRow = new QHBoxLayout();
    formatRow->addWidget(new QLabel(tr("Format:"), this));
    auto *formatCombo = new QComboBox(this);
    formatCombo->setObjectName(QStringLiteral("formatCombo"));
    formatCombo->addItem(tr("tar archive"), int(GitService::ExportFormat::Tar));
    formatCombo->addItem(tr("zip archive"), int(GitService::ExportFormat::Zip));
    formatCombo->addItem(tr("directory"), int(GitService::ExportFormat::Dir));
    formatRow->addWidget(formatCombo, 1);
    root->addLayout(formatRow);

    auto *targetRow = new QHBoxLayout();
    targetRow->addWidget(new QLabel(tr("Export to:"), this));
    m_targetEdit = new QLineEdit(this);
    m_targetEdit->setObjectName(QStringLiteral("targetEdit"));
    m_targetEdit->setPlaceholderText(tr("Archive file (tar/zip) or target directory"));
    targetRow->addWidget(m_targetEdit, 1);
    auto *browseButton = new QPushButton(tr("Browse..."), this);
    browseButton->setObjectName(QStringLiteral("browseButton"));
    targetRow->addWidget(browseButton);
    root->addLayout(targetRow);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setText(tr("Exports the tree of a revision via git archive."));
    root->addWidget(m_statusLabel);

    m_exportButton = new QPushButton(tr("Export"), this);
    m_exportButton->setObjectName(QStringLiteral("exportButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_exportButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    // Keep the suggested suffix in sync with the chosen format.
    connect(formatCombo, &QComboBox::currentIndexChanged, this, [this, formatCombo](int index) {
        Q_UNUSED(index);
        const auto format = static_cast<GitService::ExportFormat>(formatCombo->currentData().toInt());
        QString target = m_targetEdit->text().trimmed();
        if (target.isEmpty())
            return;
        for (const QString &suffix : {QStringLiteral(".tar"), QStringLiteral(".zip")}) {
            if (target.endsWith(suffix, Qt::CaseInsensitive))
                target.chop(suffix.size());
        }
        if (format != GitService::ExportFormat::Dir)
            target += GitService::exportFileSuffix(format);
        m_targetEdit->setText(target);
    });

    connect(browseButton, &QPushButton::clicked, this, &ExportDialog::onBrowseClicked);
    connect(m_exportButton, &QPushButton::clicked, this, &ExportDialog::onExportClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
}

void ExportDialog::onBrowseClicked()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose the export target directory"));
    if (!dir.isEmpty())
        m_targetEdit->setText(dir);
}

void ExportDialog::onExportClicked()
{
    const auto *combo = findChild<QComboBox *>(QStringLiteral("formatCombo"));
    const auto format = combo
        ? static_cast<GitService::ExportFormat>(combo->currentData().toInt())
        : GitService::ExportFormat::Tar;
    const QString target = m_targetEdit->text().trimmed();
    if (target.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("Please enter an export target."));
        return;
    }
    const GitService::Result r = m_git->exportRevision(m_revEdit->text().trimmed(), format, target);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Export failed"), r.combinedError());
        return;
    }
    m_statusLabel->setText(tr("Exported '%1' to '%2'.")
                               .arg(m_revEdit->text().trimmed(), target));
}
