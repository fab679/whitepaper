#include "exporter.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMap>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextDocument>
#include <QTextDocumentWriter>

#include "markdown.h"
#include "pagerenderer.h"
#include "zipwriter.h"

namespace Exporter {

namespace {

using Markdown::Block;

QString mimeFor(const QString &extension) {
    const QString e = extension.toLower();
    if (e == QLatin1String("jpg") || e == QLatin1String("jpeg"))
        return QStringLiteral("image/jpeg");
    if (e == QLatin1String("gif"))
        return QStringLiteral("image/gif");
    if (e == QLatin1String("webp"))
        return QStringLiteral("image/webp");
    return QStringLiteral("image/png");
}

// An image ready to be put in a file: the bytes as they are for PNG, JPEG,
// GIF and WebP, and re-encoded as PNG for anything else (SVG, say), since
// readers and Word don't all draw those.
struct Picture {
    QByteArray bytes;
    QString extension;
    QSize size;
    bool ok() const { return !bytes.isEmpty(); }
};

Picture loadPicture(const QString &source, const QString &baseDir) {
    Picture picture;
    const QString path = PaperDocument::resolvePath(source, baseDir);
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QByteArray format = reader.format();
    if (format.isEmpty())
        return picture;
    const bool keep = format == "png" || format == "jpeg" || format == "gif" || format == "webp";
    if (keep && !reader.transformation()) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            picture.bytes = file.readAll();
            picture.extension = format == "jpeg" ? QStringLiteral("jpg") : QString::fromLatin1(format);
            picture.size = reader.size();
            return picture;
        }
    }
    if (format == "svg" || format == "svgz") {
        const QSize size = reader.size();
        if (size.isValid() && size.width() > 0)
            reader.setScaledSize(QSize(1600, int(1600.0 * size.height() / size.width())));
    }
    const QImage img = reader.read();
    if (img.isNull())
        return picture;
    QBuffer buffer(&picture.bytes);
    buffer.open(QIODevice::WriteOnly);
    img.save(&buffer, "PNG");
    picture.extension = QStringLiteral("png");
    picture.size = img.size();
    return picture;
}

QString xmlHeader() { return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"); }

QString css(const QVariantMap &s, bool standalone) {
    const QString accent = s["accent"].toString();
    QString out = QStringLiteral(
        "body{font-family:\"%1\",Georgia,serif;line-height:%2;color:%3;%4}\n"
        "h1,h2,h3,h4,h5,h6{font-family:\"%5\",Helvetica,Arial,sans-serif;line-height:1.2;margin:1.6em 0 .5em}\n"
        "h1{font-size:2em}h2{font-size:1.55em}h3{font-size:1.25em}\n"
        "p{margin:0 0 .9em;%6}a{color:%7;text-decoration:none}\n"
        "blockquote{border-left:3px solid %7;margin:1em 0;padding:.1em 1em;color:#666;font-style:italic}\n"
        "pre{background:#f3f3f3;padding:.8em 1em;overflow:auto;font-size:.88em}code{font-family:monospace;font-size:.92em}\n"
        "table{border-collapse:collapse;width:100%;margin:1em 0}th{text-align:left;border-bottom:2px solid %7;padding:.4em .6em}\n"
        "td{border-bottom:1px solid #ddd;padding:.4em .6em}figure{margin:1.2em 0;text-align:center}\n"
        "img{max-width:100%}figcaption{font-size:.85em;color:#666}hr{border:0;border-top:1px solid #ccc;margin:2em 0}\n"
        ".toc p{margin:.25em 0}.toc-l2{margin-left:1.3em}.toc-l3{margin-left:2.6em}.pagebreak{page-break-after:always}\n"
        ".titlepage{text-align:center;margin-top:25%}.titlepage h1{font-size:2.6em;margin:0 0 .3em}.subtitle{font-size:1.2em;color:#666}\n")
        .arg(s["bodyFont"].toString(), QString::number(s["lineHeight"].toDouble()), s["textColor"].toString(),
             standalone ? QStringLiteral("max-width:46em;margin:3em auto;padding:0 1.2em;background:%1")
                              .arg(s["pageColor"].toString())
                        : QString(),
             s["headingFont"].toString(),
             s["justify"].toBool() ? QStringLiteral("text-align:justify") : QString(), accent);
    return out;
}

QString titleOf(const Snapshot &snap, const QList<Block> &blocks) {
    const QString set = snap.settings.value("title").toString().trimmed();
    if (!set.isEmpty())
        return set;
    for (const Block &b : blocks)
        if (b.type == Block::Heading)
            return Markdown::plain(b.runs);
    return QStringLiteral("Untitled");
}

QString titlePageHtml(const QVariantMap &s) {
    if (!s["titlePage"].toBool())
        return {};
    // Only what differs from the stylesheet goes inline, so the usual
    // title page renders exactly as before.
    const QVariantMap d = PaperDocument::defaultSettings();
    QString style;
    if (!s["titleColor"].toString().isEmpty())
        style += QStringLiteral("color:%1;").arg(s["titleColor"].toString());
    if (s["titleSize"] != d["titleSize"])
        style += QStringLiteral("font-size:%1pt;").arg(s["titleSize"].toDouble());
    QString html = QStringLiteral("<div class=\"titlepage\"><h1%2>%1</h1>")
                       .arg(Markdown::escape(s["title"].toString()),
                            style.isEmpty() ? QString() : QStringLiteral(" style=\"%1\"").arg(style));
    if (!s["subtitle"].toString().isEmpty()) {
        QString sub;
        if (s["subtitleSize"] != d["subtitleSize"])
            sub = QStringLiteral(" style=\"font-size:%1pt\"").arg(s["subtitleSize"].toDouble());
        html += QStringLiteral("<p class=\"subtitle\"%2>%1</p>").arg(Markdown::escape(s["subtitle"].toString()), sub);
    }
    QStringList meta;
    for (const char *key : {"author", "date"})
        if (!s[key].toString().isEmpty())
            meta << s[key].toString();
    if (!meta.isEmpty()) {
        QString metaStyle;
        if (s["authorSize"] != d["authorSize"])
            metaStyle = QStringLiteral(" style=\"font-size:%1pt\"").arg(s["authorSize"].toDouble());
        html += QStringLiteral("<p%2>%1</p>").arg(Markdown::escape(meta.join(QStringLiteral(" · "))), metaStyle);
    }
    return html + QStringLiteral("</div><div class=\"pagebreak\"></div>\n");
}

Markdown::HtmlOptions htmlOptions(const QVariantMap &s) {
    Markdown::HtmlOptions options;
    options.tocDepth = s["tocDepth"].toInt();
    options.tocTitle = s["tocTitle"].toString();
    return options;
}

// ---- PDF --------------------------------------------------------------------

Result writePdf(const Snapshot &snap, const QString &path) {
    PageRenderer renderer;
    renderer.build(snap);
    const QVariantMap s = PaperDocument::normalized(snap.settings);

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return {false, QStringLiteral("could not write %1").arg(path), {}};

    {
        QPdfWriter writer(&file);
        writer.setResolution(288);
        writer.setPageSize(QPageSize(renderer.pageSize(), QPageSize::Point));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point);
        writer.setTitle(s["title"].toString());
        writer.setCreator(QStringLiteral("Paper"));
        QPainter painter(&writer);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        const double scale = writer.resolution() / 72.0;
        for (int i = 0; i < renderer.pageCount(); ++i) {
            if (i > 0)
                writer.newPage();
            painter.save();
            painter.scale(scale, scale);
            if (renderer.pageNeedsRaster(i)) {
                // PDF has no blend modes in Qt's writer: this page is drawn once, as a picture.
                painter.drawImage(QRectF(QPointF(0, 0), renderer.pageSize()), renderer.renderPage(i, 200.0 / 72.0));
            } else {
                renderer.paintPage(&painter, i);
            }
            painter.restore();
        }
    }
    if (!file.commit())
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    Result result;
    result.ok = true;
    for (const QString &m : renderer.missingImages())
        result.warnings << m;
    return result;
}

// ---- HTML -------------------------------------------------------------------

Result writeHtml(const Snapshot &snap, const QString &path) {
    const QVariantMap s = PaperDocument::normalized(snap.settings);
    const QList<Block> blocks = Markdown::parse(snap.body);
    QStringList missing;
    Markdown::HtmlOptions options = htmlOptions(s);
    options.image = [&](const QString &src) {
        if (src.startsWith(QLatin1String("http")) || src.startsWith(QLatin1String("data:")))
            return src;
        const Picture picture = loadPicture(src, snap.baseDir);
        if (!picture.ok()) {
            missing << src;
            return src;
        }
        return QStringLiteral("data:%1;base64,%2").arg(mimeFor(picture.extension), QString::fromLatin1(picture.bytes.toBase64()));
    };
    QVariantMap withTitle = s;
    const QString title = titleOf(snap, blocks);
    if (withTitle["title"].toString().isEmpty())
        withTitle["title"] = title;
    const QString html = QStringLiteral(
        "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"/><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"/>"
        "<title>%1</title><style>\n%2</style></head><body>\n%3%4</body></html>\n")
        .arg(Markdown::escape(title), css(s, true), titlePageHtml(withTitle), Markdown::toHtml(blocks, options));
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(html.toUtf8()) < 0 || !file.commit())
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    return {true, {}, missing};
}

// ---- EPUB -------------------------------------------------------------------

Result writeEpub(const Snapshot &snap, const QString &path) {
    const QVariantMap s = PaperDocument::normalized(snap.settings);
    const QList<Block> blocks = Markdown::parse(snap.body);
    const QString title = titleOf(snap, blocks);
    // "en-POSIX" and friends aren't language tags a reader knows: the language alone is.
    QString language = QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
    if (language.isEmpty() || language.compare(QLatin1String("C"), Qt::CaseInsensitive) == 0)
        language = QStringLiteral("en");

    // Chapters begin at each top-level heading.
    QList<QList<Block>> chapters;
    QList<int> chapterFirstHeading;
    int headingCount = 0;
    for (const Block &block : blocks) {
        if (chapters.isEmpty() || (block.type == Block::Heading && block.level == 1 && !chapters.last().isEmpty()
                                   && !(chapters.last().size() == 1 && chapters.last().first().type == Block::Toc))) {
            chapters.append(QList<Block>());
            chapterFirstHeading.append(headingCount);
        }
        chapters.last().append(block);
        if (block.type == Block::Heading)
            ++headingCount;
    }
    if (chapters.isEmpty()) {
        chapters.append(QList<Block>());
        chapterFirstHeading.append(0);
    }

    // Which file each heading ends up in, for the contents and the nav document.
    QList<int> headingChapter;
    for (int c = 0; c < chapters.size(); ++c)
        for (const Block &b : chapters[c])
            if (b.type == Block::Heading)
                headingChapter << c;
    auto chapterFile = [](int c) { return QStringLiteral("chapter-%1.xhtml").arg(c + 1); };
    const QList<Markdown::Heading> headings = Markdown::headings(blocks);

    QMap<QString, QString> imageNames;   // source -> packaged name
    QList<QPair<QString, Picture>> images;
    QStringList missing;
    auto packImage = [&](const QString &src) {
        if (src.startsWith(QLatin1String("http")))
            return src;
        if (imageNames.contains(src))
            return imageNames.value(src);
        const Picture picture = loadPicture(src, snap.baseDir);
        if (!picture.ok()) {
            missing << src;
            return src;
        }
        const QString name = QStringLiteral("images/img-%1.%2").arg(images.size() + 1).arg(picture.extension);
        images.append({name, picture});
        imageNames.insert(src, name);
        return name;
    };

    Markdown::HtmlOptions options = htmlOptions(s);
    options.image = packImage;
    options.headingHref = [&](int index) {
        const int c = index < headingChapter.size() ? headingChapter[index] : 0;
        return QStringLiteral("%1#sec-%2").arg(chapterFile(c)).arg(index);
    };

    auto page = [&](const QString &pageTitle, const QString &bodyHtml) {
        return xmlHeader() + QStringLiteral(
            "<!DOCTYPE html>\n<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\" "
            "xml:lang=\"%1\"><head><meta charset=\"utf-8\"/><title>%2</title><link rel=\"stylesheet\" type=\"text/css\" "
            "href=\"style.css\"/></head><body>\n%3</body></html>\n").arg(language, Markdown::escape(pageTitle), bodyHtml);
    };

    QMap<QString, QByteArray> files;
    QVariantMap titleSettings = s;
    if (titleSettings["title"].toString().isEmpty())
        titleSettings["title"] = title;
    const bool hasTitlePage = s["titlePage"].toBool();
    if (hasTitlePage)
        files["title.xhtml"] = page(title, titlePageHtml(titleSettings)).toUtf8();
    for (int c = 0; c < chapters.size(); ++c) {
        Markdown::HtmlOptions chapterOptions = options;
        chapterOptions.firstHeading = chapterFirstHeading[c];
        chapterOptions.allHeadings = headings;
        const QString bodyHtml = Markdown::toHtml(chapters[c], chapterOptions);
        files[chapterFile(c)] = page(title, bodyHtml).toUtf8();
    }

    // The nav document is what every reader offers as its own contents.
    QString nav = QStringLiteral("<nav epub:type=\"toc\" id=\"toc\"><h1>%1</h1><ol>\n").arg(Markdown::escape(s["tocTitle"].toString()));
    for (int i = 0; i < headings.size(); ++i)
        if (headings[i].level <= s["tocDepth"].toInt())
            nav += QStringLiteral("<li><a href=\"%1\">%2</a></li>\n").arg(Markdown::escape(options.headingHref(i)),
                                                                            Markdown::escape(headings[i].title));
    nav += QStringLiteral("</ol></nav>\n");
    files["nav.xhtml"] = page(s["tocTitle"].toString(), nav).toUtf8();
    files["style.css"] = css(s, false).toUtf8();

    // A layer that fills the first page is the cover.
    QString cover;
    for (const QVariant &v : snap.layers) {
        const QVariantMap layer = PaperDocument::normalizedLayer(v.toMap());
        if (layer["kind"].toString() == QLatin1String("image") && layer["fill"].toBool()
            && PageRenderer::layerApplies(layer, 1, 2)) {
            cover = packImage(layer["source"].toString());
            break;
        }
    }

    const QString identifier = QStringLiteral("urn:paper:") + QString::fromLatin1(
        QCryptographicHash::hash((title + snap.body).toUtf8(), QCryptographicHash::Sha1).toHex());
    QString manifest = QStringLiteral(
        "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>\n"
        "<item id=\"css\" href=\"style.css\" media-type=\"text/css\"/>\n");
    QString spine;
    if (hasTitlePage) {
        manifest += QStringLiteral("<item id=\"title\" href=\"title.xhtml\" media-type=\"application/xhtml+xml\"/>\n");
        spine += QStringLiteral("<itemref idref=\"title\"/>\n");
    }
    for (int c = 0; c < chapters.size(); ++c) {
        manifest += QStringLiteral("<item id=\"c%1\" href=\"%2\" media-type=\"application/xhtml+xml\"/>\n").arg(c + 1).arg(chapterFile(c));
        spine += QStringLiteral("<itemref idref=\"c%1\"/>\n").arg(c + 1);
    }
    for (int i = 0; i < images.size(); ++i) {
        const QString &name = images[i].first;
        const bool isCover = name == cover;
        manifest += QStringLiteral("<item id=\"i%1\" href=\"%2\" media-type=\"%3\"%4/>\n")
                        .arg(i + 1).arg(name, mimeFor(images[i].second.extension),
                                        isCover ? QStringLiteral(" properties=\"cover-image\"") : QString());
    }
    const QString author = s["author"].toString().trimmed();
    const QString opf = xmlHeader() + QStringLiteral(
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n<dc:identifier id=\"id\">%1</dc:identifier>\n"
        "<dc:title>%2</dc:title>\n<dc:language>%3</dc:language>\n%4"
        "<meta property=\"dcterms:modified\">%5</meta>\n</metadata>\n<manifest>\n%6</manifest>\n<spine>\n%7</spine>\n</package>\n")
        .arg(identifier, Markdown::escape(title), language,
             author.isEmpty() ? QString() : QStringLiteral("<dc:creator>%1</dc:creator>\n").arg(Markdown::escape(author)),
             QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ")), manifest, spine);

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    ZipWriter zip(&file);
    zip.add(QStringLiteral("mimetype"), "application/epub+zip");   // first, stored, as the format asks
    zip.add(QStringLiteral("META-INF/container.xml"),
            (xmlHeader() + QStringLiteral("<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                          "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
                                          "media-type=\"application/oebps-package+xml\"/></rootfiles></container>\n")).toUtf8());
    zip.add(QStringLiteral("OEBPS/content.opf"), opf.toUtf8());
    for (auto it = files.begin(); it != files.end(); ++it)
        zip.add(QStringLiteral("OEBPS/") + it.key(), it.value());
    for (const auto &image : std::as_const(images))
        zip.add(QStringLiteral("OEBPS/") + image.first, image.second.bytes);
    if (!zip.finish() || !file.commit())
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    return {true, {}, missing};
}

// ---- DOCX -------------------------------------------------------------------

struct DocxContext {
    QString baseDir;
    double contentWidthPt = 450;
    QStringList relationships;   // ready-made <Relationship> elements
    QList<QPair<QString, QByteArray>> media;
    QStringList missing;
    int nextId = 10;
    int drawingId = 1;
    QString accent;
};

QString docxRuns(const Markdown::Runs &runs, DocxContext &ctx, bool headingStyle = false) {
    QString xml;
    for (const Markdown::Run &run : runs) {
        if (!run.image.isEmpty()) {
            const Picture picture = loadPicture(run.image, ctx.baseDir);
            if (!picture.ok()) {
                ctx.missing << run.image;
                continue;
            }
            const QString rid = QStringLiteral("rId%1").arg(ctx.nextId++);
            const QString name = QStringLiteral("media/image%1.%2").arg(ctx.media.size() + 1).arg(picture.extension);
            ctx.media.append({QStringLiteral("word/") + name, picture.bytes});
            ctx.relationships << QStringLiteral("<Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"%2\"/>").arg(rid, name);
            double width = qMin(picture.size.width() * 0.75, ctx.contentWidthPt);
            if (run.widthPercent)
                width = ctx.contentWidthPt * run.widthPercent / 100.0;
            const double height = width * picture.size.height() / qMax(1, picture.size.width());
            const qint64 cx = qint64(width * 12700), cy = qint64(height * 12700);
            xml += QStringLiteral(
                "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%1\" cy=\"%2\"/>"
                "<wp:docPr id=\"%3\" name=\"Picture %3\" descr=\"%4\"/><a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
                "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"%3\" name=\"image\"/>"
                "<pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed=\"%5\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%1\" cy=\"%2\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
                "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>")
                .arg(cx).arg(cy).arg(ctx.drawingId++).arg(Markdown::escape(run.text), rid);
            continue;
        }
        QString props;
        if (run.bold && !headingStyle)
            props += QStringLiteral("<w:b/>");
        if (run.italic)
            props += QStringLiteral("<w:i/>");
        if (run.strike)
            props += QStringLiteral("<w:strike/>");
        if (run.code)
            props += QStringLiteral("<w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/><w:shd w:val=\"clear\" w:fill=\"EEEEEE\"/>");
        if (!run.color.isEmpty())
            props += QStringLiteral("<w:color w:val=\"%1\"/>").arg(run.color.mid(1).toUpper());
        if (!run.href.isEmpty()) {
            if (run.color.isEmpty())
                props += QStringLiteral("<w:color w:val=\"%1\"/>").arg(ctx.accent.mid(1));
            props += QStringLiteral("<w:u w:val=\"single\"/>");
        }
        QString piece = QStringLiteral("<w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r>")
                            .arg(props.isEmpty() ? QString() : QStringLiteral("<w:rPr>%1</w:rPr>").arg(props),
                                 Markdown::escape(run.text));
        if (!run.href.isEmpty()) {
            const QString rid = QStringLiteral("rId%1").arg(ctx.nextId++);
            ctx.relationships << QStringLiteral("<Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"%2\" TargetMode=\"External\"/>").arg(rid, Markdown::escape(run.href));
            piece = QStringLiteral("<w:hyperlink r:id=\"%1\">%2</w:hyperlink>").arg(rid, piece);
        }
        xml += piece;
    }
    return xml;
}

QString docxParagraph(const QString &style, const QString &runs, const QString &extra = {}) {
    return QStringLiteral("<w:p><w:pPr><w:pStyle w:val=\"%1\"/>%2</w:pPr>%3</w:p>").arg(style, extra, runs);
}

Result writeDocx(const Snapshot &snap, const QString &path) {
    const QVariantMap s = PaperDocument::normalized(snap.settings);
    const QList<Block> blocks = Markdown::parse(snap.body);
    const QSizeF paper = PaperDocument::paperSize(s["paper"].toString());
    const double margin = s["margin"].toDouble() * PaperDocument::kMmToPt;
    const int columns = s["columns"].toInt();

    DocxContext ctx;
    ctx.baseDir = snap.baseDir;
    ctx.contentWidthPt = paper.width() - 2 * margin;
    ctx.accent = s["accent"].toString();

    QString body;
    if (s["titlePage"].toBool()) {
        const QVariantMap d = PaperDocument::defaultSettings();
        const QString titleHex = s["titleColor"].toString();
        const QString titleProps = titleHex.isEmpty()
                                       ? QString()
                                       : QStringLiteral("<w:rPr><w:color w:val=\"%1\"/></w:rPr>").arg(titleHex.mid(1).toUpper());
        body += QStringLiteral("<w:p><w:pPr><w:spacing w:before=\"3200\"/></w:pPr></w:p>");
        body += docxParagraph("Title", QStringLiteral("<w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r>")
                                                          .arg(titleProps, Markdown::escape(s["title"].toString())));
        if (!s["subtitle"].toString().isEmpty())
            body += docxParagraph("Subtitle", QStringLiteral("<w:r><w:t xml:space=\"preserve\">%1</w:t></w:r>").arg(Markdown::escape(s["subtitle"].toString())));
        const QString meta = QStringList{s["author"].toString(), s["date"].toString()}.join(QStringLiteral(" · "));
        if (!s["author"].toString().isEmpty() || !s["date"].toString().isEmpty()) {
            // The author line keeps the body's size unless its own is set.
            QString metaProps;
            if (s["authorSize"] != d["authorSize"])
                metaProps = QStringLiteral("<w:rPr><w:sz w:val=\"%1\"/></w:rPr>").arg(int(s["authorSize"].toDouble() * 2));
            body += docxParagraph("Normal", QStringLiteral("<w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r>")
                                                               .arg(metaProps, Markdown::escape(meta)));
        }
        body += QStringLiteral("<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>");
    }
    for (const Block &block : blocks) {
        switch (block.type) {
        case Block::Heading:
            body += docxParagraph(QStringLiteral("Heading%1").arg(qMin(block.level, 6)), docxRuns(block.runs, ctx, true));
            break;
        case Block::Paragraph:
            body += docxParagraph("Normal", docxRuns(block.runs, ctx));
            break;
        case Block::Quote:
            body += docxParagraph("Quote", docxRuns(block.runs, ctx));
            break;
        case Block::Code: {
            for (const QString &line : block.code.split('\n'))
                body += docxParagraph("Code", QStringLiteral("<w:r><w:t xml:space=\"preserve\">%1</w:t></w:r>").arg(Markdown::escape(line)));
            break;
        }
        case Block::Rule:
            body += QStringLiteral("<w:p><w:pPr><w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"BBBBBB\"/></w:pBdr></w:pPr></w:p>");
            break;
        case Block::PageBreak:
            body += QStringLiteral("<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>");
            break;
        case Block::Toc:
            // A real Word contents field; Word fills it in when the file is opened.
            body += docxParagraph("Heading2", QStringLiteral("<w:r><w:t>%1</w:t></w:r>").arg(Markdown::escape(s["tocTitle"].toString())), "<w:outlineLvl w:val=\"9\"/>");
            body += QStringLiteral(
                "<w:p><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> TOC \\o \"1-%1\" \\h \\z \\u </w:instrText></w:r>"
                "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>Update this field to build the contents.</w:t></w:r>"
                "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p>").arg(s["tocDepth"].toInt());
            break;
        case Block::List: {
            int counter[8] = {0};
            for (const Markdown::Item &item : block.items) {
                const int depth = qMin(item.depth, 6);
                QString marker = QStringLiteral("•");
                if (item.ordered) {
                    for (int d = depth + 1; d < 8; ++d)
                        counter[d] = 0;
                    marker = QString::number(++counter[depth]) + QLatin1Char('.');
                }
                const int left = 360 + depth * 360;
                body += docxParagraph("ListParagraph",
                                      QStringLiteral("<w:r><w:t xml:space=\"preserve\">%1</w:t></w:r><w:r><w:tab/></w:r>").arg(marker)
                                          + docxRuns(item.runs, ctx),
                                      QStringLiteral("<w:tabs><w:tab w:val=\"left\" w:pos=\"%1\"/></w:tabs><w:ind w:left=\"%1\" w:hanging=\"360\"/>").arg(left));
            }
            break;
        }
        case Block::Table: {
            const int cols = qMax<qsizetype>(1, block.header.size());
            const int cellWidth = int(ctx.contentWidthPt * 20 / cols);
            QString grid;
            for (int c = 0; c < cols; ++c)
                grid += QStringLiteral("<w:gridCol w:w=\"%1\"/>").arg(cellWidth);
            QString rows;
            auto row = [&](const QList<Markdown::Runs> &cells, bool header) {
                QString xml = QStringLiteral("<w:tr>%1").arg(header ? QStringLiteral("<w:trPr><w:tblHeader/></w:trPr>") : QString());
                for (int c = 0; c < cols; ++c) {
                    const Markdown::Runs runs = c < cells.size() ? cells[c] : Markdown::Runs();
                    Markdown::Runs styled = runs;
                    if (header)
                        for (auto &r : styled)
                            r.bold = true;
                    const auto align = c < block.aligns.size() ? block.aligns[c] : Qt::AlignLeft;
                    const QString jc = align == Qt::AlignRight ? "right" : align == Qt::AlignHCenter ? "center" : "left";
                    xml += QStringLiteral("<w:tc><w:tcPr><w:tcW w:w=\"%1\" w:type=\"dxa\"/>%2</w:tcPr>%3</w:tc>")
                               .arg(cellWidth)
                               .arg(header ? QStringLiteral("<w:shd w:val=\"clear\" w:fill=\"E8EEFB\"/>") : QString())
                               .arg(docxParagraph("TableText", docxRuns(styled, ctx), QStringLiteral("<w:jc w:val=\"%1\"/>").arg(jc)));
                }
                return xml + QStringLiteral("</w:tr>");
            };
            rows += row(block.header, true);
            for (const auto &r : block.rows)
                rows += row(r, false);
            body += QStringLiteral("<w:tbl><w:tblPr><w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders>"
                                   "<w:bottom w:val=\"single\" w:sz=\"4\" w:color=\"CCCCCC\"/><w:insideH w:val=\"single\" w:sz=\"4\" w:color=\"CCCCCC\"/>"
                                   "</w:tblBorders><w:tblCellMar><w:top w:w=\"60\" w:type=\"dxa\"/><w:left w:w=\"100\" w:type=\"dxa\"/>"
                                   "<w:bottom w:w=\"60\" w:type=\"dxa\"/><w:right w:w=\"100\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr>"
                                   "<w:tblGrid>%1</w:tblGrid>%2</w:tbl><w:p/>").arg(grid, rows);
            break;
        }
        case Block::Figure: {
            Markdown::Run run;
            run.image = block.image;
            run.text = block.caption;
            run.widthPercent = block.widthPercent;
            body += QStringLiteral("<w:p><w:pPr><w:jc w:val=\"center\"/></w:pPr>%1</w:p>").arg(docxRuns({run}, ctx));
            if (!block.caption.isEmpty())
                body += docxParagraph("Caption", QStringLiteral("<w:r><w:t xml:space=\"preserve\">%1</w:t></w:r>").arg(Markdown::escape(block.caption)));
            break;
        }
        }
    }

    const int twips = 20;
    const bool numbers = s["pageNumbers"].toBool();
    const QString footerRef = numbers ? QStringLiteral("<w:footerReference w:type=\"default\" r:id=\"rId3\"/>") : QString();
    body += QStringLiteral("<w:sectPr>%1<w:pgSz w:w=\"%2\" w:h=\"%3\"/><w:pgMar w:top=\"%4\" w:right=\"%4\" w:bottom=\"%4\" w:left=\"%4\" "
                           "w:header=\"%5\" w:footer=\"%5\" w:gutter=\"0\"/>%6</w:sectPr>")
                .arg(footerRef).arg(int(paper.width() * twips)).arg(int(paper.height() * twips))
                .arg(int(margin * twips)).arg(int(margin * twips / 2))
                .arg(columns > 1 ? QStringLiteral("<w:cols w:num=\"%1\" w:space=\"%2\"/>").arg(columns).arg(int(s["gap"].toDouble() * PaperDocument::kMmToPt * twips))
                                 : QString());

    const QString ns = QStringLiteral(
        "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
        "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\"");
    const QString document = xmlHeader() + QStringLiteral("<w:document %1><w:body>%2</w:body></w:document>").arg(ns, body);

    const QString bodyFont = Markdown::escape(s["bodyFont"].toString());
    const QString headingFont = Markdown::escape(s["headingFont"].toString());
    const QString textColor = s["textColor"].toString().mid(1);
    const int bodyHalfPoints = int(s["bodySize"].toDouble() * 2);
    auto headingStyle = [&](int level, double scale) {
        return QStringLiteral("<w:style w:type=\"paragraph\" w:styleId=\"Heading%1\"><w:name w:val=\"heading %1\"/><w:basedOn w:val=\"Normal\"/>"
                              "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"%2\" w:after=\"120\"/><w:outlineLvl w:val=\"%3\"/></w:pPr>"
                              "<w:rPr><w:rFonts w:ascii=\"%4\" w:hAnsi=\"%4\"/><w:b/><w:sz w:val=\"%5\"/></w:rPr></w:style>")
            .arg(level).arg(level <= 2 ? 360 : 240).arg(level - 1).arg(headingFont).arg(int(bodyHalfPoints * scale));
    };
    const double scales[] = {2.0, 1.6, 1.3, 1.12, 1.0, 0.95};
    QString styles = xmlHeader() + QStringLiteral(
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:docDefaults><w:rPrDefault><w:rPr>"
        "<w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\" w:cs=\"%1\"/><w:color w:val=\"%2\"/><w:sz w:val=\"%3\"/></w:rPr></w:rPrDefault>"
        "<w:pPrDefault><w:pPr><w:spacing w:after=\"160\" w:line=\"%4\" w:lineRule=\"auto\"/>%5</w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>")
        .arg(bodyFont, textColor).arg(bodyHalfPoints).arg(int(s["lineHeight"].toDouble() * 240))
        .arg(s["justify"].toBool() ? QStringLiteral("<w:jc w:val=\"both\"/>") : QString());
    for (int level = 1; level <= 6; ++level)
        styles += headingStyle(level, scales[level - 1]);
    styles += QStringLiteral(
        "<w:style w:type=\"paragraph\" w:styleId=\"Title\"><w:name w:val=\"Title\"/><w:basedOn w:val=\"Normal\"/><w:qFormat/><w:rPr><w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\"/><w:b/><w:sz w:val=\"%5\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Subtitle\"><w:name w:val=\"Subtitle\"/><w:basedOn w:val=\"Normal\"/><w:qFormat/><w:rPr><w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\"/><w:color w:val=\"666666\"/><w:sz w:val=\"%6\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Quote\"><w:name w:val=\"Quote\"/><w:basedOn w:val=\"Normal\"/><w:qFormat/><w:pPr><w:pBdr><w:left w:val=\"single\" w:sz=\"18\" w:space=\"8\" w:color=\"%2\"/></w:pBdr><w:ind w:left=\"360\"/></w:pPr><w:rPr><w:i/><w:color w:val=\"666666\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Code\"><w:name w:val=\"Code\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:shd w:val=\"clear\" w:fill=\"F3F3F3\"/><w:spacing w:after=\"0\"/></w:pPr><w:rPr><w:rFonts w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/><w:sz w:val=\"%3\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"ListParagraph\"><w:name w:val=\"List Paragraph\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"60\"/></w:pPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"TableText\"><w:name w:val=\"Table Text\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\"/></w:pPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Caption\"><w:name w:val=\"caption\"/><w:basedOn w:val=\"Normal\"/><w:pPr><w:jc w:val=\"center\"/></w:pPr><w:rPr><w:i/><w:color w:val=\"666666\"/><w:sz w:val=\"%4\"/></w:rPr></w:style>"
        "</w:styles>").arg(headingFont, ctx.accent.mid(1)).arg(int(bodyHalfPoints * 0.86)).arg(int(bodyHalfPoints * 0.85))
        .arg(int(s["titleSize"].toDouble() * 2)).arg(int(s["subtitleSize"].toDouble() * 2));

    const QString footer = xmlHeader() + QStringLiteral(
        "<w:ftr %1><w:p><w:pPr><w:jc w:val=\"right\"/></w:pPr><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText> PAGE </w:instrText></w:r>"
        "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>1</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p></w:ftr>").arg(ns);

    QStringList rels = ctx.relationships;
    rels.prepend(QStringLiteral("<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"));
    rels.prepend(QStringLiteral("<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/>"));
    if (numbers)
        rels.prepend(QStringLiteral("<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>"));

    QString types = xmlHeader() + QStringLiteral(
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"png\" ContentType=\"image/png\"/><Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
        "<Default Extension=\"gif\" ContentType=\"image/gif\"/><Default Extension=\"webp\" ContentType=\"image/webp\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>"
        "%1</Types>\n").arg(numbers ? QStringLiteral("<Override PartName=\"/word/footer1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml\"/>") : QString());

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    ZipWriter zip(&file);
    zip.add(QStringLiteral("[Content_Types].xml"), types.toUtf8());
    zip.add(QStringLiteral("_rels/.rels"), (xmlHeader() + QStringLiteral(
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" "
        "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>\n")).toUtf8());
    zip.add(QStringLiteral("word/document.xml"), document.toUtf8());
    zip.add(QStringLiteral("word/styles.xml"), styles.toUtf8());
    zip.add(QStringLiteral("word/settings.xml"), (xmlHeader() + QStringLiteral(
        "<w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:updateFields w:val=\"true\"/></w:settings>\n")).toUtf8());
    if (numbers)
        zip.add(QStringLiteral("word/footer1.xml"), footer.toUtf8());
    zip.add(QStringLiteral("word/_rels/document.xml.rels"), (xmlHeader() + QStringLiteral(
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">%1</Relationships>\n").arg(rels.join(QString()))).toUtf8());
    for (const auto &media : std::as_const(ctx.media))
        zip.add(media.first, media.second);
    if (!zip.finish() || !file.commit())
        return {false, QStringLiteral("could not write %1").arg(path), {}};
    return {true, {}, ctx.missing};
}

} // namespace

QString expandedMarkdown(const QString &body) {
    const QList<Markdown::Heading> headings = Markdown::headings(Markdown::parse(body));
    QString list;
    for (const auto &h : headings)
        if (h.level <= 3)
            list += QString(2 * (h.level - 1), QLatin1Char(' ')) + QStringLiteral("- ") + h.title + QLatin1Char('\n');
    static const QRegularExpression toc(QStringLiteral("^[ \\t]*\\[TOC\\][ \\t]*$"),
                                        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    QString out = body;
    out.replace(toc, list.trimmed());
    return out;
}

QList<Format> formats() {
    return {{"pdf", "PDF", "pdf"},   {"epub", "EPUB", "epub"}, {"docx", "Word", "docx"},
            {"odt", "OpenDocument", "odt"}, {"html", "HTML", "html"}, {"md", "Markdown", "md"},
            {"txt", "Plain text", "txt"}};
}

Result exportDocument(const Snapshot &snap, const QString &id, const QString &path) {
    if (id == QLatin1String("pdf"))
        return writePdf(snap, path);
    if (id == QLatin1String("epub"))
        return writeEpub(snap, path);
    if (id == QLatin1String("docx"))
        return writeDocx(snap, path);
    if (id == QLatin1String("html"))
        return writeHtml(snap, path);

    if (id == QLatin1String("odt") || id == QLatin1String("txt")) {
        PageRenderer renderer;
        renderer.build(snap);
        if (id == QLatin1String("odt")) {
            QSaveFile file(path);
            file.setDirectWriteFallback(false);
            if (!file.open(QIODevice::WriteOnly))
                return {false, QStringLiteral("could not write %1").arg(path), {}};
            // The writer closes its device, so it gets a buffer, not the save file.
            QBuffer buffer;
            buffer.open(QIODevice::WriteOnly);
            QTextDocumentWriter writer(&buffer, "ODF");
            if (!writer.write(renderer.document()) || file.write(buffer.data()) < 0 || !file.commit())
                return {false, QStringLiteral("could not write %1").arg(path), {}};
        } else {
            QSaveFile file(path);
            file.setDirectWriteFallback(false);
            if (!file.open(QIODevice::WriteOnly) || file.write(renderer.document()->toPlainText().toUtf8()) < 0
                || !file.commit())
                return {false, QStringLiteral("could not write %1").arg(path), {}};
        }
        return {true, {}, renderer.missingImages()};
    }
    if (id == QLatin1String("md")) {
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || file.write(expandedMarkdown(snap.body).toUtf8()) < 0 || !file.commit())
            return {false, QStringLiteral("could not write %1").arg(path), {}};
        return {true, {}, {}};
    }
    return {false, QStringLiteral("unknown format: %1").arg(id), {}};
}

} // namespace Exporter
