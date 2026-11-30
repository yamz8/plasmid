// Follows Hype's command line (MIT, David Heinemeier Hansson).
#include "cli.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstdio>

#include "enzymes.h"
#include "maplayout.h"
#include "plasmid.h"

namespace {
void print(FILE *stream, const QString &text) { fprintf(stream, "%s\n", qPrintable(text)); }
void print(const QJsonObject &object) { fprintf(stdout, "%s", QJsonDocument(object).toJson().constData()); }
int fail(const QString &message) {
    print(stderr, message);
    return 1;
}

QString strandText(int strand) { return strand > 0 ? "+" : strand < 0 ? "-" : "."; }

struct Command {
    QCommandLineParser parser;
    Command(const QString &name, const QString &description, bool file = true) {
        parser.setApplicationDescription(description);
        parser.addHelpOption();
        parser.addPositionalArgument(name, description, name);
        if (file)
            parser.addPositionalArgument("file", "GenBank (.gb, .gbk), SnapGene (.dna) or FASTA file", "<file>");
        parser.addOption({"json", "Print the result as JSON"});
    }
    bool json() const { return parser.isSet("json"); }
    QString argument(int index) const { return parser.positionalArguments().value(index); }
    // Loads the file, or prints why it can't and returns false.
    bool load(ParseResult *result) const {
        if (argument(1).isEmpty()) {
            print(stderr, "Name a GenBank, SnapGene or FASTA file.");
            return false;
        }
        *result = loadSequenceFile(argument(1));
        if (!result->ok()) {
            for (const auto &problem : result->problems)
                if (problem.error)
                    print(stderr, QStringLiteral("%1:%2: error: %3").arg(argument(1)).arg(problem.line).arg(problem.message));
            return false;
        }
        return true;
    }
};

// Enzymes named with --enzymes, or every built-in one; unknown names fail.
bool chosenEnzymes(const Command &command, QList<Enzyme> *enzymes) {
    if (!command.parser.isSet("enzymes")) {
        *enzymes = commonEnzymes();
        return true;
    }
    for (const auto &name : command.parser.value("enzymes").split(',', Qt::SkipEmptyParts)) {
        const Enzyme *enzyme = findEnzyme(name.trimmed());
        if (!enzyme) {
            QStringList known;
            for (const auto &e : commonEnzymes())
                known << e.name;
            print(stderr, QStringLiteral("Unknown enzyme %1. Known: %2").arg(name.trimmed(), known.join(", ")));
            return false;
        }
        *enzymes << *enzyme;
    }
    return true;
}

QJsonObject featureJson(const Feature &feature, int index) {
    QJsonObject qualifiers;
    for (const auto &q : feature.qualifiers)
        qualifiers.insert(q.key, q.flag ? QJsonValue(true) : QJsonValue(q.value));
    return {{"index", index},
            {"type", feature.type},
            {"label", feature.label()},
            {"start", feature.start()},
            {"end", feature.end()},
            {"strand", strandText(feature.strand)},
            {"length", feature.length()},
            {"location", formatLocation(feature)},
            {"color", feature.color().name()},
            {"qualifiers", qualifiers}};
}

int check(const QStringList &arguments) {
    Command command("check", "Parse a sequence file and report its features and every problem found.");
    command.parser.process(arguments);
    if (command.argument(1).isEmpty())
        return fail("Name a GenBank, SnapGene or FASTA file.");
    const ParseResult result = loadSequenceFile(command.argument(1));
    const Plasmid &plasmid = result.plasmid;
    int errors = 0;
    QJsonArray problems;
    for (const auto &problem : result.problems) {
        errors += problem.error;
        problems << QJsonObject{{"line", problem.line},
                                {"severity", problem.error ? "error" : "warning"},
                                {"message", problem.message}};
    }
    if (command.json()) {
        QJsonArray features;
        for (int i = 0; i < plasmid.features.size(); ++i)
            features << featureJson(plasmid.features[i], i);
        print({{"ok", errors == 0},
               {"file", QFileInfo(command.argument(1)).absoluteFilePath()},
               {"format", plasmid.format},
               {"name", plasmid.name},
               {"length", plasmid.length()},
               {"topology", plasmid.circular ? "circular" : "linear"},
               {"features", features},
               {"problems", problems}});
        return errors ? 1 : 0;
    }
    for (const auto &problem : result.problems)
        print(problem.error ? stderr : stdout, QStringLiteral("%1:%2: %3: %4")
                                                   .arg(command.argument(1))
                                                   .arg(problem.line)
                                                   .arg(problem.error ? "error" : "warning", problem.message));
    if (errors)
        return 1;
    print(stdout, QStringLiteral("%1  %2 bp  %3  %4 features")
                      .arg(plasmid.name)
                      .arg(plasmid.length())
                      .arg(plasmid.circular ? "circular" : "linear")
                      .arg(plasmid.features.size()));
    for (const auto &feature : plasmid.features)
        print(stdout, QStringLiteral("  %1 %2 %3  %4").arg(feature.type, -14).arg(formatLocation(feature), -28)
                          .arg(strandText(feature.strand), feature.label()));
    return 0;
}

int sites(const QStringList &arguments) {
    Command command("sites", "List where restriction enzymes cut, on both strands and across the origin.");
    command.parser.addOption({"enzymes", "Comma-separated enzymes (default: every built-in one)", "names"});
    command.parser.addOption({"single-cutters", "Only enzymes that cut exactly once"});
    command.parser.addOption({"list", "List the built-in enzymes and their sites"});
    command.parser.process(arguments);
    if (command.parser.isSet("list")) {
        QJsonArray list;
        for (const auto &e : commonEnzymes()) {
            list << QJsonObject{{"name", e.name}, {"site", QString::fromLatin1(e.site)},
                                {"topCut", e.topCut}, {"bottomCut", e.bottomCut}};
            if (!command.json())
                print(stdout, QStringLiteral("%1 %2").arg(e.name, -8).arg(QString::fromLatin1(e.site)));
        }
        if (command.json())
            print({{"enzymes", list}});
        return 0;
    }
    QList<Enzyme> enzymes;
    if (!chosenEnzymes(command, &enzymes))
        return 1;
    ParseResult result;
    if (!command.load(&result))
        return 1;
    const Plasmid &plasmid = result.plasmid;
    QJsonArray list;
    for (const auto &enzyme : enzymes) {
        const QList<Cut> cuts = findCuts(plasmid.sequence, plasmid.circular, enzyme);
        if (command.parser.isSet("single-cutters") && cuts.size() != 1)
            continue;
        QJsonArray cutList;
        QStringList positions;
        for (const auto &cut : cuts) {
            cutList << QJsonObject{{"position", cut.position}, {"siteStart", cut.siteStart},
                                   {"strand", strandText(cut.strand)}};
            positions << QString::number(cut.position);
        }
        list << QJsonObject{{"name", enzyme.name}, {"site", QString::fromLatin1(enzyme.site)},
                            {"count", cuts.size()}, {"cuts", cutList}};
        if (!command.json())
            print(stdout, QStringLiteral("%1 %2 %3  %4").arg(enzyme.name, -8).arg(QString::fromLatin1(enzyme.site), -9)
                              .arg(cuts.size(), 3).arg(positions.join(", ")));
    }
    if (command.json())
        print({{"name", plasmid.name},
               {"length", plasmid.length()},
               {"topology", plasmid.circular ? "circular" : "linear"},
               {"enzymes", list}});
    return 0;
}

int render(const QStringList &arguments) {
    Command command("render", "Draw the map to an SVG or PNG file, picked by its suffix.");
    command.parser.addPositionalArgument("output", "File ending in .svg or .png", "<output>");
    command.parser.addOption({"linear", "Draw the linear view"});
    command.parser.addOption({"rotation", "Rotate a circular map clockwise by this many degrees", "degrees", "0"});
    command.parser.addOption({"enzymes", "Comma-separated enzymes to show (default: every built-in one)", "names"});
    command.parser.addOption({"all-cutters", "Show every site, not only enzymes that cut once"});
    command.parser.addOption({"no-sites", "Leave restriction sites off"});
    command.parser.addOption({"width", "PNG width in pixels (default: 3000)", "pixels", "3000"});
    command.parser.process(arguments);
    const QString output = command.argument(2);
    const QString format = QFileInfo(output).suffix().toLower();
    if (format != "svg" && format != "png")
        return fail("Name an output file ending in .svg or .png.");
    const int width = command.parser.value("width").toInt();
    if (width < 200 || width > 20000)
        return fail("Width must be between 200 and 20000 pixels.");
    QList<Enzyme> enzymes;
    if (!chosenEnzymes(command, &enzymes))
        return 1;
    ParseResult result;
    if (!command.load(&result))
        return 1;
    const Plasmid &plasmid = result.plasmid;
    MapOptions options;
    options.linear = command.parser.isSet("linear");
    options.rotation = command.parser.value("rotation").toDouble();
    if (!command.parser.isSet("no-sites"))
        for (const auto &enzyme : enzymes) {
            const QList<Cut> cuts = findCuts(plasmid.sequence, plasmid.circular, enzyme);
            if (!command.parser.isSet("all-cutters") && cuts.size() != 1)
                continue;
            for (const auto &cut : cuts)
                options.sites << MapSite{enzyme.name, cut.position};
        }
    QDir().mkpath(QFileInfo(output).absolutePath());
    QString error;
    if (!exportMap(plasmid, options, output, width, &error))
        return fail(output + ": " + error);
    const MapLayout layout = layoutMap(plasmid, options);
    const double scale = format == "png" ? width / layout.size.width() : 1;
    if (command.json())
        print({{"output", QFileInfo(output).absoluteFilePath()},
               {"format", format},
               {"view", options.linear || !plasmid.circular ? "linear" : "circular"},
               {"width", qRound(layout.size.width() * scale)},
               {"height", qRound(layout.size.height() * scale)},
               {"features", layout.features.size()},
               {"sites", options.sites.size()}});
    else
        print(stdout, "Rendered " + output);
    return 0;
}

// As Hype does: one shared copy, linked into Claude Code, found directly by Codex.
int skill(const QStringList &arguments) {
    Command command("skill", "Print the agent skill, or install it for your coding agents with: skill install.", false);
    command.parser.addPositionalArgument("install", "Copy to ~/.agents/skills/plasmid and link into ~/.claude/skills",
                                         "[install]");
    command.parser.process(arguments);
    QFile bundled(":/skill.md");
    if (!bundled.open(QIODevice::ReadOnly))
        return 1;
    const QByteArray text = bundled.readAll();
    if (command.argument(1).isEmpty()) {
        fputs(text.constData(), stdout);
        return 0;
    }
    if (command.argument(1) != "install")
        return fail("Use plasmid skill to print the skill, or plasmid skill install.");
    const QDir home = QDir::home();
    const QString directory = home.filePath(".agents/skills/plasmid");
    QSaveFile file(directory + "/SKILL.md");
    file.setDirectWriteFallback(false);
    if (!QDir().mkpath(directory) || !file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
        return fail("Could not write " + file.fileName());
    if (!command.json())
        print(stdout, "Installed " + file.fileName());
    QString linked;
    if (home.exists(".claude")) {
        const QString link = home.filePath(".claude/skills/plasmid");
        const QFileInfo existing(link);
        if (existing.isSymLink())
            QFile::remove(link);
        else if (existing.exists())
            return fail(link + " exists and is not a link; leaving it alone.");
        if (!home.mkpath(".claude/skills") || !QFile::link("../../.agents/skills/plasmid", link))
            return fail("Could not link " + link);
        linked = link;
        if (!command.json())
            print(stdout, "Linked " + link);
    }
    if (command.json())
        print({{"skill", file.fileName()}, {"link", linked.isEmpty() ? QJsonValue() : QJsonValue(linked)}});
    return 0;
}

int help(const QStringList &arguments) {
    const QString topic = arguments.value(2);
    if (isCliCommand(topic) && topic != "help")
        return runCli({arguments[0], topic, "--help"});
    print(stdout, "Usage: plasmid <command> [options]\n\n" + cliSummary());
    return 0;
}
} // namespace

QString cliSummary() {
    return "Window:\n"
           "  open [file]                  Open the map window\n\n"
           "Commands that need no display (plasmid help <command> for options):\n"
           "  check <file>                 Parse a GenBank, SnapGene or FASTA file; list features and problems\n"
           "  sites <file>                 List restriction sites (--enzymes EcoRI,BamHI)\n"
           "  render <file> <out.svg|png>  Draw the map (--linear, --enzymes, --all-cutters)\n"
           "  skill [install]              Print the skill for coding agents, or install it\n\n"
           "Every command takes --json, exits 0 on success and 1 on failure, with errors on stderr.";
}

bool isCliCommand(const QString &word) {
    return QStringList{"check", "sites", "render", "skill", "help"}.contains(word);
}

int runCli(const QStringList &arguments) {
    const QString command = arguments.value(1);
    return command == "check"    ? check(arguments)
           : command == "sites"  ? sites(arguments)
           : command == "render" ? render(arguments)
           : command == "skill"  ? skill(arguments)
                                 : help(arguments);
}
