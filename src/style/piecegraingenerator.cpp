/// @file piecegraingenerator.cpp
/// @brief 駒面の木目パターン生成と五角形輪郭クリッピングの実装

#include "piecegraingenerator.h"

#include <QCache>
#include <QCryptographicHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainterPathStroker>
#include <QPointF>
#include <QTextStream>
#include <QTransform>

#include <algorithm>
#include <cstdint>
#include <random>

namespace {

std::uint32_t seedFromKey(const QString& seedKey)
{
    const QByteArray digest = QCryptographicHash::hash(seedKey.toUtf8(), QCryptographicHash::Sha256);
    std::uint32_t seed = 0;
    for (int i = 0; i < 4 && i < digest.size(); ++i) {
        seed = (seed << 8U) | static_cast<std::uint8_t>(digest.at(i));
    }
    return seed;
}

double uniformRange(std::mt19937& rng, double low, double high)
{
    std::uniform_real_distribution<double> dist(low, high);
    return dist(rng);
}

void addLongitudinalFibers(std::mt19937& rng, const QColor& grainColor, double strength,
                           QList<PieceGrainGenerator::GrainStroke>& out)
{
    for (int i = 0; i < 26; ++i) {
        const double x = -1.0 + static_cast<double>(i) * 1.85 + uniformRange(rng, -0.45, 0.45);
        const double drift = uniformRange(rng, 0.2, 1.1);
        QPainterPath p;
        p.moveTo(x, 0.0);
        p.cubicTo(x - drift, 14.0, x + drift, 31.0, x, 47.0);
        out.append({p, grainColor, strength * uniformRange(rng, 0.35, 0.75), uniformRange(rng, 0.12, 0.25)});
    }
}

void addBandedGrain(std::mt19937& rng, PieceSetRecipe::GrainPattern pattern,
                    const QColor& grainColor, double strength,
                    QList<PieceGrainGenerator::GrainStroke>& out)
{
    const int count = (pattern == PieceSetRecipe::GrainPattern::Tiger) ? 6
        : (pattern == PieceSetRecipe::GrainPattern::Silk) ? 9 : 5;
    const bool isSilk = (pattern == PieceSetRecipe::GrainPattern::Silk);
    const QColor highlightColor(QStringLiteral("#fff3d4"));

    for (int i = 0; i < count; ++i) {
        const double y = 2.0 + static_cast<double>(i) * (42.0 / static_cast<double>(count))
            + uniformRange(rng, -1.0, 1.0);
        const double amp = isSilk ? uniformRange(rng, 1.1, 2.3) : uniformRange(rng, 2.5, 5.0);
        const double depth = isSilk ? uniformRange(rng, 0.35, 0.9) : uniformRange(rng, 0.65, 2.1);
        const double offset = uniformRange(rng, -3.0, 3.0);

        QPainterPath band;
        band.moveTo(-3.0, y);
        band.cubicTo(8.0, y - amp, 15.0, y + amp, 25.0, y + offset);
        // SVG S39,(y-amp) 48,(y+1) の反射制御点
        band.cubicTo(35.0, y + 2.0 * offset - amp, 39.0, y - amp, 48.0, y + 1.0);
        band.lineTo(48.0, y + depth + 1.0);
        band.cubicTo(37.0, y - amp + depth, 34.0, y + offset + depth, 25.0, y + offset + depth);
        // SVG S8,(y-amp+depth) -3,(y+depth) の反射制御点
        band.cubicTo(16.0, y + offset + depth, 8.0, y - amp + depth, -3.0, y + depth);
        band.closeSubpath();
        out.append({band, grainColor, strength * uniformRange(rng, 0.8, 1.25), 0.0});

        QPainterPath sheen;
        sheen.moveTo(-3.0, y - 0.4);
        sheen.cubicTo(8.0, y - amp - 0.4, 15.0, y + amp - 0.4, 25.0, y + offset - 0.4);
        sheen.cubicTo(35.0, y + 2.0 * offset - amp - 0.4, 39.0, y - amp - 0.4, 48.0, y + 0.6);
        out.append({sheen, highlightColor, strength * 0.8, 0.45});
    }
}

void addCurlGrain(std::mt19937& rng, const QColor& grainColor, double strength,
                  QList<PieceGrainGenerator::GrainStroke>& out)
{
    for (int i = 0; i < 9; ++i) {
        const double x = 4.0 + static_cast<double>(i) * 5.0;
        const double y = uniformRange(rng, 9.0, 26.0);
        QPainterPath curl;
        curl.moveTo(x - 8.0, -2.0);
        curl.cubicTo(x + 14.0, y, x - 14.0, y + 8.0, x + 1.0, 47.0);
        out.append({curl, grainColor, strength, 0.35});
    }
}

/// Douglas-Peucker 簡略化を単一の出力リストへ直接追記する（中間 QList の再帰コピーを排除）
void simplifyPointsRange(const QList<QPointF>& pts, qsizetype first, qsizetype last, double tolSq,
                         QList<QPointF>& out)
{
    if (last - first <= 1) {
        out.append(pts.at(last));
        return;
    }
    const QPointF a = pts.at(first);
    const QPointF b = pts.at(last);
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double lenSq = dx * dx + dy * dy;

    double maxDistSq = -1.0;
    qsizetype split = first;
    for (qsizetype i = first + 1; i < last; ++i) {
        const QPointF p = pts.at(i);
        double t = 0.0;
        if (lenSq > 0.0) {
            t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / lenSq, 0.0, 1.0);
        }
        const double ex = p.x() - a.x() - t * dx;
        const double ey = p.y() - a.y() - t * dy;
        const double dSq = ex * ex + ey * ey;
        if (dSq > maxDistSq) {
            maxDistSq = dSq;
            split = i;
        }
    }
    if (maxDistSq <= tolSq) {
        out.append(b);
        return;
    }
    simplifyPointsRange(pts, first, split, tolSq, out);
    simplifyPointsRange(pts, split, last, tolSq, out);
}

QString formatPolygonSubpaths(const QPainterPath& clipped, double invScale)
{
    constexpr double kTolerance = 0.005;
    QStringList commands;
    const QList<QPolygonF> subpaths = clipped.toSubpathPolygons();
    for (const QPolygonF& subpath : subpaths) {
        if (subpath.size() < 2) continue;
        QList<QPointF> scaled;
        scaled.reserve(subpath.size());
        for (const QPointF& p : subpath) scaled.append(QPointF(p.x() * invScale, p.y() * invScale));
        QList<QPointF> simplified;
        simplified.reserve(scaled.size());
        simplified.append(scaled.first());
        simplifyPointsRange(scaled, 0, scaled.size() - 1, kTolerance * kTolerance, simplified);
        if (simplified.size() < 2) continue;

        QString segment;
        QTextStream out(&segment);
        out.setRealNumberNotation(QTextStream::FixedNotation);
        out.setRealNumberPrecision(4);
        for (qsizetype i = 0; i < simplified.size(); ++i) {
            out << (i == 0 ? "M" : " L") << simplified.at(i).x() << "," << simplified.at(i).y();
        }
        out << " Z";
        out.flush();
        commands.append(segment);
    }
    return commands.join(QLatin1Char(' '));
}

} // namespace

namespace PieceGrainGenerator {

QList<GrainStroke> buildStrokes(const QString& seedKey, PieceSetRecipe::GrainPattern pattern,
                                const QColor& grainColor, double density)
{
    QList<GrainStroke> strokes;
    if (pattern == PieceSetRecipe::GrainPattern::None || density <= 0.0001 || !grainColor.isValid()) {
        return strokes;
    }
    const double strength = qBound(PieceSetRecipe::kMinGrainDensity, density, PieceSetRecipe::kMaxGrainDensity);
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4")
        .arg(seedKey)
        .arg(static_cast<int>(pattern))
        .arg(grainColor.rgba(), 0, 16)
        .arg(qRound(strength * 10000.0));
    static QMutex cacheMutex;
    static QCache<QString, QList<GrainStroke>> strokeCache(64);
    {
        QMutexLocker lock(&cacheMutex);
        if (const auto* hit = strokeCache.object(cacheKey)) {
            return *hit;
        }
    }

    std::mt19937 rng(seedFromKey(seedKey));

    addLongitudinalFibers(rng, grainColor, strength, strokes);
    if (pattern == PieceSetRecipe::GrainPattern::Tiger
        || pattern == PieceSetRecipe::GrainPattern::Silk
        || pattern == PieceSetRecipe::GrainPattern::Flow) {
        addBandedGrain(rng, pattern, grainColor, strength, strokes);
    } else if (pattern == PieceSetRecipe::GrainPattern::Curl) {
        addCurlGrain(rng, grainColor, strength, strokes);
    }

    {
        QMutexLocker lock(&cacheMutex);
        strokeCache.insert(cacheKey, new QList<GrainStroke>(strokes));
    }
    return strokes;
}

QList<ClippedGrainPath> clipToPolygon(const QList<GrainStroke>& strokes, const QPolygonF& polygon)
{
    QList<ClippedGrainPath> result;
    if (strokes.isEmpty() || polygon.isEmpty()) return result;

    constexpr double kScale = 16.0;
    const QTransform scale = QTransform::fromScale(kScale, kScale);
    QPainterPath outline;
    outline.addPolygon(polygon);
    outline.closeSubpath();
    const QPainterPath scaledOutline = scale.map(outline);

    for (const GrainStroke& stroke : strokes) {
        if (stroke.opacity <= 0.0001) continue;
        QPainterPath shape = stroke.path;
        if (stroke.strokeWidth > 0.0) {
            QPainterPathStroker stroker;
            stroker.setWidth(stroke.strokeWidth);
            stroker.setCapStyle(Qt::FlatCap);
            stroker.setJoinStyle(Qt::MiterJoin);
            stroker.setCurveThreshold(0.01);
            shape = stroker.createStroke(shape);
        }
        const QPainterPath clipped = scale.map(shape).intersected(scaledOutline);
        if (clipped.isEmpty()) continue;
        const QString pathData = formatPolygonSubpaths(clipped, 1.0 / kScale);
        if (!pathData.isEmpty()) {
            result.append({pathData, stroke.color, qBound(0.0, stroke.opacity, 1.0)});
        }
    }
    return result;
}

} // namespace PieceGrainGenerator
