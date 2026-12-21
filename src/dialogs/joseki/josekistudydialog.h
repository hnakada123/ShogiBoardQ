#ifndef JOSEKISTUDYDIALOG_H
#define JOSEKISTUDYDIALOG_H

/// @file josekistudydialog.h
/// @brief 定跡学習（解説モード・ドリルモード）の対局ダイアログ

#include "appdialog.h"
#include "boardinputroute.h"
#include "josekicoursetypes.h"
#include "josekistudysession.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>

class BoardInteractionController;
class BoardViewerWidget;
class PvMoveStripArea;
class QComboBox;
class QFrame;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QVBoxLayout;
class JosekiStudyProgressRepository;

/**
 * @brief 選んだ定跡コースのレッスンを、解説モード・ドリルモードで学ぶ対局ダイアログ
 *
 * 独立した ShogiBoard / ShogiView / BoardInteractionController を持ち、メイン画面の棋譜を変更しない。
 * 誤答時の反撃手順（refutationPv）は、別ウィンドウを開かずこの盤面上で 1 手ずつ再生確認できる。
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

signals:
    /// 盤上で指し手が進んだ（駒音を鳴らすため）
    void movePlayed();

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
    void onUndoClicked();
    void onRestartClicked();
    void onPlayRefutationClicked();
    void onRefutationPrevClicked();
    void onRefutationNextClicked();
    void onExitRefutationClicked();

private:
    void buildUi();
    QWidget* buildTopBar();
    QWidget* buildSidePanel();
    void buildGuidedControls(QVBoxLayout* layout);
    void buildDetourControls(QVBoxLayout* layout);
    void buildDrillControls(QVBoxLayout* layout);
    void buildRefutationBar(QVBoxLayout* layout);
    void loadSelectedLesson();
    void rebuildMainLineStrip();
    void refreshDetourList();
    void applyBoardAnnotations();
    void updateStatusBanner(const JosekiStudySession::Feedback& feedback);
    void updateControlStates();
    void fitSidePanelMetrics();
    void updateSidePanelWidth();
    void showRefutationStep(int index, bool playSound);
    void exitRefutationInternal(bool restoreBoard);
    void savePreferences();
    QString formatMoveLabel(const QString& beforeSfen, const QString& usiMove) const;

    JosekiStudySession* m_session = nullptr;
    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    JosekiCourse m_course;
    QString m_localeCode;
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
    QPushButton* m_hintBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_restartBtn = nullptr;

    // 反撃手順の盤上再生バー（誤答時のみ表示）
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
