#include "paperdocument.h"

#include <QColor>
#include <QDir>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

namespace PaperDocument {

namespace {

struct Paper {
    const char *name;
    const char *label;
    double width;
    double height;
};

// Points: 1/72 inch.
const Paper kPapers[] = {
    {"a4", "A4", 595.276, 841.890},
    {"letter", "US Letter", 612.0, 792.0},
    {"a5", "A5", 419.528, 595.276},
    {"trade", "Trade 6 × 9 in", 432.0, 648.0},
    {"legal", "US Legal", 612.0, 1008.0},
};

QString color(const QVariant &value, const QString &fallback) {
    const QColor c(value.toString());
    return c.isValid() ? c.name() : fallback;
}

double number(const QVariantMap &m, const QString &key, double fallback, double low, double high) {
    bool ok = false;
    const double v = m.value(key).toDouble(&ok);
    return ok ? qBound(low, v, high) : fallback;
}

QString jsonLine(const QJsonDocument &doc) {
    return QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
}

} // namespace

QStringList paperNames() {
    QStringList names;
    for (const Paper &p : kPapers)
        names << QString::fromLatin1(p.name);
    return names;
}

QString paperLabel(const QString &name) {
    for (const Paper &p : kPapers)
        if (name == QLatin1String(p.name))
            return QString::fromUtf8(p.label);
    return name;
}

QSizeF paperSize(const QString &name) {
    for (const Paper &p : kPapers)
        if (name == QLatin1String(p.name))
            return {p.width, p.height};
    return {kPapers[0].width, kPapers[0].height};
}

QStringList blendModes() {
    return {"normal", "multiply", "screen", "overlay", "darken", "lighten",
            "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion"};
}

QStringList layerFits() {
    return {"cover", "contain", "stretch"};
}

QStringList layerFrames() {
    return {"rect", "rounded", "ellipse"};
}

QString firstAvailableFont(const QStringList &candidates) {
    const QStringList families = QFontDatabase::families();
    for (const QString &candidate : candidates)
        if (families.contains(candidate, Qt::CaseInsensitive))
            return families.at(families.indexOf(QRegularExpression(
                QLatin1String("^") + QRegularExpression::escape(candidate) + QLatin1String("$"),
                QRegularExpression::CaseInsensitiveOption)));
    return {};
}

QStringList systemFonts() {
    QStringList out;
    for (const QString &family : QFontDatabase::families()) {
        if (family.startsWith('.'))
            continue;
        const auto systems = QFontDatabase::writingSystems(family);
        if (systems.size() == 1 && systems.first() == QFontDatabase::Symbol)
            continue;
        out << family;
    }
    return out;
}

QVariantMap defaultSettings() {
    QString body = firstAvailableFont({"Source Serif 4", "Source Serif Pro", "Charter", "Noto Serif",
                                       "Liberation Serif", "DejaVu Serif", "Times New Roman"});
    QString heading = firstAvailableFont({"Inter", "Noto Sans", "Liberation Sans", "DejaVu Sans", "Arial"});
    const QString general = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    if (body.isEmpty())
        body = general;
    if (heading.isEmpty())
        heading = general;

    QVariantMap s;
    s["paper"] = "a4";
    s["margin"] = 25.0;
    s["columns"] = 1;
    s["gap"] = 8.0;
    s["bodyFont"] = body;
    s["headingFont"] = heading;
    s["bodySize"] = 11.0;
    s["lineHeight"] = 1.5;
    s["justify"] = false;
    s["textColor"] = "#222222";
    s["titleColor"] = "";   // empty follows the text color
    s["accent"] = "#2b5fd9";
    s["pageColor"] = "#ffffff";
    s["pageNumbers"] = true;
    s["header"] = "";
    s["footer"] = "";
    s["titlePage"] = false;
    s["title"] = "";
    s["subtitle"] = "";
    s["author"] = "";
    s["date"] = "";
    s["titleSize"] = 38.0;
    s["subtitleSize"] = 16.0;
    s["authorSize"] = 11.0;
    s["chapterBreaks"] = false;
    s["tocTitle"] = "Contents";
    s["tocDepth"] = 3;
    s["pageStyles"] = QVariantList{};
    return s;
}

QVariantMap normalized(const QVariantMap &in) {
    const QVariantMap d = defaultSettings();
    QVariantMap s = d;
    for (auto it = in.begin(); it != in.end(); ++it)
        if (d.contains(it.key()))
            s[it.key()] = it.value();

    if (!paperNames().contains(s["paper"].toString()))
        s["paper"] = d["paper"];
    s["margin"] = number(s, "margin", 25.0, 8.0, 50.0);
    s["columns"] = int(number(s, "columns", 1, 1, 3));
    s["gap"] = number(s, "gap", 8.0, 3.0, 20.0);
    s["bodySize"] = number(s, "bodySize", 11.0, 7.0, 20.0);
    s["titleSize"] = number(s, "titleSize", 38.0, 8.0, 96.0);
    s["subtitleSize"] = number(s, "subtitleSize", 16.0, 6.0, 72.0);
    s["authorSize"] = number(s, "authorSize", 11.0, 6.0, 48.0);
    s["lineHeight"] = number(s, "lineHeight", 1.5, 1.0, 2.5);
    s["tocDepth"] = int(number(s, "tocDepth", 3, 1, 6));
    s["textColor"] = color(s["textColor"], d["textColor"].toString());
    s["titleColor"] = s["titleColor"].toString().trimmed().isEmpty()
                          ? QString()
                          : color(s["titleColor"], QString());
    s["accent"] = color(s["accent"], d["accent"].toString());
    s["pageColor"] = color(s["pageColor"], d["pageColor"].toString());
    for (const char *flag : {"justify", "pageNumbers", "titlePage", "chapterBreaks"})
        s[flag] = s[flag].toBool();
    for (const char *text : {"header", "footer", "title", "subtitle", "author", "date", "tocTitle", "bodyFont",
                             "headingFont"})
        s[text] = s[text].toString();
    if (s["bodyFont"].toString().isEmpty())
        s["bodyFont"] = d["bodyFont"];
    if (s["headingFont"].toString().isEmpty())
        s["headingFont"] = d["headingFont"];
    QVariantList styles;
    for (const QVariant &v : s.value("pageStyles").toList())
        styles << normalizedPageStyle(v.toMap());
    s["pageStyles"] = styles;
    return s;
}

QVariantMap defaultPageStyle() {
    QVariantMap s;
    s["pages"] = "1";
    s["pageColor"] = "";
    s["textColor"] = "";
    s["accent"] = "";
    s["header"] = "";
    s["footer"] = "";
    s["background"] = "";
    s["backgroundDim"] = 0.0;
    return s;
}

QVariantMap normalizedPageStyle(const QVariantMap &in) {
    const QVariantMap d = defaultPageStyle();
    QVariantMap s = d;
    for (auto it = in.begin(); it != in.end(); ++it)
        if (d.contains(it.key()))
            s[it.key()] = it.value();
    if (s["pages"].toString().trimmed().isEmpty())
        s["pages"] = "1";
    for (const char *key : {"pageColor", "textColor", "accent"}) {
        const QString v = s[key].toString().trimmed();
        // Empty keeps the document's color; anything else must be a real color.
        s[key] = v.isEmpty() ? QString() : color(v, QString());
    }
    for (const char *text : {"header", "footer", "background"})
        s[text] = s[text].toString();
    s["backgroundDim"] = number(s, "backgroundDim", 0.0, 0.0, 1.0);
    return s;
}

QVariantMap defaultLayer(const QString &kind) {
    QVariantMap l;
    l["kind"] = kind == QLatin1String("text") ? "text" : "image";
    l["source"] = "";
    l["text"] = "DRAFT";
    l["x"] = 0.1;
    l["y"] = 0.1;
    l["w"] = 0.4;
    l["h"] = 0.0;   // 0 keeps the picture's own aspect; otherwise the frame's height
    l["fit"] = "cover";
    l["cropX"] = 0.5;   // which part of the picture shows when the frame crops it
    l["cropY"] = 0.5;
    l["zoom"] = 1.0;
    l["frame"] = "rect";
    l["radius"] = 12.0;
    l["border"] = 0.0;
    l["borderColor"] = "#000000";
    l["rotation"] = 0.0;
    l["opacity"] = 1.0;
    l["blend"] = "normal";
    l["behind"] = false;
    l["fill"] = false;
    l["pages"] = "all";
    l["font"] = defaultSettings().value("headingFont");
    l["size"] = 96.0;
    l["color"] = "#000000";
    l["bold"] = true;
    return l;
}

QVariantMap normalizedLayer(const QVariantMap &in) {
    const QVariantMap d = defaultLayer(in.value("kind").toString());
    QVariantMap l = d;
    for (auto it = in.begin(); it != in.end(); ++it)
        if (d.contains(it.key()))
            l[it.key()] = it.value();
    l["x"] = number(l, "x", 0.1, -1.0, 2.0);
    l["y"] = number(l, "y", 0.1, -1.0, 2.0);
    l["w"] = number(l, "w", 0.4, 0.02, 3.0);
    l["h"] = number(l, "h", 0.0, 0.0, 3.0);
    l["cropX"] = number(l, "cropX", 0.5, 0.0, 1.0);
    l["cropY"] = number(l, "cropY", 0.5, 0.0, 1.0);
    l["zoom"] = number(l, "zoom", 1.0, 1.0, 4.0);
    l["radius"] = number(l, "radius", 12.0, 0.0, 72.0);
    l["border"] = number(l, "border", 0.0, 0.0, 24.0);
    l["rotation"] = number(l, "rotation", 0.0, -180.0, 180.0);
    l["opacity"] = number(l, "opacity", 1.0, 0.0, 1.0);
    l["size"] = number(l, "size", 96.0, 6.0, 400.0);
    l["color"] = color(l["color"], "#000000");
    l["borderColor"] = color(l["borderColor"], "#000000");
    if (!blendModes().contains(l["blend"].toString()))
        l["blend"] = "normal";
    if (!layerFits().contains(l["fit"].toString()))
        l["fit"] = "cover";
    if (!layerFrames().contains(l["frame"].toString()))
        l["frame"] = "rect";
    for (const char *flag : {"behind", "fill", "bold"})
        l[flag] = l[flag].toBool();
    if (l["pages"].toString().trimmed().isEmpty())
        l["pages"] = "all";
    return l;
}

QString resolvePath(const QString &path, const QString &baseDir) {
    if (path.isEmpty())
        return {};
    if (path.startsWith(QLatin1String("file:")))
        return QUrl(path).toLocalFile();
    if (QDir::isAbsolutePath(path))
        return path;
    return baseDir.isEmpty() ? path : QDir(baseDir).absoluteFilePath(path);
}

Parsed parse(const QString &fileText) {
    Parsed out;
    QString text = fileText;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));

    if (text.startsWith(QLatin1String("---\n"))) {
        int end = text.indexOf(QLatin1String("\n---\n"), 3);
        int skip = 5;
        if (end < 0 && text.endsWith(QLatin1String("\n---"))) {
            end = int(text.size()) - 4;
            skip = 4;
        }
        if (end >= 0) {
            const QStringList lines = text.mid(4, end - 3).split('\n');
            QVariantMap settings;
            QVariantMap plainKeys;
            for (const QString &line : lines) {
                if (line.startsWith(QLatin1String("paper: "))) {
                    const auto json = QJsonDocument::fromJson(line.mid(7).toUtf8());
                    if (json.isObject())
                        settings = json.object().toVariantMap();
                } else if (line.startsWith(QLatin1String("layers: "))) {
                    const auto json = QJsonDocument::fromJson(line.mid(8).toUtf8());
                    if (json.isArray())
                        out.layers = json.array().toVariantList();
                } else if (line.startsWith(QLatin1String("title: ")) || line.startsWith(QLatin1String("author: "))) {
                    // Written from the settings, so a JSON value wins when both are present.
                    const int colon = int(line.indexOf(':'));
                    plainKeys[line.left(colon)] = line.mid(colon + 2).trimmed();
                } else if (!line.trimmed().isEmpty()) {
                    out.extra << line;
                }
            }
            for (auto it = plainKeys.begin(); it != plainKeys.end(); ++it)
                if (!settings.contains(it.key()))
                    settings[it.key()] = it.value();
            out.settings = normalized(settings);
            for (QVariant &layer : out.layers)
                layer = normalizedLayer(layer.toMap());
            out.body = text.mid(end + skip);
            if (out.body.startsWith('\n'))
                out.body.remove(0, 1);
            return out;
        }
    }
    out.body = text;
    out.settings = defaultSettings();
    return out;
}

QString serialize(const QString &body, const QVariantMap &settings, const QVariantList &layers,
                  const QStringList &extra) {
    const QVariantMap s = normalized(settings);
    const QVariantMap defaults = defaultSettings();
    // Only what differs from the defaults is written, so a plain document
    // stays a plain file.
    QVariantMap changed;
    for (auto it = s.begin(); it != s.end(); ++it)
        if (it.value() != defaults.value(it.key()))
            changed[it.key()] = it.value();

    QStringList lines;
    if (!s["title"].toString().isEmpty())
        lines << QStringLiteral("title: ") + s["title"].toString().simplified();
    if (!s["author"].toString().isEmpty())
        lines << QStringLiteral("author: ") + s["author"].toString().simplified();
    if (!changed.isEmpty())
        lines << QStringLiteral("paper: ") + jsonLine(QJsonDocument(QJsonObject::fromVariantMap(changed)));
    if (!layers.isEmpty())
        lines << QStringLiteral("layers: ") + jsonLine(QJsonDocument(QJsonArray::fromVariantList(layers)));
    lines << extra;
    if (lines.isEmpty())
        return body;
    return QStringLiteral("---\n") + lines.join('\n') + QStringLiteral("\n---\n\n") + body;
}

} // namespace PaperDocument
