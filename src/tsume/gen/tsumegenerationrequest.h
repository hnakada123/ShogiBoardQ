#ifndef TSUMEGENERATIONREQUEST_H
#define TSUMEGENERATIONREQUEST_H

/// @file tsumegenerationrequest.h
/// @brief 3 つの詰将棋生成方式（ランダム・逆算編集・手順接合）の統一リクエスト・進捗・発見結果型

#include "tsumeretrogradesettings.h"
#include "tsumeshogigenerator.h"
#include "tsumesplicerunner.h"

#include <QMetaType>
#include <QString>
#include <QStringList>

#include <variant>

/// 詰将棋生成方式の種別
enum class TsumeGenerationMode {
    Random = 0,
    Retrograde = 1,
    Splice = 2,
};

/**
 * @brief 3 生成方式に共通する基本設定＋方式別パラメータの統一リクエスト型
 */
struct TsumeGenerationRequest {
    struct CommonSettings {
        int targetMoves = 3;
        int maxPositions = 10;
        bool allowFinalMoveAlternatives = true;
    };

    using ModeParams = std::variant<
        TsumeshogiGenerator::Settings,
        TsumeRetrogradeSettings,
        TsumeSpliceRunner::Config>;

    CommonSettings common;
    ModeParams params = TsumeshogiGenerator::Settings{};

    TsumeGenerationMode mode() const
    {
        if (std::holds_alternative<TsumeRetrogradeSettings>(params)) return TsumeGenerationMode::Retrograde;
        if (std::holds_alternative<TsumeSpliceRunner::Config>(params)) return TsumeGenerationMode::Splice;
        return TsumeGenerationMode::Random;
    }

    static TsumeGenerationRequest fromRandom(const TsumeshogiGenerator::Settings& settings)
    {
        return TsumeGenerationRequest{
            CommonSettings{settings.targetMoves, settings.maxPositionsToFind, settings.allowFinalMoveAlternatives},
            settings,
        };
    }

    static TsumeGenerationRequest fromRetrograde(const TsumeRetrogradeSettings& settings)
    {
        return TsumeGenerationRequest{
            CommonSettings{settings.targetMoves, settings.maxPositionsToFind, settings.allowFinalMoveAlternatives},
            settings,
        };
    }

    static TsumeGenerationRequest fromSplice(const TsumeSpliceRunner::Config& config)
    {
        return TsumeGenerationRequest{
            CommonSettings{config.targetMoves, config.maxPositions, config.allowFinalMoveAlternatives},
            config,
        };
    }
};

/**
 * @brief 採択された 1 局面の統一通知ペイロード
 */
struct TsumeGenerationFound {
    QString sfen;
    QStringList pv;
    int removedPieces = 0;
    int verifyQueries = 0;
};

/**
 * @brief ランダム生成の進捗スナップショット
 */
struct TsumeRandomProgress {
    enum class Phase {
        Searching,
        Trimming,
        Verifying,
    };

    Phase phase = Phase::Searching;
    int tried = 0;
    int found = 0;
    qint64 elapsedMs = 0;
    int trimCandidate = 0;
    int trimTotal = 0;
    int verificationQueries = 0;
    int rejected = 0;
    int inconclusive = 0;
};

/**
 * @brief 3 生成方式を統一表現する進捗ペイロード
 */
struct TsumeGenerationProgress {
    using Payload = std::variant<
        TsumeRandomProgress,
        TsumeRetrogradeProgress,
        TsumeSpliceRunner::Stats>;

    TsumeGenerationMode mode = TsumeGenerationMode::Random;
    Payload payload = TsumeRandomProgress{};
    QString checkpointSavedPath; ///< チェックポイント保存完了時のみ設定
};

Q_DECLARE_METATYPE(TsumeGenerationFound)
Q_DECLARE_METATYPE(TsumeGenerationProgress)

#endif // TSUMEGENERATIONREQUEST_H
