#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>

#include "backend.h"
#include "exporter.h"
#include "markdown.h"
#include "markdownhighlighter.h"
#include "pagerenderer.h"
#include "pageview.h"
#include "paperdocument.h"
#include "tabmanager.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A picker that never shows a dialog; the test answers it.
class FakePicker : public FilePicker {
public:
    using FilePicker::FilePicker;
    void openDocument() override { ++opens; }
    void openImage(int tag) override { lastTag = tag; ++imageAsks; }
    void saveDocument(const QUrl &url) override { suggestedSave = url; }
    void exportFile(const QUrl &url, const QString &label, const QStringList &patterns) override {
        suggestedExport = url;
        exportLabel = label;
        exportPatterns = patterns;
    }
    int opens = 0, imageAsks = 0, lastTag = -1;
    QUrl suggestedSave, suggestedExport;
    QString exportLabel;
    QStringList exportPatterns;
};

void typeInto(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

QString longDocument(int sections) {
    QString md = "# Report\n\n[TOC]\n\n";
    for (int i = 1; i <= sections; ++i) {
        md += QString("## Section %1\n\n").arg(i);
        for (int p = 0; p < 6; ++p)
            md += "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut "
                  "labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation ullamco.\n\n";
    }
    return md;
}

} // namespace

class PaperTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }


    // ---- Markdown for the exporters -------------------------------------------

    void markdownParsesBlocksAndInlines() {
        const auto blocks = Markdown::parse("# Title\n\nSome **bold** and *italic* and `code` text.\n\n- one\n  - nested\n- two\n\n"
                                            "1. first\n2. second\n\n> quoted\n\n---\n\n[TOC]\n\n{pagebreak}\n\n"
                                            "| A | B |\n|:--|--:|\n| 1 | 2 |\n\n![cap|60%](pic.png)\n");
        QStringList kinds;
        for (const auto &b : blocks)
            kinds << QString::number(b.type);
        using B = Markdown::Block;
        QCOMPARE(blocks[0].type, B::Heading);
        QCOMPARE(blocks[1].type, B::Paragraph);
        QVERIFY(blocks[1].runs[1].bold);
        QVERIFY(blocks[1].runs[3].italic);
        QVERIFY(blocks[1].runs[5].code);
        QCOMPARE(blocks[2].type, B::List);
        QCOMPARE(blocks[2].items.size(), 3);
        QCOMPARE(blocks[2].items[1].depth, 1);
        QCOMPARE(blocks[3].items[1].number, 2);
        QCOMPARE(blocks[4].type, B::Quote);
        QCOMPARE(blocks[5].type, B::Rule);
        QCOMPARE(blocks[6].type, B::Toc);
        QCOMPARE(blocks[7].type, B::PageBreak);
        QCOMPARE(blocks[8].type, B::Table);
        QCOMPARE(blocks[8].aligns[1], Qt::AlignRight);
        QCOMPARE(blocks[9].type, B::Figure);
        QCOMPARE(blocks[9].widthPercent, 60);
        QCOMPARE(blocks[9].caption, QString("cap"));

        // snake_case isn't italic, and a lone star isn't either.
        const auto plain = Markdown::parseInline("a snake_case_name and 2 * 3");
        QCOMPARE(plain.size(), 1);
    }

    void markdownWritesNestedListsAsValidXml() {
        const auto blocks = Markdown::parse("- a\n  - b\n    - c\n  - d\n- e\n");
        const QString html = Markdown::toHtml(blocks, {});
        QCOMPARE(html.count("<ul>"), html.count("</ul>"));
        QCOMPARE(html.count("<li>"), html.count("</li>"));
        QCOMPARE(html.count("<li>"), 5);
        QVERIFY(html.contains("c</li></ul></li>"));
    }

    // ---- the file format ---------------------------------------------------------

    void settingsRideInTheFrontMatterAndNothingElseChanges() {
        QVariantMap settings = PaperDocument::defaultSettings();
        QCOMPARE(PaperDocument::serialize("# Hi\n", settings, {}), QString("# Hi\n"));   // a plain file stays plain

        settings["columns"] = 2;
        settings["title"] = "My paper";
        QVariantList layers{PaperDocument::defaultLayer("text")};
        const QString file = PaperDocument::serialize("Body\n", settings, layers, {"tags: a, b"});
        QVERIFY(file.startsWith("---\ntitle: My paper\n"));
        QVERIFY(file.contains("tags: a, b"));

        const auto parsed = PaperDocument::parse(file);
        QCOMPARE(parsed.body, QString("Body\n"));
        QCOMPARE(parsed.settings["columns"].toInt(), 2);
        QCOMPARE(parsed.settings["title"].toString(), QString("My paper"));
        QCOMPARE(parsed.layers.size(), 1);
        QCOMPARE(parsed.extra, QStringList{"tags: a, b"});
        // Out-of-range values are clamped, not trusted.
        QVariantMap wild{{"columns", 99}, {"margin", -4}, {"accent", "not a color"}};
        const auto fixed = PaperDocument::normalized(wild);
        QCOMPARE(fixed["columns"].toInt(), 3);
        QVERIFY(fixed["margin"].toDouble() >= 8);
        QCOMPARE(fixed["accent"].toString(), PaperDocument::defaultSettings()["accent"].toString());
    }

    // ---- pages ---------------------------------------------------------------------

    void layersChoosePages() {
        QVariantMap layer{{"pages", "odd"}};
        QVERIFY(PageRenderer::layerApplies(layer, 1, 5));
        QVERIFY(!PageRenderer::layerApplies(layer, 2, 5));
        layer["pages"] = "not-first";
        QVERIFY(!PageRenderer::layerApplies(layer, 1, 5));
        QVERIFY(PageRenderer::layerApplies(layer, 2, 5));
        layer["pages"] = "2, 4-5";
        QVERIFY(PageRenderer::layerApplies(layer, 4, 9));
        QVERIFY(PageRenderer::layerApplies(layer, 5, 9));
        QVERIFY(!PageRenderer::layerApplies(layer, 3, 9));
        layer["pages"] = "last";
        QVERIFY(PageRenderer::layerApplies(layer, 9, 9));
    }

    void rendererPaginatesAndNumbersTheContents() {
        Snapshot snap{longDocument(12), PaperDocument::defaultSettings(), {}, {}};
        PageRenderer one;
        one.build(snap);
        QVERIFY(one.pageCount() >= 4);
        QCOMPARE(one.headings().size(), 13);
        // Headings land on later pages as the text grows, and never go backwards.
        int last = 0;
        for (const auto &h : one.headings()) {
            QVERIFY(h.page >= last);
            last = h.page;
        }
        QVERIFY(one.headings().last().page > 1);
        QVERIFY(one.headings().last().page <= one.pageCount());

        snap.settings["columns"] = 2;
        PageRenderer two;
        two.build(snap);
        // Half the width means about twice the lines, in half as many pages.
        QVERIFY(two.document()->pageSize().width() < one.document()->pageSize().width() * 0.6);
        QVERIFY(qAbs(two.pageCount() - one.pageCount()) <= 2);

        snap.settings["columns"] = 1;
        snap.settings["titlePage"] = true;
        PageRenderer titled;
        titled.build(snap);
        QCOMPARE(titled.headings().first().page, one.headings().first().page + 1);
        QVERIFY(titled.pageCount() >= one.pageCount());

        snap.settings["titlePage"] = false;
        snap.settings["chapterBreaks"] = true;
        snap.body = "# One\n\ntext\n\n# Two\n\ntext\n\n# Three\n\ntext\n";
        PageRenderer chapters;
        chapters.build(snap);
        QCOMPARE(chapters.pageCount(), 3);
        QCOMPARE(chapters.headings()[2].page, 3);
    }

    void pageBreakStartsAPageWithoutAGhostPage() {
        Snapshot snap{"one\n\n{pagebreak}\n\ntwo\n\n\\pagebreak\n\nthree\n", PaperDocument::defaultSettings(), {}, {}};
        PageRenderer r;
        r.build(snap);
        QCOMPARE(r.pageCount(), 3);
    }

    void missingImagesAreReportedNotFatal() {
        Snapshot snap{"![x](nope.png)\n", PaperDocument::defaultSettings(),
                      {QVariantMap{{"kind", "image"}, {"source", "gone.jpg"}}}, QDir::tempPath()};
        PageRenderer r;
        r.build(snap);
        QVERIFY(r.missingImages().contains("nope.png"));
        QVERIFY(r.missingImages().contains("gone.jpg"));
        QVERIFY(r.pageCount() >= 1);
    }

    void aBlendedLayerMakesItsPageRaster() {
        Snapshot snap{"text\n", PaperDocument::defaultSettings(),
                      {QVariantMap{{"kind", "text"}, {"text", "X"}, {"blend", "multiply"}, {"pages", "1"}}}, {}};
        PageRenderer r;
        r.build(snap);
        QVERIFY(r.pageNeedsRaster(0));
        const QImage page = r.renderPage(0, 0.5);
        QCOMPARE(page.width(), int(std::ceil(r.pageSize().width() * 0.5)));
        QCOMPARE(page.pixelColor(2, 2), QColor("#ffffff"));   // paper, not black
    }

    void layersHaveFramesFitsAndShapes() {
        const QVariantMap layer = PaperDocument::defaultLayer("image");
        QCOMPARE(layer["h"].toDouble(), 0.0);
        QCOMPARE(layer["fit"].toString(), QString("cover"));
        QCOMPARE(layer["cropX"].toDouble(), 0.5);
        QCOMPARE(layer["zoom"].toDouble(), 1.0);
        QCOMPARE(layer["frame"].toString(), QString("rect"));
        QVariantMap wild{{"kind", "image"}, {"h", 99}, {"fit", "nope"}, {"frame", "star"},
                         {"cropX", -1}, {"zoom", 9}, {"border", 99}, {"borderColor", "nope"}};
        const auto fixed = PaperDocument::normalizedLayer(wild);
        QCOMPARE(fixed["h"].toDouble(), 3.0);
        QCOMPARE(fixed["fit"].toString(), QString("cover"));
        QCOMPARE(fixed["frame"].toString(), QString("rect"));
        QCOMPARE(fixed["cropX"].toDouble(), 0.0);
        QCOMPARE(fixed["zoom"].toDouble(), 4.0);
        QCOMPARE(fixed["border"].toDouble(), 24.0);
        QCOMPARE(fixed["borderColor"].toString(), QString("#000000"));
    }

    void framedLayersKeepTheirBoxAndPaint() {
        QTemporaryDir dir;
        QImage picture(100, 50, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(dir.path() + "/pic.png"));
        const QVariantMap framed = PaperDocument::normalizedLayer(
            {{"kind", "image"}, {"source", "pic.png"}, {"x", 0.1}, {"y", 0.1}, {"w", 0.5}, {"h", 0.25},
             {"fit", "contain"}, {"frame", "ellipse"}, {"border", 2.0}, {"borderColor", "#ff0000"}});
        PageRenderer r;
        r.build({"text\n", PaperDocument::defaultSettings(), {framed}, dir.path()});
        const QRectF box = r.layerBox(framed);
        QCOMPARE(box.width(), r.pageSize().width() * 0.5);
        QCOMPARE(box.height(), r.pageSize().height() * 0.25);
        // Letterboxed: the wide picture fills the width but not the height.
        const QRectF dest = r.layerImageDest(framed);
        QVERIFY(qAbs(dest.width() - box.width()) < 0.01);
        QVERIFY(dest.height() < box.height());
        QVERIFY(r.renderPage(0, 0.5).width() > 0);

        // A frame stands even while its picture is missing.
        const QVariantMap missing = PaperDocument::normalizedLayer(
            {{"kind", "image"}, {"source", "gone.png"}, {"w", 0.4}, {"h", 0.3}});
        PageRenderer m;
        m.build({"text\n", PaperDocument::defaultSettings(), {missing}, dir.path()});
        QVERIFY(!m.layerBox(missing).isEmpty());
        QVERIFY(m.missingImages().contains("gone.png"));
        QVERIFY(m.renderPage(0, 0.5).width() > 0);
    }

    void sectionColorsPaintTextEverywhere() {
        // The pages: markers are gone, colors stay.
        Snapshot snap{"A {{#ff0000|red}} word.\n\n{color:#0000ff}\n\n## Blue head\n\nBody.\n\n{/color}\n",
                      PaperDocument::defaultSettings(), {}, {}};
        PageRenderer r;
        r.build(snap);
        QTextDocument *doc = r.document();
        const QString plain = doc->toPlainText();
        QVERIFY(!plain.contains("{{#"));
        QVERIFY(!plain.contains("{color"));
        QVERIFY(plain.contains("red"));
        auto colorOf = [&](const QString &needle) {
            for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
                for (auto it = b.begin(); !it.atEnd(); ++it)
                    if (it.fragment().text() == needle)
                        return it.fragment().charFormat().foreground().color();
            return QColor();
        };
        QCOMPARE(colorOf("red"), QColor("#ff0000"));
        QCOMPARE(colorOf("Blue head"), QColor("#0000ff"));
        QCOMPARE(r.headings().size(), 1);
        QCOMPARE(r.headings().first().title, QString("Blue head"));

        // A colored heading stays a heading, at heading size, on every level.
        PageRenderer h;
        h.build({"# {{#ff0000|Red head}}\n\n### {{#ff0000|Small head}}\n", PaperDocument::defaultSettings(), {}, {}});
        QCOMPARE(h.headings().size(), 2);
        QCOMPARE(h.headings()[0].title, QString("Red head"));
        QCOMPARE(h.headings()[1].title, QString("Small head"));
        QSet<QString> seen;
        for (QTextBlock b = h.document()->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QString text = it.fragment().text();
                if (text != QString("Red head") && text != QString("Small head"))
                    continue;
                seen << text;
                QCOMPARE(it.fragment().charFormat().foreground().color(), QColor("#ff0000"));
                QCOMPARE(it.fragment().charFormat().fontPointSize(),
                         text == QString("Red head") ? 11.0 * 2.0 : 11.0 * 1.3);
            }
        QCOMPARE(seen.size(), 2);

        // The exporters read the same markers.
        const auto blocks = Markdown::parse("A {{#ff0000|red}} word.\n\n{color:#0000ff}\n\nText.\n\n{/color}\n");
        QCOMPARE(blocks[0].runs[1].color, QString("#ff0000"));
        const QString html = Markdown::toHtml(blocks, {});
        QVERIFY(html.contains("<span style=\"color:#ff0000\">red</span>"));
        QVERIFY(html.contains("<span style=\"color:#0000ff\">Text.</span>"));
    }

    void titlePageHasItsOwnColorsAndSizes() {
        QCOMPARE(PaperDocument::defaultSettings()["titleColor"].toString(), QString());
        QCOMPARE(PaperDocument::defaultSettings()["titleSize"].toDouble(), 38.0);
        const auto fixed = PaperDocument::normalized({{"titleColor", "nope"}, {"titleSize", 999}});
        QCOMPARE(fixed["titleColor"].toString(), QString());
        QCOMPARE(fixed["titleSize"].toDouble(), 96.0);

        QVariantMap s = PaperDocument::defaultSettings();
        s["titlePage"] = true;
        s["title"] = "Book";
        s["subtitle"] = "Sub";
        s["author"] = "Me";
        s["titleColor"] = "#b4232a";
        s["titleSize"] = 48.0;
        s["subtitleSize"] = 20.0;
        s["authorSize"] = 14.0;
        Snapshot snap{"# Hi\n", PaperDocument::normalized(s), {}, {}};
        PageRenderer r;
        r.build(snap);
        QCOMPARE(r.pageCount(), 2);
        QVERIFY(r.renderPage(0, 1.0).width() > 0);

        // The web title page carries the color and the sizes.
        QTemporaryDir dir;
        QVERIFY(Exporter::exportDocument(snap, "html", dir.path() + "/t.html").ok);
        QFile html(dir.path() + "/t.html");
        QVERIFY(html.open(QIODevice::ReadOnly));
        const QString page = QString::fromUtf8(html.readAll());
        QVERIFY(page.contains("<h1 style=\"color:#b4232a;font-size:48pt;\">Book</h1>"));
        QVERIFY(page.contains("font-size:20pt"));
        QVERIFY(page.contains("font-size:14pt"));

        // Defaults leave the title markup untouched.
        Snapshot plain{"# Hi\n", PaperDocument::defaultSettings(), {}, {}};
        plain.settings["titlePage"] = true;
        plain.settings["title"] = "Book";
        plain.settings["subtitle"] = "Sub";
        QVERIFY(Exporter::exportDocument(plain, "html", dir.path() + "/p.html").ok);
        QFile bare(dir.path() + "/p.html");
        QVERIFY(bare.open(QIODevice::ReadOnly));
        const QString usual = QString::fromUtf8(bare.readAll());
        QVERIFY(usual.contains("<h1>Book</h1>"));
        QVERIFY(!usual.contains("font-size:38pt"));
    }

    void pageBackgroundImagesPaintBehindText() {
        QTemporaryDir dir;
        QImage picture(60, 40, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(dir.path() + "/bg.png"));
        QVariantMap settings = PaperDocument::defaultSettings();
        settings["pageStyles"] = QVariantList{PaperDocument::normalizedPageStyle(
            {{"pages", "1"}, {"background", "bg.png"}, {"backgroundDim", 0.5}})};
        PageRenderer r;
        r.build({"one\n\n{pagebreak}\n\ntwo\n", PaperDocument::normalized(settings), {}, dir.path()});
        QCOMPARE(r.pageCount(), 2);
        QCOMPARE(r.pageStyle(1).value("background").toString(), QString("bg.png"));
        QCOMPARE(r.pageStyle(2).value("background").toString(), QString());
        QVERIFY(r.missingImages().isEmpty());
        const QImage first = r.renderPage(0, 0.25);
        // Blue picture veiled halfway toward white paper: light blue, not paper white.
        const QColor middle = first.pixelColor(first.width() / 2, first.height() / 2);
        QVERIFY(middle.blue() > 200);
        QVERIFY(middle.red() > 100 && middle.red() < 200);
        QCOMPARE(r.renderPage(1, 0.25).pixelColor(2, 2), QColor("#ffffff"));

        PageRenderer missing;
        QVariantMap badSettings = PaperDocument::defaultSettings();
        badSettings["pageStyles"] = QVariantList{PaperDocument::normalizedPageStyle(
            {{"pages", "1"}, {"background", "gone.png"}})};
        missing.build({"text\n", PaperDocument::normalized(badSettings), {}, dir.path()});
        QVERIFY(missing.missingImages().contains("gone.png"));
        QVERIFY(missing.renderPage(0, 0.25).width() > 0);
    }

    void pageStylesGivePagesTheirOwnLook() {
        QVariantMap settings = PaperDocument::defaultSettings();
        settings["pageStyles"] = QVariantList{PaperDocument::normalizedPageStyle(
            {{"pages", "2"}, {"pageColor", "#111111"}, {"textColor", "#eeeeee"}, {"accent", "#ff0000"}})};
        PageRenderer r;
        r.build({"one\n\n{pagebreak}\n\ntwo\n", PaperDocument::normalized(settings), {}, {}});
        QCOMPARE(r.pageCount(), 2);
        QCOMPARE(r.pageStyle(1).value("pageColor").toString(), settings["pageColor"].toString());
        QCOMPARE(r.pageStyle(2).value("pageColor").toString(), QString("#111111"));
        QCOMPARE(r.pageStyle(2).value("textColor").toString(), QString("#eeeeee"));
        // The text sitting on page 2 wears the page's color; page 1 keeps the document's.
        auto colorOf = [&](const QString &needle) {
            for (QTextBlock b = r.document()->begin(); b.isValid(); b = b.next())
                for (auto it = b.begin(); !it.atEnd(); ++it)
                    if (it.fragment().text() == needle)
                        return it.fragment().charFormat().foreground().color();
            return QColor();
        };
        QCOMPARE(colorOf("one"), QColor(settings["textColor"].toString()));
        QCOMPARE(colorOf("two"), QColor("#eeeeee"));
        QVERIFY(r.renderPage(0, 0.5).width() > 0);
        QVERIFY(r.renderPage(1, 0.5).width() > 0);
    }

    // ---- exports ---------------------------------------------------------------------

    void exportsWriteWellFormedFiles() {
        QTemporaryDir dir;
        QImage picture(40, 30, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(dir.path() + "/pic.png"));
        Snapshot snap{"# Book\n\n[TOC]\n\n## Part\n\nText with **bold** and ![pic|50%](pic.png).\n\n| a | b |\n|---|---|\n| 1 | 2 |\n",
                      PaperDocument::defaultSettings(), {}, dir.path()};
        snap.settings["titlePage"] = true;
        snap.settings["title"] = "Book";

        for (const auto &format : Exporter::formats()) {
            const QString path = dir.path() + "/out." + format.extension;
            const auto result = Exporter::exportDocument(snap, format.id, path);
            QVERIFY2(result.ok, qPrintable(format.id + ": " + result.error));
            QVERIFY2(result.warnings.isEmpty(), qPrintable(format.id));
            QVERIFY2(QFileInfo(path).size() > 20, qPrintable(format.id));
        }
        QFile pdf(dir.path() + "/out.pdf");
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QVERIFY(pdf.readAll().startsWith("%PDF-"));

        // An EPUB opens with a stored "mimetype" entry, first, as the format requires.
        QFile epub(dir.path() + "/out.epub");
        QVERIFY(epub.open(QIODevice::ReadOnly));
        const QByteArray bytes = epub.readAll();
        QVERIFY(bytes.startsWith("PK\x03\x04"));
        QCOMPARE(bytes.mid(30, 8), QByteArray("mimetype"));
        QCOMPARE(bytes.mid(38, 20), QByteArray("application/epub+zip"));
        QVERIFY(bytes.contains("OEBPS/nav.xhtml"));
        QVERIFY(bytes.contains("images/img-1.png"));

        QFile docx(dir.path() + "/out.docx");
        QVERIFY(docx.open(QIODevice::ReadOnly));
        const QByteArray word = docx.readAll();
        QVERIFY(word.contains("word/document.xml"));
        QVERIFY(word.contains("word/media/image1.png"));
        QVERIFY(word.contains("<w:tbl>"));

        QFile html(dir.path() + "/out.html");
        QVERIFY(html.open(QIODevice::ReadOnly));
        const QString page = QString::fromUtf8(html.readAll());
        QVERIFY(page.contains("<h2 id=\"sec-1\">Part</h2>"));
        QVERIFY(page.contains("data:image/png;base64,"));
        QVERIFY(page.contains("<a href=\"#sec-1\">Part</a>"));

        const QString md = Exporter::expandedMarkdown("# A\n\n[TOC]\n\n## B\n");
        QVERIFY(!md.contains("[TOC]"));
        QVERIFY(md.contains("- A"));
        QVERIFY(md.contains("  - B"));
    }

    void exportingMissingImagesWarns() {
        QTemporaryDir dir;
        Snapshot snap{"![x](nope.png)\n", PaperDocument::defaultSettings(), {}, dir.path()};
        const auto result = Exporter::exportDocument(snap, "epub", dir.path() + "/a.epub");
        QVERIFY(result.ok);
        QCOMPARE(result.warnings, QStringList{"nope.png"});
        const auto bad = Exporter::exportDocument(snap, "pdf", "/nonexistent-folder/a.pdf");
        QVERIFY(!bad.ok);
    }

    // ---- the document in the app ---------------------------------------------------------

    void backendTracksUnsavedChangesAndSavesAtomically() {
        QTemporaryDir dir;
        auto *picker = new FakePicker;
        Backend backend(picker);
        QVERIFY(!backend.dirty());
        backend.setText("# Changed\n");
        QVERIFY(backend.dirty());

        QString error;
        QVERIFY(backend.saveFile(dir.path() + "/doc.md", &error));
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.fileName(), QString("doc.md"));
        QFile file(dir.path() + "/doc.md");
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()), QString("# Changed\n"));   // no front matter for a plain document

        // Typing the same text back is not a change; a setting is.
        backend.setText("# Changed\n");
        QVERIFY(!backend.dirty());
        backend.set("columns", 2);
        QVERIFY(backend.dirty());
        backend.set("columns", 1);
        QVERIFY(!backend.dirty());

        QVERIFY(!backend.saveFile("/nonexistent-folder/doc.md", &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!backend.loadFile(dir.path() + "/missing.md", &error));
    }

    void backendKeepsLayersAndRelativeImagePaths() {
        QTemporaryDir dir;
        QImage logo(100, 50, QImage::Format_RGB32);
        logo.fill(Qt::blue);
        QVERIFY(logo.save(dir.path() + "/logo.png"));
        auto *picker = new FakePicker;
        Backend backend(picker);
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));

        // Adding an image asks the picker, remembers where it was wanted, and places it there.
        backend.addImageLayer(0.25, 0.75, 2);
        QCOMPARE(picker->lastTag, 1);
        emit picker->imageSelected(QUrl::fromLocalFile(dir.path() + "/logo.png"), 1);
        QCOMPARE(backend.layers().size(), 1);
        const QVariantMap layer = backend.layers().first().toMap();
        QCOMPARE(layer["source"].toString(), QString("logo.png"));   // relative: the folder can move
        QCOMPARE(layer["pages"].toString(), QString("2"));
        const double centreX = layer["x"].toDouble() + layer["w"].toDouble() / 2;
        QVERIFY(qAbs(centreX - 0.25) < 0.01);
        QCOMPARE(backend.selectedLayer(), 0);
        QVERIFY(backend.dirty());
        QCOMPARE(backend.layerNames(), QStringList{"logo.png"});

        backend.setLayer(0, "opacity", 0.4);
        backend.setLayer(0, "blend", "multiply");
        backend.moveLayer(0, 0.1, -0.05);
        QCOMPARE(backend.layers().first().toMap()["blend"].toString(), QString("multiply"));
        QVERIFY(qAbs(backend.layers().first().toMap()["opacity"].toDouble() - 0.4) < 1e-9);

        // A click on the layer finds it; a click beside it doesn't.
        backend.flush();
        QCOMPARE(backend.layerAt(1, 0.3, 0.7), 0);
        QCOMPARE(backend.layerAt(1, 0.95, 0.02), -1);
        QCOMPARE(backend.layerAt(0, 0.3, 0.7), -1);   // it is only on page 2

        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));
        Backend again(new FakePicker);
        QVERIFY(again.loadFile(dir.path() + "/doc.md"));
        QCOMPARE(again.layers().size(), 1);
        QCOMPARE(again.layers().first().toMap()["blend"].toString(), QString("multiply"));
        QVERIFY(!again.dirty());

        backend.removeLayer(0);
        QCOMPARE(backend.layers().size(), 0);
        QCOMPARE(backend.selectedLayer(), -1);
    }

    void backendInsertsAnImageIntoTheText() {
        QTemporaryDir dir;
        auto *picker = new FakePicker;
        Backend backend(picker);
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));
        QSignalSpy spy(&backend, &Backend::insertRequested);
        backend.insertImage();
        QCOMPARE(picker->lastTag, 0);
        emit picker->imageSelected(QUrl::fromLocalFile(dir.path() + "/figs/chart one.png"), 0);
        QCOMPARE(spy.count(), 1);
        QVERIFY(spy.first().first().toString().contains("![chart one](<figs/chart one.png>)"));
    }

    void backendExportsInTheBackgroundAndSaysSo() {
        QTemporaryDir dir;
        auto *picker = new FakePicker;
        Backend backend(picker);
        QSignalSpy messages(&backend, &Backend::message);
        backend.exportAs("html");
        QCOMPARE(picker->exportPatterns, QStringList{"*.html"});
        QVERIFY(picker->suggestedExport.toLocalFile().endsWith(".html"));
        emit picker->exportSelected(QUrl::fromLocalFile(dir.path() + "/out"));   // no extension: it is added
        QVERIFY(backend.exporting());
        QTRY_VERIFY(!backend.exporting());
        QCOMPARE(messages.count(), 1);
        QVERIFY(!messages.first().at(1).toBool());
        QVERIFY(QFileInfo::exists(dir.path() + "/out.html"));

        messages.clear();
        emit picker->exportSelected(QUrl::fromLocalFile("/nonexistent-folder/out.html"));
        QTRY_VERIFY(!backend.exporting());
        QCOMPARE(messages.count(), 1);
        QVERIFY(messages.first().at(1).toBool());   // the failure is said, not swallowed
    }

    void outlineKnowsLinesAndPages() {
        Backend backend(new FakePicker);
        backend.setText("# One\n\n```\n# not a heading\n```\n\n## Two\n");
        backend.flush();
        const auto outline = backend.outline();
        QCOMPARE(outline.size(), 2);
        QCOMPARE(outline[1].toMap()["line"].toInt(), 6);
        QCOMPARE(outline[1].toMap()["page"].toInt(), 1);
    }

    void outlineHidesColorMarkers() {
        Backend backend(new FakePicker);
        backend.setText("# {{#ff0000|Red}} head\n");
        backend.flush();
        QCOMPARE(backend.outline().size(), 1);
        QCOMPARE(backend.outline().first().toMap()["title"].toString(), QString("Red head"));
    }

    void backendDrawsFramesPansAndStylesPages() {
        QTemporaryDir dir;
        QImage pic(100, 50, QImage::Format_RGB32);
        pic.fill(Qt::green);
        QVERIFY(pic.save(dir.path() + "/pic.png"));
        auto *picker = new FakePicker;
        Backend backend(picker);
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));

        // A frame drawn on the page first: the picked picture fills it.
        backend.addImageLayerAtRect(0.1, 0.2, 0.5, 0.25, 1);
        emit picker->imageSelected(QUrl::fromLocalFile(dir.path() + "/pic.png"), 1);
        QCOMPARE(backend.layers().size(), 1);
        QCOMPARE(backend.layers().first().toMap()["h"].toDouble(), 0.25);
        QCOMPARE(backend.layers().first().toMap()["pages"].toString(), QString("1"));
        QVERIFY(backend.layerOnPage(0, 0));
        QVERIFY(!backend.layerOnPage(0, 1));
        const QVariantMap rect = backend.layerRect(0);
        QVERIFY(qAbs(rect["w"].toDouble() - 0.5) < 1e-9);
        QVERIFY(qAbs(rect["h"].toDouble() - 0.25) < 1e-9);

        backend.setLayerRect(0, 0.1, 0.2, 0.6, 0.3);
        QCOMPARE(backend.layers().first().toMap()["w"].toDouble(), 0.6);
        QCOMPARE(backend.layers().first().toMap()["h"].toDouble(), 0.3);

        // An explicit size wins over filling the page.
        backend.setLayer(0, "fill", true);
        backend.setLayerRect(0, 0.1, 0.2, 0.6, 0.3);
        QVERIFY(!backend.layers().first().toMap()["fill"].toBool());

        // Panning shifts the picture inside its frame, not the frame.
        backend.flush();
        const double x0 = backend.layers().first().toMap()["x"].toDouble();
        backend.panLayer(0, 0.1, 0.0);
        QCOMPARE(backend.layers().first().toMap()["x"].toDouble(), x0);
        QVERIFY(backend.layers().first().toMap()["cropX"].toDouble() < 0.5);

        // One page gets its own style, and it survives a save and reload.
        backend.addPageStyle(2);
        QCOMPARE(backend.settings()["pageStyles"].toList().size(), 1);
        backend.setPageStyle(0, "pageColor", "#123456");
        QCOMPARE(backend.settings()["pageStyles"].toList().first().toMap()["pageColor"].toString(),
                 QString("#123456"));
        QVERIFY(backend.dirty());
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));
        Backend again(new FakePicker);
        QVERIFY(again.loadFile(dir.path() + "/doc.md"));
        QCOMPARE(again.settings()["pageStyles"].toList().size(), 1);
        QCOMPARE(again.layers().size(), 1);
        QCOMPARE(again.layers().first().toMap()["h"].toDouble(), 0.3);
        backend.removePageStyle(0);
        QVERIFY(backend.settings()["pageStyles"].toList().isEmpty());
    }

    void backendPicksPageBackgrounds() {
        QTemporaryDir dir;
        QImage pic(60, 40, QImage::Format_RGB32);
        pic.fill(Qt::blue);
        QVERIFY(pic.save(dir.path() + "/bg.png"));
        auto *picker = new FakePicker;
        Backend backend(picker);
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));
        backend.addPageStyle(1);
        backend.pickPageBackground(0);
        QCOMPARE(picker->lastTag, 2);
        emit picker->imageSelected(QUrl::fromLocalFile(dir.path() + "/bg.png"), 2);
        QCOMPARE(backend.settings()["pageStyles"].toList().first().toMap()["background"].toString(),
                 QString("bg.png"));
        backend.setPageStyle(0, "backgroundDim", 0.4);
        QCOMPARE(backend.settings()["pageStyles"].toList().first().toMap()["backgroundDim"].toDouble(), 0.4);
        QVERIFY(backend.saveFile(dir.path() + "/doc.md"));
        Backend again(new FakePicker);
        QVERIFY(again.loadFile(dir.path() + "/doc.md"));
        QCOMPARE(again.settings()["pageStyles"].toList().first().toMap()["background"].toString(),
                 QString("bg.png"));
    }

    void tabsHoldManyDocumentsAndRememberThem() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        QVERIFY(write(dir.path() + "/b.md", "# B\n"));
        QSettings settings(dir.path() + "/session.ini", QSettings::IniFormat);
        auto factory = [] { return new FakePicker; };
        TabManager tabs(factory, &settings);
        tabs.restore();
        QCOMPARE(tabs.count(), 1);
        // Opening files reuses a blank tab, then adds more.
        QVERIFY(tabs.openPath(dir.path() + "/a.md").isEmpty());
        QCOMPARE(tabs.count(), 1);
        QCOMPARE(tabs.current()->fileName(), QString("a.md"));
        tabs.newTab();
        QCOMPARE(tabs.count(), 2);
        QCOMPARE(tabs.current()->text(), QString("# Untitled\n\n"));
        QVERIFY(tabs.openPath(dir.path() + "/b.md").isEmpty());
        QCOMPARE(tabs.count(), 2);
        tabs.setCurrentIndex(0);
        QCOMPARE(tabs.current()->fileName(), QString("a.md"));
        // A dirty tab refuses to close until forced.
        tabs.current()->setText("# A changed\n");
        QVERIFY(tabs.tabs()[0].toMap()["dirty"].toBool());
        QVERIFY(!tabs.closeTab(0));
        QCOMPARE(tabs.count(), 2);
        tabs.forceCloseTab(0);
        QCOMPARE(tabs.count(), 1);
        QCOMPARE(tabs.current()->fileName(), QString("b.md"));
        // The session comes back on the next launch.
        TabManager again(factory, &settings);
        again.restore();
        QCOMPARE(again.count(), 1);
        QCOMPARE(again.current()->fileName(), QString("b.md"));
    }

    void editorPaintsColorsWhileTyping() {
        QTextDocument doc;
        doc.setPlainText("A {{#ff0000|red}} word.\n`{{#00ff00|code}}`\n\n{color:#0000ff}\n\nBlue body.\n\n{/color}\n");
        MarkdownHighlighter highlighter;
        highlighter.setDocument(&doc);
        highlighter.rehighlight();
        auto formatAt = [&](int pos) {
            QTextBlock block = doc.findBlock(pos);
            if (!block.isValid() || !block.layout())
                return QTextCharFormat();
            const int at = pos - block.position();
            for (const QTextLayout::FormatRange &range : block.layout()->formats())
                if (at >= range.start && at < range.start + range.length)
                    return range.format;
            return QTextCharFormat();
        };
        // The span paints its text while its markers stay dim.
        QCOMPARE(formatAt(13).foreground().color(), QColor("#ff0000"));
        QCOMPARE(formatAt(2).foreground().color(), QColor("#888888"));
        // In code it stays code.
        QVERIFY(formatAt(36).foreground().color() != QColor("#00ff00"));
        // The range reaches across its blocks.
        QCOMPARE(formatAt(65).foreground().color(), QColor("#0000ff"));
    }

    void switchingTabsSwitchesTheEditor() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        QVERIFY(write(dir.path() + "/b.md", "# B\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        QVERIFY(tabs.openPath(dir.path() + "/a.md").isEmpty());
        tabs.newTab();
        QVERIFY(tabs.openPath(dir.path() + "/b.md").isEmpty());
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);
        tabs.setCurrentIndex(0);
        QTRY_COMPARE(editor->property("text").toString(), QString("# A\n"));
        tabs.setCurrentIndex(1);
        QTRY_COMPARE(editor->property("text").toString(), QString("# B\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    void tabsOpenEditAndSwitchThroughDialogs() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        QVERIFY(write(dir.path() + "/b.md", "# B\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QList<FakePicker *> pickers;
        TabManager tabs([&pickers] {
            auto *picker = new FakePicker;
            pickers << picker;
            return picker;
        });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);
        auto editorText = [&] { return editor->property("text").toString(); };

        // Open A through the file dialog, then type in it through the editor.
        tabs.openDocument();
        QCOMPARE(tabs.count(), 1);
        emit pickers.last()->documentSelected(QUrl::fromLocalFile(dir.path() + "/a.md"));
        QTRY_COMPARE(editorText(), QString("# A\n"));
        editor->setProperty("text", QString("# A typed\n"));
        QTRY_COMPARE(tabs.tab(0)->text(), QString("# A typed\n"));
        QVERIFY(tabs.tab(0)->dirty());

        // Open B: a new tab, and the editor follows it.
        tabs.openDocument();
        QCOMPARE(tabs.count(), 2);
        emit pickers.last()->documentSelected(QUrl::fromLocalFile(dir.path() + "/b.md"));
        QTRY_COMPARE(editorText(), QString("# B\n"));

        // Each tab keeps its own content while switching.
        tabs.setCurrentIndex(0);
        QTRY_COMPARE(editorText(), QString("# A typed\n"));
        QCOMPARE(tabs.tab(1)->text(), QString("# B\n"));
        tabs.setCurrentIndex(1);
        QTRY_COMPARE(editorText(), QString("# B\n"));

        // A dirty tab refuses to close; forcing it leaves the survivor intact.
        QVERIFY(!tabs.closeTab(0));
        tabs.forceCloseTab(0);
        QCOMPARE(tabs.count(), 1);
        QTRY_COMPARE(editorText(), QString("# B\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    void clickingTabsThroughQmlKeepsEveryBody() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/writing.md", "# Writing\n"));
        QVERIFY(write(dir.path() + "/lorem.md", "# Lorem\n"));
        QVERIFY(write(dir.path() + "/omarchy.md", "# Omarchy\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);
        // The tab delegate runs exactly this statement when clicked.
        auto clickTab = [&](int index) {
            QQmlExpression expr(engine.rootContext(), nullptr,
                                QString("tabs.currentIndex = %1").arg(index));
            expr.evaluate();
            QVERIFY2(!expr.hasError(), qPrintable(expr.error().toString()));
        };

        // A saved first tab, then two files opened after it.
        QVERIFY(tabs.openPath(dir.path() + "/writing.md").isEmpty());
        QVERIFY(tabs.openPath(dir.path() + "/lorem.md").isEmpty());
        clickTab(0);
        QTRY_COMPARE(editor->property("text").toString(), QString("# Writing\n"));
        QCOMPARE(tabs.tab(0)->text(), QString("# Writing\n"));
        QVERIFY(tabs.openPath(dir.path() + "/omarchy.md").isEmpty());
        clickTab(0);
        QTRY_COMPARE(editor->property("text").toString(), QString("# Writing\n"));
        QCOMPARE(tabs.tab(0)->text(), QString("# Writing\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    void undoAfterASwitchCannotRestoreAnotherTab() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        QVERIFY(write(dir.path() + "/b.md", "# B\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);

        QVERIFY(tabs.openPath(dir.path() + "/a.md").isEmpty());
        QVERIFY(tabs.openPath(dir.path() + "/b.md").isEmpty());
        tabs.setCurrentIndex(1);
        QTRY_COMPARE(editor->property("text").toString(), QString("# B\n"));
        // Real typing, so the undo stack records it.
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        typeInto(window, "x");
        QTRY_COMPARE(tabs.tab(1)->text(), QString("x# B\n"));
        // Back to the first tab, then Ctrl+Z: tab 0 must keep its own body.
        tabs.setCurrentIndex(0);
        QTRY_COMPARE(editor->property("text").toString(), QString("# A\n"));
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTest::qWait(100);
        qInfo().noquote() << "after-undo editor:" << editor->property("text").toString().left(20)
                          << "tab0:" << tabs.tab(0)->text().left(20);
        QCOMPARE(tabs.tab(0)->text(), QString("# A\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    void tabSwitchShowsTheRightTextImmediately() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        QVERIFY(write(dir.path() + "/b.md", "# B\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);

        QVERIFY(tabs.openPath(dir.path() + "/a.md").isEmpty());
        tabs.newTab();
        QVERIFY(tabs.openPath(dir.path() + "/b.md").isEmpty());
        // No waiting: the text must already be right when the call returns,
        // or fast typing after a click would land in the wrong tab.
        tabs.setCurrentIndex(0);
        qInfo().noquote() << "immediate-0:" << editor->property("text").toString().left(20);
        QCOMPARE(editor->property("text").toString(), QString("# A\n"));
        tabs.setCurrentIndex(1);
        qInfo().noquote() << "immediate-1:" << editor->property("text").toString().left(20);
        QCOMPARE(editor->property("text").toString(), QString("# B\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    void undoWithoutASwitchRevertsTyping() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/a.md", "# A\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        registerPaperTypes();

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", tabs.current());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);

        QVERIFY(tabs.openPath(dir.path() + "/a.md").isEmpty());
        QTRY_COMPARE(editor->property("text").toString(), QString("# A\n"));
        QMetaObject::invokeMethod(editor, "forceActiveFocus");
        typeInto(window, "x");
        QTRY_COMPARE(editor->property("text").toString(), QString("x# A\n"));
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(editor->property("text").toString(), QString("# A\n"));
        QCoreApplication::removeTranslator(&translator);
    }

    // ---- the window ---------------------------------------------------------------------------

    void windowTypesFormatsAndAsksBeforeLosingWork() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QList<FakePicker *> pickers;
        TabManager tabs([&pickers] {
            auto *picker = new FakePicker;
            pickers << picker;
            return picker;
        });
        Backend &backend = *tabs.current();
        FakePicker *picker = pickers.first();
        registerPaperTypes();

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // The editor holds the welcome text and has the keyboard.
        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);
        QVERIFY(editor->property("text").toString().contains("Writing a white paper"));
        QVERIFY(editor->hasActiveFocus());

        // Typing reaches the document; Ctrl+A, Ctrl+B wraps what is selected in bold markers.
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeInto(window, "bold me");
        QCOMPARE(backend.text(), QString("bold me"));
        QVERIFY(backend.dirty());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier);
        QCOMPARE(backend.text(), QString("**bold me**"));
        QTest::keyClick(window, Qt::Key_B, Qt::ControlModifier);   // again: it comes off
        QCOMPARE(backend.text(), QString("bold me"));

        // Enter continues a list, and Enter on the empty item ends it.
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        typeInto(window, "- apples");
        QTest::keyClick(window, Qt::Key_Return);
        typeInto(window, "pears");
        QCOMPARE(backend.text(), QString("- apples\n- pears"));
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.text(), QString("- apples\n- pears\n"));

        // The preview follows, one page item per page.
        backend.flush();
        QVERIFY(item(window->contentItem(), "page0"));
        auto *indicator = item(window->contentItem(), "pageIndicator");
        QVERIFY(indicator);
        QCOMPARE(indicator->property("text").toString(), QString("Page 1 of 1"));

        // The export list opens on Ctrl+E and Enter asks for the first format.
        auto *exportDialog = window->findChild<QObject *>("exportDialog");
        QVERIFY(exportDialog);
        QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier);
        QTRY_VERIFY(exportDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!picker->suggestedExport.isEmpty());
        QVERIFY(picker->suggestedExport.toLocalFile().endsWith(".pdf"));
        QTRY_VERIFY(!exportDialog->property("visible").toBool());

        // Closing with unsaved work asks first, and Escape goes back to it.
        auto *leave = window->findChild<QObject *>("leaveDialog");
        QVERIFY(leave);
        window->close();
        QTRY_VERIFY(leave->property("opened").toBool());
        QVERIFY(window->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!leave->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(backend.dirty());

        // F1 lists the shortcuts.
        auto *help = window->findChild<QObject *>("helpDialog");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Adding a layer from the settings puts it on the page and selects it.
        auto *inspectorTabs = item(window->contentItem(), "inspectorTabs");
        QVERIFY(inspectorTabs);
        backend.addTextLayer(0.5, 0.5, 0);
        QTRY_COMPARE(inspectorTabs->property("currentIndex").toInt(), 2);
        auto *list = item(window->contentItem(), "layerList");
        QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), 1);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    // `PAPER_SHOT_DIR=/some/dir PAPER_SHOT_FILE=doc.md bin/test` writes pictures of the
    // window, to look at it; without the variable this does nothing.
    void picturesOfTheWindow() {
        const QString folder = qEnvironmentVariable("PAPER_SHOT_DIR");
        if (folder.isEmpty())
            QSKIP("set PAPER_SHOT_DIR to take pictures");
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TabManager tabs([] { return new FakePicker; });
        Backend &backend = *tabs.current();
        registerPaperTypes();
        if (const QString file = qEnvironmentVariable("PAPER_SHOT_FILE"); !file.isEmpty())
            QVERIFY(backend.loadFile(file));

        QQmlApplicationEngine engine;
        connect(&tabs, &TabManager::currentChanged, &engine, [&] {
            engine.rootContext()->setContextProperty("backend", tabs.current());
            tabs.current()->activate();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("tabs", &tabs);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1360, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(500);
        auto shot = [&](const QString &name) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(folder + "/" + name + ".png"));
        };
        shot("1-main");
        auto *inspectorTabs = item(window->contentItem(), "inspectorTabs");
        inspectorTabs->setProperty("currentIndex", 1);
        shot("2-page-tab");
        backend.addTextLayer(0.5, 0.5, 0);
        shot("3-layers-tab");
        window->findChild<QObject *>("exportDialog")->metaObject()->invokeMethod(window->findChild<QObject *>("exportDialog"), "open");
        shot("4-export");
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PaperTests)
#include "paper_tests.moc"
