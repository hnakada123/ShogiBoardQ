#ifndef SFENUTILS_H
#define SFENUTILS_H

/// @file sfenutils.h
/// @brief SFEN文字列操作ユーティリティの定義

#include <QString>
#include <QStringList>

#include "shogiposition.h"
#include "shogitypes.h"
#include "usiposition.h"

/// SFEN文字列の正規化・変換ユーティリティ
namespace SfenUtils {

/// 平手初期配置（手番・持ち駒・手数を含む完全SFEN・C文字列）
inline constexpr const char* kHirateSfen = Position::kHirateSfen;

/// 平手初期配置（手番・持ち駒・手数を含む完全SFEN）
inline QString hirateSfen()
{
    return Position::hirateSfen();
}

/// "startpos"・"sfen ..."・"position ..." の形と、手数を省いた3つの欄も受け付ける（moves 以降は指して進める）
inline std::optional<Position> positionFromSfenLike(QStringView text, QString* error = nullptr)
{
    const std::optional<UsiPosition> position = UsiPosition::parse(text, error);
    if (!position) return std::nullopt;
    return position->position();
}

/// SFEN の手番（"w" なら後手、それ以外は先手。"startpos" / "sfen ..." / "position ..." も解釈する）
inline Turn sideToMove(const QString& sfen)
{
    // 通常の SFEN（盤面が '/' を含み、先頭に "position"/"sfen"/"startpos" がない）の高速パス
    const QStringView trimmed = QStringView(sfen).trimmed();
    const qsizetype sp = trimmed.indexOf(QLatin1Char(' '));
    if (sp > 0 && trimmed.sliced(0, sp).contains(QLatin1Char('/'))) {
        qsizetype pos = sp + 1;
        while (pos < trimmed.size() && trimmed.at(pos) == QLatin1Char(' ')) ++pos;
        if (pos < trimmed.size()) {
            const bool isSingleW = (trimmed.at(pos) == QLatin1Char('w'))
                && (pos + 1 >= trimmed.size() || trimmed.at(pos + 1) == QLatin1Char(' '));
            return isSingleW ? Turn::White : Turn::Black;
        }
    }
    return UsiPosition::sfenOf(sfen).section(QLatin1Char(' '), 1, 1, QString::SectionSkipEmpty) == QLatin1String("w")
        ? Turn::White
        : Turn::Black;
}

/**
 * @brief 比較用キー（`board turn stand`。手数を含めない）へ正規化する
 *
 * 局面として読めれば Position::positionKey()（持ち駒は標準の並び）。以前のこのアプリが書いた、
 * 先後を駒の種類ごとに交互に書いた持ち駒（例 "BbPp"）も同じキーになる。
 * 局面として読めない文字列は、前後の空白を除いた最初の3つの欄を返す。
 */
inline QString normalizeSfenKey(const QString& sfenLike)
{
    if (const auto position = positionFromSfenLike(sfenLike)) return position->positionKey();
    return UsiPosition::sfenOf(sfenLike).section(QLatin1Char(' '), 0, 2, QString::SectionSkipEmpty);
}

} // namespace SfenUtils

#endif // SFENUTILS_H
