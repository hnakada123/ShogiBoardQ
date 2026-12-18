#ifndef MATEQUERYLOOP_H
#define MATEQUERYLOOP_H

/// @file matequeryloop.h
/// @brief 引き出し型の詰み問い合わせ型（MateQuery / MateQuerySource）

#include <QString>
#include <optional>

#include "mateoracle.h"

/// 詰みの問い合わせ1回
struct MateQuery {
    QString sfen;               ///< 攻方手番の局面
    int limitMs = 0;            ///< go mate の制限時間
    bool strictInfinite = false;  ///< true なら go mate infinite + deadlineMs で自然終了のみ確定
    bool resetHashBefore = false; ///< true なら送信前に usinewgame を送る
    int maxPlies = 0;             ///< 内蔵探索ドライバ用の手数上限（0 = 無制限）
};

/**
 * @brief 引き出し型の問い合わせ元（Qt のイベントループを知らない）
 *
 * nextQuery() で次の問い合わせを返し、submit() で答えを受け取る。isDone() になるまで繰り返す。
 * nextQuery() が空を返して isDone() でなければ、イベントループに戻ってから呼び直す（長い計算を分けるため）。
 */
class MateQuerySource
{
public:
    virtual ~MateQuerySource() = default;
    virtual std::optional<MateQuery> nextQuery() = 0;
    /// 答えと、その問い合わせにかかった時間（総予算の計算に使う）
    virtual void submit(const MateAnswer& answer, qint64 elapsedMs) = 0;
    virtual bool isDone() const = 0;
    /// 問い合わせ元を中断して終了状態へ遷移させる（既定は何もしない）
    virtual void abort() {}
};

#endif // MATEQUERYLOOP_H
