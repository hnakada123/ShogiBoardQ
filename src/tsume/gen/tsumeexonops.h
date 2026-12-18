#ifndef TSUMEEXONOPS_H
#define TSUMEEXONOPS_H

/// @file tsumeexonops.h
/// @brief エクソン・スプライサの幾何反転・系統キー・局所 k-mer・左掃引逆適用プリミティブ

#include "tsumeedittypes.h"

#include <position.h>
#include <types.h>

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace TsumeExonSplicer {

/// 前半エクソン1手分の復元用記録
struct PrefixStep {
    std::string usi;
    bool isBlack = true;
    bool isDrop = false;
    int fromSq = -1;
    int toSq = -1;
    bool promoted = false;
    shogi::PieceType movedOrigPt = shogi::PieceType::Empty;
    int capturedPiece = 0; ///< 元の手順で toSq にあった相手駒（0 なら非捕獲）
};

/// 局面を左右鏡像反転する（持駒・手番はそのまま）
shogi::Position mirrorPositionHorizontal(const shogi::Position& src);

/// USI 手順を左右鏡像反転する（不正な指し手を含む場合は std::nullopt）
std::optional<QStringList> mirrorPvHorizontal(const QStringList& pv);

/// 前半ステップ列の盤上座標を (dr, dc) だけ平行移動する（盤外にはみ出す場合は std::nullopt）
std::optional<std::vector<PrefixStep>> shiftPrefixSteps(const std::vector<PrefixStep>& src, int dr, int dc);

/// 1 手の USI 指し手を PrefixStep へ展開し cur を進める共通ヘルパ
bool parseAndApplyPrefixStep(shogi::Position& cur, const QString& mv, bool requireCheckAlternation,
                             PrefixStep& stepOut, bool* isSacrificeOut = nullptr);

/// 開始局面から最大 maxSteps 手の局面列と PrefixStep 列を展開する
bool extractPrefixStates(const shogi::Position& startPos, const QStringList& pv, int maxSteps,
                         std::vector<shogi::Position>& statesOut, std::vector<PrefixStep>& stepsOut);

/// 2 局面間で駒が異なる盤上マス数を返す
int countBoardDiffSquares(const shogi::Position& a, const shogi::Position& b);

/// 後手玉の座標と玉周囲 3x3 マスの局所パターン（52bit パック済み De Bruijn 3x3+king k-mer、玉不在時は 0）
std::uint64_t kmer3x3WithKing(const shogi::Position& pos);

/// 末尾8手（最終手除く）を詰め上がり玉座標基準＋左右反転で正規化した系統キーを返す
QString lineageKeyTail8FromKing(int terminalKingSq, const QStringList& pv);
QString lineageKeyTail8(const shogi::Position& startPos, const QStringList& pv);
QString lineageKeyTail8(const QString& sfen, const QStringList& pv);

/// 後半局面 targetPos に対して前半手順 steps を末尾から左掃引（逆適用）し、
/// 盤面規則および順方向の連続王手ラウンドトリップ一致を満たす開始局面を返す
std::optional<shogi::Position> unwindLeftSweep(const shogi::Position& targetPos,
                                               const std::vector<PrefixStep>& steps,
                                               const TsumeEditBoard::Limits& limits);

} // namespace TsumeExonSplicer

#endif // TSUMEEXONOPS_H
