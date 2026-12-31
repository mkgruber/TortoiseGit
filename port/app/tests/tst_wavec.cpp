#include <QtTest>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QWidget>

#include "apptranslations.h"
#include "bugtraq.h"
#include "gitservice.h"
#include "hookscatalog.h"
#include "dialogs/CommitDialog.h"
#include "dialogs/SettingsDialog.h"

// Wave-C suite (offscreen): the bug-ID (bugtraq) integration, the language
// picker / translator wiring against the section-B2 catalog locations, and
// the Settings hooks tab. Pure logic is covered directly; the dialog
// features are driven through their widgets like the other dialog suites.
class tst_WaveC : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // ---- bug-ID (bugtraq) integration
    void bugtraqParsingMatrix();
    void bugtraqConfigResolution();
    void commitDialogBugtraqRow();
    void commitDialogBugtraqHidden();

    // ---- language picker / translator wiring
    void translationsSearchDirsAndListing();
    void translationsInstallAndTranslate();
    void languageConfigRoundTrip();
    void settingsLanguageCombo();

    // ---- hooks (Settings tab + widget-free catalog)
    void hooksCatalogEnumeration();
    void hooksCatalogMissingDir();
    void hooksCoreHooksPathOverride();
    void hooksOpenInSystemEditorError();
    void settingsHooksTab();

private:
    QString makeRepoWithCommit();
    void requireRepo(const QString &dir);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &path, const QString &content);
    static bool writeFileExecutable(const QString &path, const QString &content);
    static QString readFile(const QString &path);
    // Copies the committed fixture catalog into <dir>/tortoisegit/translations
    // as tortoisegit_<lang>.qm (the section-B2 install layout) and returns
    // the data dir to use as XDG_DATA_HOME.
    QString installFixtureCatalog(const QString &dataHome, const QString &language);
    void setXdgEnv(const QString &dataHome, const QString &dataDirs);
    void restoreXdgEnv();

    std::unique_ptr<QTemporaryDir> m_temp;
    QByteArray m_savedDataHome;
    QByteArray m_savedDataDirs;
};

void tst_WaveC::initTestCase()
{
    // Keep QStandardPaths-backed state (the commit-message history) out of
    // the real user configuration directory.
    QStandardPaths::setTestModeEnabled(true);
}

void tst_WaveC::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
    m_savedDataHome = qgetenv("XDG_DATA_HOME");
    m_savedDataDirs = qgetenv("XDG_DATA_DIRS");
}

void tst_WaveC::cleanup()
{
    restoreXdgEnv();
    AppTranslations::removeTranslators();
    m_temp.reset();
}

bool tst_WaveC::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_WaveC::writeFile(const QString &path, const QString &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    file.close();
    return true;
}

bool tst_WaveC::writeFileExecutable(const QString &path, const QString &content)
{
    if (!writeFile(path, content))
        return false;
    // 0755: the executable bit is what makes a hook run for git.
    QFile file(path);
    return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                               | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                               | QFileDevice::ExeGroup | QFileDevice::ReadOther
                               | QFileDevice::ExeOther);
}

QString tst_WaveC::readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray content = file.readAll();
    file.close();
    return QString::fromUtf8(content);
}

QString tst_WaveC::makeRepoWithCommit()
{
    const QString dir = m_temp->filePath(QStringLiteral("repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@example.com")}))
        return QString();
    if (!writeFile(QDir(dir).filePath(QStringLiteral("file.txt")), QStringLiteral("initial\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Initial commit")}))
        return QString();
    return dir;
}

void tst_WaveC::requireRepo(const QString &dir)
{
    QVERIFY2(!dir.isEmpty(), "fixture repository could not be created");
}

QString tst_WaveC::installFixtureCatalog(const QString &dataHome, const QString &language)
{
    const QString catalogDir = QDir(dataHome).filePath(QStringLiteral("tortoisegit/translations"));
    if (!QDir().mkpath(catalogDir))
        return QString();
    const QString source = QStringLiteral(TORTOISEGIT_WAVEC_FIXTURE_QM);
    if (!QFile::copy(source, QDir(catalogDir).filePath(
                          QStringLiteral("tortoisegit_%1.qm").arg(language))))
        return QString();
    return dataHome;
}

void tst_WaveC::setXdgEnv(const QString &dataHome, const QString &dataDirs)
{
    qputenv("XDG_DATA_HOME", dataHome.toLocal8Bit());
    qputenv("XDG_DATA_DIRS", dataDirs.toLocal8Bit());
}

void tst_WaveC::restoreXdgEnv()
{
    if (m_savedDataHome.isNull())
        qunsetenv("XDG_DATA_HOME");
    else
        qputenv("XDG_DATA_HOME", m_savedDataHome);
    if (m_savedDataDirs.isNull())
        qunsetenv("XDG_DATA_DIRS");
    else
        qputenv("XDG_DATA_DIRS", m_savedDataDirs);
}

// ---- bug-ID (bugtraq) integration -------------------------------------------

void tst_WaveC::bugtraqParsingMatrix()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                           QStringLiteral("https://bugs.example.com/%BUGID%")).ok());

    // regex with a capture group: group 1 is the ID
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("#(\\d+)")).ok());
    BugTraqConfig config = BugTraqConfig::fromGit(git);
    QVERIFY(config.configured());
    QCOMPARE(config.findBugIds(QStringLiteral("fixes #12 and #34, again #12")),
             QStringList({QStringLiteral("12"), QStringLiteral("34")}));

    // no capture group: the whole match is the ID
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("\\d+")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.findBugIds(QStringLiteral("see 12 and 34")),
             QStringList({QStringLiteral("12"), QStringLiteral("34")}));

    // a group that does not participate in the match falls back to the
    // whole match (it must not yield an empty ID); forms the regex does
    // not cover are simply not IDs (matching is case-sensitive)
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("(?:issue|bug) ?#?(\\d+)")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.findBugIds(QStringLiteral("issue 12, bug#34, ISSUE-56")),
             QStringList({QStringLiteral("12"), QStringLiteral("34")}));

    // anchors and multiline subjects; matching is case-sensitive by default
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("(?m)^\\[(\\d+)\\]")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.findBugIds(QStringLiteral("subject\n[42]\nbody")),
             QStringList({QStringLiteral("42")}));
    QVERIFY(config.findBugIds(QStringLiteral("mid [99] line")).isEmpty());

    // order of first appearance wins over the numeric order, IDs unique
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("\\d+")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.findBugIds(QStringLiteral("2 then 1 then 2")),
             QStringList({QStringLiteral("2"), QStringLiteral("1")}));
    QVERIFY(config.findBugIds(QString()).isEmpty());

    // URL resolution: %BUGID% is percent-encoded, every occurrence replaced
    QCOMPARE(config.resolvedUrl(QStringLiteral("12")),
             QStringLiteral("https://bugs.example.com/12"));
    QCOMPARE(config.resolvedUrl(QStringLiteral("a b")),
             QStringLiteral("https://bugs.example.com/a%20b"));
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                          QStringLiteral("https://x/%BUGID%/%BUGID%")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.resolvedUrl(QStringLiteral("7")),
             QStringLiteral("https://x/7/7"));
    // a url without the placeholder stays constant (documented)
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                          QStringLiteral("https://x/issues")).ok());
    config = BugTraqConfig::fromGit(git);
    QCOMPARE(config.resolvedUrl(QStringLiteral("7")), QStringLiteral("https://x/issues"));
}

void tst_WaveC::bugtraqConfigResolution()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    // no configuration at all -> the feature is off
    QVERIFY(!BugTraqConfig::fromGit(git).configured());

    // url alone is not enough
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                          QStringLiteral("https://bugs.example.com/%BUGID%")).ok());
    QVERIFY(!BugTraqConfig::fromGit(git).configured());

    // an invalid regex disables the feature instead of matching garbage
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("(unclosed")).ok());
    const BugTraqConfig broken = BugTraqConfig::fromGit(git);
    QVERIFY(!broken.configured());
    QVERIFY(!broken.regexValid());
    QVERIFY(broken.findBugIds(QStringLiteral("#12")).isEmpty());

    // a valid pair activates it
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("#(\\d+)")).ok());
    const BugTraqConfig active = BugTraqConfig::fromGit(git);
    QVERIFY(active.configured());
    QVERIFY(active.regexValid());
    QCOMPARE(active.url(), QStringLiteral("https://bugs.example.com/%BUGID%"));
    QCOMPARE(active.logRegex(), QStringLiteral("#(\\d+)"));

    // regex alone (no url) is not enough either
    QVERIFY(git.configUnset(QStringLiteral("tortoisegit.bugtraq.url")).ok());
    QVERIFY(!BugTraqConfig::fromGit(git).configured());
}

void tst_WaveC::commitDialogBugtraqRow()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                          QStringLiteral("https://bugs.example.com/issues/%BUGID%")).ok());
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("#(\\d+)")).ok());

    CommitDialog dialog(&git);
    auto *bugtraqBox = dialog.findChild<QWidget *>(QStringLiteral("bugtraqBox"));
    QVERIFY(bugtraqBox);
    QVERIFY(!bugtraqBox->isHidden());

    auto *messageEdit = dialog.findChild<QPlainTextEdit *>(QStringLiteral("messageEdit"));
    QVERIFY(messageEdit);
    auto *bugIdLabel = dialog.findChild<QLabel *>(QStringLiteral("bugIdLabel"));
    QVERIFY(bugIdLabel);
    auto *bugUrlLabel = dialog.findChild<QLabel *>(QStringLiteral("bugUrlLabel"));
    QVERIFY(bugUrlLabel);

    // live match: typing updates the links and the URL preview immediately
    messageEdit->setPlainText(QStringLiteral("Fixes #101 and #202"));
    QVERIFY(bugIdLabel->text().contains(
        QStringLiteral("href=\"https://bugs.example.com/issues/101\"")));
    QVERIFY(bugIdLabel->text().contains(
        QStringLiteral("href=\"https://bugs.example.com/issues/202\"")));
    QCOMPARE(bugUrlLabel->text(), QStringLiteral("https://bugs.example.com/issues/101"));

    // the same ID twice is linked once
    messageEdit->setPlainText(QStringLiteral("#5 and #5"));
    QCOMPARE(bugIdLabel->text().count(QStringLiteral("issues/5\"")), 1);

    // no ID in the message: em-dash plus the url template as the preview
    messageEdit->setPlainText(QStringLiteral("no ids here"));
    QVERIFY(bugIdLabel->text().contains(QStringLiteral("&mdash;")));
    QCOMPARE(bugUrlLabel->text(), QStringLiteral("https://bugs.example.com/issues/%BUGID%"));

    // the insert helper appends the ID and the live match picks it up
    dialog.appendBugId(QStringLiteral(" #777 "));
    QCOMPARE(messageEdit->toPlainText(), QStringLiteral("no ids here\n#777"));
    QVERIFY(bugIdLabel->text().contains(
        QStringLiteral("href=\"https://bugs.example.com/issues/777\"")));
}

void tst_WaveC::commitDialogBugtraqHidden()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    // no bugtraq configuration -> the whole row is hidden
    CommitDialog dialog(&git);
    auto *bugtraqBox = dialog.findChild<QWidget *>(QStringLiteral("bugtraqBox"));
    QVERIFY(bugtraqBox);
    QVERIFY(bugtraqBox->isHidden());

    // an invalid regex hides the feature as well (no silent mis-matching)
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.url"),
                          QStringLiteral("https://bugs.example.com/%BUGID%")).ok());
    QVERIFY(git.configSet(QStringLiteral("tortoisegit.bugtraq.logregex"),
                          QStringLiteral("(oops")).ok());
    CommitDialog broken(&git);
    QVERIFY(broken.findChild<QWidget *>(QStringLiteral("bugtraqBox"))->isHidden());
}

// ---- language picker / translator wiring -------------------------------------

void tst_WaveC::translationsSearchDirsAndListing()
{
    const QString dataHome = QDir(m_temp->filePath(QStringLiteral("xdg-home"))).absolutePath();
    const QString other = QDir(m_temp->filePath(QStringLiteral("xdg-dirs/share2"))).absolutePath();
    QVERIFY(QDir().mkpath(other));
    QVERIFY(!installFixtureCatalog(dataHome, QStringLiteral("tq")).isEmpty());

    // a second catalog in an XDG_DATA_DIRS entry (plus noise that must be
    // ignored: qtbase copies, unrelated files, a nameless catalog)
    const QString otherDir = QDir(other).filePath(QStringLiteral("tortoisegit/translations"));
    QVERIFY(QDir().mkpath(otherDir));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("tortoisegit_zz.qm")), QStringLiteral("x")));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("qtbase_zz.qm")), QStringLiteral("x")));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("tortoisegit_sr@Cyrl.qm")), QStringLiteral("x")));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("tortoisegit_sr@latin.qm")), QStringLiteral("x")));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("tortoisegit_.qm")), QStringLiteral("x")));
    QVERIFY(writeFile(QDir(otherDir).filePath(QStringLiteral("readme.txt")), QStringLiteral("x")));

    setXdgEnv(dataHome, other);

    // the section-B2 convention: <data dir>/tortoisegit/translations
    const QStringList dirs = AppTranslations::searchDirs();
    QVERIFY(dirs.contains(QDir(dataHome).filePath(QStringLiteral("tortoisegit/translations"))));
    QVERIFY(dirs.contains(QDir(other).filePath(QStringLiteral("tortoisegit/translations"))));
    // XDG defaults are still searched when the vars are unset
    qunsetenv("XDG_DATA_DIRS");
    QVERIFY(AppTranslations::searchDirs().contains(
        QStringLiteral("/usr/local/share/tortoisegit/translations")));
    QVERIFY(AppTranslations::searchDirs().contains(
        QStringLiteral("/usr/share/tortoisegit/translations")));
    setXdgEnv(dataHome, other);

    // catalog listing: sorted, unique, noise ignored
    QCOMPARE(AppTranslations::availableLanguages(),
             QStringList({QStringLiteral("sr@Cyrl"), QStringLiteral("sr@latin"),
                          QStringLiteral("tq"), QStringLiteral("zz")}));
    QCOMPARE(AppTranslations::systemLanguage(QLocale(QStringLiteral("sr_Latn_RS"))),
             QStringLiteral("sr@latin"));
    QCOMPARE(AppTranslations::systemLanguage(QLocale(QStringLiteral("sr_Cyrl_RS"))),
             QStringLiteral("sr@Cyrl"));
    // the first search dir wins for the same language
    QVERIFY(writeFile(QDir(QDir(dataHome).filePath(
        QStringLiteral("tortoisegit/translations"))).filePath(QStringLiteral("tortoisegit_zz.qm")),
        QStringLiteral("home wins")));
    QCOMPARE(AppTranslations::catalogPath(QStringLiteral("zz")),
             QDir(dataHome).filePath(QStringLiteral("tortoisegit/translations/tortoisegit_zz.qm")));
    // language codes are validated before they become part of a path
    QVERIFY(!AppTranslations::catalogPath(QStringLiteral("sr@Cyrl")).isEmpty());
    QVERIFY(!AppTranslations::catalogPath(QStringLiteral("sr@latin")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QStringLiteral("../evil")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QStringLiteral("sr@")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QStringLiteral("@latin")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QStringLiteral("sr@@latin")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QStringLiteral("sr@../evil")).isEmpty());
    QVERIFY(AppTranslations::catalogPath(QString()).isEmpty());
}

void tst_WaveC::translationsInstallAndTranslate()
{
    const QString dataHome = QDir(m_temp->filePath(QStringLiteral("xdg-home"))).absolutePath();
    QVERIFY(!installFixtureCatalog(dataHome, QStringLiteral("tq")).isEmpty());
    setXdgEnv(dataHome, QDir(m_temp->filePath(QStringLiteral("xdg-dirs"))).absolutePath());

    // no catalog -> nothing installs (the untranslated source is used)
    QVERIFY(!AppTranslations::translatorActive());
    QVERIFY(!AppTranslations::installTranslator(QStringLiteral("de")));
    QVERIFY(!AppTranslations::translatorActive());

    // the fixture catalog installs and actually translates
    QVERIFY(AppTranslations::installTranslator(QStringLiteral("tq")));
    QVERIFY(AppTranslations::translatorActive());
    QCOMPARE(QCoreApplication::translate("WaveCFixture", "Bug ID"),
             QStringLiteral("Bug-ID (fixture)"));

    // removing the translators restores the source text
    AppTranslations::removeTranslators();
    QVERIFY(!AppTranslations::translatorActive());
    QCOMPARE(QCoreApplication::translate("WaveCFixture", "Bug ID"),
             QStringLiteral("Bug ID"));

    // an unreadable qtbase copy next to the app catalog is optional
    const QString catalogDir = QDir(dataHome).filePath(QStringLiteral("tortoisegit/translations"));
    QVERIFY(writeFile(QDir(catalogDir).filePath(QStringLiteral("qtbase_tq.qm")),
                      QStringLiteral("not a qm file")));
    QVERIFY(AppTranslations::installTranslator(QStringLiteral("tq")));
    QVERIFY(AppTranslations::translatorActive());
    QCOMPARE(QCoreApplication::translate("WaveCFixture", "Bug ID"),
             QStringLiteral("Bug-ID (fixture)"));
    QCOMPARE(AppTranslations::qtBaseCatalogPath(QStringLiteral("tq")),
             QDir(catalogDir).filePath(QStringLiteral("qtbase_tq.qm")));
    AppTranslations::removeTranslators();
}

void tst_WaveC::languageConfigRoundTrip()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString dataHome = QDir(m_temp->filePath(QStringLiteral("xdg-home"))).absolutePath();
    QVERIFY(!installFixtureCatalog(dataHome, QStringLiteral("tq")).isEmpty());
    setXdgEnv(dataHome, QDir(m_temp->filePath(QStringLiteral("xdg-dirs"))).absolutePath());

    // unset -> System default (= system locale, empty when no catalog)
    QCOMPARE(AppTranslations::languageFromGit(git), QString());
    QCOMPARE(AppTranslations::effectiveLanguage(git), AppTranslations::systemLanguage());

    // the configured value round-trips through git config and wins when its
    // catalog exists
    QVERIFY(git.configSet(QLatin1String(AppTranslations::kLanguageConfigKey),
                          QStringLiteral("tq")).ok());
    QCOMPARE(AppTranslations::languageFromGit(git), QStringLiteral("tq"));
    QCOMPARE(AppTranslations::effectiveLanguage(git), QStringLiteral("tq"));

    // a configured language without a catalog falls back to the system one
    QVERIFY(git.configSet(QLatin1String(AppTranslations::kLanguageConfigKey),
                          QStringLiteral("xx")).ok());
    QCOMPARE(AppTranslations::languageFromGit(git), QStringLiteral("xx"));
    QCOMPARE(AppTranslations::effectiveLanguage(git), AppTranslations::systemLanguage());

    // unsetting returns to the system default
    QVERIFY(git.configUnset(QLatin1String(AppTranslations::kLanguageConfigKey)).ok());
    bool found = true;
    git.configGet(QLatin1String(AppTranslations::kLanguageConfigKey), &found);
    QVERIFY(!found);
    QCOMPARE(AppTranslations::languageFromGit(git), QString());
}

void tst_WaveC::settingsLanguageCombo()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString dataHome = QDir(m_temp->filePath(QStringLiteral("xdg-home"))).absolutePath();
    QVERIFY(!installFixtureCatalog(dataHome, QStringLiteral("tq")).isEmpty());
    setXdgEnv(dataHome, QDir(m_temp->filePath(QStringLiteral("xdg-dirs"))).absolutePath());
    QVERIFY(git.configSet(QLatin1String(AppTranslations::kLanguageConfigKey),
                          QStringLiteral("tq")).ok());

    SettingsDialog dialog(&git);
    auto *languageCombo = dialog.findChild<QComboBox *>(QStringLiteral("languageCombo"));
    QVERIFY(languageCombo);
    // "System default" first, then the installed catalogs
    QCOMPARE(languageCombo->itemData(0).toString(), QString());
    QCOMPARE(languageCombo->itemText(0), QStringLiteral("System default"));
    QVERIFY(languageCombo->findData(QStringLiteral("tq")) > 0);

    // the configured value is preselected
    QCOMPARE(languageCombo->currentData().toString(), QStringLiteral("tq"));

    // saving persists the combo selection into git config (round-trip) and
    // "System default" unsets the key
    languageCombo->setCurrentIndex(languageCombo->findData(QStringLiteral("tq")));
    dialog.findChild<QPushButton *>(QStringLiteral("saveGeneralButton"))->click();
    bool found = false;
    QCOMPARE(git.configGet(QLatin1String(AppTranslations::kLanguageConfigKey), &found),
             QStringLiteral("tq"));
    QVERIFY(found);

    languageCombo->setCurrentIndex(0);
    dialog.findChild<QPushButton *>(QStringLiteral("saveGeneralButton"))->click();
    git.configGet(QLatin1String(AppTranslations::kLanguageConfigKey), &found);
    QVERIFY(!found);
    QCOMPARE(languageCombo->currentData().toString(), QString());

    // the restart hint is shown next to the picker
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("languageHint")));
}

// ---- hooks (Settings tab + widget-free catalog) -------------------------------

void tst_WaveC::hooksCatalogEnumeration()
{
    const QString hooksDir = QDir(m_temp->filePath(QStringLiteral("hooks"))).absolutePath();
    QVERIFY(QDir().mkpath(hooksDir));
    QVERIFY(QDir(hooksDir).mkpath(QStringLiteral("subdir")));        // dirs are skipped
    QVERIFY(writeFileExecutable(QDir(hooksDir).filePath(QStringLiteral("pre-commit")),
                                QStringLiteral("#!/bin/sh\necho run\n")));
    QVERIFY(writeFile(QDir(hooksDir).filePath(QStringLiteral("pre-commit.sample")),
                      QStringLiteral("# git template\n")));
    QVERIFY(writeFile(QDir(hooksDir).filePath(QStringLiteral("pre-push")),
                      QStringLiteral("#!/bin/sh\n")));

    const QList<HookInfo> hooks = HooksCatalog::enumerate(hooksDir);
    QCOMPARE(hooks.size(), 3);
    // sorted by name
    QCOMPARE(hooks.at(0).name, QStringLiteral("pre-commit"));
    QVERIFY(!hooks.at(0).isSample);
    QVERIFY(hooks.at(0).executable);
    QVERIFY(hooks.at(0).active());
    QCOMPARE(hooks.at(1).name, QStringLiteral("pre-commit.sample"));
    QVERIFY(hooks.at(1).isSample);
    QVERIFY(!hooks.at(1).active());
    QCOMPARE(hooks.at(2).name, QStringLiteral("pre-push"));
    QVERIFY(!hooks.at(2).isSample);
    QVERIFY(!hooks.at(2).executable);
    QVERIFY(!hooks.at(2).active());
    // the content is readable for the dialog's view
    QCOMPARE(HooksCatalog::readContent(hooks.at(0).path), QStringLiteral("#!/bin/sh\necho run\n"));

    QVERIFY(HooksCatalog::dirExists(hooksDir));
}

void tst_WaveC::hooksCatalogMissingDir()
{
    const QString missing = QDir(m_temp->filePath(QStringLiteral("no-such-dir"))).absolutePath();
    QVERIFY(!HooksCatalog::dirExists(missing));
    QVERIFY(HooksCatalog::enumerate(missing).isEmpty());
    // an empty hooks dir exists but has no scripts
    const QString empty = QDir(m_temp->filePath(QStringLiteral("empty-hooks"))).absolutePath();
    QVERIFY(QDir().mkpath(empty));
    QVERIFY(HooksCatalog::dirExists(empty));
    QVERIFY(HooksCatalog::enumerate(empty).isEmpty());
}

void tst_WaveC::hooksCoreHooksPathOverride()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    // default: <git-dir>/hooks (git init ships the *.sample templates)
    const QString defaultDir = git.hooksDir();
    QVERIFY(defaultDir.endsWith(QStringLiteral("/hooks")));
    QVERIFY(HooksCatalog::dirExists(defaultDir));

    // absolute core.hooksPath wins
    const QString custom = QDir(m_temp->filePath(QStringLiteral("custom-hooks"))).absolutePath();
    QVERIFY(QDir().mkpath(custom));
    QVERIFY(git.configSet(QStringLiteral("core.hooksPath"), custom).ok());
    QCOMPARE(git.hooksDir(), custom);

    // a relative core.hooksPath resolves against the work tree
    QVERIFY(QDir().mkpath(QDir(dir).filePath(QStringLiteral("my-hooks"))));
    QVERIFY(git.configSet(QStringLiteral("core.hooksPath"), QStringLiteral("my-hooks")).ok());
    QCOMPARE(git.hooksDir(), QDir(dir).filePath(QStringLiteral("my-hooks")));
}

void tst_WaveC::hooksOpenInSystemEditorError()
{
    // The success path launches the user's editor (xdg-open) and cannot be
    // asserted hermetically; the guarded error path can.
    QString error;
    QVERIFY(!HooksCatalog::openInSystemEditor(
        QDir(m_temp->filePath(QStringLiteral("no-such-hook"))).absolutePath(), &error));
    QVERIFY(error.contains(QStringLiteral("does not exist")));
    // a directory is not a hook file either
    const QString dir = QDir(m_temp->filePath(QStringLiteral("a-dir"))).absolutePath();
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(!HooksCatalog::openInSystemEditor(dir, &error));
}

void tst_WaveC::settingsHooksTab()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    // A deterministic hooks dir (git init ships system-dependent samples):
    // an active hook, a git sample and a non-executable script.
    const QString hooksDir = QDir(dir).filePath(QStringLiteral(".git/hooks"));
    QDir hooksDirHelper(hooksDir);
    for (const QFileInfo &entry : hooksDirHelper.entryInfoList(QDir::Files))
        QFile::remove(entry.absoluteFilePath());
    QVERIFY(writeFileExecutable(QDir(hooksDir).filePath(QStringLiteral("pre-commit")),
                                QStringLiteral("#!/bin/sh\necho active\n")));
    QVERIFY(writeFile(QDir(hooksDir).filePath(QStringLiteral("pre-commit.sample")),
                      QStringLiteral("# git template\n")));
    QVERIFY(writeFile(QDir(hooksDir).filePath(QStringLiteral("not-exec.sh")),
                      QStringLiteral("#!/bin/sh\n")));

    SettingsDialog dialog(&git);
    auto *hooksTable = dialog.findChild<QTableWidget *>(QStringLiteral("hooksTable"));
    QVERIFY(hooksTable);
    auto *hooksView = dialog.findChild<QPlainTextEdit *>(QStringLiteral("hooksView"));
    QVERIFY(hooksView);
    auto *openHookButton = dialog.findChild<QPushButton *>(QStringLiteral("openHookButton"));
    QVERIFY(openHookButton);
    auto *hooksStatusLabel = dialog.findChild<QLabel *>(QStringLiteral("hooksStatusLabel"));
    QVERIFY(hooksStatusLabel);

    // sorted by name: not-exec.sh, pre-commit, pre-commit.sample
    QCOMPARE(hooksTable->rowCount(), 3);
    QCOMPARE(hooksTable->item(0, 0)->text(), QStringLiteral("not-exec.sh"));
    QCOMPARE(hooksTable->item(0, 1)->text(), QStringLiteral("Not executable (inactive)"));
    QCOMPARE(hooksTable->item(1, 0)->text(), QStringLiteral("pre-commit"));
    QCOMPARE(hooksTable->item(1, 1)->text(), QStringLiteral("Active"));
    QCOMPARE(hooksTable->item(2, 0)->text(), QStringLiteral("pre-commit.sample"));
    QCOMPARE(hooksTable->item(2, 1)->text(), QStringLiteral("Sample (inactive)"));

    // the first row is preselected and its content is in the view
    QVERIFY(openHookButton->isEnabled());
    QCOMPARE(hooksView->toPlainText(), QStringLiteral("#!/bin/sh\n"));

    // selecting another hook updates the read-only view
    hooksTable->selectRow(2);
    QCOMPARE(hooksView->toPlainText(), QStringLiteral("# git template\n"));

    // the status line names the hooks directory
    QVERIFY(hooksStatusLabel->text().contains(hooksDir));

    // a missing hooks directory is marked as such and disables the button
    QVERIFY(hooksDirHelper.removeRecursively());
    dialog.refresh();
    QCOMPARE(hooksTable->rowCount(), 0);
    QCOMPARE(hooksView->toPlainText(), QString());
    QVERIFY(!openHookButton->isEnabled());
    QVERIFY(hooksStatusLabel->text().contains(QStringLiteral("does not exist")));
}

QTEST_MAIN(tst_WaveC)
#include "tst_wavec.moc"
