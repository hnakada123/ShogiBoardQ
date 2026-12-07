#include <QtTest>
#include <memory>

#include "timecontrol_test_helper.h"
#include <QTemporaryDir>
#include <QFontDatabase>
#include <QFrame>
#include <QLabel>
#include <QPushButton>

#include "elidelabel.h"
#include "applicationfonts.h"
#include "boardappearance.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiclock.h"
#include "gameboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "timedisplaypresenter.h"
#include "test_replay.h"
#include "usimove.h"

Q_DECLARE_METATYPE(ShogiView::Urgency)

/// 盤の手番が対局者カードの手番の印の唯一の出どころであることと、時計の警告・配色の反映を確かめる
/// 棋譜に書く累計の考慮時間（"HH:MM:SS"）
static QString recordTotal(const ShogiClock& clock, Turn side)
{
    return clock.recordTime(side).toText().section(QLatin1Char('/'), 1);
}

class TestBoardTurnDisplay : public QObject
{
    Q_OBJECT

    QTemporaryDir m_config;

    static void verifyTurn(ShogiView& view, GameBoard& gc, bool blackTurn)
    {
        QCOMPARE(gc.board()->currentPlayer(), blackTurn ? Turn::Black
                                              : Turn::White);
        QCOMPARE(view.board()->currentPlayer(), blackTurn ? Turn::Black : Turn::White);
        QCOMPARE(view.chrome()->activeSide(), blackTurn ? Turn::Black : Turn::White);

        const auto* blackLabel = view.findChild<QLabel*>(QStringLiteral("turnLabelBlack"));
        const auto* whiteLabel = view.findChild<QLabel*>(QStringLiteral("turnLabelWhite"));
        QVERIFY(blackLabel);
        QVERIFY(whiteLabel);
        QCOMPARE(!blackLabel->isHidden(), blackTurn);
        QCOMPARE(!whiteLabel->isHidden(), !blackTurn);

        auto* activeCard = view.findChild<QFrame*>(blackTurn ? QStringLiteral("blackPlayerCard")
                                                            : QStringLiteral("whitePlayerCard"));
        auto* inactiveCard = view.findChild<QFrame*>(blackTurn ? QStringLiteral("whitePlayerCard")
                                                              : QStringLiteral("blackPlayerCard"));
        QVERIFY(activeCard);
        QVERIFY(inactiveCard);
        QCOMPARE(activeCard->palette().color(QPalette::Window), view.boardColors().cardBackground);
        QCOMPARE(inactiveCard->palette().color(QPalette::Window), view.boardColors().cardBackground);
        // 終局後のナビゲーションでも手番バッジとカード全周の枠線が一緒に移る。
        for (auto* card : {activeCard, inactiveCard}) {
            const QImage image = card->grab().toImage();
            const QColor borderColor = card == activeCard ? view.boardColors().activeCardBorder : view.boardColors().cardBorder;
            for (const QPoint& edge : {QPoint(0, image.height() / 2),
                                       QPoint(image.width() - 1, image.height() / 2),
                                       QPoint(image.width() / 2, 0),
                                       QPoint(image.width() / 2, image.height() - 1)}) {
                QCOMPARE(image.pixelColor(edge), borderColor);
            }
        }
        const auto* activeTurn = blackTurn ? blackLabel : whiteLabel;
        QCOMPARE(activeTurn->palette().color(QPalette::Window), view.boardColors().turnBackground);
        QCOMPARE(view.chrome()->card(Turn::Black)->nameLabel()->palette().color(QPalette::WindowText),
                 view.chrome()->card(Turn::White)->nameLabel()->palette().color(QPalette::WindowText));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    void unlimitedClockLabelsMatchRecord()
    {
        ShogiView view;
        ShogiClock clock;
        TimeDisplayPresenter presenter(&view, &clock);
        clock.setTimeControl(TestTime::rules(0, 0, 0, 0, 0, 0));
        clock.setConsiderationTimeMs(Turn::Black, 1750);
        presenter.showTimes(0, 0, Turn::Black);
        // 無制限対局は累積消費時間なので、残り時間と区別できるよう「消費」を付ける。
        QCOMPARE(view.chrome()->card(Turn::Black)->clockLabel()->text(), QStringLiteral("消費 00:00:01"));
        QCOMPARE(view.chrome()->card(Turn::White)->clockLabel()->text(), QStringLiteral("消費 00:00:00"));
        QCOMPARE(view.chrome()->urgency(), ShogiView::Urgency::Normal);
        clock.commitMove(Turn::Black);
        clock.setCurrentPlayer(Turn::White);
        clock.setMeasuredConsiderationTime(Turn::White, 2999);
        clock.commitMove(Turn::White);
        presenter.showTimes(0, 0, Turn::White);
        QCOMPARE(view.chrome()->card(Turn::Black)->clockLabel()->text(),
                 QStringLiteral("消費 ") + recordTotal(clock, Turn::Black));
        QCOMPARE(view.chrome()->card(Turn::White)->clockLabel()->text(),
                 QStringLiteral("消費 ") + recordTotal(clock, Turn::White));

        clock.setTimeControl(TestTime::rules(10, 10, 0, 0, 0, 0));
        presenter.showTimes(9501, 10000, Turn::Black);
        QCOMPARE(view.chrome()->card(Turn::Black)->clockLabel()->text(), QStringLiteral("00:00:10"));
        QCOMPARE(view.chrome()->card(Turn::White)->clockLabel()->text(), QStringLiteral("00:00:10"));
    }

    void clockUrgencyFollowsRemainingTime_data()
    {
        using Urgency = ShogiView::Urgency;
        QTest::addColumn<int>("mainSec");
        QTest::addColumn<int>("byoyomiSec");
        QTest::addColumn<int>("incrementSec");
        QTest::addColumn<bool>("enterByoyomi");
        QTest::addColumn<qint64>("remainingMs");
        QTest::addColumn<Urgency>("expected");
        // 秒読みが無い対局は、残り10秒以下と5秒以下の2段階で警告する。
        QTest::newRow("main-11s") << 60 << 0 << 0 << false << 11000LL << Urgency::Normal;
        QTest::newRow("main-10s") << 60 << 0 << 0 << false << 10000LL << Urgency::Warn10;
        QTest::newRow("main-5s") << 60 << 0 << 0 << false << 5000LL << Urgency::Warn5;
        QTest::newRow("increment-10s") << 0 << 0 << 10 << false << 10000LL << Urgency::Warn10;
        QTest::newRow("increment-5s") << 0 << 0 << 10 << false << 5000LL << Urgency::Warn5;
        // 秒読みの前は持ち時間の残り10秒以下で予告し、秒読みに入ったら最も強い警告にする。
        QTest::newRow("before-byoyomi-11s") << 60 << 30 << 0 << false << 11000LL << Urgency::Normal;
        QTest::newRow("before-byoyomi-10s") << 60 << 30 << 0 << false << 10000LL << Urgency::Warn10;
        QTest::newRow("before-byoyomi-4s") << 60 << 30 << 0 << false << 4000LL << Urgency::Warn10;
        QTest::newRow("in-byoyomi") << 0 << 30 << 0 << true << 30000LL << Urgency::Warn5;
        QTest::newRow("byoyomi-only-start") << 0 << 30 << 0 << false << 0LL << Urgency::Warn5;
    }

    void clockUrgencyFollowsRemainingTime()
    {
        QFETCH(int, mainSec);
        QFETCH(int, byoyomiSec);
        QFETCH(int, incrementSec);
        QFETCH(bool, enterByoyomi);
        QFETCH(qint64, remainingMs);
        QFETCH(ShogiView::Urgency, expected);
        ShogiView view;
        ShogiClock clock;
        TimeDisplayPresenter presenter(&view, &clock);
        // 後手には持ち時間を残し、後手の手番では手番でない先手の時計で警告しないことを確かめる
        clock.setTimeControl(TestTime::rules(mainSec, 60, byoyomiSec, byoyomiSec, incrementSec, incrementSec));
        if (enterByoyomi) clock.commitMove(Turn::Black);
        presenter.showTimes(remainingMs, 60000, Turn::Black);
        QCOMPARE(view.chrome()->urgency(), expected);
        // 相手の手番の時計は警告しない。時間無制限の対局も警告しない。
        presenter.showTimes(remainingMs, 60000, Turn::White);
        QCOMPARE(view.chrome()->urgency(), ShogiView::Urgency::Normal);
        clock.setTimeControl(TestTime::rules(0, 0, 0, 0, 0, 0));
        presenter.showTimes(0, 0, Turn::Black);
        QCOMPARE(view.chrome()->urgency(), ShogiView::Urgency::Normal);
    }

    void navigationAfterGameEnd_data()
    {
        QTest::addColumn<bool>("whiteStart");
        QTest::addColumn<bool>("flipped");
        QTest::newRow("black-start") << false << false;
        QTest::newRow("black-start-flipped") << false << true;
        QTest::newRow("white-start") << true << false;
        QTest::newRow("white-start-flipped") << true << true;
    }

    void navigationAfterGameEnd()
    {
        QFETCH(bool, whiteStart);
        QFETCH(bool, flipped);
        QString initialSfen = SfenUtils::hirateSfen();
        if (whiteStart) initialSfen.replace(QStringLiteral(" b "), QStringLiteral(" w "));
        const QStringList moves = whiteStart
            ? QStringList{QStringLiteral("3c3d"), QStringLiteral("7g7f"), QStringLiteral("8c8d")}
            : QStringList{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")};
        const QStringList sfens = TestReplay::buildSfenRecord(initialSfen, moves, false);
        QCOMPARE(sfens.size(), 4);

        GameBoard gc;
        gc.newGame(initialSfen);
        ShogiView view;
        view.setBoard(gc.board());
        view.setFlipMode(flipped);
        view.show();

        // ライブ対局の終局局面から、棋譜をたどる閲覧へ
        gc.board()->setSfen(sfens.last());
        view.setBoard(gc.board());

        // 先頭・末尾へのジャンプ、一手ずつの前後移動、同じ局面の再選択。
        // 手番の印は盤の局面の手番に従う。
        for (const int ply : {0, 1, 2, 3, 3, 2, 1, 0, 3, 0}) {
            gc.board()->setSfen(sfens.at(ply));
            view.setBoard(gc.board());
            verifyTurn(view, gc, (ply % 2 == 0) != whiteStart);
        }
    }

    void customColors_followTurnsAndWarnings()
    {
        GameBoard gc;
        QString initialSfen = SfenUtils::hirateSfen();
        gc.newGame(initialSfen);
        ShogiView view;
        view.setBoard(gc.board());
        view.resize(view.sizeHint());
        view.chrome()->card(Turn::Black)->setName(QStringLiteral("先手"));
        view.chrome()->card(Turn::White)->setName(QStringLiteral("後手"));
        view.show();
        BoardColors custom;
        custom.cardBackground = QColor("#dde6f0");
        custom.cardBorder = QColor("#647589");
        custom.activeCardBorder = QColor("#235da1");
        custom.turnBackground = QColor("#315e97");
        custom.turnBorder = QColor("#112f58");
        custom.turnText = QColor("#fff4ba");
        custom.nameBackground = QColor("#fae8ce");
        custom.nameBorder = QColor("#af7e48");
        custom.nameText = QColor("#593f2b");
        custom.clockBackground = QColor("#e4efd3");
        custom.clockBorder = QColor("#788f54");
        custom.clockText = QColor("#345b3d");
        custom.clockWarningText = QColor("#996722");
        custom.clockCriticalText = QColor("#aa2961");
        BoardAppearance::instance().setColors(custom);
        for (bool black : {true, false}) {
            gc.board()->setCurrentPlayer(black ? Turn::Black : Turn::White);
            verifyTurn(view, gc, black);
            const auto* badge = view.findChild<QLabel*>(black ? "turnLabelBlack" : "turnLabelWhite");
            QCOMPARE(badge->palette().color(QPalette::WindowText), custom.turnText);
            for (auto* label : {view.chrome()->card(Turn::Black)->nameLabel(), view.chrome()->card(Turn::White)->nameLabel()}) {
                QCOMPARE(label->palette().color(QPalette::WindowText), custom.nameText);
                const QImage image = label->grab().toImage();
                QCOMPARE(image.pixelColor(0, image.height() / 2), custom.nameBorder);
                QCOMPARE(image.pixelColor(image.width() - 3, 2), custom.nameBackground);
            }
            auto* activeClock = black ? view.chrome()->card(Turn::Black)->clockLabel() : view.chrome()->card(Turn::White)->clockLabel();
            auto* inactiveClock = black ? view.chrome()->card(Turn::White)->clockLabel() : view.chrome()->card(Turn::Black)->clockLabel();
            QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockText);
            const QImage clockImage = activeClock->grab().toImage();
            QCOMPARE(clockImage.pixelColor(0, clockImage.height() / 2), custom.clockBorder);
            QCOMPARE(clockImage.pixelColor(clockImage.width() - 3, 2), custom.clockBackground);
            view.chrome()->setUrgency(ShogiView::Urgency::Warn10);
            QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockWarningText);
            view.chrome()->setUrgency(ShogiView::Urgency::Warn5);
            QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockCriticalText);
            custom.clockCriticalText = QColor("#bc2049");
            BoardAppearance::instance().setColors(custom);
            QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockCriticalText);
            QCOMPARE(inactiveClock->palette().color(QPalette::WindowText), custom.clockText);
        }
        // 半透明の名前背景には、カードの色が一度だけ合成される。
        custom.nameBackground = QColor(255, 255, 255, 128);
        BoardAppearance::instance().setColors(custom);
        const auto* name = view.chrome()->card(Turn::Black)->nameLabel();
        const QColor blended = view.grab().toImage().pixelColor(name->mapTo(&view, QPoint(name->width() - 3, 2)));
        QVERIFY(qAbs(blended.red() - (255 + custom.cardBackground.red()) / 2) <= 1);
        QVERIFY(qAbs(blended.green() - (255 + custom.cardBackground.green()) / 2) <= 1);
        QVERIFY(qAbs(blended.blue() - (255 + custom.cardBackground.blue()) / 2) <= 1);
    }

    /// 書体の設定で書体を変えたら（ApplicationFonts::applyFamily）、対局者カードと盤の位置を、
    /// 新しい書体で作った盤と同じに置き直す（カードの高さは名前と時計の書体の行の高さで決まる）
    void fontChangeRelayoutsPlayerCards()
    {
        struct RestoreFont {
            QFont font = QApplication::font();
            ~RestoreFont()
            {
                ApplicationFonts::applyFamily(QString());
                QApplication::setFont(font);
            }
        } restore;
        // 起動時と同じく、盤を作る前に標準の書体を決める
        ApplicationFonts::initialize();
        GameBoard gc;
        gc.newGame(SfenUtils::hirateSfen());
        ShogiView view;
        view.setBoard(gc.board());
        view.resize(view.sizeHint());
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        // 大きさは盤のマスから決まるので、名前と同じ大きさで行の高さが違う書体を探す
        QFont current = view.chrome()->card(Turn::Black)->nameLabel()->font();
        QString other;
        const QStringList families = QFontDatabase::families();
        for (const QString& family : families) {
            QFont candidate = current;
            candidate.setFamilies({family});
            if (QFontMetrics(candidate).height() == QFontMetrics(current).height()) continue;
            other = family;
            break;
        }
        if (other.isEmpty()) QSKIP("No installed font family with a different line height");

        ApplicationFonts::applyFamily(other);
        ShogiView fresh;
        fresh.setBoard(gc.board());
        fresh.resize(view.size());
        fresh.show();
        QVERIFY(QTest::qWaitForWindowExposed(&fresh));
        QCOMPARE(view.chrome()->cardHeight(), fresh.chrome()->cardHeight());
        for (const Turn side : {Turn::Black, Turn::White}) {
            QCOMPARE(view.chrome()->card(side)->geometry(), fresh.chrome()->card(side)->geometry());
            QCOMPARE(view.chrome()->card(side)->nameLabel()->geometry(), fresh.chrome()->card(side)->nameLabel()->geometry());
        }
        QCOMPARE(view.sizeHint(), fresh.sizeHint());
    }

    /// 時計の文字の大きさは枠に収まる最大の大きさ（PlayerCard の fitLabelFont と同じ求め方。余白は 2px）
    static double fittedClockSize(QFont font, const QString& text, const QSize& area)
    {
        const QSize inner = area - QSize(4, 4);
        double lo = 1.0;
        double hi = 200.0;
        for (int i = 0; i < 18; ++i) {
            const double mid = (lo + hi) * 0.5;
            font.setPointSizeF(mid);
            const QFontMetrics fm(font);
            if (fm.horizontalAdvance(text) <= inner.width() && fm.height() <= inner.height()) lo = mid;
            else hi = mid;
        }
        return lo;
    }

    /// 時計の書体が盤の置き直しと別に変わっても、時計の文字を新しい書体で枠に合わせ直す。書体の設定で
    /// アプリの書体を変えると、スタイルシートの付いた時計のラベルは、盤が置き直した後で新しい書体を
    /// 受け取ることがあり、前の書体で合わせた大きさのまま、枠からはみ出したり小さく残ったりしていた
    void clockRefitsWhenItsFontChanges()
    {
        ShogiBoard board;
        board.setSfen(SfenUtils::hirateSfen());
        ShogiView view;
        view.setBoard(&board);
        view.resize(view.sizeHint());
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QLabel* clock = view.chrome()->card(Turn::Black)->clockLabel();
        const QSize area = clock->size();
        const QString text = clock->text();
        const double before = clock->font().pointSizeF();
        QVERIFY(qAbs(before - fittedClockSize(clock->font(), text, area)) < 0.01);
        // 枠に合わせた大きさが1割以上違う書体を探す
        QFont changed = clock->font();
        const QStringList families = QFontDatabase::families();
        double expected = 0;
        for (const QString& family : families) {
            QFont candidate = clock->font();
            candidate.setFamilies({family});
            const double fitted = fittedClockSize(candidate, text, area);
            if (qAbs(fitted - before) < before * 0.1) continue;
            changed = candidate;
            expected = fitted;
            break;
        }
        if (expected == 0) QSKIP("No installed font family that fits the clock at a different size");

        clock->setFont(changed);
        QCOMPARE(clock->size(), area);
        QCOMPARE(clock->font().family(), changed.family());
        QVERIFY2(qAbs(clock->font().pointSizeF() - expected) < 0.01,
                 qPrintable(QStringLiteral("%1: %2 (fitted %3, before %4)")
                                .arg(changed.family())
                                .arg(clock->font().pointSizeF())
                                .arg(expected)
                                .arg(before)));
    }

    // 対局者の名前・時計・枠のスタイルシートは色の組ごとに覚えて使い回す。手番・緊急度・
    // 配色・色の上書きのどれが変わっても新しい色になり、変わらなければスタイルを付け直さない。
    void playerStylesFollowEveryInput()
    {
        ShogiBoard board;
        board.setSfen(SfenUtils::hirateSfen());
        ShogiView view;
        view.setBoard(&board);
        view.chrome()->card(Turn::Black)->setClockText(QStringLiteral("00:00:05"));
        view.chrome()->card(Turn::White)->setClockText(QStringLiteral("00:00:05"));
        BoardColors custom;
        custom.clockText = QColor("#102030");
        custom.clockCriticalText = QColor("#c01020");
        custom.activeCardBorder = QColor("#205080");
        BoardAppearance::instance().setColors(custom);

        auto card = [&view](bool black) {
            return view.findChild<QFrame*>(black ? QStringLiteral("blackPlayerCard") : QStringLiteral("whitePlayerCard"));
        };
        auto cardBorder = [&card](bool black) {
            const QImage image = card(black)->grab().toImage();
            return image.pixelColor(image.width() / 2, 0);
        };
        for (int round = 0; round < 2; ++round) {
            for (const bool black : {true, false}) {
                board.setCurrentPlayer(black ? Turn::Black : Turn::White);
                view.chrome()->setUrgency(ShogiView::Urgency::Warn5);
                QLabel* activeClock = black ? view.chrome()->card(Turn::Black)->clockLabel() : view.chrome()->card(Turn::White)->clockLabel();
                QLabel* inactiveClock = black ? view.chrome()->card(Turn::White)->clockLabel() : view.chrome()->card(Turn::Black)->clockLabel();
                QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockCriticalText);
                QCOMPARE(inactiveClock->palette().color(QPalette::WindowText), custom.clockText);
                QCOMPARE(cardBorder(black), custom.activeCardBorder);
                QCOMPARE(cardBorder(!black), custom.cardBorder);

                // 状態が同じなら、何度呼んでもスタイルを付け直さない
                const QString clockStyle = activeClock->styleSheet();
                const QString cardStyle = card(black)->styleSheet();
                for (int tick = 0; tick < 3; ++tick) view.chrome()->setUrgency(ShogiView::Urgency::Warn5);
                QCOMPARE(activeClock->styleSheet().constData(), clockStyle.constData());
                QCOMPARE(card(black)->styleSheet().constData(), cardStyle.constData());

                view.chrome()->setUrgency(ShogiView::Urgency::Normal);
                QCOMPARE(activeClock->palette().color(QPalette::WindowText), custom.clockText);
            }
            // 配色を変えると、覚えていた文字列ではなく新しい色になる
            custom.cardBorder = QColor("#707070");
            custom.clockText = QColor("#203040");
            BoardAppearance::instance().setColors(custom);
            QCOMPARE(cardBorder(true), custom.cardBorder);
            QCOMPARE(view.chrome()->card(Turn::Black)->clockLabel()->palette().color(QPalette::WindowText), custom.clockText);
        }
    }

    void cleanup()
    {
        BoardAppearance::instance().setColors(BoardColors{});
    }

    // 指した手・手番だけの変更・局面の差し替えのどれでも、手番の印は盤の手番に移る。
    // 手番の側が替わったら前の手番の時計の警告は消え、同じ側のままなら残る。
    void turnIndicatorFollowsBoard()
    {
        GameBoard gc;
        gc.newGame(SfenUtils::hirateSfen());
        ShogiView view;
        view.setBoard(gc.board());
        QCOMPARE(view.chrome()->activeSide(), Turn::Black);

        view.chrome()->setUrgency(ShogiView::Urgency::Warn5);
        gc.board()->setCurrentPlayer(Turn::Black);
        QCOMPARE(view.chrome()->urgency(), ShogiView::Urgency::Warn5);

        QVERIFY(gc.applyRecordedMove(*UsiMove::parse(QStringLiteral("7g7f")), {}).has_value());
        QCOMPARE(gc.board()->currentPlayer(), Turn::White);
        QCOMPARE(view.chrome()->activeSide(), Turn::White);
        QCOMPARE(view.chrome()->urgency(), ShogiView::Urgency::Normal);
        QVERIFY(!view.findChild<QLabel*>(QStringLiteral("turnLabelWhite"))->isHidden());

        gc.board()->setCurrentPlayer(Turn::Black);
        QCOMPARE(view.chrome()->activeSide(), Turn::Black);

        QString whiteToMove = SfenUtils::hirateSfen();
        whiteToMove.replace(QStringLiteral(" b "), QStringLiteral(" w "));
        gc.board()->setSfen(whiteToMove);
        QCOMPARE(view.chrome()->activeSide(), Turn::White);
    }

    // 長いエンジン名が2行に折り返しても、2行目が欠けず残り時間と重ならない
    void longEngineNameStaysAboveClock()
    {
        QString initialSfen = SfenUtils::hirateSfen();
        GameBoard gc;
        gc.newGame(initialSfen);
        ShogiView view;
        view.setBoard(gc.board());
        view.chrome()->card(Turn::Black)->setName(QStringLiteral("YaneuraOu NNUE V8.30Git 64APPLEM1 TOURNAMENT"));
        view.chrome()->card(Turn::White)->setName(QStringLiteral("YaneuraOu NNUE V8.30Git 64APPLEM1 TOURNAMENT"));
        view.show();

        for (ElideLabel* name : {view.chrome()->card(Turn::Black)->nameLabel(), view.chrome()->card(Turn::White)->nameLabel()}) {
            QVERIFY(name);
            QVERIFY(name->contentsRect().height() >= name->fontMetrics().height() * 2);
        }
        QVERIFY(view.chrome()->card(Turn::Black)->nameLabel()->geometry().bottom() < view.chrome()->card(Turn::Black)->clockLabel()->geometry().top());
        QVERIFY(view.chrome()->card(Turn::White)->nameLabel()->geometry().bottom() < view.chrome()->card(Turn::White)->clockLabel()->geometry().top());
    }

    // 非表示にした「編集終了」ボタンの領域がマスクに残らず、盤のクリックを遮らない
    void hiddenEditExitButtonIsExcludedFromChromeMask()
    {
        GameBoard gc;
        gc.newGame(SfenUtils::hirateSfen());
        ShogiView view;
        view.setBoard(gc.board());
        view.resize(700, 700);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));

        view.setEditExitButtonVisible(true);
        auto* exitBtn = view.chrome()->findChild<QPushButton*>(QStringLiteral("editExitButton"));
        QVERIFY(exitBtn && !exitBtn->isHidden());
        const QPoint center = exitBtn->geometry().center();
        QVERIFY(view.chrome()->mask().contains(center));

        view.setEditExitButtonVisible(false);
        QVERIFY(exitBtn->isHidden());
        QVERIFY(!view.chrome()->mask().contains(center));
    }
};

QTEST_MAIN(TestBoardTurnDisplay)
#include "tst_board_turn_display.moc"
