#include "zipwriter.h"

#include <array>

namespace {
// 1980-01-01 00:00, the earliest time a ZIP can hold: entries carry no clock,
// so the same document always exports to the same bytes.
constexpr quint16 kDosTime = 0;
constexpr quint16 kDosDate = (0 << 9) | (1 << 5) | 1;

const std::array<quint32, 256> &crcTable() {
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> t{};
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[n] = c;
        }
        return t;
    }();
    return table;
}
} // namespace

quint32 ZipWriter::crc32(const QByteArray &data) {
    const auto &table = crcTable();
    quint32 c = 0xFFFFFFFFu;
    for (const char byte : data)
        c = table[(c ^ static_cast<quint8>(byte)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void ZipWriter::put16(QByteArray &to, quint16 v) {
    to.append(char(v & 0xFF));
    to.append(char(v >> 8));
}

void ZipWriter::put32(QByteArray &to, quint32 v) {
    put16(to, quint16(v & 0xFFFF));
    put16(to, quint16(v >> 16));
}

void ZipWriter::write(const QByteArray &bytes) {
    if (m_out->write(bytes) != bytes.size())
        m_ok = false;
    m_offset += quint32(bytes.size());
}

void ZipWriter::add(const QString &name, const QByteArray &data) {
    Entry entry;
    entry.name = name.toUtf8();
    entry.crc = crc32(data);
    entry.size = quint32(data.size());
    entry.offset = m_offset;

    QByteArray header;
    put32(header, 0x04034b50);
    put16(header, 20);       // version needed
    put16(header, 0x0800);   // names are UTF-8
    put16(header, 0);        // stored
    put16(header, kDosTime);
    put16(header, kDosDate);
    put32(header, entry.crc);
    put32(header, entry.size);
    put32(header, entry.size);
    put16(header, quint16(entry.name.size()));
    put16(header, 0);        // no extra field, as EPUB asks of its first entry
    header.append(entry.name);
    write(header);
    write(data);
    m_entries.append(entry);
}

bool ZipWriter::finish() {
    const quint32 directoryStart = m_offset;
    for (const Entry &entry : std::as_const(m_entries)) {
        QByteArray rec;
        put32(rec, 0x02014b50);
        put16(rec, 20);
        put16(rec, 20);
        put16(rec, 0x0800);
        put16(rec, 0);
        put16(rec, kDosTime);
        put16(rec, kDosDate);
        put32(rec, entry.crc);
        put32(rec, entry.size);
        put32(rec, entry.size);
        put16(rec, quint16(entry.name.size()));
        put16(rec, 0);
        put16(rec, 0);
        put16(rec, 0);
        put16(rec, 0);
        put32(rec, 0);
        put32(rec, entry.offset);
        rec.append(entry.name);
        write(rec);
    }
    QByteArray end;
    put32(end, 0x06054b50);
    put16(end, 0);
    put16(end, 0);
    put16(end, quint16(m_entries.size()));
    put16(end, quint16(m_entries.size()));
    put32(end, m_offset - directoryStart);
    put32(end, directoryStart);
    put16(end, 0);
    write(end);
    return m_ok;
}
