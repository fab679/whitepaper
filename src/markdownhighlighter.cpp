#include "markdownhighlighter.h"

#include <QFontDatabase>
#include <QRegularExpression>
#include <QTextDocument>

namespace {

// A `{color:}` range rides across blocks in the block state: bit 0 is a code
// fence, the rest is the range's RGB plus one, so 0 and 1 stay fence-only.
QColor rangeFromState(int state) {
    if (state <= 1)
        return {};
    return QColor::fromRgb(0xFF000000u | quint32((state >> 1) - 1));
}

} // namespace

void MarkdownHighlighter::setQuickDocument(QQuickTextDocument *document) {
    if (document == m_document)
        return;
    m_document = document;
    QSyntaxHighlighter::setDocument(document ? document->textDocument() : nullptr);
    emit documentChanged();
}

void MarkdownHighlighter::highlightBlock(const QString &text) {
    const int n = int(text.size());
    const int prev = previousBlockState();
    auto setState = [&](bool fence, const QColor &range) {
        int state = fence ? 1 : 0;
        if (range.isValid())
            state |= (int(range.rgb() & 0xFFFFFF) + 1) << 1;
        setCurrentBlockState(state);
    };
    if (n == 0) {
        setState(prev > 0 && (prev & 1), rangeFromState(prev));
        return;
    }
    // One format per character, merged as each pattern is found, so bold inside
    // a heading or italic inside a link keep both.
    QList<QTextCharFormat> formats(n);
    auto apply = [&](int from, int length, const QTextCharFormat &format) {
        for (int i = from; i < from + length && i < n; ++i)
            formats[i].merge(format);
    };
    auto color = [](const QColor &c) {
        QTextCharFormat f;
        f.setForeground(c);
        return f;
    };
    const QTextCharFormat dim = color(m_dim);
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    QTextCharFormat italic;
    italic.setFontItalic(true);
    QTextCharFormat strike;
    strike.setFontStrikeOut(true);
    strike.setForeground(m_dim);
    QTextCharFormat mono;
    mono.setFontFamilies({QFontDatabase::systemFont(QFontDatabase::FixedFont).family()});
    mono.setBackground(m_codeBackground);

    QTextCharFormat badge = color(m_accent);
    badge.setFontWeight(QFont::Bold);
    badge.setBackground(m_codeBackground);

    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)"));
    const bool wasInFence = prev > 0 && (prev & 1);
    const QColor range = rangeFromState(prev);
    const bool isFence = fence.match(text).hasMatch();
    if (wasInFence || isFence) {
        apply(0, n, mono);
        if (isFence)
            apply(0, n, dim);
        setState(isFence ? !wasInFence : true, range);
    } else {
        // A `{color:}` range opens and closes here; its marker lines read as badges.
        static const QRegularExpression colorOpen(QStringLiteral("^\\s*\\{color:(.*)\\}\\s*$"),
                                                  QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression colorClose(QStringLiteral("^\\s*\\{/color\\}\\s*$"),
                                                   QRegularExpression::CaseInsensitiveOption);
        QColor active = range;
        bool isMarker = false;
        if (colorClose.match(text).hasMatch()) {
            apply(0, n, badge);
            active = QColor();
            isMarker = true;
        } else if (const auto c = colorOpen.match(text); c.hasMatch()) {
            const QColor opened(c.captured(1).trimmed());
            if (opened.isValid()) {
                apply(0, n, badge);
                active = opened;
                isMarker = true;
            }
        }

        static const QRegularExpression heading(QStringLiteral("^(\\s{0,3})(#{1,6})(\\s+)(.*)$"));
        static const QRegularExpression quote(QStringLiteral("^(\\s*>+\\s?)"));
        static const QRegularExpression list(QStringLiteral("^(\\s*)([-*+]|\\d+[.)])(\\s+)"));
        static const QRegularExpression rule(QStringLiteral("^\\s{0,3}([-*_])(\\s*\\1){2,}\\s*$"));
        static const QRegularExpression marker(QStringLiteral("^\\s*(\\[TOC\\]|\\{pagebreak\\}|\\\\pagebreak)\\s*$"),
                                               QRegularExpression::CaseInsensitiveOption);

        if (const auto m = heading.match(text); m.hasMatch()) {
            const int level = int(m.captured(2).size());
            QTextCharFormat h;
            h.setFontWeight(QFont::Bold);
            h.setForeground(m_accent);
            static const int steps[] = {0, 3, 2, 1, 1, 0, 0};
            h.setProperty(QTextFormat::FontSizeAdjustment, steps[level]);
            if (!m_headingFont.isEmpty())
                h.setFontFamilies({m_headingFont});
            apply(m.capturedStart(2), n - m.capturedStart(2), h);
            apply(m.capturedStart(2), int(m.captured(2).size()), color(m_dim));
        } else if (rule.match(text).hasMatch()) {
            apply(0, n, dim);
        } else if (marker.match(text).hasMatch()) {
            apply(0, n, badge);
        } else {
            if (const auto m = quote.match(text); m.hasMatch()) {
                apply(0, int(m.captured(1).size()), color(m_accent));
                QTextCharFormat q = italic;
                q.setForeground(m_dim.lighter(115));
                apply(int(m.captured(1).size()), n, q);
            }
            if (const auto m = list.match(text); m.hasMatch()) {
                QTextCharFormat bullet = color(m_accent);
                bullet.setFontWeight(QFont::Bold);
                apply(m.capturedStart(2), int(m.captured(2).size()), bullet);
            }
        }

        // Inline patterns, outermost last so their markers stay dim.
        auto inlinePattern = [&](const QString &pattern, int markerLength, const QTextCharFormat &format) {
            const QRegularExpression re(pattern);
            for (auto it = re.globalMatch(text); it.hasNext();) {
                const auto m = it.next();
                apply(m.capturedStart(), int(m.capturedLength()), format);
                apply(m.capturedStart(), markerLength, dim);
                apply(m.capturedEnd() - markerLength, markerLength, dim);
            }
        };
        inlinePattern(QStringLiteral("(?<![\\\\*])\\*\\*(?=\\S)(.+?)(?<=\\S)\\*\\*"), 2, bold);
        inlinePattern(QStringLiteral("(?<![\\\\\\w])__(?=\\S)(.+?)(?<=\\S)__(?!\\w)"), 2, bold);
        inlinePattern(QStringLiteral("(?<![\\\\*\\w])\\*(?=[^\\s*])(.+?)(?<=[^\\s*])\\*(?![*\\w])"), 1, italic);
        inlinePattern(QStringLiteral("(?<![\\\\\\w])_(?=[^\\s_])(.+?)(?<=[^\\s_])_(?![_\\w])"), 1, italic);
        inlinePattern(QStringLiteral("~~(?=\\S)(.+?)(?<=\\S)~~"), 2, strike);

        static const QRegularExpression code(QStringLiteral("`[^`]+`"));
        QList<QPair<int, int>> codeRanges;
        for (auto it = code.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            codeRanges << qMakePair(m.capturedStart(), int(m.capturedLength()));
            apply(m.capturedStart(), int(m.capturedLength()), mono);
            apply(m.capturedStart(), 1, dim);
            apply(m.capturedEnd() - 1, 1, dim);
        }
        static const QRegularExpression link(QStringLiteral("(!?)\\[([^\\]]*)\\]\\(([^)]*)\\)"));
        for (auto it = link.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            QTextCharFormat label = color(m_accent);
            label.setFontUnderline(m.captured(1).isEmpty());
            apply(m.capturedStart(2), int(m.capturedLength(2)), label);
            apply(m.capturedStart(), m.capturedStart(2) - m.capturedStart(), dim);
            apply(m.capturedEnd(2), int(m.capturedEnd() - m.capturedEnd(2)), dim);
        }

        // `{{#hex|text}}` paints its text, anywhere but in code.
        auto inCode = [&](int at) {
            for (const auto &r : codeRanges)
                if (at >= r.first && at < r.first + r.second)
                    return true;
            return false;
        };
        static const QRegularExpression span(QStringLiteral("\\{\\{#([0-9a-fA-F]{3}(?:[0-9a-fA-F]{3})?)\\|(.*?)\\}\\}"));
        for (auto it = span.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            if (m.captured(2).isEmpty() || inCode(m.capturedStart()))
                continue;
            apply(m.capturedStart(2), int(m.capturedLength(2)), color(QColor(QLatin1Char('#') + m.captured(1))));
            apply(m.capturedStart(), m.capturedStart(2) - m.capturedStart(), dim);
            apply(m.capturedEnd(2), int(m.capturedEnd() - m.capturedEnd(2)), dim);
        }
        // A `{color:}` range tints the line around code spans.
        if (active.isValid() && !isMarker) {
            const QTextCharFormat tint = color(active);
            int from = 0;
            for (const auto &r : codeRanges) {
                apply(from, r.first - from, tint);
                from = r.first + r.second;
            }
            apply(from, n - from, tint);
        }
        setState(false, active);
    }

    for (int start = 0; start < n;) {
        int end = start + 1;
        while (end < n && formats[end] == formats[start])
            ++end;
        if (formats[start].properties().size() > 0)
            setFormat(start, end - start, formats[start]);
        start = end;
    }
}
