#ifndef TSUMELOCALSOLVER_H
#define TSUMELOCALSOLVER_H

/// @file tsumelocalsolver.h
/// @brief 再利用可能な内蔵詰み探索（shogi::TsumeSearch）による候補選別・PV 抽出・余詰検出の共通エンジン

#include "mateoracle.h"
#include "threadtypes.h"

#include <position.h>
#include <tsume.h>

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>
#include <random>

class MateQuerySource;
class TsumeProofNumberSearch;

/**
 * @brief 内蔵 shogi::TsumeSearch インスタンスを保持・再利用して詰将棋候補を高速選別するソルバ
 *
 * 1 バッチ・1 生成セッション内で shogi::TsumeSearch（置換表・探索状態）を再利用し、
 * 候補ごとのメモリ確保・破棄をなくす。全メソッドが中断フラグ stop を受け取り、
 * kNeverStop のような静的ダミーフラグに依存しない。
 */
class TsumeLocalSolver
{
public:
    /// ランダム生成・不要駒除去用の事前選別結果
    enum class ScreenVerdict {
        Candidate,          ///< 目標手数ちょうどの詰みがあり、探索範囲で詰む初手は1つ
        NotMateInTarget,    ///< 目標手数以内に詰みがない、または目標より短く詰む
        MultipleFirstMoves, ///< 探索範囲で詰む初手が2つ以上（余詰）
        Unknown             ///< 時間切れ・中断・不正な局面（候補として扱う）
    };

    /// 事前選別の時間・深さ制限
    struct ScreenLimits {
        int timeLimitMs = 20;            ///< 1局面の詰み存在探索の時間上限(ms)
        int alternativeTimeLimitMs = 10; ///< 各初手の別詰探索の時間上限(ms)
        int alternativeExtraPlies = 0;   ///< 別詰を探す深さの上乗せ（目標手数 + この値まで）
    };

    /// バッチ選別の結果
    struct ScreenBatch {
        QStringList candidates;     ///< 候補局面（Unknown を含む）
        int generated = 0;          ///< 生成した局面数（候補以外を含む）
        int multipleFirstMoves = 0; ///< 複数初手で除外した局面数
        int unknown = 0;            ///< 時間切れで候補として通した局面数
    };

    /// 逆算成長フェーズ用の事前ふるい分け結果
    enum class RetrogradeOutcome {
        Reject,         ///< 使わない
        Solved,         ///< 内蔵探索で詰み手順まで求めた
        DeferToEngine,  ///< 外部エンジンに判定させる
    };

    /// 主手順の上で見つけた余詰
    struct MainLineCook {
        int ply = -1;       ///< 余詰のある攻方の手番（0 が初手）。無ければ -1
        QString mainMove;   ///< その手番の主手順の手
        QString cookMove;   ///< 余詰の手（無ければ空）
    };

    TsumeLocalSolver();
    ~TsumeLocalSolver();
    TsumeLocalSolver(const TsumeLocalSolver&) = delete;
    TsumeLocalSolver& operator=(const TsumeLocalSolver&) = delete;

    /// 単発の事前選別（内部で TsumeThreadBudget(2) + TsumeLocalSolver を構築）
    static ScreenVerdict screenOnce(const QString& sfen, int targetMoves, const ScreenLimits& limits,
                                    const std::atomic_bool& stop);

    /// nextSfen() から候補局面を逐次取得し、単一の TsumeLocalSolver を再利用してバッチ選別する
    static ScreenBatch screenBatch(const std::function<QString()>& nextSfen, int targetMoves,
                                   int count, int maxGenerated, const ScreenLimits& limits,
                                   const CancelFlag& cancelFlag);

    /// ランダム生成・不要駒除去用の事前選別（目標手数ちょうどで詰み、初手余詰が無いか）
    ScreenVerdict screenForTarget(
        const QString& sfen, int targetMoves, const ScreenLimits& limits,
        const std::atomic_bool& stop, int threads = 1);

    /// 逆算成長フェーズ用の事前選別（確定不詰・早詰・泥沼を弾き、短〜中手数は PV まで直接抽出）
    RetrogradeOutcome screenForRetrograde(
        const QString& sfen, int targetMoves, int minDesiredPlies, int maxPliesReached,
        bool fromRepair, int stepTimeoutMs, std::mt19937_64& rng,
        const std::atomic_bool& stop, MateAnswer* solvedOut);

    /// 別初手余詰の超短時間検出（検出できたらその初手 USI を返す）
    QString quickCookCheck(const QString& sfen, const QString& mainMove, int plies,
                           int perMoveBudgetMs, const std::atomic_bool& stop);

    /// 主手順の各攻方手番での明白な余詰検出
    MainLineCook quickMainLineCookCheck(
        const QString& sfen, const QStringList& pv, int perMoveBudgetMs,
        const std::atomic_bool& stop);

    /// すでに初回詰みが見つかった局面から plies 手分の PV を抽出する
    QStringList extractPv(const shogi::Position& start, shogi::Color attacker, int plies,
                          shogi::Move firstMove, int stepBudgetMs, const std::atomic_bool& stop,
                          int threads = 1);

    /// 内蔵 df-pn（フルサイズ証明表）を用いて TsumeCertificationPipeline / TsumeVerificationJob を同期駆動する
    void driveCertifier(MateQuerySource& source, int perQueryTimeoutMs, const std::atomic_bool& stop);

private:
    TsumeProofNumberSearch& proofSearch();
    TsumeProofNumberSearch& certProofSearch();

    shogi::TsumeSearch m_search;
    std::unique_ptr<TsumeProofNumberSearch> m_proofSearch;
    std::unique_ptr<TsumeProofNumberSearch> m_certProofSearch;
};

#endif // TSUMELOCALSOLVER_H
