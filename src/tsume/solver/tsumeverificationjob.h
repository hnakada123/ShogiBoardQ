#ifndef TSUMEVERIFICATIONJOB_H
#define TSUMEVERIFICATIONJOB_H

/// @file tsumeverificationjob.h
/// @brief 1局面の唯一解の検査を、総予算つきの詰みの問い合わせとして進める

#include "matequeryloop.h"
#include "tsumematecache.h"
#include "tsumeshogiverifier.h"

/**
 * @brief TsumeshogiVerifier の問い合わせを、総予算と1回の上限で区切って出す（引き出し型）
 *
 * 1回の問い合わせは kQueryMaxMs まで（難しい1問で総予算を使い切らず、ほかの攻手の余詰も調べる）。
 * 答えにかかった時間の合計が総予算を超えたら検査を打ち切り、結果は Unknown になる。
 * 詰将棋生成（TsumeCertificationPipeline）と CLI の余詰検査（TsumeVerificationRunner）が同じ手順で使う。
 * 上限で答えの出なかった問い合わせがあれば、生成は候補を捨てて次へ進み（OnTimeout::GiveUp）、1局面だけを調べる
 * CLI は、総予算が残っている間、上限を延ばして答えの出ていない所だけを調べ直す（OnTimeout::RetryLonger）。
 */
class TsumeVerificationJob : public MateQuerySource
{
public:
    /// 1回の問い合わせの既定上限
    static constexpr int kQueryMaxMs = 1000;
    /// 調べ直すたびに1回の上限を延ばす倍率
    static constexpr int kRetryFactor = 4;

    /// 1回の上限までに答えの出ない問い合わせが残ったときの進め方
    enum class OnTimeout {
        GiveUp,        ///< 総予算が残っていても Unknown で終える
        RetryLonger,   ///< 総予算が残っていれば、1回の上限を延ばして調べ直す
    };

    TsumeVerificationJob(const QString& sfen, int targetMoves, const TsumeshogiVerifier::Options& options,
                         qint64 budgetMs, int queryMaxMs = kQueryMaxMs, OnTimeout onTimeout = OnTimeout::GiveUp);

    std::optional<MateQuery> nextQuery() override;
    void submit(const MateAnswer& answer, qint64 elapsedMs) override;
    bool isDone() const override;

    /// 打ち切る（結果は Unknown）
    void abort() override;
    const TsumeshogiVerifier::Result& result() const { return m_verifier.result(); }
    TsumeshogiVerifier& verifier() { return m_verifier; }
    const TsumeshogiVerifier& verifier() const { return m_verifier; }
    QString sfen() const { return m_sfen; }
    int queries() const { return m_queries; }
    qint64 spentMs() const { return m_spentMs; }

private:
    void startPass();
    /// 答えの出なかった問い合わせのために終わった検査を、上限を延ばして始め直す。始め直したら true
    bool retryWithLongerLimit();

    TsumeMateCache m_answers;   ///< 出そろった答え（調べ直すときに問い合わせ直さない。RetryLonger だけ）
    TsumeshogiVerifier m_verifier;
    QString m_sfen;
    int m_targetMoves = 0;
    TsumeshogiVerifier::Options m_options;
    qint64 m_budgetMs = 0;
    int m_queryMaxMs = kQueryMaxMs;
    OnTimeout m_onTimeout = OnTimeout::GiveUp;
    bool m_hasUnanswered = false;   ///< 今の回に、答えの出なかった問い合わせがある
    bool m_aborted = false;
    qint64 m_spentMs = 0;
    int m_queries = 0;
};

#endif // TSUMEVERIFICATIONJOB_H
