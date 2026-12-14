#ifndef PLAYERCARDLAYOUT_H
#define PLAYERCARDLAYOUT_H

/// @file playercardlayout.h
/// @brief 対局者カード（手番の札・名前・時計）のメトリクス・文字整形・フォント合わせ共通仕様
///
/// GUI の BoardChromeWidget / PlayerCard と、オフスクリーン盤面描画の BoardRenderer で
/// 同じ寸法・記号・文字サイズ計算を共有するための単一正本。

#include <QFont>
#include <QRect>
#include <QSize>
#include <QString>

#include "shogitypes.h"

namespace PlayerCardLayout {

/// 対局者カード内の部品の寸法と書体
struct Metrics {
    int padding = 3;       ///< カードの内側の余白
    int gap = 2;           ///< 部品の間
    int badgeHeight = 0;
    int nameHeight = 0;    ///< 名前（2行分）
    int clockHeight = 0;
    QFont nameFont;
    QFont badgeFont;
    bool clockVisible = true;

    /// カードの高さ（手番でない側にも札の場所を確保し、手番交代で揺れないようにする）
    int cardHeight() const;
};

/// 対局者名用の書体を作る
QFont makeNameFont(const QFont& baseFont, QSize fieldSize);

/// 手番の札用の書体を作る
QFont makeBadgeFont(const QFont& baseFont, QSize fieldSize);

/// 時計用の書体を作る（サイズは枠に合わせて決める）
QFont makeClockFont(const QFont& baseFont);

/// マスサイズと基準書体からカードの寸法一式を計算する
/// @param overrideNameLineHeight 0 より大きい場合は実測した1行の高さを優先（macOS のラベル書体差に対応）
Metrics computeMetrics(QSize fieldSize, const QFont& baseFont, bool clockVisible,
                       int overrideNameLineHeight = 0);

/// 手番の札の幅を計算する
int badgeWidth(const QFont& badgeFont, const QString& badgeText, int padding, int contentWidth);

/// 文字列から ▲▼▽△ をすべて除去し、前後の空白をトリムして返す
QString stripPlayerMarks(const QString& text);

/// 手番側と盤の向きに応じた先頭マーク（▲▼▽△）を返す
QString turnMark(Turn side, bool flipped);

/// 枠（innerSize）に text が収まる最大のポイントサイズを二分探索で求める
double fitFontPointSize(QFont font, const QString& text, QSize innerSize, int iterations = 18);

/// rect（内側に paddingPx の余白）に text が収まるよう調整した書体を返す
QFont fitFontToRect(QFont font, const QString& text, const QRect& rect, int paddingPx = 2);

} // namespace PlayerCardLayout

#endif // PLAYERCARDLAYOUT_H
