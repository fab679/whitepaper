#pragma once

#include <QColor>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>

// Styles the Markdown as it is typed, in the editor itself: **bold** turns
// bold with its stars dimmed, a # line becomes a larger heading, and so on.
class MarkdownHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *document READ quickDocument WRITE setQuickDocument NOTIFY documentChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY styleChanged)
    Q_PROPERTY(QColor dim MEMBER m_dim NOTIFY styleChanged)
    Q_PROPERTY(QColor ink MEMBER m_ink NOTIFY styleChanged)
    Q_PROPERTY(QColor codeBackground MEMBER m_codeBackground NOTIFY styleChanged)
    Q_PROPERTY(QString headingFont MEMBER m_headingFont NOTIFY styleChanged)

public:
    explicit MarkdownHighlighter(QObject *parent = nullptr) : QSyntaxHighlighter(parent) {
        connect(this, &MarkdownHighlighter::styleChanged, this, [this] { rehighlight(); });
    }

    QQuickTextDocument *quickDocument() const { return m_document; }
    void setQuickDocument(QQuickTextDocument *document);

signals:
    void documentChanged();
    void styleChanged();

protected:
    void highlightBlock(const QString &text) override;

private:
    QQuickTextDocument *m_document = nullptr;
    QColor m_accent{"#2b5fd9"};
    QColor m_dim{"#888888"};
    QColor m_ink{"#222222"};
    QColor m_codeBackground{"#20808080"};
    QString m_headingFont;
};
