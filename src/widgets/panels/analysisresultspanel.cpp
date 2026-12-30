/// @file analysisresultspanel.cpp
/// @brief 棋譜解析の結果ドックの中身の実装

#include "analysisresultspanel.h"

#include "analysissettings.h"
#include "kifuanalysisdetailview.h"
#include "kifuanalysisfilterbar.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissplitter.h"
#include "kifuanalysissummaryview.h"
#include "kifuanalysistableview.h"
#include "logcategories.h"

#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QVBoxLayout>

AnalysisResultsPanel::AnalysisResultsPanel(QWidget* parent)
    : QWidget(parent)
    // 未保存なら 10pt から始める（棋譜解析ダイアログの文字の大きさとは別に保存する）
    , m_fontSize(AnalysisSettings::kifuAnalysisResultsFontSize)
    , m_table(new KifuAnalysisTableView(this))   // Tab キーで最初に移るのは表
    , m_controlBar(new KifuAnalysisControlBar(&m_fontSize, this))
    , m_summary(new KifuAnalysisSummaryView(this))
    , m_filterBar(new KifuAnalysisFilterBar(this))
    , m_detail(new KifuAnalysisDetailView)
    , m_splitter(new KifuAnalysisSplitter(m_table, m_detail, this))
{
    // 表の描き直しをドック・メインウィンドウへ広げない
    setAutoFillBackground(true);
    m_summary->setObjectName(QStringLiteral("analysisSummaryView"));
    m_summary->setVisible(false);

    connect(&m_fontSize, &FontSizeHelper::fontSizeChanged, this, &AnalysisResultsPanel::applyFontSize);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged,
            this, &AnalysisResultsPanel::onCurrentRowChanged);
    connect(m_table, &QTableView::clicked, this, &AnalysisResultsPanel::onRowClicked);
    connect(m_table, &PvTableView::boardRequested, this, &AnalysisResultsPanel::onViewBoardRequested);
    connect(m_table, &PvTableView::rowContextMenuAboutToShow, this, &AnalysisResultsPanel::onViewRowContextMenu);
    connect(m_controlBar, &KifuAnalysisControlBar::stopRequested, this, &AnalysisResultsPanel::stopRequested);
    connect(m_controlBar, &KifuAnalysisControlBar::followingChosen, this, &AnalysisResultsPanel::followingChosen);
    connect(m_controlBar, &KifuAnalysisControlBar::drillRequested, this, &AnalysisResultsPanel::drillRequested);
    connect(m_controlBar, &KifuAnalysisControlBar::recordRequested, this, &AnalysisResultsPanel::recordRequested);
    connect(m_controlBar, &KifuAnalysisControlBar::helpRequested, this, &AnalysisResultsPanel::helpRequested);
    connect(m_summary, &KifuAnalysisSummaryView::qualityRequested, this, &AnalysisResultsPanel::onQualityRequested);
    connect(m_summary, &KifuAnalysisSummaryView::rowRequested, this, &AnalysisResultsPanel::onLargestLossRequested);
    connect(m_summary, &KifuAnalysisSummaryView::helpRequested, this, &AnalysisResultsPanel::helpRequested);
    connect(m_filterBar, &KifuAnalysisFilterBar::filterRequested, this, &AnalysisResultsPanel::setFilter);
    connect(m_detail, &KifuAnalysisDetailView::boardRequested, this, &AnalysisResultsPanel::onDetailBoardRequested);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 5, 8, 5);
    layout->setSpacing(4);
    layout->addWidget(m_controlBar);
    layout->addWidget(m_summary);
    layout->addWidget(m_filterBar);
    layout->addWidget(m_splitter, 1);

    applyFontSize(m_fontSize.fontSize());
}

PvTableView* AnalysisResultsPanel::view() const
{
    return m_table;
}

int AnalysisResultsPanel::analyzedCount() const
{
    return m_table->analysisModel()->rowCount();
}

void AnalysisResultsPanel::applyFontSize(int size)
{
    m_table->setFontPointSize(size);
    QFont detailFont = m_detail->font();
    detailFont.setPointSize(size);
    m_detail->setFont(detailFont);
}

// ============================================================
// 結果のモデルと解析の進み
// ============================================================

void AnalysisResultsPanel::setModel(KifuAnalysisListModel* model)
{
    if (!model || m_table->analysisModel() == model) return;
    disconnect(m_table->analysisModel(), nullptr, this, nullptr);
    m_table->setAnalysisModel(model);
    connect(model, &QAbstractItemModel::modelReset, this, &AnalysisResultsPanel::onModelReset);
    connect(model, &QAbstractItemModel::rowsInserted, this, &AnalysisResultsPanel::onRowsInserted);
    connect(model, &QAbstractItemModel::dataChanged, this, &AnalysisResultsPanel::updateSummary);
    m_detail->setModel(model);
    updateSummary();
}

void AnalysisResultsPanel::onModelReset()
{
    m_detail->showRow(-1);
    // 結果を消した（別の棋譜を開いた）ら、解析中でなければ初めの案内に戻る
    m_controlBar->setAnalyzedCount(analyzedCount());
    updateSummary();
}

void AnalysisResultsPanel::onRowsInserted()
{
    m_controlBar->setAnalyzedCount(analyzedCount());
    updateSummary();

    // 解析を追っている間は、最後に確定した表示行を選んで見せる
    if (isFollowing()) showLastRow();
}

void AnalysisResultsPanel::showLastRow()
{
    const QModelIndex last = m_table->model()->index(m_table->model()->rowCount() - 1, 0);
    if (!last.isValid()) return;
    // 棋譜は解析の進み具合で移っているので、利用者の選択としては知らせない
    const QScopedValueRollback<bool> suppress(m_suppressSelectionSignal, true);
    m_table->setCurrentIndex(last);
    m_table->scrollToRow(last);
}

void AnalysisResultsPanel::setFollowing(bool on)
{
    m_controlBar->setFollowing(on);
    if (isFollowing()) showLastRow();
}

void AnalysisResultsPanel::beginAnalysis(int totalPositions, const QString& engineName)
{
    m_controlBar->begin(totalPositions, engineName, analyzedCount());
    updateActionButtons();
}

void AnalysisResultsPanel::finishAnalysis(bool completed)
{
    m_controlBar->finish(completed, analyzedCount());
    updateActionButtons();
}

void AnalysisResultsPanel::showStoredResults(const QString& engineName)
{
    m_controlBar->showStored(engineName, analyzedCount());
    updateActionButtons();
}

void AnalysisResultsPanel::updateSummary()
{
    m_summary->refresh(m_table->analysisModel());
    m_summary->setVisible(!m_summary->isEmpty());
    updateFilterBar();
    updateActionButtons();
}

void AnalysisResultsPanel::setDrillAllowed(bool allowed)
{
    if (m_drillAllowed == allowed) return;
    m_drillAllowed = allowed;
    updateActionButtons();
}

void AnalysisResultsPanel::setRecordAllowed(bool allowed)
{
    m_recordAllowed = allowed;
    updateActionButtons();
}

bool AnalysisResultsPanel::hasDrillableRows() const
{
    const KifuAnalysisListModel* model = m_table->analysisModel();
    if (!model) return false;
    for (int i = 0; i < model->rowCount(); ++i) {
        const KifuAnalysisRow* item = model->row(i);
        if (item && item->hasComparableCandidate() && !item->matchesCandidate()) return true;
    }
    return false;
}

void AnalysisResultsPanel::updateActionButtons()
{
    const bool finished = !m_controlBar->isRunning();
    m_controlBar->setDrillEnabled(m_drillAllowed && finished && hasDrillableRows());
    m_controlBar->setRecordEnabled(m_recordAllowed && finished && analyzedCount() > 0);
}

// ============================================================
// 行の選択
// ============================================================

void AnalysisResultsPanel::selectRow(int sourceRow)
{
    if (isFollowing()) return;
    // 表示の同期を利用者の選択として通知しない。ビューには選択変更を伝えて再描画させる。
    const QScopedValueRollback<bool> suppress(m_suppressSelectionSignal, true);
    const QModelIndex index = m_table->indexOfRow(sourceRow);
    if (!index.isValid()) {
        m_table->clearRowSelection();
        m_detail->showRow(-1);
        return;
    }
    if (m_table->currentIndex().row() != index.row()) {
        m_table->selectionModel()->setCurrentIndex(
            index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    m_table->scrollToRow(index);
}

void AnalysisResultsPanel::onCurrentRowChanged(const QModelIndex& current)
{
    const int sourceRow = m_table->sourceRow(current.row());
    // 選んだ手の説明は、解析中（最後に確定した行）も表示中の局面に合わせたときも出す
    m_detail->showRow(sourceRow);
    m_splitter->scheduleFit();   // 案内の文から説明に替わると、要る高さが変わる
    if (sourceRow < 0 || m_suppressSelectionSignal) return;

    qCDebug(lcAnalysis).noquote() << "onCurrentRowChanged: row=" << sourceRow;
    emit rowSelected(sourceRow);
}

void AnalysisResultsPanel::onRowClicked(const QModelIndex& index)
{
    // 追っている間の選択は棋譜を動かしていないので、押された行へ棋譜を移す（「盤面」は読み筋を開くだけ）
    if (!isFollowing() || index.column() == KifuAnalysisListModel::BoardColumn) return;
    const int sourceRow = m_table->sourceRow(index.row());
    if (sourceRow >= 0) emit rowSelected(sourceRow);
}

void AnalysisResultsPanel::onLargestLossRequested(int sourceRow)
{
    // 絞り込みで隠れている行なら解除してから選ぶ（選ぶと棋譜がその手へ移る）
    if (!m_table->analysisModel()->row(sourceRow)) return;
    if (!m_table->indexOfRow(sourceRow).isValid()) setFilter(KifuAnalysisFilter{});
    const QModelIndex index = m_table->indexOfRow(sourceRow);
    if (!index.isValid()) return;
    m_table->selectionModel()->setCurrentIndex(
        index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_table->scrollToRow(index, QAbstractItemView::PositionAtCenter);
}

void AnalysisResultsPanel::onViewBoardRequested(int viewRow)
{
    // 表の読み筋は指す前の局面（直前の行）の読み筋。その読み筋を持つ行を知らせる
    onDetailBoardRequested(m_table->analysisModel()->bestLineRow(m_table->sourceRow(viewRow)));
}

void AnalysisResultsPanel::onDetailBoardRequested(int sourceRow)
{
    if (sourceRow < 0) return;
    qCDebug(lcAnalysis).noquote() << "boardRequested: row=" << sourceRow;
    emit boardRequested(sourceRow);
}

void AnalysisResultsPanel::onViewRowContextMenu(int viewRow, QMenu* menu)
{
    const int sourceRow = m_table->sourceRow(viewRow);
    if (sourceRow >= 0) emit rowContextMenuAboutToShow(sourceRow, menu);
}

// ============================================================
// 表に出す手の絞り込み
// ============================================================

KifuAnalysisFilter AnalysisResultsPanel::filter() const
{
    return m_table->filter();
}

void AnalysisResultsPanel::setFilter(const KifuAnalysisFilter& filter)
{
    if (m_table->filter() == filter) return;
    m_table->setFilter(filter);
    updateFilterBar();
}

void AnalysisResultsPanel::updateFilterBar()
{
    m_filterBar->setFilter(m_table->filter(), m_table->model()->rowCount());
}

void AnalysisResultsPanel::onQualityRequested(Turn side, KifuAnalysisRow::MoveQuality quality)
{
    setFilter(KifuAnalysisFilter::onlyQuality(
        side == Turn::Black ? KifuAnalysisFilter::Side::Black : KifuAnalysisFilter::Side::White, quality));
}
