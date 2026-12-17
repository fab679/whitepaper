#include "tabmanager.h"

#include <QSettings>

TabManager::TabManager(PickerFactory factory, QSettings *settings, QObject *parent)
    : QObject(parent), m_factory(std::move(factory)), m_settings(settings) {
    if (!m_settings)
        m_settings = new QSettings(this);
    addTab();
}

Backend *TabManager::addTab() {
    auto *backend = new Backend(m_factory ? m_factory() : nullptr, this);
    connect(backend, &Backend::fileChanged, this, &TabManager::tabsChanged);
    connect(backend, &Backend::dirtyChanged, this, &TabManager::tabsChanged);
    connect(backend, &Backend::message, this, &TabManager::message);
    connect(backend, &Backend::fileChanged, this, [this] { save(); });
    connect(backend, &Backend::dirtyChanged, this, [this] { save(); });
    m_tabs << backend;
    emit tabsChanged();
    // No save here: the constructor's first tab must not wipe the stored
    // session before restore() reads it. Every change after that — a file
    // opened, text typed, a tab picked or closed — saves on its own.
    return backend;
}

QVariantList TabManager::tabs() const {
    QVariantList out;
    for (const Backend *b : m_tabs)
        out << QVariantMap{{"title", b->fileName()}, {"dirty", b->dirty()}};
    return out;
}

Backend *TabManager::current() const {
    return m_tabs.value(m_current, nullptr);
}

Backend *TabManager::tab(int index) const {
    return m_tabs.value(index, nullptr);
}

int TabManager::firstDirty() const {
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs[i]->dirty())
            return i;
    return -1;
}

void TabManager::setCurrentIndex(int index) {
    index = qBound(0, index, int(m_tabs.size()) - 1);
    if (index == m_current)
        return;
    m_current = index;
    emit currentChanged();
    save();
}

void TabManager::newTab() {
    Backend *backend = addTab();
    backend->newDocument();
    setCurrentIndex(int(m_tabs.size()) - 1);
}

Backend *TabManager::pristineTarget() {
    Backend *found = current();
    if (found && found->filePath().isEmpty() && !found->dirty())
        return found;
    Backend *backend = addTab();
    setCurrentIndex(int(m_tabs.size()) - 1);
    return backend;
}

void TabManager::openDocument() {
    pristineTarget()->openDocument();
}

QString TabManager::openPath(const QString &path) {
    Backend *target = pristineTarget();
    QString error;
    if (!target->loadFile(path, &error)) {
        emit message(error, true);
        return error;
    }
    return {};
}

bool TabManager::closeTab(int index) {
    if (index < 0 || index >= m_tabs.size())
        return true;
    if (m_tabs[index]->dirty())
        return false;
    forceCloseTab(index);
    return true;
}

void TabManager::forceCloseTab(int index) {
    if (index < 0 || index >= m_tabs.size())
        return;
    if (m_tabs.size() == 1) {
        m_tabs.first()->newDocument();
        return;
    }
    Backend *was = current();
    Backend *gone = m_tabs.takeAt(index);
    gone->deleteLater();
    if (index < m_current)
        --m_current;
    else if (index == m_current)
        m_current = qMin(index, int(m_tabs.size()) - 1);
    emit tabsChanged();
    if (current() != was)
        emit currentChanged();
    save();
}

void TabManager::save() const {
    QStringList files;
    for (const Backend *backend : m_tabs)
        if (!backend->filePath().isEmpty())
            files << backend->filePath();
    m_settings->setValue("tabs/files", files);
    m_settings->setValue("tabs/current", m_current);
    m_settings->sync();
}

void TabManager::restore() {
    const QStringList files = m_settings->value("tabs/files").toStringList();
    bool first = true;
    for (const QString &file : files) {
        Backend *target;
        bool added = false;
        if (first && current()->filePath().isEmpty() && !current()->dirty()) {
            target = current();
        } else {
            target = addTab();
            added = true;
        }
        first = false;
        // A file that is gone is quietly skipped: it was moved or deleted.
        if (!target->loadFile(file) && added)
            forceCloseTab(m_tabs.indexOf(target));
    }
    setCurrentIndex(m_settings->value("tabs/current", 0).toInt());
    emit tabsChanged();
}
