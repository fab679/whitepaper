#pragma once

#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// Everything the exporters and the page renderer need of a document, copied
// out of the Backend so an export can run on a worker thread while the user
// keeps typing.
struct Snapshot {
    QString body;
    QVariantMap settings;
    QVariantList layers;
    QString baseDir;   // relative image paths resolve against this
};

// A document is one Markdown file. The layout (fonts, page size, image and
// text layers) lives in its front matter, so the file still reads as plain
// Markdown anywhere else and travels as one piece.
namespace PaperDocument {

struct Parsed {
    QString body;
    QVariantMap settings;
    QVariantList layers;
    QStringList extra;   // front matter lines that aren't ours, kept as they were
};

QVariantMap defaultSettings();
// Fills what is missing and clamps what is out of range.
QVariantMap normalized(const QVariantMap &settings);
QVariantMap defaultLayer(const QString &kind);
QVariantMap normalizedLayer(const QVariantMap &layer);
// One per-page style rule: which pages it covers and what it overrides.
// An empty color or text means "keep the document's".
QVariantMap defaultPageStyle();
QVariantMap normalizedPageStyle(const QVariantMap &style);

Parsed parse(const QString &fileText);
QString serialize(const QString &body, const QVariantMap &settings, const QVariantList &layers,
                  const QStringList &extra = {});

QStringList paperNames();
QString paperLabel(const QString &name);
QSizeF paperSize(const QString &name);   // points
QStringList blendModes();
QStringList layerFits();    // cover, contain, stretch: how a framed image fills its box
QStringList layerFrames();   // rect, rounded, ellipse: the shape a layer is clipped to
QStringList systemFonts();
QString firstAvailableFont(const QStringList &candidates);
QString resolvePath(const QString &path, const QString &baseDir);

constexpr double kMmToPt = 72.0 / 25.4;

} // namespace PaperDocument
