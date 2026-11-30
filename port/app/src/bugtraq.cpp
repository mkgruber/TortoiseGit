#include "bugtraq.h"

#include <QUrl>

#include "gitservice.h"

const char BugTraqConfig::kUrlConfigKey[] = "tortoisegit.bugtraq.url";
const char BugTraqConfig::kLogRegexConfigKey[] = "tortoisegit.bugtraq.logregex";

BugTraqConfig BugTraqConfig::fromGit(const GitService &git)
{
    BugTraqConfig config;
    config.m_url = git.configGet(QLatin1String(kUrlConfigKey));
    config.m_logRegex = git.configGet(QLatin1String(kLogRegexConfigKey));
    if (!config.m_logRegex.isEmpty()) {
        config.m_regex = QRegularExpression(config.m_logRegex);
        config.m_regexValid = config.m_regex.isValid();
    }
    return config;
}

bool BugTraqConfig::configured() const
{
    // Both keys are needed: the regex finds the IDs, the url turns them into
    // links. An invalid regex would silently match nothing, so it disables
    // the feature instead of hiding a typo from the user.
    return !m_url.isEmpty() && m_regexValid;
}

QStringList BugTraqConfig::findBugIds(const QString &message) const
{
    QStringList ids;
    if (!configured() || message.isEmpty())
        return ids;
    QRegularExpressionMatchIterator it = m_regex.globalMatch(message);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        // First capture group = the ID (the bugtraq convention); fall back
        // to the whole match when the pattern has no group. A group that
        // did not participate in this match yields an empty capture — then
        // the whole match is used as well.
        QString id = match.captured(1);
        if (id.isEmpty())
            id = match.captured(0);
        if (!id.trimmed().isEmpty() && !ids.contains(id))
            ids.append(id);
    }
    return ids;
}

QString BugTraqConfig::resolvedUrl(const QString &bugId) const
{
    if (m_url.isEmpty())
        return QString();
    // Percent-encode like upstream's UrlEscape(… URL_ESCAPE_AS_UTF8):
    // IDs may contain anything, URLs must not.
    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(bugId));
    return QString(m_url).replace(QLatin1String("%BUGID%"), encoded);
}
