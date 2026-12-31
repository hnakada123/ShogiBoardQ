/// @file matchrecordsession.cpp
/// @brief ローカル・CSA・P2P 共用の棋譜の受け手（MatchRecordSink）の実装

#include "matchrecordsession.h"

#include <QCoreApplication>
#include <QDateTime>

#include "gameinfo.h"
#include "gameinfokeys.h"
#include "kifubranchnode.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifupresentation.h"
#include "livegamesession.h"
#include "logcategories.h"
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
    GameStartPreparation preparation;
    preparation.mode = GameStartPreparation::Mode::NewGame;
    preparation.rootSfen = start.startSfen;
    (void)beginRecordFrom(preparation, start);
}

bool MatchRecordSession::beginRecordFrom(const GameStartPreparation& preparation, const MatchRecordStart& start)
{
    qCDebug(lcApp) << "beginRecord:" << start.players.name(Turn::Black) << "vs" << start.players.name(Turn::White);
    if (m_deps.reset && !m_deps.reset->prepareGameStart(preparation)) return false;
    const bool continuesRecord = m_deps.liveSession->isActive() && m_deps.liveSession->anchorPly() > 0;
    if (!continuesRecord && m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    m_deps.document->beginMatch(start.players, start.timeControl, continuesRecord);
    if (continuesRecord) noteContinuedMatch(start.players, start.timeControl);
    m_autoSave = start.autoSave;
    for (const auto& [key, value] : std::as_const(start.extraInfo)) m_deps.document->setMatchInfo(key, value);
    return true;
}

bool MatchRecordSession::resumeRecord(int terminalNodeId)
{
    if (!m_deps.liveSession->resumeFromTerminal(terminalNodeId)) return false;
    m_deps.document->clearMatchEnd();
    return true;
}

void MatchRecordSession::abandonRecord()
{
    m_deps.liveSession->discard();
}

void MatchRecordSession::noteContinuedMatch(const MatchPlayers& players, const TimeControl& timeControl)
{
    const QString timeText = KifuPresentation::infoValue(
        GameInfoKeys::kTimeControl,
        TimeControlText::format(timeControl, GameInfo::isHandicap(m_deps.document->startSfen())));
    const QDateTime start = QDateTime::currentDateTime();
    m_deps.liveSession->setFirstMoveNote(
        QCoreApplication::translate("MatchRecordSession", "対局：▲%1 △%2（%3 開始、持ち時間 %4）")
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

bool MatchRecordSession::usesHandicapNames() const
{
    return m_deps.document && m_deps.document->usesHandicapNames();
}
