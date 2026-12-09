#ifndef TSUMEMATEOUTCOME_H
#define TSUMEMATEOUTCOME_H

/// @file tsumemateoutcome.h
/// @brief 詰将棋探索結果（MateSearchOutcome）と余詰情報（TsumeCookInfo）の統一型定義

#include "mateoracle.h"
#include "tsumeevaluation.h"

#include <QString>
#include <QStringList>

#include <cstdint>
#include <utility>

/**
 * @brief 詰将棋の各種探索バックエンド（Hayanagi / df-pn / 外部 USI エンジン）の統一結果ステータス
 */
enum class MateSearchStatus {
    Unknown,     ///< 時間切れ・ノード上限・判定不能
    Mate,        ///< 詰みあり
    NoMate,      ///< 不詰
    TooLong,     ///< 指定手数以内に詰みなし（それより長い詰みは未判定）
    Cancelled,   ///< 外部から中断
    Unsupported, ///< エンジンが go mate 非対応
};

/**
 * @brief 詰将棋探索の統一結果型
 */
struct MateSearchOutcome {
    MateSearchStatus status = MateSearchStatus::Unknown;
    int plies = 0;
    bool exact = false;
    QString bestMove;
    QStringList pv;
    std::uint64_t nodes = 0;
    std::uint64_t discardedVerdicts = 0;
    QString detail;

    static MateSearchOutcome fromMateAnswer(const MateAnswer& answer)
    {
        MateSearchOutcome out;
        switch (answer.kind) {
        case MateAnswer::Kind::Mate:
            out.status = MateSearchStatus::Mate;
            out.pv = answer.pv;
            out.plies = static_cast<int>(answer.pv.size());
            out.exact = true;
            if (!answer.pv.isEmpty()) out.bestMove = answer.pv.first();
            break;
        case MateAnswer::Kind::NoMate:
            out.status = MateSearchStatus::NoMate;
            out.exact = true;
            break;
        case MateAnswer::Kind::TooLong:
            out.status = MateSearchStatus::TooLong;
            break;
        case MateAnswer::Kind::Unsupported:
            out.status = MateSearchStatus::Unsupported;
            break;
        case MateAnswer::Kind::Unknown:
            out.status = MateSearchStatus::Unknown;
            break;
        }
        return out;
    }

    MateAnswer toMateAnswer() const
    {
        MateAnswer ans;
        switch (status) {
        case MateSearchStatus::Mate:
            ans.kind = MateAnswer::Kind::Mate;
            ans.pv = pv;
            break;
        case MateSearchStatus::NoMate:
            ans.kind = MateAnswer::Kind::NoMate;
            break;
        case MateSearchStatus::TooLong:
            ans.kind = MateAnswer::Kind::TooLong;
            break;
        case MateSearchStatus::Unsupported:
            ans.kind = MateAnswer::Kind::Unsupported;
            break;
        case MateSearchStatus::Unknown:
        case MateSearchStatus::Cancelled:
            ans.kind = MateAnswer::Kind::Unknown;
            break;
        }
        return ans;
    }

    static MateSearchOutcome fromEvaluation(const TsumeEvaluation& eval)
    {
        MateSearchOutcome out;
        out.plies = eval.plies;
        out.pv = eval.pv;
        out.bestMove = eval.bestMove;
        out.detail = eval.detail;
        switch (eval.status) {
        case TsumeEvaluation::Status::Mate:
            out.status = MateSearchStatus::Mate;
            out.exact = true;
            break;
        case TsumeEvaluation::Status::NoMate:
            out.status = MateSearchStatus::NoMate;
            out.exact = true;
            break;
        case TsumeEvaluation::Status::Unknown:
            out.status = (eval.failure == TsumeEvaluation::FailureKind::Cancelled)
                ? MateSearchStatus::Cancelled
                : MateSearchStatus::Unknown;
            break;
        }
        return out;
    }

    TsumeEvaluation toEvaluation() const
    {
        TsumeEvaluation eval;
        eval.plies = plies;
        eval.pv = pv;
        eval.bestMove = bestMove.isEmpty() && !pv.isEmpty() ? pv.first() : bestMove;
        eval.detail = detail;
        switch (status) {
        case MateSearchStatus::Mate:
            eval.status = TsumeEvaluation::Status::Mate;
            break;
        case MateSearchStatus::NoMate:
            eval.status = TsumeEvaluation::Status::NoMate;
            eval.failure = TsumeEvaluation::FailureKind::NoMate;
            break;
        case MateSearchStatus::Cancelled:
            eval.status = TsumeEvaluation::Status::Unknown;
            eval.failure = TsumeEvaluation::FailureKind::Cancelled;
            break;
        case MateSearchStatus::TooLong:
        case MateSearchStatus::Unknown:
            eval.status = TsumeEvaluation::Status::Unknown;
            eval.failure = TsumeEvaluation::FailureKind::TimeoutOrLimit;
            break;
        case MateSearchStatus::Unsupported:
            eval.status = TsumeEvaluation::Status::Unknown;
            eval.failure = TsumeEvaluation::FailureKind::EngineError;
            break;
        }
        return eval;
    }
};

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
