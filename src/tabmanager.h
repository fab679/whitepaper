#pragma once

#include <QObject>
#include <QVariantList>
#include <functional>

#include "backend.h"

class QSettings;

// One window holds any number of documents in tabs. Each tab is its own
// Backend, so typing, layers and exports never leak across. The open tabs
// are remembered, and reopened on the next launch unless they were closed.
class TabManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(int count READ count NOTIFY tabsChanged)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
public:
    using PickerFactory = std::function<FilePicker *()>;
    // Tests pass a picker factory and their own settings; the app passes
    // neither and gets desktop pickers and the real session.
    explicit TabManager(PickerFactory factory = {}, QSettings *settings = nullptr, QObject *parent = nullptr);

    int currentIndex() const { return m_current; }
    int count() const { return int(m_tabs.size()); }
    QVariantList tabs() const;
    Backend *current() const;
    Backend *tab(int index) const;
    // The first tab with unsaved work, or -1.
    Q_INVOKABLE int firstDirty() const;
    Q_INVOKABLE void setCurrentIndex(int index);
    Q_INVOKABLE void newTab();
    // A new tab, or the current one when it is still a blank page.
    Q_INVOKABLE void openDocument();
    // Empty when the file opened, otherwise why it didn't.
    Q_INVOKABLE QString openPath(const QString &path);
    // Closes a clean tab; a dirty one stays and answers false, so the
    // window can ask first. The last tab is emptied, never removed.
    Q_INVOKABLE bool closeTab(int index);
    Q_INVOKABLE void forceCloseTab(int index);
    // Brings back the tabs from the last session; one fresh tab when none.
    Q_INVOKABLE void restore();

signals:
    void tabsChanged();
    void currentChanged();
    void message(const QString &text, bool error);

private:
    Backend *addTab();
    Backend *pristineTarget();
    void save() const;

    PickerFactory m_factory;
    QSettings *m_settings;
    QList<Backend *> m_tabs;
    int m_current = 0;
};
