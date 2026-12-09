#include <QtTest>
#include <QSettings>
#include <QTemporaryDir>

#include "appsettings.h"
#include "boardcoordinates.h"
#include "boardinputroute.h"
#include "boardinteractioncontroller.h"
#include "settingscommon.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "gameboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

class TestLegalMoveHighlights : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

    /// 盤で指した手の行き先（受け付けるか・局面編集中かをテストが決める。右クリックの巡回は覚えるだけ）
    struct TestRoute : BoardInputRoute {
        bool accepting = true;
        bool editing = false;
        QList<QPoint> cycled;
        bool acceptsInput() const override { return accepting; }
        bool isEditing() const override { return editing; }
        void submit(const BoardLocation&, const BoardLocation&) override {}
        void cycle(BoardSquare square) override { cycled.append(QPoint(square.file, square.rank)); }
    };

    struct BoardUi {
        TestRoute route;
        GameBoard gc;
        ShogiView view;
        std::unique_ptr<BoardInteractionController> controller;

        explicit BoardUi(QString sfen, bool flipped = false)
        {
            gc.newGame(sfen);
            view.setBoard(gc.board());
            view.setFlipMode(flipped);
            view.setFixedSize(view.sizeHint());
            controller = std::make_unique<BoardInteractionController>(&view, gc.board());
            controller->setLegalMovesVisible(true);
            controller->setInputRoute(&route);
            QObject::connect(&view, &ShogiView::clicked, controller.get(), &BoardInteractionController::onLeftClick);
            QObject::connect(&view, &ShogiView::rightClicked, controller.get(), &BoardInteractionController::onRightClick);
            view.show();
        }

        ~BoardUi() { controller->clearAllHighlights(); }

        QList<QPoint> destinations() const
        {
            QList<QPoint> result;
            for (const BoardLocation& loc : view.highlighting()->highlights(BoardHighlightLayer::LegalDestinations)) {
                result.append(BoardCoordinates::squareFromLocation(loc));
            }
            return result;
        }

        void click(const QPoint& square, Qt::MouseButton button = Qt::LeftButton)
        {
            const BoardLocation target = BoardCoordinates::locationFromSquare(square);
            // 実際の盤・駒台のヒットテストを通してクリックする（反転にも対応）。
            for (int y = 0; y < view.height(); y += 4) {
                for (int x = 0; x < view.width(); x += 4) {
                    if (view.locationAt(QPoint(x, y)) == target) {
                        QTest::mouseClick(&view, button, Qt::NoModifier, QPoint(x, y));
                        return;
                    }
                }
            }
            QFAIL("Clicked square was not found");
        }
    };

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    void boardMoves_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<QPoint>("from");
        QTest::addColumn<QList<QPoint>>("expected");
        QTest::addColumn<bool>("flipped");
        for (bool flipped : {false, true}) {
            const QByteArray suffix = flipped ? "-flipped" : "";
            QTest::newRow(("black-pawn" + suffix).constData())
                << SfenUtils::hirateSfen() << QPoint(7, 7) << QList<QPoint>{QPoint(7, 6)} << flipped;
            QTest::newRow(("white-pawn" + suffix).constData())
                << SfenUtils::hirateSfen().replace(" b ", " w ") << QPoint(3, 3)
                << QList<QPoint>{QPoint(3, 4)} << flipped;
            QTest::newRow(("blocked-bishop" + suffix).constData())
                << SfenUtils::hirateSfen() << QPoint(8, 8) << QList<QPoint>{} << flipped;
            QTest::newRow(("enemy-piece" + suffix).constData())
                << SfenUtils::hirateSfen() << QPoint(3, 3) << QList<QPoint>{} << flipped;
            QTest::newRow(("empty-square" + suffix).constData())
                << SfenUtils::hirateSfen() << QPoint(5, 5) << QList<QPoint>{} << flipped;
            QTest::newRow(("empty-hand" + suffix).constData())
                << SfenUtils::hirateSfen() << QPoint(10, 1) << QList<QPoint>{} << flipped;
            QTest::newRow(("forced-promotion" + suffix).constData())
                << QStringLiteral("k8/4P4/9/9/9/9/9/9/4K4 b - 1") << QPoint(5, 2)
                << QList<QPoint>{QPoint(5, 1)} << flipped;
            // 飛車で玉にピンされた銀は、飛車の筋を離れられない。
            QTest::newRow(("pinned-silver" + suffix).constData())
                << QStringLiteral("k3r4/9/9/9/9/9/9/4S4/4K4 b - 1") << QPoint(5, 8)
                << QList<QPoint>{QPoint(5, 7)} << flipped;
            QTest::newRow(("in-check" + suffix).constData())
                << QStringLiteral("k3r4/9/9/9/9/9/6P2/9/4K4 b - 1") << QPoint(3, 7)
                << QList<QPoint>{} << flipped;
            QTest::newRow(("king-escapes-check" + suffix).constData())
                << QStringLiteral("k3r4/9/9/9/9/9/9/9/4K4 b - 1") << QPoint(5, 9)
                << QList<QPoint>{QPoint(4, 8), QPoint(6, 8), QPoint(4, 9), QPoint(6, 9)} << flipped;
            // 前方の敵駒は取れるが、その奥や味方の駒があるマスへは進めない。
            QTest::newRow(("rook-capture" + suffix).constData())
                << QStringLiteral("k8/9/4p4/9/3PRP3/4P4/9/9/4K4 b - 1") << QPoint(5, 5)
                << QList<QPoint>{QPoint(5, 3), QPoint(5, 4)} << flipped;
        }
    }

    void boardMoves()
    {
        QFETCH(QString, sfen);
        QFETCH(QPoint, from);
        QFETCH(QList<QPoint>, expected);
        QFETCH(bool, flipped);
        BoardUi ui(sfen, flipped);
        const Position before = ui.gc.board()->position();
        ui.click(from);
        QCOMPARE(ui.destinations(), expected);
        QCOMPARE(ui.gc.board()->position(), before);
    }

    void drops_data()
    {
        QTest::addColumn<bool>("white");
        QTest::addColumn<bool>("flipped");
        QTest::newRow("black") << false << false;
        QTest::newRow("black-flipped") << false << true;
        QTest::newRow("white") << true << false;
        QTest::newRow("white-flipped") << true << true;
    }

    void drops()
    {
        QFETCH(bool, white);
        QFETCH(bool, flipped);
        BoardUi ui(white ? QStringLiteral("4k4/9/4p4/9/9/9/9/9/4K4 w pn 1")
                         : QStringLiteral("4k4/9/9/9/9/9/4P4/9/4K4 b PN 1"), flipped);
        ui.click(QPoint(white ? 11 : 10, white ? 9 : 1));
        auto targets = ui.destinations();
        QVERIFY(targets.contains(QPoint(4, 5)));
        for (int rank = 1; rank <= 9; ++rank) QVERIFY(!targets.contains(QPoint(5, rank))); // 二歩
        for (int file = 1; file <= 9; ++file) QVERIFY(!targets.contains(QPoint(file, white ? 9 : 1)));
        ui.click(QPoint(5, 5), Qt::RightButton);
        ui.click(QPoint(white ? 11 : 10, white ? 7 : 3));
        targets = ui.destinations();
        QVERIFY(targets.contains(QPoint(4, white ? 7 : 3)));
        for (int file = 1; file <= 9; ++file) {
            QVERIFY(!targets.contains(QPoint(file, white ? 9 : 1)));
            QVERIFY(!targets.contains(QPoint(file, white ? 8 : 2)));
        }
    }

    void pawnDropMate()
    {
        // 5二歩打ちは金の支えがあり、後手玉の退路も塞がれている。
        BoardUi ui(QStringLiteral("3lkl3/3p1p3/4G4/9/9/9/9/9/4K4 b P 1"));
        ui.click(QPoint(10, 1));
        QVERIFY(ui.destinations().contains(QPoint(4, 4)));
        QVERIFY(!ui.destinations().contains(QPoint(5, 2)));
    }

    void toggleAndCancel()
    {
        BoardUi ui(SfenUtils::hirateSfen());
        ui.controller->showMoveHighlights(BoardLocation::board(3, 3), BoardLocation::board(3, 4));
        ui.click(QPoint(7, 7));
        QCOMPARE(ui.destinations().size(), 1);
        ui.controller->setLegalMovesVisible(false);
        QVERIFY(ui.destinations().isEmpty());
        QVERIFY(!AppSettings::legalMovesVisible());
        ui.controller->setLegalMovesVisible(true);
        QCOMPARE(ui.destinations().size(), 1);
        QVERIFY(AppSettings::legalMovesVisible());
        ui.click(QPoint(7, 7));
        QVERIFY(ui.destinations().isEmpty());
        // 直前手のハイライトは残す
        QVERIFY(ui.view.highlighting()->highlights(BoardHighlightLayer::Selection).isEmpty());
        QCOMPARE(ui.view.highlighting()->highlights(BoardHighlightLayer::LastMoveFrom),
                 QList<BoardLocation>{BoardLocation::board(3, 3)});
        QCOMPARE(ui.view.highlighting()->highlights(BoardHighlightLayer::LastMoveTo),
                 QList<BoardLocation>{BoardLocation::board(3, 4)});
        ui.click(QPoint(7, 7));
        ui.click(QPoint(5, 5), Qt::RightButton);
        QVERIFY(ui.destinations().isEmpty());
    }

    void invalidation_data()
    {
        QTest::addColumn<QString>("operation");
        for (const char* op : {"applied", "rejected", "clear", "reset", "turn", "disable", "edit"})
            QTest::newRow(op) << QString::fromLatin1(op);
    }

    void invalidation()
    {
        QFETCH(QString, operation);
        BoardUi ui(SfenUtils::hirateSfen());
        ui.click(QPoint(7, 7));
        QCOMPARE(ui.destinations().size(), 1);
        if (operation == "applied" || operation == "rejected")
            ui.controller->onMoveApplied(BoardLocation::board(7, 7), BoardLocation::board(7, 6), operation == "applied");
        else if (operation == "clear") ui.controller->clearAllHighlights();
        else if (operation == "reset") ui.gc.board()->setSfen(SfenUtils::hirateSfen());
        else if (operation == "turn") ui.gc.board()->setCurrentPlayer(Turn::White);
        else if (operation == "disable") ui.controller->setInputRoute(nullptr);
        else if (operation == "edit") {
            TestRoute editRoute;
            editRoute.editing = true;
            ui.controller->setInputRoute(&editRoute);
            QVERIFY(ui.destinations().isEmpty());
            ui.controller->setInputRoute(&ui.route);
        }
        QVERIFY(ui.destinations().isEmpty());
    }

    /// 局面編集中の右クリックは盤を直接変えずに行き先へ渡す（局面編集の盤を変えるのは行き先の持ち主。
    /// 監査 2026-11-01 M14）。編集中でなければ渡さず、駒をつまんでいる間の右クリックはつまむのをやめるだけ
    void rightClickCycleGoesToRoute()
    {
        BoardUi ui(SfenUtils::hirateSfen());
        const QString before = ui.gc.board()->position().toSfen();
        ui.click(QPoint(7, 7), Qt::RightButton);
        QVERIFY(ui.route.cycled.isEmpty());

        ui.route.editing = true;
        ui.click(QPoint(7, 7), Qt::RightButton);
        QCOMPARE(ui.route.cycled, QList<QPoint>{QPoint(7, 7)});
        QCOMPARE(ui.gc.board()->position().toSfen(), before);

        ui.click(QPoint(7, 7));
        ui.click(QPoint(5, 5), Qt::RightButton);
        QCOMPARE(ui.route.cycled.size(), 1);
        QVERIFY(ui.view.highlighting()->highlights(BoardHighlightLayer::Selection).isEmpty());
    }

    void inputRestrictions()
    {
        BoardUi ui(SfenUtils::hirateSfen());
        // 局面編集では合法な移動先を出さない
        ui.route.editing = true;
        ui.click(QPoint(7, 7));
        QVERIFY(ui.destinations().isEmpty());
        ui.click(QPoint(7, 7));
        // 行き先が受け付けない（人間の手番でない）ときはつまめない
        ui.route.editing = false;
        ui.route.accepting = false;
        ui.click(QPoint(7, 7));
        QVERIFY(ui.destinations().isEmpty());
        QVERIFY(ui.view.highlighting()->highlights(BoardHighlightLayer::Selection).isEmpty());
    }
};

QTEST_MAIN(TestLegalMoveHighlights)
#include "tst_legal_move_highlights.moc"
