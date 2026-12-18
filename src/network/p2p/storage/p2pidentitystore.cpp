/// @file p2pidentitystore.cpp
/// @brief プレイヤー鍵の保管の実装

#include "p2pidentitystore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include <algorithm>
#include <sodium.h>

#include "appidentity.h"
#include "p2pcbor.h"
#include "p2pownerfile.h"
#include "p2pprotocol.h"

#ifdef SBQ_HAVE_QTKEYCHAIN
#include <qt6keychain/keychain.h>
#endif

namespace {

constexpr int kSeedSize = P2pIdentityCodec::kSeedSize;
constexpr qint64 kMaxKeyFileBytes = P2pIdentityCodec::kMaxKeyFileBytes;
/// 鍵の保管庫の項目のキー（サービス名はアプリ名 AppIdentity::kApplicationName）。標準の保存先の項目の名前で、ほかの保存先は
/// この後ろに保存先から決まる語を付ける（P2pIdentityStore::keychainItemKey）
const char* const kKeychainKey = "player-key-v1";

P2pIdentityStore::Failure toStoreFailure(P2pIdentityCodec::Failure f)
{
    switch (f) {
    case P2pIdentityCodec::Failure::None: return P2pIdentityStore::Failure::None;
    case P2pIdentityCodec::Failure::WrongPassphrase: return P2pIdentityStore::Failure::WrongPassphrase;
    case P2pIdentityCodec::Failure::CorruptFile: return P2pIdentityStore::Failure::CorruptFile;
    case P2pIdentityCodec::Failure::Crypto: return P2pIdentityStore::Failure::Crypto;
    }
    return P2pIdentityStore::Failure::CorruptFile;
}

/// 単独所有の QByteArray の中身をゼロ埋めで消去する
void wipe(QByteArray& bytes)
{
    if (!bytes.isEmpty()) sodium_memzero(bytes.data(), static_cast<size_t>(bytes.size()));
    bytes.clear();
}

/// 破棄時に必ずゼロ消去される一時バイト列ホルダ（キャンセルでワーカー未実行時も確実に消去する。I4）
struct WipedBytes {
    QByteArray data;
    explicit WipedBytes(QByteArray&& bytes) : data(std::move(bytes)) {}
    ~WipedBytes() { wipe(data); }
    Q_DISABLE_COPY_MOVE(WipedBytes)
};

#ifdef SBQ_HAVE_QTKEYCHAIN
/// QtKeychain::ReadPasswordJob の内部バッファと共有された QByteArray を CoW detach せずゼロ化する
void wipeSharedKeychainBuffer(QByteArray& bytes)
{
    if (!bytes.isEmpty()) {
        sodium_memzero(const_cast<char*>(bytes.constData()), static_cast<size_t>(bytes.size()));
    }
    bytes.clear();
}
#endif

/// パスフレーズ文字列を libsodium 管理の SecureBytes (UTF-8) へ移し、一時 UTF-8 バッファを即ゼロ化する
std::shared_ptr<P2p::SecureBytes> passphraseToSecureUtf8(const QString& passphrase)
{
    QByteArray utf8 = passphrase.toUtf8();
    auto secret = std::make_shared<P2p::SecureBytes>(static_cast<size_t>(utf8.size()));
    if (!utf8.isEmpty()) {
        if (!secret->isValid()) {
            wipe(utf8);
            return nullptr;
        }
        std::copy(utf8.cbegin(), utf8.cend(), secret->data());
        wipe(utf8);
    }
    return secret;
}

/**
 * @brief player.key の差し替えをトランザクション化する RAII ガード
 *
 * 既存の鍵ファイルを `.previous` へ退避し、commit() される前にスコープを抜けた場合は
 * 新ファイルをゼロ消去して `.previous` を元へ戻す。commit() 時は `.previous` をゼロ消去する。
 */
class KeyFileTransaction
{
public:
    explicit KeyFileTransaction(const QString& keyPath)
        : m_keyPath(keyPath)
        , m_previousPath(keyPath + QStringLiteral(".previous"))
    {
        P2pOwnerFile::scrubAndRemove(m_previousPath);
        m_hadPrevious = QFile::exists(m_keyPath) && QFile::rename(m_keyPath, m_previousPath);
    }

    ~KeyFileTransaction()
    {
        if (m_committed) return;
        if (m_newFileWritten) P2pOwnerFile::scrubAndRemove(m_keyPath);
        if (m_hadPrevious) QFile::rename(m_previousPath, m_keyPath);
    }

    Q_DISABLE_COPY(KeyFileTransaction)

    bool writeNewFile(const QByteArray& bytes)
    {
        if (!P2pOwnerFile::writeAtomically(m_keyPath, bytes)) return false;
        m_newFileWritten = true;
        return true;
    }

    void commit()
    {
        if (m_hadPrevious) P2pOwnerFile::scrubAndRemove(m_previousPath);
        m_committed = true;
    }

private:
    QString m_keyPath;
    QString m_previousPath;
    bool m_hadPrevious = false;
    bool m_newFileWritten = false;
    bool m_committed = false;
};

} // namespace

P2pIdentityStore::P2pIdentityStore(const QString& directory, QObject* parent)
    : QObject(parent)
    , m_directory(directory)
{
    m_taskRunner.connectFinished(this, &P2pIdentityStore::onAsyncTaskFinished);
}

P2pIdentityStore::~P2pIdentityStore()
{
    ++m_generation;
    m_activeGeneration = m_generation;
    m_taskRunner.cancelAndWait();
#ifdef SBQ_HAVE_QTKEYCHAIN
    // WritePasswordJob 側の参照を先に外して CoW detach による平文種残留を防ぐ（M11）
    if (auto* writeJob = qobject_cast<QKeychain::WritePasswordJob*>(m_activeKeychainJob.data())) {
        writeJob->setBinaryData(QByteArray());
    }
    m_activeKeychainJob.clear();
    m_keychainJobGen = 0;
#endif
    wipe(m_pendingRaw);
}

bool P2pIdentityStore::keychainSupported()
{
#ifdef SBQ_HAVE_QTKEYCHAIN
    return true;
#else
    return false;
#endif
}

QString P2pIdentityStore::keychainItemKey(const QString& directory, const QString& standardDataDirectory)
{
    const QString base = QString::fromLatin1(kKeychainKey);
    // 先に整えてから絶対パスにする（Windows の Qt は、整っていないパスにだけドライブを補うので、書き方で結果が変わる）
    const auto absolute = [](const QString& path) { return QDir::cleanPath(QDir(QDir::cleanPath(path)).absolutePath()); };
    const QString own = absolute(directory);
    if (!standardDataDirectory.isEmpty()) {
        // これまでの名前を使うのは、標準の場所の1人目の鍵だけ（P2pPlayerSlot::storageDirectory の p2p と、
        // P2pPlayerProfile::identityDirectory の identity。2人目からの p2p-2/identity などは別の項目にする）
        const QString standard = absolute(QDir(standardDataDirectory).filePath(QStringLiteral("p2p/identity")));
        if (own == standard) return base;
    }
    const QByteArray digest = QCryptographicHash::hash(own.toUtf8(), QCryptographicHash::Sha256);
    return base + QLatin1Char('@') + QString::fromLatin1(digest.left(8).toHex());
}

QString P2pIdentityStore::keychainItemKey() const
{
    return keychainItemKey(m_directory, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
}

QString P2pIdentityStore::infoPath() const
{
    return QDir(m_directory).filePath(QStringLiteral("info"));
}

QString P2pIdentityStore::keyFilePath() const
{
    return QDir(m_directory).filePath(QStringLiteral("player.key"));
}

const P2pIdentityStore::Info& P2pIdentityStore::cachedInfo() const
{
    if (m_cachedInfo) return *m_cachedInfo;
    Info info;
    if (const std::optional<QByteArray> raw = P2pOwnerFile::readRegularOwnerFile(infoPath(), 256)) {
        const std::optional<P2p::CborValue> value = P2p::Cbor::decode(*raw);
        if (value) {
            P2p::CborCursor c(*value, "SBQ-IDENTITY-INFO", 4);
            const quint64 storedMethod = c.nextUInt(3);
            const QByteArray storedKey = c.nextBytes(P2p::kPublicKeySize);
            if (c.ok() && storedMethod != 0) {
                info.method = static_cast<Method>(storedMethod);
                info.publicKey = storedKey;
            }
        }
    }
    m_cachedInfo = std::move(info);
    return *m_cachedInfo;
}

P2pIdentityStore::Method P2pIdentityStore::method() const
{
    return cachedInfo().method;
}

QByteArray P2pIdentityStore::publicKey() const
{
    if (isUnlocked()) return m_key->publicKey();
    return cachedInfo().publicKey;
}

bool P2pIdentityStore::writeInfo(Method method, const QByteArray& publicKey)
{
    using P2p::CborValue;
    const QByteArray bytes = P2p::Cbor::encode(CborValue::array(
        {CborValue::text("SBQ-IDENTITY-INFO"), CborValue::uint(1), CborValue::uint(static_cast<quint64>(method)),
         CborValue::bytes(publicKey)}));
    if (!P2pOwnerFile::writeAtomically(infoPath(), bytes)) return false;
    m_cachedInfo = Info{method, publicKey};
    return true;
}

// ---------------------------------------------------------------- 鍵のファイル

QByteArray P2pIdentityStore::encryptFile(const P2p::SecureBytes& seed, const QString& passphrase, quint64 opsLimit,
                                         quint64 memLimitBytes)
{
    return P2pIdentityCodec::encryptFile(seed, passphrase, opsLimit, memLimitBytes);
}

std::shared_ptr<P2p::SecureBytes> P2pIdentityStore::decryptFile(const QByteArray& fileBytes, const QString& passphrase,
                                                                Failure* failure, bool allowPlain)
{
    P2pIdentityCodec::Failure codecFailure = P2pIdentityCodec::Failure::None;
    auto seed = P2pIdentityCodec::decryptFile(fileBytes, passphrase, &codecFailure, allowPlain);
    if (failure) *failure = toStoreFailure(codecFailure);
    return seed;
}

// ---------------------------------------------------------------- 操作

void P2pIdentityStore::finish(Failure failure)
{
    m_busy = false;
    emit finished(failure);
}

void P2pIdentityStore::adoptSeed(const P2p::SecureBytes& seed)
{
    m_key = std::make_unique<P2p::SigningKey>(P2p::SigningKey::fromSeed(seed));
}

void P2pIdentityStore::completeUnlock(const P2p::SecureBytes& seed)
{
    adoptSeed(seed);
    // 保管した公開鍵と一致しなければ、別の鍵のファイル・保管庫データ
    if (!isUnlocked() || m_key->publicKey() != cachedInfo().publicKey) {
        m_key.reset();
        finish(Failure::CorruptFile);
        return;
    }
    finish(Failure::None);
}

void P2pIdentityStore::create(Method method, const QString& passphrase)
{
    if (m_busy) {
        emit finished(Failure::Busy);
        return;
    }
    if (!P2p::Crypto::initialize()) {
        emit finished(Failure::Crypto);
        return;
    }
    if (method == Method::None) {
        emit finished(Failure::CorruptFile);
        return;
    }
    if (method == Method::Passphrase && passphrase.isEmpty()) {
        // 空パスフレーズでの Passphrase 作成は平文フォールバックを引き起こすため拒否する（M10）
        emit finished(Failure::WrongPassphrase);
        return;
    }
    m_busy = true;
    m_activeGeneration = ++m_generation;
    lock();
    auto seed = std::make_shared<P2p::SecureBytes>(kSeedSize);
    if (!seed->isValid()) {
        finish(Failure::Crypto);
        return;
    }
    randombytes_buf(seed->data(), kSeedSize);

    if (method == Method::Keychain) {
        storeInKeychain(seed);
        return;
    }
    createInFile(method, seed, passphrase);
}

void P2pIdentityStore::createInFile(Method method, const std::shared_ptr<P2p::SecureBytes>& seed,
                                    const QString& passphrase)
{
    if (method == Method::Plain) {
        QByteArray fileBytes = encryptFile(*seed, QString(), 0, 0);
        finishCreate(method, seed, fileBytes, Failure::None);
        wipe(fileBytes);   // 合言葉なしのファイルの中身は種そのもの
        return;
    }
    // パスフレーズは SecureBytes へ移してワーカースレッドへ渡す（QString の写しを残さない。M10）
    const std::shared_ptr<P2p::SecureBytes> passSecret = passphraseToSecureUtf8(passphrase);
    if (!passSecret || !passSecret->isValid() || passSecret->size() == 0) {
        finish(Failure::Crypto);
        return;
    }
    // パスフレーズからの鍵の導出は時間とメモリを使うので、GUI スレッドの外で行う
    m_taskRunner.start(
        [seed, passSecret](const CancelFlag&) -> AsyncTaskResult {
            CreateTaskResult result;
            result.seed = seed;
            result.fileBytes = P2pIdentityCodec::encryptFileWithSecret(*seed, *passSecret, kOpsLimit, kMemLimitBytes);
            if (result.fileBytes.isEmpty()) result.failure = Failure::Crypto;
            return result;
        },
        []() -> AsyncTaskResult {
            CreateTaskResult result;
            result.failure = Failure::Crypto;
            return result;
        });
}

void P2pIdentityStore::finishCreate(Method method, const std::shared_ptr<P2p::SecureBytes>& seed,
                                    const QByteArray& fileBytes, Failure failure)
{
    if (failure != Failure::None) {
        finish(failure);
        return;
    }
    const P2p::SigningKey key = P2p::SigningKey::fromSeed(*seed);
    if (!key.isValid()) {
        finish(Failure::Crypto);
        return;
    }
    const Method previousMethod = cachedInfo().method;
    KeyFileTransaction transaction(keyFilePath());
    if (method != Method::Keychain && !transaction.writeNewFile(fileBytes)) {
        finish(Failure::Storage);
        return;
    }
    if (!writeInfo(method, key.publicKey())) {
        if (method == Method::Keychain) deleteFromKeychain();
        finish(Failure::Storage);
        return;
    }
    transaction.commit();
    // Keychain から他方式へ切り替えた場合は旧 Keychain エントリを削除する（M10）
    if (previousMethod == Method::Keychain && method != Method::Keychain) {
        deleteFromKeychain();
    }
    adoptSeed(*seed);
    finish(Failure::None);
}

void P2pIdentityStore::unlock(const QString& passphrase)
{
    if (m_busy) {
        emit finished(Failure::Busy);
        return;
    }
    const Info info = cachedInfo();
    if (info.method == Method::None) {
        emit finished(Failure::CorruptFile);
        return;
    }
    m_busy = true;
    m_activeGeneration = ++m_generation;
    if (info.method == Method::Keychain) {
        readFromKeychain();
        return;
    }
    unlockFromFile(info.method, passphrase);
}

void P2pIdentityStore::unlockFromFile(Method method, const QString& passphrase)
{
    if (method == Method::Passphrase && passphrase.isEmpty()) {
        finish(Failure::WrongPassphrase);
        return;
    }
    std::optional<QByteArray> loaded = P2pOwnerFile::readRegularOwnerFile(keyFilePath(), kMaxKeyFileBytes);
    if (!loaded) {
        finish(Failure::Storage);
        return;
    }
    auto rawHolder = std::make_shared<WipedBytes>(std::move(*loaded));
    const bool allowPlain = (method == Method::Plain);
    std::shared_ptr<P2p::SecureBytes> passSecret;
    if (!allowPlain) {
        if (!P2p::Crypto::initialize()) {
            finish(Failure::Crypto);
            return;
        }
        passSecret = passphraseToSecureUtf8(passphrase);
        if (!passSecret || !passSecret->isValid()) {
            finish(Failure::Crypto);
            return;
        }
    }
    // 読んだファイル（合言葉なしなら種そのもの）は RAII ホルダ経由でワーカーへ渡し、完了・キャンセル問わず確実に消去する
    m_taskRunner.start(
        [rawHolder, passSecret, allowPlain](const CancelFlag&) -> AsyncTaskResult {
            UnlockTaskResult result;
            P2pIdentityCodec::Failure codecFailure = P2pIdentityCodec::Failure::None;
            result.seed = P2pIdentityCodec::decryptFileWithSecret(rawHolder->data, passSecret.get(), &codecFailure, allowPlain);
            result.failure = toStoreFailure(codecFailure);
            wipe(rawHolder->data);
            return result;
        },
        []() -> AsyncTaskResult {
            UnlockTaskResult result;
            result.failure = Failure::Crypto;
            return result;
        });
}

void P2pIdentityStore::onAsyncTaskFinished()
{
    std::optional<AsyncTaskResult> completed = m_taskRunner.takeResult();
    if (!completed) return;
    if (auto* created = std::get_if<CreateTaskResult>(&*completed)) {
        finishCreate(Method::Passphrase, created->seed, created->fileBytes, created->failure);
        wipe(created->fileBytes);
        return;
    }
    const auto& unlocked = std::get<UnlockTaskResult>(*completed);
    if (unlocked.failure != Failure::None || !unlocked.seed) {
        finish(unlocked.failure == Failure::None ? Failure::CorruptFile : unlocked.failure);
        return;
    }
    completeUnlock(*unlocked.seed);
}

void P2pIdentityStore::lock()
{
    m_key.reset();
}

void P2pIdentityStore::remove()
{
    // 進行中の非同期作成・解錠の完了結果で削除後の鍵が復活しないよう世代を進める
    ++m_generation;
    m_activeGeneration = m_generation;
    m_taskRunner.cancel();
#ifdef SBQ_HAVE_QTKEYCHAIN
    if (auto* writeJob = qobject_cast<QKeychain::WritePasswordJob*>(m_activeKeychainJob.data())) {
        writeJob->setBinaryData(QByteArray());
    }
    m_activeKeychainJob.clear();
    m_keychainJobGen = 0;
#endif
    m_busy = false;
    m_pendingSeed.reset();
    wipe(m_pendingRaw);
    lock();
    if (cachedInfo().method == Method::Keychain) deleteFromKeychain();
    P2pOwnerFile::scrubAndRemove(keyFilePath());
    QFile::remove(infoPath());
    m_cachedInfo = Info{};
}

// ---------------------------------------------------------------- 鍵の保管庫

#ifdef SBQ_HAVE_QTKEYCHAIN

void P2pIdentityStore::storeInKeychain(const std::shared_ptr<P2p::SecureBytes>& seed)
{
    m_pendingSeed = seed;
    auto* job = new QKeychain::WritePasswordJob(QString::fromLatin1(AppIdentity::kApplicationName), this);
    m_activeKeychainJob = job;
    m_keychainJobGen = m_activeGeneration;
    job->setAutoDelete(true);
    job->setInsecureFallback(false);
    job->setKey(keychainItemKey());
    m_pendingRaw = QByteArray(reinterpret_cast<const char*>(seed->data()), kSeedSize);
    job->setBinaryData(m_pendingRaw);
    connect(job, &QKeychain::Job::finished, this, &P2pIdentityStore::onKeychainWriteFinished);
    job->start();
}

void P2pIdentityStore::onKeychainWriteFinished(QKeychain::Job* job)
{
    // 先にジョブ側の参照を外して単独所有にしてから通常の wipe() でゼロ埋めする
    static_cast<QKeychain::WritePasswordJob*>(job)->setBinaryData(QByteArray());
    wipe(m_pendingRaw);
    const std::shared_ptr<P2p::SecureBytes> seed = std::move(m_pendingSeed);
    const bool current = (job == m_activeKeychainJob && m_keychainJobGen == m_activeGeneration);
    if (job == m_activeKeychainJob) m_activeKeychainJob.clear();
    if (!current) {
        // 削除・キャンセル後に完了した書き込みが OS キーチェーンへ孤立鍵を残さないよう削除する（M11）
        if (job->error() == QKeychain::NoError) deleteFromKeychain();
        return;
    }
    if (job->error() != QKeychain::NoError || !seed) {
        finish(Failure::KeychainUnavailable);
        return;
    }
    finishCreate(Method::Keychain, seed, QByteArray(), Failure::None);
}

void P2pIdentityStore::readFromKeychain()
{
    auto* job = new QKeychain::ReadPasswordJob(QString::fromLatin1(AppIdentity::kApplicationName), this);
    m_activeKeychainJob = job;
    m_keychainJobGen = m_activeGeneration;
    job->setAutoDelete(true);
    job->setInsecureFallback(false);
    job->setKey(keychainItemKey());
    connect(job, &QKeychain::Job::finished, this, &P2pIdentityStore::onKeychainReadFinished);
    job->start();
}

void P2pIdentityStore::onKeychainReadFinished(QKeychain::Job* job)
{
    auto* read = static_cast<QKeychain::ReadPasswordJob*>(job);
    QByteArray raw = read->binaryData();
    const bool current = (job == m_activeKeychainJob && m_keychainJobGen == m_activeGeneration);
    if (job == m_activeKeychainJob) m_activeKeychainJob.clear();
    if (!current) {
        wipeSharedKeychainBuffer(raw);
        return;
    }
    if (job->error() != QKeychain::NoError || raw.size() != kSeedSize) {
        wipeSharedKeychainBuffer(raw);
        finish(job->error() == QKeychain::NoError ? Failure::CorruptFile : Failure::KeychainUnavailable);
        return;
    }
    P2p::SecureBytes seed(kSeedSize);
    if (!seed.isValid()) {
        wipeSharedKeychainBuffer(raw);
        finish(Failure::Crypto);
        return;
    }
    std::copy(raw.cbegin(), raw.cend(), seed.data());
    // ReadPasswordJob は autoDelete され他に参照されないため、CoW detach させず元バッファをその場でゼロ化する
    wipeSharedKeychainBuffer(raw);
    completeUnlock(seed);
}

void P2pIdentityStore::deleteFromKeychain()
{
    auto* job = new QKeychain::DeletePasswordJob(QString::fromLatin1(AppIdentity::kApplicationName), this);
    job->setAutoDelete(true);
    job->setInsecureFallback(false);
    job->setKey(keychainItemKey());
    job->start();
}

#else

void P2pIdentityStore::storeInKeychain(const std::shared_ptr<P2p::SecureBytes>& /*seed*/)
{
    finish(Failure::KeychainUnavailable);
}

void P2pIdentityStore::readFromKeychain()
{
    finish(Failure::KeychainUnavailable);
}

void P2pIdentityStore::deleteFromKeychain()
{
}

#endif
