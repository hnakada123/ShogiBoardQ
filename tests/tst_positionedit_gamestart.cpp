/// 局面編集後の開始要求を、本体の盤・棋譜・開始処理で検証する。
#include <QtTest>
#include <QTemporaryDir>
#include "mainwindow.h"
#include "mainwindowcomposer.h"
#include "localgameuicontroller.h"
#include "gamestartoptionsbuilder.h"
#include "kifudocument.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "matchcoordinator.h"
#include "gameboard.h"
#include "shogiboard.h"
#include "sfenutils.h"

class TestPositionEditGameStart : public QObject {
    Q_OBJECT
    QTemporaryDir m_config;
private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }
    void selectedStartIsRespected_data()
    {
        QTest::addColumn<int>("preset");
        QTest::newRow("edited-current-position") << 0;
        QTest::newRow("explicit-hirate") << 1;
    }
    void selectedStartIsRespected()
    {
        QFETCH(int, preset);
        MainWindow window;
        auto& p = window.composer();
        const QString edited = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 w - 37");
        p.record().branchTree()->setRootSfen(edited);
        p.record().navState()->goToRoot();
        GameStartRequest request;
        // 0 は現在の局面、1 は平手
        request.dialogData.startingHandicap = preset == 0 ? nullptr : &Handicaps::kAll[0];
        request.recordLine = p.record().navState()->currentRecordLine();
        request.startNodeId = p.record().branchTree()->root()->nodeId();
        QString error;
        const std::optional<GameStartPlan> plan = GameStartOptionsBuilder::plan(request, &error);
        QVERIFY2(plan.has_value(), qPrintable(error));
        QVERIFY(p.match().localGameUi()->startGame(*plan, /*beginSeries=*/false));
        const QString expected = preset == 0 ? edited : SfenUtils::hirateSfen();
        QCOMPARE(p.record().branchTree()->root()->sfen(), expected);
        QCOMPARE(p.match().coordinator()->record().startSfen, expected);
        QCOMPARE(p.board().gameBoard()->board()->currentPlayer(), preset == 0 ? Turn::White : Turn::Black);
        // 終局の知らせ（ダイアログ）を出さずに対局を終える
        p.match().coordinator()->handleBreakOff();
        QVERIFY(p.match().coordinator()->isGameOver());
        p.record().kifuNavController()->goToFirst();
        QCOMPARE(p.record().navState()->currentNode(), p.record().branchTree()->root());
        QCOMPARE(p.record().navState()->currentSfen(), expected);
        p.record().document()->markSaved(QString());
    }
};
QTEST_MAIN(TestPositionEditGameStart)
#include "tst_positionedit_gamestart.moc"
