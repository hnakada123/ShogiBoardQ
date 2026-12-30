/// @file evaluationchartwidget.cpp
/// @brief 評価値グラフの構築・軸更新・棋譜ナビゲーション
#include "evaluationchartwidget.h"
#include "themecolors.h"
#include "evaluationchartview.h"
#include "evaluationseries.h"
#include "scoretext.h"
#include "stepbuttons.h"

#include <QComboBox>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

EvaluationChartWidget::EvaluationChartWidget(QWidget* parent)
    : QWidget(parent)
    , m_chartView(new EvaluationChartView(this))
    , m_settings(AnalysisSettings::evalChart())
    , m_flushTimer(new QTimer(this))
    , m_ownSeries(new EvaluationSeries(this))
{
    m_axes = EvaluationChartRange::compute(m_settings, 0, 0, m_plotSize);
    m_chartView->setAxes(m_axes, m_settings.winRateMode);
    setupChartViewAndLayout();
    m_flushTimer->setSingleShot(true);
    connect(m_flushTimer, &QTimer::timeout, this, &EvaluationChartWidget::flushPendingScores);
    setSeries(m_ownSeries);
    applyFontSize();
    refreshData();
}

EvaluationChartWidget::~EvaluationChartWidget() = default;

void EvaluationChartWidget::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && m_flushTimer) {
        applyFontSize();
        updateNavigationPlacement();
    }
}

void EvaluationChartWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateNavigationPlacement();
}

void EvaluationChartWidget::setupChartViewAndLayout()
{
    m_chartView->installEventFilter(this);
    setupTooltip();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createToolbar());
    layout->addWidget(m_chartView, 1);
    // 画面の低いPCでも盤と一緒に収まる高さにする（既定の配置では、もっと高く開く）
    setMinimumSize(320, 150);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect(m_chartView, &EvaluationChartView::plotAreaChanged, this, &EvaluationChartWidget::onPlotAreaChanged);
}

QSize EvaluationChartWidget::sizeHint() const
{
    // 移した先の高さは、そこにあるドックとこの値の比で分けられる（棋譜の下なら、約半分になる）
    constexpr int kUsefulHeight = 480;
    return QWidget::sizeHint().expandedTo(QSize(minimumWidth(), kUsefulHeight));
}

QWidget* EvaluationChartWidget::createToolbar()
{
    auto* toolbar = new QWidget(this);
    m_toolbarLayout = new QGridLayout(toolbar);
    m_toolbarLayout->setContentsMargins(12, 4, 12, 4);
    m_toolbarLayout->setHorizontalSpacing(8);
    m_toolbarLayout->setVerticalSpacing(4);
    // 左右の列を同じ幅にして、ナビゲーションボタンを中央に置く。
    m_toolbarLayout->setColumnStretch(0, 1);
    m_toolbarLayout->setColumnStretch(2, 1);
    // 表示形式（評価値・勝率）と表示範囲（自動・固定）の切替
    m_rangeSelector = new QWidget(toolbar);
    auto* rangeLayout = new QHBoxLayout(m_rangeSelector);
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    rangeLayout->setSpacing(6);
    m_displayMode = new QComboBox(m_rangeSelector);
    m_displayMode->setObjectName(QStringLiteral("evalDisplayMode"));
    m_displayMode->setAccessibleName(tr("グラフの表示形式"));
    m_displayMode->setToolTip(tr("縦軸を先手の勝率（%）または評価値で表示します。"));
    m_displayMode->addItems({tr("評価値"), tr("勝率")});
    m_displayMode->setCurrentIndex(m_settings.winRateMode ? 1 : 0);
    connect(m_displayMode, &QComboBox::currentIndexChanged, this, &EvaluationChartWidget::onDisplayModeChanged);
    m_rangeMode = new QComboBox(m_rangeSelector);
    m_rangeMode->setObjectName(QStringLiteral("evalRangeMode"));
    m_rangeMode->setAccessibleName(tr("表示範囲"));
    m_rangeMode->setToolTip(tr("グラフの表示範囲（自動／手動固定）を切り替えます。"));
    m_rangeMode->addItems({tr("自動"), tr("手動固定")});
    m_rangeMode->setCurrentIndex(m_settings.automatic ? 0 : 1);
    rangeLayout->addWidget(m_displayMode);
    rangeLayout->addWidget(m_rangeMode);
    connect(m_rangeMode, &QComboBox::currentIndexChanged, this, &EvaluationChartWidget::onRangeModeChanged);
    m_settingsButton = new QPushButton(tr("表示設定…"), toolbar);
    m_settingsButton->setObjectName(QStringLiteral("evalDisplaySettings"));
    connect(m_settingsButton, &QPushButton::clicked, this, &EvaluationChartWidget::settingsRequested);
    m_toolbarLayout->addWidget(m_rangeSelector, 0, 0, Qt::AlignLeft);
    m_navBar = new StepButtons(Qt::Horizontal, QStringLiteral("evalNav"), toolbar);
    m_navBar->setObjectName(QStringLiteral("evalNavigation"));
    m_toolbarLayout->addWidget(m_navBar, 0, 1);
    m_toolbarLayout->addWidget(m_settingsButton, 0, 2, Qt::AlignRight);
    return toolbar;
}

void EvaluationChartWidget::updateNavigationPlacement()
{
    if (!m_toolbarLayout) return;
    // 表示範囲・表示設定と同じ行に収まらない幅では、ボタンを2行目の中央に回す。
    const QMargins margins = m_toolbarLayout->contentsMargins();
    const int inlineWidth = margins.left() + margins.right() + 2 * m_toolbarLayout->horizontalSpacing()
        + m_rangeSelector->sizeHint().width() + m_navBar->sizeHint().width()
        + m_settingsButton->sizeHint().width();
    const bool wrapped = width() < inlineWidth;
    if (wrapped == m_navBarWrapped) return;
    m_navBarWrapped = wrapped;
    m_toolbarLayout->removeWidget(m_navBar);
    if (wrapped) m_toolbarLayout->addWidget(m_navBar, 1, 0, 1, 3, Qt::AlignHCenter);
    else m_toolbarLayout->addWidget(m_navBar, 0, 1);
}

QWidget* EvaluationChartWidget::chartViewWidget() const { return m_chartView; }

void EvaluationChartWidget::setChartSettings(const EvaluationChartSettings& settings)
{
    const EvaluationChartSettings normalized = settings.normalized();
    const bool fontChanged = normalized.labelFontSize != m_settings.labelFontSize;
    const bool modeChanged = normalized.winRateMode != m_settings.winRateMode;
    m_settings = normalized;
    AnalysisSettings::evalChart.set(m_settings);
    if (m_displayMode) {
        const QSignalBlocker blocker(m_displayMode);
        m_displayMode->setCurrentIndex(m_settings.winRateMode ? 1 : 0);
    }
    if (m_rangeMode) {
        const QSignalBlocker blocker(m_rangeMode);
        m_rangeMode->setCurrentIndex(m_settings.automatic ? 0 : 1);
    }
    if (fontChanged) applyFontSize();
    updateAxes(modeChanged);
}

void EvaluationChartWidget::onDisplayModeChanged(int index)
{
    EvaluationChartSettings settings = m_settings;
    settings.winRateMode = index == 1;
    setChartSettings(settings);
}

void EvaluationChartWidget::onRangeModeChanged(int index)
{
    EvaluationChartSettings settings = m_settings;
    settings.automatic = index == 0;
    setChartSettings(settings);
}

bool EvaluationChartWidget::updateAxes(bool forceY)
{
    const EvaluationChartAxes axes = EvaluationChartRange::compute(m_settings, m_maxCp, m_maxPly, m_plotSize);
    const bool yChanged = forceY || axes.yLimit != m_axes.yLimit || axes.yInterval != m_axes.yInterval;
    const bool xChanged = axes.xLimit != m_axes.xLimit || axes.xInterval != m_axes.xInterval;
    if (!yChanged && !xChanged) return false;
    m_axes = axes;
    m_chartView->setAxes(m_axes, m_settings.winRateMode);
    if (yChanged) rebuildSeries();
    updatePresentation();
    clearHover();
    return yChanged;
}

void EvaluationChartWidget::applyFontSize()
{
    QFont labels = font();
    labels.setPointSize(m_settings.labelFontSize);
    m_chartView->setFont(labels);
    onPlotAreaChanged();
}

void EvaluationChartWidget::onPlotAreaChanged()
{
    const QSizeF plotSize = m_chartView->plotArea().size();
    if (plotSize.width() > 0 && plotSize.height() > 0 && plotSize != m_plotSize) {
        m_plotSize = plotSize;
        updateAxes();
    }
    updatePresentation();
    clearHover();
}

// 棋譜の現在行が動くたびに呼ばれる（対局中は1手ごとに setRecordLength と続けて呼ばれる）。
// 点と横軸の長さが前の refreshData と同じなら、表示範囲と点は変わらないので、現在の手の線と表示だけを更新する
void EvaluationChartWidget::setCurrentPly(int ply)
{
    m_currentPly = qMax(0, ply);
    const int maxVisitedPly = qMax(m_maxVisitedPly, m_currentPly);
    if (!m_scoresChanged && maxVisitedPly == m_maxVisitedPly) {
        showCurrentPly();
        return;
    }
    m_maxVisitedPly = maxVisitedPly;
    refreshData();
}

void EvaluationChartWidget::setRecordLength(int plies)
{
    const int length = qMax(0, plies);
    if (m_flushTimer->isActive() && m_scoresChanged) {
        // 棋譜解析等のバッチ更新中に横軸長が変わっても、オフスクリーン再構築は 100ms フラッシュへ合流する
        m_maxVisitedPly = qMax(m_maxVisitedPly, length);
        showCurrentPly();
        return;
    }
    if (!m_scoresChanged && length == m_maxVisitedPly) {
        showCurrentPly();
        return;
    }
    m_maxVisitedPly = length;
    refreshData();
}

void EvaluationChartWidget::setNavigationEnabled(bool enabled)
{
    m_navigationEnabled = enabled;
    m_navBar->setEnabled(enabled);
}

bool EvaluationChartWidget::eventFilter(QObject* obj, QEvent* event)
{
    if (obj != m_chartView) return QWidget::eventFilter(obj, event);
    if (event->type() == QEvent::MouseMove) {
        hoverAt(static_cast<QMouseEvent*>(event)->pos());
    } else if (event->type() == QEvent::Leave) {
        clearHover();
    } else if (event->type() == QEvent::MouseButtonPress) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const QPointF chartPos(mouse->pos());
        if (mouse->button() == Qt::LeftButton && m_chartView->plotArea().contains(chartPos)) {
            if (!m_navigationEnabled) return true;
            const int ply = qMax(0, qRound(m_chartView->mapToValue(chartPos).x()));
            if (m_evaluation->analysisLineEnd() >= 0) emit analysisPlyClicked(m_evaluation->analysisLineEnd(), ply);
            else emit plyClicked(ply);
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

// ============================================================
// 生の評価データ保持・詰みと範囲外表示・バッチ更新
// ============================================================

void EvaluationChartWidget::setSeries(const EvaluationSeries* series)
{
    if (!series) series = m_ownSeries;
    if (m_evaluation == series) return;
    if (m_evaluation) disconnect(m_evaluation, nullptr, this, nullptr);
    m_evaluation = series;
    connect(m_evaluation, &EvaluationSeries::scoreAdded, this, &EvaluationChartWidget::onScoreAdded);
    connect(m_evaluation, &EvaluationSeries::scoresTrimmed, this, &EvaluationChartWidget::onScoresTrimmed);
    connect(m_evaluation, &EvaluationSeries::labelsChanged, this, &EvaluationChartWidget::onLabelsChanged);
    onScoresTrimmed(-1);
}

const QMap<int, EvaluationChartWidget::Score>& EvaluationChartWidget::scores(int side) const
{
    return m_evaluation->scores(side);
}

void EvaluationChartWidget::onScoreAdded(int /*series*/, int ply)
{
    // 点は少し待ってからまとめて描く。対局中は表示中の手の移動（setCurrentPly）ですぐ描く
    m_scoresChanged = true;
    m_pendingMaxPly = qMax(m_pendingMaxPly, ply);
    if (!m_flushTimer->isActive()) m_flushTimer->start(100);
}

void EvaluationChartWidget::onScoresTrimmed(int maxPly)
{
    m_flushTimer->stop();
    m_pendingMaxPly = 0;
    if (maxPly < 0) {
        m_currentPly = 0;
        m_maxVisitedPly = 0;
    } else {
        m_currentPly = qMin(m_currentPly, maxPly);
        m_maxVisitedPly = maxPly;
    }
    m_scoresChanged = true;
    clearHover();
    refreshData();
}

void EvaluationChartWidget::onLabelsChanged()
{
    updatePresentation();
}

qreal EvaluationChartWidget::displayedValue(const Score& score) const
{
    if (m_settings.winRateMode) return score.winRatePercent();
    // 詰みは勝ち側の端に描く（mate 0 は手番側が既に詰んでいる）
    if (score.isMate()) return score.mateSign() > 0 ? yAxisLimit() : -yAxisLimit();
    return qBound(-yAxisLimit(), score.value, yAxisLimit());
}

QString EvaluationChartWidget::scoreText(const Score& score) const
{
    if (score.isMate()) {
        // 詰みの語は表と同じ（ScoreText）。グラフは先手から見た値なので、どちらの勝ちかを添えて手数は正にする
        const QString side = score.mateSign() > 0 ? tr("先手") : tr("後手");
        const QString mate = score.mateCountKnown && score.value != 0 ? ScoreText::mateIn(qAbs(score.value))
                                                                      : ScoreText::mateUnknown();
        const QString text = tr("%1勝ち・%2").arg(side, mate);
        if (m_settings.winRateMode) return tr("%1（%2%）").arg(text).arg(score.mateSign() > 0 ? 100 : 0);
        return text;
    }
    const QString value = score.value > 0 ? QStringLiteral("+%1").arg(score.value) : QString::number(score.value);
    if (m_settings.winRateMode) {
        const double rate = score.winRatePercent();
        return tr("%1%（%2）").arg(rate, 0, 'f', 1).arg(value);
    }
    return qAbs(qint64(score.value)) > yAxisLimit() ? tr("%1（表示範囲外）").arg(value) : value;
}

QString EvaluationChartWidget::seriesName(int side) const
{
    const QString name = m_evaluation->name(side);
    if (!name.isEmpty()) return name;
    return side == 0 ? tr("先手エンジン") : tr("後手エンジン");
}

void EvaluationChartWidget::rebuildSeries()
{
    for (int side = 0; side < 2; ++side) {
        QList<QPointF> points;
        points.reserve(scores(side).size());
        for (auto it = scores(side).cbegin(); it != scores(side).cend(); ++it)
            points.append(QPointF(it.key(), displayedValue(it.value())));
        m_chartView->setSeriesPoints(side, points);
    }
    // 判定の印は1つ目の系列（棋譜解析）の点の上に出す
    QList<EvaluationChartView::MoveMark> marks;
    const QMap<int, EvaluationSeries::MoveMark>& judged = m_evaluation->moveMarks();
    for (auto it = judged.cbegin(); it != judged.cend(); ++it) {
        const auto score = scores(0).constFind(it.key());
        if (score == scores(0).cend()) continue;
        marks.append({QPointF(it.key(), displayedValue(*score)), it->blunder, it->loss, it->label});
    }
    m_chartView->setMoveMarks(marks);
}

void EvaluationChartWidget::refreshData()
{
    m_flushTimer->stop();
    m_pendingMaxPly = 0;
    clearHover();
    int maxCp = 0;
    int maxPly = m_maxVisitedPly;
    for (int side = 0; side < EvaluationSeries::kSeriesCount; ++side) {
        const QMap<int, Score>& points = scores(side);
        for (auto it = points.cbegin(); it != points.cend(); ++it) {
            maxPly = qMax(maxPly, it.key());
            if (!it->isMate()) maxCp = qMax(maxCp, qAbs(it->value));
        }
    }
    m_maxCp = maxCp;
    m_maxPly = maxPly;
    const bool rebuiltInAxes = updateAxes();
    // 対局中は棋譜欄の行追加で記録の長さだけが伸びて呼ばれる。点が変わっていなければ、
    // 点を収める縦の表示範囲が変わったときだけ系列を作り直す。
    if (!rebuiltInAxes && m_scoresChanged) rebuildSeries();
    m_scoresChanged = false;
    updatePresentation();
}

// refreshData のうち、現在の手で変わる部分（点と表示範囲が変わらないときに使う）
void EvaluationChartWidget::showCurrentPly()
{
    clearHover();
    updatePresentation();
}

void EvaluationChartWidget::updatePresentation()
{
    if (!m_chartView) return;
    QStringList values;
    EvaluationChartView::Overlay overlay;
    for (int side = 0; side < 2; ++side) {
        overlay.legends[side] = scores(side).isEmpty() ? QString() : seriesName(side);
        const auto selected = scores(side).constFind(m_currentPly);
        if (selected != scores(side).cend()) values.append(tr("%1：%2").arg(seriesName(side), scoreText(*selected)));
        for (auto it = scores(side).cbegin(); it != scores(side).cend(); ++it) {
            const bool edge = m_settings.winRateMode
                ? it->isMate()
                : (it->isMate() || qAbs(qint64(it->value)) > yAxisLimit());
            const bool highlight = it.key() == m_currentPly || (m_hoverSide == side && m_hoverPly == it.key());
            if (edge || highlight || scores(side).size() <= 40)
                overlay.markers.append({QPointF(it.key(), displayedValue(*it)),
                    EvaluationChartView::seriesColor(side), edge, highlight, side == 1});
        }
    }
    overlay.summary = tr("%1手目  |  %2").arg(m_currentPly)
        .arg(values.isEmpty() ? tr("評価値なし") : values.join(QStringLiteral("   /   ")));
    if (!m_evaluation->analysisLineName().isEmpty())
        overlay.summary.prepend(m_evaluation->analysisLineName() + QStringLiteral("  |  "));
    overlay.currentPly = m_currentPly;
    overlay.xLimit = xAxisLimit();
    overlay.centerY = m_settings.winRateMode ? 50.0 : 0.0;
    m_chartView->setOverlay(std::move(overlay));
}

void EvaluationChartWidget::flushPendingScores()
{
    m_flushTimer->stop();
    // 足された点の手数まで横軸を伸ばす。閲覧・解析中の現在手数はナビゲーション側が管理し、過去の手数へ戻さない
    const int maxVisitedPly = qMax(m_maxVisitedPly, m_pendingMaxPly);
    m_pendingMaxPly = 0;
    if (!m_scoresChanged && maxVisitedPly == m_maxVisitedPly) return;
    m_maxVisitedPly = maxVisitedPly;
    refreshData();
}

// ============================================================
// 近傍点のホバー・元の評価値を表示するツールチップ
// ============================================================

void EvaluationChartWidget::setupTooltip()
{
    m_tooltip = new QLabel(m_chartView);
    m_tooltip->setObjectName(QStringLiteral("evalTooltip"));
    m_tooltip->setTextFormat(Qt::PlainText);
    m_tooltip->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_tooltip->setStyleSheet(AppTheme::themed(QStringLiteral(
        "QLabel { background: #FFFFFF; color: #334155; border: 1px solid #CBD5E1;"
        "border-radius: 5px; padding: 7px 10px; }")));
    m_tooltip->hide();
}

void EvaluationChartWidget::clearHover()
{
    if (m_tooltip) m_tooltip->hide();
    if (m_hoverSide < 0) return;
    m_hoverSide = -1;
    m_hoverPly = -1;
    updatePresentation();
}

void EvaluationChartWidget::hoverAt(const QPoint& position)
{
    const QPointF chartPos(position);
    if (!m_chartView->plotArea().contains(chartPos)) { clearHover(); return; }
    double distance = std::numeric_limits<double>::max();
    int sideFound = -1;
    int plyFound = -1;
    const int limitPly = xAxisLimit();
    const qreal leftPlyVal = m_chartView->mapToValue(QPointF(chartPos.x() - 15.0, chartPos.y())).x();
    const qreal rightPlyVal = m_chartView->mapToValue(QPointF(chartPos.x() + 15.0, chartPos.y())).x();
    const int minPly = qMax(0, static_cast<int>(std::floor(qMin(leftPlyVal, rightPlyVal))) - 1);
    const int maxPly = qMin(limitPly, static_cast<int>(std::ceil(qMax(leftPlyVal, rightPlyVal))) + 1);
    for (int side = 0; side < 2; ++side) {
        const auto& series = scores(side);
        for (auto it = series.lowerBound(minPly); it != series.cend() && it.key() <= maxPly; ++it) {
            const QPointF point = m_chartView->mapToPosition(QPointF(it.key(), displayedValue(*it)));
            const qreal dx = qAbs(point.x() - chartPos.x());
            // 手数の範囲によらず、画面上で近い点を拾う。
            if (dx > 14) continue;
            const double candidate = dx * dx + std::pow((point.y() - chartPos.y()) * 0.15, 2);
            if (candidate < distance) { distance = candidate; sideFound = side; plyFound = it.key(); }
        }
    }
    if (sideFound < 0) { clearHover(); return; }
    // マウスが動くたびに呼ばれる。同じ点の上にいる間は、吹き出しを動かすだけにする
    // （文字の設定し直しとグラフ全体の描き直しを省く）
    const bool samePoint = (sideFound == m_hoverSide && plyFound == m_hoverPly && m_tooltip->isVisible());
    m_hoverSide = sideFound;
    m_hoverPly = plyFound;
    if (!samePoint) {
        const Score score = scores(sideFound).value(plyFound);
        m_tooltip->setFont(m_chartView->font());
        const QString caption = m_settings.winRateMode ? tr("先手勝率（元の評価値）") : tr("先手視点の評価値");
        QString text = tr("%1\n%2手目：%3\n%4")
                           .arg(seriesName(sideFound)).arg(plyFound).arg(scoreText(score), caption);
        const auto mark = m_evaluation->moveMarks().constFind(plyFound);
        if (sideFound == 0 && mark != m_evaluation->moveMarks().cend())
            text += QLatin1Char('\n') + tr("%1（勝率 -%2%）").arg(mark->label).arg(mark->loss, 0, 'f', 1);
        m_tooltip->setText(text);
        m_tooltip->adjustSize();
    }
    const int x = qBound(4, position.x() + 12, qMax(4, m_chartView->width() - m_tooltip->width() - 4));
    const int y = qBound(4, position.y() - m_tooltip->height() - 12,
                        qMax(4, m_chartView->height() - m_tooltip->height() - 4));
    m_tooltip->move(x, y);
    if (samePoint) return;
    m_tooltip->show();
    m_tooltip->raise();
    updatePresentation();
}
