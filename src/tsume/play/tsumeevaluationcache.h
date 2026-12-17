#ifndef TSUMEEVALUATIONCACHE_H
#define TSUMEEVALUATIONCACHE_H

/// @file tsumeevaluationcache.h
/// @brief 詰将棋の解析結果キャッシュ（tsume_cache.sqlite + メモリ LRU + 同梱監査済みコレクション）

#include "tsumeevaluation.h"

#include <QByteArray>
#include <QCache>
#include <QHash>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QTimer>

#include <optional>

namespace TsumeCollection { struct Result; }

/**
 * @brief 再生成可能な詰み判定結果キャッシュ（tsume_cache.sqlite）とメモリ LRU の管理クラス
 *
 * - SELECT ごとの同期 UPDATE を廃止し、アクセス時刻更新をメモリに蓄積してバッチトランザクションで反映
 * - pruneCache() の二重実行を廃止し、初回および一定書き込み間隔でのみ 1 トランザクション内で整理
 * - 同梱監査記録と内容ハッシュが一致する問題集の高速参照と再判定バイパス管理を提供
 */
class TsumeEvaluationCache : public QObject
{
    Q_OBJECT

public:
    explicit TsumeEvaluationCache(const QString& cacheDirectory = {}, QObject* parent = nullptr);
    ~TsumeEvaluationCache() override;

    bool open();
    bool isOpen() const { return m_db.isOpen(); }

    std::optional<TsumeEvaluation> cached(const QString& id, const QString& engine);
    /// 合法手順を一度確認したキャッシュを再利用。手順必須時は手数だけの記録を返さない。
    std::optional<TsumeEvaluation> validatedCached(const QString& id, const QString& engine, bool requireLine);
    /// 複数局面のキャッシュを 1 クエリ（チャンク単位 IN 句）で一括取得・検証する
    QHash<QString, TsumeEvaluation> validatedCachedBatch(const QStringList& ids, const QString& engine,
                                                         bool requireLine);
    /// 同梱監査と内容が一致する問題集だけを登録する
    void setVerifiedCollection(const QByteArray& contents, const TsumeCollection::Result& parsed);
    void cache(const QString& id, const QString& engine, const TsumeEvaluation& result);
    void removeCached(const QString& id, const QString& engine);
    /// 複数局面のキャッシュを単一トランザクションで一括削除する
    void removeCachedBatch(const QStringList& ids, const QString& engine);
    /// 遅延バッチ更新中のアクセス時刻を即時 DB へ反映する
    void flushPendingTouches();

private slots:
    void onFlushTimer();

private:
    static QString compositeKey(const QString& id, const QString& engine);
    void recordTouch(const QString& id, const QString& engine, qint64 timestampMs);
    void pruneCache();

    QSqlDatabase m_db;
    QString m_cacheDirectory;
    QCache<QString, TsumeEvaluation> m_validated{1000};
    QHash<QString, TsumeEvaluation> m_certified;
    QSet<QString> m_bypassCertified;
    QHash<QPair<QString, QString>, qint64> m_pendingTouches;
    QTimer m_flushTimer;
    int m_writesSincePrune = 0;
};

#endif // TSUMEEVALUATIONCACHE_H
