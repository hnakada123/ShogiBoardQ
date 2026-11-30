#ifndef TSUMECOLLECTIONDIALOG_H
#define TSUMECOLLECTIONDIALOG_H

#include "boardstaticlayer.h"
#include "tsumecollectionsession.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QList>
#include <QPointer>

#include <cstdint>

class EngineSelector;
class FlowLayout;
class PaginationBar;
class QComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;
class TsumeAnalysisService;
class TsumePlayDialog;
class TsumeProblemCard;

class TsumeCollectionDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TsumeCollectionDialog(QWidget* parent = nullptr);
    ~TsumeCollectionDialog() override;
    bool loadFile(const QString& path);

signals:
    /// 詰将棋対局で指し手を盤に反映した（駒音を鳴らすため）
    void movePlayed();

protected:
    void done(int result) override;

private slots:
    void openFile();
    void restoreLastFile();
    void onAsyncFileLoaded();
    void filterChanged();
    void pageChanged();
    void engineChanged();
    void startProblem();
    void playPreviousProblem();
    void playNextProblem();
    void timeoutChanged(int seconds);
    void updateCards();
    void reanalyzePage();
    void resetCollectionProgress();
    void resetAllProgress();
    void onBoardAppearanceChanged();

private:
    void buildUi();
    void buildTopBar(QVBoxLayout* layout);
    void buildFilterBar(QVBoxLayout* layout);
    void buildContentArea(QVBoxLayout* layout);
    void buildBottomBar(QVBoxLayout* layout);
    void loadFileAsync(const QString& path, int restorePage);
    /// 読みかけ・読み終えて入れていない読み込みを捨てる
    void cancelPendingLoad();
    bool applyLoadedFile(const QString& path, const TsumeCollectionSession::ReadFile& read);
    void playProblemAt(int position, int timeoutSec);
    void showStoreError();
    void resetProgress(bool allCollections);
    void rebuildPage();
    void refreshPageAfterPlay();
    void updateCard(TsumeProblemCard* card);
    void savePreferences();
    QString lengthText(int index) const;

    /// 対局画面・一覧画面で共有する単一の解析サービス（QObject parent 所有）
    TsumeAnalysisService* m_analysisService = nullptr;
    /// 局面集・挑戦状況・手数の判定（QObject parent 所有）
    TsumeCollectionSession* m_session = nullptr;
    /// 全プレビューカードで共有する盤面静的レイヤーキャッシュ（非静的寿命）
    BoardStaticLayer::SharedCache m_previewLayerCache;

    QFutureWatcher<TsumeCollectionSession::ReadFile> m_loadWatcher;
    CancelFlag m_loadCancel;          // 読みかけの局面集の読み込みをやめる（閉じる・別のファイルを開くとき）
    std::uint64_t m_loadGeneration = 0;
    std::uint64_t m_pendingLoadGen = 0;   // 読み終えて、まだ一覧に入れていない読み込み（0 は無し）
    QString m_pendingLoadPath;
    int m_pendingRestorePage = 0;

    QList<int> m_filtered;             // 絞り込んだ問題の添字（表示の並び）
    QList<TsumeProblemCard*> m_cards;
    bool m_playing = false;
    QPointer<TsumePlayDialog> m_play;
    int m_playPosition = -1;           // 対局中の問題の m_filtered 内での位置
    QList<int> m_played;               // 対局画面で出題した問題の添字

    QComboBox* m_engine = nullptr;
    EngineSelector* m_engineSelector = nullptr;
    QComboBox* m_pageSize = nullptr;
    QComboBox* m_filter = nullptr;
    QSpinBox* m_timeout = nullptr;
    QLabel* m_fileLabel = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_notice = nullptr;
    QStackedWidget* m_contentStack = nullptr;
    QLabel* m_emptyState = nullptr;
    QScrollArea* m_scroll = nullptr;
    FlowLayout* m_flow = nullptr;
    PaginationBar* m_pagination = nullptr;
    QPushButton* m_resetCollection = nullptr;
};

#endif
