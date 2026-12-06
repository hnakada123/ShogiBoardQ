#ifndef TSUMEPOSITIONOPS_H
#define TSUMEPOSITIONOPS_H

/// @file tsumepositionops.h
/// @brief 詰将棋共通の純粋局面プリミティブ（検証・1手詰・反駁優先度・1枚除去・片玉編集）

#include "shogiposition.h"
#include "tsumeedittypes.h"

#include <position.h>
#include <types.h>

#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <vector>

/// 詰将棋モジュール全体で共有する純粋局面演算（Hayanagi の shogi::Position を単一表現として使用）。
/// 検証・1手詰・反駁優先度・1枚除去はすべて先後対称（attacker = pos.side_to_move()）。
namespace TsumePositionOps {

constexpr int kBoardSquares = shogi::kSquareCount;

/// 1パス詰み手順検証の結果
struct MateLineCheck {
    bool valid = false;
    int plies = 0;
    int surplusCount = 0;                ///< 詰み上がり局面での攻方残持駒枚数
    shogi::Position terminalPosition;    ///< 詰み上がり局面
    std::vector<shogi::Move> moves;      ///< 検証済み Move 列
};

/// 1パスで合法性・連続王手・終端詰み・終端局面・攻方駒余り枚数を一括検証する（先後対称）
MateLineCheck validateMateLine(const shogi::Position& start, const QStringList& usiMoves);
MateLineCheck validateMateLine(const QString& sfen, const QStringList& usiMoves);

/// 攻方手番の局面で1手詰が存在するか（make_move / unmake_move + has_legal_move）
bool hasImmediateMate(const shogi::Position& pos);
/// 攻方手番の局面で1手詰の王手一覧を返す（maxCount > 0 なら上限で打ち切り）
std::vector<shogi::Move> findImmediateMates(const shogi::Position& pos, int maxCount = -1);

/// 玉方の応手が反駁（不詰）になりやすい順の優先度（小さいほど先に調べる）
int defenseRefutationPriority(const shogi::Position& beforeDefense, const shogi::Move& defense);

/// 手数なし正規化キャッシュキー
std::string cacheKey(const shogi::Position& pos);
/// 1手目手数付きの SFEN 文字列（"<board> <side> <hands> 1"）
QString toSfenMoveOne(const shogi::Position& pos);

/// 2局面が完全に同一か（手番・盤・両者持駒）
bool samePosition(const shogi::Position& a, const shogi::Position& b);

/// 玉方（非手番側）の玉にすでに王手がかかっているか（先後対称）
bool isDefenderKingInCheck(const shogi::Position& pos);
bool isDefenderKingInCheck(const QString& sfen);

/// 玉方手番・王手中・合法応手なしの0手詰み上がり局面か（片玉後手玉限定）
bool isMateEnding(const shogi::Position& pos);
bool isMateEnding(const QString& sfen);

/// 玉以外の盤上駒と攻方持駒を1枚ずつ玉方持駒へ移した局面列を返す（先後対称）
std::vector<shogi::Position> onePieceRemoved(const shogi::Position& pos);
QStringList onePieceRemovedSfens(const QString& sfen);

/// Core（Position / BoardSquare / PieceKind）と Hayanagi（shogi::Position）の境界変換
inline int toHayanagiSquare(BoardSquare square) noexcept
{
    return square.isValid() ? shogi::make_square(square.rank - 1, 9 - square.file) : -1;
}
inline BoardSquare fromHayanagiSquare(int sq) noexcept
{
    if (sq < 0 || sq >= kBoardSquares) return {};
    return BoardSquare{9 - shogi::square_col(sq), shogi::square_row(sq) + 1};
}
inline shogi::PieceType toHayanagiPieceKind(PieceKind kind) noexcept
{
    return static_cast<shogi::PieceType>(static_cast<int>(kind) + 1);
}
shogi::Position toHayanagi(const Position& pos);
Position fromHayanagi(const shogi::Position& pos);

/// 盤面・駒ユーティリティ
int countAttackPieces(const shogi::Position& pos);
bool isSlider(shogi::PieceType pt);
bool canPromoteMove(shogi::Color color, shogi::PieceType unpromoted, int from, int to);
QString makeMoveUsi(int from, int to, bool promoted);
QString makeDropUsi(shogi::PieceType pt, int to);

/// --- 片玉詰将棋（先手攻め・後手玉）編集プリミティブ ---

/// SFEN を片玉局面（後手玉1枚・先手玉0枚）として読み込む
bool loadSingleKingProblem(const QString& sfen, shogi::Position& out);

/// 途中保存など外から来た SFEN を、生成器が扱う問題の局面（先手手番・後手玉1枚・先手玉なし・
/// 玉方に王手なし）として読み、書き直した SFEN（手数は1）を返す。読めなければ空
QString canonicalProblemSfen(const QString& sfen);

/// 盤上と攻方（先手）持駒から盤面規則（40駒保存則・二歩・行き所のない駒・Limits）を検証し、
/// addRemainingToDefenderHand に従って玉方（後手）持駒と手番を確定させる。
bool finalizeSingleKingPosition(shogi::Position& pos, shogi::Color sideToMove,
                                const TsumeEditBoard::Limits& limits,
                                bool enforceLimits = true, bool requireAttackPiece = true);

/// 後手玉に王手している攻方（先手）駒のマス一覧（O(1) ビットボード演算）
std::vector<int> findBlackCheckers(const shogi::Position& pos, int whiteKingSq);

/// pieceSq に置くと kingSq の後手玉に王手をかけられる攻方駒種一覧（成香・成桂含む）
std::vector<shogi::PieceType> checkingPieceTypesFor(int pieceSq, int kingSq,
                                                    const shogi::Position& pos);

} // namespace TsumePositionOps

#endif // TSUMEPOSITIONOPS_H
