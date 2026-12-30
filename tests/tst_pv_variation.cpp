/// @file tst_pv_variation.cpp
/// @brief 思考の表・棋譜解析の結果から、エンジンの読み筋を棋譜に足す操作（PvVariationController）のテスト

#include <QtTest>
#include <QAction>
#include <QMenu>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStatusBar>

#include "appactivitystate.h"
#include "branchtree_test_util.h"
#include "branchtreeeditcontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "livegamesession.h"
#include "moverecord.h"
#include "operationpolicy.h"
#include "pvvariationcontroller.h"
#include "sfenutils.h"
#include "shogienginethinkingmodel.h"
#include "shogiposition.h"
#include "thinkinginforow.h"

namespace {

using Plan = PvVariationController::Plan;
using Refusal = PvVariationController::Plan::Refusal;

/// 棋譜と、読み筋を足す部品一式
struct Harness {
    KifuBranchTree tree;
    KifuNavigationState state{&tree};
    KifuNavigationController nav{&state};
    LiveGameSession live{&tree, &state};
    AppActivityState activity;
    OperationPolicy policy{policyDeps()};
    BranchTreeEditController edit{editDeps()};
    KifuAnalysisListModel analysis;
    QStatusBar statusBar;
    PvVariationController controller{{&edit, &state, &analysis, &statusBar}};

    /// startSfen から usiMoves を指した棋譜を作り、開始局面を表示する
    explicit Harness(const QString& usiMoves = {}, const QString& startSfen = SfenUtils::hirateSfen())
    {
        tree.setRootSfen(startSfen);
        play(tree.root(), usiMoves);
        state.goToRoot();
    }

    /// parent の後に usiMoves を指し、最後の手を返す
    KifuBranchNode* play(KifuBranchNode* parent, const QString& usiMoves)
    {
        const QStringList moves = usiMoves.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString& usi : moves) {
            Position position = *parent->position();
            const auto entry = MoveRecord::play(position, *UsiMove::parse(usi),
                                                parent->isActualMove() ? parent->move().move.to : BoardSquare{});
            Q_ASSERT(entry);
            parent = tree.addRecord(parent, *entry);
        }
        return parent;
    }

    KifuBranchNode* mainLine(int ply) const { return TestTree::findByPlyOnMainLine(tree, ply); }

    static PvText pvAt(const KifuBranchNode* node, const QString& usiMoves)
    {
        return PvText::play(node->sfen(), usiMoves);
    }

    static ThinkingInfoRow thinkingRow(const PvText& pv)
    {
        ThinkingInfoRow row;
        row.pv = pv;
        return row;
    }

    QAction* thinkingAction(QMenu& menu, const PvText& pv)
    {
        thinking.enqueuePrependRow(thinkingRow(pv), 10);
        thinking.flushPending();
        controller.onThinkingRowContextMenu(&thinking, 0, &menu);
        return menu.findChild<QAction*>(QStringLiteral("addPvToRecord"));
    }

    ShogiEngineThinkingModel thinking;

private:
    OperationPolicy::Deps policyDeps() const
    {
        OperationPolicy::Deps d;
        d.activity = &activity;
        d.liveSession = &live;
        return d;
    }

    BranchTreeEditController::Deps editDeps()
    {
        BranchTreeEditController::Deps d;
        d.tree = &tree;
        d.navState = &state;
        d.navController = &nav;
        d.policy = &policy;
        return d;
    }
};

QString usiLine(const KifuBranchNode* node)
{
    QStringList moves;
    for (; node && node->ply() > 0; node = node->parent()) moves.prepend(node->move().move.toString());
    return moves.join(QLatin1Char(' '));
}

} // namespace

class TestPvVariation : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    /// 途中の局面の読み筋は、本譜を変えずに変化として足す。表示中の手は動かない
    void addsVariationWithoutMoving()
    {
        Harness h(QStringLiteral("7g7f 3c3d 2g2f"));
        KifuBranchNode* ply2 = h.mainLine(2);
        h.state.setCurrentNode(ply2);
        const PvText pv = Harness::pvAt(ply2, QStringLiteral("6g6f 8c8d 2h6h"));

        const Plan plan = h.controller.planFor(pv);
        QVERIFY(plan.refusal == Refusal::None);
        QCOMPARE(plan.base, ply2);
        QCOMPARE(plan.newMoves, 3);
        QCOMPARE(plan.attachPly, 2);
        QVERIFY(!plan.continuesLine);

        QCOMPARE(h.controller.addToRecord(pv), 3);
        QCOMPARE(h.state.currentNode(), ply2);
        QCOMPARE(ply2->childCount(), 2);
        QCOMPARE(usiLine(ply2->childAt(0)), QStringLiteral("7g7f 3c3d 2g2f"));   // 本譜は先頭のまま
        const KifuBranchNode* end = ply2->childAt(1)->childAt(0)->childAt(0);
        QCOMPARE(usiLine(end), QStringLiteral("7g7f 3c3d 6g6f 8c8d 2h6h"));
        QCOMPARE(end->ply(), 5);
        QCOMPARE(end->displayText(), QStringLiteral("▲６八飛(28)"));
        QVERIFY(end->record().time.toText().isEmpty());   // 指した手ではないので、消費時間は空欄
        QVERIFY(!h.statusBar.currentMessage().isEmpty());
    }

    /// 手順の末尾の局面の読み筋は、手順の続きになる。直前の手と同じマスの手は「同」と書く
    void continuesLineAtItsEnd()
    {
        Harness h(QStringLiteral("7g7f 3c3d"));
        KifuBranchNode* last = h.mainLine(2);
        const PvText pv = Harness::pvAt(last, QStringLiteral("8h2b+ 3a2b"));
        QVERIFY(h.controller.planFor(pv).continuesLine);
        QCOMPARE(h.controller.addToRecord(pv), 2);
        QCOMPARE(h.mainLine(4)->displayText(), QStringLiteral("△同　銀(31)"));
        QCOMPARE(h.state.currentPly(), 0);
    }

    /// 棋譜にすでにある手はたどるだけで、その先の手だけを足す。全部あれば足さない
    void reusesExistingMoves()
    {
        Harness h(QStringLiteral("7g7f 3c3d 2g2f 4c4d"));
        KifuBranchNode* ply1 = h.mainLine(1);
        const PvText pv = Harness::pvAt(ply1, QStringLiteral("3c3d 2g2f 8c8d 2f2e"));
        const Plan plan = h.controller.planFor(pv);
        QCOMPARE(plan.newMoves, 2);
        QCOMPARE(plan.attachPly, 3);
        QVERIFY(!plan.continuesLine);
        QCOMPARE(h.controller.addToRecord(pv), 2);
        QCOMPARE(ply1->childCount(), 1);
        QCOMPARE(h.mainLine(3)->childCount(), 2);

        QVERIFY(h.controller.planFor(pv).refusal == Refusal::AlreadyInRecord);
        const quint64 revision = h.tree.revision();
        QCOMPARE(h.controller.addToRecord(pv), 0);
        QCOMPARE(h.tree.revision(), revision);
    }

    /// 合法でない手（ここでは王手放置）の手前まで足す。1手目から合法でなければ足さない
    void stopsBeforeIllegalMove()
    {
        // 後手玉（２一）に先手の飛（２九）の王手がかかっている局面
        Harness h({}, QStringLiteral("7k1/9/9/9/9/9/9/9/K6R1 w - 1"));
        const PvText ignoresCheck = Harness::pvAt(h.tree.root(), QStringLiteral("2a1a 2i1i 1a1b"));
        QCOMPARE(ignoresCheck.moveCount(), 3);   // 読み筋の値は、王手放置でも指せる
        QCOMPARE(h.controller.addToRecord(ignoresCheck), 2);
        QCOMPARE(usiLine(h.mainLine(2)), QStringLiteral("2a1a 2i1i"));

        const PvText illegalFirst = Harness::pvAt(h.tree.root(), QStringLiteral("2a2b"));
        QCOMPARE(illegalFirst.moveCount(), 1);
        QVERIFY(h.controller.planFor(illegalFirst).refusal == Refusal::NoMoves);
        QCOMPARE(h.controller.addToRecord(illegalFirst), 0);
    }

    /// 表示中の手と違う局面の読み筋（検討の後に移ったときなど）は、その局面の手の後に足す
    void findsBaseOutsideCurrentLine()
    {
        Harness h(QStringLiteral("7g7f 3c3d 2g2f"));
        KifuBranchNode* branch = h.play(h.mainLine(1), QStringLiteral("8c8d 2g2f"));
        const PvText pv = Harness::pvAt(branch, QStringLiteral("8d8e"));
        h.state.setCurrentNode(h.mainLine(3));
        QCOMPARE(h.controller.planFor(pv).base, branch);
        QCOMPARE(h.controller.addToRecord(pv), 1);
        QCOMPARE(branch->childCount(), 1);
    }

    /// 手順前後で同じ局面になる手が2つあれば、表示中の手順の方に足す
    void prefersDisplayedLineForTranspositions()
    {
        Harness h(QStringLiteral("7g7f 3c3d 2g2f"));
        KifuBranchNode* branch = h.play(h.tree.root(), QStringLiteral("2g2f 3c3d 7g7f"));
        const PvText pv = Harness::pvAt(branch, QStringLiteral("8c8d"));
        QCOMPARE(h.controller.planFor(pv).base, h.mainLine(3));
        h.state.setCurrentNode(branch);
        QCOMPARE(h.controller.planFor(pv).base, branch);
        h.state.setCurrentNode(branch->parent(), branch);
        QCOMPARE(h.controller.planFor(pv).base, branch);
    }

    /// 同じ局面が何度も現れる手順では、手数の同じ手の後に足す
    void usesMoveNumberForRepeatedPositions()
    {
        const QString shuffle = QStringLiteral("2h3h 8b7b 3h2h 7b8b");
        Harness h(shuffle + QLatin1Char(' ') + shuffle);
        for (const int ply : {0, 4, 8}) {
            const PvText pv = Harness::pvAt(h.mainLine(ply), QStringLiteral("7g7f"));
            QCOMPARE(h.controller.planFor(pv).base, h.mainLine(ply));
        }
    }

    /// 手数を1にして探索した局面（開始局面の詰み探索）は、開始局面の手数が違っても局面で見つける
    void findsStartPositionWithOtherMoveNumber()
    {
        const Position start = *Position::fromSfen(SfenUtils::hirateSfen());
        Harness h({}, start.toSfen(Turn::Black, 57));
        const PvText pv = PvText::play(SfenUtils::hirateSfen(), QStringLiteral("7g7f"));
        QCOMPARE(h.controller.planFor(pv).base, h.tree.root());
        QCOMPARE(h.controller.addToRecord(pv), 1);
    }

    /// 終局の行を表示中でも、終局の前の局面の読み筋を変化として足す
    void addsBesideTerminalRow()
    {
        Harness h(QStringLiteral("7g7f 3c3d"));
        KifuBranchNode* last = h.mainLine(2);
        KifuBranchNode* resign = TestTree::addTerminalMove(h.tree, last, TerminalType::Resign, Turn::Black);
        h.state.setCurrentNode(resign);
        const PvText pv = Harness::pvAt(last, QStringLiteral("2g2f"));
        const Plan plan = h.controller.planFor(pv);
        QCOMPARE(plan.base, last);
        QVERIFY(!plan.continuesLine);
        QCOMPARE(h.controller.addToRecord(pv), 1);
        QCOMPARE(last->childAt(0), resign);
        QCOMPARE(last->childCount(), 2);
        QCOMPARE(h.state.currentNode(), resign);
    }

    /// 棋譜にない局面の読み筋（先読みなど）・読み筋のない行・棋譜を変えられない間は足さない
    void refusesWhenNotAddable()
    {
        Harness h(QStringLiteral("7g7f"));
        const QString pondered = Position::sfenAfter(h.mainLine(1)->sfen(), QStringLiteral("3c3d"));
        QVERIFY(h.controller.planFor(PvText::play(pondered, QStringLiteral("2g2f"))).refusal
                == Refusal::PositionNotFound);
        QVERIFY(h.controller.planFor(PvText{}).refusal == Refusal::NoMoves);

        const PvText pv = Harness::pvAt(h.mainLine(1), QStringLiteral("3c3d 2g2f"));
        using Activity = AppActivityState::Activity;
        for (const Activity busy : {Activity::DuringGame, Activity::DuringAnalysis, Activity::DuringPositionEdit}) {
            const ActivityLease lease = h.activity.begin(busy, &h.tree);
            QVERIFY(h.controller.planFor(pv).refusal == Refusal::NotEditable);
            QCOMPARE(h.controller.addToRecord(pv), 0);
        }
        // 検討・詰み探索の間は足せる
        for (const Activity open : {Activity::DuringConsideration, Activity::DuringTsumeSearch}) {
            const ActivityLease lease = h.activity.begin(open, &h.tree);
            QVERIFY(h.controller.planFor(pv).refusal == Refusal::None);
        }
    }

    /// 思考の表の右クリック: メニューを開いた行の読み筋を足す（行が入れ替わっても、開いたときの値）
    void thinkingRowMenu_addsPv()
    {
        Harness h(QStringLiteral("7g7f 3c3d"));
        const PvText pv = Harness::pvAt(h.mainLine(1), QStringLiteral("8c8d 2g2f"));
        QMenu menu;
        QAction* action = h.thinkingAction(menu, pv);
        QVERIFY(action);
        QVERIFY(action->isEnabled());
        QVERIFY2(action->text().contains(QLatin1Char('2')), qPrintable(action->text()));
        QVERIFY(!action->toolTip().isEmpty());
        h.thinking.clear();
        action->trigger();
        QCOMPARE(h.mainLine(1)->childCount(), 2);

        // すべて棋譜にあれば押せない。理由を出す
        QMenu again;
        action = h.thinkingAction(again, pv);
        QVERIFY(!action->isEnabled());
        QVERIFY(action->toolTip() != action->text());
    }

    /// メニューを開いている間に棋譜が変わったら、選んだときの棋譜で決め直す
    void menuAction_rechecksRecordWhenTriggered()
    {
        Harness h(QStringLiteral("7g7f 3c3d"));
        QMenu menu;
        QAction* action = h.thinkingAction(menu, Harness::pvAt(h.mainLine(1), QStringLiteral("8c8d")));
        QVERIFY(action->isEnabled());
        h.tree.setRootSfen(QStringLiteral("7k1/9/9/9/9/9/9/9/K6R1 b - 1"));
        action->trigger();
        QCOMPARE(h.tree.root()->childCount(), 0);
    }

    /// 棋譜解析の結果の行では、行に出している読み筋（その手を指す前の局面の読み筋）を足す
    void analysisRowMenu_addsShownPv()
    {
        Harness h(QStringLiteral("7g7f 3c3d"));
        const char* pvs[] = {"2g2f 8c8d", "8c8d 2g2f", "2g2f"};
        for (int ply = 0; ply <= 2; ++ply) {
            KifuAnalysisRow row;
            row.ply = ply;
            row.beforeSfen = ply > 0 ? h.mainLine(ply - 1)->sfen() : QString();
            row.sfen = h.mainLine(ply)->sfen();
            row.pv = Harness::pvAt(h.mainLine(ply), QString::fromLatin1(pvs[ply]));
            h.analysis.appendRow(row);
        }
        QMenu menu;
        h.controller.onAnalysisRowContextMenu(2, &menu);
        auto* action = menu.findChild<QAction*>(QStringLiteral("addPvToRecord"));
        QVERIFY(action);
        action->trigger();
        QCOMPARE(h.mainLine(1)->childCount(), 2);
        QCOMPARE(usiLine(h.mainLine(1)->childAt(1)->childAt(0)), QStringLiteral("7g7f 8c8d 2g2f"));

        // 行の外では項目を出さない
        QMenu none;
        h.controller.onAnalysisRowContextMenu(9, &none);
        QVERIFY(none.isEmpty());
    }
};

QTEST_MAIN(TestPvVariation)
#include "tst_pv_variation.moc"
