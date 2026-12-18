/// @file tsumecollectionloader.cpp
/// @brief 詰将棋問題集の非同期ファイル読み込みとモーダル待機ディスパッチャの実装

#include "tsumecollectionloader.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QMetaObject>
#include <QWidget>

TsumeCollectionLoader::TsumeCollectionLoader(QWidget* ownerDialog, QObject* parent)
    : QObject(parent ? parent : ownerDialog)
    , m_ownerDialog(ownerDialog)
{
    m_loadRunner.connectFinished(this, &TsumeCollectionLoader::onAsyncFileLoaded);
}

TsumeCollectionLoader::~TsumeCollectionLoader()
{
    cancel();
}

void TsumeCollectionLoader::startLoad(const QString& path, int restorePage)
{
    m_deferredLoadPending = false;
    clearBlockingModal();
    m_pendingLoadPath = path;
    m_pendingRestorePage = restorePage;
    m_loadRunner.start(
        [path](const CancelFlag& cancelFlag) {
            return TsumeCollectionSession::readFile(path, cancelFlag);
        },
        [path]() {
            TsumeCollectionSession::ReadFile failed;
            failed.path = path;
            failed.file.error = QCoreApplication::translate("TsumeCollectionDialog", "局面集を読めませんでした。");
            return failed;
        });
}

void TsumeCollectionLoader::cancel()
{
    m_deferredLoadPending = false;
    clearBlockingModal();
    m_loadRunner.cancel();
}

void TsumeCollectionLoader::setBlocked(bool blocked)
{
    m_blocked = blocked;
}

void TsumeCollectionLoader::clearBlockingModal()
{
    if (m_blockingModal) {
        m_blockingModal->removeEventFilter(this);
        m_blockingModal.clear();
    }
}

void TsumeCollectionLoader::watchBlockingModal(QWidget* modal)
{
    if (!modal || modal == m_ownerDialog || modal == m_blockingModal) return;
    clearBlockingModal();
    m_blockingModal = modal;
    m_blockingModal->installEventFilter(this);
}

bool TsumeCollectionLoader::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_blockingModal) {
        const QEvent::Type type = event->type();
        if (type == QEvent::Hide || type == QEvent::Close || type == QEvent::DeferredDelete) {
            clearBlockingModal();
            if (m_deferredLoadPending) {
                QMetaObject::invokeMethod(this, &TsumeCollectionLoader::flushDeferred, Qt::QueuedConnection);
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void TsumeCollectionLoader::onAsyncFileLoaded()
{
    if (!m_loadRunner.isReady()) return;
    m_deferredLoadPending = true;
    flushDeferred();
}

bool TsumeCollectionLoader::flushDeferred()
{
    if (!m_deferredLoadPending || !m_loadRunner.isReady()) return false;
    // 対局・確認・ファイルの選択などのダイアログを開いている間は局面集を入れ替えない。開いたときの局面集への
    // 操作（履歴の初期化・次の問題）が、入れ替えた後の局面集に効いてしまう。閉じてから入れ替える
    QWidget* modal = QApplication::activeModalWidget();
    if (m_blocked || (modal && modal != m_ownerDialog)) {
        if (modal && modal != m_ownerDialog) watchBlockingModal(modal);
        return false;
    }
    m_deferredLoadPending = false;
    clearBlockingModal();
    const std::optional<TsumeCollectionSession::ReadFile> read = m_loadRunner.takeResult();
    if (!read) return false;
    const QString path = m_pendingLoadPath;
    const int restorePage = m_pendingRestorePage;
    emit loaded(path, restorePage, *read);
    return true;
}
