#ifndef P2PIDENTITYCODEC_H
#define P2PIDENTITYCODEC_H

/// @file p2pidentitycodec.h
/// @brief プレイヤー鍵ファイルの暗号化・復号コーデック（Argon2id + XChaCha20-Poly1305 / 平文テンプレート）

#include <QByteArray>
#include <QString>

#include <memory>

#include "p2psignature.h"

namespace P2pIdentityCodec {

enum class Failure {
    None,
    WrongPassphrase,
    CorruptFile,
    Crypto,
};

/// 種のバイト数
inline constexpr int kSeedSize = 32;
/// 鍵ファイルの最大サイズ（バイト）
inline constexpr qint64 kMaxKeyFileBytes = 1024;
/// 新しく作るファイルの Argon2id パラメータ（libsodium の MODERATE）
inline constexpr quint64 kOpsLimit = 3;
inline constexpr quint64 kMemLimitBytes = 256ULL * 1024 * 1024;
/// 読むときに受け付ける範囲（細工したファイルで大量のメモリと時間を使わせない）
inline constexpr quint64 kMinOpsLimit = 1;
inline constexpr quint64 kMaxOpsLimit = 10;
inline constexpr quint64 kMinMemLimitBytes = 64ULL * 1024 * 1024;
inline constexpr quint64 kMaxMemLimitBytes = 1024ULL * 1024 * 1024;

/// 種から鍵のファイルを作る（passphrase が空なら暗号化しない形。GUI スレッドの外で呼べる）
QByteArray encryptFile(const P2p::SecureBytes& seed, const QString& passphrase, quint64 opsLimit,
                       quint64 memLimitBytes);
/// UTF-8 パスフレーズを SecureBytes で受け取る版（暗号化専用。passphraseUtf8 が空なら失敗）
QByteArray encryptFileWithSecret(const P2p::SecureBytes& seed, const P2p::SecureBytes& passphraseUtf8,
                                 quint64 opsLimit, quint64 memLimitBytes);

/// 鍵のファイルの中身を読んで鍵を取り出す（GUI スレッドの外で呼べる）
/// allowPlain が false のときは平文テンプレートを受理しない（Method::Passphrase へのダウングレード防止）
std::shared_ptr<P2p::SecureBytes> decryptFile(const QByteArray& fileBytes, const QString& passphrase,
                                              Failure* failure, bool allowPlain = true);
/// UTF-8 パスフレーズを SecureBytes で受け取る版
std::shared_ptr<P2p::SecureBytes> decryptFileWithSecret(const QByteArray& fileBytes,
                                                        const P2p::SecureBytes* passphraseUtf8,
                                                        Failure* failure, bool allowPlain = true);

} // namespace P2pIdentityCodec

#endif // P2PIDENTITYCODEC_H
