#include "apptranslations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTranslator>

#include "gitservice.h"

#include <QList>

namespace
{
// The installed translators; they live for the whole application run (a
// QTranslator must outlive every widget that was translated through it).
QList<QTranslator *> g_translators = {};

// Section B2 install convention: <data dir>/tortoisegit/translations.
QString translationsDirUnder(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("tortoisegit/translations"));
}

bool isPlausibleLanguageCode(const QString &language)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]+(?:@[A-Za-z0-9_-]+)?$"));
    return pattern.match(language).hasMatch();
}

QString findCatalog(const QString &prefix, const QString &language)
{
    if (language.isEmpty() || !isPlausibleLanguageCode(language))
        return QString();
    const QString fileName = prefix + language + QStringLiteral(".qm");
    const QStringList dirs = AppTranslations::searchDirs();
    for (const QString &dir : dirs) {
        const QString path = QDir(dir).filePath(fileName);
        if (QFileInfo::exists(path))
            return path;
    }
    return QString();
}
} // namespace

const char AppTranslations::kLanguageConfigKey[] = "tortoisegit.language";

QStringList AppTranslations::searchDirs()
{
    QStringList dirs;

    // Per-user data (XDG default: ~/.local/share).
    QString dataHome = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));
    if (dataHome.isEmpty())
        dataHome = QDir::homePath() + QStringLiteral("/.local/share");
    dirs.append(translationsDirUnder(dataHome));

    // System data dirs (XDG default: /usr/local/share:/usr/share).
    const QString dataDirs = QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS"));
    const QStringList entries = (dataDirs.isEmpty()
                                     ? QStringLiteral("/usr/local/share:/usr/share")
                                     : dataDirs)
                                    .split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &entry : entries)
        dirs.append(translationsDirUnder(entry));

    // Relocatable layouts relative to the application binary.
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        dirs.append(QDir(appDir).filePath(QStringLiteral("../share/tortoisegit/translations")));
        dirs.append(QDir(appDir).filePath(QStringLiteral("translations")));
    }

    // Normalize and dedupe, keeping the search order.
    QStringList unique;
    for (const QString &dir : dirs) {
        const QString canonical = QDir::cleanPath(dir);
        if (!canonical.isEmpty() && !unique.contains(canonical))
            unique.append(canonical);
    }
    return unique;
}

QStringList AppTranslations::availableLanguages()
{
    static const QString prefix = QStringLiteral("tortoisegit_");
    QStringList languages;
    const QStringList dirs = searchDirs();
    for (const QString &dir : dirs) {
        const QDir catalogDir(dir);
        if (!catalogDir.exists())
            continue;
        const QStringList files = catalogDir.entryList({prefix + QLatin1String("*.qm")},
                                                       QDir::Files);
        for (const QString &file : files) {
            const QString language = file.mid(prefix.size(),
                                              file.size() - prefix.size() - 3);
            if (!language.isEmpty() && isPlausibleLanguageCode(language)
                && !languages.contains(language))
                languages.append(language);
        }
    }
    languages.sort();
    return languages;
}

QString AppTranslations::catalogPath(const QString &language)
{
    return findCatalog(QStringLiteral("tortoisegit_"), language);
}

QString AppTranslations::qtBaseCatalogPath(const QString &language)
{
    return findCatalog(QStringLiteral("qtbase_"), language);
}

QString AppTranslations::languageFromGit(const GitService &git)
{
    return git.configGet(QLatin1String(kLanguageConfigKey)).trimmed();
}

QString AppTranslations::systemLanguage(const QLocale &locale)
{
    // The locale's languages in priority order (e.g. "pt-BR", "pt"); the
    // catalogs use the gettext-style codes of the upstream Languages/
    // files ("pt_BR"), so both spellings are tried. Script-specific
    // gettext modifiers are also mapped (Latn -> @latin, Cyrl -> @Cyrl).
    // When none has a catalog the untranslated English source is the
    // fallback (empty).
    const QStringList uiLanguages = locale.uiLanguages();
    for (const QString &uiLanguage : uiLanguages) {
        const QStringList parts = uiLanguage.split(QRegularExpression(QStringLiteral("[-_]")),
                                                   Qt::SkipEmptyParts);
        if (parts.isEmpty())
            continue;
        QStringList candidates;
        candidates << QString(uiLanguage).replace(QLatin1Char('-'), QLatin1Char('_'));
        if (parts.contains(QLatin1String("Latn")))
            candidates << parts.first() + QStringLiteral("@latin");
        if (parts.contains(QLatin1String("Cyrl")))
            candidates << parts.first() + QStringLiteral("@Cyrl");
        candidates << parts.first();
        for (const QString &candidate : candidates) {
            if (!candidate.isEmpty() && !catalogPath(candidate).isEmpty())
                return candidate;
        }
    }
    return QString();
}

QString AppTranslations::effectiveLanguage(const GitService &git)
{
    const QString configured = languageFromGit(git);
    if (!configured.isEmpty() && !catalogPath(configured).isEmpty())
        return configured;
    return systemLanguage();
}

bool AppTranslations::installTranslator(const QString &language)
{
    removeTranslators();

    // The application catalog is mandatory (returning without it keeps the
    // untranslated source texts, which is the "System default" behavior).
    const QString path = catalogPath(language);
    if (path.isEmpty())
        return false;

    auto *appTranslator = new QTranslator(QCoreApplication::instance());
    if (!appTranslator->load(path)) {
        delete appTranslator;
        return false;
    }
    QCoreApplication::installTranslator(appTranslator);
    g_translators.append(appTranslator);

    // Qt's own translations (qtbase_<lang>.qm) are copied next to the app
    // catalog when the system ships them — optional per section B2.2.
    const QString qtPath = qtBaseCatalogPath(language);
    if (!qtPath.isEmpty()) {
        auto *qtTranslator = new QTranslator(QCoreApplication::instance());
        if (qtTranslator->load(qtPath)) {
            QCoreApplication::installTranslator(qtTranslator);
            g_translators.append(qtTranslator);
        } else {
            delete qtTranslator;
        }
    }
    return true;
}

void AppTranslations::removeTranslators()
{
    for (QTranslator *translator : g_translators) {
        QCoreApplication::removeTranslator(translator);
        delete translator;
    }
    g_translators.clear();
}

bool AppTranslations::translatorActive()
{
    return !g_translators.isEmpty();
}
