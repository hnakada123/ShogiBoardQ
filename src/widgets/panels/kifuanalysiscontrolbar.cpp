/// @file kifuanalysiscontrolbar.cpp
/// @brief 棋譜解析の結果ドックの操作列の実装

#include "kifuanalysiscontrolbar.h"

#include "apptheme.h"
#include "elidelabel.h"
#include "fontsizecontrol.h"
#include "panelbutton.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>

KifuAnalysisControlBar::KifuAnalysisControlBar(FontSizeHelper* fontSize, QWidget* parent)
    : QWidget(parent)
    , m_engineLabel(new ElideLabel(this))
    , m_statusLabel(new QLabel(this))
    , m_progressBar(new QProgressBar(this))
{
    auto* fontDecrease = new QPushButton(this);
    auto* fontIncrease = new QPushButton(this);
    fontDecrease->setObjectName(QStringLiteral("analysisFontDecrease"));
    fontIncrease->setObjectName(QStringLiteral("analysisFontIncrease"));
    new FontSizeControl(fontDecrease, fontIncrease, fontSize);

    m_stopButton = new QPushButton(tr("解析中止"), this);
    m_stopButton->setObjectName(QStringLiteral("analysisStopButton"));
    AppTheme::setRole(m_stopButton, AppTheme::Role::DangerAction);
    m_stopButton->setEnabled(false);
    connect(m_stopButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::stopRequested);

    m_drillButton = new QPushButton(tr("復習ドリル…"), this);
    m_drillButton->setObjectName(QStringLiteral("analysisDrillButton"));
    m_drillButton->setToolTip(tr("解析で見つかった悪手・疑問手などの局面を、盤上で1問ずつ解き直します"));
    PanelButton::setup(m_drillButton);
    m_drillButton->setEnabled(false);
    connect(m_drillButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::drillRequested);

    auto* helpButton = new QPushButton(tr("判定の基準"), this);
    helpButton->setObjectName(QStringLiteral("analysisHelpButton"));
    helpButton->setToolTip(tr("評価値・形勢・損失・判定（緩手・疑問手・悪手）の基準と、一致率・平均損失の意味を表示します"));
    PanelButton::setup(helpButton);
    connect(helpButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::helpRequested);

    m_engineLabel->setObjectName(QStringLiteral("analysisEngineLabel"));
    m_engineLabel->setTextFormat(Qt::PlainText);

    m_statusLabel->setObjectName(QStringLiteral("analysisStatusLabel"));
    m_statusLabel->setMinimumWidth(1);

    m_progressBar->setObjectName(QStringLiteral("analysisProgressBar"));
    m_progressBar->setAccessibleName(tr("解析の進捗"));
    m_progressBar->setRange(0, 1);
    m_progressBar->setFixedWidth(160);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(m_stopButton);
    layout->addSpacing(8);
    layout->addWidget(m_engineLabel, 1);
    layout->addSpacing(8);
    layout->addWidget(m_statusLabel);
    layout->addSpacing(8);
    layout->addWidget(m_progressBar);
    layout->addSpacing(12);
    layout->addWidget(m_drillButton);
    layout->addSpacing(4);
    layout->addWidget(helpButton);
    layout->addSpacing(4);
    layout->addWidget(fontDecrease);
    layout->addWidget(fontIncrease);

    showProgress(0);
}

void KifuAnalysisControlBar::begin(int totalPositions, const QString& engineName, int analyzed)
{
    m_totalPositions = qMax(1, totalPositions);
    m_engineLabel->setFullText(engineName);
    m_progressBar->setRange(0, m_totalPositions);
    m_progressBar->setVisible(true);
    m_stopButton->setEnabled(true);
    m_runState = RunState::Running;
    showProgress(analyzed);
}

void KifuAnalysisControlBar::finish(bool completed, int analyzed)
{
    if (!isRunning()) return;
    m_runState = completed ? RunState::Completed : RunState::Stopped;
    m_stopButton->setEnabled(false);
    showProgress(analyzed);
}

void KifuAnalysisControlBar::setAnalyzedCount(int analyzed)
{
    if (!isRunning() && analyzed == 0) m_runState = RunState::Idle;
    showProgress(analyzed);
}

void KifuAnalysisControlBar::setDrillEnabled(bool enabled)
{
    if (m_drillButton) m_drillButton->setEnabled(enabled);
}

void KifuAnalysisControlBar::showProgress(int analyzed)
{
    m_progressBar->setValue(qMin(analyzed, m_totalPositions));
    switch (m_runState) {
    case RunState::Running:
        m_statusLabel->setText(tr("解析中 · %1 / %2局面を解析済み").arg(analyzed).arg(m_totalPositions));
        break;
    case RunState::Stopped:
        m_statusLabel->setText(tr("解析中止 · %1 / %2局面を解析済み").arg(analyzed).arg(m_totalPositions));
        break;
    case RunState::Completed:
        m_progressBar->setValue(m_progressBar->maximum());
        m_statusLabel->setText(tr("解析完了 · %1局面").arg(analyzed));
        break;
    case RunState::Idle:
        m_statusLabel->setText(tr("解析条件を設定して、棋譜解析を開始してください。"));
        m_progressBar->setVisible(false);
        m_engineLabel->setFullText(QString());
        break;
    }
}
