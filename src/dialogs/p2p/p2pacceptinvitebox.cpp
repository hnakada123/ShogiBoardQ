/// @file p2pacceptinvitebox.cpp
/// @brief 「招待」タブの「招待を受ける」の枠の実装

#include "p2pacceptinvitebox.h"

#include <QCheckBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "apptheme.h"
#include "automationmeta.h"
#include "dialogutils.h"
#include "p2pwindowtext.h"

P2pAcceptInviteBox::P2pAcceptInviteBox(P2pLobbyService* lobby, QWidget* parent)
    : QGroupBox(tr("招待を受ける"), parent)
    , m_lobby(lobby)
{
    // 上から順に進める: 入力する → 確かめる → 結果を見る → 接続する
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(DialogUtils::wrappedLabel(tr("受け取った合言葉を入力するか、招待文字列を貼り付けてください。"), this));
    m_inviteIn = new QPlainTextEdit(this);
    m_inviteIn->setObjectName(QStringLiteral("p2pInviteIn"));
    m_inviteIn->setMaximumHeight(56);
    AutomationMeta::setAccess(m_inviteIn, AutomationMeta::Access::Sensitive);
    connect(m_inviteIn, &QPlainTextEdit::textChanged, this, &P2pAcceptInviteBox::onInputChanged);
    layout->addWidget(m_inviteIn);
    m_inspectInvite = new QPushButton(tr("確かめる"), this);
    m_inspectInvite->setObjectName(QStringLiteral("p2pInspectInvite"));
    connect(m_inspectInvite, &QPushButton::clicked, this, &P2pAcceptInviteBox::onInspectInvite);
    layout->addWidget(m_inspectInvite);
    m_inviteInInfo = DialogUtils::wrappedLabel(QString(), this);
    m_inviteInInfo->setObjectName(QStringLiteral("p2pInviteInfo"));
    m_inviteInInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_inviteInInfo);
    m_allowPrivate = new QCheckBox(tr("上の私設アドレス（同じLANの相手）へ接続してよい"), this);
    m_allowPrivate->setObjectName(QStringLiteral("p2pAllowPrivate"));
    m_allowPrivate->setVisible(false);
    layout->addWidget(m_allowPrivate);
    m_connectInvite = new QPushButton(tr("接続する"), this);
    m_connectInvite->setObjectName(QStringLiteral("p2pConnectInvite"));
    AppTheme::setRole(m_connectInvite, AppTheme::Role::PrimaryAction);
    m_connectInvite->setEnabled(false);
    connect(m_connectInvite, &QPushButton::clicked, this, &P2pAcceptInviteBox::connectClicked);
    layout->addWidget(m_connectInvite);
    layout->addWidget(DialogUtils::wrappedLabel(
        tr("接続しただけでは対局は始まりません。条件確認画面で相手のプレイヤーIDを確かめてから開始します。"), this));
    layout->addStretch();

    // ロビーは表示のために読むだけ（操作は意図のシグナルで知らせる）
    if (m_lobby) {
        connect(m_lobby, &P2pLobbyService::inviteInspected, this, &P2pAcceptInviteBox::onInviteInspected);
        connect(m_lobby, &P2pLobbyService::inspectRejected, this, &P2pAcceptInviteBox::onInspectRejected);
    }
}

void P2pAcceptInviteBox::setAvailable(bool available)
{
    m_inspectInvite->setEnabled(available);
    if (!available) m_connectInvite->setEnabled(false);
}

void P2pAcceptInviteBox::setInfoText(const QString& text)
{
    DialogUtils::setWrappedText(m_inviteInInfo, text);
}

void P2pAcceptInviteBox::showConnectResult(const QString& text)
{
    m_connecting = false;
    setInfoText(text);
    emit contentResized();
}

void P2pAcceptInviteBox::clearConnectProgress()
{
    if (!m_connecting) return;
    m_connecting = false;
    setInfoText(QString());
}

void P2pAcceptInviteBox::onInspectInvite()
{
    if (!m_lobby) return;
    m_connectInvite->setEnabled(false);
    m_allowPrivate->setVisible(false);
    setInfoText(tr("確かめています…"));
    const QString input = m_inviteIn->toPlainText();
    m_inspectingCode = !P2pWindowText::isInviteString(input);
    m_inspectedKind.reset();
    emit inspectRequested(P2pWindowText::inviteInput(input));
}

void P2pAcceptInviteBox::onInviteInspected(const P2pLobbyService::InviteInfo& info)
{
    m_inspectedKind = info.kind;
    QStringList lines;
    if (info.kind == PeerIpc::InviteKind::LanCode) {
        // 同じ LAN の合言葉には、相手の PeerId と期限が入っていない（期限は招待した側が確かめる）
        lines << tr("合言葉を読みました（同じLANの相手の招待）。");
    } else {
        // 協力ノードを使う合言葉は、協力ノードから引き取った招待の中身が分かる
        if (info.kind == PeerIpc::InviteKind::NodeCode) lines << tr("合言葉の招待を、協力ノードから受け取りました。");
        lines << tr("招待した相手のPeerId: %1…").arg(info.peerId.left(16));
        lines << tr("期限: %1").arg(P2pWindowText::dateTimeText(info.expiresAt));
    }
    lines << tr("到達候補: %1 件（使える候補 %2 件）").arg(info.addressCount).arg(info.usableAddressCount);
    if (!info.privateAddresses.isEmpty()) {
        lines << tr("私設アドレス（同じLANの相手）:");
        lines << info.privateAddresses;
    }
    // つなげる接続先が無ければ「接続する」を押せない。その理由と直し方を添える
    const bool connectable = info.usableAddressCount > 0 || !info.privateAddresses.isEmpty();
    if (!connectable) lines << P2pWindowText::unusableInviteText(info.kind, m_lobby && m_lobby->relayOnly());
    setInfoText(lines.join(QLatin1Char('\n')));
    m_allowPrivate->setChecked(false);
    m_allowPrivate->setVisible(!info.privateAddresses.isEmpty());
    m_connectInvite->setEnabled(connectable);
    emit contentResized();
}

void P2pAcceptInviteBox::onInspectRejected(PeerIpc::InviteRejection rejection)
{
    setInfoText(P2pWindowText::inviteRejectionText(rejection, m_inspectingCode));
    emit contentResized();
}

void P2pAcceptInviteBox::onInputChanged()
{
    m_inspectedKind.reset();
    m_inspectingCode = false;
    m_connectInvite->setEnabled(false);
    m_allowPrivate->setChecked(false);
    m_allowPrivate->setVisible(false);
    if (!m_connecting) setInfoText(QString());
    emit contentResized();
}

void P2pAcceptInviteBox::startConnect()
{
    m_connectInvite->setEnabled(false);
    const QString input = m_inviteIn->toPlainText();
    // 合言葉は、確かめた結果で、同じ LAN の合言葉（接続先が入っている）か、協力ノードを使う合言葉かが分かる
    using Attempt = P2pLobbyService::ConnectAttempt;
    const Attempt attempt = P2pWindowText::isInviteString(input) ? Attempt::InviteString
                            : m_inspectedKind == PeerIpc::InviteKind::LanCode ? Attempt::LanCode
                                                                              : Attempt::NodeCode;
    const QString invite = P2pWindowText::inviteInput(input);
    const bool allowPrivate = m_allowPrivate->isChecked();
    // 招待文字列・合言葉はもう使わない（ログ・設定に残さない）
    m_inspectedKind.reset();
    m_inspectingCode = false;
    m_allowPrivate->setChecked(false);
    m_allowPrivate->setVisible(false);
    {
        const QSignalBlocker block(m_inviteIn);
        m_inviteIn->clear();
    }
    setInfoText(tr("接続しています…"));
    m_connecting = true;
    emit contentResized();
    // 途中の表示を出してから頼む（すぐに断られたときも、終わりの知らせで表示が替わる）
    emit connectRequested(invite, attempt, allowPrivate);
}
