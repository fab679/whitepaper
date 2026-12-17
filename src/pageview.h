#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

class Backend;

// One page of the preview. It paints through the same PageRenderer the PDF
// export uses, so the page on screen is the page in the file.
class PageView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *backend READ backend WRITE setBackend NOTIFY backendChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)

public:
    explicit PageView(QQuickItem *parent = nullptr);

    QObject *backend() const;
    void setBackend(QObject *backend);
    int page() const { return m_page; }
    void setPage(int page);

    void paint(QPainter *painter) override;

signals:
    void backendChanged();
    void pageChanged();

private:
    QPointer<Backend> m_backend;
    int m_page = 0;
};

void registerPaperTypes();
