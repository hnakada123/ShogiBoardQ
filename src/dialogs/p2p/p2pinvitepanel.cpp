/// @file p2pinvitepanel.cpp
/// @brief P2P対局のウィンドウの「招待」タブの実装

#include "p2pinvitepanel.h"

#include <QHBoxLayout>
#include <QVBoxLayout>

#include "p2pacceptinvitebox.h"
#include "p2pconditionsbox.h"
#include "p2pcreateinvitebox.h"

P2pInvitePanel::P2pInvitePanel(P2pLobbyService* lobby, P2pGameCoordinator* game, int player, QWidget* parent)
    : QWidget(parent)
    , m_lobby(lobby)
    , m_game(game)
{
    auto* layout = new QVBoxLayout(this);
    m_conditions = new P2pConditionsBox(player, this);
    layout->addWidget(m_conditions);
    // 招待する側と招待を受ける側は、どちらか一方を使うので、左右に並べる
    auto* columns = new QHBoxLayout;
    // 招待する側は出すものが多い（合言葉・招待文字列・注意）ので、幅を広く取る
    m_create = new P2pCreateInviteBox(lobby, this);
    columns->addWidget(m_create, 3);
    m_accept = new P2pAcceptInviteBox(lobby, this);
    columns->addWidget(m_accept, 2);
    layout->addLayout(columns);
    layout->addStretch();

    connect(m_create, &P2pCreateInviteBox::createRequested, this, &P2pInvitePanel::onCreateInvite);
    connect(m_create, &P2pCreateInviteBox::contentResized, this, &P2pInvitePanel::contentResized);
    connect(m_accept, &P2pAcceptInviteBox::inspectRequested, this, &P2pInvitePanel::inspectInviteRequested);
    connect(m_accept, &P2pAcceptInviteBox::connectClicked, this, &P2pInvitePanel::onConnectInvite);
    connect(m_accept, &P2pAcceptInviteBox::connectRequested, this, &P2pInvitePanel::connectInviteRequested);
    connect(m_accept, &P2pAcceptInviteBox::contentResized, this, &P2pInvitePanel::contentResized);
    // 司令塔は、表示のために読むだけ（操作は意図のシグナルで知らせる）
    if (m_game) {
        connect(m_game, &P2pGameCoordinator::negotiationEnded, m_accept, &P2pAcceptInviteBox::clearConnectProgress);
    }
}

// ---------------------------------------------------------------- 値と設定

P2pGameCoordinator::Conditions P2pInvitePanel::conditions() const { return m_conditions->conditions(); }
bool P2pInvitePanel::hasValidDisplayName() const { return m_conditions->hasValidDisplayName(); }
bool P2pInvitePanel::checkDisplayName() { return m_conditions->checkDisplayName(); }
void P2pInvitePanel::loadSettings() { m_conditions->loadSettings(); }
void P2pInvitePanel::saveSettings() { m_conditions->saveSettings(); }
void P2pInvitePanel::reloadEngines() { m_conditions->reloadEngines(); }

// ---------------------------------------------------------------- 表示

bool P2pInvitePanel::canStart() const
{
    return m_lobby && m_lobby->status() == P2pLobbyService::Status::Online && !(m_game && m_game->isBusy());
}

bool P2pInvitePanel::passStartGuard() const
{
    return !m_startGuard || (m_startGuard() && canStart());
}

void P2pInvitePanel::refresh()
{
    const bool busy = m_game && m_game->isBusy();
    // 交渉・対局の間は、相手に伝えた対局者を変えられない
    m_conditions->setPlayerSelectable(!busy);
    m_create->setCreateEnabled(canStart());
    m_accept->setAvailable(canStart());
}

void P2pInvitePanel::setInviteContentsText(const QString& text) { m_create->setInviteContentsText(text); }
void P2pInvitePanel::showConnectResult(const QString& text) { m_accept->showConnectResult(text); }
void P2pInvitePanel::clearConnectProgress() { m_accept->clearConnectProgress(); }

// ---------------------------------------------------------------- 操作（表示名と条件を確かめ、保存してから頼む）

void P2pInvitePanel::onCreateInvite()
{
    if (!m_lobby || !checkDisplayName() || !conditions().terms.isValid() || !passStartGuard()) return;
    saveSettings();
    m_create->clearInvite();
    emit createInviteRequested();
}

void P2pInvitePanel::onConnectInvite()
{
    if (!m_lobby || !checkDisplayName() || !passStartGuard()) return;
    saveSettings();
    m_accept->startConnect();
}
