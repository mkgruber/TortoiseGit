#include "dialogs/SettingsDialog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("settingsDialog"));
    setWindowTitle(tr("TortoiseGit - Settings (%1)").arg(git->workDir()));
    resize(800, 500);

    // --- General tab: user identity via `git config`
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setObjectName(QStringLiteral("userNameEdit"));
    m_emailEdit = new QLineEdit(this);
    m_emailEdit->setObjectName(QStringLiteral("userEmailEdit"));

    auto *generalPage = new QWidget(this);
    auto *generalForm = new QFormLayout(generalPage);
    generalForm->addRow(tr("Name (user.name):"), m_nameEdit);
    generalForm->addRow(tr("Email (user.email):"), m_emailEdit);
    auto *saveGeneralButton = new QPushButton(tr("Save"), generalPage);
    saveGeneralButton->setObjectName(QStringLiteral("saveGeneralButton"));
    generalForm->addRow(QString(), saveGeneralButton);

    // --- Advanced tab: searchable list of all config entries
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName(QStringLiteral("searchEdit"));
    m_searchEdit->setPlaceholderText(tr("Type to filter keys or values"));
    m_searchEdit->setClearButtonEnabled(true);

    auto *editConfigButton = new QPushButton(tr("Edit selected value..."), this);
    editConfigButton->setObjectName(QStringLiteral("editConfigButton"));

    m_configTable = new QTableWidget(this);
    m_configTable->setObjectName(QStringLiteral("configTable"));
    m_configTable->setColumnCount(2);
    m_configTable->setHorizontalHeaderLabels({tr("Key"), tr("Value")});
    m_configTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_configTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_configTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_configTable->horizontalHeader()->setStretchLastSection(true);
    m_configTable->verticalHeader()->hide();

    auto *advancedPage = new QWidget(this);
    auto *advancedLayout = new QVBoxLayout(advancedPage);
    auto *filterRow = new QHBoxLayout();
    filterRow->addWidget(new QLabel(tr("Filter:"), advancedPage));
    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(editConfigButton);
    advancedLayout->addLayout(filterRow);
    advancedLayout->addWidget(m_configTable);

    auto *tabs = new QTabWidget(this);
    tabs->addTab(generalPage, tr("General"));
    tabs->addTab(advancedPage, tr("Advanced (git config)"));

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));

    auto *root = new QVBoxLayout(this);
    root->addWidget(tabs, 1);
    root->addWidget(m_statusLabel);

    connect(saveGeneralButton, &QPushButton::clicked, this, &SettingsDialog::onSaveGeneralClicked);
    connect(editConfigButton, &QPushButton::clicked, this, &SettingsDialog::onEditSelectedClicked);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &SettingsDialog::onFilterChanged);

    refresh();
}

void SettingsDialog::refresh()
{
    bool found = false;
    const QString name = m_git->configGet(QStringLiteral("user.name"), &found);
    m_nameEdit->setText(found ? name : QString());
    const QString email = m_git->configGet(QStringLiteral("user.email"), &found);
    m_emailEdit->setText(found ? email : QString());

    bool ok = false;
    QString error;
    m_configEntries = m_git->configList(&ok, &error);
    m_configTable->setRowCount(m_configEntries.size());
    for (int row = 0; row < m_configEntries.size(); ++row) {
        const GitService::ConfigEntry &entry = m_configEntries.at(row);
        m_configTable->setItem(row, 0, new QTableWidgetItem(entry.key));
        m_configTable->setItem(row, 1, new QTableWidgetItem(entry.value));
    }
    applyFilter(m_searchEdit->text());

    m_statusLabel->setText(ok ? QString() : tr("git config failed: %1").arg(error));
}

void SettingsDialog::onSaveGeneralClicked()
{
    const QString name = m_nameEdit->text().trimmed();
    const QString email = m_emailEdit->text().trimmed();

    const GitService::Result nameResult = name.isEmpty()
        ? m_git->configUnset(QStringLiteral("user.name"))
        : m_git->configSet(QStringLiteral("user.name"), name);
    if (!nameResult.ok()) {
        QMessageBox::critical(this, tr("TortoiseGit"),
                              tr("Could not save user.name:\n%1").arg(nameResult.combinedError()));
        return;
    }

    const GitService::Result emailResult = email.isEmpty()
        ? m_git->configUnset(QStringLiteral("user.email"))
        : m_git->configSet(QStringLiteral("user.email"), email);
    if (!emailResult.ok()) {
        QMessageBox::critical(this, tr("TortoiseGit"),
                              tr("Could not save user.email:\n%1").arg(emailResult.combinedError()));
        return;
    }

    refresh();
    m_statusLabel->setText(tr("Settings saved."));
}

void SettingsDialog::onEditSelectedClicked()
{
    const int row = m_configTable->currentRow();
    if (row < 0 || row >= m_configEntries.size())
        return;
    const GitService::ConfigEntry entry = m_configEntries.at(row);

    bool accepted = false;
    const QString value = QInputDialog::getText(this, tr("Edit configuration value"),
                                                entry.key, QLineEdit::Normal, entry.value, &accepted);
    if (!accepted)
        return;

    const GitService::Result r = m_git->configSet(entry.key, value);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("TortoiseGit"), r.combinedError());
        return;
    }
    refresh();
    m_statusLabel->setText(tr("Set '%1'.").arg(entry.key));
}

void SettingsDialog::onFilterChanged(const QString &text)
{
    applyFilter(text);
}

void SettingsDialog::applyFilter(const QString &text)
{
    const bool empty = text.trimmed().isEmpty();
    for (int row = 0; row < m_configTable->rowCount(); ++row) {
        const QString key = m_configTable->item(row, 0) ? m_configTable->item(row, 0)->text() : QString();
        const QString value = m_configTable->item(row, 1) ? m_configTable->item(row, 1)->text() : QString();
        const bool match = empty || key.contains(text, Qt::CaseInsensitive)
            || value.contains(text, Qt::CaseInsensitive);
        m_configTable->setRowHidden(row, !match);
    }
}
