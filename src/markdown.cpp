#include "markdown.h"

#include <QColor>
#include <QRegularExpression>

namespace Markdown {

namespace {

const QString kEscapable = QStringLiteral("\\`*_{}[]()#+-.!|~<>");

bool isWord(QChar c) { return c.isLetterOrNumber(); }

bool isHex(QChar c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// Splits `![caption|60%](file "title")` and `[text](url)` parts out of the
// parentheses: the address is everything before the first space.
QString address(const QString &inside) {
    const QString trimmed = inside.trimmed();
    const int space = trimmed.indexOf(QLatin1Char(' '));
    return space > 0 && !trimmed.startsWith(QLatin1Char('<')) ? trimmed.left(space) : trimmed;
}

void inlineInto(const QString &s, const Run &base, Runs &out) {
    QString buffer;
    auto flush = [&] {
        if (buffer.isEmpty())
            return;
        Run run = base;
        run.text = buffer;
        out << run;
        buffer.clear();
    };
    const int n = s.size();
    int i = 0;
    while (i < n) {
        const QChar c = s[i];
        if (c == '\\' && i + 1 < n && kEscapable.contains(s[i + 1])) {
            buffer += s[i + 1];
            i += 2;
            continue;
        }
        if (c == '`') {
            const int j = s.indexOf('`', i + 1);
            if (j > i + 1) {
                flush();
                Run run = base;
                run.code = true;
                run.text = s.mid(i + 1, j - i - 1);
                out << run;
                i = j + 1;
                continue;
            }
        }
        if (c == '!' && i + 1 < n && s[i + 1] == '[') {
            const int mid = s.indexOf(QLatin1String("]("), i + 2);
            const int end = mid > 0 ? s.indexOf(')', mid + 2) : -1;
            if (mid > 0 && end > 0) {
                flush();
                Run run = base;
                QString caption = s.mid(i + 2, mid - i - 2);
                static const QRegularExpression width(QStringLiteral("\\|\\s*(\\d{1,3})\\s*%\\s*$"));
                const auto match = width.match(caption);
                if (match.hasMatch()) {
                    run.widthPercent = qBound(5, match.captured(1).toInt(), 100);
                    caption.truncate(match.capturedStart());
                }
                run.text = caption;
                run.image = address(s.mid(mid + 2, end - mid - 2));
                out << run;
                i = end + 1;
                continue;
            }
        }
        if (c == '{' && s.mid(i, 3) == QLatin1String("{{#")) {
            int j = i + 3;
            while (j < n && isHex(s[j]))
                ++j;
            const QString hex = s.mid(i + 3, j - i - 3);
            const int end = (hex.size() == 3 || hex.size() == 6) && j < n && s[j] == '|'
                                ? s.indexOf(QLatin1String("}}"), j + 1)
                                : -1;
            if (end > j + 1) {
                flush();
                Run colored = base;
                colored.color = QColor(QLatin1Char('#') + hex).name();
                inlineInto(s.mid(j + 1, end - j - 1), colored, out);
                i = end + 2;
                continue;
            }
        }
        if (c == '[') {
            const int mid = s.indexOf(QLatin1String("]("), i + 1);
            const int end = mid > 0 ? s.indexOf(')', mid + 2) : -1;
            if (mid > 0 && end > 0) {
                flush();
                Run link = base;
                link.href = address(s.mid(mid + 2, end - mid - 2));
                inlineInto(s.mid(i + 1, mid - i - 1), link, out);
                i = end + 1;
                continue;
            }
        }
        bool matched = false;
        for (const QLatin1String marker : {QLatin1String("**"), QLatin1String("__"), QLatin1String("~~")}) {
            if (!s.mid(i, 2).startsWith(marker) || i + 2 >= n || s[i + 2].isSpace())
                continue;
            if (marker == QLatin1String("__") && i > 0 && isWord(s[i - 1]))
                continue;
            const int j = s.indexOf(marker, i + 2);
            if (j > i + 2) {
                flush();
                Run inner = base;
                if (marker == QLatin1String("~~"))
                    inner.strike = true;
                else
                    inner.bold = true;
                inlineInto(s.mid(i + 2, j - i - 2), inner, out);
                i = j + 2;
                matched = true;
                break;
            }
        }
        if (matched)
            continue;
        if ((c == '*' || c == '_') && i + 1 < n && !s[i + 1].isSpace() && s[i + 1] != c) {
            if (!(c == '_' && i > 0 && isWord(s[i - 1]))) {
                int j = s.indexOf(c, i + 1);
                while (j > 0 && c == '_' && j + 1 < n && isWord(s[j + 1]))
                    j = s.indexOf(c, j + 1);
                if (j > i + 1 && !s[j - 1].isSpace()) {
                    flush();
                    Run inner = base;
                    inner.italic = true;
                    inlineInto(s.mid(i + 1, j - i - 1), inner, out);
                    i = j + 1;
                    continue;
                }
            }
        }
        buffer += c;
        ++i;
    }
    flush();
}

QList<Runs> splitCells(const QString &line) {
    QString body = line.trimmed();
    if (body.startsWith('|'))
        body.remove(0, 1);
    if (body.endsWith('|') && !body.endsWith(QLatin1String("\\|")))
        body.chop(1);
    QList<Runs> cells;
    QString cell;
    for (int i = 0; i < body.size(); ++i) {
        if (body[i] == '\\' && i + 1 < body.size() && body[i + 1] == '|') {
            cell += '|';
            ++i;
        } else if (body[i] == '|') {
            cells << parseInline(cell.trimmed());
            cell.clear();
        } else {
            cell += body[i];
        }
    }
    cells << parseInline(cell.trimmed());
    return cells;
}

int indentOf(const QString &line) {
    int n = 0;
    for (const QChar c : line) {
        if (c == ' ')
            ++n;
        else if (c == '\t')
            n += 4;
        else
            break;
    }
    return n;
}

// Paints a `{color:}` range onto a block. Runs with their own `{{#hex|}}`
// color keep it, and code stays as it is.
void paintRuns(Block &block, const QString &color) {
    auto paint = [&](Runs &runs) {
        for (auto &r : runs)
            if (r.color.isEmpty() && !r.code && r.image.isEmpty())
                r.color = color;
    };
    paint(block.runs);
    for (auto &item : block.items)
        paint(item.runs);
    for (auto &cell : block.header)
        paint(cell);
    for (auto &row : block.rows)
        for (auto &cell : row)
            paint(cell);
}

} // namespace

Runs parseInline(const QString &text) {
    Runs out;
    inlineInto(text, Run(), out);
    return out;
}

QString plain(const Runs &runs) {
    QString text;
    for (const Run &run : runs)
        text += run.image.isEmpty() ? run.text : QString();
    return text;
}

QString escape(const QString &text) {
    QString out;
    out.reserve(text.size() + 8);
    for (const QChar c : text) {
        switch (c.unicode()) {
        case '&': out += QLatin1String("&amp;"); break;
        case '<': out += QLatin1String("&lt;"); break;
        case '>': out += QLatin1String("&gt;"); break;
        case '"': out += QLatin1String("&quot;"); break;
        default: out += c;
        }
    }
    return out;
}

QList<Block> parse(const QString &markdown) {
    static const QRegularExpression headingRe(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.*?)(\\s+#+)?\\s*$"));
    static const QRegularExpression ruleRe(QStringLiteral("^\\s{0,3}([-*_])(\\s*\\1){2,}\\s*$"));
    static const QRegularExpression listRe(QStringLiteral("^(\\s*)([-*+]|\\d+[.)])\\s+(.*)$"));
    static const QRegularExpression fenceRe(QStringLiteral("^\\s*(```|~~~)\\s*(\\S*)"));
    static const QRegularExpression separatorRe(
        QStringLiteral("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$"));
    static const QRegularExpression figureRe(QStringLiteral("^!\\[[^\\]]*\\]\\([^)]+\\)\\s*$"));

    QString source = markdown;
    source.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    const QStringList lines = source.split('\n');
    QList<Block> out;

    auto startsBlock = [&](int at) {
        const QString &l = lines[at];
        if (l.trimmed().isEmpty())
            return true;
        if (headingRe.match(l).hasMatch() || fenceRe.match(l).hasMatch() || ruleRe.match(l).hasMatch()
            || l.trimmed().startsWith('>') || listRe.match(l).hasMatch())
            return true;
        return l.contains('|') && at + 1 < lines.size() && separatorRe.match(lines[at + 1]).hasMatch()
               && lines[at + 1].contains('-');
    };

    QString sectionColor;
    int i = 0;
    while (i < lines.size()) {
        const QString &line = lines[i];
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            ++i;
            continue;
        }
        if (trimmed.startsWith(QLatin1String("{color:"), Qt::CaseInsensitive) && trimmed.endsWith('}')) {
            const QColor c(trimmed.mid(7, trimmed.size() - 8).trimmed());
            if (c.isValid()) {
                sectionColor = c.name();
                ++i;
                continue;
            }
        } else if (trimmed.compare(QLatin1String("{/color}"), Qt::CaseInsensitive) == 0) {
            sectionColor.clear();
            ++i;
            continue;
        }

        if (const auto fence = fenceRe.match(line); fence.hasMatch()) {
            Block block;
            block.type = Block::Code;
            QStringList body;
            ++i;
            while (i < lines.size() && !lines[i].trimmed().startsWith(fence.captured(1)))
                body << lines[i++];
            ++i;
            block.code = body.join('\n');
            out << block;
            continue;
        }
        if (const auto heading = headingRe.match(line); heading.hasMatch()) {
            Block block;
            block.type = Block::Heading;
            block.level = int(heading.captured(1).size());
            block.runs = parseInline(heading.captured(2));
            if (!sectionColor.isEmpty())
                paintRuns(block, sectionColor);
            out << block;
            ++i;
            continue;
        }
        if (trimmed == QLatin1String("{pagebreak}") || trimmed == QLatin1String("\\pagebreak")) {
            Block block;
            block.type = Block::PageBreak;
            out << block;
            ++i;
            continue;
        }
        if (trimmed.compare(QLatin1String("[TOC]"), Qt::CaseInsensitive) == 0) {
            Block block;
            block.type = Block::Toc;
            out << block;
            ++i;
            continue;
        }
        if (ruleRe.match(line).hasMatch()) {
            Block block;
            block.type = Block::Rule;
            out << block;
            ++i;
            continue;
        }
        if (trimmed.startsWith('>')) {
            Block block;
            block.type = Block::Quote;
            QStringList body;
            while (i < lines.size() && lines[i].trimmed().startsWith('>')) {
                QString text = lines[i].trimmed().mid(1);
                if (text.startsWith(' '))
                    text.remove(0, 1);
                body << text;
                ++i;
            }
            block.runs = parseInline(body.join(' '));
            if (!sectionColor.isEmpty())
                paintRuns(block, sectionColor);
            out << block;
            continue;
        }
        if (listRe.match(line).hasMatch()) {
            Block block;
            block.type = Block::List;
            QList<int> indents;
            while (i < lines.size()) {
                const auto m = listRe.match(lines[i]);
                if (!m.hasMatch())
                    break;
                const int indent = indentOf(m.captured(1));
                while (!indents.isEmpty() && indent < indents.last())
                    indents.removeLast();
                if (indents.isEmpty() || indent > indents.last())
                    indents << indent;
                Item item;
                item.depth = int(indents.size()) - 1;
                item.ordered = m.captured(2).at(0).isDigit();
                item.number = item.ordered ? m.captured(2).chopped(1).toInt() : 1;
                QString text = m.captured(3);
                ++i;
                // A wrapped line, indented past its marker, belongs to the item.
                while (i < lines.size() && !lines[i].trimmed().isEmpty() && !listRe.match(lines[i]).hasMatch()
                       && indentOf(lines[i]) > indent && !startsBlock(i))
                    text += ' ' + lines[i++].trimmed();
                item.runs = parseInline(text);
                block.items << item;
            }
            if (!sectionColor.isEmpty())
                paintRuns(block, sectionColor);
            out << block;
            continue;
        }
        if (line.contains('|') && i + 1 < lines.size() && lines[i + 1].contains('-')
            && separatorRe.match(lines[i + 1]).hasMatch()) {
            Block block;
            block.type = Block::Table;
            block.header = splitCells(line);
            for (const Runs &cell : splitCells(lines[i + 1])) {
                const QString spec = plain(cell).trimmed();
                if (spec.startsWith(':') && spec.endsWith(':'))
                    block.aligns << Qt::AlignHCenter;
                else if (spec.endsWith(':'))
                    block.aligns << Qt::AlignRight;
                else
                    block.aligns << Qt::AlignLeft;
            }
            i += 2;
            while (i < lines.size() && lines[i].contains('|') && !lines[i].trimmed().isEmpty())
                block.rows << splitCells(lines[i++]);
            if (!sectionColor.isEmpty())
                paintRuns(block, sectionColor);
            out << block;
            continue;
        }
        if (figureRe.match(trimmed).hasMatch()) {
            const Runs runs = parseInline(trimmed);
            if (runs.size() == 1 && !runs.first().image.isEmpty()) {
                Block block;
                block.type = Block::Figure;
                block.image = runs.first().image;
                block.caption = runs.first().text;
                block.widthPercent = runs.first().widthPercent ? runs.first().widthPercent : 100;
                out << block;
                ++i;
                continue;
            }
        }

        Block block;
        block.type = Block::Paragraph;
        QStringList body;
        while (i < lines.size() && !(startsBlock(i) && !body.isEmpty()) && !lines[i].trimmed().isEmpty()) {
            body << lines[i].trimmed();
            ++i;
        }
        if (body.isEmpty())
            body << lines[i++].trimmed();
        block.runs = parseInline(body.join(' '));
        if (!sectionColor.isEmpty())
            paintRuns(block, sectionColor);
        out << block;
    }
    return out;
}

QList<Heading> headings(const QList<Block> &blocks) {
    QList<Heading> list;
    for (const Block &block : blocks)
        if (block.type == Block::Heading)
            list.append({block.level, plain(block.runs)});
    return list;
}

QString inlineHtml(const Runs &runs, const HtmlOptions &options) {
    QString html;
    for (const Run &run : runs) {
        if (!run.image.isEmpty()) {
            QString style = run.widthPercent ? QStringLiteral(" style=\"width:%1%\"").arg(run.widthPercent) : QString();
            html += QStringLiteral("<img src=\"%1\" alt=\"%2\"%3/>")
                        .arg(escape(options.image(run.image)), escape(run.text), style);
            continue;
        }
        QString piece = escape(run.text);
        if (run.code)
            piece = QStringLiteral("<code>%1</code>").arg(piece);
        if (run.bold)
            piece = QStringLiteral("<strong>%1</strong>").arg(piece);
        if (run.italic)
            piece = QStringLiteral("<em>%1</em>").arg(piece);
        if (run.strike)
            piece = QStringLiteral("<del>%1</del>").arg(piece);
        if (!run.href.isEmpty())
            piece = QStringLiteral("<a href=\"%1\">%2</a>").arg(escape(run.href), piece);
        if (!run.color.isEmpty())
            piece = QStringLiteral("<span style=\"color:%1\">%2</span>").arg(run.color, piece);
        html += piece;
    }
    return html;
}

QString toHtml(const QList<Block> &blocks, const HtmlOptions &options) {
    QString html;
    int heading = options.firstHeading;

    // The document-wide list is needed by a contents block, which may come
    // before the headings it lists.
    const bool whole = !options.allHeadings.isEmpty();
    const QList<Heading> all = whole ? options.allHeadings : headings(blocks);

    for (const Block &block : blocks) {
        switch (block.type) {
        case Block::Heading:
            html += QStringLiteral("<h%1 id=\"sec-%2\">%3</h%1>\n")
                        .arg(block.level).arg(heading++).arg(inlineHtml(block.runs, options));
            break;
        case Block::Paragraph:
            html += QStringLiteral("<p>%1</p>\n").arg(inlineHtml(block.runs, options));
            break;
        case Block::Quote:
            html += QStringLiteral("<blockquote><p>%1</p></blockquote>\n").arg(inlineHtml(block.runs, options));
            break;
        case Block::Code:
            html += QStringLiteral("<pre><code>%1</code></pre>\n").arg(escape(block.code));
            break;
        case Block::Rule:
            html += QStringLiteral("<hr/>\n");
            break;
        case Block::PageBreak:
            html += QStringLiteral("<div class=\"pagebreak\"></div>\n");
            break;
        case Block::Toc: {
            html += QStringLiteral("<nav class=\"toc\"><h2 class=\"toc-title\">%1</h2>\n").arg(escape(options.tocTitle));
            for (int k = 0; k < all.size(); ++k) {
                if (all[k].level > options.tocDepth)
                    continue;
                html += QStringLiteral("<p class=\"toc-l%1\"><a href=\"%2\">%3</a></p>\n")
                            .arg(all[k].level).arg(escape(options.headingHref(whole ? k : options.firstHeading + k)),
                                                   escape(all[k].title));
            }
            html += QStringLiteral("</nav>\n");
            break;
        }
        case Block::List: {
            QStringList open;   // the tag of each open list, outermost first
            for (int k = 0; k < block.items.size(); ++k) {
                const Item &item = block.items[k];
                const int previous = k > 0 ? block.items[k - 1].depth : -1;
                if (item.depth > previous) {
                    const QString tag = item.ordered ? QStringLiteral("ol") : QStringLiteral("ul");
                    html += QStringLiteral("<%1>\n").arg(tag);
                    open << tag;
                } else {
                    while (open.size() - 1 > item.depth)
                        html += QStringLiteral("</li></%1>").arg(open.takeLast());
                    html += QStringLiteral("</li>\n");
                }
                html += QStringLiteral("<li>%1").arg(inlineHtml(item.runs, options));
            }
            while (!open.isEmpty())
                html += QStringLiteral("</li></%1>\n").arg(open.takeLast());
            break;
        }
        case Block::Table: {
            auto align = [&](int column) {
                const auto a = column < block.aligns.size() ? block.aligns[column] : Qt::AlignLeft;
                return a == Qt::AlignRight ? QStringLiteral(" style=\"text-align:right\"")
                       : a == Qt::AlignHCenter ? QStringLiteral(" style=\"text-align:center\"") : QString();
            };
            html += QStringLiteral("<table>\n<thead><tr>");
            for (int c = 0; c < block.header.size(); ++c)
                html += QStringLiteral("<th%1>%2</th>").arg(align(c), inlineHtml(block.header[c], options));
            html += QStringLiteral("</tr></thead>\n<tbody>\n");
            for (const auto &row : block.rows) {
                html += QStringLiteral("<tr>");
                for (int c = 0; c < row.size(); ++c)
                    html += QStringLiteral("<td%1>%2</td>").arg(align(c), inlineHtml(row[c], options));
                html += QStringLiteral("</tr>\n");
            }
            html += QStringLiteral("</tbody></table>\n");
            break;
        }
        case Block::Figure: {
            html += QStringLiteral("<figure><img src=\"%1\" alt=\"%2\" style=\"width:%3%\"/>")
                        .arg(escape(options.image(block.image)), escape(block.caption)).arg(block.widthPercent);
            if (!block.caption.isEmpty())
                html += QStringLiteral("<figcaption>%1</figcaption>").arg(escape(block.caption));
            html += QStringLiteral("</figure>\n");
            break;
        }
        }
    }
    return html;
}

} // namespace Markdown
