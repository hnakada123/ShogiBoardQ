/// @file piecesetgenerator.cpp
/// @brief アプリ内駒制作機能の生成エンジン実装

#include "piecesetgenerator.h"

#include "boardappearance.h"
#include "boundedfile.h"
#include "piecegraingenerator.h"
#include "pieceimageprovider.h"
#include "piecestylecatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QJsonDocument>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QRawFont>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTransform>
#include <QXmlStreamReader>

#include <cmath>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace {

struct StandardShape {
    QString pointsText;
    QPolygonF polygon;
    QStringList transformAttrs;
    QTransform transform;
};

struct GlyphLayoutEntry {
    QPainterPath path;
    QRectF bounds;
};

bool isRegularFileNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
#endif
    return true;
}

bool isRegularDirNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isDir()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
#endif
    return true;
}

QTransform parseSvgTransform(const QString& attr)
{
    static const QRegularExpression kMatrixRe(QStringLiteral(
        R"(matrix\(\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+)\s*\))"));
    const QRegularExpressionMatch mm = kMatrixRe.match(attr);
    if (mm.hasMatch()) {
        return QTransform(mm.captured(1).toDouble(), mm.captured(2).toDouble(),
                          mm.captured(3).toDouble(), mm.captured(4).toDouble(),
                          mm.captured(5).toDouble(), mm.captured(6).toDouble());
    }
    static const QRegularExpression kRotateRe(QStringLiteral(
        R"(rotate\(\s*([-+0-9.eE]+)(?:\s*[,\s]\s*([-+0-9.eE]+)\s*[,\s]\s*([-+0-9.eE]+))?\s*\))"));
    const QRegularExpressionMatch rm = kRotateRe.match(attr);
    if (rm.hasMatch()) {
        const double angle = rm.captured(1).toDouble();
        const double cx = rm.captured(2).isEmpty() ? 0.0 : rm.captured(2).toDouble();
        const double cy = rm.captured(3).isEmpty() ? 0.0 : rm.captured(3).toDouble();
        QTransform t;
        t.translate(cx, cy);
        t.rotate(angle);
        t.translate(-cx, -cy);
        return t;
    }
    return {};
}

bool readStandardShape(const QString& pieceId, bool gote, StandardShape& out)
{
    const QString side = gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_");
    QFile file(QStringLiteral(":/pieces/") + side + pieceId + QStringLiteral("45.svg"));
    if (!file.open(QIODevice::ReadOnly)) return false;

    QXmlStreamReader xml(&file);
    QStringList groupTransforms;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto attrs = xml.attributes();
            if (xml.name() == QLatin1String("g")) {
                groupTransforms.append(attrs.value(QLatin1String("transform")).toString());
            } else if (xml.name() == QLatin1String("polygon")) {
                out.pointsText = attrs.value(QLatin1String("points")).toString().trimmed();
                out.polygon.clear();
                const QStringList pairs =
                    out.pointsText.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                for (const QString& pair : pairs) {
                    const QStringList xy = pair.split(QLatin1Char(','));
                    if (xy.size() == 2) out.polygon.append(QPointF(xy[0].toDouble(), xy[1].toDouble()));
                }
                out.transformAttrs.clear();
                out.transform = QTransform();
                for (const QString& trAttr : std::as_const(groupTransforms)) {
                    if (!trAttr.isEmpty()) {
                        out.transformAttrs.append(trAttr);
                        out.transform = parseSvgTransform(trAttr) * out.transform;
                    }
                }
                return !out.polygon.isEmpty();
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("g") && !groupTransforms.isEmpty()) {
            groupTransforms.removeLast();
        }
    }
    return false;
}

const StandardShape* cachedStandardShape(int pieceIndex, bool gote)
{
    static std::array<std::optional<StandardShape>, PieceSetRecipe::kPieceCount * 2> s_cache;
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) return nullptr;
    const std::size_t slot = static_cast<std::size_t>(pieceIndex * 2 + (gote ? 1 : 0));
    if (!s_cache[slot].has_value()) {
        StandardShape shape;
        if (!readStandardShape(PieceSetRecipe::pieceId(pieceIndex), gote, shape)) return nullptr;
        s_cache[slot] = shape;
    }
    return &(*s_cache[slot]);
}

QRawFont resolveRawFont(const PieceSetRecipe& recipe, QString* errorOut)
{
    if (recipe.useFontFile) {
        const QString path = recipe.fontFilePath.trimmed();
        if (path.isEmpty()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("フォントファイルを指定してください。");
            return {};
        }
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix != QLatin1String("ttf") && suffix != QLatin1String("otf") && suffix != QLatin1String("ttc")) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("対応しているフォント形式は .ttf / .otf / .ttc です。");
            }
            return {};
        }
        if (!isRegularFileNoSymlink(path)) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("フォントファイルを読み込めません（存在しないかシンボリックリンクです）。");
            }
            return {};
        }
        QByteArray fontBytes;
        const BoundedFile::Result readRes = BoundedFile::read(path, PieceSetGenerator::kMaxFontFileBytes, fontBytes);
        if (readRes == BoundedFile::Result::TooLarge) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("フォントファイルのサイズが上限（32 MB）を超えています。");
            }
            return {};
        }
        if (readRes != BoundedFile::Result::Ok || fontBytes.isEmpty()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("フォントファイルを読み込めませんでした。");
            return {};
        }
        const QRawFont raw(fontBytes, 1000.0, QFont::PreferNoHinting);
        if (!raw.isValid()) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("有効なフォントファイルではありません。");
            return {};
        }
        return raw;
    }

    QFont font;
    if (!recipe.fontFamily.trimmed().isEmpty()) {
        font.setFamily(recipe.fontFamily.trimmed());
    } else {
        font.setFamily(PieceSetRecipe::defaultFontFamily());
    }
    font.setWeight(static_cast<QFont::Weight>(qBound(100, recipe.fontWeight, 900)));
    font.setPixelSize(1000);
    const QRawFont raw = QRawFont::fromFont(font);
    if (!raw.isValid()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("指定された書体を読み込めませんでした。");
        return {};
    }
    return raw;
}

QStringList splitCodePoints(const QString& text)
{
    QStringList chars;
    const QList<uint> ucs4 = text.trimmed().toUcs4();
    for (const uint cp : ucs4) {
        if (QChar::isSpace(cp)) continue;
        const char32_t c32 = static_cast<char32_t>(cp);
        chars.append(QString::fromUcs4(&c32, 1));
    }
    return chars;
}

QPainterPath buildLetteringPath(const QRawFont& rawFont, const QString& label, const PieceSetRecipe& recipe)
{
    const QStringList chars = splitCodePoints(label);
    if (chars.isEmpty()) return {};

    QList<GlyphLayoutEntry> entries;
    entries.reserve(chars.size());
    qreal maxGlyphHeight = 0.0;
    for (const QString& ch : chars) {
        const QList<quint32> glyphs = rawFont.glyphIndexesForString(ch);
        if (glyphs.isEmpty() || glyphs.first() == 0) continue;
        QPainterPath gp = rawFont.pathForGlyph(glyphs.first());
        const QRectF bounds = gp.boundingRect();
        if (bounds.width() <= 0.0 || bounds.height() <= 0.0) continue;
        entries.append({gp, bounds});
        maxGlyphHeight = qMax(maxGlyphHeight, bounds.height());
    }
    if (entries.isEmpty()) return {};

    const qreal sizeFactor = static_cast<qreal>(
        qBound(PieceSetRecipe::kMinFontSizePercent, recipe.fontSizePercent, PieceSetRecipe::kMaxFontSizePercent)) / 100.0;
    const qreal aspectFactor = static_cast<qreal>(
        qBound(PieceSetRecipe::kMinAspectRatioPercent, recipe.aspectRatioPercent, PieceSetRecipe::kMaxAspectRatioPercent)) / 100.0;
    const qreal vOffsetFactor = static_cast<qreal>(
        qBound(PieceSetRecipe::kMinVerticalOffsetPercent, recipe.verticalOffsetPercent, PieceSetRecipe::kMaxVerticalOffsetPercent)) / 100.0;

    QPainterPath combined;
    combined.setFillRule(Qt::WindingFill);

    if (entries.size() == 1) {
        const qreal optical = (chars.first() == QStringLiteral("角") || chars.first() == QStringLiteral("馬"))
            ? (-2.0 * 0.45) : 0.0;
        const QRectF baseBox((22.0 * 0.45) + optical, 27.0 * 0.45, 56.0 * 0.45, 55.0 * 0.45);
        const qreal cx = baseBox.center().x();
        const qreal cy = baseBox.center().y() + baseBox.height() * vOffsetFactor;
        const qreal boxW = baseBox.width() * sizeFactor;
        const qreal boxH = baseBox.height() * sizeFactor;
        const QRectF& b = entries.first().bounds;
        const qreal scaleY = qMin(boxW / (b.width() * aspectFactor), boxH / b.height());
        const qreal scaleX = scaleY * aspectFactor;
        QTransform t;
        t.translate(cx, cy);
        t.scale(scaleX, scaleY);
        t.translate(-b.center().x(), -b.center().y());
        combined.addPath(t.map(entries.first().path));
        return combined;
    }

    const QRectF baseBox(22.5 - 12.2, 10.6, 24.4, 28.0);
    const qreal cx = baseBox.center().x();
    const qreal cy = baseBox.center().y() + baseBox.height() * vOffsetFactor;
    const qreal boxW = baseBox.width() * sizeFactor;
    const qreal boxH = baseBox.height() * sizeFactor;
    const qreal gapRatio = static_cast<qreal>(
        qBound(PieceSetRecipe::kMinTwoCharSpacingPercent, recipe.twoCharSpacingPercent,
               PieceSetRecipe::kMaxTwoCharSpacingPercent)) / 100.0;
    const qreal n = static_cast<qreal>(entries.size());
    const qreal denom = qMax(0.3, n + (n - 1.0) * gapRatio);
    const qreal slotH = boxH / denom;
    const qreal gap = slotH * gapRatio;
    const qreal topY = cy - boxH * 0.5;

    for (qsizetype i = 0; i < entries.size(); ++i) {
        const QRectF& b = entries.at(i).bounds;
        const qreal widthLimit = (i == 0) ? (boxW * 0.80) : (boxW * 0.90);
        const qreal refH = qMax(b.height(), maxGlyphHeight * 0.78);
        const qreal scaleY = qMin(widthLimit / (b.width() * aspectFactor), slotH / refH);
        const qreal scaleX = scaleY * aspectFactor;
        const qreal charCenterY = topY + slotH * 0.5 + static_cast<qreal>(i) * (slotH + gap);
        QTransform t;
        t.translate(cx, charCenterY);
        t.scale(scaleX, scaleY);
        t.translate(-b.center().x(), -b.center().y());
        combined.addPath(t.map(entries.at(i).path));
    }
    return combined;
}

QString painterPathToSvgData(const QPainterPath& path)
{
    QString data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(3);
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            out << "M" << e.x << " " << e.y;
        } else if (e.isLineTo()) {
            out << "L" << e.x << " " << e.y;
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element c = path.elementAt(++i);
            const QPainterPath::Element end = path.elementAt(++i);
            out << "C" << e.x << " " << e.y << " " << c.x << " " << c.y << " " << end.x << " " << end.y;
        }
    }
    out.flush();
    return data;
}

QIcon renderSinglePreview(const PieceSetRecipe& recipe, const StandardShape& shape,
                          const QPainterPath& glyphPath, int pieceIndex, bool gote, int pixelSize)
{
    QPixmap pixmap(pixelSize, pixelSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal scale = static_cast<qreal>(pixelSize) / 45.0;
    painter.scale(scale, scale);
    painter.setTransform(shape.transform, true);

    QPainterPath outline;
    outline.addPolygon(shape.polygon);
    outline.closeSubpath();

    const QRectF polyBounds = shape.polygon.boundingRect();
    if (recipe.useGradient) {
        // 後手は 180° 回転されるためローカル Y 向きを反転させ、画面上で常に上→下の光源に揃える
        QLinearGradient grad(0.0, gote ? polyBounds.bottom() : polyBounds.top(),
                             0.0, gote ? polyBounds.top() : polyBounds.bottom());
        grad.setColorAt(0.0, recipe.surfaceTop);
        grad.setColorAt(1.0, recipe.surfaceBottom);
        painter.setBrush(grad);
    } else {
        painter.setBrush(recipe.surfaceTop);
    }

    const qreal edgeW = qBound(PieceSetRecipe::kMinEdgeWidth, recipe.edgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    painter.setPen(edgeW > 0.001 ? QPen(recipe.edgeColor, edgeW) : Qt::NoPen);
    painter.drawPolygon(shape.polygon);

    const QString seedKey = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + PieceSetRecipe::pieceId(pieceIndex) + QStringLiteral("45.svg");
    const auto strokes =
        PieceGrainGenerator::buildStrokes(seedKey, recipe.grainPattern, recipe.grainColor, recipe.grainDensity);
    if (!strokes.isEmpty()) {
        painter.save();
        painter.setClipPath(outline);
        for (const auto& s : strokes) {
            QColor col = s.color;
            col.setAlphaF(static_cast<float>(qBound(0.0, s.opacity, 1.0)));
            if (s.strokeWidth > 0.0) {
                QPen pen(col, s.strokeWidth);
                pen.setCapStyle(Qt::FlatCap);
                painter.strokePath(s.path, pen);
            } else {
                painter.fillPath(s.path, col);
            }
        }
        painter.restore();
    }

    if (!glyphPath.isEmpty()) {
        const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;
        painter.fillPath(glyphPath, ink);
    }
    painter.end();
    return QIcon(pixmap);
}

QByteArray serializeSvgPiece(const PieceSetRecipe& recipe, const StandardShape& shape,
                             const QPainterPath& glyphPath, int pieceIndex, bool gote)
{
    const QString pieceId = PieceSetRecipe::pieceId(pieceIndex);
    const QString label = recipe.labels[static_cast<std::size_t>(pieceIndex)].trimmed();
    const QString titleText = ((gote ? QStringLiteral("後手 ") : QStringLiteral("先手 ")) + label).toHtmlEscaped();

    const QString seedKey = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + pieceId + QStringLiteral("45.svg");
    const auto strokes =
        PieceGrainGenerator::buildStrokes(seedKey, recipe.grainPattern, recipe.grainColor, recipe.grainDensity);
    const auto clippedGrain = PieceGrainGenerator::clipToPolygon(strokes, shape.polygon);

    const qreal edgeW = qBound(PieceSetRecipe::kMinEdgeWidth, recipe.edgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    const QColor ink = PieceSetRecipe::isPromotedPiece(pieceIndex) ? recipe.promotedColor : recipe.inkColor;

    QByteArray data;
    QTextStream out(&data);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\" viewBox=\"0 0 45 45\">\n"
        << "  <title>" << titleText << "</title>\n";

    if (recipe.useGradient) {
        // 後手は 180° 回転変換が入るため y1="100%" y2="0%" とし、画面上で上→下の光源方向を先手と統一する
        out << "  <defs>\n"
            << "    <linearGradient id=\"surface\" x1=\"0%\" y1=\"" << (gote ? "100%" : "0%")
            << "\" x2=\"0%\" y2=\"" << (gote ? "0%" : "100%") << "\">\n"
            << "      <stop offset=\"0%\" stop-color=\"" << recipe.surfaceTop.name(QColor::HexRgb) << "\" />\n"
            << "      <stop offset=\"100%\" stop-color=\"" << recipe.surfaceBottom.name(QColor::HexRgb) << "\" />\n"
            << "    </linearGradient>\n"
            << "  </defs>\n";
    }

    for (const QString& trAttr : shape.transformAttrs) {
        out << "  <g transform=\"" << trAttr.toHtmlEscaped() << "\">\n";
    }

    out << "    <polygon points=\"" << shape.pointsText.toHtmlEscaped()
        << "\" fill=\"" << (recipe.useGradient ? QStringLiteral("url(#surface)") : recipe.surfaceTop.name(QColor::HexRgb))
        << "\"";
    if (edgeW > 0.001) {
        out.setRealNumberPrecision(2);
        out << " stroke=\"" << recipe.edgeColor.name(QColor::HexRgb) << "\" stroke-width=\"" << edgeW << "\"";
    } else {
        out << " stroke=\"none\"";
    }
    out << " />\n";

    if (!clippedGrain.isEmpty()) {
        out << "    <g>\n";
        out.setRealNumberPrecision(4);
        for (const auto& g : clippedGrain) {
            out << "      <path d=\"" << g.svgPathData << "\" fill=\"" << g.color.name(QColor::HexRgb)
                << "\" opacity=\"" << g.opacity << "\" />\n";
        }
        out << "    </g>\n";
    }

    const QString glyphData = painterPathToSvgData(glyphPath);
    out << "    <path fill=\"" << ink.name(QColor::HexRgb)
        << "\" fill-rule=\"nonzero\" d=\"" << glyphData << "\" />\n";

    for (qsizetype i = 0; i < shape.transformAttrs.size(); ++i) {
        out << "  </g>\n";
    }
    out << "</svg>\n";
    out.flush();
    return data;
}

bool writeBytesAtomically(const QString& targetPath, const QByteArray& bytes, QString* errorOut)
{
    if (QFileInfo(targetPath).isSymLink()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("シンボリックリンクには書き込めません: %1").arg(targetPath);
        return false;
    }
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    return true;
}

QByteArray serializeManifestBytes(const PieceSetRecipe& recipe)
{
    QJsonObject obj;
    obj[QStringLiteral("schemaVersion")] = CustomPiecePack::kSchemaVersion;
    obj[QStringLiteral("name")] = recipe.name.trimmed();
    if (!recipe.author.trimmed().isEmpty()) obj[QStringLiteral("author")] = recipe.author.trimmed();
    if (!recipe.license.trimmed().isEmpty()) obj[QStringLiteral("license")] = recipe.license.trimmed();
    if (!recipe.description.trimmed().isEmpty()) obj[QStringLiteral("description")] = recipe.description.trimmed();
    obj[QStringLiteral("generator")] = recipe.toGeneratorJson();
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

QString sanitizePackIdFromName(const QString& name)
{
    QString out;
    out.reserve(qMin(name.size(), CustomPiecePack::kMaxPackIdLength));
    for (const QChar ch : name.trimmed()) {
        const ushort u = ch.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')
            || ch == QLatin1Char('-') || ch == QLatin1Char('_')) {
            out.append(ch.toLower());
        } else if (ch.isSpace()) {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char('_'))) out.append(QLatin1Char('_'));
        }
        if (out.size() >= CustomPiecePack::kMaxPackIdLength - 6) break;
    }
    while (out.startsWith(QLatin1Char('_')) || out.startsWith(QLatin1Char('-'))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char('_')) || out.endsWith(QLatin1Char('-'))) out.chop(1);
    if (!CustomPiecePack::isSafePackId(out)) out = QStringLiteral("custom_piece");
    return out;
}

QString allocateNewPackId(const QDir& rootDir, const QString& name, QString* errorOut)
{
    const QString baseId = sanitizePackIdFromName(name);
    QString packId = baseId;
    for (int suffix = 2; rootDir.exists(packId); ++suffix) {
        packId = QStringLiteral("%1-%2").arg(baseId).arg(suffix);
        if (suffix > 1000) {
            if (errorOut) *errorOut = PieceSetGenerator::tr("保存先のフォルダ名を確保できませんでした。");
            return {};
        }
    }
    return packId;
}

bool writeAllPackFilesToDir(const PieceSetRecipe& recipe, const QRawFont& rawFont,
                            const QDir& targetDir, QString* errorOut)
{
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QString pieceId = PieceSetRecipe::pieceId(i);
        const QPainterPath glyphPath = buildLetteringPath(rawFont, recipe.labels[static_cast<std::size_t>(i)], recipe);
        if (glyphPath.isEmpty()) {
            if (errorOut) {
                *errorOut = PieceSetGenerator::tr("駒の文字パスを生成できませんでした: %1")
                                .arg(PieceSetRecipe::pieceDisplayName(i));
            }
            return false;
        }
        for (const bool gote : {false, true}) {
            const StandardShape* shape = cachedStandardShape(i, gote);
            if (!shape) {
                if (errorOut) *errorOut = PieceSetGenerator::tr("標準の駒の輪郭を読み込めませんでした: %1").arg(pieceId);
                return false;
            }
            const QByteArray svg = serializeSvgPiece(recipe, *shape, glyphPath, i, gote);
            const QString fileName = (gote ? QStringLiteral("gote_") : QStringLiteral("sente_"))
                + pieceId + QStringLiteral(".svg");
            if (!writeBytesAtomically(targetDir.filePath(fileName), svg, errorOut)) return false;
        }
    }
    return writeBytesAtomically(targetDir.filePath(QStringLiteral("manifest.json")),
                                serializeManifestBytes(recipe), errorOut);
}

QString resolvePackDirForReadOrWrite(const QString& styleId, QString* errorOut)
{
    if (!CustomPiecePack::isCustomStyleId(styleId)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("カスタム駒ではありません。");
        return {};
    }
    const QString packId = CustomPiecePack::extractPackId(styleId);
    const QString root = PieceStyleCatalog::customPiecesDirectory();
    if (!CustomPiecePack::isSafePackId(packId) || !isRegularDirNoSymlink(root)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("カスタム駒フォルダが見つかりません。");
        return {};
    }
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    const QString candidate = QDir(canonicalRoot).filePath(packId);
    if (!isRegularDirNoSymlink(candidate)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("対象のカスタム駒フォルダが見つかりません。");
        return {};
    }
    const QString canonicalPack = QFileInfo(candidate).canonicalFilePath();
    const QString prefix = canonicalRoot.endsWith(QLatin1Char('/')) ? canonicalRoot : canonicalRoot + QLatin1Char('/');
    if (!canonicalPack.startsWith(prefix)) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("対象パスがカスタム駒フォルダ外を指しています。");
        return {};
    }
    return canonicalPack;
}

bool validateRecipeBeforeSave(const PieceSetRecipe& recipe, QString* errorOut)
{
    const QString trimmedName = recipe.name.trimmed();
    if (trimmedName.isEmpty()) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("駒セットの名前を入力してください。");
        return false;
    }
    if (trimmedName.size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.author.trimmed().size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.license.trimmed().size() > CustomPiecePack::kMaxMetadataFieldLength
        || recipe.description.trimmed().size() > CustomPiecePack::kMaxDescriptionLength) {
        if (errorOut) *errorOut = PieceSetGenerator::tr("入力文字数が上限を超えています。");
        return false;
    }

    const PieceSetGenerator::FontCheckResult check = PieceSetGenerator::checkFontAndLabels(recipe);
    if (!check.fontValid) {
        if (errorOut) *errorOut = check.errorMessage;
        return false;
    }
    if (!check.emptyLabelPieces.isEmpty()) {
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("文字が空の駒があります: %1")
                            .arg(check.emptyLabelPieces.join(QStringLiteral(", ")));
        }
        return false;
    }
    if (!check.missingGlyphs.isEmpty()) {
        QStringList details;
        for (const auto& entry : check.missingGlyphs) {
            details.append(QStringLiteral("%1(%2)").arg(entry.pieceName, entry.missingChars));
        }
        if (errorOut) {
            *errorOut = PieceSetGenerator::tr("選択した書体に含まれない文字があります: %1")
                            .arg(details.join(QStringLiteral(", ")));
        }
        return false;
    }
    return true;
}

} // namespace

QIcon PieceSetGenerator::PreviewSet::iconFor(Piece piece, bool flipped) const
{
    if (!valid || piece == Piece::None) return {};
    static constexpr const char* kNames[kPieceKindCount] = {
        "fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
        "to", "narikyou", "narikei", "narigin", "uma", "ryuu"};
    const PieceKind kind = pieceKind(piece);
    const QString id = (kind == PieceKind::King && isWhitePiece(piece))
        ? QStringLiteral("gyoku")
        : QString::fromLatin1(kNames[static_cast<int>(kind)]);
    const int idx = PieceSetRecipe::indexOfPieceId(id);
    if (idx < 0) return {};
    const bool isGote = (isBlackPiece(piece) == flipped);
    return isGote ? gote[static_cast<std::size_t>(idx)] : sente[static_cast<std::size_t>(idx)];
}

PieceSetGenerator::FontCheckResult PieceSetGenerator::checkFontAndLabels(const PieceSetRecipe& recipe)
{
    FontCheckResult result;
    const QRawFont rawFont = resolveRawFont(recipe, &result.errorMessage);
    if (!rawFont.isValid()) return result;
    result.fontValid = true;

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QStringList chars = splitCodePoints(recipe.labels[static_cast<std::size_t>(i)]);
        if (chars.isEmpty()) {
            result.emptyLabelPieces.append(PieceSetRecipe::pieceDisplayName(i));
            continue;
        }
        QString missing;
        for (const QString& ch : chars) {
            const QList<quint32> glyphs = rawFont.glyphIndexesForString(ch);
            if (glyphs.isEmpty() || glyphs.first() == 0
                || rawFont.pathForGlyph(glyphs.first()).boundingRect().isEmpty()) {
                if (!missing.contains(ch)) missing.append(ch);
            }
        }
        if (!missing.isEmpty()) {
            result.missingGlyphs.append({PieceSetRecipe::pieceId(i), PieceSetRecipe::pieceDisplayName(i), missing});
        }
    }
    return result;
}

PieceSetGenerator::PreviewSet PieceSetGenerator::renderPreviewSet(const PieceSetRecipe& recipe, int pixelSize)
{
    PreviewSet preview;
    const int safeSize = qBound(32, pixelSize, 512);
    const QRawFont rawFont = resolveRawFont(recipe, nullptr);
    if (!rawFont.isValid()) return preview;

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QPainterPath glyphPath = buildLetteringPath(rawFont, recipe.labels[static_cast<std::size_t>(i)], recipe);
        const StandardShape* senteShape = cachedStandardShape(i, false);
        const StandardShape* goteShape = cachedStandardShape(i, true);
        if (!senteShape || !goteShape) return {};
        preview.sente[static_cast<std::size_t>(i)] =
            renderSinglePreview(recipe, *senteShape, glyphPath, i, false, safeSize);
        preview.gote[static_cast<std::size_t>(i)] =
            renderSinglePreview(recipe, *goteShape, glyphPath, i, true, safeSize);
    }
    preview.valid = true;
    return preview;
}

QByteArray PieceSetGenerator::generateSvg(const PieceSetRecipe& recipe, int pieceIndex, bool gote, QString* errorOut)
{
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) {
        if (errorOut) *errorOut = tr("不正な駒番号です。");
        return {};
    }
    const QRawFont rawFont = resolveRawFont(recipe, errorOut);
    if (!rawFont.isValid()) return {};
    const StandardShape* shape = cachedStandardShape(pieceIndex, gote);
    if (!shape) {
        if (errorOut) *errorOut = tr("標準の駒の輪郭を読み込めませんでした。");
        return {};
    }
    const QPainterPath glyphPath =
        buildLetteringPath(rawFont, recipe.labels[static_cast<std::size_t>(pieceIndex)], recipe);
    if (glyphPath.isEmpty()) {
        if (errorOut) *errorOut = tr("駒の文字パスを生成できませんでした。");
        return {};
    }
    return serializeSvgPiece(recipe, *shape, glyphPath, pieceIndex, gote);
}

QString PieceSetGenerator::savePack(const PieceSetRecipe& recipe, const QString& overwriteStyleId, QString* errorOut)
{
    if (!validateRecipeBeforeSave(recipe, errorOut)) return {};

    const QRawFont rawFont = resolveRawFont(recipe, errorOut);
    if (!rawFont.isValid()) return {};

    // 一時フォルダで全ファイルを生成・検証してから最終配置する
    QTemporaryDir staging;
    if (!staging.isValid()) {
        if (errorOut) *errorOut = tr("一時作業フォルダを作成できませんでした。");
        return {};
    }
    if (!writeAllPackFilesToDir(recipe, rawFont, QDir(staging.path()), errorOut)) return {};

    const CustomPiecePack::ValidationResult validation = CustomPiecePack::validateDirectory(staging.path(), true);
    if (!validation.valid) {
        QStringList issues;
        for (const auto& issue : validation.errors) issues.append(CustomPiecePack::formatIssueForUi(issue));
        if (errorOut) *errorOut = issues.join(QLatin1Char('\n'));
        return {};
    }

    QString targetDirPath;
    QString resultStyleId;
    bool createdNewDir = false;
    if (!overwriteStyleId.isEmpty()) {
        targetDirPath = resolvePackDirForReadOrWrite(overwriteStyleId, errorOut);
        if (targetDirPath.isEmpty()) return {};
        resultStyleId = overwriteStyleId;
    } else {
        const QString rootPath = PieceStyleCatalog::customPiecesDirectory();
        if (rootPath.isEmpty() || (!QFileInfo::exists(rootPath) && !QDir().mkpath(rootPath))
            || !isRegularDirNoSymlink(rootPath)) {
            if (errorOut) *errorOut = tr("カスタム駒フォルダを準備できませんでした。");
            return {};
        }
        const QDir rootDir(QFileInfo(rootPath).canonicalFilePath());
        const QString packId = allocateNewPackId(rootDir, recipe.name.trimmed(), errorOut);
        if (packId.isEmpty()) return {};
        if (!rootDir.mkdir(packId)) {
            if (errorOut) *errorOut = tr("保存先フォルダを作成できませんでした。");
            return {};
        }
        targetDirPath = rootDir.filePath(packId);
        resultStyleId = CustomPiecePack::makeCustomStyleId(packId);
        createdNewDir = true;
    }

    const QDir stagingDir(staging.path());
    const QDir destDir(targetDirPath);
    const QStringList files = stagingDir.entryList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QString& fileName : files) {
        QFile src(stagingDir.filePath(fileName));
        if (!src.open(QIODevice::ReadOnly)
            || !writeBytesAtomically(destDir.filePath(fileName), src.readAll(), errorOut)) {
            if (createdNewDir) QDir(targetDirPath).removeRecursively();
            return {};
        }
    }

    PieceStyleCatalog::reload();
    PieceImageProvider::instance().clearCache();
    if (!overwriteStyleId.isEmpty() && BoardAppearance::instance().pieceStyle() == resultStyleId) {
        BoardAppearance::instance().notifyPieceStyleReloaded();
    }
    return resultStyleId;
}

std::optional<PieceSetRecipe> PieceSetGenerator::loadRecipeFromPack(const QString& styleId, QString* errorOut)
{
    const QString packDir = resolvePackDirForReadOrWrite(styleId, errorOut);
    if (packDir.isEmpty()) return std::nullopt;

    const CustomPiecePack::ValidationResult validation = CustomPiecePack::validateDirectory(packDir, false);
    if (!validation.metadata.hasGeneratorRecipe) {
        if (errorOut) *errorOut = tr("このカスタム駒には再編集用のレシピ情報が含まれていません。");
        return std::nullopt;
    }
    const auto recipe = PieceSetRecipe::fromGeneratorJson(validation.metadata.generator, validation.metadata);
    if (!recipe) {
        if (errorOut) *errorOut = tr("このカスタム駒のレシピ形式には対応していません。");
        return std::nullopt;
    }
    return recipe;
}
