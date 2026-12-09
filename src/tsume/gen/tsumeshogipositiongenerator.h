#ifndef TSUMESHOGIPOSITIONGENERATOR_H
#define TSUMESHOGIPOSITIONGENERATOR_H

/// @file tsumeshogipositiongenerator.h
/// @brief ランダム詰将棋候補局面生成クラスの定義

#include <QString>
#include <QStringList>
#include "threadtypes.h"

/**
 * @brief ランダムな詰将棋候補局面をSFEN文字列として生成する
 *
 * 攻方（先手）が玉方（後手）の玉を詰ます局面を生成する。
 * 攻方の玉は配置しない（詰将棋の慣例）。
 * 未使用駒は受方持駒に追加する（詰将棋の慣例）。
 */
class TsumeshogiPositionGenerator
{
public:
    struct Settings {
        int maxAttackPieces = 4;     ///< 攻め駒上限（盤上+持駒合計）
        int maxDefendPieces = 1;     ///< 守り駒上限（玉以外）
        int attackRange = 3;         ///< 玉からの攻め駒配置範囲
        bool addRemainingToDefenderHand = true; ///< 未使用駒を受方持駒に入れる
    };

    void setSettings(const Settings& s);
    QString generate();

    /// SFEN局面で守方（後手）玉に王手がかかっているか（攻方玉がなくても判定できる）
    static bool isDefenderKingInCheck(const QString& sfen);

private:
    Settings m_settings;

    QString generateOnce() const;
};

#endif // TSUMESHOGIPOSITIONGENERATOR_H
