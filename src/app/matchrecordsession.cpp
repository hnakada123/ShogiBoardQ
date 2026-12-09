/// @file matchrecordsession.cpp
/// @brief ローカル・CSA・P2P 共用の棋譜の受け手とチャネル経由共通操作の実装

#include "matchrecordsession.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QWidget>

#include "dialogutils.h"
#include "gamechannels.h"
#include "gameinfo.h"
#include "gameinfokeys.h"
#include "kifubranchnode.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifupresentation.h"
#include "livegamesession.h"
#include "logcategories.h"
#include "notificationpresenter.h"
#include "nyugyokujudgement.h"
#include "pendingdocumenteditors.h"
#include "sessionresetcoordinator.h"
#include "timecontroltext.h"

MatchRecordSession::MatchRecordSession(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.liveSession && m_deps.document);
}

MatchRecordSession::~MatchRecordSession() = default;

// ============================================================
// 棋譜（MatchRecordSink）
// ============================================================

void MatchRecordSession::beginRecord(const MatchRecordStart& start)
{
    qCDebug(lcApp) << "beginRecord:" << start.players.name(Turn::Black) << "vs" << start.players.name(Turn::White);
    GameStartPreparation preparation;
    preparation.mode = GameStartPreparation::Mode::NewGame;
    preparation.rootSfen = start.startSfen;
    if (m_deps.reset) m_deps.reset->prepareGameStart(preparation);
    beginMatchRecord(start.players, start.timeControl, /*continuesRecord=*/false, start.autoSave);
    for (const auto& [key, value] : std::as_const(start.extraInfo)) m_deps.document->setMatchInfo(key, value);
}

void MatchRecordSession::beginMatchRecord(const MatchPlayers& players, const TimeControl& timeControl,
                                          bool continuesRecord, const MatchAutoSave& autoSave)
{
    if (!continuesRecord && m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    m_deps.document->beginMatch(players, timeControl, continuesRecord);
    if (continuesRecord) noteContinuedMatch(players, timeControl);
    m_autoSave = autoSave;
}

void MatchRecordSession::noteContinuedMatch(const MatchPlayers& players, const TimeControl& timeControl)
{
    const QString timeText = KifuPresentation::infoValue(
        GameInfoKeys::kTimeControl,
        TimeControlText::format(timeControl, GameInfo::isHandicap(m_deps.document->startSfen())));
    const QDateTime start = QDateTime::currentDateTime();
    m_deps.liveSession->setFirstMoveNote(
        QCoreApplication::translate("GameSession", "対局：▲%1 △%2（%3 開始、持ち時間 %4）")
            .arg(players.name(Turn::Black), players.name(Turn::White),
                 start.toString(QStringLiteral("yyyy/MM/dd HH:mm")), timeText));
}

bool MatchRecordSession::canAppendRecord() const
{
    return m_deps.liveSession->canAddMove();
}

void MatchRecordSession::appendRecord(const RecordEntry& entry)
{
    if ((!entry.isTerminal() && !entry.move.move.isValid()) || !m_deps.liveSession->canAddMove()) return;
    qCDebug(lcApp).noquote() << "appendRecord: text=" << entry.displayText;
    RecordEntry recorded = entry;
    recorded.time = m_deps.liveSession->continuedTime(recorded.time);
    const KifuBranchNode* before = m_deps.liveSession->liveNode();
    const QString sfenBefore = before ? before->sfen() : QString();
    m_deps.liveSession->appendRecord(recorded);
    if (!recorded.isTerminal() && recorded.move.move.isValid() && !sfenBefore.isEmpty())
        emit gameMoveRecorded(sfenBefore, recorded.move.move.toString());
}

bool MatchRecordSession::canUndoRecords(int count) const
{
    return !m_deps.liveSession->isActive() || m_deps.liveSession->canUndoMoves(count);
}

void MatchRecordSession::undoRecords(int count)
{
    if (m_deps.liveSession->isActive()) {
        const bool undone = m_deps.liveSession->undoMoves(count);
        Q_ASSERT(undone);
        Q_UNUSED(undone)
    }
}

void MatchRecordSession::finishRecord(bool autoSave)
{
    m_deps.liveSession->commit();
    m_deps.document->recordMatchEnd();
    if (autoSave && m_autoSave.isActive() && m_deps.kifuFileController) {
        m_deps.kifuFileController->autoSaveKifu(m_autoSave.dir, m_autoSave.extension);
    }
}

// ============================================================
// 全対局共通のチャネル経由操作
// ============================================================

void MatchRecordSession::resign()
{
    GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr;
    if (!channel) return;
    if (!channel->canResign()) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            QCoreApplication::translate("GameSession", "投了"),
            QCoreApplication::translate("GameSession", "投了は自分の手番で行います。"));
        return;
    }
    channel->resign();
}

void MatchRecordSession::breakOff()
{
    if (GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr) channel->breakOff();
}

void MatchRecordSession::makeEngineMoveNow()
{
    if (GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr) channel->moveNow();
}

void MatchRecordSession::declareNyugyoku()
{
    GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr;
    if (!channel) {
        NotificationPresenter::warning(m_deps.parentWidget, tr("入玉宣言"), tr("対局中ではありません。"));
        return;
    }

    // 宣言できるのは手番の人間だけ。エンジンの手番で押してもエンジンの代わりには宣言しない
    if (!channel->isHumanToMove()) {
        NotificationPresenter::information(m_deps.parentWidget, tr("入玉宣言"), tr("入玉宣言は自分の手番で行います。"));
        return;
    }

    // ローカル対局は、対局を始めたときに対局ダイアログで選んだ持将棋ルールが要る
    if (!channel->acceptsDeclaration()) {
        NotificationPresenter::warning(
            m_deps.parentWidget, tr("入玉宣言"),
            tr("持将棋ルールが「なし」に設定されています。\n"
               "対局ダイアログで「24点法」または「27点法」を選択してください。"));
        return;
    }

    // 誤操作で負けないよう確認する。駒落ちは対局情報の見出しに合わせて下手・上手と呼ぶ
    const bool handicapNames = m_deps.document && m_deps.document->usesHandicapNames();
    const QString declarerName = NyugyokuJudgement::declarerName(channel->sideToMove() == Turn::Black, handicapNames);
    if (!DialogUtils::confirmAction(
            m_deps.parentWidget,
            tr("入玉宣言確認"),
            tr("%1が入玉宣言を行います。\n\n"
               "宣言条件を満たさない場合は宣言側の負けとなります。\n"
               "本当に宣言しますか？").arg(declarerName),
            tr("宣言する"))) {
        return;
    }

    // ローカル対局は盤面から判定して終局した結果を知らせる（棋譜は終局の行まで更新済み）
    if (const std::optional<NyugyokuJudgement::Result> result = channel->declareNyugyoku())
        NotificationPresenter::information(m_deps.parentWidget, NyugyokuJudgement::resultTitle(), result->message);
}

void MatchRecordSession::abandonChannels()
{
    if (m_deps.channels) m_deps.channels->abandonAll();
}
