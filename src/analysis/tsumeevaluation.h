#ifndef TSUMEEVALUATION_H
#define TSUMEEVALUATION_H

#include <QMetaType>
#include <QString>
#include <QStringList>

#include <utility>

struct TsumeEvaluation {
    enum class Status { Unknown, Mate, NoMate };
    /// 判定で要求する詳細度（手数のみ・初手のみ・全手順）
    enum class DetailLevel { LengthOnly, FirstMove, FullLine };
    /// Unknown / NoMate 時の構造化された理由（UI 文言の分岐やリトライ判定に利用）
    enum class FailureKind {
        None,
        Cancelled,
        TimeoutOrLimit,
        NoMate,
        InvalidPosition,
        InvalidEngineLine,
        EngineError,
    };

    Status status = Status::Unknown;
    int plies = 0; // Mate のときのみ、最短の攻手・最長の応手による確定手数。
    QStringList pv;
    QString detail;
    QString bestMove;                 ///< Mate のときの最短初手（FirstMove / FullLine で設定）
    FailureKind failure = FailureKind::None;

    TsumeEvaluation(Status s = Status::Unknown, int p = 0, QStringList v = {}, QString d = {},
                    QString bm = {}, FailureKind f = FailureKind::None)
        : status(s)
        , plies(p)
        , pv(std::move(v))
        , detail(std::move(d))
        , bestMove(std::move(bm))
        , failure(f)
    {
    }
};
Q_DECLARE_METATYPE(TsumeEvaluation)

#endif
