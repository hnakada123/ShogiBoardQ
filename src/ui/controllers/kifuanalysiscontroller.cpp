/// @file kifuanalysiscontroller.cpp
/// @brief 棋譜解析（条件ダイアログ・解析の進み具合の表示・結果の行の選択）の実装

#include "kifuanalysiscontroller.h"

#include "analysisresultspanel.h"
#include "builtinengines.h"
#include "notificationpresenter.h"
#include "evaluationgraphpresenter.h"
#include "evaluationseries.h"
#include "kifuanalysisdialog.h"
#include "kifuanalysishelpdialog.h"
#include "dialogutils.h"
#include "kifuanalysislistmodel.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifuanalysisrow.h"
#include "kifuanalysisrowpresenter.h"
#include "pvboardcontroller.h"

#include <QDockWidget>
#include <QScopedValueRollback>
#include <limits>

KifuAnalysisController::KifuAnalysisController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_resultsPanel(deps.resultsPanel)
{
    Q_ASSERT(m_deps.session && m_deps.analysisModel && m_resultsPanel);
    m_resultsPanel->setModel(m_deps.analysisModel);
    connect(m_resultsPanel, &AnalysisResultsPanel::stopRequested, this, &KifuAnalysisController::stop);
    connect(m_resultsPanel, &AnalysisResultsPanel::boardRequested,
            this, &KifuAnalysisController::onResultRowDoubleClicked);
    connect(m_resultsPanel, &AnalysisResultsPanel::rowSelected, this, &KifuAnalysisController::onResultRowSelected);
    connect(m_resultsPanel, &AnalysisResultsPanel::followingChosen, this, &KifuAnalysisController::onFollowingChosen);
    connect(m_resultsPanel, &AnalysisResultsPanel::helpRequested, this, &KifuAnalysisController::showHelp);
    KifuAnalysisSession* const session = m_deps.session;
    connect(session, &KifuAnalysisSession::plyStarted, this, &KifuAnalysisController::onPlyStarted);
    connect(session, &KifuAnalysisSession::plyAnalyzed, this, &KifuAnalysisController::onPlyAnalyzed);
    connect(session, &KifuAnalysisSession::finished, this, &KifuAnalysisController::onFinished);
    connect(session, &KifuAnalysisSession::errorOccurred, this, &KifuAnalysisController::onEngineError);
    if (m_deps.navState) {
        connect(m_deps.navState, &KifuNavigationState::changed,
                this, &KifuAnalysisController::onDisplayedMoveChanged);
    }
    // 移るのをやめたら、選んだ結果の行を表示中の手に戻す（選択の変更の処理を抜けてから）
    if (m_deps.navController) {
        connect(m_deps.navController, &KifuNavigationController::navigationRejected,
                this, &KifuAnalysisController::syncResultSelection, Qt::QueuedConnection);
    }
}

// 解析の実行は合成ルートが持つ（先に壊れることもある）ので、ここでは触らない
KifuAnalysisController::~KifuAnalysisController() = default;

void KifuAnalysisController::attachDocks(QDockWidget* resultsDock, QDockWidget* graphDock)
{
    m_resultsDock = resultsDock;
    m_graphDock = graphDock;
}

// ============================================================
// 開始・中止
// ============================================================

void KifuAnalysisController::showDialogAndStart()
{
    const RecordLine line = displayedLine();
    if (line.isEmpty()) {
        showError(tr("解析対象の棋譜データが不正です。"));
        return;
    }
    KifuAnalysisDialog dialog(m_deps.parentWidget);
    dialog.setMaxPly(line.moveCount());
    if (dialog.exec() != QDialog::Accepted) return;
    startFromDialog(dialog);
}

bool KifuAnalysisController::startFromDialog(const KifuAnalysisDialog& dialog)
{
    std::optional<KifuAnalysisRequest> request = requestFromDialog(dialog);
    return request && start(std::move(*request), displayedLineInfo());
}

std::optional<KifuAnalysisRequest> KifuAnalysisController::requestFromDialog(const KifuAnalysisDialog& dialog) const
{
    const std::optional<EngineEntry> engine = dialog.engine();
    if (!engine) {
        showError(tr("エンジン選択が不正です。"));
        return std::nullopt;
    }
    KifuAnalysisRequest request;
    request.line = displayedLine();
    request.enginePath = engine->path;
    request.engineName = engine->name;
    request.options = dialog.options();   // 範囲は解析する手順の手数（setMaxPly）に収めてある
    return request;
}

KifuAnalysisController::LineInfo KifuAnalysisController::displayedLineInfo() const
{
    return m_deps.navState ? LineInfo::of(m_deps.navState->selectedPath()) : LineInfo{};
}

RecordLine KifuAnalysisController::displayedLine() const
{
    return m_deps.navState ? m_deps.navState->currentRecordLine() : RecordLine{};
}

KifuAnalysisController::LineInfo KifuAnalysisController::LineInfo::of(const QList<KifuBranchNode*>& path)
{
    LineInfo info;
    if (!path.isEmpty()) info.lineEndNodeId = path.constLast()->nodeId();
    for (const KifuBranchNode* node : path)
        if (node->parent() && node->parent()->hasBranch()) info.branchPlies.insert(node->ply());
    return info;
}

void KifuAnalysisController::beginResults(const LineInfo& lineInfo, int startPly, const QString& engineName)
{
    m_rows.reset();
    m_pendingPlot.reset();
    m_lineEndNodeId = lineInfo.lineEndNodeId;
    m_startPly = startPly;
    m_engineName = engineName;
    m_deps.analysisModel->clear();
    // 評価値グラフは解析の結果だけにする（条件ダイアログをやめたときは消さない）
    if (EvaluationGraphPresenter* graph = m_deps.evalGraph) graph->beginAnalysis(engineName, lineInfo.lineEndNodeId);
}

void KifuAnalysisController::createRows(const RecordLine& line, const LineInfo& lineInfo)
{
    KifuAnalysisRowPresenter::Refs refs;
    refs.analysisModel = m_deps.analysisModel;
    refs.line = line;
    refs.branchPlies = lineInfo.branchPlies;
    m_rows = std::make_unique<KifuAnalysisRowPresenter>(std::move(refs));
}

bool KifuAnalysisController::start(KifuAnalysisRequest request, const LineInfo& lineInfo)
{
    if (request.line.isEmpty()) {
        showError(tr("解析対象の棋譜データが不正です。"));
        return false;
    }
    request.options = request.options.boundedTo(request.line.moveCount());
    // 前の解析を止めてから表示を作り直す（前の解析の終わりは前の表示に知らせる）
    stop();
    const QString displayName = BuiltinEngines::displayName(request.engineName);
    beginResults(lineInfo, request.options.startPly, displayName);

    if (QDockWidget* dock = m_resultsDock) {
        dock->setVisible(true);
        dock->raise();
    }
    // 形勢の動きと悪手の印が見えるよう、評価値グラフも前に出す（閉じてあるドックは開かない）
    if (m_graphDock && !m_graphDock->isHidden()) m_graphDock->raise();
    m_resultsPanel->beginAnalysis(request.options.endPly - request.options.startPly + 1, displayName);

    m_displaying = true;
    // エンジンの起動の失敗は、戻った後に onEngineError で届く（ここで二重に出さない）
    if (!m_deps.session->start(std::move(request))) {
        showError(tr("エンジン初期化に失敗しました。エンジン設定を確認してください。"));
        finishRun(false);
        return false;
    }
    // 開始確定後の手順を CoW 値保持して行プレゼンタを初期化する（生ポインタ参照を排除）
    createRows(m_deps.session->request().line, lineInfo);
    return true;
}

void KifuAnalysisController::showStoredResults(const RecordLine& line, const LineInfo& lineInfo,
                                               const QList<PlyAnalysis>& results, const QString& engineName)
{
    if (results.isEmpty() || !m_resultsPanel) return;
    stop();
    beginResults(lineInfo, results.constFirst().ply, engineName);
    createRows(line, lineInfo);
    for (const PlyAnalysis& result : results) {
        onPlyAnalyzed(result);
        publishCommittedEvaluation();
    }
    m_resultsPanel->showStoredResults(engineName);
    syncResultSelection();
}

void KifuAnalysisController::stop()
{
    m_deps.session->stop();
}

void KifuAnalysisController::showHelp()
{
    if (!m_help) {
        // 結果の表を見ながら読めるよう、モーダルにしない（閉じたら壊す）
        m_help = new KifuAnalysisHelpDialog(m_resultsPanel ? m_resultsPanel->window() : m_deps.parentWidget);
        m_help->setAttribute(Qt::WA_DeleteOnClose);
    }
    DialogUtils::showWindow(m_help);
    m_help->raise();
    m_help->activateWindow();
}

void KifuAnalysisController::finishRun(bool completed)
{
    if (!m_displaying) return;
    m_displaying = false;
    if (m_resultsPanel) m_resultsPanel->finishAnalysis(completed);
    syncResultSelection();
}

// ============================================================
// 解析の進み具合
// ============================================================

void KifuAnalysisController::onPlyStarted(int ply)
{
    publishCommittedEvaluation();
    m_analyzingPly = ply;
    if (m_resultsPanel && m_resultsPanel->isFollowing()) showAnalyzedMove();
}

void KifuAnalysisController::showAnalyzedMove()
{
    if (!m_deps.navController) return;
    const QScopedValueRollback<bool> moving(m_movingToAnalyzed, true);
    m_deps.navController->goToPlyOnLine(m_lineEndNodeId, m_analyzingPly);
}

void KifuAnalysisController::onDisplayedMoveChanged()
{
    if (isRunning() && !m_movingToAnalyzed && m_resultsPanel) m_resultsPanel->setFollowing(false);
    syncResultSelection();
}

void KifuAnalysisController::onFollowingChosen(bool on)
{
    if (!isRunning() || !m_resultsPanel) return;
    m_resultsPanel->setFollowing(on);
    if (on) showAnalyzedMove();
}

void KifuAnalysisController::onPlyAnalyzed(const PlyAnalysis& result)
{
    if (!m_rows) return;
    const UsiScore blackScore = m_rows->append(result);
    // グラフには次の局面に移るときに足す（定跡など評価値のない結果は表には残し、グラフには足さない）
    if (!blackScore.isNone()) m_pendingPlot = PendingPlot{result.ply, blackScore, lastMoveMark()};
}

std::optional<EvaluationSeries::MoveMark> KifuAnalysisController::lastMoveMark() const
{
    const int rowIndex = m_deps.analysisModel->rowCount() - 1;
    const KifuAnalysisRow* row = m_deps.analysisModel->row(rowIndex);
    if (!row) return std::nullopt;
    const KifuAnalysisRow::Evaluation eval = row->evaluate();
    using Quality = KifuAnalysisRow::MoveQuality;
    if (eval.moveQuality != Quality::Mistake && eval.moveQuality != Quality::Blunder) return std::nullopt;
    EvaluationSeries::MoveMark mark;
    mark.blunder = eval.moveQuality == Quality::Blunder;
    mark.loss = eval.winRateLoss.value_or(0.0);
    mark.label = tr("%1手目 %2 %3").arg(row->ply)
                     .arg(m_deps.analysisModel->moveText(rowIndex).simplified(),
                          KifuAnalysisListModel::qualityName(eval.moveQuality));
    return mark;
}

void KifuAnalysisController::publishCommittedEvaluation()
{
    if (!m_pendingPlot) return;
    if (EvaluationGraphPresenter* graph = m_deps.evalGraph) {
        if (m_pendingPlot->mark) graph->markAnalysisMove(m_pendingPlot->ply, *m_pendingPlot->mark);
        graph->plotAnalysisScore(m_pendingPlot->ply, m_pendingPlot->score);
    }
    m_pendingPlot.reset();
}

void KifuAnalysisController::onFinished(bool completed)
{
    publishCommittedEvaluation();
    finishRun(completed);
}

void KifuAnalysisController::onEngineError(const QString& message)
{
    showError(tr("エンジンエラー: %1").arg(message));
}

// ============================================================
// 結果の行・グラフの点の選択
// ============================================================

void KifuAnalysisController::syncResultSelection()
{
    if (!m_resultsPanel || !m_deps.navState) return;
    // 表示中の手が解析した手順の上にあれば、その手の結果の行を選ぶ
    const KifuNavigationState* nav = m_deps.navState;
    const KifuBranchNode* current = nav->currentNode();
    const bool onLine = current && nav->tree()->nodeOnLine(m_lineEndNodeId, current->ply()) == current;
    m_resultsPanel->selectRow(onLine ? current->ply() - m_startPly : -1);
}

void KifuAnalysisController::onResultRowSelected(int row)
{
    if (row < 0 || row >= m_deps.analysisModel->rowCount()) return;
    // 利用者の操作なので、ほかの入口と同じく移る前の確認（書きかけのコメントなど）を通す
    if (m_deps.navController) m_deps.navController->selectPlyOnLine(m_lineEndNodeId, m_startPly + row);
}

void KifuAnalysisController::onResultRowDoubleClicked(int row)
{
    // row は開く読み筋を持つ行（表の「盤面」は、読み筋の列に出している直前の行の読み筋）。
    // 読み筋の無い行（定跡）は開かない。行は解析した局面と、そこに至った手を持つ
    const KifuAnalysisRow* item = m_deps.analysisModel->row(row);
    if (!m_deps.pvBoards || !item || item->book || !item->pv.isDisplayable() || item->pv.baseSfen().isEmpty()) return;
    m_deps.pvBoards->showPvBoard(item->pv, item->lastUsiMove);
}

void KifuAnalysisController::showError(const QString& message) const
{
    NotificationPresenter::warning(m_deps.parentWidget, tr("棋譜解析"), message);
}
