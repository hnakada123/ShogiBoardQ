/// @file piecestandardshape.cpp
/// @brief 標準の駒の輪郭の読み込み

#include "piecestandardshape.h"

#include "piecesetrecipe.h"

#include <QFile>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <array>
#include <optional>

namespace {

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

bool readStandardShape(const QString& pieceId, bool gote, PieceStandardShape& out)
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

} // namespace

const PieceStandardShape* PieceStandardShape::forPiece(int pieceIndex, bool gote)
{
    static std::array<std::optional<PieceStandardShape>, PieceSetRecipe::kPieceCount * 2> s_cache;
    if (pieceIndex < 0 || pieceIndex >= PieceSetRecipe::kPieceCount) return nullptr;
    const std::size_t slot = static_cast<std::size_t>(pieceIndex * 2 + (gote ? 1 : 0));
    if (!s_cache[slot].has_value()) {
        PieceStandardShape shape;
        if (!readStandardShape(PieceSetRecipe::pieceId(pieceIndex), gote, shape)) return nullptr;
        s_cache[slot] = shape;
    }
    return &(*s_cache[slot]);
}
