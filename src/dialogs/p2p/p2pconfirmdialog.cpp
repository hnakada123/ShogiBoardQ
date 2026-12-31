/// @file p2pconfirmdialog.cpp
/// @brief P2P対局の条件確認画面の実装

#include "p2pconfirmdialog.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "apptheme.h"
#include "builtinengines.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "networksettings.h"
#include "p2pgamecoordinator.h"
#include "p2pknownpeers.h"
#include "p2pwindowtext.h"

namespace {

/// 友だちからの申し込みで、条件確認画面を出してから「開始」を押せるまでの時間
constexpr int kFriendStartDelayMs = 2000;

/// 選んでコピーできる文（相手のプレイヤーID や条件を、別の経路で見比べるときに写せる）
QLabel* selectableLabel(QWidget* parent)
{
    QLabel* label = DialogUtils::wrappedLabel(QString(), parent);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

/// 折り返すラベルの文を替える。替えたら true（呼ぶ側が、替えた後に文に合わせて高さを決め直す）
bool replaceText(QLabel* label, const QString& text)
{
    if (label->text() == text) return false;
    DialogUtils::setWrappedText(label, text);
    return true;
}

} // namespace

P2pConfirmDialog::P2pConfirmDialog(const P2pGameCoordinator* game, const P2pKnownPeers* knownPeers, bool hideUnknownNames,
                                   QWidget* parent)
    : AppDialog(parent)
    , m_game(game)
    , m_knownPeers(knownPeers)
    , m_hideUnknownNames(hideUnknownNames)
    , m_timer(new QTimer(this))
{
    setObjectName(QStringLiteral("p2pConfirmDialog"));
    setWindowTitle(tr("P2P対局の条件の確認"));
    setModal(false);
    auto* layout = new QVBoxLayout(this);
    // 文が長いので、ダイアログを小さくしても読めるようにスクロールさせる
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget(scroll);
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);

    contentLayout->addWidget(buildOpponentBox(content));
    contentLayout->addWidget(buildConditionBox(content));
    contentLayout->addStretch();

    m_unsavedNotice = selectableLabel(this);
    m_unsavedNotice->setObjectName(QStringLiteral("p2pConfirmUnsavedRecord"));
    AppTheme::setRole(m_unsavedNotice, AppTheme::Role::ErrorText);
    m_unsavedNotice->hide();
    layout->addWidget(m_unsavedNotice);
    m_remaining = selectableLabel(this);
    layout->addWidget(m_remaining);

    auto* buttons = new QDialogButtonBox(this);
    m_start = buttons->addButton(tr("開始"), QDialogButtonBox::AcceptRole);
    m_start->setObjectName(QStringLiteral("p2pConfirmStart"));
    m_cancel = buttons->addButton(tr("取りやめる"), QDialogButtonBox::RejectRole);
    m_cancel->setObjectName(QStringLiteral("p2pConfirmCancel"));
    connect(m_start, &QPushButton::clicked, this, &P2pConfirmDialog::onStart);
    connect(m_cancel, &QPushButton::clicked, this, &P2pConfirmDialog::onCancel);
    layout->addWidget(buttons);
    // 友だちからの申し込みは、利用者が待っていないときに届く。別の作業で押した Enter やクリックで始めないよう、
    // 「開始」を既定のボタンにせず、出してから少し待ってから押せるようにする（監査 2026-11-21 S9）
    if (m_game && m_game->isFriendNegotiation() && m_game->isHost()) {
        m_start->setAutoDefault(false);
        m_cancel->setDefault(true);
        m_startArmed = false;
        QTimer::singleShot(kFriendStartDelayMs, this, &P2pConfirmDialog::armStart);
    }

    DialogFontScale::Options options;
    options.size = NetworkSettings::p2pConfirmDialogSize;
    setupFontScale(NetworkSettings::p2pConfirmDialogFontSize, options);

    if (m_game) connect(m_game, &P2pGameCoordinator::negotiationChanged, this, &P2pConfirmDialog::refresh);
    connect(m_timer, &QTimer::timeout, this, &P2pConfirmDialog::onTick);
    m_timer->start(500);
    refresh();
    // 最初の時計の知らせ（0.5秒後）を待たずに、開いた時点から残りを出す
    showRemaining();
}

QGroupBox* P2pConfirmDialog::buildOpponentBox(QWidget* parent)
{
    auto* opponentBox = new QGroupBox(tr("相手"), parent);
    auto* opponentLayout = new QVBoxLayout(opponentBox);
    m_opponent = selectableLabel(opponentBox);
    m_identity = selectableLabel(opponentBox);
    // プレイヤーID は省略せずに出す（同一性を省略した表示だけで判断させない）
    m_playerId = selectableLabel(opponentBox);
    m_playerId->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_warning = selectableLabel(opponentBox);
    AppTheme::setRole(m_warning, AppTheme::Role::ErrorText);
    opponentLayout->addWidget(m_opponent);
    opponentLayout->addWidget(new QLabel(tr("相手のプレイヤーID"), opponentBox));
    opponentLayout->addWidget(m_playerId);
    opponentLayout->addWidget(m_identity);
    opponentLayout->addWidget(m_warning);
    return opponentBox;
}

QGroupBox* P2pConfirmDialog::buildConditionBox(QWidget* parent)
{
    auto* conditionBox = new QGroupBox(tr("対局の条件と記録"), parent);
    auto* conditionLayout = new QVBoxLayout(conditionBox);
    // だれが指すかは、ほかの条件に埋もれないよう先頭に太字で出す
    m_players = selectableLabel(conditionBox);
    m_players->setObjectName(QStringLiteral("p2pConfirmPlayers"));
    QFont playersFont = m_players->font();
    playersFont.setBold(true);
    m_players->setFont(playersFont);
    conditionLayout->addWidget(m_players);
    m_conditions = selectableLabel(conditionBox);
    m_conditions->setObjectName(QStringLiteral("p2pConfirmConditions"));
    conditionLayout->addWidget(m_conditions);
    return conditionBox;
}

QString P2pConfirmDialog::buildIdentityText(const P2pGameCoordinator* game, bool verified, const P2pKnownPeer* known)
{
    QStringList identity;
    // 友だち一覧からの申し込み（招待と違い、受ける側は前もって招待を作っていない）。手元の記録から作る表示なので、
    // 相手がその友だちだと確かめてから出す（監査 2026-11-13 P14 と同じ）
    if (game->isFriendNegotiation() && verified) {
        identity << (game->isHost() ? tr("友だちからの対局の申し込みです。受けるときは「開始」を押します。")
                                    : tr("友だちへの対局の申し込みです。"));
    }
    if (!verified) {
        identity << tr("相手がこのIDの持ち主かは、まだ確かめていません。このIDは相手の申告です。");
    } else {
        identity << tr("相手がこのIDの鍵の持ち主であることを確かめました。");
    }
    if (!verified) {
        identity << tr("手元の記録（付けた名前・確認済みか・対局数）は、相手がこのIDの持ち主だと確かめてから表示します。");
    } else if (known) {
        if (!known->localName.isEmpty()) identity << tr("手元で付けた名前: %1").arg(known->localName);
        identity << (known->verified ? tr("確認済みの相手です（確認コードで照合済み）。") : tr("確認コードでは照合していません。"));
        identity << tr("この相手との対局: %1局（結果が確定しなかった対局: %2局）").arg(known->games).arg(known->unconfirmed);
    } else {
        identity << tr("初めての相手です。");
    }
    return identity.join(QLatin1Char('\n'));
}

QString P2pConfirmDialog::buildWarningText(const P2pKnownPeers* knownPeers, const QString& displayName,
                                           const QByteArray& playerKey)
{
    // 名前を付けた相手と同じ表示名で、プレイヤーID が違う
    QStringList warnings;
    if (knownPeers) {
        const QList<P2pKnownPeer> sameName = knownPeers->sameNameDifferentId(displayName, playerKey);
        for (const P2pKnownPeer& other : sameName) {
            warnings << tr("「%1」と名付けた相手と同じ表示名ですが、プレイヤーIDが違います。別人の可能性があります。")
                            .arg(other.localName);
        }
    }
    return warnings.join(QLatin1Char('\n'));
}

QString P2pConfirmDialog::buildPlayersText(const P2pGameCoordinator* game)
{
    const P2p::Negotiation* n = game->negotiation();
    // だれが指すか。相手の種別は相手の申告で、双方が確定する条件（開始合意）に入る
    QStringList players;
    const P2pGameCoordinator::PlayerSetup& me = game->player();
    players << (me.isEngine() ? tr("あなたの手は、エンジン「%1」が指します。").arg(BuiltinEngines::displayName(me.engineName))
                              : tr("あなたの手は、あなた（人間）が盤で指します。"));
    if (const std::optional<P2p::PlayerKind> opponentKind = n->opponentKind()) {
        players << (*opponentKind == P2p::PlayerKind::Engine ? tr("相手の手は、エンジンが指します（相手の申告）。")
                                                             : tr("相手の手は、人間が指します（相手の申告）。"));
    }
    return players.join(QLatin1Char('\n'));
}

QString P2pConfirmDialog::buildConditionsText(const P2pGameCoordinator* game)
{
    const P2p::Negotiation* n = game->negotiation();
    QStringList conditions;
    if (n->agreement()) {
        // 2つの文のつなぎ方は言語で違う（英語は間に空白が要る）ので、つなぐ形も訳に任せる
        conditions << tr("%1%2", "side sentence followed by how the sides were decided")
                          .arg(n->iAmBlack() ? tr("あなたは先手です。") : tr("あなたは後手です。"),
                               n->sidesByCoin() ? tr("先後は双方の乱数で決めました。") : tr("先後は希望どおりです。"));
    } else {
        conditions << tr("先後を決めています…");
    }
    conditions << tr("持ち時間: %1").arg(P2pWindowText::timeControlText(n->terms()));
    conditions << P2pWindowText::rulesText(n->rules());
    conditions << P2pWindowText::recordContentsText();
    return conditions.join(QLatin1Char('\n'));
}

P2pConfirmDialog::ViewModel P2pConfirmDialog::buildViewModel(const P2pGameCoordinator* game,
                                                             const P2pKnownPeers* knownPeers, bool hideUnknownNames,
                                                             bool startArmed)
{
    ViewModel vm;
    const P2p::Negotiation* n = game ? game->negotiation() : nullptr;
    if (!n || !n->opponent()) return vm;
    const P2p::OpponentHello& opponent = *n->opponent();
    const bool verified = n->opponentVerified();
    // 手元の記録（付けた名前・確認済みか・対局数）は、相手の開始署名を確かめてから引く。申告だけの ID で引くと、
    // 確認済みの友人の ID を名乗るだけで、その友人の名前と「確認済み」が出る（実装仕様 3.4節。監査 2026-11-13 P14）
    const P2pKnownPeer* known = verified && knownPeers ? knownPeers->find(opponent.playerKey) : nullptr;
    // 表示名は相手が自由に書ける文。かぎ括弧で囲む。対局したことのない相手の名前を出さない設定も守る
    // （確かめる前は、対局したことのある相手かも分からないので出さない）
    const bool hideName = hideUnknownNames && !known;
    vm.valid = true;
    vm.opponentText = hideName ? tr("表示名: 名前は非表示")
                               : tr("表示名（自己申告）: 「%1」").arg(opponent.displayName);
    vm.playerIdText = P2pWindowText::playerIdText(opponent.playerKey);
    vm.identityText = buildIdentityText(game, verified, known);
    vm.warningText = buildWarningText(knownPeers, opponent.displayName, opponent.playerKey);
    vm.playersText = buildPlayersText(game);
    vm.conditionsText = buildConditionsText(game);
    // エンジンで指すときは、エンジンの初期化が済むまで開始を押せない（対局が始まるとすぐ時計が動く）
    const bool engineStarting = game->isEngineStarting();
    vm.canStart =
        n->stage() == P2p::Negotiation::Stage::Confirming && !n->confirmed() && !engineStarting && startArmed;
    vm.startButtonText =
        n->confirmed() ? tr("相手を待っています…") : engineStarting ? tr("エンジンを起動しています…") : tr("開始");
    return vm;
}

void P2pConfirmDialog::refresh()
{
    const ViewModel vm = buildViewModel(m_game, m_knownPeers, m_hideUnknownNames, m_startArmed);
    if (!vm.valid) return;
    // 開いた後に文が替わる（相手の開始署名を確かめると、相手の欄の行が増える）。替えたら最後に高さを決め直す
    bool changed = replaceText(m_opponent, vm.opponentText);
    changed = replaceText(m_playerId, vm.playerIdText) || changed;
    changed = replaceText(m_identity, vm.identityText) || changed;
    changed = replaceText(m_warning, vm.warningText) || changed;
    m_warning->setVisible(!vm.warningText.isEmpty());
    changed = replaceText(m_players, vm.playersText) || changed;
    changed = replaceText(m_conditions, vm.conditionsText) || changed;
    // 囲みの中のラベルまでこの場で決め直す（DialogFontScale に任せると、囲みが広がる前の、行の欠けた形を一度描く）。
    // 表示の前は何もしない（表示したときに DialogFontScale が合わせる）
    if (changed) DialogUtils::fitWrappedLabels(this);

    m_start->setEnabled(vm.canStart);
    m_start->setText(vm.startButtonText);
}

void P2pConfirmDialog::setUnsavedRecordCheck(std::function<bool()> hasUnsavedRecord)
{
    m_hasUnsavedRecord = std::move(hasUnsavedRecord);
    updateUnsavedNotice();
}

void P2pConfirmDialog::updateUnsavedNotice()
{
    const bool unsaved = m_hasUnsavedRecord && m_hasUnsavedRecord();
    if (unsaved != m_unsavedNotice->isHidden()) return;
    DialogUtils::setWrappedText(m_unsavedNotice,
                                unsaved ? tr("開いている棋譜は保存されていません。対局が始まると、新しい対局の棋譜に替わって消えます。"
                                             "残すときは、「開始」を押す前に、本体の「ファイル」から保存してください。")
                                        : QString());
    m_unsavedNotice->setVisible(unsaved);
    DialogUtils::fitWrappedLabels(this);
}

void P2pConfirmDialog::armStart()
{
    m_startArmed = true;
    refresh();
}

void P2pConfirmDialog::onTick()
{
    if (!m_game || m_game->phase() != P2pGameCoordinator::Phase::Negotiating) {
        m_timer->stop();
        QDialog::reject();
        return;
    }
    updateUnsavedNotice();
    showRemaining();
}

void P2pConfirmDialog::showRemaining()
{
    if (!m_game || m_game->phase() != P2pGameCoordinator::Phase::Negotiating) return;
    const qint64 seconds = m_game->confirmationRemainingMs() / 1000;
    m_remaining->setText(tr("あと %1 秒で取り消されます。").arg(seconds));
}

void P2pConfirmDialog::onStart()
{
    emit confirmStartRequested();
    refresh();
}

void P2pConfirmDialog::onCancel()
{
    reject();
}

void P2pConfirmDialog::reject()
{
    if (m_game && m_game->phase() == P2pGameCoordinator::Phase::Negotiating) emit cancelNegotiationRequested();
    QDialog::reject();
}
