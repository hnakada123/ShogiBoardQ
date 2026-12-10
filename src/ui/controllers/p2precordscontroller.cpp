/// @file p2precordscontroller.cpp
/// @brief P2P対局の記録・既知の相手パネルの操作と証跡検証サービスを仲介するコントローラの実装

#include "p2precordscontroller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QStringList>

#include "dialogutils.h"
#include "networksettings.h"
#include "notificationpresenter.h"
#include "p2pevidenceservice.h"
#include "p2pfriend.h"
#include "p2pfriendpresence.h"
#include "p2pidentitystore.h"
#include "p2pknownpeers.h"
#include "p2pprotocol.h"
#include "p2pwindow.h"
#include "p2pwindowtext.h"
#include "plaintooltip.h"

namespace {

// 既存 4 言語翻訳のコンテキスト（P2pHistoryPanel / P2pPeersPanel）を維持する
QString historyTr(const char* text)
{
    return QCoreApplication::translate("P2pHistoryPanel", text);
}

QString peersTr(const char* text)
{
    return QCoreApplication::translate("P2pPeersPanel", text);
}

} // namespace

P2pRecordsController::P2pRecordsController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_evidence(new P2pEvidenceService(this))
    , m_presence(deps.presence)
{
    connect(m_evidence, &P2pEvidenceService::verificationUpdated, this, &P2pRecordsController::onVerificationUpdated);
    if (m_deps.knownPeers) {
        // 記録はこのタブの操作のほかに、対局の開始・結果の未確定でも変わる
        connect(m_deps.knownPeers, &P2pKnownPeers::changed, this, &P2pRecordsController::reloadPeers);
    }
    if (m_presence) {
        connect(m_presence, &P2pFriendPresence::presenceChanged, this, &P2pRecordsController::reloadPeers);
    }
}

P2pRecordsController::~P2pRecordsController() = default;

void P2pRecordsController::attachWindow(P2pWindow* window)
{
    if (!window) return;
    m_hideUnknownNames = window->hideUnknownNames();
    connect(window, &P2pWindow::hideUnknownNamesChanged, this, &P2pRecordsController::setHideUnknownNames);
    connect(window, &P2pWindow::recordsReloadRequested, this, &P2pRecordsController::reloadAll);

    if (m_presence) {
        const bool sharing = NetworkSettings::p2pSharePresence(m_deps.playerNumber)();
        m_presence->setSharing(sharing);
        window->setSharingPresence(sharing);
    }
    attachHistoryPanel(window->historyPanel());
    attachPeersPanel(window->peersPanel());
}

void P2pRecordsController::attachHistoryPanel(P2pHistoryPanel* panel)
{
    if (m_historyPanel == panel) return;
    if (m_historyPanel) m_historyPanel->disconnect(this);
    m_historyPanel = panel;
    if (!m_historyPanel) return;

    connect(m_historyPanel, &P2pHistoryPanel::reloadRequested, this, &P2pRecordsController::reloadHistory);
    connect(m_historyPanel, &P2pHistoryPanel::verifyRequested, this, &P2pRecordsController::onVerifyRequested);
    connect(m_historyPanel, &P2pHistoryPanel::exportRequested, this, &P2pRecordsController::onExportRequested);
    connect(m_historyPanel, &P2pHistoryPanel::removeRequested, this, &P2pRecordsController::onRemoveRecordRequested);
    reloadHistory();
}

void P2pRecordsController::attachPeersPanel(P2pPeersPanel* panel)
{
    if (m_peersPanel == panel) return;
    if (m_peersPanel) m_peersPanel->disconnect(this);
    m_peersPanel = panel;
    if (!m_peersPanel) return;

    connect(m_peersPanel, &P2pPeersPanel::reloadRequested, this, &P2pRecordsController::reloadPeers);
    connect(m_peersPanel, &P2pPeersPanel::renameRequested, this, &P2pRecordsController::onRenamePeerRequested);
    connect(m_peersPanel, &P2pPeersPanel::verificationCodeRequested, this, &P2pRecordsController::onVerificationCodeRequested);
    connect(m_peersPanel, &P2pPeersPanel::verifiedToggleRequested, this, &P2pRecordsController::onVerifiedToggleRequested);
    connect(m_peersPanel, &P2pPeersPanel::blockedToggleRequested, this, &P2pRecordsController::onBlockedToggleRequested);
    connect(m_peersPanel, &P2pPeersPanel::friendToggleRequested, this, &P2pRecordsController::onFriendToggleRequested);
    connect(m_peersPanel, &P2pPeersPanel::removeRequested, this, &P2pRecordsController::onRemovePeerRequested);
    connect(m_peersPanel, &P2pPeersPanel::sharingToggled, this, &P2pRecordsController::onSharingToggled);
    connect(m_peersPanel, &P2pPeersPanel::visibilityChanged, this, &P2pRecordsController::onPeersVisibilityChanged);

    if (m_presence) m_presence->setWatching(m_peersPanel->isVisible());
    reloadPeers();
}

void P2pRecordsController::setPresence(P2pFriendPresence* presence)
{
    if (m_presence == presence) return;
    if (m_presence) m_presence->disconnect(this);
    m_presence = presence;
    if (m_presence) {
        connect(m_presence, &P2pFriendPresence::presenceChanged, this, &P2pRecordsController::reloadPeers);
        m_presence->setSharing(NetworkSettings::p2pSharePresence(m_deps.playerNumber)());
        if (m_peersPanel) m_presence->setWatching(m_peersPanel->isVisible());
    }
    reloadPeers();
}

void P2pRecordsController::setHideUnknownNames(bool hide)
{
    m_hideUnknownNames = hide;
    reloadHistory();
}

void P2pRecordsController::reloadAll()
{
    reloadHistory();
    reloadPeers();
}

QList<P2pHistoryPanel::DisplayRow> P2pRecordsController::buildHistoryRows() const
{
    QList<P2pHistoryPanel::DisplayRow> rows;
    rows.reserve(m_entries.size());
    for (const P2pRecordStore::Entry& entry : m_entries) {
        P2pHistoryPanel::DisplayRow row;
        row.dateText = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(entry.info.endedAt))
                           .toString(QStringLiteral("yyyy/MM/dd HH:mm"));
        row.evidencePath = entry.evidencePath;
        row.gameId = entry.gameId;

        const P2pEvidenceService::CachedVerification verification = m_evidence->cached(entry.evidencePath);
        const std::optional<P2p::EvidenceReport>& report = verification.report;

        QString opponent = entry.info.opponentDisplayName;
        const P2pKnownPeer* known = nullptr;
        if (report && m_deps.knownPeers) {
            const QByteArray key = entry.info.mySide == P2p::kSideBlack ? report->whitePlayerKey : report->blackPlayerKey;
            known = m_deps.knownPeers->find(key);
            if (known && !known->localName.isEmpty()) {
                opponent = historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "%1（手元の名前: %2）"))
                               .arg(opponent, known->localName);
            }
        }
        // 対局したことのない相手（「相手」タブで記録を削除した相手・証跡を読めない対局）の表示名を出さない設定では、
        // ツールチップにも出さない（条件確認画面と同じ規則）
        const bool hideName = m_hideUnknownNames && !known;
        // エンジンが指した側には印を付ける（双方が開始合意で確定した申告。証跡を読めた記録だけ）
        const bool iAmBlack = entry.info.mySide == P2p::kSideBlack;
        const auto withKind = [&report](const QString& text, bool black) {
            return report && report->rules.kind(black) == P2p::PlayerKind::Engine
                ? historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "%1（エンジン）")).arg(text)
                : text;
        };
        row.opponentText =
            withKind(hideName ? historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "名前は非表示")) : opponent, !iAmBlack);
        if (!hideName) row.opponentToolTip = plainToolTip(opponent);
        row.sideText = withKind(iAmBlack ? historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "先手"))
                                         : historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "後手")),
                                iAmBlack);

        const QString ending = P2pWindowText::settlementLabel(entry.info.settlement);
        QString result = ending;
        if (verification.known) {
            if (report) {
                row.categoryText = report->isValid()
                    ? P2pWindowText::categoryText(report->category)
                    : historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "検証に失敗"));
                if (report->isValid()) {
                    if (report->result) {
                        result = P2pWindowText::myOutcomeText(report->result->outcome, report->result->cause, iAmBlack);
                    } else if (report->terminal) {
                        result = P2pWindowText::myOutcomeText(report->terminal->outcome, report->terminal->cause, iAmBlack);
                    }
                }
            } else {
                row.categoryText = historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "読めません"));
            }
        }
        row.resultText = result;
        row.resultToolTip = plainToolTip(historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "終わり方: %1")).arg(ending));
        rows.append(std::move(row));
    }
    return rows;
}

void P2pRecordsController::reloadHistory()
{
    m_entries = m_deps.store ? m_deps.store->history() : QList<P2pRecordStore::Entry>{};
    m_evidence->syncAndVerify(m_entries);
    if (m_historyPanel) m_historyPanel->setRows(buildHistoryRows());
}

void P2pRecordsController::onVerificationUpdated()
{
    if (m_historyPanel) m_historyPanel->updateRows(buildHistoryRows());
}

void P2pRecordsController::onVerifyRequested(const QString& evidencePath)
{
    const std::optional<P2p::EvidenceReport> report = P2pEvidenceService::verifyFile(evidencePath);
    if (!report) {
        NotificationPresenter::warning(historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "検証")),
                                       historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "証跡ファイルを読めません。")));
        return;
    }
    const auto yesNo = [](bool ok) {
        return ok ? historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "はい"))
                  : historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "いいえ"));
    };
    QStringList lines;
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "対局ID: %1")).arg(QString::fromLatin1(report->gameId.toHex()));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "先手のプレイヤーID: %1"))
                 .arg(P2pWindowText::playerIdText(report->blackPlayerKey));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "後手のプレイヤーID: %1"))
                 .arg(P2pWindowText::playerIdText(report->whitePlayerKey));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "対局者（双方の申告）: %1"))
                 .arg(P2pWindowText::playerKindsText(report->rules));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "プレイヤー鍵による確定が正しい: %1"))
                 .arg(yesNo(report->networkKnown && report->conditionsMatch && report->signaturesValid
                            && report->blackStartSigned && report->whiteStartSigned
                            && (!report->result || (report->blackResultSigned && report->whiteResultSigned))));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "棋譜がルールに適合: %1")).arg(yesNo(report->recordLegal));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "自己申告時間の計算が一致: %1"))
                 .arg(yesNo(report->clockArithmeticValid));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "結果が棋譜から決まる: %1"))
                 .arg(report->terminal ? P2pWindowText::outcomeText(report->terminal->outcome, report->terminal->cause)
                                       : historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "いいえ")));
    lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "記録の区分: %1"))
                 .arg(report->isValid() ? P2pWindowText::categoryText(report->category)
                                        : historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "検証に失敗")));
    if (report->result) {
        lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "結果の識別子: %1"))
                     .arg(QString::fromLatin1(report->resultDigest.toHex()));
    }
    if (report->resultConflictsWithRecord) {
        lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "確定した結果が、棋譜から決まる結果と食い違っています。"));
    }
    if (!report->error.isEmpty()) {
        lines << historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "問題: %1")).arg(report->error);
    }
    lines << historyTr(
        QT_TRANSLATE_NOOP("P2pHistoryPanel", "実際の思考時間・実際にだれが指したか・対局の日時は、この記録からは確かめられません。"));
    NotificationPresenter::information(historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "検証")),
                                       lines.join(QLatin1Char('\n')));
}

void P2pRecordsController::onExportRequested(const QString& evidencePath)
{
    if (evidencePath.isEmpty()) return;
    // 証跡には双方のプレイヤーID と、対局を始めたおおよその日時が入る。人に渡すと、それがその人に伝わる
    if (!DialogUtils::confirmAction(
            historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "証跡を書き出す")),
            historyTr(QT_TRANSLATE_NOOP(
                "P2pHistoryPanel",
                "証跡には、あなたと相手のプレイヤーIDと、対局を始めたおおよその日時が入っています。証跡を人に"
                "渡すと、それがその人に伝わります。書き出しますか？")),
            historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "書き出す")))) {
        return;
    }
    const QString dir = NetworkSettings::p2pExportDirectory().isEmpty() ? QDir::homePath() : NetworkSettings::p2pExportDirectory();
    const QString target =
        QFileDialog::getSaveFileName(historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "証跡を書き出す")),
                                     QDir(dir).filePath(QFileInfo(evidencePath).fileName()),
                                     historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "ShogiBoardQ の証跡 (*.sbqmatch)")));
    if (target.isEmpty()) return;
    NetworkSettings::p2pExportDirectory.set(QFileInfo(target).absolutePath());
    if (!P2pEvidenceService::exportFile(evidencePath, target)) {
        NotificationPresenter::warning(historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "証跡を書き出す")),
                                       historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "書き出せませんでした。")));
    }
}

void P2pRecordsController::onRemoveRecordRequested(const QByteArray& gameId)
{
    if (gameId.isEmpty() || !m_deps.store) return;
    if (!DialogUtils::confirmAction(
            historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "記録を削除")),
            historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "この対局の証跡と記録を削除しますか？ 削除した記録は戻せません。")),
            historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "削除")), QMessageBox::Warning)) {
        return;
    }
    if (!m_deps.store->removeRecord(gameId)) {
        NotificationPresenter::warning(historyParent(), historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "記録を削除")),
                                       historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "削除できないファイルがありました。")));
    }
    reloadHistory();
}

QList<P2pPeersPanel::DisplayRow> P2pRecordsController::buildPeerRows() const
{
    QList<P2pPeersPanel::DisplayRow> rows;
    if (!m_deps.knownPeers) return rows;
    const QList<P2pKnownPeer> peers = m_deps.knownPeers->all();
    rows.reserve(peers.size());
    for (const P2pKnownPeer& peer : peers) {
        P2pPeersPanel::DisplayRow row;
        row.playerKey = peer.playerKey;
        row.localName = peer.localName;
        row.displayName = peer.lastDisplayName;
        row.displayNameToolTip = plainToolTip(peer.lastDisplayName);
        row.shortPlayerId = P2pWindowText::shortPlayerId(peer.playerKey);
        row.playerIdToolTip = plainToolTip(P2pWindowText::playerIdText(peer.playerKey));
        row.isFriend = peer.isFriend;
        row.verified = peer.verified;
        row.blocked = peer.blocked;
        row.online = peer.isFriend && m_presence && m_presence->isOnline(peer.playerKey);
        row.friendText = row.online ? peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "オンライン"))
                                    : peer.isFriend ? peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "友だち")) : QString();
        row.verifiedText = peer.verified ? peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "確認済み")) : QString();
        row.blockedText = peer.blocked ? peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "ブロック中")) : QString();
        row.gamesText = QString::number(peer.games);
        row.unconfirmedText = QString::number(peer.unconfirmed);
        rows.append(std::move(row));
    }
    return rows;
}

void P2pRecordsController::reloadPeers()
{
    if (!m_peersPanel) return;
    m_peersPanel->setPresenceAvailable(m_presence && m_presence->isAvailable());
    m_peersPanel->setRows(buildPeerRows());
}

void P2pRecordsController::onRenamePeerRequested(const QByteArray& playerKey, const QString& currentLocalName)
{
    if (playerKey.isEmpty() || !m_deps.knownPeers) return;
    bool ok = false;
    const QString name = QInputDialog::getText(
        peersParent(), peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "名前を付ける")),
        peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "この相手に手元で付ける名前（相手と棋譜には出ません）")), QLineEdit::Normal,
        currentLocalName, &ok);
    if (!ok) return;
    m_deps.knownPeers->setLocalName(playerKey, name);
}

void P2pRecordsController::onVerificationCodeRequested(const QByteArray& playerKey)
{
    if (playerKey.isEmpty() || !m_deps.identity || m_deps.identity->publicKey().isEmpty()) return;
    const QStringList code = P2p::verificationCode(m_deps.identity->publicKey(), playerKey);
    NotificationPresenter::information(
        peersParent(), peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "確認コード")),
        peersTr(QT_TRANSLATE_NOOP(
                    "P2pPeersPanel",
                    "相手と別の経路（電話や対面など）で、次の数字を見比べてください。一致したら「確認済みにする」を押してください。\n\n%1"))
            .arg(code.join(QLatin1Char(' '))));
}

void P2pRecordsController::onVerifiedToggleRequested(const QByteArray& playerKey, bool verified)
{
    if (playerKey.isEmpty() || !m_deps.knownPeers) return;
    m_deps.knownPeers->setVerified(playerKey, verified);
}

void P2pRecordsController::onBlockedToggleRequested(const QByteArray& playerKey, bool blocked)
{
    if (playerKey.isEmpty() || !m_deps.knownPeers) return;
    // ブロックした相手は友だちから外れる（友だちの在席は、記録の知らせを受けて預け直す）
    m_deps.knownPeers->setBlocked(playerKey, blocked);
}

void P2pRecordsController::onFriendToggleRequested(const QByteArray& playerKey, bool add)
{
    if (playerKey.isEmpty() || !m_deps.knownPeers) return;
    if (!m_deps.knownPeers->setFriend(playerKey, add)) {
        NotificationPresenter::information(
            peersParent(), peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "友だち")),
            peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "友だちにできるのは %1 人までです。")).arg(P2p::Friend::kMaxFriends));
    }
}

void P2pRecordsController::onRemovePeerRequested(const QByteArray& playerKey)
{
    if (playerKey.isEmpty() || !m_deps.knownPeers) return;
    if (!DialogUtils::confirmAction(
            peersParent(), peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "記録を削除")),
            peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "この相手の記録（名前・確認済み・ブロック・対局数）を削除しますか？")),
            peersTr(QT_TRANSLATE_NOOP("P2pPeersPanel", "削除")), QMessageBox::Warning)) {
        return;
    }
    m_deps.knownPeers->remove(playerKey);
}

void P2pRecordsController::onSharingToggled(bool sharing)
{
    NetworkSettings::p2pSharePresence(m_deps.playerNumber).set(sharing);
    if (m_presence) m_presence->setSharing(sharing);
}

void P2pRecordsController::onPeersVisibilityChanged(bool visible)
{
    if (!m_presence) return;
    m_presence->setWatching(visible);
    if (visible) m_presence->refreshNow();
}

QWidget* P2pRecordsController::historyParent() const
{
    return m_historyPanel ? static_cast<QWidget*>(m_historyPanel) : m_deps.dialogParent;
}

QWidget* P2pRecordsController::peersParent() const
{
    return m_peersPanel ? static_cast<QWidget*>(m_peersPanel) : m_deps.dialogParent;
}
