/// @file josekibooksession.cpp
/// @brief 開いている定跡ファイルの状態と非同期の読み書きの実装

#include "josekibooksession.h"

#include "josekisettings.h"

#include <QFileInfo>
#include <QPromise>
#include <QSet>

#include <utility>

namespace {

using SessionJobPayload =
    std::variant<JosekiLoadResult, JosekiSaveResult, JosekiBookMergeResult, JosekiImport::Result>;
using SessionJobResult = std::shared_ptr<SessionJobPayload>;

SessionJobResult runMergeBookFile(JosekiBook book, const QString &filePath, JosekiBook::MergeOptions options,
                                  const CancelFlag &cancel)
{
    JosekiBookMergeResult result;
    const JosekiLoadResult loaded = JosekiBookFile::loadInMemory(filePath, cancel);
    if (loaded.canceled) {
        result.canceled = true;
        return std::make_shared<SessionJobPayload>(std::move(result));
    }
    if (!loaded.success) {
        result.errorMessage = loaded.errorMessage;
        return std::make_shared<SessionJobPayload>(std::move(result));
    }
    result.stats = book.mergeFrom(loaded.book, options, cancel);
    if (isCanceled(cancel)) {
        result.canceled = true;
        return std::make_shared<SessionJobPayload>(std::move(result));
    }
    result.book = std::move(book);
    result.success = true;
    return std::make_shared<SessionJobPayload>(std::move(result));
}

void runImportJob(QPromise<SessionJobResult> &promise, const QStringList &paths, const JosekiImport::Options &options,
                  const CancelFlag &cancel)
{
    const QStringList files = JosekiImport::expandPaths(paths);
    promise.setProgressRange(0, static_cast<int>(files.size()));
    JosekiImport::Result result = JosekiImport::collect(files, options, [&promise, &cancel](int done) {
        promise.setProgressValue(done);
        return !promise.isCanceled() && !isCanceled(cancel);
    });
    promise.addResult(std::make_shared<SessionJobPayload>(std::move(result)));
}

/// エンジン PV 登録ポリシー: 既存手なら頻度・コメントを維持し、1手PVなら予想応手も維持する
struct EnginePvPatch {
    JosekiMove move;
    JosekiBook::NextMoveUpdate nextUpdate = JosekiBook::NextMoveUpdate::Keep;
    bool isUpdate = false;
};

EnginePvPatch buildEnginePvPatch(const QList<JosekiMove> &existingMoves, const QStringList &pv,
                                 const UsiScore &score, int depth)
{
    EnginePvPatch patch;
    patch.move.move = pv.constFirst();
    if (pv.size() > 1) {
        patch.move.nextMove = pv.at(1);
        patch.nextUpdate = JosekiBook::NextMoveUpdate::Replace;
    }
    patch.move.value = JosekiBookSession::valueOf(score);
    patch.move.depth = qMax(depth, 0);

    for (const JosekiMove &current : existingMoves) {
        if (current.move != patch.move.move) continue;
        patch.move.frequency = current.frequency;
        patch.move.comment = current.comment;
        patch.isUpdate = true;
        return patch;
    }
    patch.move.frequency = 1;
    return patch;
}

} // namespace

// ============================================================
// JosekiBookSession::HistoryStore
// ============================================================

QString JosekiBookSession::HistoryStore::lastFilePath(const QString &currentFilePath) const
{
    const QStringList &recent = m_recentFiles.files();
    if (!m_deferredLoadPath.isEmpty()) return m_deferredLoadPath;
    if (!currentFilePath.isEmpty()) return recent.contains(currentFilePath) ? currentFilePath : QString();
    return recent.contains(m_restoredLastFilePath) ? m_restoredLastFilePath : QString();
}

void JosekiBookSession::HistoryStore::addRecent(const QString &filePath, const QString &currentFilePath)
{
    m_recentFiles.add(filePath);
    save(currentFilePath);
}

bool JosekiBookSession::HistoryStore::removeRecent(const QString &filePath, const QString &currentFilePath,
                                                   bool &deferredCleared)
{
    deferredCleared = false;
    if (!m_recentFiles.remove(filePath)) return false;
    if (filePath == m_deferredLoadPath) {
        m_deferredLoadPath.clear();
        deferredCleared = true;
    }
    save(currentFilePath);
    return true;
}

void JosekiBookSession::HistoryStore::clearRecent(const QString &currentFilePath, bool &deferredCleared)
{
    m_recentFiles.clear();
    deferredCleared = !m_deferredLoadPath.isEmpty();
    m_deferredLoadPath.clear();
    save(currentFilePath);
}

void JosekiBookSession::HistoryStore::restore(const QStringList &recentFiles, const QString &lastFilePath,
                                              bool deferLoad, const QString &currentFilePath, bool &deferredSet)
{
    deferredSet = false;
    m_recentFiles.setFiles(recentFiles);
    m_restoredLastFilePath = lastFilePath;
    if (deferLoad && !lastFilePath.isEmpty() && m_recentFiles.files().contains(lastFilePath)
        && QFileInfo::exists(lastFilePath)) {
        m_deferredLoadPath = lastFilePath;
        deferredSet = true;
    }
    save(currentFilePath);
}

QString JosekiBookSession::HistoryStore::takeDeferredPath()
{
    return std::exchange(m_deferredLoadPath, QString());
}

bool JosekiBookSession::HistoryStore::clearDeferred(const QString &currentFilePath)
{
    if (m_deferredLoadPath.isEmpty()) return false;
    m_deferredLoadPath.clear();
    save(currentFilePath);
    return true;
}

void JosekiBookSession::HistoryStore::save(const QString &currentFilePath) const
{
    JosekiSettings::josekiWindowRecentFiles.set(m_recentFiles.files());
    JosekiSettings::josekiWindowLastFilePath.set(lastFilePath(currentFilePath));
}

// ============================================================
// JosekiBookSession ライフサイクル
// ============================================================

JosekiBookSession::JosekiBookSession(QObject *parent)
    : QObject(parent)
{
    m_runner.connectProgressRange(this, &JosekiBookSession::onProgressRangeChanged);
    m_runner.connectProgressValue(this, &JosekiBookSession::onProgressValueChanged);
    m_runner.connectFinished(this, &JosekiBookSession::onJobFinished);
}

JosekiBookSession::~JosekiBookSession()
{
    m_runner.cancelAndWait();
}

const JosekiBookSource *JosekiBookSession::readOnlySource() const
{
    const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage);
    return src ? src->get() : nullptr;
}

void JosekiBookSession::setEditableBook(JosekiBook book)
{
    m_storage.emplace<JosekiBook>(std::move(book));
}

void JosekiBookSession::setReadOnlySource(std::shared_ptr<const JosekiBookSource> source)
{
    if (source) {
        m_storage.emplace<std::shared_ptr<const JosekiBookSource>>(std::move(source));
    } else {
        m_storage.emplace<JosekiBook>();
    }
}

bool JosekiBookSession::isEmpty() const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->isEmpty();
    return std::get<JosekiBook>(m_storage).isEmpty();
}

std::optional<int> JosekiBookSession::knownPositionCount() const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->positionCount();
    return std::get<JosekiBook>(m_storage).positionCount();
}

QList<JosekiMove> JosekiBookSession::movesAt(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->movesAt(sfen);
    return std::get<JosekiBook>(m_storage).movesAt(sfen);
}

QString JosekiBookSession::registeredSfen(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->registeredSfen(sfen);
    return std::get<JosekiBook>(m_storage).registeredSfen(sfen);
}

QList<int> JosekiBookSession::registeredPlies(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->registeredPlies(sfen);
    return std::get<JosekiBook>(m_storage).registeredPlies(sfen);
}

JosekiPositionLookup JosekiBookSession::lookupPosition(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->lookupPosition(sfen);
    return std::get<JosekiBook>(m_storage).lookupPosition(sfen);
}

bool JosekiBookSession::hasPosition(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->contains(sfen);
    return std::get<JosekiBook>(m_storage).contains(sfen);
}

bool JosekiBookSession::hasMove(const QString &sfen, const QString &usiMove) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->hasMove(sfen, usiMove);
    return std::get<JosekiBook>(m_storage).hasMove(sfen, usiMove);
}

QString JosekiBookSession::leadingMove(const QString &sfen) const
{
    if (const JosekiBookSource *src = readOnlySource()) return src->leadingMove(sfen);
    return std::get<JosekiBook>(m_storage).leadingMove(sfen);
}

JosekiBookView JosekiBookSession::snapshot() const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return JosekiBookView(*src);
    }
    return JosekiBookView(std::get<JosekiBook>(m_storage));
}

void JosekiBookSession::onProgressRangeChanged(int minimum, int maximum)
{
    if (m_activity == Activity::Importing) emit importRangeChanged(minimum, maximum);
}

void JosekiBookSession::onProgressValueChanged(int value)
{
    if (m_activity == Activity::Importing) emit importProgressChanged(value);
}

JosekiCapabilities JosekiBookSession::usedCapabilities() const
{
    const JosekiBook *book = editableBook();
    return book ? book->usedCapabilities() : JosekiCapabilities{};
}

// ============================================================
// 定跡データの変更・元に戻す（Undo）
// ============================================================

void JosekiBookSession::clearUndoHistory()
{
    if (m_undo.clear()) emit undoAvailabilityChanged();
}

void JosekiBookSession::beginUndoGroup(const QString &description)
{
    m_undo.beginGroup(description);
}

void JosekiBookSession::endUndoGroup()
{
    const JosekiBookUndoHistory::GroupEndResult result = m_undo.endGroup();
    if (result.pushedUndo) emit undoAvailabilityChanged();
    if (result.hadChanges) {
        setModified(true);
        emit contentChanged();
    }
}

bool JosekiBookSession::undo()
{
    JosekiBook *book = editableBook();
    if (!canUndo() || !book || !m_undo.undo(*book)) return false;
    setModified(!m_undo.isAtSavedDepth());
    emit undoAvailabilityChanged();
    emit contentChanged();
    return true;
}

void JosekiBookSession::commitPositionChange(JosekiBook::PositionSnapshot before, const QString &description)
{
    const JosekiBook *book = editableBook();
    if (!book) return;
    if (m_undo.recordPositionChange(std::move(before), description, *book)) {
        emit undoAvailabilityChanged();
    }
    if (m_undo.inGroup()) return;
    setModified(true);
    emit contentChanged();
}

bool JosekiBookSession::addMove(const QString &sfen, const JosekiMove &move)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    const bool existed = book->hasMove(sfen, move.move);
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    book->putMove(sfen, move);
    commitPositionChange(std::move(before), existed ? tr("定跡手の上書き") : tr("定跡手の追加"));
    return true;
}

bool JosekiBookSession::updateMove(const QString &sfen, const JosekiMove &move, JosekiBook::NextMoveUpdate next)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    if (!book->updateMove(sfen, move, next)) return false;
    commitPositionChange(std::move(before), tr("定跡手の編集"));
    return true;
}

bool JosekiBookSession::removeMove(const QString &sfen, const QString &usiMove)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    if (!book->removeMove(sfen, usiMove)) return false;
    commitPositionChange(std::move(before), tr("定跡手の削除"));
    return true;
}

bool JosekiBookSession::moveMoveTo(const QString &sfen, const QString &usiMove, int index)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    if (!book->moveTo(sfen, usiMove, index)) return false;
    commitPositionChange(std::move(before), tr("定跡手の並べ替え"));
    return true;
}

bool JosekiBookSession::sortMoves(const QString &sfen, JosekiBook::SortKey key)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    if (!book->sortMoves(sfen, key)) return false;
    commitPositionChange(std::move(before), tr("定跡手のソート"));
    return true;
}

JosekiBookSession::ImportStats JosekiBookSession::importMoves(const QList<JosekiImport::Move> &moves)
{
    ImportStats stats;
    JosekiBook *book = editableBook();
    if (!canEdit() || !book || moves.isEmpty()) return stats;

    QSet<QByteArray> seenKeys;
    QList<JosekiBook::PositionSnapshot> snapshots;
    bool useFullSnapshot = false;
    for (const JosekiImport::Move &move : moves) {
        const QByteArray key = JosekiBook::positionKeyOf(move.sfen);
        if (seenKeys.contains(key)) continue;
        seenKeys.insert(key);
        if (seenKeys.size() > JosekiBookUndoHistory::kMaxDiffSnapshotPositions) {
            useFullSnapshot = true;
            snapshots.clear();
            break;
        }
        snapshots.append(book->takePositionSnapshot(move.sfen));
    }
    std::optional<JosekiBook> fullBefore;
    if (useFullSnapshot) fullBefore = *book;

    for (const JosekiImport::Move &move : moves) {
        if (book->addPlayedMove(move.sfen, move.usiMove, move.count, move.comment)) ++stats.added;
        else ++stats.updated;
    }
    if (useFullSnapshot) m_undo.pushFullSnapshot(tr("棋譜からの登録"), std::move(*fullBefore));
    else m_undo.pushDiffSnapshots(tr("棋譜からの登録"), std::move(snapshots));
    emit undoAvailabilityChanged();
    setModified(true);
    emit contentChanged();
    return stats;
}

int JosekiBookSession::valueOf(const UsiScore &score)
{
    constexpr int kMate = 32000;
    if (score.isCp()) return score.value;
    if (!score.isMate()) return 0;
    const qint64 rawPlies = score.mateCountKnown ? qAbs(static_cast<qint64>(score.value)) : 0;
    const int plies = static_cast<int>(qMin<qint64>(rawPlies, kMate));
    return score.mateWin ? kMate - plies : -(kMate - plies);
}

JosekiBookSession::EngineRegistration JosekiBookSession::registerEnginePv(const QString &sfen, const QStringList &pv,
                                                                          const UsiScore &score, int depth)
{
    JosekiBook *book = editableBook();
    if (!canEdit() || !book || sfen.isEmpty() || pv.isEmpty() || pv.constFirst().isEmpty()) {
        return EngineRegistration::Invalid;
    }
    const EnginePvPatch patch = buildEnginePvPatch(book->movesAt(sfen), pv, score, depth);
    JosekiBook::PositionSnapshot before = book->takePositionSnapshot(sfen);
    if (patch.isUpdate) {
        if (!book->updateMove(sfen, patch.move, patch.nextUpdate)) return EngineRegistration::Invalid;
        commitPositionChange(std::move(before), tr("読み筋の登録"));
        return EngineRegistration::Updated;
    }
    book->putMove(sfen, patch.move);
    commitPositionChange(std::move(before), tr("読み筋の登録"));
    return EngineRegistration::Added;
}

// ============================================================
// 最近使ったファイル
// ============================================================

void JosekiBookSession::addRecentFile(const QString &filePath)
{
    m_history.addRecent(filePath, m_filePath);
    emit recentFilesChanged();
}

void JosekiBookSession::removeRecentFile(const QString &filePath)
{
    bool deferredCleared = false;
    if (!m_history.removeRecent(filePath, m_filePath, deferredCleared)) return;
    if (deferredCleared) emit deferredLoadChanged();
    emit recentFilesChanged();
}

void JosekiBookSession::clearRecentFiles()
{
    bool deferredCleared = false;
    m_history.clearRecent(m_filePath, deferredCleared);
    if (deferredCleared) emit deferredLoadChanged();
    emit recentFilesChanged();
}

void JosekiBookSession::restore(const QStringList &recentFiles, const QString &lastFilePath, bool deferLoad)
{
    bool deferredSet = false;
    m_history.restore(recentFiles, lastFilePath, deferLoad, m_filePath, deferredSet);
    if (deferredSet) emit deferredLoadChanged();
    emit recentFilesChanged();
}

void JosekiBookSession::restoreSaved()
{
    restore(JosekiSettings::josekiWindowRecentFiles(), JosekiSettings::josekiWindowLastFilePath(), autoLoadEnabled());
}

bool JosekiBookSession::autoLoadEnabled() const
{
    return JosekiSettings::josekiWindowAutoLoadEnabled();
}

void JosekiBookSession::setAutoLoadEnabled(bool enabled)
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(enabled);
}

void JosekiBookSession::startDeferredLoad()
{
    if (m_history.deferredLoadPath().isEmpty() || isBusy()) return;
    const QString filePath = m_history.takeDeferredPath();
    emit deferredLoadChanged();
    startLoad(filePath);
}

void JosekiBookSession::cancelDeferredLoad()
{
    if (m_history.clearDeferred(m_filePath)) emit deferredLoadChanged();
}

// ============================================================
// ファイル操作・非同期実行
// ============================================================

void JosekiBookSession::newBook()
{
    if (isBusy()) return;
    cancelDeferredLoad();
    const bool wasReadOnly = isReadOnly();
    setEditableBook(JosekiBook{});
    clearUndoHistory();
    m_filePath.clear();
    setModified(false);
    m_history.save(m_filePath);
    if (wasReadOnly) emit readOnlyChanged(false);
    emit filePathChanged();
    emit contentChanged();
}

void JosekiBookSession::markSaved(const QString &filePath)
{
    cancelDeferredLoad();
    const bool changed = m_filePath != filePath;
    m_filePath = filePath;
    m_undo.markSaved();
    addRecentFile(filePath);
    setModified(false);
    if (changed) emit filePathChanged();
}

void JosekiBookSession::setModified(bool modified)
{
    m_modified = modified;
    emit modifiedChanged(modified);
}

void JosekiBookSession::setActivity(Activity activity)
{
    const bool wasBusy = isBusy();
    m_activity = activity;
    if (wasBusy != isBusy()) {
        emit busyChanged(isBusy());
        if (!m_undo.isEmpty()) emit undoAvailabilityChanged();
    }
}

bool JosekiBookSession::save(const QString &filePath, QString *errorMessage)
{
    const JosekiBook *book = editableBook();
    if (isBusy() || !book) {
        if (isReadOnly() && errorMessage) {
            *errorMessage = tr("読み取り専用の定跡ファイルは保存できません。");
        }
        return false;
    }
    const JosekiSaveResult result = JosekiBookFile::save(filePath, *book);
    if (!result.success) {
        if (errorMessage) *errorMessage = result.errorMessage;
        return false;
    }
    markSaved(filePath);
    return true;
}

bool JosekiBookSession::startMergeBook(const QString &filePath, const JosekiBook::MergeOptions &options)
{
    const JosekiBook *book = editableBook();
    if (!canEdit() || !book) return false;
    m_pendingFilePath = filePath;
    setActivity(Activity::Merging);
    const JosekiBook copy = *book;
    m_runner.start(
        [copy, filePath, options](const CancelFlag &cancel) {
            return runMergeBookFile(copy, filePath, options, cancel);
        },
        []() { return std::make_shared<SessionJobPayload>(JosekiBookMergeResult{}); });
    return true;
}

bool JosekiBookSession::startImport(const QStringList &paths, const JosekiImport::Options &options)
{
    if (!canEdit()) return false;
    m_pendingFilePath.clear();
    setActivity(Activity::Importing);
    m_runner.startWithProgress(
        [paths, options](QPromise<JobResult> &promise, const CancelFlag &cancel) {
            runImportJob(promise, paths, options, cancel);
        },
        []() { return std::make_shared<SessionJobPayload>(JosekiImport::Result{}); });
    return true;
}

void JosekiBookSession::cancelImport()
{
    if (m_activity != Activity::Importing) return;
    m_runner.requestStop();
}

void JosekiBookSession::cancelImportAndWait()
{
    if (m_activity != Activity::Importing) return;
    m_runner.requestStopAndWait();
}

bool JosekiBookSession::startLoad(const QString &filePath)
{
    if (isBusy()) return false;
    cancelDeferredLoad();
    m_pendingFilePath = filePath;
    setActivity(Activity::Loading);
    m_runner.start(
        [filePath](const CancelFlag &cancel) {
            return std::make_shared<SessionJobPayload>(JosekiBookFile::load(filePath, cancel));
        },
        []() { return std::make_shared<SessionJobPayload>(JosekiLoadResult{}); });
    return true;
}

bool JosekiBookSession::startSave(const QString &filePath)
{
    const JosekiBook *book = editableBook();
    if (isBusy() || !book) return false;
    m_pendingFilePath = filePath;
    setActivity(Activity::Saving);
    const JosekiBook copy = *book;
    m_runner.start(
        [filePath, copy](const CancelFlag &cancel) {
            return std::make_shared<SessionJobPayload>(JosekiBookFile::save(filePath, copy, cancel));
        },
        []() { return std::make_shared<SessionJobPayload>(JosekiSaveResult{}); });
    return true;
}

void JosekiBookSession::onJobFinished()
{
    if (!m_runner.isActiveGenerationFinished()) return;
    const Activity finishedActivity = m_activity;
    const QString filePath = std::exchange(m_pendingFilePath, QString());
    const bool watcherCanceled = m_runner.wasWatcherCanceled();
    const std::optional<JobResult> taken = m_runner.takeResult();
    setActivity(Activity::Idle);

    if (watcherCanceled || !taken || !(*taken)) {
        if (finishedActivity == Activity::Importing) finishImport(JosekiImport::Result{}, true);
        return;
    }

    std::visit(
        [this, &filePath](auto &&payload) {
            using T = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<T, JosekiLoadResult>) {
                finishLoad(std::move(payload), filePath);
            } else if constexpr (std::is_same_v<T, JosekiSaveResult>) {
                finishSave(payload, filePath);
            } else if constexpr (std::is_same_v<T, JosekiBookMergeResult>) {
                finishMergeBook(std::move(payload), filePath);
            } else if constexpr (std::is_same_v<T, JosekiImport::Result>) {
                finishImport(std::move(payload), false);
            }
        },
        std::move(**taken));
}

void JosekiBookSession::finishImport(JosekiImport::Result result, bool watcherCanceled)
{
    result.canceled = result.canceled || watcherCanceled;
    const ImportStats stats = result.canceled ? ImportStats{} : importMoves(result.moves);
    emit importFinished(result, stats);
}

void JosekiBookSession::finishMergeBook(JosekiBookMergeResult result, const QString &filePath)
{
    if (result.canceled) return;
    if (!result.success) {
        emit bookMergeFailed(result.errorMessage);
        return;
    }
    JosekiBook *book = editableBook();
    if (!book) return;
    JosekiBook previous = std::move(*book);
    setEditableBook(std::move(result.book));
    m_undo.pushFullSnapshot(tr("定跡ファイルのマージ"), std::move(previous));
    emit undoAvailabilityChanged();
    setModified(true);
    emit contentChanged();
    emit bookMerged(filePath, result.stats);
}

void JosekiBookSession::finishLoad(JosekiLoadResult result, const QString &filePath)
{
    if (result.canceled) return;
    if (!result.success) {
        emit loadFailed(result.errorMessage);
        return;
    }
    const bool wasReadOnly = isReadOnly();
    clearUndoHistory();
    if (result.readOnlySource) {
        setReadOnlySource(std::move(result.readOnlySource));
    } else {
        setEditableBook(std::move(result.book));
    }
    m_filePath = filePath;
    addRecentFile(filePath);
    setModified(false);
    if (wasReadOnly != isReadOnly()) emit readOnlyChanged(isReadOnly());
    emit filePathChanged();
    emit contentChanged();
}

void JosekiBookSession::finishSave(const JosekiSaveResult &result, const QString &filePath)
{
    if (result.canceled) return;
    if (!result.success) {
        emit saveFailed(result.errorMessage);
        return;
    }
    markSaved(filePath);
}
