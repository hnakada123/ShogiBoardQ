#ifndef JOSEKISTUDYSIDEPANEL_H
#define JOSEKISTUDYSIDEPANEL_H

/// @file josekistudysidepanel.h
/// @brief 定跡学習の画面の右側（目標・状況の帯・操作・解説・反撃手順・変化の一覧）

#include "josekistudycoordinator.h"

#include <QString>
#include <QWidget>

class JosekiStudyDrillPanel;
class JosekiStudyGuidedPanel;
class JosekiStudyNextStepPanel;
class JosekiStudyRefutationBar;
class JosekiStudyVariationPanel;
class QFontMetrics;
class QFrame;
class QLabel;
class QPushButton;

/**
 * @brief 学習画面の右側。部品（josekistudypanels）を並べ、進行役につなぐ
 *
 * 部品の操作は進行役に渡し、解説・解析の結果・手順の帯は進行役の知らせを自分で受けて出す。
 * 画面全体に関わる操作（モードの切り替え・次のレッスン）はシグナルで知らせ、どの部品を出すかは
 * 持ち主が refresh() を呼んだときに合わせる。
 */
class JosekiStudySidePanel : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudySidePanel(JosekiStudyCoordinator* study, QWidget* parent = nullptr);

    /// 書体に合わせて、欄の高さと右側の幅を決め直す
    void fitMetrics(const QFontMetrics& metrics);

    /// 今の教材の手順の帯と、状況の帯にする
    void showSource();
    /// 状況の帯を今の状態に合わせる
    void updateBanner();
    /// 部品の表示・有効無効を今の状態に合わせる。押せなくなったボタンのフォーカスは次の操作へ渡す
    void refresh(const QString& nextLessonTitle);

    /// 「次へ」へフォーカスを移す（押せなければ何もしない）
    void focusNext();
    /// 「次の問題へ」へフォーカスを移す
    void focusNextQuestion();

signals:
    void drillModeRequested();
    void nextLessonRequested();

private slots:
    void rebuildMoveStrip();
    void onFeedbackChanged(const JosekiStudySession::Feedback& feedback);
    void onStateChanged();
    void onAnalysisStarted();
    void onAnalysisReady(const JosekiDeviationAnalyzer::Result& result);
    void onAnalysisFailed(const QString& reason);
    void onAutoAnalyzeToggled(bool enabled);
    void onRevealBestClicked();

private:
    void buildUi();
    void connectStudy();
    void connectPanels();

    JosekiStudyCoordinator* m_study = nullptr;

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
};

#endif // JOSEKISTUDYSIDEPANEL_H
