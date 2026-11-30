#include "dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "apptranslations.h"
#include "hookscatalog.h"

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

    // Language picker: enumerates the installed catalogs (section B2
    // locations) and persists the choice in tortoisegit.language.
    m_languageCombo = new QComboBox(this);
    m_languageCombo->setObjectName(QStringLiteral("languageCombo"));

    auto *generalPage = new QWidget(this);
    auto *generalForm = new QFormLayout(generalPage);
    generalForm->addRow(tr("Name (user.name):"), m_nameEdit);
    generalForm->addRow(tr("Email (user.email):"), m_emailEdit);
    generalForm->addRow(tr("Language (tortoisegit.language):"), m_languageCombo);
    auto *languageHint = new QLabel(tr("The language is applied after restarting TortoiseGit."),
                                    generalPage);
    languageHint->setObjectName(QStringLiteral("languageHint"));
    generalForm->addRow(QString(), languageHint);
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

    // --- External tools tab: diff.tool / difftool.* / merge.tool / mergetool.*
    // The <tool>.path / <tool>.cmd keys follow the configured tool name, like
    // the upstream External Diff/Merge settings.
    auto *toolsPage = new QWidget(this);
    auto *toolsLayout = new QVBoxLayout(toolsPage);

    auto *diffBox = new QGroupBox(tr("Diff tool"), toolsPage);
    diffBox->setObjectName(QStringLiteral("diffBox"));
    auto *diffForm = new QFormLayout(diffBox);
    m_diffToolEdit = new QLineEdit(diffBox);
    m_diffToolEdit->setObjectName(QStringLiteral("diffToolEdit"));
    m_diffToolEdit->setPlaceholderText(tr("e.g. meld, vimdiff"));
    diffForm->addRow(tr("diff.tool:"), m_diffToolEdit);
    m_difftoolPathEdit = new QLineEdit(diffBox);
    m_difftoolPathEdit->setObjectName(QStringLiteral("difftoolPathEdit"));
    diffForm->addRow(tr("difftool.<tool>.path:"), m_difftoolPathEdit);
    m_difftoolCmdEdit = new QLineEdit(diffBox);
    m_difftoolCmdEdit->setObjectName(QStringLiteral("difftoolCmdEdit"));
    m_difftoolCmdEdit->setPlaceholderText(tr("$LOCAL and $REMOTE are available"));
    diffForm->addRow(tr("difftool.<tool>.cmd:"), m_difftoolCmdEdit);
    toolsLayout->addWidget(diffBox);

    auto *mergeBox = new QGroupBox(tr("Merge tool"), toolsPage);
    mergeBox->setObjectName(QStringLiteral("mergeBox"));
    auto *mergeForm = new QFormLayout(mergeBox);
    m_mergeToolEdit = new QLineEdit(mergeBox);
    m_mergeToolEdit->setObjectName(QStringLiteral("mergeToolEdit"));
    m_mergeToolEdit->setPlaceholderText(tr("e.g. meld, vimdiff"));
    mergeForm->addRow(tr("merge.tool:"), m_mergeToolEdit);
    m_mergetoolPathEdit = new QLineEdit(mergeBox);
    m_mergetoolPathEdit->setObjectName(QStringLiteral("mergetoolPathEdit"));
    mergeForm->addRow(tr("mergetool.<tool>.path:"), m_mergetoolPathEdit);
    m_mergetoolCmdEdit = new QLineEdit(mergeBox);
    m_mergetoolCmdEdit->setObjectName(QStringLiteral("mergetoolCmdEdit"));
    m_mergetoolCmdEdit->setPlaceholderText(tr("$BASE, $LOCAL, $REMOTE and $MERGED are available"));
    mergeForm->addRow(tr("mergetool.<tool>.cmd:"), m_mergetoolCmdEdit);
    m_keepBackupCheck = new QCheckBox(tr("Keep the .orig backup files (mergetool.keepBackup)"), mergeBox);
    m_keepBackupCheck->setObjectName(QStringLiteral("keepBackupCheck"));
    mergeForm->addRow(QString(), m_keepBackupCheck);
    toolsLayout->addWidget(mergeBox);

    auto *saveToolsButton = new QPushButton(tr("Save external tools"), toolsPage);
    saveToolsButton->setObjectName(QStringLiteral("saveExternalToolsButton"));
    toolsLayout->addWidget(saveToolsButton);
    toolsLayout->addStretch(1);

    // --- Hooks tab: enumerate the repository's hook scripts with a
    // read-only content view (Wave C; upstream's hook scripts page).
    auto *hooksPage = new QWidget(this);
    auto *hooksLayout = new QVBoxLayout(hooksPage);

    m_hooksTable = new QTableWidget(hooksPage);
    m_hooksTable->setObjectName(QStringLiteral("hooksTable"));
    m_hooksTable->setColumnCount(2);
    m_hooksTable->setHorizontalHeaderLabels({tr("Hook"), tr("State")});
    m_hooksTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_hooksTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_hooksTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_hooksTable->horizontalHeader()->setStretchLastSection(true);
    m_hooksTable->verticalHeader()->hide();

    m_hooksView = new QPlainTextEdit(hooksPage);
    m_hooksView->setObjectName(QStringLiteral("hooksView"));
    m_hooksView->setReadOnly(true);
    m_hooksView->setFont(QFont(QStringLiteral("monospace")));
    m_hooksView->setPlaceholderText(tr("Select a hook to see its content"));

    m_openHookButton = new QPushButton(tr("Open in system editor"), hooksPage);
    m_openHookButton->setObjectName(QStringLiteral("openHookButton"));
    m_openHookButton->setEnabled(false);

    m_hooksStatusLabel = new QLabel(hooksPage);
    m_hooksStatusLabel->setObjectName(QStringLiteral("hooksStatusLabel"));

    hooksLayout->addWidget(m_hooksTable, 2);
    hooksLayout->addWidget(m_hooksView, 1);
    auto *hooksButtonRow = new QHBoxLayout();
    hooksButtonRow->addStretch(1);
    hooksButtonRow->addWidget(m_openHookButton);
    hooksLayout->addLayout(hooksButtonRow);
    hooksLayout->addWidget(m_hooksStatusLabel);

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("tabs"));
    tabs->addTab(generalPage, tr("General"));
    tabs->addTab(toolsPage, tr("External tools"));
    tabs->addTab(hooksPage, tr("Hooks"));
    tabs->addTab(advancedPage, tr("Advanced (git config)"));

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));

    auto *root = new QVBoxLayout(this);
    root->addWidget(tabs, 1);
    root->addWidget(m_statusLabel);

    connect(saveGeneralButton, &QPushButton::clicked, this, &SettingsDialog::onSaveGeneralClicked);
    connect(editConfigButton, &QPushButton::clicked, this, &SettingsDialog::onEditSelectedClicked);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &SettingsDialog::onFilterChanged);
    connect(saveToolsButton, &QPushButton::clicked, this, &SettingsDialog::saveExternalTools);
    connect(m_diffToolEdit, &QLineEdit::textChanged, this, &SettingsDialog::onDiffToolChanged);
    connect(m_mergeToolEdit, &QLineEdit::textChanged, this, &SettingsDialog::onMergeToolChanged);
    connect(m_hooksTable, &QTableWidget::itemSelectionChanged,
            this, &SettingsDialog::onHooksSelectionChanged);
    connect(m_openHookButton, &QPushButton::clicked, this, &SettingsDialog::onOpenHookClicked);

    refresh();
}

void SettingsDialog::refresh()
{
    bool found = false;
    const QString name = m_git->configGet(QStringLiteral("user.name"), &found);
    m_nameEdit->setText(found ? name : QString());
    const QString email = m_git->configGet(QStringLiteral("user.email"), &found);
    m_emailEdit->setText(found ? email : QString());
    refreshLanguageCombo();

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

    refreshExternalTools();
    refreshHooks();

    m_statusLabel->setText(ok ? QString() : tr("git config failed: %1").arg(error));
}

// ---- Language picker (General tab) ------------------------------------------

void SettingsDialog::refreshLanguageCombo()
{
    // "System default" plus one entry per installed catalog; the combo
    // data carries the language code ("" = system default = config unset).
    m_languageCombo->blockSignals(true);
    m_languageCombo->clear();
    m_languageCombo->addItem(tr("System default"), QString());
    for (const QString &language : AppTranslations::availableLanguages()) {
        // Native name when Qt knows the code ("de" -> "Deutsch"), the raw
        // code is always shown so the .qm file names stay recognizable.
        const QLocale locale(language);
        const QString native = locale.nativeLanguageName();
        const QString label = native.isEmpty() ? language
            : QStringLiteral("%1 (%2)").arg(native, language);
        m_languageCombo->addItem(label, language);
    }
    const QString configured = m_git->configGet(
        QLatin1String(AppTranslations::kLanguageConfigKey));
    const int index = m_languageCombo->findData(configured);
    m_languageCombo->setCurrentIndex(index >= 0 ? index : 0);
    m_languageCombo->blockSignals(false);
}

// ---- Hooks tab ---------------------------------------------------------------

void SettingsDialog::refreshHooks()
{
    m_hooks.clear();
    m_hooksTable->setRowCount(0);
    m_hooksView->setPlainText(QString());
    m_openHookButton->setEnabled(false);

    const QString hooksDir = m_git->hooksDir();
    if (!HooksCatalog::dirExists(hooksDir)) {
        m_hooksStatusLabel->setText(tr("The hooks directory does not exist: %1")
                                        .arg(hooksDir.isEmpty() ? tr("(unknown)") : hooksDir));
        return;
    }

    m_hooks = HooksCatalog::enumerate(hooksDir);
    m_hooksTable->setRowCount(m_hooks.size());
    for (int row = 0; row < m_hooks.size(); ++row) {
        const HookInfo &info = m_hooks.at(row);
        m_hooksTable->setItem(row, 0, new QTableWidgetItem(info.name));
        m_hooksTable->setItem(row, 1,
            new QTableWidgetItem(info.isSample ? tr("Sample (inactive)")
                                : info.executable ? tr("Active")
                                                  : tr("Not executable (inactive)")));
    }
    m_hooksStatusLabel->setText(m_hooks.isEmpty()
        ? tr("No hook scripts.")
        : tr("Hooks directory: %1").arg(hooksDir));

    // Show the first hook right away (a fresh git repo only ships samples).
    if (!m_hooks.isEmpty())
        m_hooksTable->selectRow(0);
}

void SettingsDialog::showHookContent(int row)
{
    if (row < 0 || row >= m_hooks.size()) {
        m_hooksView->setPlainText(QString());
        m_openHookButton->setEnabled(false);
        return;
    }
    const HookInfo info = m_hooks.at(row);
    QString error;
    const QString content = HooksCatalog::readContent(info.path, &error);
    m_hooksView->setPlainText(content.isEmpty() ? error : content);
    m_openHookButton->setEnabled(true);
}

void SettingsDialog::onHooksSelectionChanged()
{
    showHookContent(m_hooksTable->currentRow());
}

void SettingsDialog::onOpenHookClicked()
{
    const int row = m_hooksTable->currentRow();
    if (row < 0 || row >= m_hooks.size())
        return;
    QString error;
    if (!HooksCatalog::openInSystemEditor(m_hooks.at(row).path, &error))
        QMessageBox::warning(this, tr("Open hook"), error);
}

// ---- External tools tab -----------------------------------------------------

void SettingsDialog::refreshToolFields(QLineEdit *toolEdit, QLineEdit *pathEdit,
                                        QLineEdit *cmdEdit, const QString &toolKind)
{
    // toolKind is the config section ("difftool"/"mergetool"); the tool name
    // itself lives in diff.tool / merge.tool, the per-tool keys in
    // <toolKind>.<tool>.path / .cmd.
    const QString selector = toolKind == QLatin1String("difftool")
        ? QStringLiteral("diff.tool") : QStringLiteral("merge.tool");
    const QString tool = m_git->configGet(selector);
    toolEdit->setText(tool);
    pathEdit->setEnabled(!tool.isEmpty());
    cmdEdit->setEnabled(!tool.isEmpty());
    if (tool.isEmpty()) {
        pathEdit->clear();
        cmdEdit->clear();
        return;
    }
    const QString prefix = toolKind + QStringLiteral(".") + tool + QStringLiteral(".");
    pathEdit->setText(m_git->configGet(prefix + QStringLiteral("path")));
    cmdEdit->setText(m_git->configGet(prefix + QStringLiteral("cmd")));
}

void SettingsDialog::refreshExternalTools()
{
    // The tool selector keys are diff.tool / merge.tool; the per-tool keys
    // live under difftool.* / mergetool.*.
    refreshToolFields(m_diffToolEdit, m_difftoolPathEdit, m_difftoolCmdEdit,
                      QStringLiteral("difftool"));
    refreshToolFields(m_mergeToolEdit, m_mergetoolPathEdit, m_mergetoolCmdEdit,
                      QStringLiteral("mergetool"));
    // git's default for mergetool.keepBackup is true.
    bool found = false;
    const QString keepBackup = m_git->configGet(QStringLiteral("mergetool.keepBackup"), &found);
    m_keepBackupCheck->setChecked(found ? keepBackup.compare(QLatin1String("false"), Qt::CaseInsensitive) != 0
                                        : true);
}

void SettingsDialog::onDiffToolChanged(const QString &text)
{
    const bool hasTool = !text.trimmed().isEmpty();
    m_difftoolPathEdit->setEnabled(hasTool);
    m_difftoolCmdEdit->setEnabled(hasTool);
}

void SettingsDialog::onMergeToolChanged(const QString &text)
{
    const bool hasTool = !text.trimmed().isEmpty();
    m_mergetoolPathEdit->setEnabled(hasTool);
    m_mergetoolCmdEdit->setEnabled(hasTool);
}

void SettingsDialog::saveExternalTools()
{
    struct Field
    {
        QLineEdit *edit;
        QString key;
    };
    QList<Field> fields;

    const QString diffTool = m_diffToolEdit->text().trimmed().toLower();
    const QString mergeTool = m_mergeToolEdit->text().trimmed().toLower();
    fields.append({m_diffToolEdit, QStringLiteral("diff.tool")});
    fields.append({m_mergeToolEdit, QStringLiteral("merge.tool")});
    if (!diffTool.isEmpty()) {
        fields.append({m_difftoolPathEdit, QStringLiteral("difftool.%1.path").arg(diffTool)});
        fields.append({m_difftoolCmdEdit, QStringLiteral("difftool.%1.cmd").arg(diffTool)});
    }
    if (!mergeTool.isEmpty()) {
        fields.append({m_mergetoolPathEdit, QStringLiteral("mergetool.%1.path").arg(mergeTool)});
        fields.append({m_mergetoolCmdEdit, QStringLiteral("mergetool.%1.cmd").arg(mergeTool)});
    }

    QStringList problems;
    for (const Field &field : fields) {
        const QString value = field.edit->text().trimmed();
        const GitService::Result r = value.isEmpty() ? m_git->configUnset(field.key)
                                                     : m_git->configSet(field.key, value);
        if (!r.ok()) {
            problems << QStringLiteral("%1: %2").arg(field.key, r.combinedError());
            continue;
        }
        // Validate with a git config round-trip: reading back must return
        // the value we just wrote (or report it unset).
        if (!value.isEmpty()) {
            const QString readBack = m_git->configGet(field.key);
            if (readBack != value)
                problems << QStringLiteral("%1: read-back returned '%2'").arg(field.key, readBack);
        } else {
            bool found = false;
            m_git->configGet(field.key, &found);
            if (found)
                problems << QStringLiteral("%1: still set after unset").arg(field.key);
        }
    }

    const GitService::Result backup = m_git->configSet(
        QStringLiteral("mergetool.keepBackup"),
        m_keepBackupCheck->isChecked() ? QStringLiteral("true") : QStringLiteral("false"));
    if (!backup.ok())
        problems << backup.combinedError();

    if (!problems.isEmpty()) {
        QMessageBox::critical(this, tr("TortoiseGit"),
                              tr("Could not save the external tool settings:\n%1")
                                  .arg(problems.join(QLatin1Char('\n'))));
        return;
    }
    refreshExternalTools();
    m_statusLabel->setText(tr("External tool settings saved and validated via git config."));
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

    // Language: "" (System default) unsets the key, anything else stores
    // the code; the app applies it on the next start.
    const QString language = m_languageCombo->currentData().toString();
    const GitService::Result languageResult = language.isEmpty()
        ? m_git->configUnset(QLatin1String(AppTranslations::kLanguageConfigKey))
        : m_git->configSet(QLatin1String(AppTranslations::kLanguageConfigKey), language);
    if (!languageResult.ok()) {
        QMessageBox::critical(this, tr("TortoiseGit"),
                              tr("Could not save tortoisegit.language:\n%1")
                                  .arg(languageResult.combinedError()));
        return;
    }

    refresh();
    m_statusLabel->setText(tr("Settings saved. The language is applied after a restart."));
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
