#ifndef ANALYSISOPTIONS_H
#define ANALYSISOPTIONS_H

/// @file analysisoptions.h
/// @brief 検討・詰み探索・棋譜解析の開始オプション

#include <QString>
#include <QtGlobal>

#include "usiposition.h"

/// 棋譜解析の範囲と1局面の思考時間
struct KifuAnalysisOptions {
    int startPly = 0;       ///< 解析を始める手数（0以上）
    int endPly = -1;        ///< 解析を終える手数（-1 は末尾まで）
    int movetimeMs = 1000;  ///< 1局面の思考時間（ms）

    /// 範囲を手数 lastPly の手順に収める（終わりの -1 は末尾まで）
    KifuAnalysisOptions boundedTo(int lastPly) const
    {
        KifuAnalysisOptions bounded = *this;
        bounded.startPly = qBound(0, startPly, lastPly);
        bounded.endPly = endPly < 0 ? lastPly : qBound(bounded.startPly, endPly, lastPly);
        return bounded;
    }
};

/// 検討・詰み探索の開始オプション
struct AnalysisOptions {
    enum class Mode { Consideration, Tsume };

    Mode     mode = Mode::Consideration;
    QString  enginePath;                ///< エンジン実行ファイル
    QString  engineName;                ///< 表示用エンジン名
    UsiPosition position;               ///< 探索する局面（そこに至った直前の手は読み筋の「同」の判定に使う）
    int      byoyomiMs = 0;             ///< 0=無制限、>0=ms
    int      multiPV   = 1;             ///< MultiPV（候補手の数）
};

#endif // ANALYSISOPTIONS_H
