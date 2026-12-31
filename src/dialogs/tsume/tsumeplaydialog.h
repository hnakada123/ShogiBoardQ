#ifndef TSUMEPLAYDIALOG_H
#define TSUMEPLAYDIALOG_H

/// @file tsumeplaydialog.h
/// @brief 詰将棋を1問ずつ解き、正解手順の再生や玉方の別応手の調査を行う対局ダイアログ

#include "appdialog.h"

#include "boardinputroute.h"
#include "tsumecollection.h"
#include "tsumereplaypresenter.h"

class BoardInteractionController;
class BoardViewerWidget;
class PvMoveStripArea;
class QAction;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;
class ShogiBoard;
class ShogiView;
class TsumeAnalysisService;
class TsumeEvaluationCache;
class TsumeHintControl;
class TsumeKifuExportBar;
class TsumePlayCoordinator;
class TsumeProgressRepository;
class TsumeReplayControls;
class TsumeReviewWindows;
class TsumeStatusBar;

/**
 * @brief 一覧で選んだ1問を既存の ShogiView で解く画面
 *
 * ドメインサービス（対局・手順再生・応手一覧調査・ヒント・駒の働き）のライフサイクルと状態導出は
 * 子 QObject の TsumePlayCoordinator へ、手順帯・案内文・棋譜生成のメモ化は TsumeReplayPresenter へ委譲する。
 * 再生から開く別ウィンドウは TsumeReviewWindows、局面送りは TsumeReplayControls、棋譜のコピーと保存は
 * TsumeKifuExportBar が受け持ち、この画面は部品を並べて、盤と状態をつなぐ。
 */
class TsumePlayDialog : public AppDialog, private BoardInputRoute
{
    Q_OBJECT
public:
    explicit TsumePlayDialog(QWidget* parent = nullptr);
    explicit TsumePlayDialog(TsumeAnalysisService* sharedService, QWidget* parent = nullptr);
    ~TsumePlayDialog() override;

    void setProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                    TsumeEvaluationCache* cache, TsumeProgressRepository* repository, int timeoutSec);
    /// 一覧の前後に問題があるときだけ「前の問題」「次の問題」を押せるようにする。
    void setProblemNavigation(bool hasPrevious, bool hasNext);
    int timeoutSec() const;

signals:
    void previousProblemRequested();
    void nextProblemRequested();
    /// 対局中の攻め方・玉方の指し手と、手順の再生中に盤で指した玉方の応手を、盤に反映した
    /// （駒音を鳴らすため。局面送りでは出さない）
    void movePlayed();
    /// 調べた変化の棋譜をファイルに保存した
    void kifuSaved(const QString& filePath);

protected:
    void done(int result) override;

private:
    // --- BoardInputRoute（盤で指した手） ---
    bool acceptsInput() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;

private slots:
    void selectProblem();
    void onBoardPositionChanged(const QString& sfen, const QString& move);
    void onHintHighlightsChanged(const QList<BoardLocation>& locations);
    void updateState();
    void updateTimeLimit();
    void onBoardRightClicked(const BoardLocation& loc);
    void copyLine();
    void onFlipToggled(bool flipped);
    void cancelBoardSelection();
    void showNotice(const QString& text);

private:
    void buildUi();
    void buildProblemBar(QVBoxLayout* layout);
    void buildInfoPanel(QVBoxLayout* layout);
    void buildBoardControls(QVBoxLayout* layout);
    void buildActionControls(QVBoxLayout* layout);
    void buildBottomBar(QVBoxLayout* layout);
    /// 再生の間だけ出す部品を、隠している間も場所を空けて row に置く
    void addReviewWidget(QWidget* widget, QHBoxLayout* row);

    void syncBoardChrome();
    void applyBoardOrientation();
    void applyControlStates();
    void updateReplayInfo();
    void showReplayLine();
    void savePlayPreferences();
    void fitInfoToFont();
    int timeoutMs() const;

    /// 上段: 問題番号・前後の問題・判定時間・挑戦履歴
    struct ProblemBar {
        QLabel* header = nullptr;
        QPushButton* previous = nullptr;
        QPushButton* next = nullptr;
        QSpinBox* timeout = nullptr;
        QLabel* history = nullptr;
    };
    /// 盤の上下の案内: 案内文と手順（正解手順・対局の手順・変化）を切り替える領域、盤の下の状態表示
    struct InfoPanel {
        QStackedWidget* stack = nullptr;
        QLabel* lineStatus = nullptr;
        PvMoveStripArea* line = nullptr;
        QAction* copyLine = nullptr;
        TsumeStatusBar* status = nullptr;
    };
    /// 盤の下の操作: 対局中の操作と、探索の中止・再判定
    struct ActionPanel {
        QStackedWidget* stack = nullptr;
        QWidget* game = nullptr;
        QPushButton* restart = nullptr;
        QPushButton* undo = nullptr;
        QPushButton* examine = nullptr;
        QStackedWidget* search = nullptr;
        QPushButton* stop = nullptr;
        QPushButton* retry = nullptr;
    };
    /// 手順の再生: 局面送り（盤の下）、詰み手順・応手の一覧・ヒント・モード切替（盤の上）、棋譜の書き出し（最下段）
    struct ReplayPanel {
        TsumeReplayControls* controls = nullptr;
        QPushButton* mateLine = nullptr;
        QStackedWidget* replyListSlot = nullptr; ///< 再生中は「応手の一覧」、対局中は m_hintControl
        QPushButton* replyList = nullptr;
        TsumeKifuExportBar* kifu = nullptr;
        QStackedWidget* modeButton = nullptr;
        QPushButton* showSolution = nullptr;
        QPushButton* returnToGame = nullptr;
    };

    TsumePlayCoordinator* m_coordinator = nullptr;
    TsumeReplayPresenter m_presenter;
    TsumeHintControl* m_hintControl = nullptr;
    bool m_boardRotated = false;
    bool m_prefsSaved = false;

    ShogiBoard* m_board = nullptr;
    BoardViewerWidget* m_viewer = nullptr;
    ShogiView* m_view = nullptr;
    BoardInteractionController* m_interaction = nullptr;
    TsumeReviewWindows* m_windows = nullptr;

    ProblemBar m_problemUi;
    InfoPanel m_infoUi;
    ActionPanel m_actionUi;
    ReplayPanel m_replayUi;
};

#endif // TSUMEPLAYDIALOG_H
