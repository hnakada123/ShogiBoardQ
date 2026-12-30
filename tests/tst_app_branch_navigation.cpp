/// @file tst_app_branch_navigation.cpp
/// @brief 棋譜を移る操作（ボタン・分岐ツリー・分岐候補欄）を、本体の合成ルートで組み立てた部品で確かめるテスト
///
/// 操作は KifuNavigationController が表示中の手（KifuNavigationState）を動かすだけで、
/// 盤・棋譜欄・分岐候補欄は表示中の手の変化を受けて自分で合わせる。

#include <QtTest>
#include <QComboBox>
#include <QDockWidget>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>

#include "branchtreeview.h"
#include "appactivitystate.h"
#include "editactions.h"
#include "evaluationchartview.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "kifudocument.h"
#include "kifubranchlistmodel.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "branchtree_test_util.h"
#include "kifufilecontroller.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifurecordlistmodel.h"
#include "livegamesession.h"
#include "mainwindow.h"
#include "mainwindowcomposer.h"
#include "recordpane.h"
#include "stepbuttons.h"
#include "sessionresetcoordinator.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "gameboard.h"
#include "test_replay.h"

namespace {

const QString kNoLanceSfen =
    QStringLiteral("lnsgkgsn1/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1");

/// 盤の局面（手数を除く）
QString boardPosition(const MainWindowComposer& p)
{
    return p.board().gameBoard()->board()->toSfen().section(QLatin1Char(' '), 0, 2);
}

QString position(const QString& sfen)
{
    return sfen.section(QLatin1Char(' '), 0, 2);
}

} // namespace

class TestAppBranchNavigation : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

    /// 本譜5手と、2手目から分かれる変化（△８四歩 ▲２六歩）を読み込む
    static KifuBranchNode* loadRecord(MainWindowComposer& p)
    {
        if (!p.record().kifuFileController()->loadKifuText(QStringLiteral("position startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e")))
            return nullptr;
        KifuBranchNode* ply1 = TestTree::findByPlyOnMainLine(*p.record().branchTree(), 1);
        const QStringList usi{QStringLiteral("8c8d"), QStringLiteral("2g2f")};
        const QStringList sfens = TestReplay::buildSfenRecord(ply1->sfen(), usi, false);
        const QList<ShogiMove> moves = TestReplay::buildGameMoves(ply1->sfen(), usi);
        KifuBranchNode* branch2 = TestTree::addMove(*p.record().branchTree(), ply1, moves.at(0), QStringLiteral("△８四歩(83)"), sfens.at(1));
        TestTree::addMove(*p.record().branchTree(), branch2, moves.at(1), QStringLiteral("▲２六歩(27)"), sfens.at(2));
        p.record().document()->markSaved(QString());
        p.record().kifuNavController()->goToFirst();
        return branch2;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    void navigationButtonsMoveTheCursorAndTheBoard()
    {
        MainWindow window;
        auto& p = window.composer();
        QVERIFY(loadRecord(p));
        QSignalSpy changed(p.record().navState(), &KifuNavigationState::changed);

        p.record().recordPane()->stepButtons()->nextButton()->click();
        QCOMPARE(p.record().navState()->currentPly(), 1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(boardPosition(p), position(p.record().navState()->currentSfen()));
        QCOMPARE(p.record().kifuRecord()->currentHighlightRow(), 1);

        p.record().recordPane()->stepButtons()->lastButton()->click();
        QCOMPARE(p.record().navState()->currentPly(), 5);
        p.record().recordPane()->stepButtons()->prevButton()->click();
        QCOMPARE(p.record().navState()->currentPly(), 4);
        QCOMPARE(boardPosition(p), position(p.record().navState()->currentSfen()));
        p.record().recordPane()->stepButtons()->firstButton()->click();
        QCOMPARE(p.record().navState()->currentNode(), p.record().branchTree()->root());
        QCOMPARE(boardPosition(p), position(SfenUtils::hirateSfen()));
        QCOMPARE(p.record().kifuRecord()->currentHighlightRow(), 0);
    }

    /// 矢印キー・Home・End で棋譜を移る。ツリーにフォーカスがある間は、ツリーが自分で受け取る
    void keyboardShortcutsStepThroughTheRecord()
    {
        MainWindow window;
        auto& p = window.composer();
        QVERIFY(loadRecord(p));
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        window.setFocus();
        KifuNavigationState* nav = p.record().navState();

        QTest::keyClick(&window, Qt::Key_Right);
        QCOMPARE(nav->currentPly(), 1);
        QTest::keyClick(&window, Qt::Key_End);
        QCOMPARE(nav->currentPly(), 5);
        QTest::keyClick(&window, Qt::Key_Left);
        QCOMPARE(nav->currentPly(), 4);
        QTest::keyClick(&window, Qt::Key_Left, Qt::ControlModifier);
        QCOMPARE(nav->currentPly(), 0);
        QTest::keyClick(&window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(nav->currentPly(), 5);
        QTest::keyClick(&window, Qt::Key_Home);
        QCOMPARE(nav->currentPly(), 0);

        // 表（棋譜欄）にフォーカスがあっても効く
        QWidget* table = p.record().recordPane()->kifuView();
        QTest::keyClick(table, Qt::Key_Right);
        QCOMPARE(nav->currentPly(), 1);

        // 分岐ツリーは、矢印キーで自分の手を選ぶ（右は最初の子、左は親）
        auto* tree = window.findChild<BranchTreeView*>();
        QVERIFY(tree);
        QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_Right, Qt::NoModifier);
        override.ignore();
        QCoreApplication::sendEvent(tree, &override);
        QVERIFY(override.isAccepted());

        // 説明にキーを添える
        QCOMPARE(p.record().recordPane()->stepButtons()->nextButton()->toolTip(),
                 QStringLiteral("1手進む (%1)").arg(QKeySequence(Qt::Key_Right).toString(QKeySequence::NativeText)));

        // 局面送りを止めている間（対局中など）は、キーも効かない
        p.record().kifuNavController()->setStepActionsEnabled(false);
        QTest::keyClick(&window, Qt::Key_End);
        QCOMPARE(nav->currentPly(), 1);
    }

    /// メニューのショートカットが重ならず、貼り付けのキーは対局情報の欄の貼り付けと食い合わない
    void menuShortcutsAreUnambiguous()
    {
        MainWindow window;
        QHash<QString, QString> used;
        const auto actions = window.findChildren<QAction*>();
        for (const QAction* action : actions) {
            if (action->shortcutContext() != Qt::WindowShortcut) continue;
            const auto shortcuts = action->shortcuts();
            for (const QKeySequence& key : shortcuts) {
                const QString text = key.toString(QKeySequence::PortableText);
                QVERIFY2(!used.contains(text), qPrintable(text + QLatin1Char(' ') + action->text()));
                used.insert(text, action->objectName());
            }
        }
        QCOMPARE(used.value(QStringLiteral("Ctrl+Shift+S")), QStringLiteral("actionSaveAs"));
        QCOMPARE(used.value(QStringLiteral("Ctrl+V")), QStringLiteral("actionPasteKifu"));
        QCOMPARE(used.value(QStringLiteral("Ctrl+N")), QStringLiteral("actionNewGame"));
        QVERIFY(!used.contains(QStringLiteral("Ctrl+A")));

        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        auto* host = new QWidget(&window);
        auto* actionsOfHost = new EditActions(host);
        host->setFocusPolicy(Qt::StrongFocus);
        host->show();
        host->setFocus();
        QTRY_VERIFY(host->hasFocus());
        QSignalSpy pasted(actionsOfHost->action(EditActions::Paste), &QAction::triggered);
        auto* pasteKifu = window.findChild<QAction*>(QStringLiteral("actionPasteKifu"));
        pasteKifu->disconnect(); // ダイアログを開かずに、届いたかだけを見る
        QSignalSpy menuPasted(pasteKifu, &QAction::triggered);
        actionsOfHost->setEnabled(EditActions::Paste, true);
        QTest::keyClick(host, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(pasted.count(), 1);
        QCOMPARE(menuPasted.count(), 0);
        // 貼り付けられない欄では、棋譜の貼り付けになる
        actionsOfHost->setEnabled(EditActions::Paste, false);
        QTest::keyClick(host, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(pasted.count(), 1);
        QCOMPARE(menuPasted.count(), 1);
    }

    void evaluationGraphNavigationFollowsGameState_data()
    {
        QTest::addColumn<AppActivityState::Activity>("playing");
        QTest::newRow("local-game") << AppActivityState::Activity::DuringGame;
        QTest::newRow("csa-game") << AppActivityState::Activity::DuringCsaGame;
    }

    /// 対局・再開でグラフからの局面移動を止め、終局・中断で再び操作できる。
    void evaluationGraphNavigationFollowsGameState()
    {
        QFETCH(AppActivityState::Activity, playing);
        MainWindow window;
        auto& p = window.composer();
        QVERIFY(loadRecord(p));
        p.record().kifuNavController()->goToLast();
        p.analysis().evalGraph()->plotEngineScore(Turn::Black, 1, UsiScore::cp(100));
        p.analysis().evalGraph()->plotEngineScore(Turn::Black, 5, UsiScore::cp(200));
        auto* graph = p.analysis().evalChart();
        window.resize(1400, 900);
        window.show();
        for (auto* dock : window.findChildren<QDockWidget*>()) {
            if (dock->widget() == graph) { dock->show(); dock->raise(); }
        }
        auto* chartView = qobject_cast<EvaluationChartView*>(graph->chartViewWidget());
        QVERIFY(chartView);
        QTRY_VERIFY(chartView->isVisible());
        QTRY_VERIFY(chartView->plotArea().width() > 0);
        const auto clickPoint = [&]() {
            const QPoint point = chartView->mapToPosition(QPointF(1, 100)).toPoint();
            QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point);
        };
        const QList<QPushButton*> buttons = graph->stepButtons()->buttons();
        auto& activity = window.composer().activity();
        // 同じグラフで対局開始→終局→再開→中断に相当する状態遷移を確かめる。
        for (int cycle = 0; cycle < 2; ++cycle) {
            ActivityLease lease = activity.begin(playing, nullptr);
            const QString currentPosition = boardPosition(p);
            QSignalSpy changed(p.record().navState(), &KifuNavigationState::changed);
            for (auto* button : buttons) {
                QVERIFY(!button->isEnabled());
                button->click();
            }
            clickPoint();
            QCOMPARE(changed.count(), 0);
            QCOMPARE(p.record().navState()->currentPly(), 5);
            QCOMPARE(boardPosition(p), currentPosition);
            QCOMPARE(graph->currentPly(), 5);
            QVERIFY(graph->findChild<QPushButton*>(QStringLiteral("evalDisplaySettings"))->isEnabled());
            QVERIFY(graph->findChild<QComboBox*>(QStringLiteral("evalRangeMode"))->isEnabled());

            lease.reset();
            for (auto* button : buttons) QVERIFY(button->isEnabled());
            clickPoint();
            QCOMPARE(p.record().navState()->currentPly(), 1);
            QCOMPARE(graph->currentPly(), 1);
            QCOMPARE(boardPosition(p), position(p.record().navState()->currentSfen()));
            QVERIFY(boardPosition(p) != currentPosition);
            graph->stepButtons()->firstButton()->click();
            QCOMPARE(p.record().navState()->currentPly(), 0);
            graph->stepButtons()->lastButton()->click();
            QCOMPARE(p.record().navState()->currentPly(), 5);
        }
    }

    /// 分岐ツリーのノードをクリックすると、その手順のその手へ移り、盤・棋譜欄・分岐候補欄が合う
    void branchTreeClickMovesToTheChosenLine()
    {
        MainWindow window;
        auto& p = window.composer();
        KifuBranchNode* branch2 = loadRecord(p);
        QVERIFY(branch2);

        emit p.record().branchTreeView()->nodeActivated(branch2->nodeId());

        QCOMPARE(p.record().navState()->currentNode(), branch2);
        QCOMPARE(p.record().navState()->currentLineIndex(), 1);
        QCOMPARE(boardPosition(p), position(branch2->sfen()));
        QCOMPARE(p.record().kifuRecord()->rowCount(), 4);   // 開始局面〜変化の終わり（3手目）
        QCOMPARE(p.record().kifuRecord()->currentHighlightRow(), 2);
        QCOMPARE(p.record().kifuBranch()->candidateCount(), 2);
        QVERIFY(p.record().kifuBranch()->hasBackToMainRow());
        QCOMPARE(p.record().kifuBranch()->currentHighlightRow(), 1);
    }

    /// 分岐候補欄の行を選ぶと、その手へ移る。末尾の「本譜へ戻る」は本譜の同じ手数へ移る
    void branchCandidateRowsSwitchLines()
    {
        MainWindow window;
        auto& p = window.composer();
        KifuBranchNode* branch2 = loadRecord(p);
        QVERIFY(branch2);
        p.record().kifuNavController()->goToPly(2);
        QCOMPARE(p.record().kifuBranch()->candidateCount(), 2);
        QVERIFY(!p.record().kifuBranch()->hasBackToMainRow());

        emit p.record().recordPane()->branchRowActivated(1);
        QCOMPARE(p.record().navState()->currentNode(), branch2);
        QVERIFY(p.record().kifuBranch()->hasBackToMainRow());

        emit p.record().recordPane()->branchRowActivated(2);
        QCOMPARE(p.record().navState()->currentNode(), TestTree::findByPlyOnMainLine(*p.record().branchTree(), 2));
        QVERIFY(p.record().navState()->isOnMainLine());
        QCOMPARE(boardPosition(p), position(p.record().navState()->currentSfen()));
    }

    /// 棋譜欄の行を選ぶと、表示中の手順のその手へ移る
    void recordRowSelectionMovesWithinTheShownLine()
    {
        MainWindow window;
        auto& p = window.composer();
        KifuBranchNode* branch2 = loadRecord(p);
        QVERIFY(branch2);
        p.record().kifuNavController()->goToNode(branch2->childAt(0));

        emit p.record().recordPane()->mainRowChanged(2);
        QCOMPARE(p.record().navState()->currentNode(), branch2);
        QCOMPARE(p.record().navState()->currentLineIndex(), 1);
        emit p.record().recordPane()->mainRowChanged(0);
        QCOMPARE(p.record().navState()->currentNode(), p.record().branchTree()->root());
        // 開始局面へ戻っても、選んでいた変化の手順のまま
        QCOMPARE(p.record().navState()->currentLineIndex(), 1);
    }

    /// 新しい対局の準備では、ライブ対局を捨てて新しい開始局面だけの棋譜にし、分岐の選択も忘れる
    void resetForNewGameDiscardsLiveSessionAndReturnsToRoot()
    {
        MainWindow window;
        auto& p = window.composer();
        QVERIFY(loadRecord(p));
        p.record().kifuNavController()->goToPlyOnLine(p.record().branchTree()->allLines().at(1).leaf->nodeId(), 3);
        QCOMPARE(p.record().navState()->currentLineIndex(), 1);
        p.record().liveGameSession()->startFromRoot();
        QVERIFY(p.record().liveGameSession()->isActive());

        KifuBranchNode* root = p.match().sessionReset()->prepareGameStart({GameStartPreparation::Mode::NewGame, kNoLanceSfen, -1});

        QCOMPARE(root, p.record().branchTree()->root());
        QCOMPARE(p.record().branchTree()->root()->sfen(), kNoLanceSfen);
        QCOMPARE(p.record().navState()->currentNode(), p.record().branchTree()->root());
        QCOMPARE(p.record().navState()->currentLineIndex(), 0);
        QCOMPARE(boardPosition(p), position(kNoLanceSfen));
        p.record().liveGameSession()->discard();
        p.record().document()->markSaved(QString());
    }
};

QTEST_MAIN(TestAppBranchNavigation)

#include "tst_app_branch_navigation.moc"
