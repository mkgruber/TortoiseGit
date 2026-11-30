#include <QtTest>

#include "cli.h"
#include "version.h"

class tst_Cli : public QObject
{
    Q_OBJECT

private slots:
    void noArgumentsDefaultsToAbout();
    void posixStyle();
    void posixStyleEquals();
    void posixStylePathWithSpaces();
    void windowsStyle();
    void windowsStyleQuotedValue();
    void windowsStylePathWithDrive();
    void mixedSyntaxes();
    void caseInsensitiveKeysAndCommands();
    void helpFlag();
    void versionFlag();
    void headlessFlag();
    void unknownCommandIsUsageError();
    void missingPathIsUsageError();
    void aboutWithoutPathIsValid();
    void unknownOptionIsUsageError();
    void slashOptionWithoutValueIsUsageError();
    void unexpectedPositionalArgumentIsUsageError();
    void missingValueForOptionIsUsageError();
    void optionValueMayNotLookLikeAnOption();
    void lastValueWins();
    void usageAndVersionText();
};

void tst_Cli::noArgumentsDefaultsToAbout()
{
    const Cli::ParsedCommandLine parsed = Cli::parse({});
    QCOMPARE(parsed.status, Cli::ParseStatus::Ok);
    QVERIFY(parsed.errors.isEmpty());
    QVERIFY(parsed.command.isEmpty()); // -> main() maps this to "about"
    QVERIFY(parsed.path.isEmpty());
    QVERIFY(!parsed.headless);
}

void tst_Cli::posixStyle()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--path"), QStringLiteral("/tmp/repo")});
    QCOMPARE(parsed.status, Cli::ParseStatus::Ok);
    QVERIFY(parsed.errors.isEmpty());
    QCOMPARE(parsed.command, QStringLiteral("commit"));
    QCOMPARE(parsed.path, QStringLiteral("/tmp/repo"));
}

void tst_Cli::posixStyleEquals()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command=commit"), QStringLiteral("--path=/tmp/repo")});
    QCOMPARE(parsed.command, QStringLiteral("commit"));
    QCOMPARE(parsed.path, QStringLiteral("/tmp/repo"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::posixStylePathWithSpaces()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("log"), QStringLiteral("--path"), QStringLiteral("/home/my repo")});
    QCOMPARE(parsed.command, QStringLiteral("log"));
    QCOMPARE(parsed.path, QStringLiteral("/home/my repo"));
}

void tst_Cli::windowsStyle()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/command:commit"), QStringLiteral("/path:/home/user/repo")});
    QCOMPARE(parsed.command, QStringLiteral("commit"));
    QCOMPARE(parsed.path, QStringLiteral("/home/user/repo"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::windowsStyleQuotedValue()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/command:commit"), QStringLiteral("/path:\"/home/my repo\"")});
    QCOMPARE(parsed.command, QStringLiteral("commit"));
    QCOMPARE(parsed.path, QStringLiteral("/home/my repo"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::windowsStylePathWithDrive()
{
    // TortoiseProc-style path with a drive letter: only the first colon
    // separates key and value.
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/command:log"), QStringLiteral("/path:D:\\repos\\tgit")});
    QCOMPARE(parsed.command, QStringLiteral("log"));
    QCOMPARE(parsed.path, QStringLiteral("D:\\repos\\tgit"));
}

void tst_Cli::mixedSyntaxes()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/command:log"), QStringLiteral("--path"), QStringLiteral("/tmp/x")});
    QCOMPARE(parsed.command, QStringLiteral("log"));
    QCOMPARE(parsed.path, QStringLiteral("/tmp/x"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::caseInsensitiveKeysAndCommands()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/Command:LOG"), QStringLiteral("/Path:/x")});
    QCOMPARE(parsed.command, QStringLiteral("log"));
    QCOMPARE(parsed.path, QStringLiteral("/x"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::helpFlag()
{
    QCOMPARE(Cli::parse({QStringLiteral("--help")}).status, Cli::ParseStatus::ShowHelp);
    QCOMPARE(Cli::parse({QStringLiteral("-h")}).status, Cli::ParseStatus::ShowHelp);
    QCOMPARE(Cli::parse({QStringLiteral("/help")}).status, Cli::ParseStatus::ShowHelp);
    // --help wins over earlier usage errors
    QCOMPARE(Cli::parse({QStringLiteral("--bogus"), QStringLiteral("--help")}).status,
             Cli::ParseStatus::ShowHelp);
    // ...and over commands
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--help")});
    QCOMPARE(parsed.status, Cli::ParseStatus::ShowHelp);
}

void tst_Cli::versionFlag()
{
    QCOMPARE(Cli::parse({QStringLiteral("--version")}).status, Cli::ParseStatus::ShowVersion);
    QCOMPARE(Cli::parse({QStringLiteral("/version")}).status, Cli::ParseStatus::ShowVersion);
}

void tst_Cli::headlessFlag()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--path"), QStringLiteral("/x"),
         QStringLiteral("--headless")});
    QVERIFY(parsed.headless);
    QVERIFY(parsed.errors.isEmpty());

    QCOMPARE(Cli::parse({QStringLiteral("/headless")}).headless, true);
}

void tst_Cli::unknownCommandIsUsageError()
{
    const Cli::ParsedCommandLine posix = Cli::parse({QStringLiteral("--command"), QStringLiteral("bogus")});
    QVERIFY(!posix.errors.isEmpty());
    QVERIFY(posix.errors.join(u'\n').contains(QStringLiteral("unknown command")));

    const Cli::ParsedCommandLine windows = Cli::parse({QStringLiteral("/command:bogus")});
    QVERIFY(!windows.errors.isEmpty());

    QCOMPARE(Cli::parse({QStringLiteral("--command"), QStringLiteral("Commit")}).command,
             QStringLiteral("commit")); // case-folded, valid
}

void tst_Cli::missingPathIsUsageError()
{
    for (const QString &command : {QStringLiteral("commit"), QStringLiteral("log"),
                                   QStringLiteral("sync"), QStringLiteral("settings")}) {
        const Cli::ParsedCommandLine posix = Cli::parse({QStringLiteral("--command"), command});
        QVERIFY2(!posix.errors.isEmpty(), "POSIX style must require a path");
        const Cli::ParsedCommandLine windows = Cli::parse({QStringLiteral("/command:") + command});
        QVERIFY2(!windows.errors.isEmpty(), "Windows style must require a path");
    }
}

void tst_Cli::aboutWithoutPathIsValid()
{
    const Cli::ParsedCommandLine posix = Cli::parse({QStringLiteral("--command"), QStringLiteral("about")});
    QVERIFY(posix.errors.isEmpty());
    QCOMPARE(posix.command, QStringLiteral("about"));
    const Cli::ParsedCommandLine windows = Cli::parse({QStringLiteral("/command:about")});
    QVERIFY(windows.errors.isEmpty());
}

void tst_Cli::unknownOptionIsUsageError()
{
    QVERIFY(!Cli::parse({QStringLiteral("--bogus")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("/bogus:1")}).errors.isEmpty());
}

void tst_Cli::slashOptionWithoutValueIsUsageError()
{
    QVERIFY(!Cli::parse({QStringLiteral("/path")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("/command")}).errors.isEmpty());
}

void tst_Cli::unexpectedPositionalArgumentIsUsageError()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--path"), QStringLiteral("/x"),
         QStringLiteral("extra")});
    QVERIFY(!parsed.errors.isEmpty());
}

void tst_Cli::missingValueForOptionIsUsageError()
{
    QVERIFY(!Cli::parse({QStringLiteral("--command")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("--path")}).errors.isEmpty());
}

void tst_Cli::optionValueMayNotLookLikeAnOption()
{
    // A value that looks like another option is not eaten; instead the
    // option reports a missing value (use --path=<value> for odd paths).
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--path"), QStringLiteral("--headless")});
    QVERIFY(!parsed.errors.isEmpty());
    QVERIFY(parsed.errors.join(u'\n').contains(QStringLiteral("missing value")));
    QVERIFY(parsed.headless); // the following option was still parsed
    QVERIFY(parsed.path.isEmpty());

    // ... but a leading '/' (an absolute path) is fine as a POSIX-style value
    const Cli::ParsedCommandLine okParsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"), QStringLiteral("--path"), QStringLiteral("/repo")});
    QVERIFY(okParsed.errors.isEmpty());
    QCOMPARE(okParsed.path, QStringLiteral("/repo"));
}

void tst_Cli::lastValueWins()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("log"), QStringLiteral("--command"), QStringLiteral("commit"),
         QStringLiteral("--path"), QStringLiteral("/x")});
    QCOMPARE(parsed.command, QStringLiteral("commit"));
    QCOMPARE(parsed.path, QStringLiteral("/x"));
}

void tst_Cli::usageAndVersionText()
{
    const QString usage = Cli::usageText();
    QVERIFY(usage.contains(QStringLiteral("--command")));
    QVERIFY(usage.contains(QStringLiteral("/command:")));
    QVERIFY(usage.contains(QStringLiteral("--path")));
    QVERIFY(usage.contains(QStringLiteral("/path:")));
    QVERIFY(usage.contains(QStringLiteral("commit")));
    QVERIFY(usage.contains(QStringLiteral("exit")));

    const QString version = Cli::versionText();
    QVERIFY(version.contains(QStringLiteral("tortoisegit")));
    QVERIFY(version.contains(QLatin1String(TORTOISEGIT_VERSION)));
}

QTEST_GUILESS_MAIN(tst_Cli)
#include "tst_cli.moc"
