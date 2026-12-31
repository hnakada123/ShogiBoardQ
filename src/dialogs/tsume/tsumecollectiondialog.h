#ifndef TSUMECOLLECTIONDIALOG_H
#define TSUMECOLLECTIONDIALOG_H

#include "boardstaticlayer.h"
#include "tsumecollectionsession.h"

#include "appdialog.h"
#include <QHash>
#include <QList>
#include <QPointer>

class FlowLayout;
class PaginationBar;
class QLabel;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;
class TsumeAnalysisService;
class TsumeCollectionHomeBar;
class TsumeCollectionLoader;
class TsumeCollectionSettingsPanel;
class TsumePlayDialog;
class TsumeProblemCard;
class TsumeProgressFilterBar;

class TsumeCollectionDialog : public AppDialog
{
    Q_OBJECT
public:
    explicit TsumeCollectionDialog(QWidget* parent = nullptr);
    ~TsumeCollectionDialog() override;
    bool loadFile(const QString& path);

signals:
    /// 詰将棋対局で指し手を盤に反映した（駒音を鳴らすため）
    void movePlayed();
    /// 詰将棋対局で棋譜をファイルに保存した
    void kifuSaved(const QString& filePath);

protected:
    void done(int result) override;

private slots:
    void openFile();
    void openBundled(int plies);
    void resumeProblems();
    void playRandomProblem();
    void playDailyProblems();
    void showSettings(bool shown);
    void restoreLastFile();
    void onFileLoaded(const QString& path, int restorePage, const TsumeCollectionSession::ReadFile& read);
    void filterChanged();
    void pageChanged();
    void engineChanged();
    void startProblem();
    void playPreviousProblem();
    void playNextProblem();
    void timeoutChanged(int seconds);
    void updateCards();
    void updateCardForProblem(int index);
    void reanalyzePage();
    void resetCollectionProgress();
    void resetAllProgress();
    void onBoardAppearanceChanged();

private:
    void buildUi();
    void buildFilterBar(QVBoxLayout* layout);
    void buildSettingsPanel(QVBoxLayout* layout);
    void buildContentArea(QVBoxLayout* layout);
    void buildBottomBar(QVBoxLayout* layout);
    void loadFileAsync(const QString& path, int restorePage);
    bool applyLoadedFile(const QString& path, const TsumeCollectionSession::ReadFile& read);
    /// 解く画面を開き、problems の position 番目の問題から出す（「次の問題」もこの並び。閉じるまで戻らない）
    void playFrom(const QList<int>& problems, int position);
    /// 問題 index から解く（絞り込みに含まれなければ、絞り込みを「すべて」に戻す）
    void playFromProblem(int index);
    void playProblemAt(int position, int timeoutSec);
    /// 上段の帯・絞り込みの題数を、今の問題集と挑戦状況に合わせる
    void updateHome();
    /// 開いている問題集の名前（付属なら「5手詰」、それ以外はファイル名）
    QString collectionName() const;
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
    /// 非同期局面集読み込みとモーダル待機（QObject parent 所有）
    TsumeCollectionLoader* m_loader = nullptr;

    QList<int> m_filtered;             // 絞り込んだ問題の添字（表示の並び）
    QList<TsumeProblemCard*> m_cards;
    QHash<int, TsumeProblemCard*> m_cardByProblem; // 表示中の問題添字 -> カード（単一更新用）
    bool m_playing = false;
    QPointer<TsumePlayDialog> m_play;
    QList<int> m_playList;             // 対局画面で順に出す問題の添字（絞り込んだ並びか、今日の詰将棋）
    int m_playPosition = -1;           // 対局中の問題の m_playList 内での位置
    QList<int> m_played;               // 対局画面で出題した問題の添字

    TsumeCollectionHomeBar* m_home = nullptr;
    TsumeProgressFilterBar* m_filter = nullptr;
    TsumeCollectionSettingsPanel* m_settings = nullptr;
    QLabel* m_storeError = nullptr;
    QLabel* m_summary = nullptr;
    QStackedWidget* m_contentStack = nullptr;
    QLabel* m_emptyState = nullptr;
    QScrollArea* m_scroll = nullptr;
    FlowLayout* m_flow = nullptr;
    PaginationBar* m_pagination = nullptr;
};

#endif
