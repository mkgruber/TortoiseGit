#pragma once

#include <QString>
#include <QStringList>

class GitService;

// AppTranslations wires the artifacts of the port/translations pipeline
// (Wave B) into the application (Wave C): it installs the Qt translators
// at startup and enumerates the available catalogs for the Settings
// "Language" picker.
//
// Catalog load locations follow the pipeline's artifact contract
// (port/translations/README.md, section B2):
//   - $XDG_DATA_HOME/tortoisegit/translations/       (per-user installs)
//   - $XDG_DATA_DIRS/tortoisegit/translations/       (one entry per data
//     dir; the default /usr/local/share:/usr/share is where
//     `cmake --install --prefix /usr|/usr/local` puts the artifacts)
//   - <appdir>/../share/tortoisegit/translations/    (relocatable prefix
//     layout next to the binary) and <appdir>/translations/ (flat layout)
// Catalog names per language <lang>: tortoisegit_<lang>.qm (application
// strings) and qtbase_<lang>.qm (Qt's own strings, optional).
//
// The chosen language persists in git config `tortoisegit.language`
// (merged repo/global config — repo-local overrides global, like every
// other Settings value) and is applied on the next start; an unset value
// means "System default" (QLocale, with the untranslated English source
// as fallback).
//
// Widget-free and unit-testable without a display.
class AppTranslations
{
public:
    // The git config key persisting the language choice.
    static const char kLanguageConfigKey[];

    // ---- catalog discovery
    // All candidate translation directories, in search order, deduplicated.
    static QStringList searchDirs();
    // The language codes (from tortoisegit_<lang>.qm) available in any of
    // the search dirs, sorted and unique.
    static QStringList availableLanguages();
    // Absolute path of tortoisegit_<lang>.qm / qtbase_<lang>.qm in the
    // first search dir that has it; empty when the catalog does not exist.
    // A language must match [A-Za-z0-9_-]+ (it becomes part of a path).
    static QString catalogPath(const QString &language);
    static QString qtBaseCatalogPath(const QString &language);

    // ---- language resolution
    // The configured language from git config (may be empty = unset).
    static QString languageFromGit(const GitService &git);
    // The system locale's first language that has an available catalog,
    // with the plain English source as fallback (empty result).
    static QString systemLanguage();
    // The language to install: the configured one when its catalog exists,
    // otherwise the system language.
    static QString effectiveLanguage(const GitService &git);

    // ---- translator management
    // Installs the translators for language on the application and returns
    // true when the application catalog loaded. Qt's own qtbase catalog is
    // loaded alongside when present (its absence is not an error, section
    // B2.2). Translators installed by a previous call are removed first;
    // removeTranslators() also serves the tests.
    static bool installTranslator(const QString &language);
    static void removeTranslators();
    static bool translatorActive();
};
