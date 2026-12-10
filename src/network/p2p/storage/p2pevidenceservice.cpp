/// @file p2pevidenceservice.cpp
/// @brief P2P対局の証跡ファイルの検証キャッシュ・非同期一括検証・安全な書き出しの実装

#include "p2pevidenceservice.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include "boundedfile.h"

namespace {

struct VerifyRequest {
    QString path;
    qint64 size = -1;
    QDateTime modified;
};

} // namespace

P2pEvidenceService::P2pEvidenceService(QObject* parent)
    : QObject(parent)
{
    m_verifyRunner.connectFinished(this, &P2pEvidenceService::onBatchFinished);
}

P2pEvidenceService::~P2pEvidenceService()
{
    m_verifyRunner.cancel();
}

std::optional<P2p::EvidenceReport> P2pEvidenceService::verifyFile(const QString& path)
{
    QByteArray bytes;
    if (BoundedFile::read(path, P2p::Evidence::kMaxBytes, bytes) != BoundedFile::Result::Ok) return std::nullopt;
    return P2p::EvidenceVerifier::verify(bytes);
}

bool P2pEvidenceService::exportFile(const QString& sourcePath, const QString& targetPath)
{
    if (sourcePath.isEmpty() || targetPath.isEmpty()) return false;
    const QFileInfo sourceInfo(sourcePath);
    const QFileInfo targetInfo(targetPath);
    // 書き出し元・書き出し先ともにシンボリックリンクを拒否する（M1）
    if (sourceInfo.isSymLink() || targetInfo.isSymLink()) return false;
#ifdef Q_OS_UNIX
    struct stat targetSt {};
    if (::lstat(QFile::encodeName(targetPath).constData(), &targetSt) == 0 && !S_ISREG(targetSt.st_mode)) {
        return false;
    }
#endif
    // 書き出し先が元の証跡そのものなら、何もしない（消してから写すと、証跡を失う）
    if (targetInfo.exists() && targetInfo.canonicalFilePath() == sourceInfo.canonicalFilePath()) {
        return true;
    }
    // FIFO・過大ファイル・シンボリックリンク追従を防ぎつつ読み取る（M1）
    QByteArray bytes;
    if (BoundedFile::read(sourcePath, P2p::Evidence::kMaxBytes, bytes) != BoundedFile::Result::Ok) return false;
    // 一時ファイルに書いてから置き換える（失敗しても、書き出し先にあったファイルを壊さない）
    QSaveFile out(targetPath);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}

void P2pEvidenceService::syncAndVerify(const QList<P2pRecordStore::Entry>& entries)
{
    m_verifyRunner.cancel();
    // 証跡の検証は重いので、前に検証したときから変わった記録だけを別スレッドで検証し直す
    QHash<QString, VerifiedFile> seen;
    QList<VerifyRequest> pending;
    for (const P2pRecordStore::Entry& entry : entries) {
        const QFileInfo file(entry.evidencePath);
        const qint64 size = file.size();
        const QDateTime modified = file.lastModified();
        const auto it = m_verified.constFind(entry.evidencePath);
        if (it != m_verified.cend() && it->size == size && it->modified == modified) {
            seen.insert(entry.evidencePath, *it);
        } else {
            pending.append(VerifyRequest{entry.evidencePath, size, modified});
        }
    }
    m_verified = std::move(seen);

    if (pending.isEmpty()) return;
    m_verifyRunner.start(
        [pending = std::move(pending)](const CancelFlag& cancel) {
            QList<VerifyBatchItem> results;
            results.reserve(pending.size());
            for (const VerifyRequest& req : pending) {
                if (isCanceled(cancel)) break;
                results.append(VerifyBatchItem{req.path, VerifiedFile{req.size, req.modified, verifyFile(req.path)}});
            }
            return results;
        },
        []() { return QList<VerifyBatchItem>{}; });
}

void P2pEvidenceService::cancel()
{
    m_verifyRunner.cancel();
}

P2pEvidenceService::CachedVerification P2pEvidenceService::cached(const QString& evidencePath) const
{
    const auto it = m_verified.constFind(evidencePath);
    if (it == m_verified.cend()) return {};
    return CachedVerification{true, it->report};
}

void P2pEvidenceService::onBatchFinished()
{
    const std::optional<QList<VerifyBatchItem>> batch = m_verifyRunner.takeResult();
    if (!batch || batch->isEmpty()) return;
    for (const VerifyBatchItem& item : *batch) {
        m_verified.insert(item.path, item.verified);
    }
    emit verificationUpdated();
}
