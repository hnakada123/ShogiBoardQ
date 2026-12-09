#ifndef TSUMEMATEOUTCOME_H
#define TSUMEMATEOUTCOME_H

/// @file tsumemateoutcome.h
/// @brief 詰将棋の余詰情報（TsumeCookInfo）の定義

#include <QString>
#include <QStringList>

#include <utility>

/**
 * @brief 唯一解検査・自然免疫・軽量余詰検査で共通使用する余詰情報
 */
struct TsumeCookInfo {
    QStringList path;   ///< 開始局面から余詰局面までの手順（ply 手）
    QString mainMove;   ///< 主手順（作意）の攻手（USI）
    QString cookMove;   ///< 別詰み（余詰）の攻手（USI）
    int ply = -1;       ///< 余詰のある攻方手番（0 = 初手、未検出 = -1）
    bool isTwoPly = false; ///< 自然免疫での 2 手手順前後・遠回り合流フラグ

    bool isValid() const { return ply >= 0 && !cookMove.isEmpty(); }

    static TsumeCookInfo atPly(int cookPly, QString main, QString cook,
                               QStringList cookPath = {}, bool twoPly = false)
    {
        return TsumeCookInfo{std::move(cookPath), std::move(main), std::move(cook), cookPly, twoPly};
    }
};

#endif // TSUMEMATEOUTCOME_H
