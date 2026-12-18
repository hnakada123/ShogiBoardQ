/// @file p2pidentitycodec.cpp
/// @brief プレイヤー鍵ファイルの暗号化・復号コーデックの実装

#include "p2pidentitycodec.h"

#include <algorithm>
#include <QByteArrayView>

#include <sodium.h>

#include "p2pcbor.h"

namespace {

constexpr int kSaltSize = 16;   // crypto_pwhash_SALTBYTES
constexpr int kNonceSize = 24;  // crypto_aead_xchacha20poly1305_ietf_NPUBBYTES
constexpr int kBoxSize = P2pIdentityCodec::kSeedSize + 16;

/// 暗号化の追加の認証データ CBOR(["SBQ-IDENTITY", 1, 1, opsLimit, memLimitBytes, salt])
QByteArray associatedData(quint64 opsLimit, quint64 memLimitBytes, const QByteArray& salt)
{
    using P2p::CborValue;
    return P2p::Cbor::encode(CborValue::array({CborValue::text("SBQ-IDENTITY"), CborValue::uint(1),
                                               CborValue::uint(1), CborValue::uint(opsLimit),
                                               CborValue::uint(memLimitBytes), CborValue::bytes(salt)}));
}

/// パスフレーズ（UTF-8 バイト列）から鍵を導く（Argon2id）
P2p::SecureBytes deriveKeyFromUtf8(const unsigned char* passData, size_t passSize, const QByteArray& salt,
                                   quint64 opsLimit, quint64 memLimitBytes)
{
    P2p::SecureBytes key(crypto_aead_xchacha20poly1305_ietf_KEYBYTES);
    if (!key.isValid()) return key;
    static constexpr unsigned char kEmpty = 0;
    const unsigned char* ptr = (passData && passSize > 0) ? passData : &kEmpty;
    const int rc = crypto_pwhash(key.data(), key.size(), reinterpret_cast<const char*>(ptr),
                                 static_cast<unsigned long long>(passSize),
                                 reinterpret_cast<const unsigned char*>(salt.constData()), opsLimit,
                                 static_cast<size_t>(memLimitBytes), crypto_pwhash_ALG_ARGON2ID13);
    if (rc != 0) return P2p::SecureBytes();
    return key;
}

/// 合言葉なしの鍵のファイルの形（種のところを 0 にしたもの）。決定的 CBOR なので、ファイルはこれの末尾の
/// kSeedSize バイトだけが違う。種を値の木（CborValue）に入れずに読み書きし、消せない写しを残さない
QByteArray plainKeyFileTemplate(int seedSize)
{
    using P2p::CborValue;
    return P2p::Cbor::encode(CborValue::array({CborValue::text("SBQ-IDENTITY"), CborValue::uint(1), CborValue::uint(0),
                                               CborValue::bytes(QByteArray(seedSize, '\0'))}));
}

QByteArray encryptWithKey(const P2p::SecureBytes& seed, const P2p::SecureBytes& key, const QByteArray& salt,
                          quint64 opsLimit, quint64 memLimitBytes)
{
    using P2p::CborValue;
    if (!key.isValid()) return {};
    const QByteArray nonce = P2p::Crypto::randomBytes(kNonceSize);
    const QByteArray aad = associatedData(opsLimit, memLimitBytes, salt);
    QByteArray box(kBoxSize, '\0');
    unsigned long long boxLength = 0;
    if (crypto_aead_xchacha20poly1305_ietf_encrypt(
            reinterpret_cast<unsigned char*>(box.data()), &boxLength, seed.data(), P2pIdentityCodec::kSeedSize,
            reinterpret_cast<const unsigned char*>(aad.constData()), static_cast<unsigned long long>(aad.size()),
            nullptr, reinterpret_cast<const unsigned char*>(nonce.constData()), key.data())
            != 0
        || boxLength != static_cast<unsigned long long>(kBoxSize)) {
        return {};
    }
    return P2p::Cbor::encode(CborValue::array({CborValue::text("SBQ-IDENTITY"), CborValue::uint(1), CborValue::uint(1),
                                               CborValue::uint(opsLimit), CborValue::uint(memLimitBytes),
                                               CborValue::bytes(salt), CborValue::bytes(nonce), CborValue::bytes(box)}));
}

} // namespace

QByteArray P2pIdentityCodec::encryptFile(const P2p::SecureBytes& seed, const QString& passphrase, quint64 opsLimit,
                                         quint64 memLimitBytes)
{
    if (!P2p::Crypto::initialize() || !seed.isValid() || seed.size() != kSeedSize) return {};
    if (passphrase.isEmpty()) {
        QByteArray out = plainKeyFileTemplate(kSeedSize);
        std::copy(seed.data(), seed.data() + kSeedSize, out.end() - kSeedSize);
        return out;
    }
    QByteArray pass = passphrase.toUtf8();
    const QByteArray salt = P2p::Crypto::randomBytes(kSaltSize);
    const P2p::SecureBytes key = deriveKeyFromUtf8(reinterpret_cast<const unsigned char*>(pass.constData()),
                                                   static_cast<size_t>(pass.size()), salt, opsLimit, memLimitBytes);
    sodium_memzero(pass.data(), static_cast<size_t>(pass.size()));
    return encryptWithKey(seed, key, salt, opsLimit, memLimitBytes);
}

QByteArray P2pIdentityCodec::encryptFileWithSecret(const P2p::SecureBytes& seed,
                                                   const P2p::SecureBytes& passphraseUtf8, quint64 opsLimit,
                                                   quint64 memLimitBytes)
{
    if (!P2p::Crypto::initialize() || !seed.isValid() || seed.size() != kSeedSize
        || !passphraseUtf8.isValid() || passphraseUtf8.size() == 0) {
        return {};
    }
    const QByteArray salt = P2p::Crypto::randomBytes(kSaltSize);
    const P2p::SecureBytes key = deriveKeyFromUtf8(passphraseUtf8.data(), passphraseUtf8.size(),
                                                   salt, opsLimit, memLimitBytes);
    return encryptWithKey(seed, key, salt, opsLimit, memLimitBytes);
}

std::shared_ptr<P2p::SecureBytes> P2pIdentityCodec::decryptFile(const QByteArray& fileBytes, const QString& passphrase,
                                                                Failure* failure, bool allowPlain)
{
    if (!P2p::Crypto::initialize()) {
        if (failure) *failure = Failure::Crypto;
        return {};
    }
    QByteArray pass = passphrase.toUtf8();
    P2p::SecureBytes passSecret(static_cast<size_t>(pass.size()));
    if (!pass.isEmpty()) {
        if (!passSecret.isValid()) {
            sodium_memzero(pass.data(), static_cast<size_t>(pass.size()));
            if (failure) *failure = Failure::Crypto;
            return {};
        }
        std::copy(pass.cbegin(), pass.cend(), passSecret.data());
        sodium_memzero(pass.data(), static_cast<size_t>(pass.size()));
    }
    return decryptFileWithSecret(fileBytes, pass.isEmpty() ? nullptr : &passSecret, failure, allowPlain);
}

std::shared_ptr<P2p::SecureBytes> P2pIdentityCodec::decryptFileWithSecret(const QByteArray& fileBytes,
                                                                          const P2p::SecureBytes* passphraseUtf8,
                                                                          Failure* failure, bool allowPlain)
{
    const auto fail = [failure](Failure f) {
        if (failure) *failure = f;
        return std::shared_ptr<P2p::SecureBytes>();
    };
    if (!P2p::Crypto::initialize()) return fail(Failure::Crypto);
    if (fileBytes.size() > kMaxKeyFileBytes) return fail(Failure::CorruptFile);
    // 合言葉なし: 決まった形の末尾が種（値の木に入れない）
    const QByteArray plain = plainKeyFileTemplate(kSeedSize);
    if (fileBytes.size() == plain.size()
        && QByteArrayView(fileBytes).first(plain.size() - kSeedSize)
               == QByteArrayView(plain).first(plain.size() - kSeedSize)) {
        if (!allowPlain) return fail(Failure::CorruptFile);
        auto seed = std::make_shared<P2p::SecureBytes>(kSeedSize);
        if (!seed->isValid()) return fail(Failure::Crypto);
        std::copy(fileBytes.cend() - kSeedSize, fileBytes.cend(), seed->data());
        if (failure) *failure = Failure::None;
        return seed;
    }
    const std::optional<P2p::CborValue> value = P2p::Cbor::decode(fileBytes);
    if (!value || !value->isArray() || value->items().size() < 3) return fail(Failure::CorruptFile);
    const quint64 scheme = value->items()[2].isUInt() ? value->items()[2].toUInt() : 99;
    auto seed = std::make_shared<P2p::SecureBytes>(kSeedSize);
    if (!seed->isValid()) return fail(Failure::Crypto);

    // 合言葉なしの形は上で読んだ（ここに来るのは形の合わないファイル）
    if (scheme == 0) return fail(Failure::CorruptFile);

    P2p::CborCursor c(*value, "SBQ-IDENTITY", 8);
    const quint64 storedScheme = c.nextUInt(1);
    const quint64 opsLimit = c.nextUInt(0xFFFFFFFFULL);
    const quint64 memLimit = c.nextUInt(0xFFFFFFFFFFFFULL);
    const QByteArray salt = c.nextBytes(kSaltSize);
    const QByteArray nonce = c.nextBytes(kNonceSize);
    const QByteArray box = c.nextBytes(kBoxSize);
    if (!c.ok() || storedScheme != 1) return fail(Failure::CorruptFile);
    // 範囲外のパラメータは、鍵の導出を始める前に断る
    if (opsLimit < kMinOpsLimit || opsLimit > kMaxOpsLimit || memLimit < kMinMemLimitBytes
        || memLimit > kMaxMemLimitBytes) {
        return fail(Failure::CorruptFile);
    }
    const unsigned char* passPtr = (passphraseUtf8 && passphraseUtf8->isValid()) ? passphraseUtf8->data() : nullptr;
    const size_t passLen = (passphraseUtf8 && passphraseUtf8->isValid()) ? passphraseUtf8->size() : 0;
    const P2p::SecureBytes key = deriveKeyFromUtf8(passPtr, passLen, salt, opsLimit, memLimit);
    if (!key.isValid()) return fail(Failure::Crypto);
    const QByteArray aad = associatedData(opsLimit, memLimit, salt);
    unsigned long long seedLength = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            seed->data(), &seedLength, nullptr, reinterpret_cast<const unsigned char*>(box.constData()),
            static_cast<unsigned long long>(box.size()), reinterpret_cast<const unsigned char*>(aad.constData()),
            static_cast<unsigned long long>(aad.size()), reinterpret_cast<const unsigned char*>(nonce.constData()),
            key.data())
            != 0
        || seedLength != static_cast<unsigned long long>(kSeedSize)) {
        return fail(Failure::WrongPassphrase);
    }
    if (failure) *failure = Failure::None;
    return seed;
}
