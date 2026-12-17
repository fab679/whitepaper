#include "backend.h"

#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

#include "exporter.h"
#include "portalfilepicker.h"

namespace {

const char *kWelcome = R"(# Writing a white paper in Paper

*A short tour of what this page can do. Edit anything, it updates as you type.*

[TOC]

## Write in Markdown

Type **bold**, *italic*, ~~strike~~ or `code` and it styles itself right in the editor. Start a line with `#` for a heading, `-` for a list, `>` for a quote.

> Good layout is invisible: the reader notices the argument, not the page.

## Make it yours

- Pick **any font** installed on your system, for the body and for headings
- Set the page size, margins and columns in one click
- Place images and watermarks on the page, with opacity and blend modes

1. Add a layer
2. Drag it where you want it
3. Export to PDF, EPUB, Word and more

## Tables

| Format | Best for | Layers |
|:-------|:---------|:------:|
| PDF    | Printing and sharing | Yes |
| EPUB   | E-readers | Cover |
| Word   | Editing with others | No |

## Next steps

Press `?` in the preview or **F1** in the editor for every shortcut.
)";

// Headings as the editor sees them: ATX lines outside code fences.
QVariantList scanOutline(const QString &body) {
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.*?)(\\s+#+)?\\s*$"));
    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)"));
    static const QRegularExpression span(QStringLiteral("\\{\\{#[0-9a-fA-F]{3}(?:[0-9a-fA-F]{3})?\\|(.*?)\\}\\}"));
    QVariantList out;
    bool inFence = false;
    int line = 0;
    for (const QString &text : body.split('\n')) {
        if (fence.match(text).hasMatch()) {
            inFence = !inFence;
        } else if (!inFence) {
            const auto m = heading.match(text);
            if (m.hasMatch() && !m.captured(2).trimmed().isEmpty()) {
                QString title = m.captured(2).trimmed();
                title.replace(span, QStringLiteral("\\1"));
                out.append(QVariantMap{{"level", int(m.captured(1).size())}, {"title", title},
                                       {"line", line}, {"page", 0}});
            }
        }
        ++line;
    }
    return out;
}

} // namespace

Backend::Backend(FilePicker *picker, QObject *parent)
    : QObject(parent), m_picker(picker ? picker : new PortalFilePicker(this)) {
    if (picker && !picker->parent())
        picker->setParent(this);
    m_fonts = PaperDocument::systemFonts();
    m_settings = PaperDocument::defaultSettings();
    m_body = QString::fromUtf8(kWelcome);
    m_buildTimer.setSingleShot(true);
    m_buildTimer.setInterval(140);
    connect(&m_buildTimer, &QTimer::timeout, this, &Backend::rebuild);

    connect(m_picker, &FilePicker::documentSelected, this, [this](const QUrl &url) {
        QString error;
        if (!loadFile(url.toLocalFile(), &error))
            emit message(error, true);
    });
    connect(m_picker, &FilePicker::imageSelected, this, &Backend::handleImage);
    connect(m_picker, &FilePicker::saveSelected, this, [this](const QUrl &url) {
        QString path = url.toLocalFile();
        if (QFileInfo(path).suffix().isEmpty())
            path += QStringLiteral(".md");
        QString error;
        if (saveFile(path, &error))
            emit message(tr("Saved %1").arg(QFileInfo(path).fileName()), false);
        else
            emit message(error, true);
    });
    connect(m_picker, &FilePicker::exportSelected, this, [this](const QUrl &url) {
        runExport(m_pendingFormat, url.toLocalFile());
    });
    connect(m_picker, &FilePicker::failed, this, [this](const QString &text) { emit message(text, true); });

    m_saved = serialized();
    rebuild();
}

Backend::~Backend() = default;

QString Backend::fileName() const {
    return m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName();
}

QStringList Backend::paperLabels() const {
    QStringList labels;
    for (const QString &name : PaperDocument::paperNames())
        labels << PaperDocument::paperLabel(name);
    return labels;
}

QVariantList Backend::exportFormats() const {
    QVariantList list;
    for (const Exporter::Format &f : Exporter::formats())
        list.append(QVariantMap{{"id", f.id}, {"label", f.label}, {"extension", f.extension}});
    return list;
}

QStringList Backend::layerNames() const {
    QStringList names;
    for (const QVariant &v : m_layers) {
        const QVariantMap l = v.toMap();
        if (l.value("kind").toString() == QLatin1String("text"))
            names << l.value("text").toString().simplified().left(28);
        else
            names << QFileInfo(l.value("source").toString()).fileName();
    }
    return names;
}

double Backend::pageAspect() const {
    const QSizeF size = m_renderer.pageSize();
    return size.width() > 0 ? size.height() / size.width() : 1.414;
}

void Backend::activate() {
    emit fileChanged();
    emit documentLoaded();
    emit dirtyChanged();
    emit settingsChanged();
    emit layersChanged();
    emit layerNamesChanged();
    emit selectedLayerChanged();
    emit layoutChanged();
    emit renderChanged();
    emit exportingChanged();
}

Snapshot Backend::snapshot() const {
    return {m_body, m_settings, m_layers, m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath()};
}

QString Backend::serialized() const {
    return PaperDocument::serialize(m_body, m_settings, m_layers, m_extra);
}

void Backend::touch() {
    const bool now = serialized() != m_saved;
    if (now != m_dirty) {
        m_dirty = now;
        emit dirtyChanged();
    }
}

void Backend::markClean() {
    m_saved = serialized();
    if (m_dirty) {
        m_dirty = false;
        emit dirtyChanged();
    }
}

void Backend::scheduleBuild() {
    m_buildTimer.start();
}

void Backend::flush() {
    if (m_buildTimer.isActive()) {
        m_buildTimer.stop();
        rebuild();
    }
}

void Backend::rebuild() {
    m_renderer.build(snapshot());
    m_outline = scanOutline(m_body);
    const auto &headings = m_renderer.headings();
    // The editor's list and the laid-out document should agree heading for heading;
    // when they don't (a setext heading, say), pages are left out rather than guessed.
    if (headings.size() == m_outline.size()) {
        for (int i = 0; i < m_outline.size(); ++i) {
            QVariantMap entry = m_outline[i].toMap();
            entry["page"] = headings[i].page;
            m_outline[i] = entry;
        }
    }
    if (m_selected >= m_layers.size())
        setSelectedLayer(-1);
    emit layoutChanged();
    emit renderChanged();
}

void Backend::setText(const QString &text) {
    if (text == m_body)
        return;
    m_body = text;
    touch();
    scheduleBuild();
}

void Backend::set(const QString &key, const QVariant &value) {
    if (!m_settings.contains(key) || m_settings.value(key) == value)
        return;
    QVariantMap next = m_settings;
    next[key] = value;
    m_settings = PaperDocument::normalized(next);
    emit settingsChanged();
    touch();
    scheduleBuild();
}

void Backend::newDocument() {
    m_body = QStringLiteral("# Untitled\n\n");
    m_settings = PaperDocument::defaultSettings();
    m_layers.clear();
    m_extra.clear();
    m_path.clear();
    m_selected = -1;
    markClean();
    emit fileChanged();
    emit documentLoaded();
    emit settingsChanged();
    emit layersChanged();
    emit layerNamesChanged();
    emit selectedLayerChanged();
    flush();
    rebuild();
}

bool Backend::loadFile(const QString &path, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = tr("Could not open %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const PaperDocument::Parsed parsed = PaperDocument::parse(QString::fromUtf8(file.readAll()));
    m_body = parsed.body;
    m_settings = parsed.settings;
    m_layers = parsed.layers;
    m_extra = parsed.extra;
    m_path = QFileInfo(path).absoluteFilePath();
    m_selected = -1;
    markClean();
    emit fileChanged();
    emit documentLoaded();
    emit settingsChanged();
    emit layersChanged();
    emit layerNamesChanged();
    emit selectedLayerChanged();
    m_buildTimer.stop();
    rebuild();
    if (!m_renderer.missingImages().isEmpty())
        emit message(tr("%Ln images could not be found", "", int(m_renderer.missingImages().size())), true);
    return true;
}

bool Backend::saveFile(const QString &path, QString *error) {
    // Layers that name images by a path next to the document are kept relative,
    // so the folder can move.
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const QString content = serialized();
    if (!file.open(QIODevice::WriteOnly) || file.write(content.toUtf8()) < 0 || !file.commit()) {
        if (error)
            *error = tr("Could not save %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const bool moved = QFileInfo(path).absoluteFilePath() != m_path;
    m_path = QFileInfo(path).absoluteFilePath();
    m_saved = content;
    if (m_dirty) {
        m_dirty = false;
        emit dirtyChanged();
    }
    if (moved) {
        emit fileChanged();
        scheduleBuild();   // relative images now resolve against the new folder
    }
    return true;
}

void Backend::save() {
    if (m_path.isEmpty()) {
        saveAs();
        return;
    }
    QString error;
    if (saveFile(m_path, &error))
        emit message(tr("Saved %1").arg(fileName()), false);
    else
        emit message(error, true);
}

QString Backend::suggestedBase() const {
    QString folder = m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                      : QFileInfo(m_path).absolutePath();
    if (folder.isEmpty() || !QDir(folder).exists())
        folder = QDir::homePath();
    QString name = m_path.isEmpty() ? QString() : QFileInfo(m_path).completeBaseName();
    if (name.isEmpty())
        name = m_settings.value("title").toString().simplified();
    if (name.isEmpty() && !m_outline.isEmpty())
        name = m_outline.first().toMap().value("title").toString();
    name.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
    if (name.isEmpty())
        name = tr("Untitled");
    return folder + QLatin1Char('/') + name;
}

void Backend::saveAs() {
    m_picker->saveDocument(QUrl::fromLocalFile(suggestedBase() + QStringLiteral(".md")));
}

void Backend::openDocument() {
    m_picker->openDocument();
}

void Backend::exportAs(const QString &formatId) {
    for (const Exporter::Format &f : Exporter::formats()) {
        if (f.id != formatId)
            continue;
        m_pendingFormat = formatId;
        m_picker->exportFile(QUrl::fromLocalFile(suggestedBase() + QLatin1Char('.') + f.extension),
                             tr("%1 file").arg(f.label), {QStringLiteral("*.") + f.extension});
        return;
    }
}

void Backend::runExport(const QString &formatId, const QString &chosenPath) {
    QString path = chosenPath;
    for (const Exporter::Format &f : Exporter::formats())
        if (f.id == formatId && QFileInfo(path).suffix().compare(f.extension, Qt::CaseInsensitive) != 0)
            path += QLatin1Char('.') + f.extension;

    flush();
    m_exporting = true;
    emit exportingChanged();
    // The app stays up until the file is written, even if its window is closed first.
    auto *keepAlive = new QEventLoopLocker;
    auto *watcher = new QFutureWatcher<Exporter::Result>(this);
    connect(watcher, &QFutureWatcher<Exporter::Result>::finished, this, [this, watcher, keepAlive, path] {
        const Exporter::Result result = watcher->result();
        watcher->deleteLater();
        delete keepAlive;
        m_exporting = false;
        emit exportingChanged();
        if (!result.ok) {
            emit message(tr("Could not write %1").arg(QFileInfo(path).fileName()), true);
            return;
        }
        if (result.warnings.isEmpty())
            emit message(tr("Exported %1").arg(QFileInfo(path).fileName()), false);
        else
            emit message(tr("Exported %1, but %Ln images could not be found", "", int(result.warnings.size()))
                             .arg(QFileInfo(path).fileName()), true);
    });
    const Snapshot snap = snapshot();
    watcher->setFuture(QtConcurrent::run([snap, formatId, path] {
        return Exporter::exportDocument(snap, formatId, path);
    }));
}

// ---- images and layers --------------------------------------------------------

QString Backend::relativeToDocument(const QString &path) const {
    if (m_path.isEmpty())
        return path;
    const QDir dir(QFileInfo(m_path).absolutePath());
    const QString relative = dir.relativeFilePath(path);
    return relative.startsWith(QLatin1String("..")) ? path : relative;
}

void Backend::insertImage() {
    m_picker->openImage(0);
}

void Backend::addImageLayer(double fx, double fy, int page) {
    m_placement.fx = fx;
    m_placement.fy = fy;
    m_placement.page = page;
    m_placement.hasRect = false;
    m_picker->openImage(1);
}

void Backend::addImageLayerAtRect(double x, double y, double w, double h, int page) {
    m_placement.page = page;
    m_placement.hasRect = true;
    m_placement.x = x;
    m_placement.y = y;
    m_placement.w = w;
    m_placement.h = h;
    m_picker->openImage(1);
}

void Backend::pickPageBackground(int index) {
    m_bgTarget = index;
    m_picker->openImage(2);
}

void Backend::handleImage(const QUrl &url, int tag) {
    const QString path = url.toLocalFile();
    if (tag == 0) {
        const QString shown = relativeToDocument(path);
        const QString name = QFileInfo(path).completeBaseName();
        emit insertRequested(QStringLiteral("\n\n![%1](%2)\n\n").arg(name, shown.contains(' ') ? QStringLiteral("<%1>").arg(shown) : shown));
        return;
    }
    if (tag == 2) {
        const int target = m_bgTarget;
        m_bgTarget = -1;
        if (target >= 0)
            setPageStyle(target, "background", relativeToDocument(path));
        return;
    }
    QVariantMap layer = PaperDocument::defaultLayer(QStringLiteral("image"));
    layer["source"] = relativeToDocument(path);
    if (m_placement.hasRect) {
        m_placement.hasRect = false;
        layer["x"] = m_placement.x;
        layer["y"] = m_placement.y;
        layer["w"] = m_placement.w;
        layer["h"] = m_placement.h;
        if (m_placement.page > 0)
            layer["pages"] = QString::number(m_placement.page);
        m_layers.append(PaperDocument::normalizedLayer(layer));
        m_selected = int(m_layers.size()) - 1;
        emitLayersChanged(true);
        emit selectedLayerChanged();
        return;
    }
    addLayer(layer, m_placement.fx, m_placement.fy, m_placement.page);
}

void Backend::addTextLayer(double fx, double fy, int page) {
    QVariantMap layer = PaperDocument::defaultLayer(QStringLiteral("text"));
    layer["font"] = m_settings.value("headingFont");
    layer["opacity"] = 0.15;
    layer["rotation"] = -30.0;
    layer["w"] = 0.8;
    addLayer(layer, fx, fy, page);
}

void Backend::addLayer(QVariantMap layer, double fx, double fy, int page) {
    // Center the new layer on the point it was asked for.
    const double w = layer.value("w").toDouble();
    layer["x"] = fx - w / 2;
    QRectF box;
    m_layers.append(PaperDocument::normalizedLayer(layer));
    m_renderer.setLayers(m_layers);
    box = m_renderer.layerBox(m_layers.last().toMap());
    const QSizeF paper = m_renderer.pageSize();
    QVariantMap placed = m_layers.last().toMap();
    placed["y"] = fy - (paper.height() > 0 ? box.height() / paper.height() / 2 : 0);
    if (page > 0)
        placed["pages"] = QString::number(page);
    m_layers.last() = PaperDocument::normalizedLayer(placed);
    m_selected = int(m_layers.size()) - 1;
    emitLayersChanged(true);
    emit selectedLayerChanged();
}

void Backend::emitLayersChanged(bool namesChanged) {
    m_renderer.setLayers(m_layers);
    emit layersChanged();
    if (namesChanged)
        emit layerNamesChanged();
    emit renderChanged();
    touch();
}

void Backend::setSelectedLayer(int index) {
    index = index < 0 || index >= m_layers.size() ? -1 : index;
    if (index == m_selected)
        return;
    m_selected = index;
    emit selectedLayerChanged();
    emit renderChanged();
}

void Backend::setLayer(int index, const QString &key, const QVariant &value) {
    if (index < 0 || index >= m_layers.size())
        return;
    QVariantMap layer = m_layers.at(index).toMap();
    if (!layer.contains(key) || layer.value(key) == value)
        return;
    layer[key] = value;
    m_layers[index] = PaperDocument::normalizedLayer(layer);
    emitLayersChanged(key == QLatin1String("text") || key == QLatin1String("source"));
}

void Backend::moveLayer(int index, double dx, double dy) {
    if (index < 0 || index >= m_layers.size())
        return;
    QVariantMap layer = m_layers.at(index).toMap();
    layer["x"] = layer.value("x").toDouble() + dx;
    layer["y"] = layer.value("y").toDouble() + dy;
    m_layers[index] = PaperDocument::normalizedLayer(layer);
    emitLayersChanged(false);
}

QVariantMap Backend::layerRect(int index) const {
    if (index < 0 || index >= m_layers.size())
        return {};
    const QVariantMap layer = m_layers.at(index).toMap();
    const QSizeF paper = m_renderer.pageSize();
    const QRectF box = m_renderer.layerBox(layer);
    if (box.isEmpty() || paper.width() <= 0 || paper.height() <= 0)
        return {{"x", layer.value("x")}, {"y", layer.value("y")}, {"w", layer.value("w")}, {"h", 0.0}};
    return {{"x", box.x() / paper.width()}, {"y", box.y() / paper.height()},
            {"w", box.width() / paper.width()}, {"h", box.height() / paper.height()}};
}

void Backend::setLayerRect(int index, double x, double y, double w, double h) {
    if (index < 0 || index >= m_layers.size())
        return;
    QVariantMap layer = m_layers.at(index).toMap();
    layer["x"] = x;
    layer["y"] = y;
    layer["w"] = w;
    // A text box measures its own height; storing one would only confuse it.
    if (layer.value("kind").toString() != QLatin1String("text"))
        layer["h"] = h;
    // An explicit size wins over filling the page.
    layer["fill"] = false;
    m_layers[index] = PaperDocument::normalizedLayer(layer);
    emitLayersChanged(false);
}

void Backend::panLayer(int index, double dx, double dy) {
    if (index < 0 || index >= m_layers.size())
        return;
    QVariantMap layer = m_layers.at(index).toMap();
    if (layer.value("kind").toString() != QLatin1String("image"))
        return;
    const QRectF box = m_renderer.layerBox(layer);
    const QRectF dest = m_renderer.layerImageDest(layer);
    const QSizeF paper = m_renderer.pageSize();
    if (box.isEmpty() || dest.isEmpty() || paper.width() <= 0 || paper.height() <= 0)
        return;
    const double bw = box.width() / paper.width(), bh = box.height() / paper.height();
    if (bw <= 0 || bh <= 0)
        return;
    bool changed = false;
    // Dragging follows the pointer: when the picture overflows its frame the
    // crop point moves against the drag, within letterbox margins with it.
    if (qAbs(dest.width() - box.width()) > 0.5) {
        layer["cropX"] = layer.value("cropX").toDouble() + (dest.width() < box.width() ? dx / bw : -dx / bw);
        changed = true;
    }
    if (qAbs(dest.height() - box.height()) > 0.5) {
        layer["cropY"] = layer.value("cropY").toDouble() + (dest.height() < box.height() ? dy / bh : -dy / bh);
        changed = true;
    }
    if (!changed)
        return;
    m_layers[index] = PaperDocument::normalizedLayer(layer);
    emitLayersChanged(false);
}

void Backend::addPageStyle(int page) {
    // A new rule starts as a copy of the document, so the page keeps looking
    // the same until a color below is changed.
    QVariantMap rule = PaperDocument::defaultPageStyle();
    rule["pages"] = QString::number(qMax(1, page));
    for (const char *key : {"pageColor", "textColor", "accent", "header", "footer"})
        rule[key] = m_settings.value(key).toString();
    QVariantList styles = m_settings.value("pageStyles").toList();
    styles << PaperDocument::normalizedPageStyle(rule);
    QVariantMap next = m_settings;
    next["pageStyles"] = styles;
    m_settings = PaperDocument::normalized(next);
    emit settingsChanged();
    touch();
    scheduleBuild();
}

void Backend::removePageStyle(int index) {
    QVariantList styles = m_settings.value("pageStyles").toList();
    if (index < 0 || index >= styles.size())
        return;
    styles.removeAt(index);
    QVariantMap next = m_settings;
    next["pageStyles"] = styles;
    m_settings = PaperDocument::normalized(next);
    emit settingsChanged();
    touch();
    scheduleBuild();
}

void Backend::setPageStyle(int index, const QString &key, const QVariant &value) {
    QVariantList styles = m_settings.value("pageStyles").toList();
    if (index < 0 || index >= styles.size())
        return;
    QVariantMap rule = styles.at(index).toMap();
    if (!rule.contains(key) || rule.value(key) == value)
        return;
    rule[key] = value;
    styles[index] = PaperDocument::normalizedPageStyle(rule);
    QVariantMap next = m_settings;
    next["pageStyles"] = styles;
    m_settings = PaperDocument::normalized(next);
    emit settingsChanged();
    touch();
    scheduleBuild();
}

void Backend::removeLayer(int index) {
    if (index < 0 || index >= m_layers.size())
        return;
    m_layers.removeAt(index);
    m_selected = m_layers.isEmpty() ? -1 : qMin(index, int(m_layers.size()) - 1);
    emitLayersChanged(true);
    emit selectedLayerChanged();
}

bool Backend::layerOnPage(int index, int page) const {
    if (index < 0 || index >= m_layers.size())
        return false;
    return PageRenderer::layerApplies(m_layers.at(index).toMap(), page + 1, m_renderer.pageCount());
}

int Backend::layerAt(int page, double fx, double fy) const {
    const QSizeF paper = m_renderer.pageSize();
    const QPointF point(fx * paper.width(), fy * paper.height());
    for (int i = int(m_layers.size()) - 1; i >= 0; --i) {
        const QVariantMap layer = m_layers.at(i).toMap();
        if (!PageRenderer::layerApplies(layer, page + 1, m_renderer.pageCount()))
            continue;
        const QRectF box = m_renderer.layerBox(layer);
        if (box.isEmpty())
            continue;
        // Undo the layer's rotation about its centre, then test the plain box.
        QTransform t;
        t.translate(box.center().x(), box.center().y());
        t.rotate(-layer.value("rotation").toDouble());
        t.translate(-box.center().x(), -box.center().y());
        if (box.contains(t.map(point)))
            return i;
    }
    return -1;
}
