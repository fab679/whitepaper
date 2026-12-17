#include "pagerenderer.h"

#include <QAbstractTextDocumentLayout>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextImageFormat>
#include <QTextList>
#include <QTextOption>
#include <QTextTable>
#include <cmath>

namespace {

const QString kTocToken = QStringLiteral("{toc}");
const QString kBreakToken = QStringLiteral("{pagebreak}");

QColor withAlpha(QColor c, double alpha) {
    c.setAlphaF(alpha);
    return c;
}

// The text color mixed into the page color: a quiet shade that works on any page color.
QColor tint(const QColor &page, const QColor &ink, double amount) {
    return QColor::fromRgbF(page.redF() * (1 - amount) + ink.redF() * amount,
                            page.greenF() * (1 - amount) + ink.greenF() * amount,
                            page.blueF() * (1 - amount) + ink.blueF() * amount);
}

QPainter::CompositionMode compositionMode(const QString &name) {
    static const QHash<QString, QPainter::CompositionMode> modes = {
        {"multiply", QPainter::CompositionMode_Multiply},     {"screen", QPainter::CompositionMode_Screen},
        {"overlay", QPainter::CompositionMode_Overlay},       {"darken", QPainter::CompositionMode_Darken},
        {"lighten", QPainter::CompositionMode_Lighten},       {"color-dodge", QPainter::CompositionMode_ColorDodge},
        {"color-burn", QPainter::CompositionMode_ColorBurn},  {"hard-light", QPainter::CompositionMode_HardLight},
        {"soft-light", QPainter::CompositionMode_SoftLight},  {"difference", QPainter::CompositionMode_Difference},
        {"exclusion", QPainter::CompositionMode_Exclusion},
    };
    return modes.value(name, QPainter::CompositionMode_SourceOver);
}

// Sizes here are points at 72 dpi, one layout unit each. A painter on a device
// with another resolution (the PDF is written at 288 dpi) would enlarge a
// point size by that ratio, so it is converted back.
QFont deviceFont(const QString &family, double points, const QPainter *painter, bool bold = false) {
    QFont font(family);
    font.setBold(bold);
    font.setPointSizeF(points * 72.0 / qMax(1, painter->device()->logicalDpiY()));
    return font;
}

double headingScale(int level) {
    static const double scales[] = {1.0, 2.0, 1.6, 1.3, 1.12, 1.0, 0.95};
    return scales[qBound(1, level, 6)];
}

// Marks runs painted by `{color:}` or `{{#hex|}}`, so the per-page pass
// leaves explicitly colored text alone.
constexpr int kSectionColorProp = QTextFormat::UserProperty + 1;

QPainterPath framePath(const QRectF &box, const QVariantMap &layer) {
    QPainterPath path;
    const QString frame = layer.value("frame").toString();
    if (frame == QLatin1String("ellipse"))
        path.addEllipse(box);
    else if (frame == QLatin1String("rounded"))
        path.addRoundedRect(box, layer.value("radius").toDouble(), layer.value("radius").toDouble());
    else
        path.addRect(box);
    return path;
}

// Where the picture goes inside its frame. Cover fills the frame and crops
// what overhangs, contain shows the whole picture, stretch fills exactly;
// zoom enlarges it and the crop point chooses which part shows.
QRectF fittedImageDest(const QRectF &box, const QSize &imgSize, const QVariantMap &layer) {
    const double bw = box.width(), bh = box.height();
    const double iw = double(imgSize.width()), ih = double(imgSize.height());
    const QString fit = layer.value("fit").toString();
    const double zoom = qMax(1.0, layer.value("zoom").toDouble());
    double sw = bw, sh = bh;
    if (fit == QLatin1String("contain")) {
        const double s = qMin(bw / iw, bh / ih) * zoom;
        sw = iw * s;
        sh = ih * s;
    } else if (fit == QLatin1String("stretch")) {
        sw = bw * zoom;
        sh = bh * zoom;
    } else {
        const double s = qMax(bw / iw, bh / ih) * zoom;
        sw = iw * s;
        sh = ih * s;
    }
    const double cx = layer.value("cropX").toDouble(), cy = layer.value("cropY").toDouble();
    return QRectF(box.x() + (bw - sw) * cx, box.y() + (bh - sh) * cy, sw, sh);
}

} // namespace

PageRenderer::PageRenderer() : m_device(8, 8, QImage::Format_ARGB32) {
    // 72 dpi: one point is one layout unit, on every screen and in every file.
    m_device.setDotsPerMeterX(2835);
    m_device.setDotsPerMeterY(2835);
}

PageRenderer::~PageRenderer() = default;

QImage PageRenderer::image(const QString &path) const {
    const QString file = PaperDocument::resolvePath(path, m_snap.baseDir);
    if (const auto it = m_images.constFind(file); it != m_images.constEnd())
        return it.value();
    QImageReader reader(file);
    reader.setAutoTransform(true);
    if (reader.format() == "svg" || reader.format() == "svgz") {
        const QSize size = reader.size();
        if (size.isValid() && size.width() > 0)
            reader.setScaledSize(QSize(2000, int(2000.0 * size.height() / size.width())));
    }
    QImage img = reader.read();
    if (img.isNull()) {
        if (!m_missing.contains(path))
            m_missing << path;
    } else if (qMax(img.width(), img.height()) > 3200) {
        img = img.scaled(3200, 3200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    m_images.insert(file, img);
    return img;
}

bool PageRenderer::layerApplies(const QVariantMap &layer, int page, int total) {
    const QString spec = layer.value("pages").toString().trimmed().toLower();
    if (spec.isEmpty() || spec == QLatin1String("all"))
        return true;
    if (spec == QLatin1String("first"))
        return page == 1;
    if (spec == QLatin1String("last"))
        return page == total;
    if (spec == QLatin1String("odd"))
        return page % 2 == 1;
    if (spec == QLatin1String("even"))
        return page % 2 == 0;
    if (spec == QLatin1String("not-first"))
        return page != 1;
    for (const QString &part : spec.split(',', Qt::SkipEmptyParts)) {
        const QStringList range = part.trimmed().split('-');
        const int from = range.first().toInt();
        const int to = range.size() > 1 ? range.last().toInt() : from;
        if (from > 0 && page >= from && page <= qMax(from, to))
            return true;
    }
    return false;
}

QRectF PageRenderer::layerBox(const QVariantMap &layer) const {
    const double pw = m_pageSize.width(), ph = m_pageSize.height();
    if (layer.value("kind").toString() == QLatin1String("text")) {
        QFont font(layer.value("font").toString());
        font.setPointSizeF(layer.value("size").toDouble());
        font.setBold(layer.value("bold").toBool());
        const double width = layer.value("w").toDouble() * pw;
        const QRectF bounds = QFontMetricsF(font, &m_device).boundingRect(
            QRectF(0, 0, width, 1e5), Qt::AlignCenter | Qt::TextWordWrap, layer.value("text").toString());
        return QRectF(layer.value("x").toDouble() * pw, layer.value("y").toDouble() * ph, width,
                      qMax(bounds.height(), 10.0));
    }
    if (layer.value("fill").toBool())
        return QRectF(0, 0, pw, ph);
    const double width = layer.value("w").toDouble() * pw;
    const double height = layer.value("h").toDouble() * ph;
    if (height > 0)
        // A drawn frame stands even while its picture is missing.
        return QRectF(layer.value("x").toDouble() * pw, layer.value("y").toDouble() * ph, width, height);
    const QImage img = image(layer.value("source").toString());
    if (img.isNull())
        return {};
    return QRectF(layer.value("x").toDouble() * pw, layer.value("y").toDouble() * ph, width,
                  width * img.height() / img.width());
}

QRectF PageRenderer::layerImageDest(const QVariantMap &layer) const {
    const QRectF box = layerBox(layer);
    if (box.isEmpty() || layer.value("kind").toString() == QLatin1String("text"))
        return box;
    if (!layer.value("fill").toBool() && layer.value("h").toDouble() <= 0)
        return box;
    const QImage img = image(layer.value("source").toString());
    if (img.isNull())
        return box;
    return fittedImageDest(box, img.size(), layer);
}

void PageRenderer::drawLayer(QPainter *p, const QVariantMap &layer) const {
    const QRectF box = layerBox(layer);
    if (box.isEmpty())
        return;
    p->save();
    p->setOpacity(p->opacity() * layer.value("opacity").toDouble());
    p->setCompositionMode(compositionMode(layer.value("blend").toString()));
    const QPointF centre = box.center();
    p->translate(centre);
    p->rotate(layer.value("rotation").toDouble());
    p->translate(-centre);

    const bool framed = layer.value("fill").toBool() || layer.value("h").toDouble() > 0;
    if (layer.value("kind").toString() == QLatin1String("text")) {
        p->save();
        p->setClipPath(framePath(box, layer));
        p->setFont(deviceFont(layer.value("font").toString(), layer.value("size").toDouble(), p,
                              layer.value("bold").toBool()));
        p->setPen(QColor(layer.value("color").toString()));
        p->drawText(box, Qt::AlignCenter | Qt::TextWordWrap, layer.value("text").toString());
        p->restore();
    } else {
        const QImage img = image(layer.value("source").toString());
        p->save();
        p->setClipPath(framePath(box, layer));
        if (!img.isNull()) {
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawImage(framed ? fittedImageDest(box, img.size(), layer) : box, img);
        } else if (framed) {
            // A missing picture leaves its frame behind, crossed out.
            p->fillRect(box, tint(m_pageColor, m_text, 0.08));
            p->setPen(QPen(tint(m_pageColor, m_text, 0.4), 1));
            p->drawLine(box.topLeft(), box.bottomRight());
            p->drawLine(box.topRight(), box.bottomLeft());
        }
        p->restore();
    }
    const double border = layer.value("border").toDouble();
    if (border > 0) {
        p->setPen(QPen(QColor(layer.value("borderColor").toString()), border));
        p->setBrush(Qt::NoBrush);
        p->drawPath(framePath(box, layer));
    }
    p->restore();
}

void PageRenderer::outlineLayer(QPainter *p, const QVariantMap &layer) const {
    const QRectF box = layerBox(layer);
    if (box.isEmpty())
        return;
    p->save();
    const QPointF centre = box.center();
    p->translate(centre);
    p->rotate(layer.value("rotation").toDouble());
    p->translate(-centre);
    QPen pen(m_accent, 1.5, Qt::DashLine);
    pen.setCosmetic(true);
    p->setPen(pen);
    p->setBrush(withAlpha(m_accent, 0.06));
    p->drawRect(box);
    p->restore();
}

void PageRenderer::paintLayers(QPainter *p, int pageIndex, bool behind) const {
    for (const QVariant &v : m_layers) {
        const QVariantMap layer = v.toMap();
        if (layer.value("behind").toBool() == behind && layerApplies(layer, pageIndex + 1, m_pageCount))
            drawLayer(p, layer);
    }
}

bool PageRenderer::pageNeedsRaster(int pageIndex) const {
    for (const QVariant &v : m_layers) {
        const QVariantMap layer = v.toMap();
        if (layer.value("blend").toString() != QLatin1String("normal")
            && layerApplies(layer, pageIndex + 1, m_pageCount))
            return true;
    }
    return false;
}

QImage PageRenderer::renderPage(int pageIndex, double scale) const {
    QImage img(int(std::ceil(m_pageSize.width() * scale)), int(std::ceil(m_pageSize.height() * scale)),
               QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter painter(&img);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    painter.scale(scale, scale);
    paintPage(&painter, pageIndex);
    return img;
}

void PageRenderer::paintBody(QPainter *p, int bodyPage, const QColor &rule) const {
    if (!m_doc)
        return;
    const int docPages = m_doc->pageCount();
    for (int c = 0; c < m_columns; ++c) {
        const int docPage = bodyPage * m_columns + c;
        if (docPage >= docPages)
            break;
        p->save();
        p->translate(m_margin + c * (m_columnW + m_gap), m_margin - docPage * m_contentH);
        m_doc->drawContents(p, QRectF(0, docPage * m_contentH, m_columnW, m_contentH));
        p->restore();
        if (c > 0) {
            const double x = m_margin + c * (m_columnW + m_gap) - m_gap / 2;
            p->setPen(QPen(rule, 0.5));
            p->drawLine(QPointF(x, m_margin), QPointF(x, m_margin + m_contentH));
        }
    }
}

void PageRenderer::paintTitlePage(QPainter *p, const QVariantMap &style) const {
    const QString heading = m_s.value("headingFont").toString();
    const QColor text(style.value("textColor").toString());
    const QColor accent(style.value("accent").toString());
    const QColor page(style.value("pageColor").toString());
    // The title color wins unless the first page styles its own text.
    const QString titleHex = m_s.value("titleColor").toString();
    const QColor titleColor = text == m_text && !titleHex.isEmpty() ? QColor(titleHex) : text;
    const double top = m_pageSize.height() * 0.28;
    p->setPen(Qt::NoPen);
    p->setBrush(accent);
    p->drawRect(QRectF(m_margin, top - 30, 64, 6));

    p->setFont(deviceFont(heading, m_s.value("titleSize").toDouble(), p, true));
    p->setPen(titleColor);
    const QRectF titleBox(m_margin, top, m_contentW, m_pageSize.height() * 0.3);
    QRectF used;
    p->drawText(titleBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_s.value("title").toString(), &used);

    p->setFont(deviceFont(heading, m_s.value("subtitleSize").toDouble(), p));
    p->setPen(tint(page, titleColor, 0.6));
    p->drawText(QRectF(m_margin, used.bottom() + 16, m_contentW, 160), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                m_s.value("subtitle").toString());

    p->setFont(deviceFont(heading, m_s.value("authorSize").toDouble(), p));
    p->setPen(titleColor);
    const QString meta = QStringList{m_s.value("author").toString(), m_s.value("date").toString()}.join('\n').trimmed();
    p->drawText(QRectF(m_margin, m_pageSize.height() - m_margin - 90, m_contentW, 90),
                Qt::AlignLeft | Qt::AlignBottom, meta);
}

void PageRenderer::paintHeaderFooter(QPainter *p, int pageIndex, const QVariantMap &style) const {
    p->setFont(deviceFont(m_s.value("headingFont").toString(), 8.5, p));
    p->setPen(tint(QColor(style.value("pageColor").toString()), QColor(style.value("textColor").toString()), 0.55));
    const double band = m_margin * 0.8;
    const QString header = style.value("header").toString();
    const QString footer = style.value("footer").toString();
    if (!header.isEmpty())
        p->drawText(QRectF(m_margin, 0, m_contentW, band), Qt::AlignLeft | Qt::AlignBottom, header);
    const QRectF footerBox(m_margin, m_pageSize.height() - band, m_contentW, band);
    if (!footer.isEmpty())
        p->drawText(footerBox, Qt::AlignLeft | Qt::AlignTop, footer);
    if (m_s.value("pageNumbers").toBool())
        p->drawText(footerBox, Qt::AlignRight | Qt::AlignTop, QString::number(pageIndex + 1));
}

void PageRenderer::paintPage(QPainter *p, int pageIndex, int selectedLayer) const {
    const QRectF page(QPointF(0, 0), m_pageSize);
    const QVariantMap style = pageStyle(pageIndex + 1);
    const QColor paper(style.value("pageColor").toString());
    p->save();
    p->setClipRect(page);
    p->fillRect(page, paper);
    const QString background = style.value("background").toString();
    if (!background.isEmpty()) {
        const QImage img = image(background);
        if (!img.isNull()) {
            // Cover the page, then veil it toward the paper color so the
            // text stays readable on a busy picture.
            static const QVariantMap cover{{"fit", "cover"}, {"cropX", 0.5}, {"cropY", 0.5}, {"zoom", 1.0}};
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawImage(fittedImageDest(page, img.size(), cover), img);
            const double dim = style.value("backgroundDim").toDouble();
            if (dim > 0)
                p->fillRect(page, withAlpha(paper, dim));
        }
    }
    paintLayers(p, pageIndex, true);
    if (m_titleOffset && pageIndex == 0) {
        paintTitlePage(p, style);
    } else {
        paintBody(p, pageIndex - m_titleOffset, withAlpha(QColor(style.value("textColor").toString()), 0.18));
        paintHeaderFooter(p, pageIndex, style);
    }
    paintLayers(p, pageIndex, false);
    if (selectedLayer >= 0 && selectedLayer < m_layers.size()) {
        const QVariantMap layer = m_layers.at(selectedLayer).toMap();
        if (layerApplies(layer, pageIndex + 1, m_pageCount))
            outlineLayer(p, layer);
    }
    p->restore();
}

// ---- building ---------------------------------------------------------------

void PageRenderer::setLayers(const QVariantList &layers) {
    m_snap.layers = layers;
    m_layers.clear();
    for (const QVariant &layer : layers)
        m_layers << PaperDocument::normalizedLayer(layer.toMap());
}

QVariantMap PageRenderer::pageStyle(int page) const {
    QVariantMap out{{"pageColor", m_s.value("pageColor")}, {"textColor", m_s.value("textColor")},
                    {"accent", m_s.value("accent")}, {"header", m_s.value("header")},
                    {"footer", m_s.value("footer")}, {"background", QString()}, {"backgroundDim", 0.0}};
    for (const QVariant &v : m_pageStyles) {
        const QVariantMap rule = v.toMap();
        if (!layerApplies(QVariantMap{{"pages", rule.value("pages")}}, page, m_pageCount))
            continue;
        for (const char *key : {"pageColor", "textColor", "accent", "header", "footer", "background"})
            if (!rule.value(key).toString().isEmpty())
                out[key] = rule.value(key);
        // A rule only takes over the fade when it brings a background or a
        // fade of its own; otherwise an overlapping plain rule would wash it out.
        if (!rule.value("background").toString().isEmpty() || rule.value("backgroundDim").toDouble() != 0)
            out["backgroundDim"] = rule.value("backgroundDim");
    }
    return out;
}

int PageRenderer::readerPageFor(double y) const {
    const int docPage = int(std::floor((y + 0.5) / m_contentH));
    return m_titleOffset + docPage / m_columns + 1;
}

void PageRenderer::build(const Snapshot &snapshot) {
    m_snap = snapshot;
    m_s = PaperDocument::normalized(snapshot.settings);
    m_pageStyles = m_s.value("pageStyles").toList();
    m_layers.clear();
    for (const QVariant &layer : snapshot.layers)
        m_layers << PaperDocument::normalizedLayer(layer.toMap());
    m_missing.clear();
    m_images.remove(QString());   // a previous miss is retried: the file may exist now
    for (auto it = m_images.begin(); it != m_images.end();)
        it = it.value().isNull() ? m_images.erase(it) : std::next(it);

    m_pageSize = PaperDocument::paperSize(m_s.value("paper").toString());
    m_margin = m_s.value("margin").toDouble() * PaperDocument::kMmToPt;
    m_columns = m_s.value("columns").toInt();
    m_gap = m_s.value("gap").toDouble() * PaperDocument::kMmToPt;
    m_contentW = m_pageSize.width() - 2 * m_margin;
    m_contentH = m_pageSize.height() - 2 * m_margin;
    m_columnW = (m_contentW - m_gap * (m_columns - 1)) / m_columns;
    m_text = QColor(m_s.value("textColor").toString());
    m_accent = QColor(m_s.value("accent").toString());
    m_pageColor = QColor(m_s.value("pageColor").toString());
    m_titleOffset = m_s.value("titlePage").toBool() ? 1 : 0;

    // `![caption|60%](file)`: Qt's reader doesn't know the width, so it is
    // taken out here and applied to the image once the document exists.
    m_imageWidths.clear();
    QString md = m_snap.body;
    md.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    static const QRegularExpression sized(
        QStringLiteral("!\\[([^\\]]*?)\\s*\\|\\s*(\\d{1,3})\\s*%\\s*\\]\\(([^)\\s]+)([^)]*)\\)"));
    for (auto m = sized.globalMatch(md); m.hasNext();) {
        const auto match = m.next();
        m_imageWidths.insert(match.captured(3), qBound(5, match.captured(2).toInt(), 100));
    }
    md.replace(sized, QStringLiteral("![\\1](\\3\\4)"));
    static const QRegularExpression tocLine(QStringLiteral("^[ \\t]*\\[TOC\\][ \\t]*$"),
                                            QRegularExpression::MultilineOption
                                                | QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression breakLine(QStringLiteral("^[ \\t]*(\\{pagebreak\\}|\\\\pagebreak)[ \\t]*$"),
                                              QRegularExpression::MultilineOption);
    md.replace(tocLine, QStringLiteral("\n") + kTocToken + QStringLiteral("\n"));
    md.replace(breakLine, QStringLiteral("\n") + kBreakToken + QStringLiteral("\n"));

    // Page numbers in the contents are only known once the text has been laid
    // out, and the contents take the same room whatever the numbers are: build
    // once with placeholders, read where each heading landed, build again.
    const bool hasToc = md.contains(kTocToken);
    QList<int> pages;
    for (int pass = 0; pass < (hasToc ? 2 : 1); ++pass) {
        m_doc = makeDocument(md, pages);
        m_headings = collectHeadings(m_doc.get());
        pages.clear();
        for (const Heading &h : std::as_const(m_headings))
            pages << h.page;
    }

    const int docPages = qMax(1, m_doc->pageCount());
    m_pageCount = (docPages + m_columns - 1) / m_columns + m_titleOffset;
    // Colors only: the layout the pages were counted from stays valid.
    applyPageStyles(m_doc.get());

    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}][\\p{L}\\p{N}'’-]*"));
    m_words = 0;
    for (auto it = word.globalMatch(m_snap.body); it.hasNext(); it.next())
        ++m_words;
    for (const QVariant &v : std::as_const(m_layers))
        if (v.toMap().value("kind").toString() == QLatin1String("image"))
            image(v.toMap().value("source").toString());
    for (const QVariant &v : std::as_const(m_pageStyles))
        if (!v.toMap().value("background").toString().isEmpty())
            image(v.toMap().value("background").toString());
}

std::unique_ptr<QTextDocument> PageRenderer::makeDocument(const QString &markdown, const QList<int> &tocPages) {
    auto doc = std::make_unique<QTextDocument>();
    doc->documentLayout()->setPaintDevice(&m_device);
    doc->setDocumentMargin(0);
    if (!m_snap.baseDir.isEmpty())
        doc->setBaseUrl(QUrl::fromLocalFile(m_snap.baseDir + QLatin1Char('/')));
    QFont body(m_s.value("bodyFont").toString());
    body.setPointSizeF(m_s.value("bodySize").toDouble());
    doc->setDefaultFont(body);
    doc->setPageSize(QSizeF(m_columnW, m_contentH));
    doc->setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    // setMarkdown() may have replaced the layout; the device must be set again.
    doc->documentLayout()->setPaintDevice(&m_device);
    doc->setPageSize(QSizeF(m_columnW, m_contentH));

    styleDocument(doc.get());
    applySectionColors(doc.get());
    QList<int> numbers = tocPages;
    insertToc(doc.get(), numbers);
    doc->documentLayout()->pageCount();   // lays everything out
    return doc;
}

void PageRenderer::styleDocument(QTextDocument *doc) {
    const double size = m_s.value("bodySize").toDouble();
    const double lineHeight = m_s.value("lineHeight").toDouble() * 100;
    const QString headingFont = m_s.value("headingFont").toString();
    const QString mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    const QColor muted = tint(m_pageColor, m_text, 0.62);
    const QColor codeBackground = tint(m_pageColor, m_text, 0.06);
    const bool justify = m_s.value("justify").toBool();
    const bool chapterBreaks = m_s.value("chapterBreaks").toBool();

    QTextCursor edit(doc);
    edit.beginEditBlock();

    QTextCursor all(doc);
    all.select(QTextCursor::Document);
    QTextCharFormat base;
    base.setForeground(m_text);
    all.mergeCharFormat(base);

    // A page break is the next paragraph starting a page. (A marker kept as its
    // own empty paragraph would add a blank page after a table that ends a page.)
    QList<int> breaks;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
        if (b.text().trimmed() == kBreakToken)
            breaks.prepend(b.position());
    for (const int at : std::as_const(breaks)) {
        QTextCursor erase(doc->findBlock(at));
        if (!erase.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor))
            erase.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        erase.removeSelectedText();
        QTextBlockFormat pageBreak;
        pageBreak.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        QTextCursor(doc->findBlock(at)).mergeBlockFormat(pageBreak);
    }

    bool first = true;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        QTextCursor c(block);
        const bool inTable = c.currentTable() != nullptr;
        QTextBlockFormat bf;
        QTextCharFormat cf;
        const QTextBlockFormat current = block.blockFormat();
        const int level = current.headingLevel();
        const bool isCode = current.hasProperty(QTextFormat::BlockCodeFence);
        const bool isQuote = current.hasProperty(QTextFormat::BlockQuoteLevel);
        const bool inList = block.textList() != nullptr;
        const QString text = block.text().trimmed();

        if (inTable) {
            bf.setLineHeight(lineHeight, QTextBlockFormat::ProportionalHeight);
            bf.setBottomMargin(0);
            bf.setTopMargin(0);
        } else if (level > 0) {
            bf.setLineHeight(118, QTextBlockFormat::ProportionalHeight);
            bf.setTopMargin(first ? 0 : size * (level <= 2 ? 1.7 : 1.1));
            bf.setBottomMargin(size * (level <= 2 ? 0.55 : 0.4));
            if (level == 1 && chapterBreaks && !first)
                bf.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            cf.setFontFamilies({headingFont});
            cf.setFontPointSize(size * headingScale(level));
            cf.setFontWeight(QFont::Bold);
            cf.setFontItalic(false);
        } else if (isCode) {
            const bool starts = !block.previous().isValid() || !block.previous().blockFormat().hasProperty(QTextFormat::BlockCodeFence);
            const bool ends = !block.next().isValid() || !block.next().blockFormat().hasProperty(QTextFormat::BlockCodeFence);
            bf.setBackground(codeBackground);
            bf.setLeftMargin(10);
            bf.setRightMargin(10);
            bf.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
            bf.setTopMargin(starts ? size * 0.4 : 0);
            bf.setBottomMargin(ends ? size * 1.1 : 0);
            cf.setFontFamilies({mono});
            cf.setFontPointSize(size * 0.86);
        } else if (isQuote) {
            bf.setLineHeight(lineHeight, QTextBlockFormat::ProportionalHeight);
            bf.setLeftMargin(16);
            bf.setBottomMargin(size * 0.85);
            cf.setForeground(muted);
            cf.setFontItalic(true);
        } else if (inList) {
            bf.setLineHeight(qMax(110.0, lineHeight - 12), QTextBlockFormat::ProportionalHeight);
            const bool last = !block.next().isValid() || !block.next().textList();
            bf.setTopMargin(0);
            bf.setBottomMargin(last ? size * 0.85 : size * 0.15);
        } else {
            bf.setLineHeight(lineHeight, QTextBlockFormat::ProportionalHeight);
            bf.setBottomMargin(size * 0.85);
            if (justify)
                bf.setAlignment(Qt::AlignJustify);
        }
        c.mergeBlockFormat(bf);
        if (!cf.properties().isEmpty()) {
            QTextCursor whole(block);
            whole.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            whole.mergeCharFormat(cf);
        }
        if (!text.isEmpty() && text != kTocToken)
            first = false;
    }

    // Fragments: inline code, links, and images.
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().hasProperty(QTextFormat::BlockCodeFence))
            continue;
        QList<QTextFragment> fragments;
        for (auto it = block.begin(); !it.atEnd(); ++it)
            fragments << it.fragment();
        const bool onlyImage = fragments.size() == 1 && fragments.first().charFormat().isImageFormat();
        for (const QTextFragment &fragment : std::as_const(fragments)) {
            const QTextCharFormat fcf = fragment.charFormat();
            QTextCursor c(doc);
            c.setPosition(fragment.position());
            c.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            if (fcf.isImageFormat()) {
                QTextImageFormat imf = fcf.toImageFormat();
                const QString name = imf.name();
                const QImage img = image(name);
                if (img.isNull())
                    continue;
                const int percent = m_imageWidths.value(name, 0);
                double width = m_columnW * (percent ? percent / 100.0 : 1.0);
                if (!percent)
                    width = qMin(width, img.width() * 0.75);
                double height = width * img.height() / img.width();
                if (height > m_contentH * 0.9) {
                    height = m_contentH * 0.9;
                    width = height * img.width() / img.height();
                }
                imf.setWidth(width);
                imf.setHeight(height);
                doc->addResource(QTextDocument::ImageResource, QUrl(name), img);
                c.setCharFormat(imf);
                if (onlyImage) {
                    QTextBlockFormat center;
                    center.setAlignment(Qt::AlignHCenter);
                    center.setLineHeight(100, QTextBlockFormat::ProportionalHeight);
                    QTextCursor at(block);
                    at.mergeBlockFormat(center);
                }
            } else if (fcf.isAnchor()) {
                QTextCharFormat link;
                link.setForeground(m_accent);
                link.setFontUnderline(false);
                c.mergeCharFormat(link);
            } else if (fcf.fontFixedPitch() && block.blockFormat().headingLevel() == 0) {
                QTextCharFormat code;
                code.setBackground(tint(m_pageColor, m_text, 0.07));
                code.setFontPointSize(m_s.value("bodySize").toDouble() * 0.9);
                code.setFontFamilies({mono});
                c.mergeCharFormat(code);
            }
        }
    }

    // Tables: hairlines between rows, a tinted header row, room around them.
    const QColor line = tint(m_pageColor, m_text, 0.22);
    const QColor headerBackground = tint(m_pageColor, m_accent, 0.12);
    for (QTextFrame *frame : doc->rootFrame()->childFrames()) {
        auto *table = qobject_cast<QTextTable *>(frame);
        if (!table)
            continue;
        QTextTableFormat tf = table->format();
        tf.setBorder(0);
        tf.setBorderCollapse(true);
        tf.setCellPadding(5);
        tf.setCellSpacing(0);
        tf.setMargin(0);
        tf.setBottomMargin(size * 1.2);
        tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        tf.setHeaderRowCount(1);
        table->setFormat(tf);
        for (int r = 0; r < table->rows(); ++r) {
            for (int col = 0; col < table->columns(); ++col) {
                QTextTableCell cell = table->cellAt(r, col);
                QTextTableCellFormat tcf = cell.format().toTableCellFormat();
                tcf.setBottomBorder(r == 0 ? 1.2 : 0.5);
                tcf.setBottomBorderBrush(r == 0 ? QBrush(m_accent) : QBrush(line));
                tcf.setBottomBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                if (r == 0)
                    tcf.setBackground(headerBackground);
                cell.setFormat(tcf);
                if (r == 0) {
                    QTextCursor header = cell.firstCursorPosition();
                    header.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
                    QTextCharFormat bold;
                    bold.setFontWeight(QFont::Bold);
                    bold.setFontFamilies({headingFont});
                    header.mergeCharFormat(bold);
                }
            }
        }
    }
    edit.endEditBlock();
}

void PageRenderer::applySectionColors(QTextDocument *doc) {
    static const QRegularExpression span(
        QStringLiteral("\\{\\{#([0-9a-fA-F]{3}(?:[0-9a-fA-F]{3})?)\\|(.*?)\\}\\}"));
    // Inline spans first: `{{#hex|text}}` becomes colored text.
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().hasProperty(QTextFormat::BlockCodeFence))
            continue;
        QList<QTextFragment> fragments;
        for (auto it = block.begin(); !it.atEnd(); ++it)
            fragments << it.fragment();
        for (const QTextFragment &fragment : fragments) {
            const QTextCharFormat fcf = fragment.charFormat();
            if (!fragment.isValid() || fcf.isImageFormat() || fcf.fontFixedPitch())
                continue;
            QList<QRegularExpressionMatch> matches;
            for (auto it = span.globalMatch(fragment.text()); it.hasNext();)
                matches << it.next();
            // Right to left, so earlier offsets stay valid while markers go.
            for (int i = matches.size() - 1; i >= 0; --i) {
                const auto m = matches[i];
                const QColor color(QLatin1Char('#') + m.captured(1));
                if (!color.isValid() || m.captured(2).isEmpty())
                    continue;
                const int base = fragment.position();
                QTextCursor edit(doc);
                edit.setPosition(base + m.capturedEnd(2));
                edit.setPosition(base + m.capturedEnd(), QTextCursor::KeepAnchor);
                edit.removeSelectedText();
                edit.setPosition(base + m.capturedStart());
                edit.setPosition(base + m.capturedStart(2), QTextCursor::KeepAnchor);
                edit.removeSelectedText();
                QTextCursor paint(doc);
                paint.setPosition(base + m.capturedStart());
                paint.setPosition(base + m.capturedStart() + m.captured(2).size(), QTextCursor::KeepAnchor);
                QTextCharFormat cf;
                cf.setForeground(color);
                cf.setProperty(kSectionColorProp, true);
                paint.mergeCharFormat(cf);
            }
        }
    }

    // Ranges: a `{color:...}` paragraph paints every block until `{/color}`.
    // The markers are plain paragraphs on their own lines; anywhere else
    // (a list, a table, a heading) they stay literal text.
    struct Marker { int position; QColor color; bool closing; };
    QList<Marker> markers;
    QList<QPair<int, QColor>> painted;
    QColor active;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat bf = block.blockFormat();
        const bool plain = bf.headingLevel() == 0 && !bf.hasProperty(QTextFormat::BlockCodeFence)
                           && !bf.hasProperty(QTextFormat::BlockQuoteLevel) && block.textList() == nullptr
                           && QTextCursor(block).currentTable() == nullptr;
        const QString text = block.text().trimmed();
        if (plain && text.compare(QStringLiteral("{/color}"), Qt::CaseInsensitive) == 0) {
            markers << Marker{block.position(), {}, true};
            active = QColor();
            continue;
        }
        if (plain && text.startsWith(QStringLiteral("{color:"), Qt::CaseInsensitive) && text.endsWith('}')) {
            const QColor c(text.mid(7, text.size() - 8).trimmed());
            if (c.isValid()) {
                markers << Marker{block.position(), c, false};
                active = c;
                continue;
            }
        }
        if (active.isValid() && !block.text().isEmpty())
            painted << qMakePair(block.position(), active);
    }
    for (const auto &p : painted) {
        QTextBlock block = doc->findBlock(p.first);
        if (!block.isValid() || block.blockFormat().hasProperty(QTextFormat::BlockCodeFence))
            continue;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            const QTextCharFormat fcf = f.charFormat();
            if (!f.isValid() || fcf.isImageFormat() || fcf.fontFixedPitch()
                || fcf.hasProperty(kSectionColorProp))
                continue;
            QTextCursor paint(doc);
            paint.setPosition(f.position());
            paint.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
            QTextCharFormat cf;
            cf.setForeground(p.second);
            cf.setProperty(kSectionColorProp, true);
            paint.mergeCharFormat(cf);
        }
    }
    // Marker paragraphs go last, right to left; the joined block keeps the
    // format of the block that follows the marker, not the marker's.
    for (int i = markers.size() - 1; i >= 0; --i) {
        QTextBlock marker = doc->findBlock(markers[i].position);
        if (!marker.isValid())
            continue;
        QTextBlock next = marker.next();
        const bool hasNext = next.isValid();
        const QTextBlockFormat nextBf = hasNext ? next.blockFormat() : QTextBlockFormat();
        const QTextCharFormat nextCf = hasNext ? QTextCursor(next).blockCharFormat() : QTextCharFormat();
        QTextCursor erase(marker);
        if (hasNext)
            erase.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
        else
            erase.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        erase.removeSelectedText();
        if (hasNext) {
            QTextCursor joined(doc->findBlock(markers[i].position));
            if (joined.block().isValid()) {
                joined.setBlockFormat(nextBf);
                joined.setBlockCharFormat(nextCf);
            }
        }
    }
}

void PageRenderer::applyPageStyles(QTextDocument *doc) {
    bool anyText = false;
    for (const QVariant &v : m_pageStyles) {
        const QVariantMap rule = v.toMap();
        if (!rule.value("textColor").toString().isEmpty() || !rule.value("accent").toString().isEmpty())
            anyText = true;
    }
    if (!anyText)
        return;   // paper color, header and footer apply when each page is painted
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    layout->pageCount();
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().hasProperty(QTextFormat::BlockCodeFence))
            continue;
        const QVariantMap style = pageStyle(readerPageFor(layout->blockBoundingRect(b).top()));
        const QColor text(style.value("textColor").toString());
        const QColor accent(style.value("accent").toString());
        if (text == m_text && accent == m_accent)
            continue;
        const bool isQuote = b.blockFormat().hasProperty(QTextFormat::BlockQuoteLevel);
        const QColor quote = tint(QColor(style.value("pageColor").toString()), text, 0.62);
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            const QTextCharFormat fcf = f.charFormat();
            if (!f.isValid() || fcf.isImageFormat() || fcf.fontFixedPitch()
                || fcf.hasProperty(kSectionColorProp))
                continue;
            QTextCharFormat cf;
            if (fcf.isAnchor())
                cf.setForeground(accent);
            else
                cf.setForeground(isQuote ? quote : text);
            QTextCursor paint(doc);
            paint.setPosition(f.position());
            paint.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
            paint.mergeCharFormat(cf);
        }
    }
}

void PageRenderer::insertToc(QTextDocument *doc, const QList<int> &pages) {
    QTextBlock marker;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
        if (b.text().trimmed() == kTocToken) {
            marker = b;
            break;
        }
    if (!marker.isValid())
        return;

    const QList<Heading> headings = collectHeadings(doc);
    const double size = m_s.value("bodySize").toDouble();
    const int depth = m_s.value("tocDepth").toInt();
    const QString headingFont = m_s.value("headingFont").toString();

    QTextCursor c(marker);
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    c.removeSelectedText();

    QTextBlockFormat titleBlock;
    titleBlock.setBottomMargin(size * 0.9);
    titleBlock.setLineHeight(118, QTextBlockFormat::ProportionalHeight);
    QTextCharFormat titleChar;
    titleChar.setFontFamilies({headingFont});
    titleChar.setFontPointSize(size * headingScale(2));
    titleChar.setFontWeight(QFont::Bold);
    titleChar.setForeground(m_text);
    c.setBlockFormat(titleBlock);
    c.setCharFormat(titleChar);
    c.insertText(m_s.value("tocTitle").toString());

    QList<int> shown;
    for (int i = 0; i < headings.size(); ++i)
        if (headings[i].level <= depth)
            shown << i;
    if (shown.isEmpty())
        return;

    // Titles on the left, page numbers flush right: a borderless table does it
    // reliably, where a right tab stop drifts with the block's indent.
    QTextTableFormat tf;
    tf.setBorder(0);
    tf.setCellPadding(2);
    tf.setCellSpacing(0);
    tf.setMargin(0);
    tf.setBottomMargin(size * 1.2);
    tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    tf.setColumnWidthConstraints({QTextLength(QTextLength::PercentageLength, 92),
                                  QTextLength(QTextLength::PercentageLength, 8)});
    c.insertBlock();
    QTextTable *table = c.insertTable(int(shown.size()), 2, tf);
    for (int row = 0; row < shown.size(); ++row) {
        const Heading &h = headings[shown[row]];
        QTextCharFormat cf;
        cf.setForeground(m_text);
        cf.setFontPointSize(size);
        cf.setFontFamilies({m_s.value("bodyFont").toString()});
        cf.setFontWeight(h.level == 1 ? QFont::DemiBold : QFont::Normal);
        cf.setFontItalic(false);
        QTextBlockFormat left;
        left.setLeftMargin((h.level - 1) * 14.0);
        left.setLineHeight(m_s.value("lineHeight").toDouble() * 100, QTextBlockFormat::ProportionalHeight);
        QTextBlockFormat right = left;
        right.setLeftMargin(0);
        right.setAlignment(Qt::AlignRight);

        QTextCursor title = table->cellAt(row, 0).firstCursorPosition();
        title.setBlockFormat(left);
        title.insertText(h.title, cf);
        const int page = shown[row] < pages.size() && pages[shown[row]] > 0 ? pages[shown[row]] : 0;
        QTextCursor number = table->cellAt(row, 1).firstCursorPosition();
        number.setBlockFormat(right);
        number.insertText(page ? QString::number(page) : QStringLiteral("00"), cf);
    }
    // The next paragraph keeps the formatting it had; only a gap after the list.
}

QList<PageRenderer::Heading> PageRenderer::collectHeadings(QTextDocument *doc) const {
    QList<Heading> list;
    QAbstractTextDocumentLayout *layout = doc->documentLayout();
    layout->pageCount();
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level <= 0 || b.text().trimmed().isEmpty())
            continue;
        const double y = layout->blockBoundingRect(b).top();
        list.append({level, b.text().trimmed(), readerPageFor(y)});
    }
    return list;
}
