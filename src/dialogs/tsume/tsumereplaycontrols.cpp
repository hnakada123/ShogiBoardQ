/// @file tsumereplaycontrols.cpp
/// @brief 詰将棋の手順の再生の操作欄の実装

#include "tsumereplaycontrols.h"

#include "tsumelinereplay.h"

#include <QHBoxLayout>
#include <QPushButton>

TsumeReplayControls::TsumeReplayControls(TsumePlayCoordinator* coordinator, QWidget* parent)
    : QWidget(parent)
    , m_coordinator(coordinator)
{
    setObjectName(QStringLiteral("tsumeReplayControls"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);

    m_first = addButton(tr("開始局面へ"), QStringLiteral("tsumeSolutionFirst"));
    m_previous = addButton(tr("1手戻る"), QStringLiteral("tsumeSolutionPrevious"));
    m_next = addButton(tr("1手進む"), QStringLiteral("tsumeSolutionNext"));
    m_last = addButton(tr("詰み局面へ"), QStringLiteral("tsumeSolutionLast"));
    m_leaveVariation = addButton(tr("元の手順に戻る"), QStringLiteral("tsumeLeaveVariation"));
    m_leaveVariation->setToolTip(tr("別の応手の手順をやめて、分かれる前の局面に戻ります。"));
    row->addStretch();

    connect(m_first, &QPushButton::clicked, this, &TsumeReplayControls::goFirst);
    connect(m_previous, &QPushButton::clicked, this, &TsumeReplayControls::goPrevious);
    connect(m_next, &QPushButton::clicked, this, &TsumeReplayControls::goNext);
    connect(m_last, &QPushButton::clicked, this, &TsumeReplayControls::goLast);
    connect(m_leaveVariation, &QPushButton::clicked, m_coordinator, &TsumePlayCoordinator::leaveVariation);
}

QPushButton* TsumeReplayControls::addButton(const QString& text, const QString& name)
{
    auto* button = new QPushButton(text, this);
    button->setObjectName(name);
    button->setAutoDefault(false);
    layout()->addWidget(button);
    return button;
}

void TsumeReplayControls::applyStates(const TsumePlayCoordinator::ControlStates& states)
{
    m_first->setEnabled(states.replayBack);
    m_previous->setEnabled(states.replayBack);
    m_next->setEnabled(states.replayForward);
    m_last->setEnabled(states.replayForward);
    m_leaveVariation->setEnabled(states.leaveVariation);
}

void TsumeReplayControls::goFirst() { m_coordinator->seekReplay(0); }
void TsumeReplayControls::goPrevious() { m_coordinator->seekReplay(m_coordinator->replay()->currentPly() - 1); }
void TsumeReplayControls::goNext() { m_coordinator->seekReplay(m_coordinator->replay()->currentPly() + 1); }
void TsumeReplayControls::goLast() { m_coordinator->seekReplay(m_coordinator->replay()->totalPlies()); }
