#ifndef SENNICHITEDETECTOR_H
#define SENNICHITEDETECTOR_H

/// @file sennichitedetector.h
/// @brief 千日手検出ユーティリティクラスの定義

#include <QList>
#include <QString>
#include <QStringList>

#include "shogitypes.h"

/**
 * @brief 千日手（同一局面の4回出現）を検出するユーティリティクラス
 *
 * 局面履歴から千日手を判定する。通常の千日手（引き分け）と
 * 連続王手の千日手（反則負け）を区別して報告する。
 * 状態を持たないstaticメソッドのみのクラス。
 */
class SennichiteDetector {
public:
    /// 千日手になる同じ局面の出現の数（最新の局面を含めて）
    static constexpr int kRepetitions = 4;

    /// 事前に計算済みの局面キー・手番・王手状態（再パースとビットボード再構築を避ける高速判定用）
    struct PositionEntry {
        QString positionKey;
        Turn sideToMove = Turn::Black;
        bool inCheck = false;
        bool valid = true;
    };

    /// 千日手判定の結果
    enum class Result {
        None,                 ///< 千日手ではない
        Draw,                 ///< 千日手（引き分け）
        ContinuousCheckByBlack,  ///< 先手の連続王手 → 先手の反則負け
        ContinuousCheckByWhite   ///< 後手の連続王手 → 後手の反則負け
    };

    /**
     * @brief sfenRecord の最新局面が kRepetitions 回目以降の出現かチェックし、結果を返す
     * @param sfenRecord SFEN履歴（各要素: "board turn hand moveNum"）
     * @return 千日手判定結果
     */
    static Result check(const QStringList& sfenRecord);

    /**
     * @brief 事前計算済みの局面キー・王手履歴から千日手を判定する（SFEN 再パースなし）
     */
    static Result check(const QList<PositionEntry>& history);

private:
    static Result classifyContinuousCheck(int blackMoves, int blackCheckCount,
                                          int whiteMoves, int whiteCheckCount);

    /**
     * @brief 連続王手判定（1回目と4回目の出現の間の全手順を調べる）
     * @param sfenRecord SFEN履歴
     * @param firstIdx 1回目の出現インデックス
     * @param fourthIdx 4回目の出現インデックス（= sfenRecord末尾）
     * @return 連続王手があれば該当する Result、なければ Result::Draw
     */
    static Result checkContinuousCheck(const QStringList& sfenRecord,
                                       int firstIdx,
                                       int fourthIdx);
};

#endif // SENNICHITEDETECTOR_H
