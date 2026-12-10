#ifndef P2PEVIDENCESERVICE_H
#define P2PEVIDENCESERVICE_H

/// @file p2pevidenceservice.h
/// @brief P2P対局の証跡ファイルの検証キャッシュ・非同期一括検証・安全な書き出し

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <optional>

#include "asynctaskrunner.h"
#include "p2pevidenceverifier.h"
#include "p2precordstore.h"

/**
 * @brief P2P対局の証跡ファイルに対する I/O・検証キャッシュサービス
 *
 * P2pHistoryPanel からファイル読み込み・署名/棋譜検証・キャッシュ管理・原子的な書き出しを分離する。
 */
class P2pEvidenceService : public QObject
{
    Q_OBJECT
public:
    /// 証跡を検証した結果（キャッシュから参照する値）
    struct CachedVerification {
        bool known = false;                          ///< 検証済みか（false なら未検証または検証中）
        std::optional<P2p::EvidenceReport> report;   ///< 読めなければ nullopt
    };

    explicit P2pEvidenceService(QObject* parent = nullptr);
    ~P2pEvidenceService() override;

    /// 単一の証跡ファイルを読み込み検証する（読めなければ nullopt）
    static std::optional<P2p::EvidenceReport> verifyFile(const QString& path);

    /// 証跡ファイルを一時ファイル経由で安全に書き出す（同一ファイル指定は何もせず true）
    static bool exportFile(const QString& sourcePath, const QString& targetPath);

    /// 履歴エントリ一覧に合わせてキャッシュを同期し、未検証または変更されたファイルだけを非同期検証する
    void syncAndVerify(const QList<P2pRecordStore::Entry>& entries);

    /// 進行中の非同期検証を取り消す
    void cancel();

    /// 指定パスの検証キャッシュを参照する
    CachedVerification cached(const QString& evidencePath) const;

signals:
    /// 非同期検証のバッチが完了しキャッシュが更新された
    void verificationUpdated();

private slots:
    void onBatchFinished();

private:
    struct VerifiedFile {
        qint64 size = -1;
        QDateTime modified;
        std::optional<P2p::EvidenceReport> report;
    };

    struct VerifyBatchItem {
        QString path;
        VerifiedFile verified;
    };

    QHash<QString, VerifiedFile> m_verified;
    AsyncTaskRunner<QList<VerifyBatchItem>> m_verifyRunner;
};

#endif // P2PEVIDENCESERVICE_H
