#include "cli.h"

#include "anonymizer.h"
#include "batch.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstdio>

using namespace dicom;

namespace {

QString tr(const char *text, int n = -1) { return QCoreApplication::translate("anon", text, nullptr, n); }

void print(FILE *stream, const QString &text) { fprintf(stream, "%s\n", qPrintable(text)); }
void print(const QJsonObject &object) { fprintf(stdout, "%s", QJsonDocument(object).toJson().constData()); }
int fail(const QString &message) {
    print(stderr, message);
    return 1;
}

struct Command {
    QCommandLineParser parser;
    Command(const QString &name, const QString &description) {
        parser.addHelpOption();
        // The command word stands where the program name usually is, so the
        // parser treats it as such and positional arguments start after it.
        parser.setApplicationDescription(QStringLiteral("anon %1: %2").arg(name, description));
    }
    QString argument(int index) const { return parser.positionalArguments().value(index); }
};

bool loadProfile(const QCommandLineParser &parser, Profile *profile) {
    if (!parser.isSet("profile"))
        return true;
    QString error;
    if (Profile::load(parser.value("profile"), profile, &error))
        return true;
    print(stderr, error);
    return false;
}

int check(const QStringList &arguments) {
    Command command("check", tr("List the PHI left in DICOM files. Exits 1 if any is found."));
    command.parser.addPositionalArgument("path", tr("A DICOM file or a folder of them"), "<path>");
    command.parser.addOption({"profile", tr("Check against this profile instead of the default"), "file"});
    command.parser.addOption({"json", tr("Print the result as JSON")});
    command.parser.process(arguments);
    const QString path = command.argument(0);
    if (path.isEmpty())
        return fail(tr("Name a DICOM file or folder to check."));
    if (!QFileInfo::exists(path))
        return fail(tr("%1 does not exist.").arg(path));
    Profile profile;
    if (!loadProfile(command.parser, &profile))
        return 1;

    QStringList skipped;
    const QStringList inputs = collectInputs(path, &skipped);
    if (inputs.isEmpty())
        return fail(tr("No DICOM files found in %1.").arg(path));

    const Anonymizer anonymizer;
    QJsonArray files;
    int findingCount = 0, errorCount = 0;
    for (const auto &input : inputs) {
        QJsonObject entry{{"path", input}};
        File file;
        QString error;
        if (!read(input, &file, &error, true)) {
            ++errorCount;
            entry.insert("error", error);
            if (!command.parser.isSet("json"))
                print(stderr, QStringLiteral("%1: %2").arg(input, error));
            files << entry;
            continue;
        }
        QJsonArray findings;
        for (const auto &finding : anonymizer.check(file, profile)) {
            ++findingCount;
            // Tags and reasons only: the values are the PHI, and don't belong
            // in a terminal log or an agent's context.
            findings << QJsonObject{{"tag", tagString(finding.tag)}, {"name", finding.name}, {"reason", finding.reason}};
            if (!command.parser.isSet("json"))
                print(stdout, QStringLiteral("%1: %2 %3: %4").arg(input, tagString(finding.tag), finding.name, finding.reason));
        }
        entry.insert("findings", findings);
        files << entry;
    }

    const bool found = findingCount > 0;
    if (command.parser.isSet("json")) {
        print(QJsonObject{{"path", QFileInfo(path).absoluteFilePath()},
                          {"phiFound", found},
                          {"findingCount", findingCount},
                          {"errorCount", errorCount},
                          {"files", files},
                          {"skipped", QJsonArray::fromStringList(skipped)}});
    } else if (!found && !errorCount) {
        print(stdout, tr("No PHI found in the tags of %n files. Pixel data is only checked for known risks; verify the output yourself before sharing it.",
                         int(inputs.size())));
    } else {
        print(stdout, tr("%n findings.", findingCount));
    }
    return found || errorCount ? 1 : 0;
}

int run(const QStringList &arguments) {
    Command command("run", tr("Write anonymized copies of DICOM files into a separate folder."));
    command.parser.addPositionalArgument("input", tr("A DICOM file or a folder of them"), "<input>");
    command.parser.addPositionalArgument("output", tr("The folder to write the copies to"), "<output>");
    command.parser.addOption({"profile", tr("Use this profile instead of the default"), "file"});
    command.parser.addOption({"audit", tr("Write the UID mapping and audit here, outside the output folder"), "file"});
    command.parser.addOption({"json", tr("Print the result as JSON")});
    command.parser.process(arguments);
    const QString input = command.argument(0), output = command.argument(1);
    if (input.isEmpty() || output.isEmpty())
        return fail(tr("Name an input and an output folder: anon run <input> <output>."));
    Profile profile;
    if (!loadProfile(command.parser, &profile))
        return 1;

    Anonymizer anonymizer;
    const RunResult result = anonymizeTree(input, output, command.parser.value("audit"), profile, anonymizer);
    if (!result.error.isEmpty() && result.files.isEmpty()) {
        if (command.parser.isSet("json"))
            print(QJsonObject{{"error", result.error}});
        return fail(result.error);
    }

    QJsonArray files;
    for (const auto &file : result.files) {
        QJsonObject entry{{"input", file.input}, {"changes", file.changes}};
        entry.insert("output", file.output.isEmpty() ? QJsonValue() : QJsonValue(file.output));
        if (!file.error.isEmpty()) {
            entry.insert("error", file.error);
            if (!command.parser.isSet("json"))
                print(stderr, QStringLiteral("%1: %2").arg(file.input, file.error));
        }
        if (!file.warnings.isEmpty())
            entry.insert("warnings", QJsonArray::fromStringList(file.warnings));
        files << entry;
    }
    if (command.parser.isSet("json")) {
        QJsonObject summary{{"output", QFileInfo(output).absoluteFilePath()},
                            {"audit", result.audit.isEmpty() ? QJsonValue() : QJsonValue(result.audit)},
                            {"written", result.written},
                            {"failed", result.failed},
                            {"burnedInRisk", result.risky},
                            {"files", files},
                            {"skipped", QJsonArray::fromStringList(result.skipped)}};
        if (!result.error.isEmpty())
            summary.insert("error", result.error);
        print(summary);
    } else {
        print(stdout, tr("Wrote %n anonymized files to %1.", result.written).arg(QFileInfo(output).absoluteFilePath()));
        if (!result.audit.isEmpty())
            print(stdout, tr("Audit: %1").arg(result.audit));
    }
    if (result.audit.isEmpty() && result.error.isEmpty())
        print(stderr, tr("No --audit given, so the mapping from original to new UIDs was not saved."));
    if (result.risky)
        print(stderr, tr("%n files may show patient details in their pixels; check them before sharing.", result.risky));
    if (!result.error.isEmpty())
        print(stderr, result.error);
    return result.failed || !result.error.isEmpty() ? 1 : 0;
}

int skill(const QStringList &arguments) {
    Command command("skill", tr("Print the agent skill, or install it for your coding agents with: skill install."));
    command.parser.addPositionalArgument("install", tr("Copy to ~/.agents/skills/anon and link into ~/.claude/skills"),
                                         "[install]");
    command.parser.process(arguments);
    QFile bundled(":/skill.md");
    if (!bundled.open(QIODevice::ReadOnly))
        return 1;
    const QByteArray text = bundled.readAll();
    if (command.argument(0).isEmpty()) {
        fputs(text.constData(), stdout);
        return 0;
    }
    if (command.argument(0) != QLatin1String("install"))
        return fail(tr("Use anon skill to print the skill, or anon skill install."));
    const QDir home = QDir::home();
    const QString directory = home.filePath(".agents/skills/anon");
    QSaveFile file(directory + "/SKILL.md");
    file.setDirectWriteFallback(false);
    if (!QDir().mkpath(directory) || !file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
        return fail(tr("Could not write %1").arg(file.fileName()));
    print(stdout, tr("Installed %1").arg(file.fileName()));
    if (!home.exists(".claude"))
        return 0;
    const QString link = home.filePath(".claude/skills/anon");
    const QFileInfo existing(link);
    if (existing.isSymLink())
        QFile::remove(link);
    else if (existing.exists())
        return fail(tr("%1 exists and is not a link; leaving it alone.").arg(link));
    if (!home.mkpath(".claude/skills") || !QFile::link("../../.agents/skills/anon", link))
        return fail(tr("Could not link %1").arg(link));
    print(stdout, tr("Linked %1").arg(link));
    return 0;
}

}

QString cliSummary() {
    return QStringLiteral("Commands:\n"
                          "  open [path]                       Open the window, optionally with a file or folder\n"
                          "  check <path> [--profile p.json]   List PHI left in DICOM files; exits 1 if any\n"
                          "  run <in> <out> [--profile p.json] [--audit audit.json]\n"
                          "                                    Write anonymized copies into <out>\n"
                          "  skill [install]                   Print the agent skill, or install it\n"
                          "\n"
                          "check and run take --json. anon is not a certified de-identification tool;\n"
                          "verify its output before sharing it.");
}

bool isCliCommand(const QString &word) {
    return QStringList{"check", "run", "skill", "help", "--help", "-h", "--version", "-v"}.contains(word);
}

int runCli(const QStringList &arguments) {
    const QString command = arguments.value(1, QStringLiteral("help"));
    if (command == QLatin1String("--version") || command == QLatin1String("-v")) {
        print(stdout, QStringLiteral("anon %1").arg(QCoreApplication::applicationVersion()));
        return 0;
    }
    if (command == QLatin1String("check"))
        return check(arguments.mid(1));
    if (command == QLatin1String("run"))
        return run(arguments.mid(1));
    if (command == QLatin1String("skill"))
        return skill(arguments.mid(1));
    print(stdout, QStringLiteral("anon removes protected health information from DICOM files.\n\n") + cliSummary());
    return 0;
}
