#ifndef KIFLEXER_H
#define KIFLEXER_H

/// @file kiflexer.h
/// @brief KIF形式固有の字句解析・トークン化・BOD盤面解析

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <optional>

#include "recordtime.h"
#include "shogiposition.h"
#include "shogitypes.h"
#include "threadtypes.h"

namespace KifLexer {

// === 行の種類判定 ===

/// 行頭が手数で始まるか（"1 ７六歩(77)"・"1▲７六歩(77)"）。成功時は手数の桁数を返す。
/// 手数は半角・全角の数字で、すぐ後ろに空白か手番の印が続くものだけ。「30秒将棋」「2024/05/05 第1局」「2日目：東京」の
/// ように、数字の後ろに別の語が続く行は手数ではない。
/// 読み込み（指し手の行か）と書き出し（対局情報の見出しが指し手の行に見えないか）は、どちらもこれで決める
[[nodiscard]] std::optional<int> startsWithMoveNumber(QStringView line);

/// 指し手の見出しの行（"手数----指手---------消費時間--"）か
[[nodiscard]] bool isMoveTableHeading(QStringView line);

// === 正規表現アクセサ ===

/// 変化の行（"変化：12手" など。KIF と KI2 で同じ）。1番目のキャプチャが手数
const QRegularExpression& variationHeaderCaptureRe();

// === 手数で始まる行 ===

/// 手数で始まる行の1手（"1 ７六歩(77)   ( 0:01/00:00:01) *コメント"）
struct NumberedMove {
    QString text;                    ///< 指し手・終局語の表記（手数・消費時間・コメント・分岐の印を除く）
    std::optional<RecordTime> time;  ///< 消費時間と累計（書かれていなければ空。読めない値は表記のまま残す）
    QString comment;                 ///< 行内のコメント（* の後ろ。行末まで）
};

/// 手数で始まる行を読む。1行に複数の手が並ぶこともある（表記のない手は読み飛ばす）。
/// maxMoves >= 0 のときは最大 maxMoves 手までで打ち切る
QList<NumberedMove> readNumberedMoves(const QString& line, qsizetype maxMoves = -1, const CancelFlag& cancel = {});

// === BOD盤面解析 ===

/// 手番の行（「先手番」「下手番」「後手番」「上手番」だけの行）が指す手番。手番の行でなければ nullopt
[[nodiscard]] std::optional<Turn> sideToMoveLine(QStringView line);

/// 局面図を読んだ結果
enum class BodRead {
    NotFound,    ///< 局面図が無い
    Read,        ///< 読めた
    Unreadable,  ///< 局面図はあるが、読めない駒があるか9段がそろっていない
};

/**
 * @brief 局面図（BOD・「配置：」）を局面にする
 *
 * 盤の9段・両者の持駒・手番（「後手番」「上手番」）・手数（「手数＝N」の次の手）を読む。
 * 読めない部分を飛ばすと別の局面になるので、一部でも読めなければ Unreadable を返す。
 *
 * lines には開始局面の行だけを渡す（指し手とコメントの行を渡さない。KifTextParser の startPositionLines）
 */
BodRead readBodPosition(const QStringList& lines, Position& out);

} // namespace KifLexer

#endif // KIFLEXER_H
