#pragma once

#include <QByteArray>
#include <QIODevice>
#include <QList>
#include <QString>

// A minimal ZIP writer: every entry is stored, not compressed. That is all an
// EPUB (whose "mimetype" entry must be stored and first) or a DOCX needs, and
// it keeps the exporters free of private Qt headers.
class ZipWriter {
public:
    explicit ZipWriter(QIODevice *out) : m_out(out) {}

    void add(const QString &name, const QByteArray &data);
    // Writes the central directory. False when any write failed.
    bool finish();

    static quint32 crc32(const QByteArray &data);

private:
    struct Entry {
        QByteArray name;
        quint32 crc = 0;
        quint32 size = 0;
        quint32 offset = 0;
    };

    void put16(QByteArray &to, quint16 v);
    void put32(QByteArray &to, quint32 v);
    void write(const QByteArray &bytes);

    QIODevice *m_out;
    QList<Entry> m_entries;
    quint32 m_offset = 0;
    bool m_ok = true;
};
