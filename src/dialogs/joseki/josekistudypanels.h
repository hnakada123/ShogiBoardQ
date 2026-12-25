#ifndef JOSEKISTUDYPANELS_H
#define JOSEKISTUDYPANELS_H

/// @file josekistudypanels.h
/// @brief 定跡学習の画面の右側に並べる部品（解説の手順・ドリル・次の操作・反撃手順・変化の一覧）
///
/// どれも表示するだけで、押された操作はシグナルで知らせる。操作できるかは JosekiStudyCoordinator が決める。

#include "josekistudycoordinator.h"
#include "pvmovestrip.h"

#include <QFrame>
#include <QList>
#include <QStringList>
#include <QWidget>

class JosekiDrillStrip;
class QCheckBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;

/// 解説モードの手順の帯と、手順を送るボタン
class JosekiStudyGuidedPanel : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudyGuidedPanel(QWidget* parent = nullptr);

    void setLine(const QStringList& labels, const PvMoveStrip::Heading& heading);
    void setCurrentPly(int ply);
    void setControls(const JosekiStudyCoordinator::ControlStates& states);
    /// 今の書体に合わせて帯の高さを決め直す
    void fitMetrics();
    int buttonsWidth() const;

    /// 「次へ」か「最後」にフォーカスがあるか
    bool hasForwardFocus() const;
    /// 「次へ」へフォーカスを移す（押せなければ false）
    bool focusNext();

signals:
    void positionRequested(int ply);
    void firstRequested();
    void previousRequested();
    void nextRequested();
    void lastRequested();

private:
    PvMoveStripArea* m_strip = nullptr;
    QPushButton* m_first = nullptr;
    QPushButton* m_previous = nullptr;
    QPushButton* m_next = nullptr;
    QPushButton* m_last = nullptr;
};

/// ドリルモードの成績と、ヒント・やり直し・定跡外の手の解析
class JosekiStudyDrillPanel : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudyDrillPanel(QWidget* parent = nullptr);

    void showProgress(const JosekiStudyCoordinator& study);
    void setAutoAnalyze(bool enabled);
    int buttonsWidth() const;
    void focusHint();

signals:
    void hintRequested();
    void restartRequested();
    void analyzeRequested();
    void autoAnalyzeToggled(bool enabled);

private:
    QLabel* m_stats = nullptr;
    JosekiDrillStrip* m_strip = nullptr;
    QPushButton* m_hint = nullptr;
    QPushButton* m_restart = nullptr;
    QPushButton* m_analyze = nullptr;
    QCheckBox* m_autoAnalyze = nullptr;
};

/// レッスン・復習の問題を終えたときの次の操作（勧める操作がなければ隠れる）
class JosekiStudyNextStepPanel : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudyNextStepPanel(QWidget* parent = nullptr);

    void setControls(const JosekiStudyCoordinator::ControlStates& states, const QString& nextLessonTitle);

    bool hasStartDrillFocus() const;
    void focusStartDrill();
    void focusNextQuestion();

signals:
    void nextQuestionRequested();
    void retryMissedRequested();
    void leaveReviewRequested();
    void startDrillRequested();
    void nextLessonRequested();

private:
    QPushButton* m_nextQuestion = nullptr;
    QPushButton* m_retryMissed = nullptr;
    QPushButton* m_leaveReview = nullptr;
    QPushButton* m_startDrill = nullptr;
    QPushButton* m_nextLesson = nullptr;
};

/// 悪手・定跡外の手に対する反撃手順を盤で見る操作（手順がなければ隠れる）
class JosekiStudyRefutationBar : public QFrame
{
    Q_OBJECT

public:
    explicit JosekiStudyRefutationBar(QWidget* parent = nullptr);

    void showReplay(const JosekiRefutationReplay& replay);
    int buttonsWidth() const;

signals:
    void playRequested();
    void backRequested();
    void forwardRequested();
    void leaveRequested();

private:
    QLabel* m_label = nullptr;
    QPushButton* m_play = nullptr;
    QPushButton* m_back = nullptr;
    QPushButton* m_forward = nullptr;
    QPushButton* m_leave = nullptr;
};

/// 解説モードの、今の局面の変化とワナの一覧
class JosekiStudyVariationPanel : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiStudyVariationPanel(QWidget* parent = nullptr);

    /// 今の局面の一覧にする（解説モードでない・出すものがないときは隠れる）
    void showVariations(const JosekiStudySession& session);

signals:
    void variationRequested(const QString& usiMove);
    void leaveRequested();

private slots:
    void onItemClicked(QListWidgetItem* item);

private:
    QListWidget* m_list = nullptr;
    QPushButton* m_leave = nullptr;
};

#endif // JOSEKISTUDYPANELS_H
