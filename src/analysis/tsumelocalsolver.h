#ifndef TSUMELOCALSOLVER_H
#define TSUMELOCALSOLVER_H

/// @file tsumelocalsolver.h
/// @brief 再利用可能な内蔵詰み探索（shogi::TsumeSearch）による候補選別・PV 抽出・余詰検出の共通エンジン

#include "mateoracle.h"
#include "tsumelocalscreen.h"
#include "tsumeshogicandidatescreener.h"

#include <position.h>
#include <tsume.h>

#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>
#include <random>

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
    TsumeLocalSolver();
    ~TsumeLocalSolver();
    TsumeLocalSolver(const TsumeLocalSolver&) = delete;
    TsumeLocalSolver& operator=(const TsumeLocalSolver&) = delete;

    /// ランダム生成・不要駒除去用の事前選別（目標手数ちょうどで詰み、初手余詰が無いか）
    TsumeshogiCandidateScreener::Verdict screenForTarget(
        const QString& sfen, int targetMoves, const TsumeshogiCandidateScreener::Limits& limits,
        const std::atomic_bool& stop, int threads = 1);

    /// 逆算成長フェーズ用の事前選別（確定不詰・早詰・泥沼を弾き、短〜中手数は PV まで直接抽出）
    TsumeLocalScreen::Outcome screenForRetrograde(
        const QString& sfen, int targetMoves, int minDesiredPlies, int maxPliesReached,
        bool fromRepair, int stepTimeoutMs, std::mt19937_64& rng,
        const std::atomic_bool& stop, MateAnswer* solvedOut);

    /// 別初手余詰の超短時間検出（検出できたらその初手 USI を返す）
    QString quickCookCheck(const QString& sfen, const QString& mainMove, int plies,
                           int perMoveBudgetMs, const std::atomic_bool& stop);

    /// 主手順の各攻方手番での明白な余詰検出
    TsumeLocalScreen::MainLineCook quickMainLineCookCheck(
        const QString& sfen, const QStringList& pv, int perMoveBudgetMs,
        const std::atomic_bool& stop);

    /// すでに初回詰みが見つかった局面から plies 手分の PV を抽出する
    QStringList extractPv(const shogi::Position& start, shogi::Color attacker, int plies,
                          shogi::Move firstMove, int stepBudgetMs, const std::atomic_bool& stop,
                          int threads = 1);

private:
    TsumeProofNumberSearch& proofSearch();

    shogi::TsumeSearch m_search;
    std::unique_ptr<TsumeProofNumberSearch> m_proofSearch;
};

#endif // TSUMELOCALSOLVER_H
