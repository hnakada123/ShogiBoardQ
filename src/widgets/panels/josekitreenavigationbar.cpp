/// @file josekitreenavigationbar.cpp
/// @brief 定跡ツリーの局面送りの列の実装

#include "josekitreenavigationbar.h"

#include "apptheme.h"
#include "flowlayout.h"
#include "panelbutton.h"
#include "stepbuttons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

JosekiTreeNavigationBar::JosekiTreeNavigationBar(QWidget *parent)
    : QWidget(parent)
{
    auto *flow = new FlowLayout(this, 2, 8, 4);

    m_stepButtons = new StepButtons(Qt::Horizontal, QStringLiteral("josekiTreeNav"), this);
    m_stepButtons->setObjectName(QStringLiteral("josekiTreeNavigation"));
    m_stepButtons->firstButton()->setToolTip(tr("最初に戻る（定跡ツリー内）"));
    m_stepButtons->back10Button()->setToolTip(tr("10手戻る（定跡ツリー内）"));
    m_stepButtons->prevButton()->setToolTip(tr("1手戻る（定跡ツリー内）"));
    m_stepButtons->nextButton()->setToolTip(tr("1手進む（定跡ツリー内）"));
    m_stepButtons->fwd10Button()->setToolTip(tr("10手進む（定跡ツリー内）"));
    m_stepButtons->lastButton()->setToolTip(tr("最後に進む（定跡ツリー内）"));

    auto *branchBox = new QWidget(this);
    auto *branchLayout = new QHBoxLayout(branchBox);
    branchLayout->setContentsMargins(0, 0, 0, 0);
    branchLayout->setSpacing(3);

    m_prevBranchButton = new QPushButton(tr("◀ 分岐"), branchBox);
    m_prevBranchButton->setObjectName(QStringLiteral("josekiTreeNavPrevBranch"));
    m_prevBranchButton->setToolTip(tr("前の分岐点へ戻る（無ければ最初に戻る・定跡ツリー内）"));
    PanelButton::setup(m_prevBranchButton);

    m_nextBranchButton = new QPushButton(tr("分岐 ▶"), branchBox);
    m_nextBranchButton->setObjectName(QStringLiteral("josekiTreeNavNextBranch"));
    m_nextBranchButton->setToolTip(tr("次の分岐点まで進む（無ければ最後まで進む・定跡ツリー内）"));
    PanelButton::setup(m_nextBranchButton);

    branchLayout->addWidget(m_prevBranchButton);
    branchLayout->addWidget(m_nextBranchButton);

    for (QPushButton *btn : {m_stepButtons->back10Button(), m_stepButtons->prevButton(),
                             m_stepButtons->nextButton(), m_stepButtons->fwd10Button(),
                             m_prevBranchButton, m_nextBranchButton}) {
        btn->setAutoRepeat(true);
        btn->setAutoRepeatDelay(400);
        btn->setAutoRepeatInterval(150);
    }

    auto *plyBox = new QWidget(this);
    auto *plyLayout = new QHBoxLayout(plyBox);
    plyLayout->setContentsMargins(0, 0, 0, 0);
    plyLayout->setSpacing(4);
    plyLayout->addWidget(new QLabel(tr("手数:"), plyBox));

    m_plySpin = new QSpinBox(plyBox);
    m_plySpin->setObjectName(QStringLiteral("josekiTreePlySpin"));
    m_plySpin->setRange(0, 0);
    m_plySpin->setKeyboardTracking(false);
    m_plySpin->setMinimumWidth(68);
    m_plySpin->setToolTip(tr("移動したい手数を入力して Enter でその手数の局面へ移動します（定跡ツリー内）"));
    plyLayout->addWidget(m_plySpin);

    m_maxPlyLabel = new QLabel(plyBox);
    m_maxPlyLabel->setObjectName(QStringLiteral("josekiTreeMaxPly"));
    m_maxPlyLabel->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_maxPlyLabel, AppTheme::Role::MutedText);
    plyLayout->addWidget(m_maxPlyLabel);

    flow->addWidget(m_stepButtons);
    flow->addWidget(branchBox);
    flow->addWidget(plyBox);

    m_stepButtons->back10Button()->setProperty("stepDelta", -10);
    m_stepButtons->prevButton()->setProperty("stepDelta", -1);
    m_stepButtons->nextButton()->setProperty("stepDelta", 1);
    m_stepButtons->fwd10Button()->setProperty("stepDelta", 10);

    connect(m_stepButtons->firstButton(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::firstRequested);
    connect(m_stepButtons->back10Button(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::onStepButtonClicked);
    connect(m_stepButtons->prevButton(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::onStepButtonClicked);
    connect(m_stepButtons->nextButton(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::onStepButtonClicked);
    connect(m_stepButtons->fwd10Button(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::onStepButtonClicked);
    connect(m_stepButtons->lastButton(), &QPushButton::clicked, this, &JosekiTreeNavigationBar::lastRequested);
    connect(m_prevBranchButton, &QPushButton::clicked, this, &JosekiTreeNavigationBar::previousBranchRequested);
    connect(m_nextBranchButton, &QPushButton::clicked, this, &JosekiTreeNavigationBar::nextBranchRequested);
    connect(m_plySpin, &QSpinBox::valueChanged, this, &JosekiTreeNavigationBar::plyRequested);
    setState(State{});
}

void JosekiTreeNavigationBar::setState(const State &state)
{
    m_stepButtons->firstButton()->setEnabled(state.canGoBack);
    m_stepButtons->back10Button()->setEnabled(state.canGoBack);
    m_stepButtons->prevButton()->setEnabled(state.canGoBack);
    m_stepButtons->nextButton()->setEnabled(state.canGoForward);
    m_stepButtons->fwd10Button()->setEnabled(state.canGoForward);
    m_stepButtons->lastButton()->setEnabled(state.canGoForward);
    m_prevBranchButton->setEnabled(state.canGoBack);
    m_nextBranchButton->setEnabled(state.canGoForward);

    const int minPly = qMax(0, state.minPly);
    const int maxInput = qMax(minPly, state.inputMaxPly);
    const int curPly = qBound(minPly, state.currentPly, maxInput);
    {
        const QSignalBlocker blocker(m_plySpin); // 表示を合わせただけで移動を頼まない
        m_plySpin->setRange(minPly, maxInput);
        m_plySpin->setValue(curPly);
    }
    m_plySpin->setEnabled(state.enabled && minPly < maxInput);

    if (!state.enabled && state.maxPly <= state.minPly) {
        m_maxPlyLabel->setText(state.minPly > 0 ? tr("/ %1手目").arg(state.minPly) : tr("/ —"));
    } else if (state.maxPlyTruncated) {
        m_maxPlyLabel->setText(tr("/ %1+手目").arg(state.maxPly));
    } else {
        m_maxPlyLabel->setText(tr("/ %1手目").arg(state.maxPly));
    }
}

void JosekiTreeNavigationBar::onStepButtonClicked()
{
    auto *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;
    bool ok = false;
    const int delta = btn->property("stepDelta").toInt(&ok);
    if (ok && delta != 0) emit stepRequested(delta);
}
