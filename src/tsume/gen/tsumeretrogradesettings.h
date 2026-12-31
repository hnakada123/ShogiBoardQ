#ifndef TSUMERETROGRADESETTINGS_H
#define TSUMERETROGRADESETTINGS_H

/// @file tsumeretrogradesettings.h
/// @brief 逆算・盤面編集による長手数詰将棋生成の設定・進捗の値型

#include "tsumegeneratorlimits.h"

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>

/// 逆算生成の条件（GUI・CLI・チェックポイント・ヘッダ生成で共有）
struct TsumeRetrogradeSettings {
    QString enginePath;
    QString engineName;
    int targetMoves = TsumeGeneratorLimits::kDefaultRetroTargetMoves;          ///< 目標手数（奇数、1..301）
    int maxPositionsToFind = TsumeGeneratorLimits::kDefaultRetroMaxPositions;  ///< 発見上限（0 = 無制限）
    int beamWidth = TsumeGeneratorLimits::kDefaultBeamWidth;                   ///< 各手数層に保持する最大ノード数
    int branchFactor = TsumeGeneratorLimits::kDefaultBranchFactor;             ///< 1展開あたりに生成する逆算/編集候補数
    int maxAttackPieces = TsumeGeneratorLimits::kDefaultRetroAttackPieces;     ///< 攻め駒上限（盤上+持駒、玉除く）
    int maxDefendPieces = TsumeGeneratorLimits::kDefaultRetroDefendPieces;     ///< 玉以外の玉方盤上駒上限
    int maxTotalBoardPieces = TsumeGeneratorLimits::kDefaultTotalBoardPieces;  ///< 盤上総駒数上限（玉含む）
    int stepTimeoutMs = TsumeGeneratorLimits::kDefaultStepTimeoutMs;           ///< 成長フェーズの1問い合わせ上限(ms)
    int verifyQueryTimeoutMs = TsumeGeneratorLimits::kDefaultVerifyQueryTimeoutMs; ///< 厳密検証・トリミングの1問い合わせ上限(ms)
    qint64 verifyBudgetMs = static_cast<qint64>(TsumeGeneratorLimits::kDefaultVerifyBudgetSec) * 1000LL; ///< 1候補の厳密検証・トリミング総予算(ms)
    int engineHashMb = 0;                     ///< USI_Hash の上書き(MiB、0 は登録設定のまま)
    int engineThreads = 0;                    ///< Threads の指定(0 は1スレッド)
    bool addRemainingToDefenderHand = true;   ///< 未使用駒をすべて玉方持駒へ入れる
    bool allowFinalMoveAlternatives = false;  ///< 既定 false: 最終手余詰も禁止（完全一意）
    bool requireNoSurplus = true;             ///< 既定 true: 駒余りを完全禁止
    bool strictMinLength = true;              ///< 既定 true: 厳密検証では go mate infinite 自然終了のみ確定
    bool excludeSimilar = true;               ///< 既定 true: 採択済み・除外済みと類似手順の候補を厳密証明前に除外
    bool preferZeroLoss = false;              ///< 既定 false: ゼロロス逆算・高駒効率を優先する疎育成モード
    bool enableWellTemperedCv = true;         ///< 既定 true: Well-Tempered CV メタダイナミクスで探索を多様化
    bool enablePortfolioEconomics = true;     ///< 既定 true: 共分散ポートフォリオ＋リアルオプション＋空間ピグー混雑課金
    bool enableImmuneFilter = true;           ///< 既定 true: 獲得免疫（余詰エピトープ抗体共有）による事前余詰遮断
    QStringList seedSfens;                    ///< 初期種局面（"SFEN" または "SFEN moves ..."。空なら0手詰み局面を自動生成）
    QStringList donorLines;                   ///< De Bruijn エクソン辞書用ドナー作品（"SFEN moves ..."）
    QStringList excludeLines;                 ///< 既出の除外対象（"SFEN" または "SFEN moves ..."）
    QString checkpointPath;                   ///< 途中保存ファイルパス（空なら保存しない）
    bool resumeFromCheckpoint = false;        ///< checkpointPath から再開するか
    int checkpointIntervalSec = 30;           ///< 定期保存間隔（秒）
    std::uint64_t rngSeed = 0;                ///< 乱数シード（0 なら自動シード）

    /// 厳密検証の1問い合わせ上限を別に決めないときの値（成長フェーズの上限の3倍。既定の組み合わせも同じ比）
    static int verifyQueryTimeoutFor(int stepTimeoutMs) { return qBound(5000, stepTimeoutMs * 3, 60000); }

    TsumeRetrogradeSettings normalized() const
    {
        using Limits = TsumeGeneratorLimits;
        TsumeRetrogradeSettings out = *this;
        out.targetMoves = Limits::oddTargetMoves(targetMoves);
        out.maxPositionsToFind = qBound(0, maxPositionsToFind, Limits::kMaxPositions);
        out.beamWidth = qBound(Limits::kMinBeamWidth, beamWidth, Limits::kMaxBeamWidth);
        out.branchFactor = qBound(Limits::kMinBranchFactor, branchFactor, Limits::kMaxBranchFactor);
        out.maxAttackPieces = qBound(Limits::kMinAttackPieces, maxAttackPieces, Limits::kMaxRetroAttackPieces);
        out.maxDefendPieces = qBound(0, maxDefendPieces, Limits::kMaxRetroDefendPieces);
        out.maxTotalBoardPieces = qBound(Limits::kMinTotalBoardPieces, maxTotalBoardPieces, Limits::kMaxTotalBoardPieces);
        out.stepTimeoutMs = qBound(Limits::kMinStepTimeoutMs, stepTimeoutMs, Limits::kMaxStepTimeoutMs);
        out.verifyQueryTimeoutMs =
            qBound(Limits::kMinVerifyQueryTimeoutMs, verifyQueryTimeoutMs, Limits::kMaxVerifyQueryTimeoutMs);
        out.verifyBudgetMs = qBound<qint64>(static_cast<qint64>(Limits::kMinVerifyBudgetSec) * 1000LL, verifyBudgetMs,
                                            static_cast<qint64>(Limits::kMaxVerifyBudgetSec) * 1000LL);
        out.engineHashMb = qBound(0, engineHashMb, Limits::kMaxEngineHashMb);
        out.engineThreads = qBound(0, engineThreads, Limits::kMaxEngineThreads);
        out.checkpointIntervalSec =
            qBound(Limits::kMinCheckpointIntervalSec, checkpointIntervalSec, Limits::kMaxCheckpointIntervalSec);
        return out;
    }
};

/// 逆算生成の進行状況スナップショット
struct TsumeRetrogradeProgress {
    enum class Phase {
        Loading,
        Growing,
        Repairing,
        CheckingFirst,
        Certifying,
    };

    static QString phaseName(Phase phase)
    {
        switch (phase) {
        case Phase::Loading: return QStringLiteral("loading");
        case Phase::Growing: return QStringLiteral("growing");
        case Phase::Repairing: return QStringLiteral("repairing");
        case Phase::CheckingFirst: return QStringLiteral("checking_first");
        case Phase::Certifying: return QStringLiteral("certifying");
        }
        return QStringLiteral("growing");
    }

    Phase phase = Phase::Growing;
    int maxPliesReached = 0;     ///< これまでに到達した最大手数
    int frontierNodes = 0;       ///< ビーム上の保持ノード総数
    int repairQueueSize = 0;     ///< 余詰リペア待ち数
    int pendingCertifySize = 0;  ///< 厳密証明待ち候補数
    qint64 generatedCandidates = 0;
    qint64 engineQueries = 0;
    int found = 0;
    int certifiedRejected = 0;
    int certifiedInconclusive = 0;
    int repairSucceeded = 0;
    int learnedMutations = 0;
    int frequentRepairs = 0;
    int engineRestarts = 0;
    int immuneSkipped = 0;
    int immuneEpitopes = 0;
    QString certifierStage;      ///< 厳密証明中の段階名
    int certifierQueries = 0;
    int trimIndex = 0;
    int trimTotal = 0;
    qint64 elapsedMs = 0;
};

#endif // TSUMERETROGRADESETTINGS_H
