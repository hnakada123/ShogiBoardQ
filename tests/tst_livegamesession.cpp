#include <QtTest>
#include <QSignalSpy>

#include "livegamesession.h"
#include "kifubranchtree.h"
#include "branchtree_test_util.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "shogimove.h"

static const QString kHirateSfen =
    QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

/// 取り込んだ表記だけを持つ時間（数として読めない表記。保存するときはこの表記のまま書く）
static RecordTime importedTime(const QString& text)
{
    RecordTime time;
    time.importedText = text;
    return time;
}

/// 指した手の行（指し手そのものは使わないテスト用）
static RecordEntry playedEntry(const QString& text, const QString& sfen, const QString& time = QString())
{
    return RecordEntry::played(ShogiMove(), text, sfen, importedTime(time));
}

class SessionObserver : public QObject
{
    Q_OBJECT
public:
    LiveGameSession* session = nullptr;
    const KifuNavigationState* nav = nullptr;
    int notifications = 0;
    bool consistent = true;
public slots:
    void treeChanged()
    {
        ++notifications;
        const auto* node = session->liveNode();
        // ツリーが変わった時点で、表示中の手も最新の手へ移っている
        consistent = consistent && node && node->ply() == session->anchorPly() + session->moveCount()
            && nav->currentNode() == node
            && node->isTerminal() == !session->canAddMove();
    }
};

class TestLiveGameSession : public QObject
{
    Q_OBJECT

private slots:
    /// 中断した行から続ける: 行を消し、直前の手の次から足せる。続けられない番号では棋譜を変えない
    void resumeFromTerminalContinuesAfterLastMove()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();
        session.appendRecord(playedEntry(QStringLiteral("▲７六歩(77)"), QStringLiteral("sfen-1")));
        const int moveId = session.liveNode()->nodeId();
        session.appendRecord(RecordEntry::ending(TerminalType::Interrupt, Turn::White));
        const int terminalId = session.liveNode()->nodeId();
        session.commit();

        QSignalSpy removed(&tree, &KifuBranchTree::subtreeRemoved);
        for (const int id : {-1, terminalId + 100, moveId, tree.root()->nodeId()}) {
            QVERIFY(!session.resumeFromTerminal(id));
        }
        QVERIFY(removed.isEmpty());
        QVERIFY(!session.isActive());
        QCOMPARE(nav.currentNode()->nodeId(), terminalId);

        QVERIFY(session.resumeFromTerminal(terminalId));
        QCOMPARE(removed.size(), 1);
        QVERIFY(!tree.nodeAt(terminalId));
        QVERIFY(session.isActive() && session.canAddMove());
        QCOMPARE(nav.currentNode()->nodeId(), moveId);
        QCOMPARE(session.liveNode()->nodeId(), moveId);
        session.appendRecord(playedEntry(QStringLiteral("△３四歩(33)"), QStringLiteral("sfen-2")));
        QCOMPARE(session.liveNode()->ply(), 2);
        QCOMPARE(session.liveNode()->parent()->nodeId(), moveId);
    }

    void typedRecordsAreAtomicAndIndependentOfLabel()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();
        SessionObserver observer;
        observer.session = &session;
        observer.nav = &nav;
        connect(&tree, &KifuBranchTree::nodeAppended, &observer, &SessionObserver::treeChanged);
        RecordEntry move;
        move.displayText = QStringLiteral("投了という文字を含む通常手");
        move.sfen = QStringLiteral("next-sfen");
        move.time = RecordTime::fromMilliseconds(1250, 1250);
        session.appendRecord(move);
        QVERIFY(session.canAddMove());
        QCOMPARE(session.liveNode()->terminalType(), TerminalType::None);
        QCOMPARE(session.liveNode()->time().elapsedMs, 1250);
        auto ending = RecordEntry::ending(TerminalType::Timeout, Turn::White);
        ending.displayText = QStringLiteral("localized ending");
        session.appendRecord(ending);
        QCOMPARE(session.liveNode()->terminalType(), TerminalType::Timeout);
        QCOMPARE(nav.currentSfen(), move.sfen);
        QVERIFY(!session.canAddMove());
        QVERIFY(observer.consistent);
        QCOMPARE(observer.notifications, 2);
        session.appendRecord(move);
        QCOMPARE(observer.notifications, 2);
        QCOMPARE(session.moveCount(), 2);
    }

    void typedRecordsReuseByValue()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        auto ending = RecordEntry::ending(TerminalType::Resign, Turn::Black);
        auto* original = tree.addRecord(tree.root(), ending);
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();
        ending.displayText = QStringLiteral("Resigned");
        session.appendRecord(ending);
        QCOMPARE(session.liveNode(), original);
        QCOMPARE(tree.nodeCount(), 2);
        session.discard();
        session.startFromRoot();
        RecordEntry normal;
        normal.displayText = QStringLiteral("投了");
        normal.sfen = QStringLiteral("different position");
        session.appendRecord(normal);
        QVERIFY(session.liveNode() != original);
        QVERIFY(!session.liveNode()->isTerminal());
        QVERIFY(session.canAddMove());
        QCOMPARE(tree.nodeCount(), 3);
    }

    /// 数で持つ時間は「分:秒/時:分:秒」で書き、取り込んだ表記はそのまま書く
    void recordTimeWritesTextBack()
    {
        const auto generated = RecordTime::fromMilliseconds(62345, 45296789);
        QCOMPARE(generated.toText(), QStringLiteral("01:02.345/12:34:56.789"));
        const RecordTime unknown = importedTime(QStringLiteral("-"));
        QVERIFY(!unknown.valid);
        QCOMPARE(unknown.toText(), QStringLiteral("-"));
    }

    void startFromRoot()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();

        QVERIFY(session.isActive());
        QCOMPARE(session.anchorPly(), 0);
    }

    void startFromNode()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("move1"), QStringLiteral("sfen1"));
        auto* n2 = TestTree::addMove(tree, n1, move, QStringLiteral("move2"), QStringLiteral("sfen2"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n2);

        QVERIFY(session.isActive());
        QCOMPARE(session.anchorPly(), 2);
    }

    void addMove_incrementsMoveCount()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();

        QCOMPARE(session.moveCount(), 0);

        session.appendRecord(playedEntry(QStringLiteral("▲７六歩"), QStringLiteral("sfen1"), QStringLiteral("0:10")));
        QCOMPARE(session.moveCount(), 1);

        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("sfen2"), QStringLiteral("0:05")));
        QCOMPARE(session.moveCount(), 2);
    }

    void commit_addsToTree()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        int nodesBefore = tree.nodeCount();

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();

        session.appendRecord(playedEntry(QStringLiteral("▲７六歩"), QStringLiteral("sfen1"), QString()));
        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("sfen2"), QString()));

        auto* result = session.commit();
        QVERIFY(result != nullptr);
        QVERIFY(!session.isActive());

        // Tree should have more nodes now
        QVERIFY(tree.nodeCount() > nodesBefore);
    }

    void discard_resetsSession()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();
        QVERIFY(session.isActive());

        session.appendRecord(playedEntry(QStringLiteral("▲７六歩"), QStringLiteral("sfen1"), QString()));
        QCOMPARE(session.moveCount(), 1);

        // discard resets session state (nodes already added stay in tree)
        session.discard();
        QVERIFY(!session.isActive());
        QCOMPARE(session.moveCount(), 0);
    }

    void stressTest_repeatedSessions()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);

        for (int cycle = 0; cycle < 50; ++cycle) {
            session.startFromRoot();
            QVERIFY(session.isActive());

            for (int i = 0; i < 10; ++i) {
                session.appendRecord(playedEntry(QStringLiteral("move%1_%2").arg(cycle).arg(i), QStringLiteral("sfen%1_%2").arg(cycle).arg(i), QString()));
            }
            QCOMPARE(session.moveCount(), 10);

            session.commit();
            QVERIFY(!session.isActive());
        }

        // Tree should have all committed moves
        QVERIFY(tree.lineCount() >= 1);
    }

    /// 対局の最新の手の手数は、開始した局面の手数＋指した手の数
    void liveNodePly()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);

        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("m1"), QStringLiteral("s1"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);

        session.appendRecord(playedEntry(QStringLiteral("m2"), QStringLiteral("s2"), QString()));
        session.appendRecord(playedEntry(QStringLiteral("m3"), QStringLiteral("s3"), QString()));

        QCOMPARE(session.liveNode()->ply(), 3); // anchorPly(1) + moveCount(2)
        QCOMPARE(nav.currentPly(), 3);
    }

    void addMove_reusesExistingChild()
    {
        // 対局後に途中局面へ戻り、既存の手と同じ手を指し直しても重複ノードを作らない
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));
        auto* n2 = TestTree::addMove(tree, n1, move, QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"));
        TestTree::addTerminalMove(tree, n2, TerminalType::Resign, Turn::Black);
        const int nodesBefore = tree.nodeCount();

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"), QStringLiteral("0:15")));

        QCOMPARE(tree.nodeCount(), nodesBefore);   // ノードは増えない
        QCOMPARE(session.liveNode(), n2);           // 既存ノードを再利用
        QCOMPARE(n1->childCount(), 1);
        QCOMPARE(tree.lineCount(), 1);
        QCOMPARE(session.moveCount(), 1);
        QCOMPARE(nav.currentLineIndex(), 0);
    }

    /// 棋譜の途中から続けた対局の情報は、新しく作った最初の手のコメントになる（指し直した既存の手には付けない）
    void firstMoveNoteBecomesCommentOfNewNode()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));
        auto* n2 = TestTree::addMove(tree, n1, move, QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        session.setFirstMoveNote(QStringLiteral("continued"));
        // 既存の手を指し直した: コメントは付けず、次に作る手まで残す
        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"), QStringLiteral("0:15")));
        QCOMPARE(session.liveNode(), n2);
        QVERIFY(n2->comment().isEmpty());
        session.appendRecord(playedEntry(QStringLiteral("▲２六歩"), QStringLiteral("board3 w - 4"), QStringLiteral("0:05")));
        KifuBranchNode* created = session.liveNode();
        QVERIFY(created != n2);
        QCOMPARE(created->comment(), QStringLiteral("continued"));
        // 2手目以降には付けない
        session.appendRecord(playedEntry(QStringLiteral("△８四歩"), QStringLiteral("board4 b - 5"), QStringLiteral("0:05")));
        QVERIFY(session.liveNode()->comment().isEmpty());
    }

    void addMove_branchesAtDivergence()
    {
        // 同じ手を1手指し直した後に別の手を指すと、分岐は実際に手が分かれた地点にできる
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));
        auto* n2 = TestTree::addMove(tree, n1, move, QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"));
        auto* n3 = TestTree::addTerminalMove(tree, n2, TerminalType::Resign, Turn::Black);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("board2 b - 3"), QString()));
        session.appendRecord(playedEntry(QStringLiteral("▲２六歩"), QStringLiteral("board3 w - 4"), QString()));

        QCOMPARE(n1->childCount(), 1);              // ３四歩は重複しない
        QCOMPARE(n2->childCount(), 2);              // 投了 と ２六歩 の分岐
        QVERIFY(n2->hasBranch());
        QCOMPARE(n2->childAt(0), n3);
        QCOMPARE(session.liveNode(), n2->childAt(1));
        QCOMPARE(session.liveNode()->ply(), 3);
        QCOMPARE(tree.lineCount(), 2);
        QCOMPARE(tree.allLines().at(1).branchPly, 3);

        auto* end = session.commit();
        QCOMPARE(end, n2->childAt(1));
        QVERIFY(!session.isActive());
    }

    void addMove_terminalCarriesParentSfen()
    {
        // ライブ対局の終局手は盤面から組んだ次手番号付き SFEN で渡されるが、
        // ツリー上のノードは親と同じ局面を持つこと
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        session.appendRecord(RecordEntry::ending(TerminalType::Resign, Turn::White, importedTime(QStringLiteral("0:05"))));

        KifuBranchNode* terminal = session.liveNode();
        QVERIFY(terminal != nullptr);
        QVERIFY(terminal->isTerminal());
        QCOMPARE(terminal->sfen(), n1->sfen());
        QCOMPARE(terminal->timeText(), QStringLiteral("0:05"));
        // 正本とセッションは終局行でも同じ局面を観測する。
        QCOMPARE(nav.currentSfen(), terminal->sfen());
    }

    void addMove_terminalStopsFurtherMoves()
    {
        // 終局手を追加するとセッションは終了状態になり、以降の追加は無視される
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        QVERIFY(session.canAddMove());

        session.appendRecord(RecordEntry::ending(TerminalType::Resign, Turn::White, RecordTime{}));
        QVERIFY(!session.canAddMove());
        KifuBranchNode* terminal = session.liveNode();
        QVERIFY(terminal != nullptr && terminal->isTerminal());
        QCOMPARE(session.moveCount(), 1);

        session.appendRecord(playedEntry(QStringLiteral("▲２六歩"), QStringLiteral("board2 b - 4"), QString()));
        QCOMPARE(session.moveCount(), 1);             // 追加されない
        QCOMPARE(session.liveNode(), terminal);       // 位置も動かない
        QCOMPARE(terminal->childCount(), 0);

        // commit はリアルタイム追加済みの終局手ノードを返す
        QCOMPARE(session.commit(), terminal);
        QVERIFY(!session.isActive());
    }

    void addMove_reusesTerminalOfSameType()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        ShogiMove move;
        auto* n1 = TestTree::addMove(tree, tree.root(), move, QStringLiteral("▲７六歩"), QStringLiteral("board1 w - 2"));
        auto* resign = TestTree::addTerminalMove(tree, n1, TerminalType::Resign, Turn::White);

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(n1);
        session.appendRecord(RecordEntry::ending(TerminalType::Resign, Turn::White, RecordTime{}));

        QCOMPARE(n1->childCount(), 1);
        QCOMPARE(session.liveNode(), resign);
    }

    // 棋譜の途中から対局しても、累計時間は同じ側の直前の累計から続ける
    void continuedTimeContinuesRecordTotals()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        auto* m1 = TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲７六歩(77)"), QStringLiteral("s1"),
                                QStringLiteral("00:05/00:00:05"));
        auto* m2 = TestTree::addMove(tree, m1, ShogiMove(), QStringLiteral("△３四歩(33)"), QStringLiteral("s2"),
                                QStringLiteral("00:03/00:00:03"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(m2);
        // 先手：棋譜の累計 5 秒 + 今回 2 秒
        const RecordTime first = session.continuedTime(RecordTime::fromMilliseconds(2000, 2000));
        QCOMPARE(first.elapsedMs, 2000);
        QCOMPARE(first.totalMs, 7000);
        session.setFirstMoveNote(QStringLiteral("対局メモ"));
        session.appendRecord(RecordEntry::played(ShogiMove(), QStringLiteral("▲２六歩(27)"), QStringLiteral("s3"), first));
        // 後手：棋譜の累計 3 秒 + 今回 4 秒
        QCOMPARE(session.continuedTime(RecordTime::fromMilliseconds(4000, 4000)).totalMs, 7000);
        // 読めない表記はそのまま
        const RecordTime unknown = session.continuedTime(importedTime(QStringLiteral("-")));
        QVERIFY(!unknown.valid);
        QCOMPARE(unknown.toText(), QStringLiteral("-"));
        // 最初に新しく作った手にメモが付く
        QCOMPARE(m2->childCount(), 1);
        QCOMPARE(m2->childAt(0)->comment(), QStringLiteral("対局メモ"));
    }

    /// 続けた棋譜の累計にミリ秒の端数があっても（T に小数のある CSA など）、対局の手は秒の単位で書く
    void continuedTimeDropsMillisecondsOfRecordTotals()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        auto* m1 = TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲７六歩(77)"), QStringLiteral("s1"),
                                     QStringLiteral("00:05.250/00:00:05.250"));
        auto* m2 = TestTree::addMove(tree, m1, ShogiMove(), QStringLiteral("△３四歩(33)"), QStringLiteral("s2"),
                                     QStringLiteral("00:03/00:00:03"));

        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromNode(m2);
        // 先手：棋譜の累計 5.250 秒 + 今回 2 秒 → 累計は 7 秒、1手は 2 秒
        QCOMPARE(session.continuedTime(RecordTime::fromMilliseconds(2000, 2000)).toText(),
                 QStringLiteral("00:02/00:00:07"));
    }

    /// 棋譜を作り直して対局を始めた局面が消えたら、記録をやめる（中断して再開を待つ対局も）
    void treeRebuildEndsTheSession()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        session.startFromRoot();
        session.appendRecord(playedEntry(QStringLiteral("▲７六歩"), QStringLiteral("s1")));
        session.appendRecord(RecordEntry::ending(TerminalType::Interrupt, Turn::White));
        QVERIFY(session.isActive());
        QSignalSpy active(&session, &LiveGameSession::activeChanged);

        TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲２六歩"), QStringLiteral("s2"));
        QVERIFY(session.isActive());   // 開始した局面が残っていれば続ける

        tree.setRootSfen(kHirateSfen);
        QVERIFY(!session.isActive());
        QCOMPARE(active.count(), 1);
        QCOMPARE(session.liveNode(), tree.root());
    }

    /// 開始・追記・待った・終了のたびに、表示中の手が対局の最新の手へ移る
    void navigationFollowsLiveGame()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        auto* m1 = TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲７六歩"), QStringLiteral("s1"));
        TestTree::addMove(tree, m1, ShogiMove(), QStringLiteral("△３四歩"), QStringLiteral("s2"));
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        QSignalSpy active(&session, &LiveGameSession::activeChanged);

        session.startFromNode(m1);
        QCOMPARE(active.count(), 1);
        QCOMPARE(nav.currentNode(), m1);
        session.appendRecord(playedEntry(QStringLiteral("△８四歩"), QStringLiteral("b2")));
        session.appendRecord(playedEntry(QStringLiteral("▲２六歩"), QStringLiteral("b3")));
        QCOMPARE(nav.currentNode(), session.liveNode());
        QCOMPARE(nav.currentPly(), 3);
        QCOMPARE(nav.currentLineIndex(), 1);

        QVERIFY(session.canUndoMoves(2));
        QVERIFY(!session.canUndoMoves(3));
        QVERIFY(session.undoMoves(2));
        QCOMPARE(nav.currentNode(), m1);

        session.appendRecord(playedEntry(QStringLiteral("△５四歩"), QStringLiteral("c2")));
        KifuBranchNode* end = session.commit();
        QCOMPARE(active.count(), 2);
        QVERIFY(!session.isActive());
        QCOMPARE(nav.currentNode(), end);
        QCOMPARE(end->parent(), m1);
    }

    /// 開始局面は残ったまま、対局中に足した部分木だけが削除されてもダングリング参照せず discard される
    void subtreeRemovalOfLiveParentDiscardsSafely()
    {
        KifuBranchTree tree;
        tree.setRootSfen(kHirateSfen);
        KifuNavigationState nav(&tree);
        LiveGameSession session(&tree, &nav);
        QSignalSpy active(&session, &LiveGameSession::activeChanged);

        session.startFromRoot();
        session.appendRecord(playedEntry(QStringLiteral("▲７六歩"), QStringLiteral("s1")));
        KifuBranchNode* firstMove = session.liveNode();
        QVERIFY(firstMove != nullptr);
        session.appendRecord(playedEntry(QStringLiteral("△３四歩"), QStringLiteral("s2")));
        QCOMPARE(session.moveCount(), 2);

        // ルート（m_anchorNodeId）は残したまま、1手目以降の部分木（m_liveParent を含む）を削除する
        QVERIFY(tree.removeSubtree(firstMove));
        QVERIFY(!session.isActive());
        QCOMPARE(active.count(), 2);
        QCOMPARE(session.liveNode(), tree.root());
        QCOMPARE(session.branchPoint(), nullptr);
        QVERIFY(!session.canAddMove());
    }
};

QTEST_MAIN(TestLiveGameSession)
#include "tst_livegamesession.moc"
