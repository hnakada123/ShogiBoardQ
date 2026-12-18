/// @file analysisresultspanel.cpp
/// @brief 棋譜解析の結果ドックの中身の実装

#include "analysisresultspanel.h"
#include "analysissettings.h"
#include "apptheme.h"
#include "columnwidthmemory.h"
#include "elidelabel.h"
#include "fontsizecontrol.h"
#include "kifuanalysisdelegates.h"
#include "kifuanalysisdetailview.h"
#include "kifuanalysisfilterproxymodel.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissummaryview.h"
#include "logcategories.h"
#include "panelbutton.h"
#include "tablemodelutils.h"
#include "tablestyles.h"

#include <QButtonGroup>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
/// 幅を内容に合わせ、利用者が変えた幅を保存する列（読み筋より前の列）
constexpr int kSizedColumns = KifuAnalysisListModel::PvColumn;

/// 絞り込みのボタンの組（AppTheme トークンで統一し、押しているボタンを濃く塗る）
QString segmentStyle(bool first, bool last)
{
    using namespace AppTheme::Colors;
    const QString radius = first && last ? QStringLiteral("5px")
        : first ? QStringLiteral("0px; border-top-left-radius: 5px; border-bottom-left-radius: 5px")
        : last ? QStringLiteral("0px; border-top-right-radius: 5px; border-bottom-right-radius: 5px")
               : QStringLiteral("0px");
    return QStringLiteral(
               "QToolButton { background: %1; color: %2; border: 1px solid %3; padding: 2px 10px;"
               "  border-radius: %4; %5 }"
               "QToolButton:hover { background: %6; }"
               "QToolButton:checked { background: %7; color: %8; border-color: %9; }")
        .arg(QLatin1String(kSecondaryBg), QLatin1String(kSecondaryText), QLatin1String(kSecondaryBorder),
             radius, first ? QString() : QStringLiteral("margin-left: -1px;"),
             QLatin1String(kSecondaryHoverBg), QLatin1String(kToolCheckedText),
             QLatin1String(kPrimaryText), QLatin1String(kToolCheckedText));
}

QString sideName(KifuAnalysisFilter::Side side)
{
    return side == KifuAnalysisFilter::Side::Black ? AnalysisResultsPanel::tr("先手")
        : side == KifuAnalysisFilter::Side::White  ? AnalysisResultsPanel::tr("後手")
                                                    : QString();
}
} // namespace

AnalysisResultsPanel::AnalysisResultsPanel(QWidget* parent)
    : QWidget(parent)
    , m_proxyModel(new KifuAnalysisFilterProxyModel(this))
    , m_reflowTimer(new QTimer(this))
    // 未保存なら 10pt から始める（棋譜解析ダイアログの文字の大きさとは別に保存する）
    , m_fontSize(AnalysisSettings::kifuAnalysisResultsFontSize)
{
    connect(&m_fontSize, &FontSizeHelper::fontSizeChanged, this, &AnalysisResultsPanel::applyFontSize);
    m_reflowTimer->setSingleShot(true);
    m_reflowTimer->setInterval(0);
    connect(m_reflowTimer, &QTimer::timeout, this, &AnalysisResultsPanel::reflowNow);

    buildTableView();
    // 表の描き直しをドック・メインウィンドウへ広げない
    setAutoFillBackground(true);
    QHBoxLayout* buttonLayout = buildControlBar();

    m_summary = new KifuAnalysisSummaryView(this);
    m_summary->setObjectName(QStringLiteral("analysisSummaryView"));
    m_summary->setVisible(false);
    connect(m_summary, &KifuAnalysisSummaryView::qualityRequested, this, &AnalysisResultsPanel::onQualityRequested);
    connect(m_summary, &KifuAnalysisSummaryView::rowRequested, this, &AnalysisResultsPanel::onLargestLossRequested);
    connect(m_summary, &KifuAnalysisSummaryView::helpRequested, this, &AnalysisResultsPanel::helpRequested);

    QWidget* filterBar = createFilterBar();
    buildSplitterArea();

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 5, 8, 5);
    lay->setSpacing(4);
    lay->addLayout(buttonLayout);
    lay->addWidget(m_summary);
    lay->addWidget(filterBar);
    lay->addWidget(m_splitter, 1);

    // 保存されたフォントサイズを復元
    applyFontSize(m_fontSize.fontSize());
    updateFilterBar();
}

void AnalysisResultsPanel::buildTableView()
{
    // 読み筋の表（思考の表と共通）。判定・損失・形勢は札と棒で描く
    PvTableView::Columns columns;
    columns.board = KifuAnalysisListModel::BoardColumn;
    columns.pv = KifuAnalysisListModel::PvColumn;
    m_view = new PvTableView(columns, 10, this);
    m_view->setObjectName(QStringLiteral("analysisResultsTable"));
    m_view->setItemDelegateForColumn(KifuAnalysisListModel::QualityColumn, new KifuAnalysisVerdictDelegate(m_view));
    m_view->setItemDelegateForColumn(KifuAnalysisListModel::LossColumn, new KifuAnalysisLossDelegate(m_view));
    m_view->setItemDelegateForColumn(KifuAnalysisListModel::EvaluationColumn, new KifuAnalysisBalanceDelegate(m_view));

    // ヘッダー表示用に空のモデルを作成し、プロキシ経由でビューへ接続する
    auto* emptyModel = new KifuAnalysisListModel(m_view);
    m_sourceModel = emptyModel;
    m_proxyModel->setSourceModel(emptyModel);
    TableModelUtils::setModel(m_view, m_proxyModel);
    connect(m_view->selectionModel(), &QItemSelectionModel::currentRowChanged,
            this, &AnalysisResultsPanel::onTableSelectionChanged);

    m_view->setAlternatingRowColors(true);
    m_view->setTextElideMode(Qt::ElideRight);
    m_view->setAccessibleName(tr("棋譜解析結果"));
    connect(m_view, &PvTableView::boardRequested, this, &AnalysisResultsPanel::onViewBoardRequested);
    connect(m_view, &PvTableView::rowContextMenuAboutToShow, this, &AnalysisResultsPanel::onViewRowContextMenu);

    m_header = m_view->horizontalHeader();
    m_header->setMinimumSectionSize(30);
    m_header->setDefaultSectionSize(30);
    m_header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setupHeaderConfiguration();

    // 利用者が見出しの境目をドラッグした列だけ保存する（内容に合わせた自動の幅は保存しない）
    m_columnWidths = new ColumnWidthMemory(m_header, AnalysisSettings::kifuAnalysisColumnWidths(), kSizedColumns);
}

QHBoxLayout* AnalysisResultsPanel::buildControlBar()
{
    m_fontDecrease = new QPushButton(this);
    m_fontIncrease = new QPushButton(this);
    m_fontDecrease->setObjectName(QStringLiteral("analysisFontDecrease"));
    m_fontIncrease->setObjectName(QStringLiteral("analysisFontIncrease"));
    new FontSizeControl(m_fontDecrease, m_fontIncrease, &m_fontSize);

    m_stopButton = new QPushButton(tr("解析中止"), this);
    m_stopButton->setObjectName(QStringLiteral("analysisStopButton"));
    AppTheme::setRole(m_stopButton, AppTheme::Role::DangerAction);
    m_stopButton->setEnabled(false);
    connect(m_stopButton, &QPushButton::clicked, this, &AnalysisResultsPanel::stopRequested);

    m_helpButton = new QPushButton(tr("判定の基準"), this);
    m_helpButton->setObjectName(QStringLiteral("analysisHelpButton"));
    m_helpButton->setToolTip(tr("評価値・形勢・損失・判定（緩手・疑問手・悪手）の基準と、一致率・平均損失の意味を表示します"));
    PanelButton::setup(m_helpButton);
    connect(m_helpButton, &QPushButton::clicked, this, &AnalysisResultsPanel::helpRequested);

    m_engineLabel = new ElideLabel(this);
    m_engineLabel->setObjectName(QStringLiteral("analysisEngineLabel"));
    m_engineLabel->setTextFormat(Qt::PlainText);

    m_statusLabel = new QLabel(tr("解析条件を設定して、棋譜解析を開始してください。"), this);
    m_statusLabel->setObjectName(QStringLiteral("analysisStatusLabel"));
    m_statusLabel->setMinimumWidth(1);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setObjectName(QStringLiteral("analysisProgressBar"));
    m_progressBar->setAccessibleName(tr("解析の進捗"));
    m_progressBar->setRange(0, 1);
    m_progressBar->setValue(0);
    m_progressBar->setFixedWidth(160);
    m_progressBar->setVisible(false);

    auto* buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(m_stopButton);
    buttonLayout->addSpacing(8);
    buttonLayout->addWidget(m_engineLabel, 1);
    buttonLayout->addSpacing(8);
    buttonLayout->addWidget(m_statusLabel);
    buttonLayout->addSpacing(8);
    buttonLayout->addWidget(m_progressBar);
    buttonLayout->addSpacing(12);
    buttonLayout->addWidget(m_helpButton);
    buttonLayout->addSpacing(4);
    buttonLayout->addWidget(m_fontDecrease);
    buttonLayout->addWidget(m_fontIncrease);
    return buttonLayout;
}

void AnalysisResultsPanel::buildSplitterArea()
{
    m_detail = new KifuAnalysisDetailView;
    connect(m_detail, &KifuAnalysisDetailView::boardRequested, this, &AnalysisResultsPanel::onDetailBoardRequested);
    m_detailArea = new QScrollArea(this);
    m_detailArea->setObjectName(QStringLiteral("analysisDetailArea"));
    m_detailArea->setFrameShape(QFrame::NoFrame);
    m_detailArea->setWidgetResizable(true);
    m_detailArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_detailArea->setBackgroundRole(QPalette::Window);
    m_detailArea->viewport()->setBackgroundRole(QPalette::Window);
    m_detailArea->setWidget(m_detail);
    m_detailArea->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);

    m_splitter = new QSplitter(Qt::Vertical, this);
    m_splitter->setObjectName(QStringLiteral("analysisResultsSplitter"));
    m_splitter->setChildrenCollapsible(true);
    m_splitter->addWidget(m_view);
    m_splitter->addWidget(m_detailArea);
    m_splitter->setCollapsible(0, false);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);
    if (const QByteArray state = AnalysisSettings::kifuAnalysisSplitterState(); !state.isEmpty())
        m_splitterAuto = !m_splitter->restoreState(state);
    connect(m_splitter, &QSplitter::splitterMoved, this, &AnalysisResultsPanel::onSplitterMoved);
    m_splitter->installEventFilter(this);
}

QWidget* AnalysisResultsPanel::createFilterBar()
{
    using namespace AppTheme::Colors;
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("analysisFilterBar"));
    bar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    const auto addGroup = [bar, layout](const QString& caption, QButtonGroup* group,
                                        const QList<std::pair<QString, QString>>& buttons) {
        auto* label = new QLabel(caption, bar);
        AppTheme::setRole(label, AppTheme::Role::MutedText);
        layout->addWidget(label);
        layout->addSpacing(6);
        for (int i = 0; i < buttons.size(); ++i) {
            auto* button = new QToolButton(bar);
            button->setObjectName(buttons.at(i).first);
            button->setText(buttons.at(i).second);
            button->setCheckable(true);
            button->setStyleSheet(segmentStyle(i == 0, i == buttons.size() - 1));
            group->addButton(button, i);
            layout->addWidget(button);
        }
        layout->addSpacing(18);
    };
    m_movesGroup = new QButtonGroup(this);
    addGroup(tr("表示する手"), m_movesGroup,
             {{QStringLiteral("analysisFilterAll"), tr("すべての手")},
              {QStringLiteral("analysisFilterJudged"), tr("判定のついた手")},
              {QStringLiteral("analysisFilterNotBest"), tr("最善手と違う手")}});
    static_assert(static_cast<int>(KifuAnalysisFilter::Moves::All) == 0
                  && static_cast<int>(KifuAnalysisFilter::Moves::Judged) == 1
                  && static_cast<int>(KifuAnalysisFilter::Moves::NotBest) == 2);
    m_sideGroup = new QButtonGroup(this);
    addGroup(tr("手番"), m_sideGroup,
             {{QStringLiteral("analysisSideBoth"), tr("両方")},
              {QStringLiteral("analysisSideBlack"), tr("▲先手")},
              {QStringLiteral("analysisSideWhite"), tr("△後手")}});
    static_assert(static_cast<int>(KifuAnalysisFilter::Side::Both) == 0
                  && static_cast<int>(KifuAnalysisFilter::Side::Black) == 1
                  && static_cast<int>(KifuAnalysisFilter::Side::White) == 2);
    m_movesGroup->button(0)->setToolTip(tr("解析したすべての手を表示します"));
    m_movesGroup->button(1)->setToolTip(tr("緩手・疑問手・悪手の手だけを表示します"));
    m_movesGroup->button(2)->setToolTip(tr("エンジンの最善手と違う手だけを表示します"));
    connect(m_movesGroup, &QButtonGroup::idClicked, this, &AnalysisResultsPanel::onMovesFilterChosen);
    connect(m_sideGroup, &QButtonGroup::idClicked, this, &AnalysisResultsPanel::onSideFilterChosen);

    // 絞り込んでいるときの札（何を出しているか・何手か・解除）
    m_filterPillBox = new QWidget(bar);
    m_filterPillBox->setObjectName(QStringLiteral("analysisFilterPillBox"));
    m_filterPillBox->setStyleSheet(QStringLiteral(
        "QWidget#analysisFilterPillBox { background: %1; border: 1px solid %2; border-radius: 12px; }")
                                       .arg(QLatin1String(kErrorBannerBg), QLatin1String(kErrorBannerBorder)));
    m_filterPillBox->setAttribute(Qt::WA_StyledBackground);
    auto* pillLayout = new QHBoxLayout(m_filterPillBox);
    pillLayout->setContentsMargins(10, 1, 2, 1);
    pillLayout->setSpacing(2);
    m_filterPill = new QLabel(m_filterPillBox);
    m_filterPill->setObjectName(QStringLiteral("analysisFilterPill"));
    m_filterPill->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }")
                                    .arg(QLatin1String(kErrorBannerText)));
    m_clearFilter = new QToolButton(m_filterPillBox);
    m_clearFilter->setObjectName(QStringLiteral("analysisFilterClear"));
    m_clearFilter->setText(QStringLiteral("×"));
    m_clearFilter->setAutoRaise(true);
    m_clearFilter->setToolTip(tr("絞り込みを解除して、すべての手を表示します"));
    m_clearFilter->setAccessibleName(tr("絞り込みを解除"));
    m_clearFilter->setStyleSheet(QStringLiteral(
        "QToolButton { color: %1; border: none; padding: 0px 6px; background: transparent; }"
        "QToolButton:hover { background: %2; border-radius: 9px; }")
                                     .arg(QLatin1String(kErrorBannerText), QLatin1String(kErrorBannerBorder)));
    connect(m_clearFilter, &QToolButton::clicked, this, &AnalysisResultsPanel::clearFilter);
    pillLayout->addWidget(m_filterPill);
    pillLayout->addWidget(m_clearFilter);
    layout->addWidget(m_filterPillBox);
    layout->addStretch(1);
    return bar;
}

int AnalysisResultsPanel::mapToSourceRow(int proxyRow) const
{
    if (proxyRow < 0) return -1;
    const QModelIndex proxyIndex = m_proxyModel->index(proxyRow, 0);
    if (!proxyIndex.isValid()) return -1;
    const QModelIndex sourceIndex = m_proxyModel->mapToSource(proxyIndex);
    return sourceIndex.isValid() ? sourceIndex.row() : -1;
}

QModelIndex AnalysisResultsPanel::mapFromSourceRow(int sourceRow, int column) const
{
    if (!m_sourceModel || sourceRow < 0 || sourceRow >= m_sourceModel->rowCount()) return {};
    return m_proxyModel->mapFromSource(m_sourceModel->index(sourceRow, column));
}

void AnalysisResultsPanel::setModel(KifuAnalysisListModel* model)
{
    if (!model || m_sourceModel == model) return;
    if (m_sourceModel) disconnect(m_sourceModel, nullptr, this, nullptr);
    m_sourceModel = model;
    m_proxyModel->setSourceModel(model);
    connectSourceModelSignals(model);
    setupHeaderConfiguration();
    m_detail->setModel(model);
    updateSummary();
    m_reflowAllRows = true;
    m_reflowTimer->start();
}

void AnalysisResultsPanel::selectRow(int sourceRow)
{
    if (m_runState == RunState::Running) return;
    // 表示の同期を利用者の選択として通知しない。ビューには選択変更を伝えて再描画させる。
    const QScopedValueRollback<bool> suppress(m_suppressSelectionSignal, true);
    const QModelIndex proxyIndex = mapFromSourceRow(sourceRow, 0);
    if (!proxyIndex.isValid()) {
        m_view->clearRowSelection();
        m_detail->showRow(-1);
        return;
    }
    if (m_view->currentIndex().row() != proxyIndex.row()) {
        m_view->selectionModel()->setCurrentIndex(
            proxyIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    m_view->scrollTo(proxyIndex);
}

void AnalysisResultsPanel::connectSourceModelSignals(KifuAnalysisListModel* model)
{
    if (!model) return;
    connect(model, &QAbstractItemModel::modelReset, this, &AnalysisResultsPanel::onModelReset);
    connect(model, &QAbstractItemModel::rowsInserted, this, &AnalysisResultsPanel::onRowsInserted);
    connect(model, &QAbstractItemModel::dataChanged, this, &AnalysisResultsPanel::onDataChanged);
    connect(model, &QAbstractItemModel::layoutChanged, this, &AnalysisResultsPanel::onLayoutChanged);
}

void AnalysisResultsPanel::setupHeaderConfiguration()
{
    m_header->setSectionResizeMode(QHeaderView::Interactive);
    m_header->setStretchLastSection(true);
    m_header->resizeSection(KifuAnalysisListModel::PvColumn, 320);
}

void AnalysisResultsPanel::reflowNow()
{
    // ユーザーが調整した列幅を保ち、自動列だけを内容に合わせる。
    static constexpr int minWidths[kSizedColumns] = {140, 70, 100, 190, 120, 40};
    QAbstractItemModel* model = m_view->model();
    const int rowCount = model ? model->rowCount() : 0;
    const bool measureAll = m_reflowAllRows || m_reflowFromRow < 0 || rowCount == 0;
    for (int col = 0; col < kSizedColumns; ++col) {
        int width = m_columnWidths->userWidth(col);
        if (width <= 0) {
            if (measureAll) {
                m_view->resizeColumnToContents(col);
                width = qMax(minWidths[col], m_header->sectionSize(col));
            } else {
                int content = 0;
                for (int row = m_reflowFromRow; row < rowCount; ++row)
                    content = qMax(content, m_view->sizeHintForIndex(model->index(row, col)).width());
                if (m_view->showGrid()) content += 1;
                width = qMax(minWidths[col], qMax(content, m_header->sectionSizeHint(col)));
                width = qMax(width, m_header->sectionSize(col));
            }
        }
        m_header->resizeSection(col, width);
    }
    m_reflowAllRows = false;
    m_reflowFromRow = -1;
}

void AnalysisResultsPanel::onModelReset()
{
    m_reflowAllRows = true;
    m_reflowTimer->start();
    // 結果を消した（別の棋譜を開いた）ら、解析中でなければ初めの案内に戻す
    if (m_runState != RunState::Running && m_sourceModel && m_sourceModel->rowCount() == 0) {
        m_runState = RunState::Idle;
    }
    m_detail->showRow(-1);
    updateProgress();
    updateSummary();
}

void AnalysisResultsPanel::onRowsInserted(const QModelIndex&, int first, int last)
{
    for (int srcRow = first; srcRow <= last; ++srcRow) {
        const QModelIndex proxyIdx = mapFromSourceRow(srcRow, 0);
        if (proxyIdx.isValid()) {
            m_reflowFromRow = m_reflowFromRow < 0 ? proxyIdx.row() : qMin(m_reflowFromRow, proxyIdx.row());
            break;
        }
    }
    m_reflowTimer->start();

    updateProgress();
    updateSummary();

    // 解析中は最後に確定した表示行を選んで見せる（解析中の選択の通知は onTableSelectionChanged が無視する）
    if (m_runState == RunState::Running) {
        const int lastProxyRow = m_proxyModel->rowCount() - 1;
        if (lastProxyRow >= 0) {
            const QModelIndex index = m_proxyModel->index(lastProxyRow, 0);
            m_view->setCurrentIndex(index);
            m_view->scrollTo(index);
        }
    }
}

void AnalysisResultsPanel::onDataChanged(const QModelIndex& topLeft, const QModelIndex&, const QList<int>&)
{
    if (topLeft.isValid()) {
        const QModelIndex proxyIdx = m_proxyModel->mapFromSource(topLeft);
        if (proxyIdx.isValid()) {
            m_reflowFromRow = m_reflowFromRow < 0 ? proxyIdx.row() : qMin(m_reflowFromRow, proxyIdx.row());
        }
    } else {
        m_reflowAllRows = true;
    }
    m_reflowTimer->start();
    updateSummary();
}

void AnalysisResultsPanel::onLayoutChanged()
{
    m_reflowAllRows = true;
    m_reflowTimer->start();
}

void AnalysisResultsPanel::onViewBoardRequested(int proxyRow)
{
    // 表の読み筋は指す前の局面（直前の行）の読み筋。その読み筋を持つ行を知らせる
    const int pvRow = m_sourceModel ? m_sourceModel->bestLineRow(mapToSourceRow(proxyRow)) : -1;
    if (pvRow < 0) return;
    qCDebug(lcAnalysis).noquote() << "onViewBoardRequested: row=" << pvRow;
    Q_EMIT boardRequested(pvRow);
}

void AnalysisResultsPanel::onViewRowContextMenu(int proxyRow, QMenu* menu)
{
    const int sourceRow = mapToSourceRow(proxyRow);
    if (sourceRow < 0) return;
    Q_EMIT rowContextMenuAboutToShow(sourceRow, menu);
}

void AnalysisResultsPanel::onDetailBoardRequested(int sourceRow)
{
    if (sourceRow < 0) return;
    qCDebug(lcAnalysis).noquote() << "onDetailBoardRequested: row=" << sourceRow;
    Q_EMIT boardRequested(sourceRow);
}

void AnalysisResultsPanel::onTableSelectionChanged(const QModelIndex& current, const QModelIndex& /*previous*/)
{
    const int sourceRow = current.isValid() ? mapToSourceRow(current.row()) : -1;
    // 選んだ手の説明は、解析中（最後に確定した行）も表示中の局面に合わせたときも出す
    m_detail->showRow(sourceRow);
    scheduleSplitterFit();   // 案内の文から説明に替わると、要る高さが変わる
    if (sourceRow < 0 || m_suppressSelectionSignal) return;

    // 解析中の選択（最後に確定した行を選んだとき）は知らせない。棋譜は解析の進み具合で移している
    if (m_runState == RunState::Running) return;

    qCDebug(lcAnalysis).noquote() << "onTableSelectionChanged: row=" << sourceRow;
    Q_EMIT rowSelected(sourceRow);
}

void AnalysisResultsPanel::beginAnalysis(int totalPositions, const QString& engineName)
{
    m_totalPositions = qMax(1, totalPositions);
    m_engineLabel->setFullText(engineName);
    m_progressBar->setRange(0, m_totalPositions);
    m_progressBar->setVisible(true);
    m_runState = RunState::Running;
    m_stopButton->setEnabled(true);
    updateProgress();
}

void AnalysisResultsPanel::finishAnalysis(bool completed)
{
    if (m_runState != RunState::Running) return;
    m_runState = completed ? RunState::Completed : RunState::Stopped;
    m_stopButton->setEnabled(false);
    updateProgress();
}

void AnalysisResultsPanel::updateProgress()
{
    const int count = m_sourceModel ? m_sourceModel->rowCount() : 0;
    m_progressBar->setValue(qMin(count, m_totalPositions));
    switch (m_runState) {
    case RunState::Running:
        m_statusLabel->setText(tr("解析中 · %1 / %2局面を解析済み").arg(count).arg(m_totalPositions));
        return;
    case RunState::Stopped:
        m_statusLabel->setText(tr("解析中止 · %1 / %2局面を解析済み").arg(count).arg(m_totalPositions));
        break;
    case RunState::Completed:
        m_progressBar->setValue(m_progressBar->maximum());
        m_statusLabel->setText(tr("解析完了 · %1局面").arg(count));
        break;
    case RunState::Idle:
        m_statusLabel->setText(tr("解析条件を設定して、棋譜解析を開始してください。"));
        m_progressBar->setVisible(false);
        m_engineLabel->setFullText(QString());
        break;
    }
}

void AnalysisResultsPanel::updateSummary()
{
    m_summary->refresh(m_sourceModel);
    m_summary->setVisible(!m_summary->isEmpty());
    updateFilterBar();
}

// ============================================================
// 表に出す手の絞り込み
// ============================================================

KifuAnalysisFilter AnalysisResultsPanel::filter() const
{
    return m_proxyModel->filter();
}

void AnalysisResultsPanel::setFilter(const KifuAnalysisFilter& filter)
{
    if (m_proxyModel->filter() == filter) return;
    m_proxyModel->setFilter(filter);
    updateFilterBar();
}

void AnalysisResultsPanel::clearFilter()
{
    setFilter(KifuAnalysisFilter{});
}

void AnalysisResultsPanel::updateFilterBar()
{
    const KifuAnalysisFilter currentFilter = m_proxyModel->filter();
    // 押しているボタン（判定の数から選んだときは「表示する手」のどれも押さない）
    const auto check = [](QButtonGroup* group, int id) {
        const QSignalBlocker blocker(group);
        group->setExclusive(false);
        const QList<QAbstractButton*> buttons = group->buttons();
        for (QAbstractButton* button : buttons) button->setChecked(group->id(button) == id);
        group->setExclusive(true);
    };
    check(m_movesGroup,
          currentFilter.moves == KifuAnalysisFilter::Moves::Quality ? -1 : static_cast<int>(currentFilter.moves));
    check(m_sideGroup, static_cast<int>(currentFilter.side));

    if (currentFilter.isAll()) {
        m_filterPillBox->setVisible(false);
        return;
    }
    const int shown = m_proxyModel->rowCount();
    QString text;
    if (currentFilter.moves == KifuAnalysisFilter::Moves::Quality) {
        const QString quality = KifuAnalysisListModel::qualityName(currentFilter.quality);
        text = currentFilter.side == KifuAnalysisFilter::Side::Both
            ? tr("%1だけを表示（%2手）").arg(quality).arg(shown)
            : tr("%1の%2だけを表示（%3手）").arg(sideName(currentFilter.side), quality).arg(shown);
    } else {
        text = tr("%1手を表示").arg(shown);
    }
    m_filterPill->setText(text);
    m_filterPillBox->setVisible(true);
}

void AnalysisResultsPanel::onMovesFilterChosen(int id)
{
    KifuAnalysisFilter next = filter();
    next.moves = static_cast<KifuAnalysisFilter::Moves>(id);
    next.quality = KifuAnalysisRow::MoveQuality::None;
    setFilter(next);
}

void AnalysisResultsPanel::onSideFilterChosen(int id)
{
    KifuAnalysisFilter next = filter();
    next.side = static_cast<KifuAnalysisFilter::Side>(id);
    setFilter(next);
}

void AnalysisResultsPanel::onQualityRequested(Turn side, KifuAnalysisRow::MoveQuality quality)
{
    setFilter(KifuAnalysisFilter::onlyQuality(
        side == Turn::Black ? KifuAnalysisFilter::Side::Black : KifuAnalysisFilter::Side::White, quality));
}

void AnalysisResultsPanel::onLargestLossRequested(int sourceRow)
{
    if (!m_sourceModel || sourceRow < 0 || sourceRow >= m_sourceModel->rowCount()) return;
    // 絞り込みで隠れている行なら解除してから選ぶ（選ぶと棋譜がその手へ移る）
    if (!mapFromSourceRow(sourceRow, 0).isValid()) clearFilter();
    const QModelIndex proxyIndex = mapFromSourceRow(sourceRow, 0);
    if (!proxyIndex.isValid()) return;
    m_view->selectionModel()->setCurrentIndex(
        proxyIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_view->scrollTo(proxyIndex, QAbstractItemView::PositionAtCenter);
}

void AnalysisResultsPanel::onSplitterMoved()
{
    // 利用者が境目を決めたら、それを保存して以後は自分で配分しない
    m_splitterAuto = false;
    AnalysisSettings::kifuAnalysisSplitterState.set(m_splitter->saveState());
}

bool AnalysisResultsPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_splitter && event->type() == QEvent::Resize) scheduleSplitterFit();
    return QWidget::eventFilter(watched, event);
}

void AnalysisResultsPanel::scheduleSplitterFit()
{
    if (!m_splitterAuto || m_splitterFitPending) return;
    m_splitterFitPending = true;
    // 境目の配分は、表の領域の大きさが決まってから（大きさの変更を処理し終えた後）に決める
    QTimer::singleShot(0, this, &AnalysisResultsPanel::fitSplitter);
}

void AnalysisResultsPanel::fitSplitter()
{
    m_splitterFitPending = false;
    if (!m_splitterAuto) return;
    const int total = m_splitter->height() - m_splitter->handleWidth();
    if (total <= 0) return;
    // 表に見出しと数行が入るなら、説明に要る高さを渡す。入らなければ説明を畳む（境目を動かせば出せる）
    const int tableRoom = m_header->sizeHint().height() + 4 * m_view->verticalHeader()->defaultSectionSize();
    const int detail = m_detail->sizeHint().height();
    const QList<int> sizes = total - detail >= tableRoom ? QList<int>{total - detail, detail} : QList<int>{total, 0};
    if (m_splitter->sizes() != sizes) m_splitter->setSizes(sizes);
}

void AnalysisResultsPanel::applyFontSize(int size)
{
    m_view->setFontPointSize(size);
    // 表は見出しと2行あれば使える。まとめと絞り込みを足しても、下段のドックで主画面を高くさせない
    m_view->setMinimumHeight(m_header->sizeHint().height() + 2 * m_view->verticalHeader()->defaultSectionSize()
                             + 2 * m_view->frameWidth());
    // 選んだ手の説明も表と同じ大きさにする
    QFont detailFont = m_detail->font();
    detailFont.setPointSize(size);
    m_detail->setFont(detailFont);
    m_reflowAllRows = true;
    m_reflowTimer->start();
}
