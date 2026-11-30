// MergeRunner implementation — see mergerunner.h.

#include "mergerunner.h"

#include <QProcess>

namespace merge {

namespace {

bool lineCollidesWithMarkers(const QString &line, int markerSize)
{
    QString text = line;
    if (text.endsWith(QLatin1Char('\r')))
        text.chop(1);
    if (text.isEmpty())
        return false;
    const QChar first = text.at(0);
    if (first != QLatin1Char('<') && first != QLatin1Char('>')
        && first != QLatin1Char('=') && first != QLatin1Char('|')) {
        return false;
    }
    int run = 0;
    while (run < text.size() && text.at(run) == first)
        ++run;
    return run >= markerSize;
}

} // namespace

int MergeRunner::chooseMarkerSize(const QVector<QStringList> &inputLineSets)
{
    static const int kCandidateSizes[] = {7, 14, 28, 56};
    for (int size : kCandidateSizes) {
        bool collides = false;
        for (const QStringList &lines : inputLineSets) {
            for (const QString &line : lines) {
                if (lineCollidesWithMarkers(line, size)) {
                    collides = true;
                    break;
                }
            }
            if (collides)
                break;
        }
        if (!collides)
            return size;
    }
    return 0;
}

MergeRunResult MergeRunner::run(const QString &minePath, const QString &basePath,
                               const QString &theirsPath, int markerSize,
                               const QString &mineLabel, const QString &baseLabel,
                               const QString &theirsLabel)
{
    MergeRunResult result;
    if (markerSize < 1) {
        result.error = QStringLiteral("invalid conflict marker size %1").arg(markerSize);
        return result;
    }

    QStringList arguments;
    arguments << QStringLiteral("merge-file") << QStringLiteral("-p")
              << QStringLiteral("--diff3")
              << QStringLiteral("--marker-size=%1").arg(markerSize);
    arguments << QStringLiteral("-L") << mineLabel << QStringLiteral("-L") << baseLabel
             << QStringLiteral("-L") << theirsLabel;
    arguments << minePath << basePath << theirsPath;

    QProcess process;
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForStarted(10000)) {
        result.error = QStringLiteral(
            "git was not found on PATH (tortoisemerge uses git as its merge engine)");
        return result;
    }
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(5000);
        result.error = QStringLiteral("git merge-file did not finish (timeout)");
        return result;
    }
    if (process.exitStatus() != QProcess::NormalExit) {
        result.error = QStringLiteral("git merge-file crashed");
        return result;
    }
    result.rawOutput = process.readAllStandardOutput();
    const int exitCode = process.exitCode();
    if (exitCode < 0 || exitCode > 127) {
        const QString stderrText =
            QString::fromUtf8(process.readAllStandardError()).trimmed();
        result.error = QStringLiteral("git merge-file failed (exit %1)%2")
                           .arg(exitCode)
                           .arg(stderrText.isEmpty()
                                    ? QString()
                                    : QStringLiteral(": ") + stderrText);
        return result;
    }
    result.conflictCount = exitCode;
    result.ok = true;
    return result;
}

} // namespace merge
