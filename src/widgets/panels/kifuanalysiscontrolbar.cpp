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

namespace {

/// 部品の間
constexpr int kSpacing = 6;
/// 進み具合の棒の幅。ドックが狭いときは、状態の文より先に縮める（最小の幅も入らなければ隠す）
constexpr int kProgressWidth = 160;
constexpr int kMinimumProgressWidth = 48;
/// 状態の文に残す幅（「解析完了 · 104局面」が読める幅。最も狭いドックでは、それより長い文の残りは切れる）
constexpr int kMinimumStatusWidth = 112;

class ShrinkableProgressBar : public QProgressBar
{
public:
    explicit ShrinkableProgressBar(QWidget* parent)
        : QProgressBar(parent)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setMinimumWidth(kMinimumProgressWidth);
        setMaximumWidth(kProgressWidth);
    }
    QSize sizeHint() const override { return {kProgressWidth, QProgressBar::sizeHint().height()}; }
};

} // namespace

KifuAnalysisControlBar::KifuAnalysisControlBar(FontSizeHelper* fontSize, QWidget* parent)
    : QWidget(parent)
    , m_engineLabel(new ElideLabel(this))
    , m_statusLabel(new QLabel(this))
    , m_progressBar(new ShrinkableProgressBar(this))
{
    m_fontDecrease = new QPushButton(this);
    m_fontIncrease = new QPushButton(this);
    m_fontDecrease->setObjectName(QStringLiteral("analysisFontDecrease"));
    m_fontIncrease->setObjectName(QStringLiteral("analysisFontIncrease"));
    new FontSizeControl(m_fontDecrease, m_fontIncrease, fontSize);

    m_stopButton = new QPushButton(tr("解析中止"), this);
    m_stopButton->setObjectName(QStringLiteral("analysisStopButton"));
    AppTheme::setRole(m_stopButton, AppTheme::Role::DangerAction);
    m_stopButton->setEnabled(false);
    connect(m_stopButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::stopRequested);

    m_followButton = new QPushButton(tr("解析を追う"), this);
    m_followButton->setObjectName(QStringLiteral("analysisFollowButton"));
    m_followButton->setCheckable(true);
    m_followButton->setToolTip(tr("オンの間は、解析している局面を盤と棋譜に出します。"
                                  "棋譜や結果の表で別の手を選ぶとオフになり、解析を続けたまま済んだ局面を見られます。"));
    PanelButton::setup(m_followButton);
    connect(m_followButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::followingChosen);

    m_recordButton = new QPushButton(tr("棋譜に残す…"), this);
    m_recordButton->setObjectName(QStringLiteral("analysisRecordButton"));
    m_recordButton->setToolTip(tr("解析結果を棋譜の各手のコメントに書き込みます。保存した棋譜を開くと、この表と評価値グラフに戻ります"));
    PanelButton::setup(m_recordButton);
    m_recordButton->setEnabled(false);
    connect(m_recordButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::recordRequested);

    m_drillButton = new QPushButton(tr("復習ドリル…"), this);
    m_drillButton->setObjectName(QStringLiteral("analysisDrillButton"));
    m_drillButton->setToolTip(tr("解析で見つかった悪手・疑問手などの局面を、盤上で1問ずつ解き直します"));
    PanelButton::setup(m_drillButton);
    m_drillButton->setEnabled(false);
    connect(m_drillButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::drillRequested);

    m_helpButton = new QPushButton(tr("判定の基準"), this);
    m_helpButton->setObjectName(QStringLiteral("analysisHelpButton"));
    m_helpButton->setToolTip(tr("評価値・形勢・損失・判定（緩手・疑問手・悪手）の基準と、一致率・平均損失の意味を表示します"));
    PanelButton::setup(m_helpButton);
    connect(m_helpButton, &QPushButton::clicked, this, &KifuAnalysisControlBar::helpRequested);

    m_engineLabel->setObjectName(QStringLiteral("analysisEngineLabel"));
    m_engineLabel->setTextFormat(Qt::PlainText);

    m_statusLabel->setObjectName(QStringLiteral("analysisStatusLabel"));

    m_progressBar->setObjectName(QStringLiteral("analysisProgressBar"));
    m_progressBar->setAccessibleName(tr("解析の進捗"));
    m_progressBar->setRange(0, 1);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kSpacing);
    layout->addWidget(m_stopButton);
    layout->addWidget(m_engineLabel, 1);
    layout->addWidget(m_statusLabel);
    layout->addWidget(m_progressBar);
    layout->addWidget(m_followButton);
    layout->addWidget(m_recordButton);
    layout->addWidget(m_drillButton);
    layout->addWidget(m_helpButton);
    layout->addWidget(m_fontDecrease);
    layout->addWidget(m_fontIncrease);

    updateButtons();
    showProgress(0);
}

bool KifuAnalysisControlBar::isFollowing() const
{
    return m_followButton->isChecked();
}

void KifuAnalysisControlBar::setFollowing(bool on)
{
    m_followButton->setChecked(on);
}

void KifuAnalysisControlBar::updateButtons()
{
    m_stopButton->setVisible(isRunning());
    m_followButton->setVisible(isRunning());
    m_recordButton->setVisible(!isRunning());
    m_drillButton->setVisible(!isRunning());
}

QSize KifuAnalysisControlBar::minimumSizeHint() const
{
    const auto widthOf = [](const QWidget* widget) { return widget->sizeHint().width(); };
    const int running = widthOf(m_stopButton) + widthOf(m_followButton);
    const int finished = widthOf(m_recordButton) + widthOf(m_drillButton);
    // エンジン名（幅0まで縮む）・状態の文・ボタン2つ・A-・A+ の6つを並べる
    return {kMinimumStatusWidth + qMax(running, finished) + widthOf(m_fontDecrease) + widthOf(m_fontIncrease)
                + 5 * kSpacing,
            QWidget::minimumSizeHint().height()};
}

void KifuAnalysisControlBar::fitToWidth()
{
    m_statusLabel->setMinimumWidth(0);   // QLabel の sizeHint は、付けてある最小の幅より小さくならない
    const int status = m_statusLabel->sizeHint().width();
    int others = 0;
    for (const QWidget* button : {m_stopButton, m_followButton, m_recordButton, m_drillButton, m_fontDecrease, m_fontIncrease}) {
        if (!button->isHidden()) others += button->sizeHint().width() + kSpacing;
    }
    others += kSpacing;   // エンジン名の後
    const int help = m_helpButton->sizeHint().width() + kSpacing;
    int room = width() - others - status;

    const bool showsHelp = room >= help;
    if (showsHelp) room -= help;
    m_helpButton->setVisible(showsHelp);
    m_progressBar->setVisible(m_progressWanted && room >= kMinimumProgressWidth + kSpacing);
    m_progressBar->setMaximumWidth(qBound(kMinimumProgressWidth, room - kSpacing, kProgressWidth));
    m_statusLabel->setMinimumWidth(qMax(0, status + qMin(0, room)));
}

void KifuAnalysisControlBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    fitToWidth();
}

void KifuAnalysisControlBar::begin(int totalPositions, const QString& engineName, int analyzed)
{
    m_totalPositions = qMax(1, totalPositions);
    m_engineLabel->setFullText(engineName);
    m_progressBar->setRange(0, m_totalPositions);
    m_progressWanted = true;
    m_stopButton->setEnabled(true);
    m_runState = RunState::Running;
    setFollowing(true);
    updateButtons();
    showProgress(analyzed);
}

void KifuAnalysisControlBar::finish(bool completed, int analyzed)
{
    if (!isRunning()) return;
    m_runState = completed ? RunState::Completed : RunState::Stopped;
    m_stopButton->setEnabled(false);
    updateButtons();
    showProgress(analyzed);
}

void KifuAnalysisControlBar::showStored(const QString& engineName, int analyzed)
{
    if (isRunning()) return;
    m_runState = RunState::Stored;
    m_engineLabel->setFullText(engineName);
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

void KifuAnalysisControlBar::setRecordEnabled(bool enabled)
{
    m_recordButton->setEnabled(enabled);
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
    case RunState::Stored:
        m_progressWanted = false;
        m_statusLabel->setText(tr("棋譜に残した解析結果 · %1局面").arg(analyzed));
        break;
    case RunState::Idle:
        m_statusLabel->setText(tr("解析条件を設定して、棋譜解析を開始してください。"));
        m_progressWanted = false;
        m_engineLabel->setFullText(QString());
        break;
    }
    fitToWidth();
}
