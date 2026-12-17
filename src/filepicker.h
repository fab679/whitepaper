#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>

// What the app asks of a file dialog. The portal-backed one is the real one;
// tests inject a fake so no dialog is ever shown.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openDocument() = 0;
    // `tag` rides along and comes back with the chosen image, so one picker
    // can serve "insert into the text" and "add as a layer".
    virtual void openImage(int tag) = 0;
    virtual void saveDocument(const QUrl &suggestedUrl) = 0;
    // `label` names the format ("PDF document"); `patterns` are globs like "*.pdf".
    virtual void exportFile(const QUrl &suggestedUrl, const QString &label, const QStringList &patterns) = 0;

signals:
    void documentSelected(const QUrl &url);
    void imageSelected(const QUrl &url, int tag);
    void saveSelected(const QUrl &url);
    void exportSelected(const QUrl &url);
    void failed(const QString &message);
};
