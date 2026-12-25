#ifndef JOSEKISTUDYDIALOG_H
#define JOSEKISTUDYDIALOG_H

/// @file josekistudydialog.h
/// @brief 定跡学習（解説モード・ドリルモード・復習・定跡ファイル暗記）の画面

#include "appdialog.h"
#include "boardinputroute.h"
#include "josekistudycoordinator.h"

#include <QList>
#include <QString>
#include <functional>
#include <memory>

class BoardInteractionController;
class BoardViewerWidget;
class JosekiStudyDrillPanel;
class JosekiStudyGuidedPanel;
class JosekiStudyNextStepPanel;
class JosekiStudyProgressRepository;
class JosekiStudyRefutationBar;
class JosekiStudyVariationPanel;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QShortcut;
class QShowEvent;

/**
 * @brief 定跡コースや手持ち定跡ファイルを解説・ドリルで学ぶ画面
 *
 * 盤と部品の表示だけを受け持つ。学習の進行（教材・復習・反撃の再生・解析）と操作できるものは
 * JosekiStudyCoordinator、文は JosekiStudyStatusPresenter、右側の部品は josekistudypanels が持つ。
 * 盤はメイン画面と別で、メイン画面の棋譜を変えない。
 */
class JosekiStudyDialog : public AppDialog, private BoardInputRoute
{
    Q_OBJECT

public:
    explicit JosekiStudyDialog(QWidget* parent = nullptr);
    ~JosekiStudyDialog() override;

    /// コースと初期レッスンを設定して学習を開始する
    void setCourse(const JosekiCourse& course, const QString& lessonId,
                   JosekiStudyProgressRepository* progressRepo, const QString& localeCode);

    /// 手持ち定跡（JosekiBookStudySource）などのカスタム教材ソースで学習を開始する
    void setCustomSource(std::unique_ptr<JosekiStudySource> source,
                         JosekiStudyProgressRepository* progressRepo,
                         JosekiStudySession::Mode initialMode = JosekiStudySession::Mode::Drill,
                         int replyMode = -1);

    /// 復習を始める。1 局面 1 問で出題し、間違えた問題は最後にもう一度出す
    void setReview(const QList<JosekiReview::Item>& items, JosekiStudyProgressRepository* progressRepo);

    /// メイン画面連携（「この局面から対局…」「メイン画面で検討」）のハンドラ
    struct MainWindowHandoff {
        /// 現在局面をメイン画面へ移して対局開始へ進む（成立したら true を返し、学習画面を閉じる）
        std::function<bool(const QString& sfen, Turn learnerSide)> playFromPosition;
        /// 現在局面をメイン画面へ移して検討タブを開く（成立したら true を返し、学習画面を閉じる）
        std::function<bool(const QString& sfen)> considerPosition;
    };

    /// メイン画面連携ハンドラを設定する（対応コールバックが有効なボタンのみ表示）
    void setMainWindowHandoff(MainWindowHandoff handoff);

    /// テスト用: 登録外手解析に使うエンジンパスを差し替える
    void setDeviationEngineOverrideForTesting(const QString& enginePath, int thinkMs = 300);

signals:
    /// 盤上で指し手が進んだ（駒音を鳴らすため）
    void movePlayed();
    /// メイン画面連携が成立して学習画面を閉じた（親のコース一覧も閉じる合図）
    void mainWindowHandoffCompleted();

protected:
    void showEvent(QShowEvent* event) override;
    void done(int result) override;

private:
    bool acceptsInput() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;

private slots:
    // 進行の知らせ
    void onSourceChanged();
    void onBoardChanged(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    void onFeedbackChanged(const JosekiStudySession::Feedback& feedback);
    void onStateChanged();
    void onLessonCompleted();
    void onAnalysisStarted();
    void onAnalysisReady(const JosekiDeviationAnalyzer::Result& result);
    void onAnalysisFailed(const QString& reason);
    void rebuildMoveStrip();

    // 操作
    void onGuidedModeClicked();
    void onDrillModeClicked();
    void onReplyModeChanged(int index);
    void onNextLessonRequested();
    void onAutoAnalyzeToggled(bool enabled);
    void onRevealBestClicked();
    void onPlayFromHereClicked();
    void onConsiderFromHereClicked();
    void onBoardTransformed();
    void onBoardSizeChanged();
    void onFontSizeChanged();

private:
    void buildUi();
    QWidget* buildTopBar();
    QWidget* buildBoard();
    QWidget* buildSidePanel();
    void buildFooter(QVBoxLayout* root);
    void buildShortcuts();
    void connectStudy();
    void connectPanels();
    void fitSidePanelMetrics();

    void switchMode(JosekiStudySession::Mode mode);
    void showCourseTitle(const QString& title);
    void updateBanner();
    void updateControls();
    void applyBoardAnnotations();
    void savePreferences();

    JosekiStudyCoordinator* m_study = nullptr;
    MainWindowHandoff m_handoff;
    bool m_prefsSaved = false;

    BoardViewerWidget* m_viewer = nullptr;
    BoardInteractionController* m_interaction = nullptr;

    // 上段バー
    QLabel* m_courseLabel = nullptr;
    QComboBox* m_lessonCombo = nullptr;
    QPushButton* m_guidedBtn = nullptr;
    QPushButton* m_drillBtn = nullptr;
    QComboBox* m_replyModeCombo = nullptr;

    // 右ペイン
    QWidget* m_sidePanel = nullptr;
    QLabel* m_goalLabel = nullptr;
    QFrame* m_bannerFrame = nullptr;
    QLabel* m_bannerLabel = nullptr;
    JosekiStudyGuidedPanel* m_guidedPanel = nullptr;
    JosekiStudyDrillPanel* m_drillPanel = nullptr;
    JosekiStudyNextStepPanel* m_nextStepPanel = nullptr;
    QLabel* m_noteLabel = nullptr;
    QPushButton* m_revealBestBtn = nullptr;
    JosekiStudyRefutationBar* m_refutationBar = nullptr;
    JosekiStudyVariationPanel* m_variationPanel = nullptr;

    // 手順を送るキー（解説モードの手順と、反撃手順の再生）
    QShortcut* m_firstKey = nullptr;
    QShortcut* m_prevKey = nullptr;
    QShortcut* m_nextKey = nullptr;
    QShortcut* m_lastKey = nullptr;

    // フッター連携ボタン
    QPushButton* m_playFromHereBtn = nullptr;
    QPushButton* m_considerFromHereBtn = nullptr;
};

#endif // JOSEKISTUDYDIALOG_H
