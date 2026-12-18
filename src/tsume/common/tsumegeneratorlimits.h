#ifndef TSUMEGENERATORLIMITS_H
#define TSUMEGENERATORLIMITS_H

/// @file tsumegeneratorlimits.h
/// @brief 詰将棋生成の条件範囲の単一正本（common 層に置き、analysis / services / dialogs / cli の全層から参照）

#include <QtGlobal>

/**
 * @brief 詰将棋生成（ランダム配置・逆算編集）の条件範囲と目標手数規則
 *
 * GUI の生成ダイアログ、TsumeshogiSettings、CLI の generate-tsume / grow-tsume / verify-tsume、
 * TsumeshogiGenerator / TsumeRetrogradeGenerator / TsumeshogiVerifier / TsumeCertificationPipeline の
 * すべてがこの構造体を単一正本（SSoT）として参照する。
 */
struct TsumeGeneratorLimits {
    // --- 共通・ランダム配置モード ---
    static constexpr int kMinTargetMoves = 1;
    static constexpr int kMaxTargetMoves = 301;
    static constexpr int kDefaultTargetMoves = 3;
    static constexpr int kMinAttackPieces = 1;
    static constexpr int kMaxAttackPieces = 10;
    static constexpr int kDefaultAttackPieces = 4;
    static constexpr int kMaxDefendPieces = 10;       ///< 下限は 0
    static constexpr int kDefaultDefendPieces = 1;
    static constexpr int kMinAttackRange = 1;
    static constexpr int kMaxAttackRange = 8;
    static constexpr int kDefaultAttackRange = 3;
    static constexpr int kMinTimeoutSec = 1;
    static constexpr int kMaxTimeoutSec = 300;
    static constexpr int kDefaultTimeoutSec = 5;
    static constexpr int kMaxPositions = 10000;       ///< 下限の 0 は無制限（GUI のみ）
    static constexpr int kDefaultMaxPositions = 10;

    // --- 逆算・編集モード ---
    static constexpr int kDefaultRetroTargetMoves = 101;
    static constexpr int kMaxRetroCliPositions = 1000;
    static constexpr int kDefaultRetroMaxPositions = 1;
    static constexpr int kMaxRetroAttackPieces = 38;
    static constexpr int kDefaultRetroAttackPieces = 20;
    static constexpr int kMaxRetroDefendPieces = 38;
    static constexpr int kDefaultRetroDefendPieces = 14;
    static constexpr int kMinTotalBoardPieces = 2;
    static constexpr int kMaxTotalBoardPieces = 39;
    static constexpr int kDefaultTotalBoardPieces = 30;
    static constexpr int kMinBeamWidth = 1;
    static constexpr int kMaxBeamWidth = 2000;
    static constexpr int kDefaultBeamWidth = 12;
    static constexpr int kMinBranchFactor = 4;
    static constexpr int kMaxBranchFactor = 200;
    static constexpr int kDefaultBranchFactor = 24;
    static constexpr int kMinStepTimeoutMs = 100;
    static constexpr int kMaxStepTimeoutMs = 600000;
    static constexpr int kDefaultStepTimeoutMs = 5000;
    static constexpr int kMinVerifyQueryTimeoutMs = 500;
    static constexpr int kMaxVerifyQueryTimeoutMs = 600000;
    static constexpr int kDefaultVerifyQueryTimeoutMs = 15000;
    static constexpr int kMinVerifyBudgetSec = 5;
    static constexpr int kMaxVerifyBudgetSec = 86400;
    static constexpr int kDefaultVerifyBudgetSec = 1800;
    static constexpr int kMaxEngineHashMb = 65536;
    static constexpr int kMaxEngineThreads = 256;
    static constexpr int kMinCheckpointIntervalSec = 5;
    static constexpr int kMaxCheckpointIntervalSec = 3600;

    // --- 手順接合（エクソン接合）モード ---
    static constexpr int kMinSplicePrefixPlies = 2;
    static constexpr int kMaxSplicePrefixPlies = 40;
    static constexpr int kMinSpliceIterations = 1;
    static constexpr int kMaxSpliceIterations = 20;
    static constexpr int kMinSpliceMaxPerSuffix = 1;
    static constexpr int kMaxSpliceMaxPerSuffix = 64;
    static constexpr int kMinSpliceEfficiencyX10 = 0;
    static constexpr int kMaxSpliceEfficiencyX10 = 100;
    static constexpr int kMinSpliceVerifyTimeoutMs = 100;
    static constexpr int kMaxSpliceVerifyTimeoutMs = kMaxTimeoutSec * 1000;

    // --- 余詰検証（verify-tsume） ---
    static constexpr int kMinVerifyTimeoutSec = 1;
    static constexpr int kMaxVerifyTimeoutSec = 120;
    static constexpr int kDefaultVerifyTimeoutSec = 15;

    // --- 長手数生成モード（逆算・手順接合の共通閾値） ---
    static constexpr int kLongPliesThreshold = 63;

    // --- 逆算・編集モードの種局面・除外のファイル（1つのファイルごと） ---
    static constexpr int kMaxInputLines = 200000;      ///< 局面の行の数（局面集と同じ）
    static constexpr qint64 kMaxInputMoves = 1000000;  ///< 手順の手の数の合計（類似作のキーは手の数に比例して増える）

    /// 目標手数として使えるか（範囲内の奇数。詰将棋は攻方の手で終わる）
    static constexpr bool isTargetMoves(int moves)
    {
        return moves >= kMinTargetMoves && moves <= kMaxTargetMoves && moves % 2 != 0;
    }

    /// 範囲に収めた奇数の目標手数（偶数は 1 つ小さい奇数。以前の版が偶数を保存した設定など）
    static constexpr int oddTargetMoves(int moves)
    {
        const int bounded = qBound(kMinTargetMoves, moves, kMaxTargetMoves);
        return bounded % 2 != 0 ? bounded : qMax(kMinTargetMoves, bounded - 1);
    }
};

#endif // TSUMEGENERATORLIMITS_H
