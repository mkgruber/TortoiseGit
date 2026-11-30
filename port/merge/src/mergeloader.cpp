// MergeLoader implementation — see mergeloader.h.

#include "mergeloader.h"

#include <QFileInfo>
#include <QTemporaryFile>

#include "mergeio.h"
#include "mergerunner.h"

namespace merge {

namespace {

QString binaryRefusal(const QString &path)
{
    return QStringLiteral("cannot merge binary file: '%1'").arg(path);
}

} // namespace

bool MergeLoader::load(const QString &minePath, const QString &basePath,
                       const QString &theirsPath, const QString &mergedPath,
                       bool twoWay, MergeSession *session, QString *error)
{
    *session = MergeSession();
    session->minePath = minePath;
    session->theirsPath = theirsPath;
    session->mergedPath = mergedPath;
    session->twoWay = twoWay;

    FileContent mine = readFile(minePath);
    if (!mine.error.isEmpty()) {
        *error = mine.error;
        return false;
    }
    FileContent theirs = readFile(theirsPath);
    if (!theirs.error.isEmpty()) {
        *error = theirs.error;
        return false;
    }
    FileContent base;
    QString actualBasePath = basePath;
    session->basePath = twoWay ? QString() : basePath;
    if (twoWay) {
        // An empty base gives 2-way union semantics; keep it alive for the
        // duration of the git run.
        QTemporaryFile emptyBase;
        emptyBase.setAutoRemove(false);
        if (!emptyBase.open()) {
            *error = QStringLiteral("cannot create a temporary empty base file: %1")
                         .arg(emptyBase.errorString());
            return false;
        }
        actualBasePath = emptyBase.fileName();
        emptyBase.close();
    } else {
        base = readFile(basePath);
        if (!base.error.isEmpty()) {
            *error = base.error;
            return false;
        }
    }

    if (mine.binary) {
        *error = binaryRefusal(minePath);
        return false;
    }
    if (!twoWay && base.binary) {
        *error = binaryRefusal(basePath);
        return false;
    }
    if (theirs.binary) {
        *error = binaryRefusal(theirsPath);
        return false;
    }

    // Encoding: every input valid UTF-8 → UTF-8; otherwise byte-preserving
    // Latin-1 for all three panes and the saved result.
    session->utf8 = mine.utf8 && theirs.utf8 && (twoWay || base.utf8);
    if (!session->utf8) {
        mine.text = QString::fromLatin1(mine.bytes);
        theirs.text = QString::fromLatin1(theirs.bytes);
        if (!twoWay)
            base.text = QString::fromLatin1(base.bytes);
    }

    // Marker labels + pane texts (LF-normalized).
    session->mineLabel = QFileInfo(minePath).fileName();
    session->baseLabel = twoWay ? QStringLiteral("base") : QFileInfo(basePath).fileName();
    session->theirsLabel = QFileInfo(theirsPath).fileName();
    session->mineText = normalizeEol(mine.text);
    session->theirsText = normalizeEol(theirs.text);
    session->baseText = twoWay ? QString() : normalizeEol(base.text);
    session->mineLines = MergeModel::splitLines(session->mineText);
    session->theirsLines = MergeModel::splitLines(session->theirsText);
    session->baseLines = MergeModel::splitLines(session->baseText);

    // Collision-free marker size, computed from all input lines.
    const int markerSize = MergeRunner::chooseMarkerSize(
        {session->mineLines, session->baseLines, session->theirsLines});
    if (markerSize < 1) {
        *error = QStringLiteral(
            "cannot choose a conflict marker size: the input contains marker-like "
            "lines of every supported size");
        return false;
    }
    session->markerSize = markerSize;

    const MergeRunResult run = MergeRunner::run(
        minePath, actualBasePath, theirsPath, markerSize, session->mineLabel,
        session->baseLabel, session->theirsLabel);
    if (twoWay)
        QFile::remove(actualBasePath);
    if (!run.ok) {
        *error = run.error;
        return false;
    }
    session->gitConflictCount = run.conflictCount;

    const QString raw = session->utf8 ? QString::fromUtf8(run.rawOutput)
                                      : QString::fromLatin1(run.rawOutput);
    MergeModel model;
    QString parseError;
    if (!MergeModel::parse(raw, markerSize, &model, &parseError)) {
        *error = QStringLiteral("could not parse the merge result: %1").arg(parseError);
        return false;
    }
    session->model = model;
    session->eolStyle = model.eolStyle();
    return true;
}

} // namespace merge
