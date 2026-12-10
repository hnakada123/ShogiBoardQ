#ifndef TSUMERETROGRADECHECKPOINTMANAGER_H
#define TSUMERETROGRADECHECKPOINTMANAGER_H

/// @file tsumeretrogradecheckpointmanager.h
/// @brief 逆算生成のチェックポイント JSON 組立・復元・定期/非同期保存のコーディネータ

#include "tsumecertificationpipeline.h"
#include "tsumeretrogradebeam.h"
#include "tsumeretrogradesettings.h"

#include <QFutureWatcher>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <memory>
#include <optional>

class TsumeRetrogradeQueryCache;

/**
 * @brief 逆算生成のチェックポイント永続化コーディネータ
 *
 * 状態スナップショットからチェックポイント JSON を組み立て、定期タイマー・
 * 非同期保存（QtConcurrent）・同期保存・世代管理・ファイル復元を受け持つ。
 */
class TsumeRetrogradeCheckpointManager : public QObject
{
    Q_OBJECT

public:
    struct Snapshot {
        const TsumeRetrogradeSettings* settings = nullptr;
        const TsumeRetrogradeBeam* beam = nullptr;
        const TsumeRetrogradeQueryCache* cache = nullptr;
        const TsumeCertificationPipeline* activeCertifier = nullptr;
        bool activeCertifierAllowTrim = true;
        qint64 elapsedMs = 0;
        std::optional<TsumeRetrogradeBeam::EvalItem> inFlight;
    };

    struct RestoredCertifier {
        std::unique_ptr<TsumeCertificationPipeline> certifier;
        bool allowTrim = true;
    };

    explicit TsumeRetrogradeCheckpointManager(QObject* parent = nullptr);
    ~TsumeRetrogradeCheckpointManager() override;

    /// スナップショットからチェックポイント JSON を構築する
    static QJsonObject buildJson(const Snapshot& snapshot);

    /// チェックポイントを読み込み、ビーム・キャッシュ・保留中厳密証明を復元する
    static bool loadInto(const QString& path, const TsumeRetrogradeSettings& settings,
                         TsumeRetrogradeBeam& beam, TsumeRetrogradeQueryCache& cache,
                         const TsumeCertificationPipeline::Policy& certPolicy,
                         RestoredCertifier& outCertifier, QString* errorMessage = nullptr);

    /// 保存先と定期保存間隔を設定する（空パスなら定期保存無効）
    void configure(const QString& path, int intervalSec);
    /// 定期保存タイマーを開始・停止する
    void startPeriodic();
    void stopPeriodic();
    /// セッション世代を更新して進行中の非同期保存完了通知を無効化する
    void invalidate();

    /// 非同期にチェックポイントを保存する（既に保存中または保存先未設定なら無視）
    void saveAsync(const QJsonObject& snapshot);
    /// 進行中の非同期保存の完了を待ってから同期保存する
    bool saveNow(const QJsonObject& snapshot, QString* errorMessage = nullptr);
    /// 進行中の非同期保存の完了を待つ
    void waitForAsync();

signals:
    /// 定期保存タイマーが発火した（呼び出し側がスナップショットを作成して saveAsync を呼ぶ）
    void periodicSaveRequested();
    /// チェックポイントの保存が完了した
    void saved(const QString& path);

private slots:
    void onPeriodicTimer();
    void onAsyncFinished();

private:
    QString m_path;
    int m_intervalSec = 0;
    QTimer m_timer;
    QFutureWatcher<bool> m_watcher;
    QString m_asyncPath;
    std::uint64_t m_generation = 0;
    std::uint64_t m_asyncGeneration = 0;
};

#endif // TSUMERETROGRADECHECKPOINTMANAGER_H
