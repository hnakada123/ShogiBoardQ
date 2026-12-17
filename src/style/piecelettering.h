#ifndef PIECELETTERING_H
#define PIECELETTERING_H

/// @file piecelettering.h
/// @brief 駒字の配置（書体の字面を測り、文字とレシピから駒の座標のパスを作る）

#include "piecesetrecipe.h"

#include <QHash>
#include <QList>
#include <QPainterPath>
#include <QRawFont>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <optional>

/**
 * @brief 駒に書く文字の配置
 *
 * 駒の座標は標準の駒の SVG と同じ 45×45（王・玉の大きさ。小さい駒は駒ごとの変換で縮む）。
 *
 * - 1文字: 字形の外接矩形を、駒の中央の枠に収める。
 * - 2文字以上: 縦に組む。字の大きさは書体の字面（駒の字で測った高さ）から決めた1つの倍率で、字ごとの
 *   大小と上下の位置は書体のまま残す。下の字をやや大きくし（47:53）、横へ平たくして駒の幅を使う。
 *
 * レシピの「文字の大きさ」「縦横比」は 100 % が推奨の組み方で、2文字の平たさ（122 %）は配置に入っている。
 */
class PieceLettering
{
public:
    /// font は字形を取り出す書体（QRawFont の大きさは問わない）
    explicit PieceLettering(const QRawFont& font);

    /// 文字を1字ずつに分ける（空白は除く）
    static QStringList characters(const QString& label);

    /// 書体に字形があるか（輪郭の無い字形は無いものとする）
    bool hasGlyph(const QString& character) const;

    /// 駒の文字のパス（字形が1つも無ければ空）
    QPainterPath path(const QString& label, const PieceSetRecipe& recipe) const;

    /// 小さく添える文字（画像の駒に重ねる文字）。字を1つずつ、原点を中心にした1辺 1 の正方形に収めた
    /// パスで返す（字形の無い字は飛ばす）。並べ方と大きさは描く側（PieceImageFace）が決める
    QList<QPainterPath> unitPaths(const QString& label) const;

    /// 肉付けの線の幅（駒の座標。文字と同じ色の線で輪郭をなぞる。0 は付けない）
    static qreal thickeningWidth(const PieceSetRecipe& recipe);

private:
    /// 字形1つ（書体の座標。ベースラインが y=0 で、上が負）
    struct Glyph {
        QPainterPath path;
        QRectF bounds;
        qreal advance = 0.0;
    };

    /// 字面: 書体の座標での字の高さ・幅と、上下の中心
    struct Face {
        qreal height = 0.0;
        qreal width = 0.0;
        qreal centerY = 0.0;
    };

    std::optional<Glyph> glyphFor(const QString& character) const;
    static Face faceOf(const QList<Glyph>& glyphs);
    static QPainterPath singlePath(const Glyph& glyph, const QString& character, const PieceSetRecipe& recipe);
    QPainterPath stackedPath(const QList<Glyph>& glyphs, const PieceSetRecipe& recipe) const;

    QRawFont m_font;
    /// 駒の字で測った書体の字面（駒の字が書体に無ければ空で、書く字から測る）
    std::optional<Face> m_face;
    /// 同一文字に対する字形アウトライン抽出キャッシュ
    mutable QHash<QString, std::optional<Glyph>> m_glyphCache;
};

#endif // PIECELETTERING_H
