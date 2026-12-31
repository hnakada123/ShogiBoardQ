/// アプリと同じ配線を使い、終局通知時に棋譜・セッション・UIが確定済みか確認する。
#include <QtTest>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QTimer>
#include <QPushButton>
#include <QTextEdit>
#include "mainwindow.h"
#include "mainwindowactions.h"
#include "mainwindowappearancecontroller.h"
#include "mainwindowcomposer.h"
#include "gamestartoptionsbuilder.h"
#include "kifudocument.h"
#include "gameinfo_test_util.h"
#include "timecontroltext.h"
#include "kifubranchtree.h"
#include "kifurecordlistmodel.h"
#include "livegamesession.h"
#include "localgameuicontroller.h"
#include "matchcommandcontroller.h"
#include "matchrecordsession.h"
#include "matchcoordinator.h"
#include "gameboard.h"
#include "uistatepolicymanager.h"
#include "shogiclock.h"
#include "consecutivegameseries.h"
#include "boardmovecontroller.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "csalogpanel.h"
#include "gamechannels.h"
#include "evaluationgraphpresenter.h"
#include "notificationpresenter.h"
#include "playerinfopresenter.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "josekiwindowcontroller.h"
#include "gameinfoeditmodel.h"
#include "gameinfopane.h"
#include "kifubranchnode.h"

class TestWiringContracts : public QObject {
    Q_OBJECT

    /// 対局開始ダイアログで選んだのと同じ経路（計画を作って GameSession が始める）で、表示中の手から対局を始める
    static bool startGame(MainWindowComposer& p, const StartGameDialogData& data, QString* error)
    {
        GameStartRequest request;
        request.dialogData = data;
        request.recordLine = p.record().navState()->currentRecordLine();
        request.startNodeId = p.record().navState()->currentNode()->nodeId();
        const std::optional<GameStartPlan> plan = GameStartOptionsBuilder::plan(request, error);
        return plan && p.match().localGameUi()->startGame(*plan, /*beginSeries=*/true);
    }

    QTemporaryDir m_config;
    MainWindowComposer* m_parts = nullptr;
    QTimer m_messageCloser;
    bool m_endWasCommitted = false;
    int m_consistentMoves = 0;
private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        // 終局の知らせ（メッセージボックス）は出たらすぐ閉じる
        m_messageCloser.setInterval(10);
        connect(&m_messageCloser, &QTimer::timeout, this, &TestWiringContracts::closeMessageBoxes);
        m_messageCloser.start();
    }
public:
    void closeMessageBoxes()
    {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
    }
    void observeMove(Turn, int ply)
    {
        const auto* node = m_parts->record().liveGameSession()->liveNode();
        if (node && node->ply() == ply && m_parts->record().kifuRecord()->rowCount() == ply + 1
            && m_parts->record().navState()->currentNode() == node) ++m_consistentMoves;
    }
    void observeEnd()
    {
        m_endWasCommitted = m_parts->record().branchTree()->mainLine().last()->isTerminal()
            && !m_parts->record().liveGameSession()->isActive()
            && m_parts->shell().uiStatePolicy()->currentState() == UiStatePolicyManager::Activity::Idle;
    }
private slots:
    void humanMoveAndUndoPublishConsistentRecord()
    {
        MainWindow window;
        auto& p = window.composer();
        auto& activity = window.composer().activity();
        m_parts = &p;
        m_consistentMoves = 0;
        QCOMPARE(activity.activity(), AppActivityState::Activity::Idle);
        QCOMPARE(p.record().document()->players(), MatchPlayers());
        StartGameDialogData data;
        QString error;
        QVERIFY2(startGame(p, data, &error), qPrintable(error));
        connect(p.board().gameBoard(), &GameBoard::piecePlaced, this, &TestWiringContracts::observeMove);
        p.board().boardMoves()->submit(BoardLocation::board(7, 7), BoardLocation::board(7, 6));
        p.board().boardMoves()->submit(BoardLocation::board(3, 3), BoardLocation::board(3, 4));
        QCOMPARE(m_consistentMoves, 2);
        QCOMPARE(p.match().coordinator()->record().moveCount(), 2);
        QCOMPARE(p.record().navState()->currentSfen(), p.match().coordinator()->record().lastSfen());
        p.match().localGameUi()->undoTwoMoves();
        QCOMPARE(p.match().coordinator()->record().moveCount(), 0);
        QCOMPARE(p.record().liveGameSession()->liveNode()->ply(), 0);
        QCOMPARE(p.record().navState()->currentPly(), 0);
        QCOMPARE(p.record().kifuRecord()->rowCount(), 1);
        QCOMPARE(p.record().navState()->currentSfen(), p.match().coordinator()->record().startSfen);
        QVERIFY(p.record().document()->isModified());
        p.record().document()->markSaved(QString());
        m_parts = nullptr;
    }
    void startAndEndUseRealReceivers()
    {
        MainWindow window;
        auto& p = window.composer();
        auto& activity = window.composer().activity();
        m_parts = &p;
        m_endWasCommitted = false;
        connect(p.match().coordinator(), &MatchCoordinator::gameEnded, this, &TestWiringContracts::observeEnd);
        StartGameDialogData data;
        data.players[0].time.mainMs = 3 * 60 * 1000;
        data.players[0].humanName = QStringLiteral("太郎");
        data.players[1].humanName = QStringLiteral("花子");
        QString error;
        QVERIFY2(startGame(p, data, &error), qPrintable(error));
        QCOMPARE(p.shell().uiStatePolicy()->currentState(), UiStatePolicyManager::Activity::DuringGame);
        QCOMPARE(activity.activity(), AppActivityState::Activity::DuringGame);
        QVERIFY(p.record().document()->players().humanVsHuman());
        QCOMPARE(p.record().document()->players().name(Turn::Black), QStringLiteral("太郎"));
        QCOMPARE(p.record().document()->players().name(Turn::White), QStringLiteral("花子"));
        QVERIFY(p.record().liveGameSession()->isActive());
        QCOMPARE(p.board().clock()->timeControl().black.mainMs, 180000);
        // 持ち時間と開始日時は対局情報に書く（時計と同じ持ち時間）
        QCOMPARE(headerValue(*p.record().document(), GameInfoKeys::kTimeControl),
                 TimeControlText::format(p.board().clock()->timeControl(), false));
        QVERIFY(!headerValue(*p.record().document(), GameInfoKeys::kStartDateTime).isEmpty());

        p.match().commands()->resign();
        QVERIFY(m_endWasCommitted);
        QCOMPARE(p.record().kifuRecord()->rowCount(), 2);
        QVERIFY(!headerValue(*p.record().document(), GameInfoKeys::kEndDateTime).isEmpty());
        p.match().commands()->resign();
        QCOMPARE(p.record().kifuRecord()->rowCount(), 2);
        p.record().document()->markSaved(QString());
    }
    void resetDoesNotStartLiveSession()
    {
        MainWindow window;
        auto& p = window.composer();
        QSignalSpy recordEditSpy(p.shell().uiStatePolicy(), &UiStatePolicyManager::recordEditEnabledChanged);
        QVERIFY(p.shell().uiStatePolicy()->isEnabled(UiStatePolicyManager::UiElement::WidgetJosekiExpand));
        p.record().liveGameSession()->startFromRoot();
        QVERIFY(p.record().liveGameSession()->isActive());
        QVERIFY(!p.shell().uiStatePolicy()->isEnabled(UiStatePolicyManager::UiElement::WidgetJosekiExpand));
        QVERIFY(recordEditSpy.count() >= 1);
        QCOMPARE(recordEditSpy.last().at(0).toBool(), false);
        p.shell().actions()->startNewRecord();
        QVERIFY(!p.record().liveGameSession()->isActive());
        QVERIFY(p.shell().uiStatePolicy()->isEnabled(UiStatePolicyManager::UiElement::WidgetJosekiExpand));
        QCOMPARE(recordEditSpy.last().at(0).toBool(), true);
        QCOMPARE(p.record().branchTree()->nodeCount(), 1);
        QCOMPARE(p.record().kifuRecord()->rowCount(), 1);
        QCOMPARE(p.shell().uiStatePolicy()->currentState(), UiStatePolicyManager::Activity::Idle);
    }
    /// 通信対局の司令塔の知らせは、ローカル対局と同じく合成ルートが受け手へ1本ずつ直接つなぐ
    /// （CsaGameUiController は中継しない）。棋譜の受け手はローカル対局と同じ GameSession
    void csaSignalsReachReceiversDirectly()
    {
        MainWindow window;
        auto& p = window.composer();
        CsaGameCoordinator* csa = p.match().csaGame();
        const auto connectedOnce = [](QObject* sender, const QMetaMethod& signal, QObject* receiver) {
            return QObject::disconnect(sender, signal, receiver, QMetaMethod())
                && !QObject::disconnect(sender, signal, receiver, QMetaMethod());
        };
        const QMetaMethod error = QMetaMethod::fromSignal(&CsaGameCoordinator::errorOccurred);
        QVERIFY(!QObject::disconnect(csa, error, p.shell().notifications(), QMetaMethod()));
        QVERIFY(connectedOnce(csa, error, p.match().csaUi()));
        QVERIFY(connectedOnce(p.match().channels(), QMetaMethod::fromSignal(&GameChannels::engineMovePlayed),
                              p.analysis().evalGraph()));
        QVERIFY(connectedOnce(csa, QMetaMethod::fromSignal(&CsaGameCoordinator::csaCommLogAppended), p.analysis().csaLog()));
        QVERIFY(connectedOnce(p.analysis().csaLog(), QMetaMethod::fromSignal(&CsaLogPanel::csaRawCommandRequested), csa));
    }

    /// 通信対局の局と局の間は、次の局が始まると確認なしに新しい棋譜になる。書いたものが消えないよう、コメントと
    /// しおりを書けなくする。対局の間に書きかけた分は、書けなくする前に棋譜に入れる（監査 2027-01-01）。
    /// 対局情報は書ける（棋戦・場所・備考は次の局の棋譜に引き継ぐ）
    void csaConnectionStopsAnnotatingTheRecord()
    {
        MainWindow window;
        auto& p = window.composer();
        KifuDocument* document = p.record().document();
        p.shell().actions()->startNewRecord();
        auto* comment = window.findChild<QTextEdit*>(QStringLiteral("kifuCommentEdit"));
        auto* bookmark = window.findChild<QPushButton*>(QStringLiteral("kifuBookmarkEdit"));
        GameInfoPane* info = p.record().gameInfoPane();
        QVERIFY(comment && bookmark && info && info->model()->rowCount() > 0);
        QVERIFY(!comment->isReadOnly());
        QVERIFY(bookmark->isEnabled());

        QObject owner;
        ActivityLease game = p.activity().begin(AppActivityState::Activity::DuringCsaGame, &owner);
        QVERIFY(!comment->isReadOnly());
        comment->setPlainText(QStringLiteral("対局中に書いた"));
        ActivityLease waiting = p.activity().begin(AppActivityState::Activity::DuringCsaConnection, &owner);
        QCOMPARE(document->tree()->root()->comment(), QStringLiteral("対局中に書いた"));
        QVERIFY(comment->isReadOnly());
        QVERIFY(!comment->document()->isUndoAvailable());
        QVERIFY(!bookmark->isEnabled());
        QVERIFY(info->model()->index(0, GameInfoEditModel::ValueColumn).flags() & Qt::ItemIsEditable);
        // 棋譜を移っても書けないまま
        document->setComment(document->tree()->root(), QStringLiteral("別のコメント"));
        QCOMPARE(comment->toPlainText(), QStringLiteral("別のコメント"));
        QVERIFY(comment->isReadOnly());

        waiting.reset();
        game.reset();
        QVERIFY(!comment->isReadOnly());
        QVERIFY(bookmark->isEnabled());
        document->markSaved(QString());
    }

    void consecutiveSettingsReachController()
    {
        MainWindow window;
        auto& p = window.composer();
        StartGameDialogData data;
        data.consecutiveGames = 3;
        data.isSwitchTurnEachGame = true;
        QString error;
        QVERIFY2(startGame(p, data, &error), qPrintable(error));
        QVERIFY(p.match().consecutiveGames()->shouldStartNextGame());
        QCOMPARE(p.match().consecutiveGames()->totalGames(), 3);
        p.match().coordinator()->handleBreakOff();

        data.consecutiveGames = 1;
        QVERIFY2(startGame(p, data, &error), qPrintable(error));
        QVERIFY(!p.match().consecutiveGames()->shouldStartNextGame());
        p.match().coordinator()->handleBreakOff();
        p.record().document()->markSaved(QString());
    }

    /// 2 層 DAG 破棄順（Shell → Joseki → Match → Analysis → Board → Record → Core）を検証する
    void controllersDestroyBeforeActivityState()
    {
        QStringList destroyedOrder;
        {
            MainWindow window;
            auto& composer = window.composer();
            auto& p = composer;
            const auto watch = [&destroyedOrder](QObject* obj, const QString& tag) {
                QObject::connect(obj, &QObject::destroyed, obj, [&destroyedOrder, tag]() { destroyedOrder.append(tag); });
            };
            watch(&composer.activity(), QStringLiteral("activity"));
            watch(p.match().coordinator(), QStringLiteral("match"));
            watch(p.record().kifuNavController(), QStringLiteral("kifuNavController"));
            watch(p.board().boardMoves(), QStringLiteral("boardMoves"));
            watch(p.board().appearance(), QStringLiteral("appearance"));
            watch(p.analysis().evalGraph(), QStringLiteral("evalGraph"));
            watch(p.match().recordSession(), QStringLiteral("recordSession"));
            watch(p.match().localGameUi(), QStringLiteral("localGameUi"));
            watch(p.joseki().windowController(), QStringLiteral("joseki"));
            watch(p.shell().uiStatePolicy(), QStringLiteral("uiStatePolicy"));
        }
        const qsizetype activityIdx = destroyedOrder.indexOf(QStringLiteral("activity"));
        QVERIFY(activityIdx >= 0);
        for (const QString& tag : {QStringLiteral("uiStatePolicy"), QStringLiteral("joseki"),
                                   QStringLiteral("localGameUi"), QStringLiteral("recordSession"),
                                   QStringLiteral("evalGraph"), QStringLiteral("boardMoves"),
                                   QStringLiteral("appearance"), QStringLiteral("kifuNavController"),
                                   QStringLiteral("match")}) {
            const qsizetype idx = destroyedOrder.indexOf(tag);
            QVERIFY2(idx >= 0 && idx < activityIdx,
                     qPrintable(QStringLiteral("%1 destroyed at %2, activity at %3").arg(tag).arg(idx).arg(activityIdx)));
        }
        // 厳密 2 層 DAG 逆順 LIFO:
        // Shell(uiStatePolicy) -> Joseki -> Match(localGameUi/recordSession) -> Analysis(evalGraph)
        // -> Board(boardMoves/appearance) -> Record(kifuNavController) -> Core(match -> activity)
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("uiStatePolicy")) < destroyedOrder.indexOf(QStringLiteral("joseki")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("joseki")) < destroyedOrder.indexOf(QStringLiteral("localGameUi")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("localGameUi")) < destroyedOrder.indexOf(QStringLiteral("evalGraph")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("recordSession")) < destroyedOrder.indexOf(QStringLiteral("evalGraph")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("evalGraph")) < destroyedOrder.indexOf(QStringLiteral("boardMoves")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("boardMoves")) < destroyedOrder.indexOf(QStringLiteral("kifuNavController")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("appearance")) < destroyedOrder.indexOf(QStringLiteral("kifuNavController")));
        QVERIFY(destroyedOrder.indexOf(QStringLiteral("kifuNavController")) < destroyedOrder.indexOf(QStringLiteral("match")));
    }
};
QTEST_MAIN(TestWiringContracts)
#include "tst_wiring_contracts.moc"
