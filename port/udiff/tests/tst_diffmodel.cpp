#include <QtTest>

#include "diffmodel.h"

using namespace udiff;

// Headless tests for the DiffModel parser: valid multi-file diffs, CRLF
// variants, classic unified diff headers, malformed/truncated input, empty
// input, and issue reporting. The parser must never crash; anything it
// cannot classify stays visible in a synthetic file and is reported.

namespace {

const char kMultiFileDiff[] =
    "diff --git a/src/main.cpp b/src/main.cpp\n"
    "index 1a2b3c4..5d6e7f8 100644\n"
    "--- a/src/main.cpp\n"
    "+++ b/src/main.cpp\n"
    "@@ -1,6 +1,7 @@\n"
    " #include <iostream>\n"
    " \n"
    " int main()\n"
    " {\n"
    "-    std::cout << \"hello\" << std::endl;\n"
    "+    std::cout << \"hello world\" << std::endl;\n"
    "+    return 0;\n"
    " }\n"
    "@@ -10,4 +10,4 @@ void helper()\n"
    " void helper()\n"
    " {\n"
    "-    doStuff();\n"
    "+    doOtherStuff();\n"
    " }\n"
    "diff --git a/src/new.cpp b/src/new.cpp\n"
    "new file mode 100644\n"
    "index 0000000..a1b2c3d\n"
    "--- /dev/null\n"
    "+++ b/src/new.cpp\n"
    "@@ -0,0 +1,4 @@\n"
    "+#include \"new.h\"\n"
    "+\n"
    "+void NewClass::run() {}\n"
    "+\n"
    "diff --git a/src/old_name.cpp b/src/renamed.cpp\n"
    "similarity index 90%\n"
    "rename from src/old_name.cpp\n"
    "rename to src/renamed.cpp\n"
    "index 1122334..5566778 100644\n"
    "--- a/src/old_name.cpp\n"
    "+++ b/src/renamed.cpp\n"
    "@@ -2,4 +2,4 @@ int renamed()\n"
    " int renamed()\n"
    " {\n"
    "-    return 1;\n"
    "+    return 2;\n"
    " }\n"
    "diff --git a/img/logo.png b/img/logo.png\n"
    "index 8899aab..ccbbee0 100644\n"
    "Binary files a/img/logo.png and b/img/logo.png differ\n";

QString crlf(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    return out;
}

} // namespace

class TestDiffModel : public QObject
{
    Q_OBJECT

private slots:
    void parsesMultiFileGitDiff();
    void hunkLineNumbers();
    void hunkHeaderDefaultCounts();
    void crlfInputMatchesLf();
    void parsesClassicUnifiedDiff();
    void plainDiffCommandLine();
    void noNewlineMarker();
    void binaryFilesMarker();
    void gitBinaryPatchPayload();
    void renameWithoutMinusPlusPlusPair();
    void statTrailerIsNotAnIssue();
    void malformedGarbageDoesNotCrash();
    void truncatedHunkAtEof();
    void hunkEndedEarlyByNextFile();
    void minusWithoutPlusIsReported();
    void malformedHunkHeaderIsReported();
    void orphanHunkWithoutFileHeader();
    void emptyInput();
    void issueThrottling();
};

void TestDiffModel::parsesMultiFileGitDiff()
{
    const DiffModel model = DiffModel::parse(QString::fromLatin1(kMultiFileDiff));
    QCOMPARE(model.fileCount(), 4);
    QCOMPARE(model.hunkCount(), 4);
    QVERIFY(model.issues.isEmpty());

    const FileDiff &first = model.files.at(0);
    QCOMPARE(first.displayPath, QStringLiteral("src/main.cpp"));
    QCOMPARE(first.hunks.size(), 2);
    QCOMPARE(first.oldPath, QStringLiteral("a/src/main.cpp"));
    QCOMPARE(first.newPath, QStringLiteral("b/src/main.cpp"));
    QCOMPARE(first.hunks.at(1).sectionHeading, QStringLiteral("void helper()"));

    const FileDiff &added = model.files.at(1);
    QCOMPARE(added.displayPath, QStringLiteral("src/new.cpp"));
    QVERIFY(added.oldIsDevNull);
    QVERIFY(added.newFileMode);
    QCOMPARE(added.hunks.at(0).oldStart, 0);
    QCOMPARE(added.hunks.at(0).oldCount, 0);

    const FileDiff &renamed = model.files.at(2);
    QCOMPARE(renamed.displayPath,
             QStringLiteral("src/old_name.cpp => src/renamed.cpp"));
    QVERIFY(renamed.isRename);
    QCOMPARE(renamed.renameFrom, QStringLiteral("src/old_name.cpp"));
    QCOMPARE(renamed.renameTo, QStringLiteral("src/renamed.cpp"));

    const FileDiff &binary = model.files.at(3);
    QVERIFY(binary.isBinary);
    QCOMPARE(binary.hunks.size(), 0);
    QCOMPARE(binary.displayPath, QStringLiteral("img/logo.png"));
}

void TestDiffModel::hunkLineNumbers()
{
    const DiffModel model = DiffModel::parse(QString::fromLatin1(kMultiFileDiff));
    const Hunk &hunk = model.files.at(0).hunks.at(0);
    QCOMPARE(hunk.oldStart, 1);
    QCOMPARE(hunk.oldCount, 6);
    QCOMPARE(hunk.newStart, 1);
    QCOMPARE(hunk.newCount, 7);
    QCOMPARE(hunk.lines.size(), 9); // header + 8 content lines

    QCOMPARE(int(hunk.lines.at(1).kind), int(LineKind::Context));
    QCOMPARE(hunk.lines.at(1).oldNumber, 1);
    QCOMPARE(hunk.lines.at(1).newNumber, 1);

    const DiffLine &removed = hunk.lines.at(5);
    QCOMPARE(int(removed.kind), int(LineKind::Removed));
    QCOMPARE(removed.oldNumber, 5);
    QCOMPARE(removed.newNumber, -1);

    const DiffLine &added = hunk.lines.at(6);
    QCOMPARE(int(added.kind), int(LineKind::Added));
    QCOMPARE(added.oldNumber, -1);
    QCOMPARE(added.newNumber, 5);

    const DiffLine &closing = hunk.lines.at(8);
    QCOMPARE(closing.oldNumber, 6);
    QCOMPARE(closing.newNumber, 7);
}

void TestDiffModel::hunkHeaderDefaultCounts()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -1 +1 @@\n"
        " single context line\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const Hunk &hunk = model.files.at(0).hunks.at(0);
    QCOMPARE(hunk.oldCount, 1);
    QCOMPARE(hunk.newCount, 1);
    QCOMPARE(hunk.lines.size(), 2);
    QCOMPARE(hunk.lines.at(1).oldNumber, 1);
    QCOMPARE(hunk.lines.at(1).newNumber, 1);
}

void TestDiffModel::crlfInputMatchesLf()
{
    const QString lfText = QString::fromLatin1(kMultiFileDiff);
    const DiffModel lfModel = DiffModel::parse(lfText);
    const DiffModel crlfModel = DiffModel::parse(crlf(lfText));

    QCOMPARE(crlfModel.fileCount(), lfModel.fileCount());
    QCOMPARE(crlfModel.hunkCount(), lfModel.hunkCount());
    QCOMPARE(crlfModel.lineCount(), lfModel.lineCount());
    QVERIFY(crlfModel.issues.isEmpty());

    for (int f = 0; f < lfModel.fileCount(); ++f) {
        const FileDiff &lfFile = lfModel.files.at(f);
        const FileDiff &crlfFile = crlfModel.files.at(f);
        QCOMPARE(crlfFile.displayPath, lfFile.displayPath);
        QCOMPARE(crlfFile.isBinary, lfFile.isBinary);
        QCOMPARE(crlfFile.hunks.size(), lfFile.hunks.size());
        for (int h = 0; h < lfFile.hunks.size(); ++h) {
            const Hunk &lfHunk = lfFile.hunks.at(h);
            const Hunk &crlfHunk = crlfFile.hunks.at(h);
            QCOMPARE(crlfHunk.oldStart, lfHunk.oldStart);
            QCOMPARE(crlfHunk.oldCount, lfHunk.oldCount);
            QCOMPARE(crlfHunk.newStart, lfHunk.newStart);
            QCOMPARE(crlfHunk.newCount, lfHunk.newCount);
            QCOMPARE(crlfHunk.lines.size(), lfHunk.lines.size());
            for (int l = 0; l < lfHunk.lines.size(); ++l) {
                QCOMPARE(crlfHunk.lines.at(l).text, lfHunk.lines.at(l).text);
                QCOMPARE(crlfHunk.lines.at(l).oldNumber, lfHunk.lines.at(l).oldNumber);
                QCOMPARE(crlfHunk.lines.at(l).newNumber, lfHunk.lines.at(l).newNumber);
            }
        }
    }
}

void TestDiffModel::parsesClassicUnifiedDiff()
{
    const QString text = QStringLiteral(
        "--- old.c\t2024-01-01 10:00:00.000000000 +0100\n"
        "+++ new.c\t2024-01-02 11:00:00.000000000 +0100\n"
        "@@ -1,3 +1,4 @@\n"
        " line one\n"
        "+added in the middle\n"
        " line two\n"
        " line three\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const FileDiff &file = model.files.at(0);
    QCOMPARE(file.oldPath, QStringLiteral("old.c"));
    QCOMPARE(file.newPath, QStringLiteral("new.c"));
    QCOMPARE(file.displayPath, QStringLiteral("old.c => new.c"));
    const Hunk &hunk = file.hunks.at(0);
    QCOMPARE(hunk.lines.size(), 5);
    QCOMPARE(hunk.lines.at(1).oldNumber, 1);
    QCOMPARE(hunk.lines.at(1).newNumber, 1);
    QCOMPARE(hunk.lines.at(2).newNumber, 2);
    QCOMPARE(hunk.lines.at(2).oldNumber, -1);
    QCOMPARE(hunk.lines.at(3).oldNumber, 2);
    QCOMPARE(hunk.lines.at(3).newNumber, 3);
    QCOMPARE(hunk.lines.at(4).newNumber, 4);
}

void TestDiffModel::plainDiffCommandLine()
{
    const QString text = QStringLiteral(
        "diff -u foo.txt bar.txt\n"
        "--- foo.txt\n"
        "+++ bar.txt\n"
        "@@ -1,2 +1,2 @@\n"
        " common\n"
        "-deleted\n"
        "+added\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const FileDiff &file = model.files.at(0);
    QCOMPARE(file.oldPath, QStringLiteral("foo.txt"));
    QCOMPARE(file.newPath, QStringLiteral("bar.txt"));
    QCOMPARE(file.displayPath, QStringLiteral("foo.txt => bar.txt"));
    QCOMPARE(file.hunks.size(), 1);
}

void TestDiffModel::noNewlineMarker()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -1,1 +1,1 @@\n"
        "-old line\n"
        "+new line\n"
        "\\ No newline at end of file\n");
    const DiffModel model = DiffModel::parse(text);
    QVERIFY(model.issues.isEmpty());
    const Hunk &hunk = model.files.at(0).hunks.at(0);
    QCOMPARE(hunk.lines.size(), 4);
    QCOMPARE(int(hunk.lines.at(3).kind), int(LineKind::Meta));
    QVERIFY(hunk.lines.at(3).text.startsWith(QStringLiteral("\\ No newline")));
    QCOMPARE(hunk.lines.at(1).oldNumber, 1);
    QCOMPARE(hunk.lines.at(2).newNumber, 1);
}

void TestDiffModel::binaryFilesMarker()
{
    const QString text = QStringLiteral(
        "diff --git a/img/logo.png b/img/logo.png\n"
        "index 8899aab..ccbbee0 100644\n"
        "Binary files a/img/logo.png and b/img/logo.png differ\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const FileDiff &file = model.files.at(0);
    QVERIFY(file.isBinary);
    QCOMPARE(file.hunks.size(), 0);
    QCOMPARE(file.displayPath, QStringLiteral("img/logo.png"));
}

void TestDiffModel::gitBinaryPatchPayload()
{
    const QString text = QStringLiteral(
        "diff --git a/bin.dat b/bin.dat\n"
        "index 1234567..89abcde 100644\n"
        "GIT binary patch\n"
        "literal 10\n"
        "Km@Km(|jUy^\n"
        "\n"
        "delta 10\n"
        "Km@Km(|jUy^\n"
        "\n"
        "diff --git a/other.txt b/other.txt\n"
        "index 1111111..2222222 100644\n"
        "--- a/other.txt\n"
        "+++ b/other.txt\n"
        "@@ -1 +1 @@\n"
        "-x\n"
        "+y\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 2);
    QVERIFY(model.issues.isEmpty());
    QVERIFY(model.files.at(0).isBinary);
    QCOMPARE(model.files.at(0).hunks.size(), 0);
    QCOMPARE(model.files.at(1).hunks.size(), 1);
    QCOMPARE(model.files.at(1).displayPath, QStringLiteral("other.txt"));
}

void TestDiffModel::renameWithoutMinusPlusPlusPair()
{
    const QString text = QStringLiteral(
        "diff --git a/old.txt b/new.txt\n"
        "similarity index 95%\n"
        "rename from old.txt\n"
        "rename to new.txt\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const FileDiff &file = model.files.at(0);
    QVERIFY(file.isRename);
    QCOMPARE(file.displayPath, QStringLiteral("old.txt => new.txt"));
}

void TestDiffModel::statTrailerIsNotAnIssue()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -1 +1 @@\n"
        "-old\n"
        "+new\n"
        " 1 file changed, 1 insertion(+), 1 deletion(-)\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.issues.isEmpty());
    const FileDiff &file = model.files.at(0);
    QVERIFY(!file.headerLines.isEmpty());
    const DiffLine &trailer = file.headerLines.last();
    QCOMPARE(int(trailer.kind), int(LineKind::Meta));
    QVERIFY(trailer.text.contains(QStringLiteral("file changed")));
}

void TestDiffModel::malformedGarbageDoesNotCrash()
{
    const QString garbage = QStringLiteral(
        "This is not a diff at all.\n"
        "Just some prose talking about @@ things and --- dashes.\n"
        "+++ more prose\n");
    const DiffModel model = DiffModel::parse(garbage);
    QVERIFY(model.fileCount() >= 1); // content stays visible in a synthetic file
    QVERIFY(!model.issues.isEmpty());
    QVERIFY(model.files.last().synthetic);

    // Nul bytes and invalid UTF-8 must not crash either.
    const QByteArray nasty = QByteArray("diff --git a/x b/x\n@@ -1,2 +1,2 @@\n a\x00b\n")
        + QByteArray("\xff\xfe garbage\n");
    const DiffModel nastyModel = DiffModel::parse(nasty);
    QVERIFY(nastyModel.fileCount() >= 1);
    QVERIFY(!nastyModel.issues.isEmpty());
}

void TestDiffModel::truncatedHunkAtEof()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -1,3 +1,3 @@\n"
        "+one\n"
        "+two\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QCOMPARE(model.files.at(0).hunks.size(), 1);
    const Hunk &hunk = model.files.at(0).hunks.at(0);
    QCOMPARE(hunk.lines.size(), 3);
    QCOMPARE(hunk.lines.at(1).newNumber, 1);
    QCOMPARE(hunk.lines.at(2).newNumber, 2);
    QCOMPARE(model.issues.size(), 1);
    QVERIFY(model.issues.at(0).contains(QStringLiteral("truncated")));
}

void TestDiffModel::hunkEndedEarlyByNextFile()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -1,3 +1,3 @@\n"
        " context\n"
        " context\n"
        "diff --git a/b.txt b/b.txt\n"
        "--- a/b.txt\n"
        "+++ b/b.txt\n"
        "@@ -1,1 +1,1 @@\n"
        " only\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 2);
    QCOMPARE(model.files.at(0).hunks.size(), 1);
    QCOMPARE(model.files.at(1).hunks.size(), 1);
    QCOMPARE(model.issues.size(), 1);
    QVERIFY(model.issues.at(0).contains(QStringLiteral("truncated")));
}

void TestDiffModel::minusWithoutPlusIsReported()
{
    const QString text = QStringLiteral("--- a/x.txt\nsome other line\n");
    const DiffModel model = DiffModel::parse(text);
    QVERIFY(!model.issues.isEmpty());
    QVERIFY(model.fileCount() >= 1);
    // Nothing is lost: the lines remain visible.
    QVERIFY(model.lineCount() >= 2);
}

void TestDiffModel::malformedHunkHeaderIsReported()
{
    const QString text = QStringLiteral(
        "--- a/x.txt\n"
        "+++ b/x.txt\n"
        "@@ -abc +1 @@\n");
    const DiffModel model = DiffModel::parse(text);
    QVERIFY(!model.issues.isEmpty());
    bool found = false;
    for (const QString &issue : model.issues)
        if (issue.contains(QStringLiteral("malformed hunk header")))
            found = true;
    QVERIFY(found);
    QCOMPARE(model.hunkCount(), 0); // it was not treated as a hunk
}

void TestDiffModel::orphanHunkWithoutFileHeader()
{
    const QString text = QStringLiteral("@@ -1,1 +1,1 @@\n context\n");
    const DiffModel model = DiffModel::parse(text);
    QCOMPARE(model.fileCount(), 1);
    QVERIFY(model.files.at(0).synthetic);
    QCOMPARE(model.files.at(0).hunks.size(), 1);
    QCOMPARE(model.hunkCount(), 1);
    QCOMPARE(model.issues.size(), 1);
    QVERIFY(model.issues.at(0).contains(QStringLiteral("without a file header")));
    QCOMPARE(model.files.at(0).hunks.at(0).lines.at(1).oldNumber, 1);
}

void TestDiffModel::emptyInput()
{
    const DiffModel model = DiffModel::parse(QString());
    QCOMPARE(model.fileCount(), 0);
    QCOMPARE(model.hunkCount(), 0);
    QCOMPARE(model.lineCount(), 0);
    QVERIFY(model.issues.isEmpty());
    QVERIFY(model.isEmpty());
}

void TestDiffModel::issueThrottling()
{
    // Interleave garbage with recognized stat-trailer lines so that every
    // garbage line starts a new "unrecognized" run (one issue per run).
    QString text;
    for (int k = 0; k < 80; ++k)
        text += QStringLiteral("garbage line %1\n 1 file changed, 2 insertions(+)\n").arg(k);
    text += QStringLiteral("--- a/x.txt\n+++ b/x.txt\n@@ -1 +1 @@\n old\n");
    const DiffModel model = DiffModel::parse(text);
    QVERIFY(model.issues.size() <= DiffModel::MaxIssues + 1);
    QVERIFY(model.issues.last().contains(QStringLiteral("suppressed")));
    QCOMPARE(model.hunkCount(), 1); // the valid file at the end still parses
}

QTEST_MAIN(TestDiffModel)
#include "tst_diffmodel.moc"
