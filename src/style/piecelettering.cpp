/// @file piecelettering.cpp
/// @brief 駒字の配置の実装

#include "piecelettering.h"

#include <QTransform>

#include <algorithm>

namespace {

// ---- 2文字以上の組み方（標準の駒の外形 45×45 に合わせた値） ----

/// 文字の領域の左右の中心（駒の頂点がわずかに右にある分だけ右）
constexpr qreal kStackCenterX = 22.6;
/// 文字の領域の上下の中心
constexpr qreal kStackCenterY = 24.4;
/// 文字の領域の高さ（駒の高さ約 41 の 84 %）
constexpr qreal kStackHeight = 34.272;
/// 上下位置 100 % で動かす量
constexpr qreal kOffsetSpan = 28.0;
/// 横へ平たくする倍率（縦横比 100 % のとき）
constexpr qreal kStackFlatten = 1.22;
/// 字の枠の高さに対する字面の高さ
constexpr qreal kFaceFill = 0.935;
/// 上の字と下の字の枠の高さの差（2文字で 47:53）
constexpr qreal kTaper = 0.12;
/// 間隔 1 % あたりの字間（文字の領域の高さに対する割合。既定の 4 % で 1.2 %）
constexpr qreal kGapPerPercent = 0.003;
/// 字の枠の高さの合計の下限（文字の領域の高さに対する割合。間隔を広げすぎても字を残す）
constexpr qreal kMinSlotsRatio = 0.3;
/// 肉付け1段階あたりの線の幅
constexpr qreal kThickeningStep = 0.055;

/// 字面の上端が y にある字に使える幅（駒は肩から底へ広がる。左右に余白を残した値）
qreal availableWidth(qreal y)
{
    return qMax(8.0, 21.5 + (y - 7.7) * 0.2);
}

qreal median(QList<qreal> values)
{
    std::sort(values.begin(), values.end());
    const qsizetype n = values.size();
    return (n % 2 == 1) ? values.at(n / 2) : (values.at(n / 2 - 1) + values.at(n / 2)) / 2.0;
}

qreal percent(int value, int minimum, int maximum)
{
    return static_cast<qreal>(qBound(minimum, value, maximum)) / 100.0;
}

} // namespace

PieceLettering::PieceLettering(const QRawFont& font)
    : m_font(font)
{
    // 書体の字面（全角の中での字の大きさと上下の位置）を、駒の字で測る。
    // 楷書体は明朝体より字面が小さいので、全角の大きさをそろえても字の大きさはそろわない
    QList<qreal> heights;
    QList<qreal> widths;
    QList<qreal> centers;
    const QStringList reference = characters(QStringLiteral("歩兵香車桂馬銀将金角行飛王玉"));
    for (const QString& character : reference) {
        const std::optional<Glyph> glyph = glyphFor(character);
        if (!glyph) continue;
        heights.append(glyph->bounds.height());
        widths.append(glyph->bounds.width());
        centers.append(glyph->bounds.center().y());
    }
    if (heights.size() >= 3) {
        m_face = Face{median(heights), median(widths), median(centers)};
    }
}

QStringList PieceLettering::characters(const QString& label)
{
    QStringList chars;
    const QList<uint> ucs4 = label.trimmed().toUcs4();
    for (const uint cp : ucs4) {
        if (QChar::isSpace(cp)) continue;
        const char32_t c32 = static_cast<char32_t>(cp);
        chars.append(QString::fromUcs4(&c32, 1));
    }
    return chars;
}

bool PieceLettering::hasGlyph(const QString& character) const
{
    return glyphFor(character).has_value();
}

std::optional<PieceLettering::Glyph> PieceLettering::glyphFor(const QString& character) const
{
    if (!m_font.isValid()) return std::nullopt;
    if (const auto it = m_glyphCache.constFind(character); it != m_glyphCache.cend()) {
        return *it;
    }
    const QList<quint32> indexes = m_font.glyphIndexesForString(character);
    if (indexes.isEmpty() || indexes.first() == 0) {
        m_glyphCache.insert(character, std::nullopt);
        return std::nullopt;
    }

    Glyph glyph;
    glyph.path = m_font.pathForGlyph(indexes.first());
    glyph.bounds = glyph.path.boundingRect();
    if (glyph.bounds.width() <= 0.0 || glyph.bounds.height() <= 0.0) {
        m_glyphCache.insert(character, std::nullopt);
        return std::nullopt;
    }
    const QList<QPointF> advances = m_font.advancesForGlyphIndexes({indexes.first()});
    glyph.advance = advances.isEmpty() ? 0.0 : advances.first().x();
    m_glyphCache.insert(character, glyph);
    return glyph;
}

PieceLettering::Face PieceLettering::faceOf(const QList<Glyph>& glyphs)
{
    Face face;
    qreal centerSum = 0.0;
    for (const Glyph& glyph : glyphs) {
        face.height = qMax(face.height, glyph.bounds.height());
        face.width = qMax(face.width, glyph.bounds.width());
        centerSum += glyph.bounds.center().y();
    }
    face.centerY = centerSum / static_cast<qreal>(glyphs.size());
    return face;
}

QPainterPath PieceLettering::path(const QString& label, const PieceSetRecipe& recipe) const
{
    const QStringList chars = characters(label);
    QList<Glyph> glyphs;
    QString firstCharacter;
    glyphs.reserve(chars.size());
    for (const QString& character : chars) {
        std::optional<Glyph> glyph = glyphFor(character);
        if (!glyph) continue;
        if (glyphs.isEmpty()) firstCharacter = character;
        glyphs.append(std::move(*glyph));
    }
    if (glyphs.isEmpty()) return {};
    if (glyphs.size() == 1) return singlePath(glyphs.first(), firstCharacter, recipe);
    return stackedPath(glyphs, recipe);
}

QList<QPainterPath> PieceLettering::unitPaths(const QString& label) const
{
    QList<QPainterPath> paths;
    const QStringList chars = characters(label);
    for (const QString& character : chars) {
        const std::optional<Glyph> glyph = glyphFor(character);
        if (!glyph) continue;
        const QRectF& b = glyph->bounds;
        const qreal scale = 1.0 / qMax(b.width(), b.height());
        QTransform t;
        t.scale(scale, scale);
        t.translate(-b.center().x(), -b.center().y());
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        path.addPath(t.map(glyph->path));
        paths.append(path);
    }
    return paths;
}

qreal PieceLettering::thickeningWidth(const PieceSetRecipe& recipe)
{
    return kThickeningStep
        * static_cast<qreal>(qBound(PieceSetRecipe::kMinThickening, recipe.thickening, PieceSetRecipe::kMaxThickening));
}

QPainterPath PieceLettering::singlePath(const Glyph& glyph, const QString& character, const PieceSetRecipe& recipe)
{
    const qreal sizeFactor =
        percent(recipe.fontSizePercent, PieceSetRecipe::kMinFontSizePercent, PieceSetRecipe::kMaxFontSizePercent);
    const qreal aspectFactor = percent(recipe.aspectRatioPercent, PieceSetRecipe::kMinAspectRatioPercent,
                                       PieceSetRecipe::kMaxAspectRatioPercent);
    const qreal offsetFactor = percent(recipe.verticalOffsetPercent, PieceSetRecipe::kMinVerticalOffsetPercent,
                                       PieceSetRecipe::kMaxVerticalOffsetPercent);

    // 角・馬は字形が右に重いので、枠を左へ寄せる（標準の駒と同じ）
    const qreal optical =
        (character == QStringLiteral("角") || character == QStringLiteral("馬")) ? (-2.0 * 0.45) : 0.0;
    const QRectF baseBox((22.0 * 0.45) + optical, 27.0 * 0.45, 56.0 * 0.45, 55.0 * 0.45);
    const qreal cx = baseBox.center().x();
    const qreal cy = baseBox.center().y() + baseBox.height() * offsetFactor;
    const qreal boxW = baseBox.width() * sizeFactor;
    const qreal boxH = baseBox.height() * sizeFactor;
    const QRectF& b = glyph.bounds;
    const qreal scaleY = qMin(boxW / (b.width() * aspectFactor), boxH / b.height());
    const qreal scaleX = scaleY * aspectFactor;

    QTransform t;
    t.translate(cx, cy);
    t.scale(scaleX, scaleY);
    t.translate(-b.center().x(), -b.center().y());

    QPainterPath combined;
    combined.setFillRule(Qt::WindingFill);
    combined.addPath(t.map(glyph.path));
    return combined;
}

QPainterPath PieceLettering::stackedPath(const QList<Glyph>& glyphs, const PieceSetRecipe& recipe) const
{
    const Face face = m_face ? *m_face : faceOf(glyphs);
    const qreal sizeFactor =
        percent(recipe.fontSizePercent, PieceSetRecipe::kMinFontSizePercent, PieceSetRecipe::kMaxFontSizePercent);
    const qreal aspectFactor = percent(recipe.aspectRatioPercent, PieceSetRecipe::kMinAspectRatioPercent,
                                       PieceSetRecipe::kMaxAspectRatioPercent);
    const qreal offsetFactor = percent(recipe.verticalOffsetPercent, PieceSetRecipe::kMinVerticalOffsetPercent,
                                       PieceSetRecipe::kMaxVerticalOffsetPercent);
    const qreal spacingPercent = static_cast<qreal>(qBound(PieceSetRecipe::kMinTwoCharSpacingPercent,
                                                           recipe.twoCharSpacingPercent,
                                                           PieceSetRecipe::kMaxTwoCharSpacingPercent));

    // 文字の領域の高さは変えず、字間を引いた残りを字の枠に分ける（間隔を広げると字が小さくなる）
    const qsizetype count = glyphs.size();
    const qreal gaps = static_cast<qreal>(count - 1);
    const qreal blockHeight = kStackHeight * sizeFactor;
    const qreal gap = blockHeight * kGapPerPercent * spacingPercent;
    const qreal slotsHeight = qMax(blockHeight * kMinSlotsRatio, blockHeight - gap * gaps);
    const qreal flatten = kStackFlatten * aspectFactor;

    QPainterPath combined;
    combined.setFillRule(Qt::WindingFill);

    qreal slotTop = kStackCenterY + kOffsetSpan * offsetFactor - (slotsHeight + gap * gaps) / 2.0;
    for (qsizetype i = 0; i < count; ++i) {
        // 下の字ほど枠を大きくする（駒は下が広い）
        const qreal weight = (1.0 - kTaper / 2.0 + kTaper * static_cast<qreal>(i) / gaps) / static_cast<qreal>(count);
        const qreal slotHeight = slotsHeight * weight;
        const qreal scaleY = slotHeight * kFaceFill / face.height;

        // 平たくした字面が駒の幅に収まらないときは、その字だけ平たさを抑える
        const qreal faceTop = slotTop + slotHeight * (1.0 - kFaceFill) / 2.0;
        const qreal faceWidth = face.width * scaleY;
        const qreal scaleX = scaleY * qMin(flatten, availableWidth(faceTop) / faceWidth);

        // 字の送りの中央を左右の中心に、書体の字面の中心を枠の中心に置く（字ごとの上下の位置は書体のまま）
        const Glyph& glyph = glyphs.at(i);
        const qreal glyphCenterX = glyph.advance > 0.0 ? glyph.advance / 2.0 : glyph.bounds.center().x();
        QTransform t;
        t.translate(kStackCenterX, slotTop + slotHeight / 2.0);
        t.scale(scaleX, scaleY);
        t.translate(-glyphCenterX, -face.centerY);
        combined.addPath(t.map(glyph.path));

        slotTop += slotHeight + gap;
    }
    return combined;
}
