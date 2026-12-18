/// @file p2precordstore.cpp
/// @brief P2P対局の保存先の実装

#include "p2precordstore.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "logcategories.h"
#include "p2pownerfile.h"
#include "p2precordkinds.h"
#include "privatefileio.h"

namespace {

using P2p::CborValue;

constexpr int kChecksumBytes = 4;
/// 履歴の情報のファイルの上限
constexpr qint64 kMaxInfoBytes = 4096;

QByteArray checksumOf(const QByteArray& payload)
{
    return P2p::Cbor::sha256(payload).left(kChecksumBytes);
}

QByteArray bigEndian32(quint32 value)
{
    QByteArray out(4, '\0');
    for (int i = 0; i < 4; ++i) out[i] = static_cast<char>((value >> (24 - 8 * i)) & 0xFFu);
    return out;
}

quint32 readBigEndian32(const QByteArray& bytes, qsizetype offset)
{
    quint32 value = 0;
    for (int i = 0; i < 4; ++i) value = (value << 8) | static_cast<quint8>(bytes.at(offset + i));
    return value;
}

bool syncToDisk(QFile& file)
{
    if (!file.flush()) return false;
#ifdef Q_OS_WIN
    return _commit(file.handle()) == 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}

QByteArray infoBytes(const P2pHistoryInfo& info)
{
    return P2p::Cbor::encode(CborValue::array({CborValue::text("SBQ-HISTORY"), CborValue::uint(1),
                                               CborValue::uint(info.mySide), CborValue::text(info.opponentDisplayName),
                                               CborValue::text(P2p::settlementName(info.settlement)), CborValue::uint(info.endedAt),
                                               CborValue::text("")}));   // 予約の欄（P2pHistoryInfo の説明）
}

std::optional<P2pHistoryInfo> parseInfo(const QByteArray& bytes)
{
    const std::optional<CborValue> value = P2p::Cbor::decode(bytes);
    if (!value) return std::nullopt;
    P2p::CborCursor c(*value, "SBQ-HISTORY", 7);
    P2pHistoryInfo info;
    info.mySide = static_cast<quint8>(c.nextUInt(P2p::kSideWhite));
    info.opponentDisplayName = c.nextUtf8(96);
    info.settlement = P2p::settlementFromName(QString::fromLatin1(c.nextAscii(64))).value_or(P2p::Settlement::None);
    info.endedAt = c.nextUInt(0xFFFFFFFFFFULL);
    (void)c.nextUtf8(4096);   // 予約の欄は、形だけ確かめて読み捨てる
    if (!c.ok() || (info.mySide != P2p::kSideBlack && info.mySide != P2p::kSideWhite)) return std::nullopt;
    return info;
}

} // namespace

// ---------------------------------------------------------------- P2pJournal

bool P2pJournal::open(const QString& path)
{
    m_path = path;
    m_file.setFileName(path);
#ifndef Q_OS_WIN
    // シンボリックリンク追従・FIFO ブロック・他ユーザ所有ファイルへの追記を防ぐ（M1）
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()) {
        ::close(fd);
        return false;
    }
    if (::fchmod(fd, 0600) != 0) {
        ::close(fd);
        return false;
    }
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) != 0) {
        ::close(fd);
        return false;
    }
    if (!m_file.open(fd, QIODevice::WriteOnly | QIODevice::Append, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
    return true;
#else
    // Windows でもリパースポイントを拒否し、作成時から保護付き Owner-Only NTFS DACL を適用する（L3）
    if (!PrivateFileIO::isNonSymlinkRegularOrAbsent(path)
        || !PrivateFileIO::precreateOwnerOnlyFileIfAbsent(path)) {
        return false;
    }
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    if (!PrivateFileIO::restrictFileToOwner(path)) {
        m_file.close();
        return false;
    }
    return true;
#endif
}

bool P2pJournal::append(const CborValue& record)
{
    if (!m_file.isOpen()) return false;
    const QByteArray payload = P2p::Cbor::encode(record);
    if (m_file.size() + payload.size() + 8 > kMaxBytes) return false;
    QByteArray bytes = bigEndian32(static_cast<quint32>(payload.size()));
    bytes.append(checksumOf(payload));
    bytes.append(payload);
    if (m_file.write(bytes) != bytes.size()) return false;
    // 相手から受けた制御メッセージは、OS へ渡すだけにして、次に同期する件と一緒に同期する（同期はファイル全体に効く）
    if (!P2p::RecordKinds::needsImmediateSync(record)) return m_file.flush();
    return syncToDisk(m_file);
}

std::vector<CborValue> P2pJournal::readAll(const QString& path)
{
    std::vector<CborValue> records;
    const std::optional<QByteArray> loaded = P2pOwnerFile::readRegularOwnerFile(path, kMaxBytes);
    if (!loaded) return records;
    const QByteArray& data = *loaded;
    qsizetype pos = 0;
    while (data.size() - pos >= 8) {
        const quint32 length = readBigEndian32(data, pos);
        if (length == 0 || static_cast<qint64>(length) > kMaxBytes || data.size() - pos - 8 < static_cast<qsizetype>(length)) break;
        const QByteArray checksum = data.mid(pos + 4, kChecksumBytes);
        const QByteArray payload = data.mid(pos + 8, static_cast<qsizetype>(length));
        if (checksumOf(payload) != checksum) break;
        std::optional<CborValue> value = P2p::Cbor::decode(payload);
        if (!value) break;
        records.push_back(std::move(*value));
        pos += 8 + static_cast<qsizetype>(length);
    }
    return records;
}

// ---------------------------------------------------------------- P2pRecordStore

P2pRecordStore::P2pRecordStore(const QString& root)
    : m_root(root)
{
}

QString P2pRecordStore::journalDirectory() const
{
    return QDir(m_root).filePath(QStringLiteral("journal"));
}

QString P2pRecordStore::evidenceDirectory() const
{
    return QDir(m_root).filePath(QStringLiteral("evidence"));
}

bool P2pRecordStore::ensureDirectory(const QString& path) const
{
    return P2pOwnerFile::ensureDirectory(m_root) && P2pOwnerFile::ensureDirectory(path);
}

std::unique_ptr<P2pJournal> P2pRecordStore::createJournal(const QByteArray& gameId)
{
    if (!ensureDirectory(journalDirectory())) return nullptr;
    auto journal = std::make_unique<P2pJournal>();
    const QString path = QDir(journalDirectory()).filePath(QString::fromLatin1(gameId.toHex()) + QStringLiteral(".journal"));
    if (!journal->open(path)) return nullptr;
    return journal;
}

QString P2pRecordStore::saveEvidence(const P2p::Evidence& evidence, const P2pHistoryInfo& info, bool keepJournal)
{
    if (!ensureDirectory(evidenceDirectory())) return QString();
    const QString base = QString::fromLatin1(evidence.gameId().toHex());
    const QString path = QDir(evidenceDirectory()).filePath(base + QStringLiteral(".") + QLatin1String(P2p::Evidence::kSuffix));
    if (!P2pOwnerFile::writeAtomically(path, evidence.encode())) return QString();
    if (!P2pOwnerFile::writeAtomically(QDir(evidenceDirectory()).filePath(base + QStringLiteral(".info")), infoBytes(info))) {
        // .info 書込失敗時は孤立した .sbqe を回収して状態不整合を残さない（L3）
        P2pOwnerFile::scrubAndRemove(path);
        return QString();
    }
    if (!keepJournal) {
        P2pOwnerFile::scrubAndRemove(QDir(journalDirectory()).filePath(base + QStringLiteral(".journal")));
    }
    return path;
}

int P2pRecordStore::recoverJournals()
{
    int recovered = 0;
    const QDir dir(journalDirectory());
    const QStringList files = dir.entryList({QStringLiteral("*.journal")}, QDir::Files);
    for (const QString& name : files) {
        const QString path = dir.filePath(name);
        const std::optional<P2p::JournalReplay> replay = P2p::RecordKinds::replay(P2pJournal::readAll(path));
        if (!replay) continue;
        P2pHistoryInfo info;
        info.mySide = replay->mySide;
        info.opponentDisplayName = replay->opponentDisplayName;
        info.settlement = replay->settlement.value_or(P2p::Settlement::Interrupted);
        info.endedAt = static_cast<quint64>(QFileInfo(path).lastModified().toSecsSinceEpoch());
        if (!saveEvidence(replay->evidence, info, replay->hasConflictProof).isEmpty()) ++recovered;
    }
    if (recovered > 0) qCInfo(lcGame) << "P2P: recovered" << recovered << "journal(s) as unconfirmed records";
    return recovered;
}

QList<P2pRecordStore::Entry> P2pRecordStore::history() const
{
    QList<Entry> entries;
    const QDir dir(evidenceDirectory());
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.") + QLatin1String(P2p::Evidence::kSuffix)}, QDir::Files, QDir::Time);
    for (const QFileInfo& file : files) {
        Entry entry;
        entry.gameId = QByteArray::fromHex(file.completeBaseName().toLatin1());
        if (entry.gameId.size() != P2p::kHashSize) continue;
        entry.evidencePath = file.absoluteFilePath();
        const QString infoPath = dir.filePath(file.completeBaseName() + QStringLiteral(".info"));
        if (const std::optional<QByteArray> rawInfo = P2pOwnerFile::readRegularOwnerFile(infoPath, kMaxInfoBytes)) {
            if (const std::optional<P2pHistoryInfo> info = parseInfo(*rawInfo)) entry.info = *info;
        }
        entry.hasJournal = QFile::exists(QDir(journalDirectory()).filePath(file.completeBaseName() + QStringLiteral(".journal")));
        entries.append(entry);
    }
    return entries;
}

bool P2pRecordStore::removeRecord(const QByteArray& gameId)
{
    const QString base = QString::fromLatin1(gameId.toHex());
    bool ok = true;
    for (const QString& path : {QDir(evidenceDirectory()).filePath(base + QStringLiteral(".") + QLatin1String(P2p::Evidence::kSuffix)),
                                QDir(evidenceDirectory()).filePath(base + QStringLiteral(".info")),
                                QDir(journalDirectory()).filePath(base + QStringLiteral(".journal"))}) {
        const QFileInfo fi(path);
        if (fi.exists() || fi.isSymLink()) {
            P2pOwnerFile::scrubAndRemove(path);
            const QFileInfo after(path);
            if (after.exists() || after.isSymLink()) ok = false;
        }
    }
    return ok;
}

qint64 P2pRecordStore::totalBytes() const
{
    qint64 total = 0;
    QDirIterator it(m_root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        if (info.isSymLink()) continue;
        total += info.size();
    }
    return total;
}
