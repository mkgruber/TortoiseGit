#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>

class GitService;

// Bug-ID (bugtraq) integration, the simplified port of upstream's
// ProjectProperties/IBugTraqProvider support (src/TortoiseProc/
// ProjectProperties.{h,cpp}, BugTraqAssociations): the commit dialog
// matches bug IDs in the commit message with a regex and links them to
// the issue tracker.
//
// Configuration lives in git config (like upstream, which reads the same
// keys through the repository properties):
//
//   tortoisegit.bugtraq.url        tracker URL template, %BUGID% placeholder
//   tortoisegit.bugtraq.logregex   single regex; capture group 1 is the bug ID
//                                  (the whole match when there is no group)
//
// Simplification against upstream (documented, Wave C scope): upstream's
// logregex may contain TWO newline-separated regexes (the first matches the
// whole bug-ID expression, the second extracts the ID from that match). Only
// the single-regex form is supported here; the multi-pattern form is out of
// scope. Upstream's provider-specific options (warnifnoissue, number-only
// checkre, message append templates) are likewise not ported.
//
// The class is free of widget code and unit-testable without a display.
class BugTraqConfig
{
public:
    static const char kUrlConfigKey[];      // "tortoisegit.bugtraq.url"
    static const char kLogRegexConfigKey[]; // "tortoisegit.bugtraq.logregex"

    // Reads both config keys (merged repo/global config, like upstream).
    static BugTraqConfig fromGit(const GitService &git);

    // True when the feature is active: url set and logregex compiled.
    bool configured() const;
    bool regexValid() const { return m_regexValid; }
    const QString &url() const { return m_url; }
    const QString &logRegex() const { return m_logRegex; }

    // All bug IDs in the message, in order of first appearance, without
    // duplicates. Empty when unconfigured.
    QStringList findBugIds(const QString &message) const;

    // The tracker URL for one bug ID: every %BUGID% is replaced by the
    // percent-encoded ID (upstream URL-escapes it the same way). A url
    // without %BUGID% is returned unchanged.
    QString resolvedUrl(const QString &bugId) const;

private:
    QString m_url;
    QString m_logRegex;
    bool m_regexValid = false;
    QRegularExpression m_regex;
};
