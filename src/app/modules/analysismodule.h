#ifndef ANALYSISMODULE_H
#define ANALYSISMODULE_H

/// @file analysismodule.h
/// @brief 解析・検討・詰み探索・思考モデル・評価値グラフ・通信ログサブシステムのモジュール

#include <QObject>
#include <QPointer>
#include <memory>

class AnalysisResultsPanel;
class AnalysisSession;
class AppCoreServices;
class BoardArrowActions;
class ConsiderationPanel;
class ConsiderationUiController;
class CsaLogPanel;
class EngineDisplayPresenter;
class EngineStatusModel;
class EvaluationChartWidget;
class EvaluationGraphPresenter;
class KifuAnalysisCommentController;
class KifuAnalysisController;
class KifuAnalysisListModel;
class KifuAnalysisSession;
class PvBoardController;
class PvVariationController;
class QDockWidget;
class QMainWindow;
class QStatusBar;
class RecordModule;
class ShogiEngineThinkingModel;
class ShogiView;
class ThinkingPanel;
class TsumeSearchUiController;
class UsiCommandController;
class UsiLogPanel;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 思考・検討・棋譜解析・詰み探索・評価値グラフ・通信ログを束ねる自己完結モジュール（Layer 2 / 順位 3）
 *
 * AppCoreServices・RecordModule・BoardModule のみに依存し、単一コンストラクタで全コントローラを生成する。
 * USI コンソール送信は UsiCommandController、詰み探索ダイアログ起動は TsumeSearchUiController へ委譲する。
 */
class AnalysisModule : public QObject
{
    Q_OBJECT

public:
    AnalysisModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core, RecordModule& record,
                   BoardArrowActions* boardArrows, ShogiView* shogiView);
    ~AnalysisModule() override;

    /// ドック生成後に棋譜解析結果ドックを結び付ける
    void attachDocks(QDockWidget* resultsDock, QDockWidget* graphDock);

    /// モジュール内部のシグナル接続
    void wireInternal();

    /// 解析・詰み探索関連のメニュー項目を接続する
    void wireMenuActions(Ui::MainWindow& ui);

    ShogiEngineThinkingModel* thinking1() const { return m_thinking1.get(); }
    ShogiEngineThinkingModel* thinking2() const { return m_thinking2.get(); }
    ShogiEngineThinkingModel* consideration() const { return m_consideration.get(); }
    KifuAnalysisListModel* model() const { return m_model.get(); }
    EngineStatusModel* commLog1() const { return m_commLog1.get(); }
    EngineStatusModel* commLog2() const { return m_commLog2.get(); }
    ThinkingPanel* thinkingPanel() const;
    ConsiderationPanel* considerationTab() const;
    UsiLogPanel* usiLog() const;
    CsaLogPanel* csaLog() const;
    EvaluationChartWidget* evalChart() const;
    AnalysisResultsPanel* analysisResults() const;
    AnalysisSession* analysisSession() const { return m_analysisSession.get(); }
    KifuAnalysisSession* kifuAnalysisSession() const { return m_kifuAnalysisSession.get(); }
    EngineDisplayPresenter* engineDisplay() const { return m_engineDisplay.get(); }
    EvaluationGraphPresenter* evalGraph() const { return m_evalGraph.get(); }
    KifuAnalysisController* kifuAnalysis() const { return m_kifuAnalysis.get(); }
    KifuAnalysisCommentController* kifuAnalysisComments() const { return m_kifuAnalysisComments.get(); }
    PvBoardController* pvBoardController() const { return m_pvBoardController.get(); }
    PvVariationController* pvVariation() const { return m_pvVariation.get(); }
    UsiCommandController* usiCommand() const { return m_usiCommand.get(); }
    TsumeSearchUiController* tsumeSearch() const { return m_tsumeSearch.get(); }

private:
    void createPanels(QMainWindow& window, BoardArrowActions* boardArrows);
    void createControllers(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core, RecordModule& record,
                           ShogiView* shogiView);

    // パネル（QMainWindow / ドックが所有）
    QPointer<ThinkingPanel> m_thinkingPanel;
    QPointer<ConsiderationPanel> m_considerationTab;
    QPointer<UsiLogPanel> m_usiLog;
    QPointer<CsaLogPanel> m_csaLog;
    QPointer<EvaluationChartWidget> m_evalChart;
    QPointer<AnalysisResultsPanel> m_analysisResults;

    // 依存順（破棄は逆順 LIFO）
    std::unique_ptr<EngineStatusModel> m_commLog1;
    std::unique_ptr<EngineStatusModel> m_commLog2;
    std::unique_ptr<ShogiEngineThinkingModel> m_thinking1;
    std::unique_ptr<ShogiEngineThinkingModel> m_thinking2;
    std::unique_ptr<ShogiEngineThinkingModel> m_consideration;
    std::unique_ptr<KifuAnalysisListModel> m_model;
    std::unique_ptr<AnalysisSession> m_analysisSession;
    std::unique_ptr<KifuAnalysisSession> m_kifuAnalysisSession;
    std::unique_ptr<EvaluationGraphPresenter> m_evalGraph;
    std::unique_ptr<EngineDisplayPresenter> m_engineDisplay;
    std::unique_ptr<PvBoardController> m_pvBoardController;
    std::unique_ptr<PvVariationController> m_pvVariation;
    std::unique_ptr<ConsiderationUiController> m_considerationUi;
    std::unique_ptr<KifuAnalysisController> m_kifuAnalysis;
    std::unique_ptr<KifuAnalysisCommentController> m_kifuAnalysisComments;
    std::unique_ptr<UsiCommandController> m_usiCommand;
    std::unique_ptr<TsumeSearchUiController> m_tsumeSearch;
};

#endif // ANALYSISMODULE_H
