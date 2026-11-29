#ifndef TSUMECANDIDATEJOB_H
#define TSUMECANDIDATEJOB_H

/// @file tsumecandidatejob.h
/// @brief 詰将棋の候補局面1つ分の処理（TsumeCertificationPipeline のランダム生成向けポリシーラッパー）

#include "matequeryloop.h"
#include "tsumecertificationpipeline.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

/**
 * @brief 候補局面1つを、採択か棄却まで進める（引き出し型。Qt のイベントループを知らない）
 *
 * 実体の 4 段階ステートマシン・1 枚除去・ローカル選別は TsumeCertificationPipeline へ委譲する。
 */
class TsumeCandidateJob : public MateQuerySource
{
public:
    struct Settings {
        int targetMoves = 3;                     ///< 目標手数
        int timeoutMs = 5000;                    ///< 1回の詰み探索と、1局面の検査全体の時間
        bool allowFinalMoveAlternatives = true;  ///< 主手順の最終手の複数解を許容する
    };

    enum class Stage {
        CheckLength,     ///< 候補局面の詰みの手数を確かめる
        Verify,          ///< 候補局面の唯一解を検査する
        Trim,            ///< 駒を1枚除いた局面の詰みを確かめる
        VerifyTrimmed,   ///< 駒を1枚除いた局面の唯一解を検査する
        Accepted,
        Rejected,
    };

    struct Outcome {
        QString sfen;
        QStringList pv;
    };

    TsumeCandidateJob(const QString& sfen, const Settings& settings);
    ~TsumeCandidateJob() override;

    std::optional<MateQuery> nextQuery() override;
    void submit(const MateAnswer& answer, qint64 elapsedMs) override;
    bool isDone() const override { return m_pipeline->isDone(); }

    /// 打ち切る（棄却する）
    void abort();

    Stage stage() const;
    /// 採択した局面と手順（Accepted のときだけ値がある）
    const std::optional<Outcome>& outcome() const { return m_outcome; }
    /// 手数の確認を通った（検査・除去に進んだ）
    bool passedLengthCheck() const { return m_pipeline->passedLengthCheck(); }
    /// 検査・除去で棄却した局面の数と、そのうち判定できずに棄却した数
    int rejectedCount() const { return m_pipeline->rejectedCount(); }
    int inconclusiveCount() const { return m_pipeline->inconclusiveCount(); }
    /// 試している除去（1始まり）と除去の候補の数（Trim・VerifyTrimmed のとき）
    int trimCandidate() const { return m_pipeline->trimIndex() + 1; }
    int trimCandidateCount() const { return m_pipeline->trimTotal(); }
    /// 検査中なら、その検査で送った問い合わせの数
    int verificationQueries() const { return m_pipeline->verificationQueries(); }

    /// 正規化済みの先手攻方 SFEN から、玉以外の盤上駒・攻方持駒を1枚ずつ玉方持駒へ移した局面
    static QStringList onePieceRemovedPositions(const QString& sfen);

private:
    void syncOutcome();

    std::unique_ptr<TsumeCertificationPipeline> m_pipeline;
    std::optional<Outcome> m_outcome;
};

#endif // TSUMECANDIDATEJOB_H
