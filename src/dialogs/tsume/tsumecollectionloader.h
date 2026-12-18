#ifndef TSUMECOLLECTIONLOADER_H
#define TSUMECOLLECTIONLOADER_H

/// @file tsumecollectionloader.h
/// @brief 詰将棋問題集の非同期ファイル読み込みとモーダル待機ディスパッチャ

#include "asynctaskrunner.h"
#include "tsumecollectionsession.h"

#include <QObject>
#include <QPointer>
#include <QString>

class QEvent;
class QWidget;

/**
 * @brief 詰将棋局面集ファイルの非同期読み込みと、子モーダル閉鎖後の反映待機を担うローダ
 *
 * ワーカースレッドで TsumeCollectionSession::readFile() を実行し、対局画面や確認ダイアログなどの
 * モーダルが開いている間は結果の適用を保留して eventFilter で閉鎖を監視する。
 */
class TsumeCollectionLoader : public QObject
{
    Q_OBJECT

public:
    explicit TsumeCollectionLoader(QWidget* ownerDialog, QObject* parent = nullptr);
    ~TsumeCollectionLoader() override;

    /// 非同期読み込みを開始する（進行中・保留中の読み込みは破棄）
    void startLoad(const QString& path, int restorePage);
    /// 読みかけ・未反映の読み込みをすべて破棄する
    void cancel();
    /// 外部ブロック中フラグ（対局ダイアログ実行中など）を設定する
    void setBlocked(bool blocked);
    /// 保留中の読み込みがあり、かつブロック中でなければ loaded() を発行して true を返す
    bool flushDeferred();

signals:
    void loaded(const QString& path, int restorePage, const TsumeCollectionSession::ReadFile& read);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onAsyncFileLoaded();

private:
    void watchBlockingModal(QWidget* modal);
    void clearBlockingModal();

    QPointer<QWidget> m_ownerDialog;
    AsyncTaskRunner<TsumeCollectionSession::ReadFile> m_loadRunner;
    QString m_pendingLoadPath;
    int m_pendingRestorePage = 0;
    bool m_deferredLoadPending = false;
    bool m_blocked = false;
    QPointer<QWidget> m_blockingModal;
};

#endif // TSUMECOLLECTIONLOADER_H
