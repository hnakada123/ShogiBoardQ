#ifndef JOSEKISTUDYDIALOG_H
#define JOSEKISTUDYDIALOG_H

/// @file josekistudydialog.h
/// @brief 定跡学習（解説モード・ドリルモード・定跡ファイル暗記・Shidare 簡易解析）の対局ダイアログ

#include "appdialog.h"
#include "boardinputroute.h"
#include "josekicoursetypes.h"
#include "josekideviationanalyzer.h"
#include "josekireview.h"
#include "josekistudysession.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>

class BoardInteractionController;
class BoardViewerWidget;
class JosekiDrillStrip;
class JosekiStudyProgressRepository;
class PvMoveStripArea;
class QCheckBox;
class QComboBox;
class QFrame;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QShortcut;
class QShowEvent;
class QVBoxLayout;

/**
 * @brief 定跡コースや手持ち定跡ファイルを解説・ドリルで学ぶ対局ダイアログ
 *
 * 独立した ShogiBoard / ShogiView / BoardInteractionController を持ち、メイン画面の棋譜を変更しない。
 * 誤答時の反撃手順や、登録外手の Shidare 解析結果（反撃読み筋）は盤上で 1 手ずつ再生確認できる。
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
    void onLessonComboChanged(int index);
    void onGuidedModeClicked();
    void onDrillModeClicked();
    void onReplyModeChanged(int index);
    void onBoardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    void onFeedbackChanged(const JosekiStudySession::Feedback& feedback);
    void onSessionStateChanged();
    void onOpponentReplyPending();
    void onOpponentReplyTimer();
    void onLessonCompleted(int accuracyPercent);
    void onNextLessonClicked();
    void onRetryMissedClicked();
    void onNextQuestionClicked();
    void onLeaveReviewClicked();
    void onPreviousKey();
    void onNextKey();
    void onBoardTransformed();
    void onBoardSizeChanged();
    void onFontSizeChanged();
    void onMoveStripRequested(int index);
    void onDetourItemActivated(QListWidgetItem* item);
    void onLeaveDetourClicked();
    void onGoFirst();
    void onGoPrevious();
    void onGoNext();
    void onGoLast();
    void onHintClicked();
    void onRestartClicked();
    void onAnalyzeOffBookClicked();
    void onRevealBestClicked();
    void onAutoAnalyzeToggled(bool checked);
    void onDeviationAnalysisStarted();
    void onDeviationAnalysisReady(const JosekiDeviationAnalyzer::Result& result);
    void onDeviationAnalysisFailed(const QString& reason);
    void onPlayFromHereClicked();
    void onConsiderFromHereClicked();
    void onPlayRefutationClicked();
    void onRefutationPrevClicked();
    void onRefutationNextClicked();
    void onExitRefutationClicked();

private:
    // UI 構築（josekistudydialog_ui.cpp）
    void buildUi();
    QWidget* buildTopBar();
    QWidget* buildSidePanel();
    void buildGuidedControls(QVBoxLayout* layout);
    void buildDetourControls(QVBoxLayout* layout);
    void buildDrillControls(QVBoxLayout* layout);
    void buildRefutationBar(QVBoxLayout* layout);
    void buildShortcuts();
    void fitSidePanelMetrics();
    void updateSidePanelWidth();

    // セッション・盤・反撃・解析制御（josekistudydialog.cpp）
    void loadSelectedLesson();
    void showReviewQuestion();
    void updateLessonEndButtons();
    /// 復習で、答え終えて次の問題へ進める状態か
    bool canGoToNextQuestion() const;
    void rebuildMoveStrip();
    void refreshDetourList();
    void applyBoardAnnotations();
    QString feedbackNote(const JosekiStudySession::Feedback& feedback) const;
    bool hasNextLesson() const;
    void updateStatusBanner(const JosekiStudySession::Feedback& feedback);
    void updateControlStates();
    void setRefutationSequence(const QString& startSfen, const QStringList& pv, const QString& labelText);
    void clearOffBookState();
    void showRefutationStep(int index, bool playSound);
    void exitRefutationInternal(bool restoreBoard);
    void savePreferences();
    QString formatMoveLabel(const QString& beforeSfen, const QString& usiMove) const;

    JosekiStudySession* m_session = nullptr;
    JosekiDeviationAnalyzer* m_deviationAnalyzer = nullptr;
    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    JosekiCourse m_course;
    QString m_localeCode;
    bool m_usingCustomSource = false;
    std::optional<JosekiReview::Queue> m_review;              ///< 復習の出題（復習していなければ空）
    std::shared_ptr<const JosekiStudySource> m_reviewedLesson; ///< 「間違えた手をもう一度」で戻るレッスン（今日の復習では空）
    MainWindowHandoff m_handoff;
    QTimer m_replyTimer;
    bool m_prefsSaved = false;

    // 盤面
    BoardViewerWidget* m_viewer = nullptr;
    BoardInteractionController* m_interaction = nullptr;

    // 上段バー
    QLabel* m_courseLabel = nullptr;
    QComboBox* m_lessonCombo = nullptr;
    QPushButton* m_guidedBtn = nullptr;
    QPushButton* m_drillBtn = nullptr;
    QComboBox* m_replyModeCombo = nullptr;

    // 右ペイン（案内・解説・分岐・操作）
    QWidget* m_sidePanel = nullptr;
    QLabel* m_goalLabel = nullptr;
    QFrame* m_bannerFrame = nullptr;
    QLabel* m_bannerLabel = nullptr;
    QLabel* m_noteLabel = nullptr;

    // 解説用コントロール
    QWidget* m_guidedBox = nullptr;
    PvMoveStripArea* m_moveStrip = nullptr;
    QPushButton* m_firstBtn = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QPushButton* m_lastBtn = nullptr;
    QWidget* m_detourBox = nullptr;
    QLabel* m_detourHeader = nullptr;
    QListWidget* m_detourList = nullptr;
    QPushButton* m_leaveDetourBtn = nullptr;

    // ドリル用コントロール
    QWidget* m_drillBox = nullptr;
    QLabel* m_drillStatsLabel = nullptr;
    JosekiDrillStrip* m_drillStrip = nullptr;
    QPushButton* m_hintBtn = nullptr;
    QPushButton* m_restartBtn = nullptr;
    QPushButton* m_analyzeOffBookBtn = nullptr;
    QCheckBox* m_autoAnalyzeCheck = nullptr;

    // レッスン・復習の問題を終えたときの案内
    QPushButton* m_retryMissedBtn = nullptr;
    QPushButton* m_nextQuestionBtn = nullptr;
    QPushButton* m_leaveReviewBtn = nullptr;
    QPushButton* m_startDrillBtn = nullptr;
    QPushButton* m_nextLessonBtn = nullptr;

    // 手順を送るキー（解説モードの手順と、反撃手順の再生）
    QShortcut* m_firstKey = nullptr;
    QShortcut* m_prevKey = nullptr;
    QShortcut* m_nextKey = nullptr;
    QShortcut* m_lastKey = nullptr;

    // フッター連携ボタン
    QPushButton* m_playFromHereBtn = nullptr;
    QPushButton* m_considerFromHereBtn = nullptr;

    // 登録外手の Shidare 解析対象
    QString m_lastOffBookBeforeSfen;
    QString m_lastOffBookMoveUsi;
    /// Shidare のおすすめの手の文（「おすすめの手を見る」を押すまで出さない）
    QString m_bestMoveText;
    QPushButton* m_revealBestBtn = nullptr;

    // 反撃手順の盤上再生バー（誤答時・Shidare 解析時に表示）
    QWidget* m_refutationBox = nullptr;
    QLabel* m_refutationLabel = nullptr;
    QPushButton* m_refutationPlayBtn = nullptr;
    QPushButton* m_refutationPrevBtn = nullptr;
    QPushButton* m_refutationNextBtn = nullptr;
    QPushButton* m_refutationExitBtn = nullptr;
    bool m_inRefutation = false;
    QStringList m_refutationSfens;
    QStringList m_refutationMoves;
    int m_refutationIndex = 0;
};

#endif // JOSEKISTUDYDIALOG_H
