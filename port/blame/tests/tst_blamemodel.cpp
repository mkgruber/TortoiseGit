#include <QtTest>

#include <QTemporaryDir>

#include "blamemodel.h"
#include "fixture.h"
#include "gitblamerunner.h"
#include "sampleporcelain.h"

using blame::BlameLine;
using blame::BlameModel;
using blame::BlameRunner;
using blame::BlameError;
using blame::BlameResult;

class TestBlameModel : public QObject
{
    Q_OBJECT

private slots:
    // --- pure parser (no git) ---------------------------------------------
    void parsesWellFormedPorcelain();
    void parsesContinuationGroups();
    void parsesBoundaryAndPrevious();
    void parsesUncommittedZeroSha();
    void parsesRenameFilenames();
    void parsesEmptyOutput();
    void stripsTrailingCrAndNulBytes();
    void malformedGarbageReportsIssues();
    void issueCapCountsOverflow();
    void sortsUnsortedLineNumbers();
    void detectsLineNumberGaps();
    void formatDateWithTimezones();
    void shortShaAndHashDetails();

    // --- against real git in temporary fixture repos (hermetic) ----------
    void gitIsAvailable();
    void blamesRealFixtureRepo();
    void blamesOldRevision();
    void blamesUnmergedWithoutRevFails();
    void blamesUnmergedWithRevWorks();
    void blamesBinaryFile();
    void blamesEmptyCommittedFile();
    void nonexistentPathFails();
    void badRevisionFails();
    void notARepositoryFails();
    void untrackedFileFails();
    void revisionHistoryCount();

private:
    static bool gitAvailable();
};

bool TestBlameModel::gitAvailable()
{
    QProcess process;
    process.start(QStringLiteral("git"), {QStringLiteral("--version")});
    return process.waitForStarted(5000) && process.waitForFinished(5000)
           && process.exitCode() == 0;
}

void TestBlameModel::gitIsAvailable()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
}

void TestBlameModel::parsesWellFormedPorcelain()
{
    const BlameModel model =
        BlameModel::parse(QByteArray(blame::kSamplePorcelain));

    QCOMPARE(model.lineCount(), 5);
    QCOMPARE(model.commitCount(), 2);
    QVERIFY(model.issues.isEmpty());
    QVERIFY(!model.isEmpty());

    // Alice: lines 1-2 (boundary, +0200)
    const BlameLine &first = model.lines.at(0);
    QCOMPARE(first.lineNumber, 1);
    QCOMPARE(first.origLineNumber, 1);
    QCOMPARE(first.text, QStringLiteral("alpha"));
    QCOMPARE(first.author, QStringLiteral("Alice Dev"));
    QCOMPARE(first.authorMail, QStringLiteral("alice@example.com"));
    QCOMPARE(first.summary, QStringLiteral("initial: two lines"));
    QCOMPARE(first.sha, QStringLiteral("1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d"));
    QCOMPARE(BlameModel::formatDate(first.authorTime, first.authorTz),
             QStringLiteral("2024-03-01 10:00"));
    QVERIFY(first.boundary);
    QVERIFY(!first.fakeAncestor);

    const BlameLine &second = model.lines.at(1);
    QCOMPARE(second.lineNumber, 2);
    QCOMPARE(second.text, QStringLiteral("beta"));
    QCOMPARE(second.author, QStringLiteral("Alice Dev"));
    QVERIFY(second.boundary);

    // Bob: lines 3-5
    const BlameLine &third = model.lines.at(2);
    QCOMPARE(third.author, QStringLiteral("Bob Builder"));
    QCOMPARE(third.text, QStringLiteral("new line three"));
    QCOMPARE(BlameModel::formatDate(third.authorTime, third.authorTz),
             QStringLiteral("2024-04-02 12:30"));
    QVERIFY(!third.boundary);

    QCOMPARE(model.lines.at(3).lineNumber, 4);
    QCOMPARE(model.lines.at(3).text, QStringLiteral("line four"));
    QCOMPARE(model.lines.at(4).lineNumber, 5);
    QCOMPARE(model.lines.at(4).text, QStringLiteral("line five"));
}

void TestBlameModel::parsesContinuationGroups()
{
    // The multi-line entry "3 3 3" continues with two 3-field groups.
    const BlameModel model =
        BlameModel::parse(QByteArray(blame::kSamplePorcelain));
    const QString bobSha = model.lines.at(2).sha;
    QCOMPARE(model.lines.at(3).sha, bobSha);
    QCOMPARE(model.lines.at(4).sha, bobSha);
    // Entry size metadata propagates from the 4th field.
    QCOMPARE(model.lines.at(2).groupSize, 3);
    QCOMPARE(model.lines.at(3).groupSize, 3);
    QCOMPARE(model.lines.at(4).groupSize, 3);
    // Continuation groups still carry their own line numbers.
    QCOMPARE(model.lines.at(3).origLineNumber, 4);
    QCOMPARE(model.lines.at(4).origLineNumber, 5);
}

void TestBlameModel::parsesBoundaryAndPrevious()
{
    const BlameModel model =
        BlameModel::parse(QByteArray(blame::kSamplePorcelain));

    const blame::CommitInfo *alice =
        model.commitForSha(QStringLiteral("1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d"));
    QVERIFY(alice);
    QVERIFY(alice->boundary);
    QVERIFY(!alice->hasPrevious);
    QCOMPARE(alice->filename, QStringLiteral("file.txt"));
    QCOMPARE(alice->shortSha(), QStringLiteral("1a2b3c4d"));

    const blame::CommitInfo *bob =
        model.commitForSha(QStringLiteral("cc0d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d"));
    QVERIFY(bob);
    QVERIFY(!bob->boundary);
    QVERIFY(bob->hasPrevious);
    QCOMPARE(bob->previousSha,
             QStringLiteral("1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d"));
    QCOMPARE(bob->previousFile, QStringLiteral("file.txt"));
}

void TestBlameModel::parsesUncommittedZeroSha()
{
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author Committed Dev\n"
        "author-mail <dev@example.com>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer Committed Dev\n"
        "committer-mail <dev@example.com>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary committed line\n"
        "filename file.txt\n"
        "\tcommitted\n"
        "0000000000000000000000000000000000000000 2 2 1\n"
        "author Not Committed Yet\n"
        "author-mail <not.committed.yet>\n"
        "author-time 1796066368\n"
        "author-tz +0100\n"
        "committer Not Committed Yet\n"
        "committer-mail <not.committed.yet>\n"
        "committer-time 1796066368\n"
        "committer-tz +0100\n"
        "summary Version of file.txt from file.txt\n"
        "previous 1111111111111111111111111111111111111111 file.txt\n"
        "filename file.txt\n"
        "\tuncommitted\n";

    const BlameModel model = BlameModel::parse(porcelain);
    QCOMPARE(model.lineCount(), 2);
    QVERIFY(!model.lines.at(0).fakeAncestor);
    QVERIFY(model.lines.at(1).fakeAncestor);
    QCOMPARE(model.lines.at(1).author, QStringLiteral("Not Committed Yet"));
    QCOMPARE(model.lines.at(1).sha, QString(40, QLatin1Char('0')));
    QVERIFY(BlameModel::isZeroSha(QString(40, QLatin1Char('0'))));
    const blame::CommitInfo *fake =
        model.commitForSha(QString(40, QLatin1Char('0')));
    QVERIFY(fake);
    QVERIFY(fake->fakeAncestor);
}

void TestBlameModel::parsesRenameFilenames()
{
    // Commit A touches file.txt (with header), then a later group of the
    // same sha appears without a header — the remembered filename applies.
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author A\n"
        "author-mail <a@example.com>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer A\n"
        "committer-mail <a@example.com>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary old\n"
        "filename file.txt\n"
        "\told content\n"
        "2222222222222222222222222222222222222222 2 2 1\n"
        "author B\n"
        "author-mail <b@example.com>\n"
        "author-time 1719280000\n"
        "author-tz +0000\n"
        "committer B\n"
        "committer-mail <b@example.com>\n"
        "committer-time 1719280000\n"
        "committer-tz +0000\n"
        "summary rename and add\n"
        "previous 1111111111111111111111111111111111111111 file.txt\n"
        "filename story.txt\n"
        "\tnew content\n";

    const BlameModel model = BlameModel::parse(porcelain);
    QCOMPARE(model.lineCount(), 2);
    const blame::CommitInfo *a =
        model.commitForSha(QStringLiteral("1111111111111111111111111111111111111111"));
    const blame::CommitInfo *b =
        model.commitForSha(QStringLiteral("2222222222222222222222222222222222222222"));
    QVERIFY(a && b);
    QCOMPARE(a->filename, QStringLiteral("file.txt"));
    QCOMPARE(b->filename, QStringLiteral("story.txt"));
    QCOMPARE(b->previousFile, QStringLiteral("file.txt"));
}

void TestBlameModel::parsesEmptyOutput()
{
    // git blame of an empty file produces zero bytes of porcelain output:
    // a valid, empty model — not an error.
    const BlameModel model = BlameModel::parse(QByteArray());
    QCOMPARE(model.lineCount(), 0);
    QVERIFY(model.isEmpty());
    QVERIFY(model.issues.isEmpty());
}

void TestBlameModel::stripsTrailingCrAndNulBytes()
{
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 2\r\n"
        "author A\r\n"
        "author-mail <a@example.com>\r\n"
        "author-time 1709280000\r\n"
        "author-tz +0000\r\n"
        "committer A\r\n"
        "committer-mail <a@example.com>\r\n"
        "committer-time 1709280000\r\n"
        "committer-tz +0000\r\n"
        "summary crlf\r\n"
        "filename file.txt\r\n"
        "\twith cr\r\n"
        "1111111111111111111111111111111111111111 2 2\r\n"
        "\tb\x00inary\x00\n";

    const BlameModel model = BlameModel::parse(porcelain);
    QCOMPARE(model.lineCount(), 2);
    QCOMPARE(model.lines.at(0).text, QStringLiteral("with cr")); // CR stripped
    QCOMPARE(model.lines.at(1).text, QStringLiteral("binary")); // NULs stripped
    QCOMPARE(model.lines.at(0).author, QStringLiteral("A"));
}

void TestBlameModel::malformedGarbageReportsIssues()
{
    const QByteArray garbage =
        "this is not porcelain\n"
        "random garbage 42\n"
        "author Homeless Header\n"             // header without a group
        "\torphan content line\n"             // content without a group
        "12345 1 1\n"                          // sha too short
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz 1 1 1\n" // not hex
        "1111111111111111111111111111111111111111 1\n"     // too few numbers
        "1111111111111111111111111111111111111111 abc def\n" // bad numbers
        "boundary\n"                           // boundary without a group
        "filename x.txt\n"                     // filename without a group
        "previous badsha file.txt\n";          // malformed previous

    const BlameModel model = BlameModel::parse(garbage);
    QVERIFY(!model.issues.isEmpty());
    // Nothing crashes, the model is still usable (may be empty or partial).
    QVERIFY(model.lineCount() >= 0);

    // Truncated output mid-header: no crash, issues reported.
    const BlameModel truncated = BlameModel::parse(
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author Half\n");
    QCOMPARE(truncated.lineCount(), 0);
    QVERIFY(!truncated.issues.isEmpty()); // missing content + missing details
}

void TestBlameModel::issueCapCountsOverflow()
{
    QByteArray garbage;
    for (int k = 0; k < 200; ++k)
        garbage += "garbage line that cannot be parsed\n";
    const BlameModel model = BlameModel::parse(garbage);
    QCOMPARE(model.issues.size(), int(BlameModel::MaxIssues));
    QVERIFY(model.droppedIssues > 100);
}

void TestBlameModel::sortsUnsortedLineNumbers()
{
    // Groups emitted out of order (real git does this for files with merge
    // markers in the working tree); the model must sort by final line number.
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author A\n"
        "author-mail <a@example.com>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer A\n"
        "committer-mail <a@example.com>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary a\n"
        "filename file.txt\n"
        "\tfirst\n"
        "2222222222222222222222222222222222222222 1 2 1\n"
        "author B\n"
        "author-mail <b@example.com>\n"
        "author-time 1719280000\n"
        "author-tz +0000\n"
        "committer B\n"
        "committer-mail <b@example.com>\n"
        "committer-time 1719280000\n"
        "committer-tz +0000\n"
        "summary b\n"
        "previous 1111111111111111111111111111111111111111 file.txt\n"
        "filename file.txt\n"
        "\tsecond\n"
        "1111111111111111111111111111111111111111 1 3 1\n"
        "\tthird\n";

    const BlameModel model = BlameModel::parse(porcelain);
    QCOMPARE(model.lineCount(), 3);
    QCOMPARE(model.lines.at(0).lineNumber, 1);
    QCOMPARE(model.lines.at(0).text, QStringLiteral("first"));
    QCOMPARE(model.lines.at(1).lineNumber, 2);
    QCOMPARE(model.lines.at(1).text, QStringLiteral("second"));
    QCOMPARE(model.lines.at(2).lineNumber, 3);
    QCOMPARE(model.lines.at(2).text, QStringLiteral("third"));
}

void TestBlameModel::detectsLineNumberGaps()
{
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author A\n"
        "author-mail <a@example.com>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer A\n"
        "committer-mail <a@example.com>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary a\n"
        "filename file.txt\n"
        "\tfirst\n"
        "2222222222222222222222222222222222222222 3 3 1\n"
        "author B\n"
        "author-mail <b@example.com>\n"
        "author-time 1719280000\n"
        "author-tz +0000\n"
        "committer B\n"
        "committer-mail <b@example.com>\n"
        "committer-time 1719280000\n"
        "committer-tz +0000\n"
        "summary b\n"
        "previous 1111111111111111111111111111111111111111 file.txt\n"
        "filename file.txt\n"
        "\tthird\n";

    const BlameModel model = BlameModel::parse(porcelain);
    QCOMPARE(model.lineCount(), 2);
    QVERIFY(!model.issues.isEmpty());
    QVERIFY(model.issues.first().contains(QLatin1String("not contiguous")));
}

void TestBlameModel::formatDateWithTimezones()
{
    // 1709280000 = 2024-03-01T08:00:00Z
    QCOMPARE(BlameModel::formatDate(1709280000, "+0200"),
             QStringLiteral("2024-03-01 10:00"));
    QCOMPARE(BlameModel::formatDate(1709280000, "-0500"),
             QStringLiteral("2024-03-01 03:00"));
    QCOMPARE(BlameModel::formatDate(1709280000, "+0000"),
             QStringLiteral("2024-03-01 08:00"));
    QCOMPARE(BlameModel::formatDate(1709280000, "+0200", true, true),
             QStringLiteral("2024-03-01 10:00:00 +0200"));
    QCOMPARE(BlameModel::formatDate(1709280000, QString()),
             QStringLiteral("2024-03-01 08:00"));
    QCOMPARE(BlameModel::formatDate(1709280000, "garbage"),
             QStringLiteral("2024-03-01 08:00"));
}

void TestBlameModel::shortShaAndHashDetails()
{
    const blame::CommitInfo ci{
        QStringLiteral("1234567890abcdef1234567890abcdef12345678")};
    QCOMPARE(ci.shortSha(), QStringLiteral("12345678"));
    QCOMPARE(ci.shortSha(10), QStringLiteral("1234567890"));
}

// ---------------------------------------------------------------------------
// Real-git tests (hermetic fixture repositories)

void TestBlameModel::blamesRealFixtureRepo()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());

    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta\ngamma\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-03-01T10:00:00 +0200"),
                             QStringLiteral("initial: three lines")));

    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta changed\ngamma\n"));
    QVERIFY(fixture.commitAs(QStringLiteral("Bob Builder"),
                             QStringLiteral("bob@example.com"),
                             QStringLiteral("2024-04-02T12:30:00 -0500"),
                             QStringLiteral("modify line 2")));

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("file.txt")),
                                   QString(), &result, &error));
    QCOMPARE(error.code, BlameError::None);
    QCOMPARE(result.lineCount(), 3);
    QCOMPARE(result.rev, QStringLiteral("HEAD"));
    QVERIFY(result.model.issues.isEmpty());
    QVERIFY(!result.repoRoot.isEmpty());
    QCOMPARE(result.relativePath, QStringLiteral("file.txt"));

    QCOMPARE(result.model.lines.at(0).author, QStringLiteral("Alice Dev"));
    QVERIFY(result.model.lines.at(0).boundary); // root of the repo history
    QCOMPARE(result.model.lines.at(1).author, QStringLiteral("Bob Builder"));
    QVERIFY(!result.model.lines.at(1).boundary);
    QCOMPARE(result.model.lines.at(2).author, QStringLiteral("Alice Dev"));
    QCOMPARE(result.model.lines.at(1).text, QStringLiteral("beta changed"));
    QCOMPARE(BlameModel::formatDate(result.model.lines.at(0).authorTime,
                                    result.model.lines.at(0).authorTz),
             QStringLiteral("2024-03-01 10:00"));
}

void TestBlameModel::blamesOldRevision()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta\ngamma\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-03-01T10:00:00 +0200"),
                             QStringLiteral("initial")));
    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta\ngamma\ndelta\n"));
    QVERIFY(fixture.commitAs(QStringLiteral("Bob Builder"),
                             QStringLiteral("bob@example.com"),
                             QStringLiteral("2024-04-02T12:30:00 -0500"),
                             QStringLiteral("append delta")));

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("file.txt")),
                                   QStringLiteral("HEAD~1"), &result, &error));
    QCOMPARE(result.lineCount(), 3);
    QCOMPARE(result.rev, QStringLiteral("HEAD~1"));
    QCOMPARE(result.model.lines.at(2).text, QStringLiteral("gamma"));
}

void TestBlameModel::blamesUnmergedWithoutRevFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.makeConflict(QStringLiteral("story.txt"),
                        QByteArrayLiteral("base\n"),
                        QByteArrayLiteral("ours\n"),
                        QByteArrayLiteral("theirs\n"));

    BlameResult result;
    BlameError error;
    QVERIFY(!BlameRunner::blameFile(fixture.filePath(QStringLiteral("story.txt")),
                                    QString(), &result, &error));
    QCOMPARE(error.code, BlameError::UnmergedAtHead);
    QVERIFY(error.message.contains(QLatin1String("unmerged"), Qt::CaseInsensitive));
    QVERIFY(error.message.contains(QLatin1String("--rev")));
}

void TestBlameModel::blamesUnmergedWithRevWorks()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.makeConflict(QStringLiteral("story.txt"),
                        QByteArrayLiteral("base\n"),
                        QByteArrayLiteral("ours\n"),
                        QByteArrayLiteral("theirs\n"));

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("story.txt")),
                                   QStringLiteral("HEAD"), &result, &error));
    QCOMPARE(error.code, BlameError::None);
    QVERIFY(result.lineCount() >= 1);
    QCOMPARE(result.model.lines.at(0).text, QStringLiteral("ours"));
}

void TestBlameModel::blamesBinaryFile()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("blob.bin"),
                      QByteArrayLiteral("BIN\x00\x01\x02data\xff\nsecond\n"));
    QVERIFY(fixture.add(QStringLiteral("blob.bin")));
    QVERIFY(fixture.commitAs(QStringLiteral("Eve Evil"),
                            QStringLiteral("eve@example.com"),
                            QStringLiteral("2024-08-06T13:00:00 +0000"),
                            QStringLiteral("add binary file")));

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("blob.bin")),
                                   QString(), &result, &error));
    QCOMPARE(error.code, BlameError::None);
    QVERIFY(result.lineCount() >= 2); // two lines of binary junk
    QVERIFY(result.model.issues.isEmpty());
    QVERIFY(!result.model.lines.at(0).text.contains(QLatin1Char('\0')));
}

void TestBlameModel::blamesEmptyCommittedFile()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("empty.txt"), QByteArray());
    QVERIFY(fixture.add(QStringLiteral("empty.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-07-05T11:00:00 +0000"),
                             QStringLiteral("add empty file")));

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("empty.txt")),
                                   QString(), &result, &error));
    QCOMPARE(error.code, BlameError::None);
    QCOMPARE(result.lineCount(), 0);
    QVERIFY(result.model.issues.isEmpty());
}

void TestBlameModel::nonexistentPathFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"), QByteArrayLiteral("x\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("A"), QStringLiteral("a@example.com"),
                             QStringLiteral("2024-01-01T10:00:00 +0000"),
                             QStringLiteral("m")));

    BlameResult result;
    BlameError error;
    QVERIFY(!BlameRunner::blameFile(fixture.filePath(QStringLiteral("missing.txt")),
                                    QString(), &result, &error));
    QCOMPARE(error.code, BlameError::BlameFailed);
    QVERIFY(error.message.contains(QLatin1String("missing.txt")));
}

void TestBlameModel::badRevisionFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"), QByteArrayLiteral("x\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("A"), QStringLiteral("a@example.com"),
                             QStringLiteral("2024-01-01T10:00:00 +0000"),
                             QStringLiteral("m")));

    BlameResult result;
    BlameError error;
    QVERIFY(!BlameRunner::blameFile(fixture.filePath(QStringLiteral("file.txt")),
                                   QStringLiteral("NOSUCHREV"), &result, &error));
    QCOMPARE(error.code, BlameError::BlameFailed);
    QVERIFY(error.message.contains(QLatin1String("NOSUCHREV"), Qt::CaseInsensitive));
}

void TestBlameModel::notARepositoryFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(QDir(dir.path()).filePath(QStringLiteral("file.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("hello\n");
    file.close();

    BlameResult result;
    BlameError error;
    QVERIFY(!BlameRunner::blameFile(file.fileName(), QString(), &result, &error));
    QCOMPARE(error.code, BlameError::NotARepository);
}

void TestBlameModel::untrackedFileFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("tracked.txt"), QByteArrayLiteral("x\n"));
    QVERIFY(fixture.add(QStringLiteral("tracked.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("A"), QStringLiteral("a@example.com"),
                             QStringLiteral("2024-01-01T10:00:00 +0000"),
                             QStringLiteral("m")));
    fixture.writeFile(QStringLiteral("untracked.txt"), QByteArrayLiteral("y\n"));

    BlameResult result;
    BlameError error;
    QVERIFY(!BlameRunner::blameFile(fixture.filePath(QStringLiteral("untracked.txt")),
                                   QString(), &result, &error));
    QCOMPARE(error.code, BlameError::BlameFailed);
    QVERIFY(error.message.contains(QLatin1String("untracked.txt")));
}

void TestBlameModel::revisionHistoryCount()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    for (int k = 0; k < 3; ++k) {
        fixture.writeFile(QStringLiteral("file.txt"),
                          QByteArrayLiteral("line %1\n").replace("%1", QByteArray::number(k)));
        if (k == 0)
            QVERIFY(fixture.add(QStringLiteral("file.txt")));
        QVERIFY(fixture.commitAs(QStringLiteral("A"), QStringLiteral("a@example.com"),
                                 QStringLiteral("2024-01-01T10:00:00 +0000"),
                                 QStringLiteral("commit %1").arg(k)));
    }

    BlameResult result;
    BlameError error;
    QVERIFY(BlameRunner::blameFile(fixture.filePath(QStringLiteral("file.txt")),
                                   QString(), &result, &error));
    QCOMPARE(result.revisionCount, 3); // git rev-list --count HEAD -- file.txt
}

QTEST_MAIN(TestBlameModel)
#include "tst_blamemodel.moc"
