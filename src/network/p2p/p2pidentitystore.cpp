/// @file p2pidentitystore.cpp
/// @brief プレイヤー鍵の保管の実装

#include "p2pidentitystore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <sodium.h>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

/// QByteArray にしか置けなかった秘密を消す（できる範囲で）
void wipe(QByteArray& bytes)
{
    if (!bytes.isEmpty()) sodium_memzero(bytes.data(), static_cast<size_t>(bytes.size()));
    bytes.clear();
}

/// QtKeychain::ReadPasswordJob 等と内部バッファを共有したままの QByteArray を detach せずにゼロ化する（M10）
void wipeSharedInPlace(QByteArray& bytes)
{
    if (!bytes.isEmpty()) {
        sodium_memzero(const_cast<char*>(bytes.constData()), static_cast<size_t>(bytes.size()));
    }
    bytes.clear();
}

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

/// シンボリックリンクを追従せず通常ファイルだけを有界読込する（M10）
std::optional<QByteArray> readRegularOwnerFile(const QString& path, qint64 maxBytes)
{
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return std::nullopt;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(fd);
        return std::nullopt;
    }
    QByteArray out;
    const qint64 limit = maxBytes + 1;
    out.reserve(static_cast<qsizetype>(qMin<qint64>(st.st_size, limit)));
    char buf[1024];
    while (out.size() < limit) {
        const size_t want = static_cast<size_t>(qMin<qint64>(static_cast<qint64>(sizeof(buf)), limit - out.size()));
        const ssize_t n = ::read(fd, buf, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            sodium_memzero(buf, sizeof(buf));
            wipe(out);
            ::close(fd);
            return std::nullopt;
        }
        if (n == 0) break;
        out.append(buf, static_cast<qsizetype>(n));
    }
    sodium_memzero(buf, sizeof(buf));
    ::close(fd);
    return out;
#else
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) return std::nullopt;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return file.read(maxBytes + 1);
#endif
}

/// 古い鍵のファイルの中身を 0 で上書きしてから消す（Symlink は追従せず削除のみ。M10）
void scrubAndRemove(const QString& path)
{
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st {};
        if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            const qint64 size = qMin<qint64>(static_cast<qint64>(st.st_size), 64 * 1024);
            const QByteArray zeros(static_cast<qsizetype>(size), '\0');
            qsizetype written = 0;
            while (written < zeros.size()) {
                const ssize_t n = ::write(fd, zeros.constData() + written,
                                          static_cast<size_t>(zeros.size() - written));
                if (n < 0) {
                    if (errno == EINTR) continue;
                    break;
                }
                written += static_cast<qsizetype>(n);
            }
            ::fsync(fd);
        }
        ::close(fd);
    }
    ::unlink(native.constData());
#else
    const QFileInfo info(path);
    if (!info.isSymLink() && info.isFile()) {
        QFile file(path);
        if (file.open(QIODevice::ReadWrite)) {
            const qint64 size = qMin<qint64>(file.size(), 64 * 1024);
            file.write(QByteArray(static_cast<qsizetype>(size), '\0'));
            file.flush();
            file.close();
        }
    }
    QFile::remove(path);
#endif
}

/// 作る処理の結果（ワーカーから値で返す）
struct CreateResult {
    quint64 generation = 0;
    std::shared_ptr<P2p::SecureBytes> seed;
    QByteArray fileBytes;
    P2pIdentityStore::Failure failure = P2pIdentityStore::Failure::None;
};

struct UnlockResult {
    quint64 generation = 0;
    std::shared_ptr<P2p::SecureBytes> seed;
    P2pIdentityStore::Failure failure = P2pIdentityStore::Failure::None;
};

} // namespace

P2pIdentityStore::P2pIdentityStore(const QString& directory, QObject* parent)
    : QObject(parent)
    , m_directory(directory)
{
}

P2pIdentityStore::~P2pIdentityStore()
{
    ++m_generation;
    m_activeGeneration = m_generation;
    for (const QPointer<QFutureWatcherBase>& watcher : std::as_const(m_watchers)) {
        if (!watcher) continue;
        watcher->disconnect(this);
        if (watcher->isRunning()) watcher->waitForFinished();
    }
    m_watchers.clear();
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
    if (const std::optional<QByteArray> raw = readRegularOwnerFile(infoPath(), 256)) {
        const std::optional<P2p::CborValue> value = P2p::Cbor::decode(*raw);
        if (value) {
            P2p::CborReader r(*value, "SBQ-IDENTITY-INFO", 4);
            const quint64 storedMethod = r.uint(2, 3);
            const QByteArray storedKey = r.bytes(3, P2p::kPublicKeySize);
            if (r.ok() && storedMethod != 0) {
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
    const quint64 generation = m_activeGeneration;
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
    auto* watcher = new QFutureWatcher<CreateResult>(this);
    m_watchers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, &P2pIdentityStore::onCreateFinished);
    watcher->setFuture(QtConcurrent::run([generation, seed, passSecret]() {
        CreateResult result;
        result.generation = generation;
        result.seed = seed;
        result.fileBytes = P2pIdentityCodec::encryptFileWithSecret(*seed, *passSecret, kOpsLimit, kMemLimitBytes);
        if (result.fileBytes.isEmpty()) result.failure = Failure::Crypto;
        return result;
    }));
}

void P2pIdentityStore::onCreateFinished()
{
    auto* watcher = static_cast<QFutureWatcher<CreateResult>*>(sender());
    m_watchers.removeOne(watcher);
    CreateResult result = watcher->result();
    watcher->deleteLater();
    if (result.generation != m_activeGeneration) {
        wipe(result.fileBytes);
        return;
    }
    finishCreate(Method::Passphrase, result.seed, result.fileBytes, result.failure);
    wipe(result.fileBytes);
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
    // 前の鍵のファイルは、別名に退けてから新しいものを書き、info まで書けてから古い中身を消して削除する。
    // 途中で失敗した場合は新しいファイルを消して元に戻し、info と player.key の不整合を防ぐ
    const Method previousMethod = cachedInfo().method;
    const QString previous = keyFilePath() + QStringLiteral(".previous");
    scrubAndRemove(previous);
    const bool hadPrevious = QFile::exists(keyFilePath()) && QFile::rename(keyFilePath(), previous);
    if (method != Method::Keychain && !P2pOwnerFile::writeAtomically(keyFilePath(), fileBytes)) {
        if (hadPrevious) QFile::rename(previous, keyFilePath());
        finish(Failure::Storage);
        return;
    }
    if (!writeInfo(method, key.publicKey())) {
        if (method != Method::Keychain) {
            scrubAndRemove(keyFilePath());
            if (hadPrevious) QFile::rename(previous, keyFilePath());
        }
        finish(Failure::Storage);
        return;
    }
    if (hadPrevious) scrubAndRemove(previous);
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
    const quint64 generation = m_activeGeneration;
    if (info.method == Method::Keychain) {
        readFromKeychain();
        return;
    }
    if (info.method == Method::Passphrase && passphrase.isEmpty()) {
        finish(Failure::WrongPassphrase);
        return;
    }
    std::optional<QByteArray> loaded = readRegularOwnerFile(keyFilePath(), kMaxKeyFileBytes);
    if (!loaded) {
        finish(Failure::Storage);
        return;
    }
    QByteArray bytes = std::move(*loaded);
    const bool allowPlain = (info.method == Method::Plain);
    std::shared_ptr<P2p::SecureBytes> passSecret;
    if (!allowPlain) {
        if (!P2p::Crypto::initialize()) {
            wipe(bytes);
            finish(Failure::Crypto);
            return;
        }
        passSecret = passphraseToSecureUtf8(passphrase);
        if (!passSecret || !passSecret->isValid()) {
            wipe(bytes);
            finish(Failure::Crypto);
            return;
        }
    }
    auto* watcher = new QFutureWatcher<UnlockResult>(this);
    m_watchers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, &P2pIdentityStore::onUnlockFinished);
    // 読んだファイル（合言葉なしなら種そのもの）はワーカーへ移し、読み終えたら消す（ほかに持ち主がいないので消せる）
    watcher->setFuture(QtConcurrent::run([generation, bytes = std::move(bytes), passSecret, allowPlain]() mutable {
        UnlockResult result;
        result.generation = generation;
        P2pIdentityCodec::Failure codecFailure = P2pIdentityCodec::Failure::None;
        result.seed = P2pIdentityCodec::decryptFileWithSecret(bytes, passSecret.get(), &codecFailure, allowPlain);
        result.failure = toStoreFailure(codecFailure);
        wipe(bytes);
        return result;
    }));
}

void P2pIdentityStore::onUnlockFinished()
{
    auto* watcher = static_cast<QFutureWatcher<UnlockResult>*>(sender());
    m_watchers.removeOne(watcher);
    const UnlockResult result = watcher->result();
    watcher->deleteLater();
    if (result.generation != m_activeGeneration) return;
    if (result.failure != Failure::None || !result.seed) {
        finish(result.failure == Failure::None ? Failure::CorruptFile : result.failure);
        return;
    }
    adoptSeed(*result.seed);
    // 保管した公開鍵と一致しなければ、別の鍵のファイル
    if (!isUnlocked() || m_key->publicKey() != cachedInfo().publicKey) {
        m_key.reset();
        finish(Failure::CorruptFile);
        return;
    }
    finish(Failure::None);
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
    m_busy = false;
    m_pendingSeed.reset();
    wipe(m_pendingRaw);
    lock();
    if (cachedInfo().method == Method::Keychain) deleteFromKeychain();
    scrubAndRemove(keyFilePath());
    QFile::remove(infoPath());
    m_cachedInfo = Info{};
}

// ---------------------------------------------------------------- 鍵の保管庫

#ifdef SBQ_HAVE_QTKEYCHAIN

void P2pIdentityStore::storeInKeychain(const std::shared_ptr<P2p::SecureBytes>& seed)
{
    m_pendingSeed = seed;
    auto* job = new QKeychain::WritePasswordJob(QString::fromLatin1(AppIdentity::kApplicationName), this);
    job->setProperty("identityGen", QVariant::fromValue(m_activeGeneration));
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
    // 先にジョブ側の参照を外して単独所有にしてから通常の wipe() でゼロ埋めする（const_cast を避ける）
    static_cast<QKeychain::WritePasswordJob*>(job)->setBinaryData(QByteArray());
    wipe(m_pendingRaw);
    const std::shared_ptr<P2p::SecureBytes> seed = std::move(m_pendingSeed);
    if (job->property("identityGen").toULongLong() != m_activeGeneration) return;
    if (job->error() != QKeychain::NoError || !seed) {
        finish(Failure::KeychainUnavailable);
        return;
    }
    finishCreate(Method::Keychain, seed, QByteArray(), Failure::None);
}

void P2pIdentityStore::readFromKeychain()
{
    auto* job = new QKeychain::ReadPasswordJob(QString::fromLatin1(AppIdentity::kApplicationName), this);
    job->setProperty("identityGen", QVariant::fromValue(m_activeGeneration));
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
    if (job->property("identityGen").toULongLong() != m_activeGeneration) {
        wipeSharedInPlace(raw);
        return;
    }
    if (job->error() != QKeychain::NoError || raw.size() != kSeedSize) {
        wipeSharedInPlace(raw);
        finish(job->error() == QKeychain::NoError ? Failure::CorruptFile : Failure::KeychainUnavailable);
        return;
    }
    P2p::SecureBytes seed(kSeedSize);
    if (!seed.isValid()) {
        wipeSharedInPlace(raw);
        finish(Failure::Crypto);
        return;
    }
    std::copy(raw.cbegin(), raw.cend(), seed.data());
    // ReadPasswordJob は autoDelete され他に参照されないため、CoW detach させず元バッファをその場でゼロ化する（M10）
    wipeSharedInPlace(raw);
    adoptSeed(seed);
    if (!isUnlocked() || m_key->publicKey() != cachedInfo().publicKey) {
        m_key.reset();
        finish(Failure::CorruptFile);
        return;
    }
    finish(Failure::None);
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
