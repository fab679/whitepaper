#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "filepicker.h"
#include "pagerenderer.h"
#include "paperdocument.h"

class Backend : public QObject {
    Q_OBJECT
    // The Markdown the editor shows. Typing goes the other way, through setText().
    Q_PROPERTY(QString text READ text NOTIFY documentLoaded)
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY fileChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList layers READ layers NOTIFY layersChanged)
    Q_PROPERTY(QStringList layerNames READ layerNames NOTIFY layerNamesChanged)
    Q_PROPERTY(int selectedLayer READ selectedLayer WRITE setSelectedLayer NOTIFY selectedLayerChanged)
    Q_PROPERTY(QVariantList outline READ outline NOTIFY layoutChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY layoutChanged)
    Q_PROPERTY(double pageAspect READ pageAspect NOTIFY layoutChanged)
    Q_PROPERTY(int wordCount READ wordCount NOTIFY layoutChanged)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
    Q_PROPERTY(QStringList paperNames READ paperNames CONSTANT)
    Q_PROPERTY(QStringList paperLabels READ paperLabels CONSTANT)
    Q_PROPERTY(QStringList blendModes READ blendModes CONSTANT)
    Q_PROPERTY(QVariantList exportFormats READ exportFormats CONSTANT)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportingChanged)

public:
    // Tests pass a fake picker; the app passes none and gets the desktop's.
    explicit Backend(FilePicker *picker = nullptr, QObject *parent = nullptr);
    ~Backend() override;

    QString text() const { return m_body; }
    QString fileName() const;
    QString filePath() const { return m_path; }
    bool dirty() const { return m_dirty; }
    QVariantMap settings() const { return m_settings; }
    QVariantList layers() const { return m_layers; }
    QStringList layerNames() const;
    int selectedLayer() const { return m_selected; }
    void setSelectedLayer(int index);
    QVariantList outline() const { return m_outline; }
    int pageCount() const { return m_renderer.pageCount(); }
    double pageAspect() const;
    int wordCount() const { return m_renderer.wordCount(); }
    QStringList fonts() const { return m_fonts; }
    QStringList paperNames() const { return PaperDocument::paperNames(); }
    QStringList paperLabels() const;
    QStringList blendModes() const { return PaperDocument::blendModes(); }
    QVariantList exportFormats() const;
    bool exporting() const { return m_exporting; }
    const PageRenderer &renderer() const { return m_renderer; }

    // Tells the window to show this document: used when its tab is picked.
    void activate();

    Snapshot snapshot() const;
    // Tests and the command line load synchronously; the window goes through the picker.
    bool loadFile(const QString &path, QString *error = nullptr);
    bool saveFile(const QString &path, QString *error = nullptr);
    // Brings the preview up to date now instead of after the typing pause.
    void flush();

    Q_INVOKABLE void setText(const QString &text);
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void newDocument();
    Q_INVOKABLE void openDocument();
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAs();
    Q_INVOKABLE void exportAs(const QString &formatId);
    Q_INVOKABLE void insertImage();
    // Where on the page the new layer goes, as fractions of its width and
    // height (the pointer, or the middle), and which page it's for (0: all).
    Q_INVOKABLE void addImageLayer(double fx, double fy, int page);
    // A frame drawn on the page first: the picked image fills this box.
    Q_INVOKABLE void addImageLayerAtRect(double x, double y, double w, double h, int page);
    Q_INVOKABLE void addTextLayer(double fx, double fy, int page);
    Q_INVOKABLE void setLayer(int index, const QString &key, const QVariant &value);
    Q_INVOKABLE void setLayerRect(int index, double x, double y, double w, double h);
    Q_INVOKABLE void moveLayer(int index, double dx, double dy);
    // Shifts the picture inside its own frame (the crop point), in page fractions.
    Q_INVOKABLE void panLayer(int index, double dx, double dy);
    // The layer's box as fractions of the page: x, y, w, h.
    Q_INVOKABLE QVariantMap layerRect(int index) const;
    Q_INVOKABLE void addPageStyle(int page);
    Q_INVOKABLE void removePageStyle(int index);
    Q_INVOKABLE void setPageStyle(int index, const QString &key, const QVariant &value);
    Q_INVOKABLE void pickPageBackground(int index);
    Q_INVOKABLE void removeLayer(int index);
    // Which layer (the top one) is under a point of a page, given as fractions; -1 for none.
    Q_INVOKABLE int layerAt(int page, double fx, double fy) const;
    Q_INVOKABLE bool layerOnPage(int index, int page) const;
    Q_INVOKABLE QString relativeToDocument(const QString &path) const;

signals:
    void documentLoaded();
    void fileChanged();
    void dirtyChanged();
    void settingsChanged();
    void layersChanged();
    void layerNamesChanged();
    void selectedLayerChanged();
    void layoutChanged();
    void exportingChanged();
    // The preview needs repainting (layout or a layer changed).
    void renderChanged();
    // Markdown for the editor to put at its cursor.
    void insertRequested(const QString &markdown);
    void message(const QString &text, bool error);

private:
    QString serialized() const;
    void touch();
    void scheduleBuild();
    void rebuild();
    void markClean();
    void emitLayersChanged(bool namesChanged);
    void addLayer(QVariantMap layer, double fx, double fy, int page);
    void runExport(const QString &formatId, const QString &path);
    void handleImage(const QUrl &url, int tag);
    QString suggestedBase() const;

    FilePicker *m_picker;
    PageRenderer m_renderer;
    QTimer m_buildTimer;
    QString m_body;
    QVariantMap m_settings;
    QVariantList m_layers;
    QStringList m_extra;
    QString m_path;
    QString m_saved;
    bool m_dirty = false;
    bool m_exporting = false;
    int m_selected = -1;
    QVariantList m_outline;
    QStringList m_fonts;
    QString m_pendingFormat;
    int m_bgTarget = -1;
    struct Placement {
        double fx = 0.5, fy = 0.5;
        int page = 0;
        bool hasRect = false;
        double x = 0, y = 0, w = 0.4, h = 0.3;
    } m_placement;
};
