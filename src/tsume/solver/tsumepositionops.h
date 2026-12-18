#ifndef TSUMEPOSITIONOPS_H
#define TSUMEPOSITIONOPS_H

/// @file tsumepositionops.h
/// @brief 詰将棋共通の純粋局面プリミティブ（検証・1手詰・反駁優先度・1枚除去）

#include "shogiposition.h"

#include <position.h>
#include <types.h>

#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// 詰将棋モジュール全体で共有する純粋局面演算（Shidare の shogi::Position を単一表現として使用）。
/// 検証・1手詰・反駁優先度・1枚除去はすべて先後対称（attacker = pos.side_to_move()）。
namespace TsumePositionOps {

constexpr int kBoardSquares = shogi::kSquareCount;
/// 詰み手順の許容上限手数（検証・再生・キャッシュ・駒の働き解析で共通）
constexpr qsizetype kMaxMateLinePlies = 9999;

/// 1パス詰み手順検証の結果
struct MateLineCheck {
    bool valid = false;
    int plies = 0;
    int surplusCount = 0;                ///< 詰み上がり局面での攻方残持駒枚数
    shogi::Position terminalPosition;    ///< 詰み上がり局面
    std::vector<shogi::Move> moves;      ///< 検証済み Move 列
};

/// USI 文字列を現在の局面 pos に基づいて O(1) で shogi::Move へ変換する（合法手生成なし）
std::optional<shogi::Move> parseUsiMove(const shogi::Position& pos, std::string_view usi) noexcept;
inline std::optional<shogi::Move> parseUsiMove(const shogi::Position& pos, const QString& usi)
{
    const QByteArray bytes = usi.toLatin1();
    return parseUsiMove(pos, std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
}

/// shogi::Move の合法性を O(1) 検査し、合法なら履歴ノード確保なしで pos へ適用する（make_move 使用）
[[nodiscard]] bool tryApplyLegalMove(shogi::Position& pos, const shogi::Move& move, shogi::MoveUndo& undo);

/// USI 文字列を O(1) でパース・合法性検証し、履歴ノード確保なしで pos へ適用する
[[nodiscard]] bool tryApplyUsiMove(shogi::Position& pos, std::string_view usi, shogi::Move* appliedOut = nullptr);
[[nodiscard]] inline bool tryApplyUsiMove(shogi::Position& pos, const QString& usi, shogi::Move* appliedOut = nullptr)
{
    const QByteArray bytes = usi.toLatin1();
    return tryApplyUsiMove(pos, std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())),
                           appliedOut);
}

/// 攻方の盤上王手（成り／不成の別版）が合法かつ王手になるか O(1) で判定する
bool isAlternatePromotionCheck(const shogi::Position& prevPos, const shogi::Move& move);

/// 攻方の盤上王手 move が成・不成両方王手かつ玉方の利き先（即捕獲ゼロモード）か O(1) で判定する
bool isImmediatePromotionZeroMode(const shogi::Position& prevPos, const shogi::Move& move);

/// 1パスで合法性・連続王手・終端詰み・終端局面・攻方駒余り枚数を一括検証する（先後対称）
MateLineCheck validateMateLine(const shogi::Position& start, const QStringList& usiMoves);
MateLineCheck validateMateLine(const QString& sfen, const QStringList& usiMoves);

/// 攻方手番の局面で1手詰が存在するか（make_move / unmake_move + has_legal_move）
bool hasImmediateMate(const shogi::Position& pos);
/// 攻方手番の局面で1手詰の王手一覧を返す（maxCount > 0 なら上限で打ち切り）
std::vector<shogi::Move> findImmediateMates(const shogi::Position& pos, int maxCount = -1);

/// 玉方合法応手の列挙要素（指し手・USI 文字列・指した後の SFEN）
struct LegalReply {
    shogi::Move move;
    QString usi;
    QString afterSfen;
};

/// 玉方の応手が反駁（不詰）になりやすい順の優先度（小さいほど先に調べる）
int defenseRefutationPriority(const shogi::Position& beforeDefense, const shogi::Move& defense);

/// 局面の合法応手と指した後の SFEN 一覧を列挙する。
/// sortByRefutationPriority が true のとき defenseRefutationPriority 昇順で安定ソートする。
std::vector<LegalReply> enumerateLegalReplies(const shogi::Position& pos,
                                              bool sortByRefutationPriority = false);
std::vector<LegalReply> enumerateLegalReplies(const QString& sfen,
                                              bool sortByRefutationPriority = false);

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

/// Core（BoardSquare / PieceKind）と Shidare（shogi::Position）の境界変換
inline int toShogiSquare(BoardSquare square) noexcept
{
    return square.isValid() ? shogi::make_square(square.rank - 1, 9 - square.file) : -1;
}
inline shogi::PieceType toShogiPieceKind(PieceKind kind) noexcept
{
    return static_cast<shogi::PieceType>(static_cast<int>(kind) + 1);
}
inline Piece fromShogiPiece(int encoded) noexcept
{
    if (shogi::is_empty(encoded)) return Piece::None;
    const Turn side = shogi::piece_color(encoded) == shogi::Color::Black ? Turn::Black : Turn::White;
    const auto kind = static_cast<PieceKind>(static_cast<int>(shogi::piece_type(encoded)) - 1);
    return makePiece(side, kind);
}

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

} // namespace TsumePositionOps

#endif // TSUMEPOSITIONOPS_H
