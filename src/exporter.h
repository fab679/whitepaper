#pragma once

#include <QList>
#include <QString>

#include "paperdocument.h"

namespace Exporter {

struct Format {
    QString id;          // "pdf", "epub", ...
    QString label;       // "PDF", "EPUB": names, not sentences, so not translated
    QString extension;   // without the dot
};

struct Result {
    bool ok = false;
    QString error;
    QStringList warnings;   // missing images and the like: the file was still written
};

QList<Format> formats();
// Safe to call from a worker thread: it builds its own pages from the snapshot.
Result exportDocument(const Snapshot &snapshot, const QString &formatId, const QString &path);

// The Markdown with its [TOC] line written out as a list, for the .md export.
QString expandedMarkdown(const QString &body);

} // namespace Exporter
