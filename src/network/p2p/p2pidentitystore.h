#ifndef P2PIDENTITYSTORE_H
#define P2PIDENTITYSTORE_H

/// @file p2pidentitystore.h
/// @brief プレイヤー鍵の生成・保管・読み込み・作り直し（OS の鍵の保管庫か、暗号化したファイル。実装仕様 5.2節）

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>
#include <optional>
#include <variant>

#include "asynctaskrunner.h"
#include "p2pidentitycodec.h"
#include "p2psignature.h"

#ifdef SBQ_HAVE_QTKEYCHAIN
namespace QKeychain { class Job; }
#endif

/**
 * @brief プレイヤー鍵の保管
 *
 * 保管の方法は次の3つ（実装仕様 5.2節）。どれを使っているかと公開鍵は、`identity/info` に書く
 * （秘密は書かない）。鍵は「P2P対局」を使う間だけ読み込み、使い終えたら lock() で消す。
 *
 * - Keychain: OS の鍵の保管庫（QtKeychain。サービス名はアプリ名 AppIdentity::kApplicationName で、保存先ごとに
 *   別の項目 keychainItemKey）。
 *   使えなければ失敗を返し、暗号化しない保存へ黙って切り替えない（setInsecureFallback は使わない）。
 * - Passphrase: パスフレーズから Argon2id で導いた鍵と XChaCha20-Poly1305 で暗号化したファイル。
 *   鍵の導出は GUI スレッドの外で行う。
 * - Plain: 利用者が明示的に選んだときだけの、暗号化しないファイル。
 *
 * ファイルは所有者だけが読み書きできる権限で、原子的に書く。
 */
class P2pIdentityStore : public QObject
{
    Q_OBJECT
public:
    enum class Method { None = 0, Keychain = 1, Passphrase = 2, Plain = 3 };
    Q_ENUM(Method)

    /// 失敗の種類（画面の文は呼ぶ側が選ぶ）
    enum class Failure {
        None,
        KeychainUnavailable,  ///< 鍵の保管庫が使えない（このビルドに無い・保管庫がエラーを返した）
        WrongPassphrase,      ///< パスフレーズが違う、またはファイルが改変された
        CorruptFile,          ///< 鍵のファイルが読めない・範囲外のパラメータ
        Storage,              ///< ファイルの読み書きの失敗
        Crypto,               ///< libsodium を使えない
        Busy,                 ///< ほかの操作の途中
    };
    Q_ENUM(Failure)

    /// 新しく作るファイルの Argon2id のパラメータ（libsodium の MODERATE）
    static constexpr quint64 kOpsLimit = P2pIdentityCodec::kOpsLimit;
    static constexpr quint64 kMemLimitBytes = P2pIdentityCodec::kMemLimitBytes;
    /// 読むときに受け付ける範囲（細工したファイルで大量のメモリと時間を使わせない）
    static constexpr quint64 kMinOpsLimit = P2pIdentityCodec::kMinOpsLimit;
    static constexpr quint64 kMaxOpsLimit = P2pIdentityCodec::kMaxOpsLimit;
    static constexpr quint64 kMinMemLimitBytes = P2pIdentityCodec::kMinMemLimitBytes;
    static constexpr quint64 kMaxMemLimitBytes = P2pIdentityCodec::kMaxMemLimitBytes;

    /// directory は `AppPaths::dataDirectory()/p2p/identity`（試験では一時フォルダ）
    explicit P2pIdentityStore(const QString& directory, QObject* parent = nullptr);
    ~P2pIdentityStore() override;

    /// このビルドで OS の鍵の保管庫を使えるか（QtKeychain を組み込んだか）
    static bool keychainSupported();
    /// 鍵の保管庫の項目のキー。保存先（directory）ごとに別の項目にする。同じ PC の2人目からのプレイヤー
    /// （P2pPlayerSlot）・環境変数で分けた保存先（SHOGIBOARDQ_DATA_HOME）・試験が、1人目の鍵を上書き・削除しない
    /// ためである。標準のデータの場所（standardDataDirectory）の1人目の鍵の場所（p2p/identity）なら
    /// "player-key-v1"、それ以外は、その後ろに "@" と、保存先の絶対パスの SHA-256 の先頭16桁（16進）を付ける
    static QString keychainItemKey(const QString& directory, const QString& standardDataDirectory);

    /// 保管している方法（まだ作っていなければ None）
    Method method() const;
    /// 保管している鍵の公開鍵（プレイヤーID。作っていなければ空）
    QByteArray publicKey() const;
    /// 鍵を読み込み済みか
    bool isUnlocked() const { return m_key && m_key->isValid(); }
    /// 読み込んだ鍵（isUnlocked のときだけ）
    const P2p::SigningKey* key() const { return isUnlocked() ? m_key.get() : nullptr; }
    /// 操作の途中か
    bool isBusy() const { return m_busy; }

    /// 新しい鍵を作って method で保管する（前の鍵があれば消す）。結果は finished
    void create(Method method, const QString& passphrase = QString());
    /// 保管した鍵を読み込む（Passphrase のときだけ passphrase を使う）。結果は finished
    void unlock(const QString& passphrase = QString());
    /// 読み込んだ鍵をメモリから消す
    void lock();
    /// 鍵を消す（保管庫の項目とファイルも）。プレイヤーID は変わる
    void remove();

    /// 鍵のファイルの中身を読んで鍵を取り出す（試験と unlock の本体。GUI スレッドの外で呼べる）
    static std::shared_ptr<P2p::SecureBytes> decryptFile(const QByteArray& fileBytes, const QString& passphrase,
                                                         Failure* failure, bool allowPlain = true);
    /// 種から鍵のファイルを作る（passphrase が空なら暗号化しない形。GUI スレッドの外で呼べる）
    static QByteArray encryptFile(const P2p::SecureBytes& seed, const QString& passphrase, quint64 opsLimit,
                                  quint64 memLimitBytes);

signals:
    /// create・unlock が終わった（failure が None なら成功）
    void finished(P2pIdentityStore::Failure failure);

private slots:
    void onAsyncTaskFinished();
#ifdef SBQ_HAVE_QTKEYCHAIN
    void onKeychainWriteFinished(QKeychain::Job* job);
    void onKeychainReadFinished(QKeychain::Job* job);
#endif

private:
    struct Info {
        Method method = Method::None;
        QByteArray publicKey;
    };

    struct CreateTaskResult {
        std::shared_ptr<P2p::SecureBytes> seed;
        QByteArray fileBytes;
        Failure failure = Failure::None;
    };

    struct UnlockTaskResult {
        std::shared_ptr<P2p::SecureBytes> seed;
        Failure failure = Failure::None;
    };

    using AsyncTaskResult = std::variant<CreateTaskResult, UnlockTaskResult>;

    const Info& cachedInfo() const;
    void finish(Failure failure);
    void finishCreate(Method method, const std::shared_ptr<P2p::SecureBytes>& seed, const QByteArray& fileBytes,
                      Failure failure);
    void completeUnlock(const P2p::SecureBytes& seed);
    void adoptSeed(const P2p::SecureBytes& seed);
    bool writeInfo(Method method, const QByteArray& publicKey);
    QString infoPath() const;
    QString keyFilePath() const;

    // --- ファイル保管バックエンド ---
    void createInFile(Method method, const std::shared_ptr<P2p::SecureBytes>& seed, const QString& passphrase);
    void unlockFromFile(Method method, const QString& passphrase);

    // --- OS 鍵保管庫バックエンド ---
    QString keychainItemKey() const;
    void storeInKeychain(const std::shared_ptr<P2p::SecureBytes>& seed);
    void readFromKeychain();
    void deleteFromKeychain();

    QString m_directory;
    mutable std::optional<Info> m_cachedInfo;          ///< info ファイルのキャッシュ（毎回のディスク再読込を避ける）
    std::unique_ptr<P2p::SigningKey> m_key;
    std::shared_ptr<P2p::SecureBytes> m_pendingSeed;   ///< 保管庫へ書いている間の種
    QByteArray m_pendingRaw;   ///< 鍵の保管庫のジョブに渡した種（書き終えたらジョブ側参照を外して消す）
    AsyncTaskRunner<AsyncTaskResult> m_taskRunner;     ///< Argon2id 鍵導出・復号用の単一非同期ランナー
#ifdef SBQ_HAVE_QTKEYCHAIN
    QPointer<QKeychain::Job> m_activeKeychainJob;      ///< 実行中の Keychain ジョブ（古いジョブの識別に使用）
    quint64 m_keychainJobGen = 0;                      ///< m_activeKeychainJob の発行世代
#endif
    quint64 m_generation = 0;        ///< 操作の世代（remove() で進めて古い非同期結果を無効化する）
    quint64 m_activeGeneration = 0;  ///< 現在の処理の世代
    bool m_busy = false;
};

#endif // P2PIDENTITYSTORE_H
