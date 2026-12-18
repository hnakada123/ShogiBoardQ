/// @file sennichitedetector.cpp
/// @brief 千日手検出ユーティリティクラスの実装

#include "sennichitedetector.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "enginemovevalidator.h"

#include "logcategories.h"

namespace {

/// 通常の SFEN 文字列から最初の3フィールド（board turn hand）のビューをゼロ確保で切り出す（失敗時は空）
QStringView fastThreeFieldsView(QStringView sfen)
{
    sfen = sfen.trimmed();
    const qsizetype sp1 = sfen.indexOf(QLatin1Char(' '));
    if (sp1 <= 0 || !sfen.sliced(0, sp1).contains(QLatin1Char('/'))) return {};
    const qsizetype sp2 = sfen.indexOf(QLatin1Char(' '), sp1 + 1);
    if (sp2 <= sp1 + 1) return {};
    const qsizetype sp3 = sfen.indexOf(QLatin1Char(' '), sp2 + 1);
    const qsizetype end3 = (sp3 < 0) ? sfen.size() : sp3;
    // 4フィールド目が複数ある（moves 等）場合は通常パスへ委ねる
    if (sp3 >= 0 && sfen.indexOf(QLatin1Char(' '), sp3 + 1) >= 0) return {};
    return sfen.sliced(0, end3);
}

} // namespace

SennichiteDetector::Result SennichiteDetector::check(const QStringList& sfenRecord)
{
    if (sfenRecord.size() < kRepetitions) return Result::None;

    // 手数を除いた "board turn hand"（持ち駒は標準の並び）
    const QString currentKey = SfenUtils::normalizeSfenKey(sfenRecord.last());
    if (currentKey.isEmpty()) return Result::None;

    const qsizetype boardTurnSep = currentKey.indexOf(QLatin1Char(' '), currentKey.indexOf(QLatin1Char(' ')) + 1);
    const QStringView currentBoardAndTurn =
        boardTurnSep > 0 ? QStringView(currentKey).sliced(0, boardTurnSep) : QStringView();

    // 同一局面キーの出現インデックスを収集（盤面・手番をゼロ確保で先に照合し、不一致の大半を即スキップ）
    QList<int> occurrences;
    for (int i = 0; i < sfenRecord.size(); ++i) {
        const QStringView fastKey = fastThreeFieldsView(sfenRecord.at(i));
        if (!fastKey.isEmpty()) {
            if (fastKey == QStringView(currentKey)) {
                occurrences.append(i);
                continue;
            }
            if (!currentBoardAndTurn.isEmpty() && !fastKey.startsWith(currentBoardAndTurn)) {
                continue;
            }
        }
        if (SfenUtils::normalizeSfenKey(sfenRecord.at(i)) == currentKey) {
            occurrences.append(i);
        }
    }

    if (occurrences.size() < kRepetitions) return Result::None;

    // 4回以上出現 → 1回目の出現から4回目の出現までの全区間で連続王手判定（日本将棋連盟 対局規則 第8条）
    const int firstIdx  = occurrences.at(occurrences.size() - kRepetitions);
    const int fourthIdx = occurrences.last();

    return checkContinuousCheck(sfenRecord, firstIdx, fourthIdx);
}

SennichiteDetector::Result SennichiteDetector::check(const QList<PositionEntry>& history)
{
    if (history.size() < kRepetitions) return Result::None;

    const QString& currentKey = history.last().positionKey;
    if (currentKey.isEmpty()) return Result::None;

    QList<int> occurrences;
    for (int i = 0; i < history.size(); ++i) {
        if (history.at(i).positionKey == currentKey) {
            occurrences.append(i);
        }
    }
    if (occurrences.size() < kRepetitions) return Result::None;

    const int firstIdx = occurrences.at(occurrences.size() - kRepetitions);
    const int fourthIdx = occurrences.last();
    if (fourthIdx - firstIdx < 2) return Result::Draw;

    int blackCheckCount = 0;
    int whiteCheckCount = 0;
    int blackMoves = 0;
    int whiteMoves = 0;
    for (int i = firstIdx + 1; i <= fourthIdx; ++i) {
        const PositionEntry& entry = history.at(i);
        if (!entry.valid) continue;
        if (entry.sideToMove == Turn::Black) {
            ++whiteMoves;
            if (entry.inCheck) ++whiteCheckCount;
        } else {
            ++blackMoves;
            if (entry.inCheck) ++blackCheckCount;
        }
    }
    return classifyContinuousCheck(blackMoves, blackCheckCount, whiteMoves, whiteCheckCount);
}

SennichiteDetector::Result SennichiteDetector::classifyContinuousCheck(
    int blackMoves, int blackCheckCount, int whiteMoves, int whiteCheckCount)
{
    // 一方が全ての手で王手を続けていたら連続王手の千日手
    if (blackMoves > 0 && blackCheckCount == blackMoves) {
        qCInfo(lcGame) << "Sennichite: continuous check by black (sente)";
        return Result::ContinuousCheckByBlack;
    }
    if (whiteMoves > 0 && whiteCheckCount == whiteMoves) {
        qCInfo(lcGame) << "Sennichite: continuous check by white (gote)";
        return Result::ContinuousCheckByWhite;
    }

    qCInfo(lcGame) << "Sennichite: draw by repetition";
    return Result::Draw;
}

SennichiteDetector::Result SennichiteDetector::checkContinuousCheck(
    const QStringList& sfenRecord,
    int firstIdx,
    int fourthIdx)
{
    // 1回目と4回目の間の全局面を調べる
    // 各局面について王手判定を行い、一方の側が全て王手なら連続王手
    //
    // SFENの手番フィールド:
    //   "b" = 先手（Black）の手番 → 直前に後手が指した
    //   "w" = 後手（White）の手番 → 直前に先手が指した
    //
    // 「手番側の玉が王手されている」= 直前の相手の手が王手だった

    if (fourthIdx - firstIdx < 2) return Result::Draw;

    Position board;

    // 一方の指し手がすべて王手かどうかは、その側が指した直後の局面（相手の手番の局面）だけで数える。
    // 王手をかけた側の手番の局面まで分母に入れると、毎手王手でも成立しない
    int blackCheckCount = 0;   // 先手が王手をかけた回数（後手番で後手の玉が王手されている回数）
    int whiteCheckCount = 0;   // 後手が王手をかけた回数（先手番で先手の玉が王手されている回数）
    int blackMoves = 0;        // firstIdx と fourthIdx の間で先手が指した手の数（後手番の局面数）
    int whiteMoves = 0;        // 同じく後手が指した手の数（先手番の局面数）

    // firstIdx+1 から fourthIdx までの局面を調べる
    // firstIdx+1 は1回目の出現の直後（次の手が指された局面）
    for (int i = firstIdx + 1; i <= fourthIdx; ++i) {
        const std::optional<Position> position = Position::fromSfen(sfenRecord.at(i));
        if (!position) continue;
        board = *position;
        const Turn turn = board.sideToMove();

        // 手番側の玉が王手されているか（= 直前の相手の手が王手）
        const bool inCheck = EngineMoveValidator::isInCheck(board, turn);
        if (turn == Turn::Black) {
            // 先手番の局面 = 直前に後手が指した
            ++whiteMoves;
            if (inCheck) ++whiteCheckCount;
        } else {
            // 後手番の局面 = 直前に先手が指した
            ++blackMoves;
            if (inCheck) ++blackCheckCount;
        }
    }

    return classifyContinuousCheck(blackMoves, blackCheckCount, whiteMoves, whiteCheckCount);
}
