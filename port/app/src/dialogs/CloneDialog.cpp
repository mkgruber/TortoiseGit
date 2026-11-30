#include "dialogs/CloneDialog.h"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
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

CloneDialog::CloneDialog(GitService *git, const QString &urlPrefill, const QString &targetPrefill, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("cloneDialog"));
    setWindowTitle(tr("TortoiseGit - Clone"));
    resize(700, 420);

    auto *root = new QVBoxLayout(this);

    auto *form = new QHBoxLayout();
    form->addWidget(new QLabel(tr("Repository URL:"), this));
    m_urlEdit = new QLineEdit(this);
    m_urlEdit->setObjectName(QStringLiteral("urlEdit"));
    m_urlEdit->setText(urlPrefill);
    form->addWidget(m_urlEdit, 1);
    root->addLayout(form);

    auto *targetRow = new QHBoxLayout();
    targetRow->addWidget(new QLabel(tr("Clone into:"), this));
    m_targetEdit = new QLineEdit(this);
    m_targetEdit->setObjectName(QStringLiteral("targetEdit"));
    m_targetEdit->setText(targetPrefill);
    targetRow->addWidget(m_targetEdit, 1);
    auto *browseButton = new QPushButton(tr("Browse..."), this);
    browseButton->setObjectName(QStringLiteral("browseButton"));
    targetRow->addWidget(browseButton);
    root->addLayout(targetRow);

    m_recursiveCheck = new QCheckBox(tr("Include submodules (recursive)"), this);
    m_recursiveCheck->setObjectName(QStringLiteral("recursiveCheck"));
    root->addWidget(m_recursiveCheck);

    m_outputView = new QPlainTextEdit(this);
    m_outputView->setObjectName(QStringLiteral("outputView"));
    m_outputView->setReadOnly(true);
    m_outputView->setFont(QFont(QStringLiteral("monospace")));
    m_outputView->setPlaceholderText(tr("Progress of git clone appears here"));
    root->addWidget(m_outputView, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_cloneButton = new QPushButton(tr("Clone"), this);
    m_cloneButton->setObjectName(QStringLiteral("cloneButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_cloneButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(browseButton, &QPushButton::clicked, this, &CloneDialog::onBrowseClicked);
    connect(m_cloneButton, &QPushButton::clicked, this, &CloneDialog::onCloneClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_git, &GitService::asyncOutput, this, &CloneDialog::onAsyncOutput);
    connect(m_git, &GitService::asyncFinished, this, &CloneDialog::onAsyncFinished);
}

void CloneDialog::onBrowseClicked()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Clone into directory"));
    if (!dir.isEmpty())
        m_targetEdit->setText(dir);
}

void CloneDialog::onCloneClicked()
{
    if (m_git->isAsyncRunning())
        return;
    const QString url = m_urlEdit->text().trimmed();
    if (url.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("Please enter a repository URL."));
        return;
    }

    // git clone creates the target inside its parent directory, so the
    // streaming process runs there (or in the home directory for relative
    // targets).
    const QString target = m_targetEdit->text().trimmed();
    QString parentDir = QDir::homePath();
    if (!target.isEmpty()) {
        const QString parent = QFileInfo(QDir::isAbsolutePath(target)
                                            ? target : QDir(QDir::homePath()).filePath(target)).absolutePath();
        if (QFileInfo(parent).isDir())
            parentDir = parent;
    }
    m_git->setWorkDir(parentDir);

    m_outputView->clear();
    m_outputView->appendPlainText(QStringLiteral("> git %1\n")
        .arg(m_git->cloneArgs(url, target, m_recursiveCheck->isChecked()).join(QLatin1Char(' '))));
    m_cloneButton->setEnabled(false);
    m_statusLabel->setText(tr("Cloning..."));
    m_git->runAsync(m_git->cloneArgs(url, target, m_recursiveCheck->isChecked()));
}

void CloneDialog::onAsyncOutput(const QString &chunk)
{
    m_outputView->moveCursor(QTextCursor::End);
    m_outputView->insertPlainText(chunk);
}

void CloneDialog::onAsyncFinished(const GitService::Result &result)
{
    m_cloneButton->setEnabled(true);
    m_outputView->appendPlainText(QStringLiteral("\n[exit code %1]\n").arg(result.exitCode));
    if (result.ok())
        m_statusLabel->setText(tr("Cloned '%1' into '%2'.")
            .arg(m_urlEdit->text().trimmed(), m_targetEdit->text().trimmed()));
    else
        m_statusLabel->setText(tr("Clone failed (exit code %1).").arg(result.exitCode));
}
