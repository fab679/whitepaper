#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

// A small Markdown reader for the exporters (HTML, EPUB, DOCX). The editor and
// the PDF go through QTextDocument instead; this one gives the exporters clean
// semantic structure to write out.
namespace Markdown {

struct Run {
    QString text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    QString href;
    QString image;          // the source, when this run is an inline image
    int widthPercent = 0;   // `![caption|60%](file)` asks for 60% of the width
    QString color;          // `{{#hex|text}}` or a `{color:}` range, as #rrggbb, or empty
};
using Runs = QList<Run>;

struct Item {
    int depth = 0;
    bool ordered = false;
    int number = 1;
    Runs runs;
};

struct Block {
    enum Type { Heading, Paragraph, Quote, Code, Rule, PageBreak, Toc, List, Table, Figure };
    Type type = Paragraph;
    int level = 0;
    Runs runs;
    QList<Item> items;
    QList<Runs> header;
    QList<QList<Runs>> rows;
    QList<Qt::AlignmentFlag> aligns;
    QString code;
    QString image;
    QString caption;
    int widthPercent = 100;
};

struct Heading {
    int level = 1;
    QString title;
};

QList<Block> parse(const QString &markdown);
Runs parseInline(const QString &text);
QString plain(const Runs &runs);
QString escape(const QString &text);
// Every heading in order, the same order the exporters number them in.
QList<Heading> headings(const QList<Block> &blocks);

struct HtmlOptions {
    // What an image's source becomes in the output (a data URI, a packaged path).
    std::function<QString(const QString &)> image = [](const QString &src) { return src; };
    // Where heading number `index` lives, for the contents list.
    std::function<QString(int)> headingHref = [](int index) { return QStringLiteral("#sec-%1").arg(index); };
    int firstHeading = 0;   // index of the first heading in `blocks`
    // When the blocks are one chapter of a longer document, the whole document's
    // headings, so a contents block lists all of them.
    QList<Heading> allHeadings;
    int tocDepth = 3;
    QString tocTitle = QStringLiteral("Contents");
};

QString inlineHtml(const Runs &runs, const HtmlOptions &options);
QString toHtml(const QList<Block> &blocks, const HtmlOptions &options);

} // namespace Markdown
