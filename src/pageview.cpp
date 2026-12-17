#include "pageview.h"

#include <QPainter>
#include <QtQml>

#include "backend.h"
#include "markdownhighlighter.h"

PageView::PageView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    // The raster engine: it is the one that draws blend modes.
    setRenderTarget(QQuickPaintedItem::Image);
    setAntialiasing(true);
    setOpaquePainting(true);
}

QObject *PageView::backend() const {
    return m_backend;
}

void PageView::setBackend(QObject *object) {
    auto *backend = qobject_cast<Backend *>(object);
    if (backend == m_backend)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = backend;
    if (m_backend)
        connect(m_backend, &Backend::renderChanged, this, [this] { update(); });
    emit backendChanged();
    update();
}

void PageView::setPage(int page) {
    if (page == m_page)
        return;
    m_page = page;
    emit pageChanged();
    update();
}

void PageView::paint(QPainter *painter) {
    if (!m_backend || m_page < 0 || m_page >= m_backend->renderer().pageCount())
        return;
    const QSizeF page = m_backend->renderer().pageSize();
    if (page.width() <= 0)
        return;
    painter->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    const double scale = width() / page.width();
    painter->scale(scale, scale);
    m_backend->renderer().paintPage(painter, m_page, m_backend->selectedLayer());
}

void registerPaperTypes() {
    static const bool registered = [] {
        qmlRegisterType<PageView>("Paper", 1, 0, "PageView");
        qmlRegisterType<MarkdownHighlighter>("Paper", 1, 0, "MarkdownHighlighter");
        return true;
    }();
    Q_UNUSED(registered);
}
