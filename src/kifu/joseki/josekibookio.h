#ifndef JOSEKIBOOKIO_H
#define JOSEKIBOOKIO_H

/// @file josekibookio.h
/// @brief 定跡コーデック共通の安全ファイル I/O・チャンク原子保存・リトルエンディアン変換・サイズ上限

#include "privatefileio.h"
#include "threadtypes.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QtEndian>

#include <cstddef>
#include <cstdint>
#include <optional>

/// 定跡ファイルのサイズ・エントリ数・I/O チャンク共通上限
namespace JosekiBookLimits {
inline constexpr qint64 kMaxBookBytes = 512LL * 1024 * 1024;
inline constexpr qint64 kMaxBookLineBytes = 1024LL * 1024;
inline constexpr qint64 kMaxBookPositions = 4'000'000;
inline constexpr qint64 kMaxBookMoves = 16'000'000;
inline constexpr qsizetype kMaxCommentChars = 4096;
inline constexpr int kMaxMovesPerPosition = 1024;
inline constexpr int kMaxMovesPerPositionOnTheFly = kMaxMovesPerPosition;
inline constexpr qint64 kReadChunkBytes = 4LL * 1024 * 1024;
inline constexpr qsizetype kSaveChunkBytes = 1 << 20;
inline constexpr std::size_t kOnTheFlyCacheCapacity = 1024;

/// 定跡ファイルのサイズ上限超過エラーメッセージ（翻訳コンテキスト: "JosekiBook"）
QString fileSizeExceededMessage(qint64 maxBytes, const QString &filePath);

/// 定跡ファイルの1行長上限超過エラーメッセージ（翻訳コンテキスト: "JosekiBook"）
QString lineSizeExceededMessage(qint64 maxLineBytes, const QString &filePath);

/// 定跡ファイルの登録数上限超過エラーメッセージ（翻訳コンテキスト: "JosekiBook"）
QString entryLimitExceededMessage(const QString &filePath);
} // namespace JosekiBookLimits

/// 通常のファイルだけを安全に読み取り専用で開くヘルパ（FIFO・デバイス・TOCTOU 対策）
namespace JosekiRegularFile {

/// 通常ファイルを読み取り専用で開く。maxBytes > 0 のときはサイズ上限を強制し、maxBytes <= 0 は上限なし
bool openReadOnly(const QString &filePath, qint64 maxBytes, QFile &file, qint64 &outSize,
                  QString *errorMessage = nullptr);

/// 現在位置から正確に length バイト読み込む
bool readExact(QFile &file, char *dest, qint64 length);

/// ファイル先頭から offset バイト目の位置から正確に length バイト読み込む
bool readExactAt(QFile &file, qint64 offset, char *dest, qint64 length);

/// 通常ファイルを上限 maxBytes 以内で全量読み込む（キャンセル対応）
bool readBounded(const QString &filePath, qint64 maxBytes, const CancelFlag &cancel, QByteArray &out,
                 bool &canceled, QString &errorMessage, const QString &readErrorMessage = QString());

/// ファイルサイズを調べる（通常ファイルでない・開けない場合は std::nullopt）
std::optional<qint64> regularFileSize(const QString &filePath);

} // namespace JosekiRegularFile

/// QtEndian ベースのリトルエンディアン読み書きヘルパ
namespace JosekiBinary {

inline std::uint16_t readU16Le(const unsigned char *p) noexcept
{
    return qFromLittleEndian<quint16>(p);
}

inline std::int16_t readI16Le(const unsigned char *p) noexcept
{
    return qFromLittleEndian<qint16>(p);
}

inline std::int32_t readI32Le(const unsigned char *p) noexcept
{
    return qFromLittleEndian<qint32>(p);
}

inline std::uint64_t readU64Le(const unsigned char *p) noexcept
{
    return qFromLittleEndian<quint64>(p);
}

inline void appendU16Le(QByteArray &out, std::uint16_t value)
{
    char buf[2];
    qToLittleEndian<quint16>(value, buf);
    out.append(buf, sizeof(buf));
}

inline void appendI16Le(QByteArray &out, std::int16_t value)
{
    char buf[2];
    qToLittleEndian<qint16>(value, buf);
    out.append(buf, sizeof(buf));
}

inline void appendU64Le(QByteArray &out, std::uint64_t value)
{
    char buf[8];
    qToLittleEndian<quint64>(value, buf);
    out.append(buf, sizeof(buf));
}

} // namespace JosekiBinary

/**
 * @brief 1MB チャンクフラッシュ・キャンセル検査・QSaveFile 原子的コミットを統一する保存ライタ
 */
class ChunkedSaveFileWriter
{
public:
    ChunkedSaveFileWriter(const QString &filePath, const CancelFlag &cancel);

    bool open(QIODevice::OpenMode mode = QIODevice::WriteOnly);

    QByteArray &buffer() { return m_buffer; }

    /// バッファがチャンク閾値以上であればファイルへフラッシュする
    bool flushIfNeeded();
    /// バッファを強制フラッシュする
    bool flush();
    /// 残りのデータをフラッシュして原子的にコミットする
    bool commit();
    /// 書き込みを取り消してキャンセル済みにする
    void cancel();

    bool isCanceled() const { return m_canceled; }
    const QString &errorMessage() const { return m_errorMessage; }

private:
    QString m_filePath;
    CancelFlag m_cancel;
    PrivateFileIO::AtomicRegularFileWriter m_file;
    QByteArray m_buffer;
    QString m_errorMessage;
    bool m_canceled = false;
};

#endif // JOSEKIBOOKIO_H
