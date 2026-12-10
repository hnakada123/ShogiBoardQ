#ifndef KI2LEXER_H
#define KI2LEXER_H

/// @file ki2lexer.h
/// @brief KI2形式固有の字句解析（行の種類・結果行・1行に並んだ指し手の切り出し）

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <optional>

#include "shogitypes.h"
#include "terminaltype.h"

namespace Ki2Lexer {

// === 正規表現アクセサ ===

/// 結果行検出（キャプチャあり）: "まで○手で..." の手数をキャプチャ
const QRegularExpression& resultPatternCaptureRe();

// === 行の種類判定 ===

/// KI2行が指し手行かどうか判定（▲または△で始まる）
bool isKi2MoveLine(const QString& line);

// === 結果行解析 ===

/// 結果行（"まで77手で先手の勝ち"）を読んだ値
struct ResultLine {
    TerminalType terminal = TerminalType::None;
    int moveCount = 0;
    QString terminalText; ///< 独自の結果行の終局理由
    /// 行が名指しした側（"先手の勝ち" なら先手、"後手の反則負け" なら後手）。名指しがなければ空
    std::optional<Turn> named;

    /// 終局の行を記録する側（RecordEntry::endingSide と同じ規則。書き出しの buildEndingLine の逆）
    Turn endingSide(Turn sideToMove) const;
};

/// 結果行を読む。結果行でなければ空
std::optional<ResultLine> parseResultLine(const QString& line);

// === 指し手テキスト解析 ===

/// KI2 の指し手の行（"▲７六歩    △３四歩 *コメント"）
struct MovesLine {
    QStringList moves;  ///< 手番の印で始まる指し手の表記（1行に複数手が並ぶことがある）
    QString comment;    ///< 行内コメント（"*" から行末まで。KIF の行内コメントと同じ。無ければ空）
};

/// KI2 の指し手の行を指し手と行内コメントに分ける（コメントの中の手番の印を指し手と読まない）。
/// maxMoves >= 0 のときは最大 maxMoves 手までで打ち切る
MovesLine splitMovesLine(const QString& line, qsizetype maxMoves = -1);

} // namespace Ki2Lexer

#endif // KI2LEXER_H
