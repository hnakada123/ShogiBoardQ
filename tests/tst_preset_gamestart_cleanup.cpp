/// 対局を始める前の棋譜の整理（SessionResetCoordinator::prepareGameStart）を、本体の部品で確かめる。
/// 新しい対局は開始局面だけの棋譜に、現在局面からの対局は選んだ手までの手順を残して始める。
#include <QtTest>
#include <QTemporaryDir>

#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationstate.h"
#include "kifurecordlistmodel.h"
#include "livegamesession.h"
#include "mainwindow.h"
#include "mainwindowcomposer.h"
#include "sessionresetcoordinator.h"
#include "sfenutils.h"
#include "test_replay.h"

class TestPresetGameStartCleanup : public QObject {
    Q_OBJECT
    QTemporaryDir m_config;

    /// 本譜 ▲７六歩 △３四歩 ▲２六歩 を作り、最終手を表示する
    static void buildRecord(MainWindowComposer& p)
    {
        const QStringList usi{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")};
        const auto moves = TestReplay::buildGameMoves(SfenUtils::hirateSfen(), usi);
        const auto sfens = TestReplay::buildSfenRecord(SfenUtils::hirateSfen(), usi, false);
        p.record().branchTree()->setRootSfen(SfenUtils::hirateSfen());
        p.record().liveGameSession()->startFromRoot();
        for (int i = 0; i < 3; ++i)
            p.record().liveGameSession()->appendRecord(RecordEntry::played(moves.at(i), usi.at(i), sfens.at(i + 1)));
        p.record().liveGameSession()->commit();
        p.record().navState()->setCurrentNode(p.record().branchTree()->mainLine().last());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    void freshGameClearsPreviousTree_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::newRow("hirate") << SfenUtils::hirateSfen();
        QTest::newRow("handicap") << QStringLiteral("lnsgkgsnl/7b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1");
    }

    void freshGameClearsPreviousTree()
    {
        QFETCH(QString, sfen);
        MainWindow window;
        auto& p = window.composer();
        buildRecord(p);
        KifuBranchNode* root = p.match().sessionReset()->prepareGameStart({GameStartPreparation::Mode::NewGame, sfen, -1});
        QCOMPARE(root, p.record().branchTree()->root());
        QCOMPARE(p.record().branchTree()->nodeCount(), 1);
        QCOMPARE(root->sfen(), sfen);
        QCOMPARE(p.record().kifuRecord()->rowCount(), 1);
        QCOMPARE(p.record().navState()->currentNode(), root);
        QVERIFY(p.record().liveGameSession()->isActive());
        p.record().liveGameSession()->discard();
    }

    void currentPositionPreservesSelectedPath()
    {
        MainWindow window;
        auto& p = window.composer();
        buildRecord(p);
        KifuBranchNode* selected = p.record().branchTree()->mainLine().at(2);
        KifuBranchNode* start = p.match().sessionReset()->prepareGameStart({GameStartPreparation::Mode::CurrentPosition,
                                                                  SfenUtils::hirateSfen(), selected->nodeId()});
        QCOMPARE(start, selected);
        QCOMPARE(p.record().branchTree()->nodeCount(), 4);
        // 対局中の棋譜欄は開始した手まで（その先の以前の手順は出さない）
        QCOMPARE(p.record().kifuRecord()->rowCount(), 3);
        QCOMPARE(p.record().navState()->currentNode(), selected);
        QCOMPARE(p.record().kifuRecord()->currentHighlightRow(), 2);
        QVERIFY(p.record().liveGameSession()->isActive());
        p.record().liveGameSession()->discard();
    }

    void invalidNodeDoesNotFallBackToMatchingPosition()
    {
        MainWindow window;
        auto& p = window.composer();
        buildRecord(p);
        const int original = p.record().branchTree()->nodeCount();
        KifuBranchNode* selected = p.record().navState()->currentNode();
        QVERIFY(!p.match().sessionReset()->prepareGameStart({GameStartPreparation::Mode::CurrentPosition,
                                                   SfenUtils::hirateSfen(), 123456}));
        QCOMPARE(p.record().branchTree()->nodeCount(), original);
        QCOMPARE(p.record().navState()->currentNode(), selected);
        QVERIFY(!p.record().liveGameSession()->isActive());
    }

    void interruptContinuesFromParent()
    {
        MainWindow window;
        auto& p = window.composer();
        buildRecord(p);
        KifuBranchNode* parent = p.record().navState()->currentNode();
        p.record().liveGameSession()->startFromNode(parent);
        p.record().liveGameSession()->appendRecord(RecordEntry::ending(TerminalType::Interrupt, Turn::White));
        KifuBranchNode* terminal = p.record().liveGameSession()->liveNode();
        const int terminalId = terminal->nodeId();
        p.record().liveGameSession()->commit();
        QCOMPARE(p.record().navState()->currentNode(), terminal);
        QCOMPARE(p.match().sessionReset()->prepareGameStart({GameStartPreparation::Mode::CurrentPosition,
                                                   SfenUtils::hirateSfen(), terminalId}), parent);
        QVERIFY(!p.record().branchTree()->nodeAt(terminalId));
        QCOMPARE(p.record().navState()->currentNode(), parent);
        QCOMPARE(p.record().kifuRecord()->rowCount(), 4);
        p.record().liveGameSession()->discard();
    }
};
QTEST_MAIN(TestPresetGameStartCleanup)
#include "tst_preset_gamestart_cleanup.moc"
