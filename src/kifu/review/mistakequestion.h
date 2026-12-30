#ifndef MISTAKEQUESTION_H
#define MISTAKEQUESTION_H

/// @file mistakequestion.h
/// @brief 実戦の悪手から作る1局面1問の問題

#include <QString>
#include <QStringList>

#include "usiscore.h"

/**
 * @brief 棋譜解析で判定の付いた1手から作る問題（局面で最善手を指す）
 *
 * 画面の文は持たず、値だけを持つ（言語と表記の設定を替えても、出題のたびに作り直せる）。
 */
struct MistakeQuestion {
    /// 実戦の手の判定
    enum class Quality { None, Inaccuracy, Mistake, Blunder };
    /// 詰みが絡む手
    enum class Swing { None, MissedMate, AllowedMate };

    QString sfen;            ///< 問う局面（指す前）
    QString precedingMove;   ///< その局面に至った手（USI。無ければ空）
    QString bestMove;        ///< エンジンの最善手（USI）
    QStringList bestLine;    ///< 最善手からの読み筋（USI）
    QString playedMove;      ///< 実戦の手（USI）
    QStringList playedLine;  ///< 実戦の手の後の読み筋（USI）
    Quality quality = Quality::None;
    Swing swing = Swing::None;
    double loss = 0.0;       ///< 指した側の勝率の下がり幅（%）
    UsiScore before;         ///< 指す前の評価値（先手から見た値）
    UsiScore after;          ///< 指した後の評価値（先手から見た値）
    int ply = 0;             ///< 実戦の手数
    QString blackName;       ///< 対局者（棋譜の対局情報。無ければ空）
    QString whiteName;
};

#endif // MISTAKEQUESTION_H
