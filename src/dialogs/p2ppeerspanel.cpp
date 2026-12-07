/// @file p2ppeerspanel.cpp
/// @brief 「相手」タブ（既知の相手の管理）の実装

#include "p2ppeerspanel.h"

#include <QAbstractTableModel>
#include <QCheckBox>
#include <QCoreApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

#include "apptheme.h"
#include "dialogutils.h"
#include "p2pfriend.h"
#include "p2pfriendpresence.h"
#include "p2pidentitystore.h"
#include "p2pknownpeers.h"
#include "p2pprotocol.h"
#include "p2pwindowtext.h"
#include "plaintooltip.h"

namespace {

/// 名前の列を先に置く（人が読むのは名前で、プレイヤーIDは確かめるときに見る）。先頭の列の項目が、相手のプレイヤーIDを持つ
enum Column { LocalName, DisplayName, PlayerId, Friend, Verified, Blocked, Games, Unconfirmed, ColumnCount };
constexpr int kKeyColumn = LocalName;

QString peersTr(const char* text)
{
    return QCoreApplication::translate("P2pPeersPanel", text);
}

} // namespace

/// 既知の相手一覧のテーブルモデル（QTableView 用）
class P2pPeersModel final : public QAbstractTableModel
{
public:
    explicit P2pPeersModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent)
    {
    }

    void setRows(QList<P2pPeersPanel::DisplayRow> rows)
    {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
        const P2pPeersPanel::DisplayRow& row = m_rows.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            switch (index.column()) {
            case LocalName: return row.localName;
            case DisplayName: return row.displayName;
            case PlayerId: return row.shortPlayerId;
            case Friend: return row.friendText;
            case Verified: return row.verifiedText;
            case Blocked: return row.blockedText;
            case Games: return row.gamesText;
            case Unconfirmed: return row.unconfirmedText;
            default: return {};
            }
        case Qt::ToolTipRole:
            if (index.column() == DisplayName) return row.displayNameToolTip;
            if (index.column() == PlayerId) return row.playerIdToolTip;
            return {};
        case Qt::UserRole:
            if (index.column() == kKeyColumn) return row.playerKey;
            return {};
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case LocalName: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "手元の名前"));
        case DisplayName: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "最後の表示名"));
        case PlayerId: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "プレイヤーID"));
        case Friend: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "友だち"));
        case Verified: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "確認済み"));
        case Blocked: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "ブロック"));
        case Games: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "対局数"));
        case Unconfirmed: return peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "未確定"));
        default: return {};
        }
    }

    int rowForKey(const QByteArray& playerKey) const
    {
        if (playerKey.isEmpty()) return -1;
        for (qsizetype i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).playerKey == playerKey) return static_cast<int>(i);
        }
        return -1;
    }

private:
    QList<P2pPeersPanel::DisplayRow> m_rows;
};

P2pPeersPanel::P2pPeersPanel(P2pKnownPeers* knownPeers, P2pIdentityStore* identity, QWidget* parent)
    : QWidget(parent)
    , m_knownPeers(knownPeers)
    , m_identity(identity)
{
    // 記録は、このタブの操作のほかに、対局の開始・結果の未確定でも変わる
    if (m_knownPeers) connect(m_knownPeers, &P2pKnownPeers::changed, this, &P2pPeersPanel::reload);
    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(tr("相手が同じ人かどうかは、プレイヤーIDで確かめます。表示名は誰でも同じものを名乗れます。"
                               "電話や対面など別の経路で確認コードを見比べ、一致したら「確認済み」にしてください。"
                               "相手のプレイヤーIDと対局の記録は、あなたの手元に残る他人の情報でもあります。"),
                            this);
    note->setWordWrap(true);
    layout->addWidget(note);
    m_model = new P2pPeersModel(this);
    m_table = new QTableView(this);
    m_table->setModel(m_model);
    m_table->setObjectName(QStringLiteral("p2pPeerTable"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 列は中身と見出しが切れない幅に合わせ、残りの幅は表示名の列に渡す（数の列を伸ばすと、数が右端に離れる）
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(DisplayName, QHeaderView::Stretch);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->verticalHeader()->setVisible(false);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &P2pPeersPanel::onSelectionChanged);
    layout->addWidget(m_table, 1);
    auto* buttons = new QHBoxLayout;
    m_rename = new QPushButton(tr("名前を付ける…"), this);
    m_rename->setObjectName(QStringLiteral("p2pPeerRename"));
    m_code = new QPushButton(tr("確認コード…"), this);
    m_code->setObjectName(QStringLiteral("p2pPeerCode"));
    m_verified = new QPushButton(this);
    m_verified->setObjectName(QStringLiteral("p2pPeerVerified"));
    m_blocked = new QPushButton(this);
    m_blocked->setObjectName(QStringLiteral("p2pPeerBlocked"));
    m_friend = new QPushButton(this);
    m_friend->setObjectName(QStringLiteral("p2pPeerFriend"));
    m_apply = new QPushButton(tr("対局を申し込む"), this);
    m_apply->setObjectName(QStringLiteral("p2pPeerApply"));
    AppTheme::setRole(m_apply, AppTheme::Role::PrimaryAction);
    m_remove = new QPushButton(tr("記録を削除"), this);
    m_remove->setObjectName(QStringLiteral("p2pPeerRemove"));
    connect(m_rename, &QPushButton::clicked, this, &P2pPeersPanel::onRename);
    connect(m_code, &QPushButton::clicked, this, &P2pPeersPanel::onShowCode);
    connect(m_verified, &QPushButton::clicked, this, &P2pPeersPanel::onToggleVerified);
    connect(m_blocked, &QPushButton::clicked, this, &P2pPeersPanel::onToggleBlocked);
    connect(m_friend, &QPushButton::clicked, this, &P2pPeersPanel::onToggleFriend);
    connect(m_apply, &QPushButton::clicked, this, &P2pPeersPanel::onApply);
    connect(m_remove, &QPushButton::clicked, this, &P2pPeersPanel::onRemove);
    for (QPushButton* b : {m_rename, m_code, m_verified, m_blocked}) buttons->addWidget(b);
    buttons->addStretch();
    buttons->addWidget(m_remove);
    layout->addLayout(buttons);
    // 友だち（在席を知らせ合い、一覧から対局を申し込む相手）の操作と設定は、1つの枠にまとめる
    auto* friendBox = new QGroupBox(tr("友だち"), this);
    auto* friendLayout = new QVBoxLayout(friendBox);
    auto* friendButtons = new QHBoxLayout;
    friendButtons->addWidget(m_friend);
    friendButtons->addWidget(m_apply);
    friendButtons->addStretch();
    // 在席を知らせるかは、利用者が決める（既定は無効。保存は受け手が行う）
    m_share = new QCheckBox(tr("友だちに在席を知らせる"), friendBox);
    m_share->setObjectName(QStringLiteral("p2pSharePresence"));
    connect(m_share, &QCheckBox::toggled, this, &P2pPeersPanel::sharingToggled);
    friendButtons->addWidget(m_share);
    friendLayout->addLayout(friendButtons);
    m_friendNote = new QLabel(friendBox);
    m_friendNote->setObjectName(QStringLiteral("p2pFriendNote"));
    m_friendNote->setTextFormat(Qt::PlainText);
    m_friendNote->setWordWrap(true);
    friendLayout->addWidget(m_friendNote);
    layout->addWidget(friendBox);
    onSelectionChanged();
}

void P2pPeersPanel::setPresence(P2pFriendPresence* presence)
{
    if (m_presence == presence) return;
    if (m_presence) m_presence->disconnect(this);
    m_presence = presence;
    if (m_presence) {
        connect(m_presence, &P2pFriendPresence::presenceChanged, this, &P2pPeersPanel::reload);
        m_presence->setWatching(isVisible());
    }
    reload();
}

void P2pPeersPanel::setSharing(bool sharing)
{
    const QSignalBlocker block(m_share);
    m_share->setChecked(sharing);
}

void P2pPeersPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (m_presence) {
        m_presence->setWatching(true);
        m_presence->refreshNow();
    }
}

void P2pPeersPanel::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    // 在席を調べるのは、一覧を表示している間だけ（協力ノードへの問い合わせを続けない）
    if (m_presence) m_presence->setWatching(false);
}

void P2pPeersPanel::reload()
{
    const QByteArray selected = selectedKey();
    if (!m_knownPeers) {
        m_model->setRows({});
        onSelectionChanged();
        return;
    }
    const QList<P2pKnownPeer> peers = m_knownPeers->all();
    QList<DisplayRow> rows;
    rows.reserve(peers.size());
    for (const P2pKnownPeer& peer : peers) {
        DisplayRow row;
        row.playerKey = peer.playerKey;
        row.localName = peer.localName;
        row.displayName = peer.lastDisplayName;
        row.displayNameToolTip = plainToolTip(peer.lastDisplayName);
        row.shortPlayerId = P2pWindowText::shortPlayerId(peer.playerKey);
        row.playerIdToolTip = plainToolTip(P2pWindowText::playerIdText(peer.playerKey));
        const bool online = peer.isFriend && m_presence && m_presence->isOnline(peer.playerKey);
        row.friendText = online ? tr("オンライン") : peer.isFriend ? tr("友だち") : QString();
        row.verifiedText = peer.verified ? tr("確認済み") : QString();
        row.blockedText = peer.blocked ? tr("ブロック中") : QString();
        row.gamesText = QString::number(peer.games);
        row.unconfirmedText = QString::number(peer.unconfirmed);
        rows.append(std::move(row));
    }
    m_model->setRows(std::move(rows));
    const int selectedRow = m_model->rowForKey(selected);
    if (selectedRow >= 0) {
        m_table->selectRow(selectedRow);
        m_table->selectionModel()->setCurrentIndex(m_model->index(selectedRow, kKeyColumn), QItemSelectionModel::NoUpdate);
    }
    onSelectionChanged();
}

QByteArray P2pPeersPanel::selectedKey() const
{
    if (!m_table || !m_table->selectionModel()) return QByteArray();
    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) return m_model->index(rows.constFirst().row(), kKeyColumn).data(Qt::UserRole).toByteArray();
    const QModelIndex idx = m_table->currentIndex();
    return idx.isValid() && m_table->selectionModel()->isRowSelected(idx.row())
        ? m_model->index(idx.row(), kKeyColumn).data(Qt::UserRole).toByteArray()
        : QByteArray();
}

void P2pPeersPanel::onSelectionChanged()
{
    const QByteArray key = selectedKey();
    const P2pKnownPeer* peer = m_knownPeers && !key.isEmpty() ? m_knownPeers->find(key) : nullptr;
    for (QPushButton* b : {m_rename, m_code, m_verified, m_blocked, m_remove}) b->setEnabled(peer != nullptr);
    m_verified->setText(peer && peer->verified ? tr("確認済みを外す") : tr("確認済みにする"));
    m_blocked->setText(peer && peer->blocked ? tr("ブロックを解除") : tr("ブロック"));
    // ブロックした相手は友だちにできない。申し込めるのは、在席を知らせている友だちだけ
    m_friend->setText(peer && peer->isFriend ? tr("友だちから外す") : tr("友だちに追加"));
    m_friend->setEnabled(peer != nullptr && (peer->isFriend || !peer->blocked));
    m_apply->setEnabled(peer != nullptr && peer->isFriend && m_presence && m_presence->isOnline(key));
    const bool available = m_presence && m_presence->isAvailable();
    // 在席を知らせると何が起きるか・だれに何が分かるかは、チェックのそばにいつも出す
    // 友だちに渡るもの（接続先）と、調べる側も運営者に見えることも書く（監査 2026-11-21 S10・S11）
    const QString sharing = tr("「友だちに在席を知らせる」を有効にすると、接続している間、互いに友だちに追加した相手と、"
                               "接続していること（オンライン）を知らせ合い、対局の申し込みを受けます。友だちに追加した相手には、"
                               "あなたへの接続先（直接つなぐ設定では IP アドレス）も伝わります。無効の間は、友だちの在席も調べません。"
                               "合言葉に対応した協力ノードを使い、その運営者には、だれとだれが友だちか（IPアドレスの組）が分かります。");
    const QString howToUse = tr("友だちの在席を調べたり、友だちに対局を申し込んだりするには、合言葉に対応した協力ノードを"
                                "「接続」タブで登録して接続します。");
    DialogUtils::setWrappedText(m_friendNote, available ? sharing : howToUse + QLatin1Char('\n') + sharing);
}

void P2pPeersPanel::onToggleFriend()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_knownPeers) return;
    const P2pKnownPeer* peer = m_knownPeers->find(key);
    const bool add = !(peer && peer->isFriend);
    if (!m_knownPeers->setFriend(key, add)) {
        DialogUtils::information(this, tr("友だち"), tr("友だちにできるのは %1 人までです。").arg(P2p::Friend::kMaxFriends));
    }
}

void P2pPeersPanel::onApply()
{
    const QByteArray key = selectedKey();
    if (!key.isEmpty()) emit applyRequested(key);
}

void P2pPeersPanel::onRename()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_knownPeers) return;
    const P2pKnownPeer* peer = m_knownPeers->find(key);
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("名前を付ける"),
                                               tr("この相手に手元で付ける名前（相手と棋譜には出ません）"), QLineEdit::Normal,
                                               peer ? peer->localName : QString(), &ok);
    if (!ok) return;
    m_knownPeers->setLocalName(key, name);
}

void P2pPeersPanel::onShowCode()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_identity || m_identity->publicKey().isEmpty()) return;
    const QStringList code = P2p::verificationCode(m_identity->publicKey(), key);
    DialogUtils::information(this, tr("確認コード"),
                             tr("相手と別の経路（電話や対面など）で、次の数字を見比べてください。一致したら「確認済みにする」を押してください。\n\n%1")
                                 .arg(code.join(QLatin1Char(' '))));
}

void P2pPeersPanel::onToggleVerified()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_knownPeers) return;
    const P2pKnownPeer* peer = m_knownPeers->find(key);
    m_knownPeers->setVerified(key, !(peer && peer->verified));
}

void P2pPeersPanel::onToggleBlocked()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_knownPeers) return;
    const P2pKnownPeer* peer = m_knownPeers->find(key);
    // ブロックした相手は友だちから外れる（友だちの在席は、記録の知らせを受けて預け直す）
    m_knownPeers->setBlocked(key, !(peer && peer->blocked));
}

void P2pPeersPanel::onRemove()
{
    const QByteArray key = selectedKey();
    if (key.isEmpty() || !m_knownPeers) return;
    if (!DialogUtils::confirmAction(this, tr("記録を削除"), tr("この相手の記録（名前・確認済み・ブロック・対局数）を削除しますか？"),
                                    tr("削除"), QMessageBox::Warning)) {
        return;
    }
    m_knownPeers->remove(key);
}
