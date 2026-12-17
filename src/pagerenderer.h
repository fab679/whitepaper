#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QSizeF>
#include <QStringList>
#include <memory>

#include "paperdocument.h"

class QPainter;
class QTextDocument;

// Lays a document out into pages and paints them. The preview on screen and
// the PDF both call paintPage(), so what is seen is what is exported: the text
// is measured against a fixed 72 dpi device, never the screen's.
class PageRenderer {
public:
    struct Heading {
        int level = 1;
        QString title;
        int page = 0;   // as the reader sees it, the title page being 1
    };

    PageRenderer();
    ~PageRenderer();
    PageRenderer(const PageRenderer &) = delete;
    PageRenderer &operator=(const PageRenderer &) = delete;

    void build(const Snapshot &snapshot);
    // Moving or restyling a layer doesn't change the text's layout, so it
    // skips the expensive part of build().
    void setLayers(const QVariantList &layers);

    int pageCount() const { return m_pageCount; }
    QSizeF pageSize() const { return m_pageSize; }
    const QList<Heading> &headings() const { return m_headings; }
    int wordCount() const { return m_words; }
    // Images the text or a layer names that could not be read.
    QStringList missingImages() const { return m_missing; }
    QTextDocument *document() const { return m_doc.get(); }

    // `selectedLayer` is outlined, for the editor's preview; -1 for none.
    void paintPage(QPainter *painter, int pageIndex, int selectedLayer = -1) const;
    // A page whose layers use a blend mode can't be written as vector PDF.
    bool pageNeedsRaster(int pageIndex) const;
    QImage renderPage(int pageIndex, double scale) const;
    // The layer's box on the page, in points, before rotation.
    QRectF layerBox(const QVariantMap &layer) const;
    // Where the picture sits inside its box, in points (the box itself when
    // the picture fills it exactly, there is no picture, or it is text).
    QRectF layerImageDest(const QVariantMap &layer) const;
    static bool layerApplies(const QVariantMap &layer, int page, int total);
    // The effective style of a reader page (1-based): pageColor, textColor,
    // accent, header and footer after the per-page rules.
    QVariantMap pageStyle(int page) const;

private:
    std::unique_ptr<QTextDocument> makeDocument(const QString &markdown, const QList<int> &tocPages);
    void styleDocument(QTextDocument *doc);
    // `{{#hex|text}}` spans and `{color:...}` ranges become real colors and
    // their markers are removed. Runs it paints are tagged, so the per-page
    // pass leaves explicitly colored text alone.
    void applySectionColors(QTextDocument *doc);
    // Recolors body text that sits on a page with its own style.
    void applyPageStyles(QTextDocument *doc);
    // A document height in points becomes the page the reader sees.
    int readerPageFor(double y) const;
    void insertToc(QTextDocument *doc, const QList<int> &pages);
    QList<Heading> collectHeadings(QTextDocument *doc) const;
    QImage image(const QString &path) const;

    void paintBody(QPainter *p, int bodyPage, const QColor &rule) const;
    void paintTitlePage(QPainter *p, const QVariantMap &style) const;
    void paintHeaderFooter(QPainter *p, int pageIndex, const QVariantMap &style) const;
    void paintLayers(QPainter *p, int pageIndex, bool behind) const;
    void drawLayer(QPainter *p, const QVariantMap &layer) const;
    void outlineLayer(QPainter *p, const QVariantMap &layer) const;

    Snapshot m_snap;
    QVariantMap m_s;
    QVariantList m_layers;
    QVariantList m_pageStyles;
    std::unique_ptr<QTextDocument> m_doc;
    QImage m_device;   // only its DPI matters: it is what text is measured against
    QHash<QString, int> m_imageWidths;
    mutable QHash<QString, QImage> m_images;
    mutable QStringList m_missing;
    QList<Heading> m_headings;
    QSizeF m_pageSize;
    double m_margin = 0, m_contentW = 0, m_contentH = 0, m_columnW = 0, m_gap = 0;
    int m_columns = 1;
    int m_pageCount = 1;
    int m_titleOffset = 0;
    int m_words = 0;
    QColor m_text, m_accent, m_pageColor;
};
