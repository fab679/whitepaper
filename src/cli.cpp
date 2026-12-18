#include "cli.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <cstdio>

#include "exporter.h"
#include "pagerenderer.h"
#include "paperdocument.h"

namespace Cli {

namespace {

const char *kHelp =
    "Paper: write white papers in Markdown and export them.\n"
    "\n"
    "Usage:\n"
    "  whitepaper [open] [file.md]            open the window\n"
    "  whitepaper export <file.md> <out>      write pdf, epub, docx, odt, html, md or txt (from the extension)\n"
    "  whitepaper check <file.md>             page count, headings and what is missing\n"
    "  whitepaper skill install               install the agent skill for this app\n"
    "\n"
    "Options:\n"
    "  --format <id>   export format when the output name has no extension\n"
    "  --json          print the result as JSON on stdout\n"
    "  -h, --help      show this help\n"
    "  -V, --version   show the version\n"
    "\n"
    "Exit status is 0 on success and 1 on any error, with the reason on stderr.\n";

const char *kSkill =
    "---\n"
    "name: whitepaper\n"
    "description: Write and export white papers with Paper, a Markdown editor with page layout. Use when asked to write, lay out, or export a white paper, report, or ebook to PDF, EPUB or Word.\n"
    "---\n"
    "\n"
    "# Paper\n"
    "\n"
    "A document is one Markdown file. Its layout (fonts, page size, title page, per-page styles, image and text layers) lives in\n"
    "the front matter, so the file stays plain Markdown. Do not edit the `paper:` and `layers:` lines by\n"
    "hand unless asked: the app writes them.\n"
    "\n"
    "Markdown extras: `[TOC]` inserts a table of contents, `{pagebreak}` starts a new page,\n"
    "`![caption|60%](image.png)` sets an image to 60% of the text width,\n"
    "`{{#b4232a|text}}` colors a span (plain text inside; put bold outside), and a `{color:#b4232a}` line\n"
    "on its own colors every section until `{/color}`.\n"
    "\n"
    "Pages: single pages can carry their own colors, header and background image; images can sit in\n"
    "drawn frames (rectangle, rounded, ellipse) with borders; the title page has its own text color\n"
    "and sizes. All of that lives in the front matter; the app writes it.\n"
    "\n"
    "Commands (no display needed, all take `--json`, exit 0 or 1):\n"
    "\n"
    "- `whitepaper check file.md` shows pages, words, headings with their pages, and missing images or fonts.\n"
    "- `whitepaper export file.md out.pdf` writes PDF, EPUB, DOCX, ODT, HTML, Markdown or plain text,\n"
    "  chosen by the output extension.\n"
    "\n"
    "Run `whitepaper check` after every change and fix what it reports before exporting.\n";

struct Options {
    QStringList positional;
    QString format;
    bool json = false;
};

Options parseOptions(const QStringList &args) {
    Options o;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--json"))
            o.json = true;
        else if (args[i] == QLatin1String("--format") && i + 1 < args.size())
            o.format = args[++i];
        else
            o.positional << args[i];
    }
    return o;
}

int fail(const Options &o, const QString &message) {
    if (o.json)
        fprintf(stdout, "%s\n", QJsonDocument(QJsonObject{{"ok", false}, {"error", message}}).toJson(QJsonDocument::Compact).constData());
    fprintf(stderr, "whitepaper: %s\n", qPrintable(message));
    return 1;
}

bool read(const QString &path, PaperDocument::Parsed *out, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot read %1").arg(path);
        return false;
    }
    *out = PaperDocument::parse(QString::fromUtf8(file.readAll()));
    return true;
}

int check(const Options &o) {
    if (o.positional.isEmpty())
        return fail(o, QStringLiteral("usage: whitepaper check <file.md>"));
    PaperDocument::Parsed parsed;
    QString error;
    if (!read(o.positional.first(), &parsed, &error))
        return fail(o, error);

    PageRenderer renderer;
    renderer.build({parsed.body, parsed.settings, parsed.layers, QFileInfo(o.positional.first()).absolutePath()});

    QJsonArray headings;
    for (const auto &h : renderer.headings())
        headings.append(QJsonObject{{"level", h.level}, {"title", h.title}, {"page", h.page}});
    QJsonArray missing = QJsonArray::fromStringList(renderer.missingImages());
    QJsonArray fonts;
    const QStringList families = QFontDatabase::families();
    for (const char *key : {"bodyFont", "headingFont"})
        if (!families.contains(parsed.settings.value(key).toString()))
            fonts.append(parsed.settings.value(key).toString());

    const bool clean = missing.isEmpty() && fonts.isEmpty();
    if (o.json) {
        QJsonObject out{{"ok", clean}, {"pages", renderer.pageCount()}, {"words", renderer.wordCount()},
                        {"headings", headings}, {"missingImages", missing}, {"missingFonts", fonts},
                        {"layers", int(parsed.layers.size())}};
        fprintf(stdout, "%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
    } else {
        printf("%d pages, %d words, %lld layers\n", renderer.pageCount(), renderer.wordCount(), qint64(parsed.layers.size()));
        for (const auto &h : renderer.headings())
            printf("%s%s  (page %d)\n", qPrintable(QString(2 * (h.level - 1), QLatin1Char(' '))), qPrintable(h.title), h.page);
    }
    for (const QVariant &m : missing.toVariantList())
        fprintf(stderr, "whitepaper: image not found: %s\n", qPrintable(m.toString()));
    for (const QVariant &f : fonts.toVariantList())
        fprintf(stderr, "whitepaper: font not installed: %s\n", qPrintable(f.toString()));
    return clean ? 0 : 1;
}

int exportFile(const Options &o) {
    if (o.positional.size() < 2)
        return fail(o, QStringLiteral("usage: whitepaper export <file.md> <out>"));
    PaperDocument::Parsed parsed;
    QString error;
    if (!read(o.positional[0], &parsed, &error))
        return fail(o, error);
    const QString out = o.positional[1];
    QString format = o.format.isEmpty() ? QFileInfo(out).suffix().toLower() : o.format;
    if (format == QLatin1String("markdown"))
        format = QStringLiteral("md");
    bool known = false;
    for (const auto &f : Exporter::formats())
        known = known || f.id == format;
    if (!known)
        return fail(o, QStringLiteral("unknown format '%1' (use pdf, epub, docx, odt, html, md or txt)").arg(format));

    const Exporter::Result result = Exporter::exportDocument(
        {parsed.body, parsed.settings, parsed.layers, QFileInfo(o.positional[0]).absolutePath()}, format, out);
    if (!result.ok)
        return fail(o, result.error);
    if (o.json) {
        QJsonObject json{{"ok", true}, {"output", QFileInfo(out).absoluteFilePath()},
                         {"warnings", QJsonArray::fromStringList(result.warnings)}};
        fprintf(stdout, "%s\n", QJsonDocument(json).toJson(QJsonDocument::Compact).constData());
    } else {
        printf("wrote %s\n", qPrintable(out));
    }
    for (const QString &w : result.warnings)
        fprintf(stderr, "whitepaper: image not found: %s\n", qPrintable(w));
    return 0;
}

int skill(const Options &o) {
    if (o.positional.isEmpty() || o.positional.first() != QLatin1String("install"))
        return fail(o, QStringLiteral("usage: whitepaper skill install"));
    // One skill for every agent, in the shared skills folder.
    const QString dir = QDir::homePath() + QStringLiteral("/.agents/skills/whitepaper");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/SKILL.md"));
    if (!file.open(QIODevice::WriteOnly) || file.write(kSkill) < 0)
        return fail(o, QStringLiteral("cannot write %1").arg(file.fileName()));
    if (o.json)
        fprintf(stdout, "%s\n", QJsonDocument(QJsonObject{{"ok", true}, {"path", file.fileName()}}).toJson(QJsonDocument::Compact).constData());
    else
        printf("installed %s\n", qPrintable(file.fileName()));
    return 0;
}

} // namespace

bool isCommand(const QStringList &arguments) {
    if (arguments.size() < 2)
        return false;
    static const QStringList commands = {"export", "check", "skill", "--help", "-h", "--version", "-V"};
    return commands.contains(arguments[1]);
}

int run(const QStringList &arguments) {
    const QString command = arguments.value(1);
    if (command == QLatin1String("--help") || command == QLatin1String("-h")) {
        fputs(kHelp, stdout);
        return 0;
    }
    if (command == QLatin1String("--version") || command == QLatin1String("-V")) {
        printf("whitepaper %s\n", qPrintable(QCoreApplication::applicationVersion()));
        return 0;
    }
    const Options options = parseOptions(arguments.mid(2));
    if (command == QLatin1String("check"))
        return check(options);
    if (command == QLatin1String("export"))
        return exportFile(options);
    return skill(options);
}

} // namespace Cli
