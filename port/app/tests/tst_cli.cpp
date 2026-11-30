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

    // phase 2 (ROADMAP-PHASE2.md section 5.1)
    void newCommandsParse();
    void cloneDoesNotRequirePath();
    void newCommandsRequirePath();
    void revisionGraphCommandParses();
    void clonePrefillOptions();
    void renamePrefillOptions();
    void ignorePatternPrefill();
    void prefillOptionsWindowsStyle();
    void prefillOptionsAreHintsNotValidated();
    void headlessAcceptedForNewCommands();
    void unknownPrefillValueMissingIsUsageError();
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

void tst_Cli::newCommandsParse()
{
    for (const QString &command : {QStringLiteral("clone"), QStringLiteral("switch"),
                                   QStringLiteral("merge"), QStringLiteral("rebase"),
                                   QStringLiteral("revert"), QStringLiteral("cleanup"),
                                   QStringLiteral("resolve"), QStringLiteral("tag"),
                                   QStringLiteral("stash"), QStringLiteral("rename"),
                                   QStringLiteral("ignore"), QStringLiteral("export")}) {
        const Cli::ParsedCommandLine parsed = Cli::parse(
            {QStringLiteral("--command"), command, QStringLiteral("--path"), QStringLiteral("/repo")});
        QCOMPARE(parsed.command, command);
        QVERIFY2(parsed.errors.isEmpty(),
                 qPrintable(QStringLiteral("command %1 should parse").arg(command)));
    }
}

void tst_Cli::cloneDoesNotRequirePath()
{
    const Cli::ParsedCommandLine posix = Cli::parse({QStringLiteral("--command"), QStringLiteral("clone")});
    QVERIFY(posix.errors.isEmpty());
    QCOMPARE(posix.command, QStringLiteral("clone"));
    QVERIFY(posix.path.isEmpty());

    const Cli::ParsedCommandLine windows = Cli::parse({QStringLiteral("/command:clone")});
    QVERIFY(windows.errors.isEmpty());
}

void tst_Cli::newCommandsRequirePath()
{
    for (const QString &command : {QStringLiteral("switch"), QStringLiteral("merge"),
                                   QStringLiteral("rebase"), QStringLiteral("revert"),
                                   QStringLiteral("cleanup"), QStringLiteral("resolve"),
                                   QStringLiteral("tag"), QStringLiteral("stash"),
                                   QStringLiteral("rename"), QStringLiteral("ignore"),
                                   QStringLiteral("export"), QStringLiteral("revisiongraph")}) {
        const Cli::ParsedCommandLine posix = Cli::parse({QStringLiteral("--command"), command});
        QVERIFY2(!posix.errors.isEmpty(),
                 qPrintable(QStringLiteral("POSIX style must require a path for %1").arg(command)));
        const Cli::ParsedCommandLine windows = Cli::parse({QStringLiteral("/command:") + command});
        QVERIFY2(!windows.errors.isEmpty(),
                 qPrintable(QStringLiteral("Windows style must require a path for %1").arg(command)));
    }
}

void tst_Cli::revisionGraphCommandParses()
{
    // v2.1 addition: both syntaxes, path required.
    const Cli::ParsedCommandLine posix = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("revisiongraph"),
         QStringLiteral("--path"), QStringLiteral("/repo")});
    QCOMPARE(posix.command, QStringLiteral("revisiongraph"));
    QCOMPARE(posix.path, QStringLiteral("/repo"));
    QVERIFY(posix.errors.isEmpty());

    const Cli::ParsedCommandLine windows = Cli::parse(
        {QStringLiteral("/command:revisiongraph"), QStringLiteral("/path:/repo")});
    QCOMPARE(windows.command, QStringLiteral("revisiongraph"));
    QVERIFY(windows.errors.isEmpty());

    const Cli::ParsedCommandLine equals = Cli::parse(
        {QStringLiteral("--command=revisiongraph"), QStringLiteral("--path=/repo")});
    QCOMPARE(equals.command, QStringLiteral("revisiongraph"));
    QVERIFY(equals.errors.isEmpty());

    // missing path -> usage error
    const Cli::ParsedCommandLine noPath = Cli::parse({QStringLiteral("--command"), QStringLiteral("revisiongraph")});
    QVERIFY(!noPath.errors.isEmpty());
}

void tst_Cli::clonePrefillOptions()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("clone"),
         QStringLiteral("--url"), QStringLiteral("https://example.com/repo.git"),
         QStringLiteral("--path"), QStringLiteral("/home/user/repo")});
    QCOMPARE(parsed.command, QStringLiteral("clone"));
    QCOMPARE(parsed.url, QStringLiteral("https://example.com/repo.git"));
    QCOMPARE(parsed.path, QStringLiteral("/home/user/repo"));
    QVERIFY(parsed.errors.isEmpty());

    const Cli::ParsedCommandLine equals = Cli::parse(
        {QStringLiteral("--command=clone"), QStringLiteral("--url=https://example.com/x")});
    QCOMPARE(equals.url, QStringLiteral("https://example.com/x"));
    QVERIFY(equals.errors.isEmpty());
}

void tst_Cli::renamePrefillOptions()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("rename"),
         QStringLiteral("--path"), QStringLiteral("/repo"),
         QStringLiteral("--from"), QStringLiteral("old.txt"),
         QStringLiteral("--to"), QStringLiteral("new.txt")});
    QCOMPARE(parsed.command, QStringLiteral("rename"));
    QCOMPARE(parsed.from, QStringLiteral("old.txt"));
    QCOMPARE(parsed.to, QStringLiteral("new.txt"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::ignorePatternPrefill()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("ignore"),
         QStringLiteral("--path"), QStringLiteral("/repo"),
         QStringLiteral("--pattern"), QStringLiteral("*.o")});
    QCOMPARE(parsed.command, QStringLiteral("ignore"));
    QCOMPARE(parsed.pattern, QStringLiteral("*.o"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::prefillOptionsWindowsStyle()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("/command:clone"), QStringLiteral("/url:https://example.com/x"),
         QStringLiteral("/path:D:\\repos\\clone")});
    QCOMPARE(parsed.command, QStringLiteral("clone"));
    QCOMPARE(parsed.url, QStringLiteral("https://example.com/x"));
    QCOMPARE(parsed.path, QStringLiteral("D:\\repos\\clone")); // only the first colon splits
    QVERIFY(parsed.errors.isEmpty());

    const Cli::ParsedCommandLine rename = Cli::parse(
        {QStringLiteral("/command:rename"), QStringLiteral("/path:/repo"),
         QStringLiteral("/from:old.txt"), QStringLiteral("/to:sub/new.txt")});
    QCOMPARE(rename.from, QStringLiteral("old.txt"));
    QCOMPARE(rename.to, QStringLiteral("sub/new.txt"));

    const Cli::ParsedCommandLine ignore = Cli::parse(
        {QStringLiteral("/command:ignore"), QStringLiteral("/path:/repo"), QStringLiteral("/pattern:*.log")});
    QCOMPARE(ignore.pattern, QStringLiteral("*.log"));
}

void tst_Cli::prefillOptionsAreHintsNotValidated()
{
    // A prefill option without its command is accepted: the options are
    // hints, the parser does not bind them to specific commands.
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("commit"),
         QStringLiteral("--path"), QStringLiteral("/repo"),
         QStringLiteral("--pattern"), QStringLiteral("*.o")});
    QCOMPARE(parsed.pattern, QStringLiteral("*.o"));
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::headlessAcceptedForNewCommands()
{
    const Cli::ParsedCommandLine parsed = Cli::parse(
        {QStringLiteral("--command"), QStringLiteral("merge"),
         QStringLiteral("--path"), QStringLiteral("/repo"), QStringLiteral("--headless")});
    QVERIFY(parsed.headless);
    QVERIFY(parsed.errors.isEmpty());
}

void tst_Cli::unknownPrefillValueMissingIsUsageError()
{
    QVERIFY(!Cli::parse({QStringLiteral("--url")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("--from")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("--to")}).errors.isEmpty());
    QVERIFY(!Cli::parse({QStringLiteral("--pattern")}).errors.isEmpty());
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
    // phase-2 commands and prefill options are documented
    for (const QString &command : {QStringLiteral("clone"), QStringLiteral("switch"),
                                   QStringLiteral("merge"), QStringLiteral("rebase"),
                                   QStringLiteral("revert"), QStringLiteral("cleanup"),
                                   QStringLiteral("resolve"), QStringLiteral("tag"),
                                   QStringLiteral("stash"), QStringLiteral("rename"),
                                   QStringLiteral("ignore"), QStringLiteral("export")}) {
        QVERIFY2(usage.contains(command), qPrintable(QStringLiteral("usage must mention %1").arg(command)));
    }
    // the v2.1 addition is documented as well
    QVERIFY(usage.contains(QStringLiteral("revisiongraph")));
    QVERIFY(usage.contains(QStringLiteral("v2.1")));
    QVERIFY(usage.contains(QStringLiteral("--url")));
    QVERIFY(usage.contains(QStringLiteral("--from")));
    QVERIFY(usage.contains(QStringLiteral("--to")));
    QVERIFY(usage.contains(QStringLiteral("--pattern")));

    const QString version = Cli::versionText();
    QVERIFY(version.contains(QStringLiteral("tortoisegit")));
    QVERIFY(version.contains(QLatin1String(TORTOISEGIT_VERSION)));
}

QTEST_GUILESS_MAIN(tst_Cli)
#include "tst_cli.moc"
