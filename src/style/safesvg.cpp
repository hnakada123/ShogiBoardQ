/// @file safesvg.cpp
/// @brief 非信頼 SVG の静的安全性検証およびメモリ上レンダリングの実装

#include "safesvg.h"

#include <QBuffer>
#include <QIconEngine>
#include <QImageReader>
#include <QPainter>
#include <QPixmap>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>
#include <QtMath>

namespace SafeSvg {

namespace {

bool isSafeLocalFragment(const QString& value)
{
    static const QRegularExpression re(QStringLiteral("^#[A-Za-z_][A-Za-z0-9_.:-]{0,127}$"));
    return re.match(value).hasMatch();
}

bool isForbiddenElement(const QString& lowerTag)
{
    static const QSet<QString> kForbidden = {
        QStringLiteral("script"),
        QStringLiteral("foreignobject"),
        QStringLiteral("iframe"),
        QStringLiteral("object"),
        QStringLiteral("embed"),
        QStringLiteral("applet"),
        QStringLiteral("audio"),
        QStringLiteral("video"),
        QStringLiteral("use"),
        QStringLiteral("feimage"),
        QStringLiteral("filter"),
        QStringLiteral("pattern"),
        QStringLiteral("mask"),
        QStringLiteral("marker"),
        QStringLiteral("style"),
        QStringLiteral("animate"),
        QStringLiteral("animatemotion"),
        QStringLiteral("animatetransform"),
        QStringLiteral("set"),
        QStringLiteral("a"),
        QStringLiteral("handler"),
        QStringLiteral("listener"),
        QStringLiteral("font-face-uri"),
        QStringLiteral("mpath"),
        QStringLiteral("tref"),
        QStringLiteral("discard"),
    };
    if (kForbidden.contains(lowerTag)) return true;
    // SVG フィルタプリミティブ（fe*）は一律禁止（CVE 攻撃面削減・<feImage> 変種対策）
    if (lowerTag.startsWith(QLatin1String("fe"))) return true;
    return false;
}

bool validateBundledPngDataUri(const QString& rawHref, QString& errorMessage)
{
    const QString trimmed = rawHref.trimmed();
    static constexpr QLatin1StringView kPrefix("data:image/png;base64,");
    if (!trimmed.startsWith(kPrefix, Qt::CaseInsensitive)) {
        errorMessage = QStringLiteral("Bundled SVG <image> must use a base64 PNG data URI");
        return false;
    }
    const QString b64Text = trimmed.mid(kPrefix.size());
    const qint64 maxB64Chars = ((kMaxEmbeddedRasterBytes + 2) / 3) * 4 + (kMaxEmbeddedRasterBytes / 32) + 64;
    if (b64Text.isEmpty() || b64Text.size() > maxB64Chars) {
        errorMessage = QStringLiteral("Embedded PNG data URI exceeds size limit");
        return false;
    }
    const QByteArray decoded = QByteArray::fromBase64(b64Text.toLatin1());
    if (decoded.isEmpty() || decoded.size() > kMaxEmbeddedRasterBytes) {
        errorMessage = QStringLiteral("Embedded PNG payload is empty or exceeds size limit");
        return false;
    }
    QByteArray copy = decoded;
    QBuffer buffer(&copy);
    if (!buffer.open(QIODevice::ReadOnly)) {
        errorMessage = QStringLiteral("Failed to open embedded PNG buffer");
        return false;
    }
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAllocationLimit(kAllocationLimitMb);
    if (reader.format().toLower() != QByteArrayLiteral("png")) {
        errorMessage = QStringLiteral("Embedded <image> payload is not a valid PNG");
        return false;
    }
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0
        || size.width() > kMaxEmbeddedRasterDimension || size.height() > kMaxEmbeddedRasterDimension) {
        errorMessage = QStringLiteral("Embedded PNG dimensions exceed allowed bounds");
        return false;
    }
    return true;
}

/// 属性値中のすべての url(...) 参照がローカルフラグメント (#id) のみであることを検証する
bool validateAttributeUrls(const QString& value, QString& errorMessage)
{
    const QString lower = value.toLower();
    if (lower.contains(QLatin1String("@import")) || lower.contains(QLatin1String("javascript:"))
        || lower.contains(QLatin1String("vbscript:")) || lower.contains(QLatin1String("expression("))
        || lower.contains(QLatin1String("data:"))) {
        errorMessage = QStringLiteral("Disallowed URI or CSS directive in SVG attribute");
        return false;
    }

    qsizetype pos = 0;
    while (pos < lower.size()) {
        const qsizetype idx = lower.indexOf(QLatin1String("url"), pos);
        if (idx < 0) break;
        // "url" が識別子の一部（例: "curl"）でないか確認する
        if (idx > 0) {
            const QChar prev = lower.at(idx - 1);
            if (prev.isLetterOrNumber() || prev == QLatin1Char('_') || prev == QLatin1Char('-')) {
                pos = idx + 3;
                continue;
            }
        }
        qsizetype p = idx + 3;
        while (p < value.size() && value.at(p).isSpace()) ++p;
        if (p >= value.size() || value.at(p) != QLatin1Char('(')) {
            pos = idx + 3;
            continue;
        }
        const qsizetype closeParen = value.indexOf(QLatin1Char(')'), p + 1);
        if (closeParen < 0) {
            errorMessage = QStringLiteral("Malformed url(...) in SVG attribute");
            return false;
        }
        QString inner = value.mid(p + 1, closeParen - (p + 1)).trimmed();
        if (inner.size() >= 2
            && ((inner.startsWith(QLatin1Char('"')) && inner.endsWith(QLatin1Char('"')))
                || (inner.startsWith(QLatin1Char('\'')) && inner.endsWith(QLatin1Char('\''))))) {
            inner = inner.mid(1, inner.size() - 2).trimmed();
        }
        if (!isSafeLocalFragment(inner)) {
            errorMessage = QStringLiteral("External or invalid url(...) reference is not allowed in SVG");
            return false;
        }
        pos = closeParen + 1;
    }
    return true;
}

class MemorySvgIconEngine final : public QIconEngine
{
public:
    explicit MemorySvgIconEngine(QByteArray bytes)
        : m_bytes(std::move(bytes))
    {
    }

    QSize actualSize(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        Q_UNUSED(mode)
        Q_UNUSED(state)
        return size;
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        if (!painter || rect.isEmpty()) return;
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap pm = scaledPixmap(rect.size(), mode, state, dpr > 0.0 ? dpr : 1.0);
        if (!pm.isNull()) {
            painter->drawPixmap(rect, pm);
        }
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        Q_UNUSED(mode)
        Q_UNUSED(state)
        if (size.isEmpty() || scale <= 0.0) return {};
        const QSize pixelSize(qMax(1, qRound(size.width() * scale)), qMax(1, qRound(size.height() * scale)));
        const QImage img = renderSvgBytes(m_bytes, pixelSize);
        if (img.isNull()) return {};
        QPixmap pm = QPixmap::fromImage(img);
        pm.setDevicePixelRatio(scale);
        return pm;
    }

    QIconEngine* clone() const override
    {
        return new MemorySvgIconEngine(m_bytes);
    }

private:
    QByteArray m_bytes;
};

bool validateStartElement(const QXmlStreamReader& xml, const QString& tag, Policy policy,
                          int& embeddedImageCount, QString& errorMessage)
{
    if (isForbiddenElement(tag)) {
        errorMessage = QStringLiteral("Disallowed SVG element: <%1>").arg(tag);
        return false;
    }
    const QXmlStreamAttributes attrs = xml.attributes();
    if (attrs.size() > kMaxAttributesPerElement) {
        errorMessage = QStringLiteral("SVG element exceeds maximum attribute count");
        return false;
    }
    const bool isImageTag = (tag == QLatin1String("image"));
    if (isImageTag) {
        if (policy == Policy::StrictCustom) {
            errorMessage = QStringLiteral("SVG <image> element is not allowed in custom piece packs");
            return false;
        }
        ++embeddedImageCount;
        if (embeddedImageCount > kMaxEmbeddedImages) {
            errorMessage = QStringLiteral("SVG exceeds maximum embedded image count");
            return false;
        }
    }
    bool imageHasValidHref = false;
    for (const QXmlStreamAttribute& attr : attrs) {
        const QString attrName = attr.name().toString().toLower();
        const QString attrVal = attr.value().toString();
        if (attrName.startsWith(QLatin1String("on"))) {
            errorMessage = QStringLiteral("SVG event handler attribute is not allowed: %1").arg(attrName);
            return false;
        }
        if (attrName == QLatin1String("href") || attrName == QLatin1String("src")) {
            if (isImageTag) {
                if (!validateBundledPngDataUri(attrVal, errorMessage)) return false;
                imageHasValidHref = true;
            } else if (!isSafeLocalFragment(attrVal.trimmed())) {
                errorMessage = QStringLiteral("External or invalid href reference is not allowed in SVG");
                return false;
            }
            continue;
        }
        if (!validateAttributeUrls(attrVal, errorMessage)) return false;
    }
    if (isImageTag && !imageHasValidHref) {
        errorMessage = QStringLiteral("SVG <image> element requires a validated PNG data URI");
        return false;
    }
    return true;
}

} // namespace

bool validateSvgBytes(const QByteArray& bytes, Policy policy, QString& errorMessage)
{
    if (bytes.isEmpty()) {
        errorMessage = QStringLiteral("SVG file is empty");
        return false;
    }
    if (bytes.contains('\0')) {
        errorMessage = QStringLiteral("SVG contains NUL bytes");
        return false;
    }

    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(0);

    bool foundSvgRoot = false;
    int elementCount = 0;
    int depth = 0;
    int embeddedImageCount = 0;

    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            errorMessage = QStringLiteral("DTD and entity declarations are not allowed in SVG");
            return false;
        }
        if (token == QXmlStreamReader::ProcessingInstruction) {
            errorMessage = QStringLiteral("XML processing instructions are not allowed in SVG");
            return false;
        }
        if (token == QXmlStreamReader::EndElement) {
            if (depth > 0) --depth;
            continue;
        }
        if (token != QXmlStreamReader::StartElement) continue;

        const QString tag = xml.name().toString().toLower();
        if (!foundSvgRoot) {
            if (tag != QLatin1String("svg")) {
                errorMessage = QStringLiteral("Root element is not <svg>");
                return false;
            }
            foundSvgRoot = true;
        }
        if (++elementCount > kMaxElements) {
            errorMessage = QStringLiteral("SVG exceeds maximum element count (%1)").arg(kMaxElements);
            return false;
        }
        if (++depth > kMaxNestingDepth) {
            errorMessage = QStringLiteral("SVG exceeds maximum nesting depth (%1)").arg(kMaxNestingDepth);
            return false;
        }
        if (!validateStartElement(xml, tag, policy, embeddedImageCount, errorMessage)) return false;
    }

    if (xml.hasError()) {
        errorMessage = QStringLiteral("Invalid SVG XML: %1").arg(xml.errorString());
        return false;
    }
    if (!foundSvgRoot) {
        errorMessage = QStringLiteral("Root element is not <svg>");
        return false;
    }
    return true;
}

QImage renderSvgBytes(const QByteArray& bytes, const QSize& pixelSize)
{
    if (bytes.isEmpty() || !pixelSize.isValid() || pixelSize.width() <= 0 || pixelSize.height() <= 0) {
        return {};
    }
    const QSize clamped(qMin(pixelSize.width(), kMaxEmbeddedRasterDimension),
                        qMin(pixelSize.height(), kMaxEmbeddedRasterDimension));
    QByteArray copy = bytes;
    QBuffer buffer(&copy);
    if (!buffer.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buffer, QByteArrayLiteral("svg"));
    reader.setAllocationLimit(kAllocationLimitMb);
    reader.setScaledSize(clamped);
    return reader.read();
}

QIcon createMemorySvgIcon(const QByteArray& bytes)
{
    if (bytes.isEmpty()) return {};
    return QIcon(new MemorySvgIconEngine(bytes));
}

} // namespace SafeSvg
