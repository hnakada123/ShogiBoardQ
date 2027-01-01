/// @file tst_coach.cpp
/// @brief 指導対局の根拠、操作、通信対局からの分離、AI 質問の回帰テスト

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextBrowser>
#include <QTimer>
#include <QWindow>

#include "analysismodule.h"
#include "analysisresultspanel.h"
#include "appcapabilities.h"
#include "appcoreservices.h"
#include "coachboard.h"
#include "coachchat.h"
#include "coachcontroller.h"
#include "coachdialog.h"
#include "coachingjson.h"
#include "coachsettings.h"
#include "considerationpanel.h"
#include "enginemovevalidator.h"
#include "josekideviationanalyzer.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifupresentation.h"
#include "mainwindow.h"
#include "mainwindowcomposer.h"
#include "matchmodule.h"
#include "movelesson.h"
#include "recordmodule.h"
#include "shogienginethinkingmodel.h"
#include "shogiinforecord.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "startgamedialog.h"

class TestCoach : public QObject
{
    Q_OBJECT

    static QString opening()
    {
        return QStringLiteral("lnsgkgsnl/1r5b1/pppppp1pp/6p2/7P1/9/PPPPPPP1P/1B5R1/LNSGKGSNL w - 4");
    }

private slots:
    void legalEvidence()
    {
        const auto play = MoveLesson::make(opening(), {QStringLiteral("2b3c"), QStringLiteral("2e2d"),
                                                       QStringLiteral("2h2d"), QStringLiteral("2c2d")});
        QVERIFY(play);
        QCOMPARE(play->moves.size(), 2);
        QCOMPARE(play->sfens.size(), 3);
        const auto& defense = play->effect.rookDefense;
        QCOMPARE(defense, QStringLiteral("2e2d 2c2d 2h2d 3c2d").split(QLatin1Char(' ')));
        const auto positions = EngineMoveValidator::legalPositions(*Position::fromSfen(play->sfens.at(1)), defense);
        QCOMPARE(positions.size(), 5);
        QCOMPARE(positions.last().handCount(Piece::WhiteRook), 1);
        const auto exchange = MoveLesson::make(opening(), QStringList{QStringLiteral("2b3c")} + defense);
        QVERIFY(exchange);
        Position expected;
        expected.addToHand(Piece::WhitePawn);
        expected.addToHand(Piece::WhiteRook);
        QVERIFY(exchange->reply.contains(KifuPresentation::hand(expected, Turn::White)));
        QVERIFY(play->effect.gained.contains(BoardSquare{2,4}));
        const auto other = MoveLesson::make(opening(), {QStringLiteral("8c8d")});
        QVERIFY(other && other->effect.rookDefense.isEmpty());
        QVERIFY(!MoveLesson::compareDefense(*play, *other).isEmpty());
        QVERIFY(MoveLesson::compareDefense(*play, *play).isEmpty());
        const auto bishop = MoveLesson::make(Position::hirateSfen(), {QStringLiteral("7g7f")});
        QVERIFY(bishop && bishop->effect.openedBishop == (BoardSquare{8, 8}));
        QVERIFY(!MoveLesson::make(opening(), {QStringLiteral("2e2d")}));
        QVERIFY(!MoveLesson::make(opening(), {QStringLiteral("resign")}));
        QVERIFY(!MoveLesson::make(QStringLiteral("bad"), {QStringLiteral("7g7f")}));
    }

    void blockCapture()
    {
        const QString sfen = QStringLiteral("k3r4/9/9/9/4S4/9/9/9/8K b P 1");
        const auto block = MoveLesson::make(sfen, {QStringLiteral("P*5c")});
        const auto ignore = MoveLesson::make(sfen, {QStringLiteral("P*4c"), QStringLiteral("5a5e")});
        const auto ignoreAgain = MoveLesson::make(sfen, {QStringLiteral("P*3c")});
        QVERIFY(block && ignore && ignoreAgain);
        QVERIFY(!MoveLesson::compareDefense(*block, *ignore).isEmpty());
        QVERIFY(MoveLesson::compareDefense(*ignoreAgain, *ignore).isEmpty());
    }

    void tactics()
    {
        const auto fork = MoveLesson::make(QStringLiteral("3k1r3/9/9/9/9/9/9/9/8K b N 1"),
                                           {QStringLiteral("N*5c")});
        QVERIFY(fork && fork->effect.kingRookFork);
        QVERIFY(fork->effect.check && !fork->effect.mate);
        QCOMPARE(fork->effect.fork.size(), 2);
        const auto floating = MoveLesson::make(QStringLiteral("k4r3/9/9/9/9/9/9/9/8K b N 1"),
                                               {QStringLiteral("N*5c")});
        QVERIFY(floating && floating->effect.attacks.size() == 1);
        QVERIFY(!floating->effect.attacks.first().defended);
        QVERIFY(floating->effect.fork.isEmpty());
        const auto capture = MoveLesson::make(QStringLiteral("k8/9/4s4/4P4/9/9/9/9/8K b - 1"),
                                              {QStringLiteral("5d5c+")});
        QVERIFY(capture);
        QCOMPARE(capture->effect.captured, Piece::WhiteSilver);
        QCOMPARE(capture->effect.moved, Piece::BlackPromotedPawn);
        const auto pinned = MoveLesson::make(QStringLiteral("k3r4/9/9/9/9/9/9/4G4/4K4 b - 1"),
                                             {QStringLiteral("5h4h")});
        QVERIFY(!pinned);
    }

    void coachingPolicy()
    {
        using A = AppCapabilities::Activity;
        AppCapabilities::Context ctx;
        ctx.activeChannelHasHuman = true;
        QVERIFY(!AppCapabilities::compute(A::DuringGame, ctx).canCoach);
        ctx.activeChannelUsesEngine = true;
        QVERIFY(AppCapabilities::compute(A::DuringGame, ctx).canCoach);
        for (auto state : {A::DuringCsaConnection, A::DuringCsaGame, A::DuringP2pConnection,
                           A::DuringP2pGame, A::DuringPositionEdit})
            QVERIFY(!AppCapabilities::compute(state, ctx).canCoach);
        ctx.hidesThinking = true;
        QVERIFY(!AppCapabilities::compute(A::DuringGame, ctx).canCoach);
        ctx.hidesThinking = false;
        ctx.activeChannelHasHuman = false;
        QVERIFY(!AppCapabilities::compute(A::DuringGame, ctx).canCoach);
    }

    void menuClosesBeforeOnlinePlay()
    {
        MainWindow window;
        auto* action = window.findChild<QAction*>(QStringLiteral("actionCoach"));
        QVERIFY(action && action->isEnabled());
        action->trigger();
        auto* dialog = window.findChild<CoachDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->position(), Position::hirateSfen());
        auto lease = window.composer().core().activity().begin(AppActivityState::Activity::DuringCsaConnection, this);
        QVERIFY(!dialog->isVisible());
        QVERIFY(!action->isEnabled());
        QVERIFY(dialog->position().isEmpty());
    }

    // 指導盤を開いたまま本体の盤を前に出せる。最小化しても、メニューで元に戻る
    void windowDoesNotStayInFrontOfMain()
    {
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* action = window.findChild<QAction*>(QStringLiteral("actionCoach"));
        for (int cycle = 0; cycle < 2; ++cycle) {
            action->trigger();
            auto* dialog = window.findChild<CoachDialog*>();
            QVERIFY(dialog);
            QVERIFY(QTest::qWaitForWindowExposed(dialog));
            QCOMPARE(dialog->windowType(), Qt::Window);
            QVERIFY(dialog->windowHandle() && !dialog->windowHandle()->transientParent());
            QVERIFY(!dialog->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            // Qt の所有関係は残し、開いたままでもアプリの終了を止めない
            QCOMPARE(dialog->parentWidget(), &window);
            QVERIFY(!dialog->testAttribute(Qt::WA_QuitOnClose));
            // 本体の中の部品を OS のウィンドウに作り替えない
            QVERIFY(!window.centralWidget()->testAttribute(Qt::WA_NativeWindow));

            dialog->showMinimized();
            action->trigger();
            QVERIFY(dialog->isVisible() && !dialog->isMinimized());
            dialog->showMinimized();
            dialog->close();
        }
        action->trigger();
        QVERIFY(!window.findChild<CoachDialog*>()->isMinimized());
    }

    // 対局開始のダイアログは指導盤に属し、対局が始まったら本体を手前に出す。取りやめたら指導盤に戻る
    void startingAGameMovesBetweenTheWindows_data()
    {
        QTest::addColumn<bool>("accept");
        QTest::addColumn<bool>("unsaved");
        QTest::newRow("cancelled") << false << false;
        QTest::newRow("cancelled at the unsaved record") << true << true;
        QTest::newRow("started") << true << false;
    }

    void startingAGameMovesBetweenTheWindows()
    {
        QFETCH(bool, accept);
        QFETCH(bool, unsaved);
        MainWindow window;
        window.show();
        if (unsaved) {
            auto& record = window.composer().record();
            record.document()->setComment(record.branchTree()->root(), QStringLiteral("未保存"));
        }
        window.findChild<QAction*>(QStringLiteral("actionCoach"))->trigger();
        auto* dialog = window.findChild<CoachDialog*>();
        QVERIFY(dialog);
        window.showMinimized();
        QVERIFY(window.isMinimized() && dialog->isVisible());

        const QWidget* owner = nullptr;
        bool minimizedAtPrompt = false;
        int prompts = 0;
        const auto answerPrompt = [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            ++prompts;
            minimizedAtPrompt = window.isMinimized();
            box->reject();
        };
        QTimer::singleShot(0, &window, [&] {
            auto* start = qobject_cast<StartGameDialog*>(QApplication::activeModalWidget());
            if (!start) return;
            owner = start->parentWidget();
            if (!accept) {
                start->reject();
                return;
            }
            // 開始局面を変えると、開いている棋譜を捨てるので、未保存なら確かめる
            if (unsaved) start->findChild<QComboBox*>(QStringLiteral("comboBoxStartingPosition"))->setCurrentIndex(1);
            QTimer::singleShot(0, &window, answerPrompt);
            start->accept();
        });
        dialog->findChild<QPushButton*>(QStringLiteral("coachStart"))->click();
        QCOMPARE(owner, dialog);
        QCOMPARE(prompts, unsaved ? 1 : 0);
        QVERIFY(!minimizedAtPrompt);

        const bool started = accept && !unsaved;
        QCOMPARE(window.composer().core().activity().is(AppActivityState::Activity::DuringGame), started);
        QCOMPARE(window.isMinimized(), !accept);
        QTRY_COMPARE(QApplication::activeWindow(), started ? static_cast<QWidget*>(&window) : dialog);
    }

    void explanationFromResultsAndConsideration()
    {
        MainWindow window;
        auto& module = window.composer().analysis();
        KifuAnalysisRow before;
        before.ply = 0;
        before.sfen = opening();
        before.pv = PvText::play(opening(), {QStringLiteral("2b3c")});
        module.model()->appendRow(before);
        KifuAnalysisRow played;
        played.ply = 1;
        played.beforeSfen = played.candidateSfen = opening();
        played.lastUsiMove = QStringLiteral("8c8d");
        played.candidateUsi = QStringLiteral("2b3c");
        played.sfen = Position::sfenAfter(opening(), u"8c8d");
        played.pv = PvText::play(played.sfen, {QStringLiteral("2e2d")});
        module.model()->appendRow(played);
        QMenu analysisMenu;
        module.analysisResults()->rowContextMenuAboutToShow(1, &analysisMenu);
        auto* explain = analysisMenu.findChild<QAction*>(QStringLiteral("explainMove"));
        QVERIFY(explain);
        explain->trigger();
        auto* dialog = window.findChild<CoachDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        auto* board = dialog->findChild<CoachBoard*>();
        QCOMPARE(board->sfenList().value(1), Position::sfenAfter(opening(), u"2b3c"));
        dialog->findChild<QPushButton*>(QStringLiteral("coachAlternative"))->click();
        QCOMPARE(board->sfenList().value(1), played.sfen);

        ShogiEngineThinkingModel model;
        ThinkingInfoRow row;
        row.pv = played.pv;
        model.updateByMultipv(row, 1);
        QMenu considerationMenu;
        module.considerationTab()->rowContextMenuAboutToShow(&model, 0, &considerationMenu);
        auto* fromPv = considerationMenu.findChild<QAction*>(QStringLiteral("explainMove"));
        QVERIFY(fromPv);
        model.clear();
        fromPv->trigger();
        QCOMPARE(board->currentSfen(), played.sfen);
        QCOMPARE(board->sfenList().value(1), Position::sfenAfter(played.sfen, u"2e2d"));
    }

    void diagramAndComparison()
    {
        const auto first = MoveLesson::make(opening(), {QStringLiteral("2b3c")});
        const auto second = MoveLesson::make(opening(), {QStringLiteral("8c8d"), QStringLiteral("2e2d")});
        QVERIFY(first && second);
        CoachDialog dialog;
        dialog.explain(*first, second);
        dialog.show();
        auto* board = dialog.findChild<CoachBoard*>();
        auto* notes = dialog.findChild<QTextBrowser*>(QStringLiteral("coachNotes"));
        QVERIFY(board && notes && board->isFlipped());
        QCOMPARE(board->count(), 2);
        QCOMPARE(board->view()->highlighting()->arrows().size(), 1);
        QVERIFY(notes->toPlainText().contains(first->reasons.first()));
        dialog.findChild<QPushButton*>(QStringLiteral("coachAlternative"))->click();
        QCOMPARE(board->count(), 3);
        board->goForward();
        QCOMPARE(board->currentSfen(), second->sfens.at(1));
        dialog.findChild<QPushButton*>(QStringLiteral("coachCandidate"))->click();
        dialog.findChild<QPushButton*>(QStringLiteral("coachExample"))->click();
        QCOMPARE(board->count(), 6);
        dialog.follow(opening(), true, true, false);
        QVERIFY(!dialog.findChild<QPushButton*>(QStringLiteral("coachHint"))->isEnabled());
        QVERIFY(notes->toPlainText().isEmpty());
        QVERIFY(!dialog.findChild<QTabWidget*>()->isTabEnabled(1));
        QVERIFY(board->view()->highlighting()->arrows().isEmpty());
    }

    void engineHintsAndTrial()
    {
        CoachDialog dialog;
        dialog.follow(opening(), false, false, true);
        auto* engine = dialog.findChild<JosekiDeviationAnalyzer*>();
        QVERIFY(engine);
        engine->setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));
        engine->setThinkMs(150);
        auto* hint = dialog.findChild<QPushButton*>(QStringLiteral("coachHint"));
        auto* board = dialog.findChild<CoachBoard*>();
        dialog.show();
        hint->click();
        QTRY_VERIFY_WITH_TIMEOUT(!engine->isRunning(), 15000);
        QCOMPARE(board->count(), 1);
        QVERIFY(board->view()->highlighting()->arrows().isEmpty());
        hint->click();
        QVERIFY(board->view()->highlighting()->arrows().isEmpty());
        hint->click();
        QCOMPARE(board->view()->highlighting()->arrows().size(), 1);
        hint->click();
        QVERIFY(board->count() > 1);
        hint->click();
        QCOMPARE(board->currentSfen(), opening());
        QCOMPARE(board->count(), 1);
        QVERIFY(board->view()->highlighting()->arrows().isEmpty());
        board->trialRequested(QStringLiteral("8c8d"));
        QTRY_VERIFY_WITH_TIMEOUT(!engine->isRunning(), 15000);
        QCOMPARE(board->currentSfen(), opening());
        QCOMPARE(board->sfenList().value(1), Position::sfenAfter(opening(), u"8c8d"));
        board->trialRequested(QStringLiteral("2b3c"));
        dialog.close();
        QVERIFY(!engine->isRunning());
    }

    // 時間で止めた探索の値には上限・下限の印が付く。それでも比較を出し、詰みは手数で出す
    void trialComparisonShowsScores_data()
    {
        QTest::addColumn<UsiScore>("before");
        QTest::addColumn<UsiScore>("after");
        QTest::addColumn<QString>("expected");
        const auto text = [](const QString& best, const QString& trial) {
            return QStringLiteral("候補手 %1 ／ 試した手 %2").arg(best, trial);
        };
        QTest::newRow("exact") << UsiScore::cp(120) << UsiScore::cp(-80) << text(QStringLiteral("+120"), QStringLiteral("-80"));
        QTest::newRow("bound") << UsiScore::cp(120, UsiScore::Bound::Lower) << UsiScore::cp(-80, UsiScore::Bound::Upper)
                               << text(QStringLiteral("+120"), QStringLiteral("-80"));
        QTest::newRow("mate") << UsiScore::mate(1) << UsiScore::cp(-664)
                              << text(QStringLiteral("勝ち・1手詰"), QStringLiteral("-664"));
        QTest::newRow("mated") << UsiScore::cp(0) << UsiScore::mate(-4)
                               << text(QStringLiteral("0"), QStringLiteral("負け・4手詰"));
        QTest::newRow("none") << UsiScore::cp(120) << UsiScore() << QString();
    }

    void trialComparisonShowsScores()
    {
        QFETCH(UsiScore, before);
        QFETCH(UsiScore, after);
        QFETCH(QString, expected);
        CoachDialog dialog;
        dialog.follow(opening(), false, false, true);
        auto* engine = dialog.findChild<JosekiDeviationAnalyzer*>();
        QVERIFY(engine);
        engine->setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));
        engine->setThinkMs(60000);
        dialog.findChild<CoachBoard*>()->trialRequested(QStringLiteral("8c8d"));
        JosekiDeviationAnalyzer::Result result;
        result.beforeSfen = opening();
        result.bestPv = QStringList{QStringLiteral("2b3c")};
        result.beforeScore = before;
        result.afterScore = after;
        emit engine->analysisReady(result);
        const QString notes = dialog.findChild<QTextBrowser*>(QStringLiteral("coachNotes"))->toPlainText();
        QVERIFY2(notes.contains(QStringLiteral("最初の局面に戻すと")), qPrintable(notes));
        QCOMPARE(notes.contains(QStringLiteral("指した側の評価値")), !expected.isEmpty());
        QVERIFY2(notes.contains(expected), qPrintable(notes));
    }

    // 答えを出した後の解析が失敗したら、始めの状態に戻す（ボタンも「答えを隠す」のままにしない）
    void failureReturnsToFirstHint()
    {
        CoachDialog dialog;
        dialog.follow(opening(), false, false, true);
        auto* engine = dialog.findChild<JosekiDeviationAnalyzer*>();
        QVERIFY(engine);
        engine->setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));
        engine->setThinkMs(60000);
        auto* hint = dialog.findChild<QPushButton*>(QStringLiteral("coachHint"));
        const QString first = hint->text();
        auto* board = dialog.findChild<CoachBoard*>();
        board->trialRequested(QStringLiteral("8c8d"));
        JosekiDeviationAnalyzer::Result result;
        result.beforeSfen = opening();
        result.bestPv = QStringList{QStringLiteral("2b3c")};
        emit engine->analysisReady(result);
        QVERIFY(hint->text() != first);
        board->trialRequested(QStringLiteral("8c8d"));
        engine->cancel();
        emit engine->analysisFailed(QStringLiteral("stopped"));
        QCOMPARE(hint->text(), first);
        QVERIFY(hint->isEnabled());
    }

    // 局面の変わらない知らせ（検討・棋譜解析の開始と終了）と最小化では、読んでいる解説やヒントを消さない
    void contentSurvivesUnrelatedChanges()
    {
        using A = AppActivityState::Activity;
        MainWindow window;
        window.show();
        auto& activity = window.composer().core().activity();
        KifuAnalysisRow row;
        row.ply = 0;
        row.sfen = opening();
        row.pv = PvText::play(opening(), {QStringLiteral("2b3c")});
        auto& module = window.composer().analysis();
        module.model()->appendRow(row);
        QMenu menu;
        module.analysisResults()->rowContextMenuAboutToShow(0, &menu);
        auto* explain = menu.findChild<QAction*>(QStringLiteral("explainMove"));
        QVERIFY(explain);
        for (const auto kind : {A::DuringAnalysis, A::DuringConsideration}) {
            {
                auto lease = activity.begin(kind, this);
                explain->trigger();
            }
            auto* dialog = window.findChild<CoachDialog*>();
            QVERIFY(dialog && dialog->isVisible());
            QCOMPARE(dialog->position(), opening());
            QVERIFY(!dialog->findChild<QTextBrowser*>(QStringLiteral("coachNotes"))->toPlainText().isEmpty());
        }

        auto* dialog = window.findChild<CoachDialog*>();
        dialog->showMinimized();
        QCOMPARE(dialog->position(), opening());
        dialog->showNormal();
        QCOMPARE(dialog->position(), opening());

        // ヒントを1つ出した後の検討で、ヒントが始めに戻らない
        window.findChild<QAction*>(QStringLiteral("actionCoach"))->trigger();
        QCOMPARE(dialog->position(), Position::hirateSfen());
        auto* engine = dialog->findChild<JosekiDeviationAnalyzer*>();
        engine->setEnginePathOverride(QStringLiteral(SHIDARE_EXECUTABLE), QStringLiteral("Shidare"));
        engine->setThinkMs(60000);
        dialog->findChild<QPushButton*>(QStringLiteral("coachHint"))->click();
        JosekiDeviationAnalyzer::Result result;
        result.beforeSfen = Position::hirateSfen();
        result.bestPv = QStringList{QStringLiteral("7g7f")};
        emit engine->analysisReady(result);
        engine->cancel();
        QCOMPARE(dialog->snapshot().hintLevel, 1);
        {
            auto lease = activity.begin(A::DuringConsideration, this);
            QCOMPARE(dialog->snapshot().hintLevel, 1);
        }
        QCOMPARE(dialog->snapshot().hintLevel, 1);
        dialog->close();
        QVERIFY(dialog->position().isEmpty());
    }

    void enterSendsWithoutClosingDialog()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const auto lesson = MoveLesson::make(opening(), {QStringLiteral("2b3c")});
        QVERIFY(lesson);
        CoachDialog dialog;
        dialog.explain(*lesson);
        dialog.show();
        dialog.findChild<QTabWidget*>()->setCurrentIndex(1);
        auto* input = dialog.findChild<QLineEdit*>(QStringLiteral("coachQuestion"));
        auto* history = dialog.findChild<QPlainTextEdit*>(QStringLiteral("coachChatHistory"));
        QVERIFY(input && history);
        auto* port = input->parentWidget()->findChild<QSpinBox*>();
        QVERIFY(port);
        const auto savedPort = CoachSettings::port();
        port->setValue(server.serverPort());
        input->setFocus();
        input->setText(QStringLiteral("Why?"));
        QTest::keyClick(input, Qt::Key_Return);
        CoachSettings::port.set(savedPort);
        QVERIFY(dialog.isVisible());
        QTRY_VERIFY(server.hasPendingConnections());
        QVERIFY(history->toPlainText().contains(QStringLiteral("Why?")));
        dialog.follow(Position::hirateSfen(), false, false, true);
        QVERIFY(history->toPlainText().isEmpty());
        QVERIFY(input->text().isEmpty());
        QVERIFY(!dialog.findChild<QTabWidget*>()->isTabEnabled(1));
    }

    void chatHistoryAndReset()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        CoachChat chat;
        QSignalSpy answer(&chat, &CoachChat::answered);
        QSignalSpy failure(&chat, &CoachChat::failed);
        for (int i = 0; i < 3; ++i) {
            QVERIFY(chat.ask(server.serverPort(), QStringLiteral("test"), opening(), QStringLiteral("Why?")));
            QTRY_VERIFY(server.hasPendingConnections());
            auto* socket = server.nextPendingConnection();
            QByteArray bytes;
            QTRY_VERIFY_WITH_TIMEOUT((bytes += socket->readAll()).endsWith('}'), 5000);
            QVERIFY(bytes.startsWith("POST /v1/chat/completions "));
            QVERIFY(bytes.contains(opening().toUtf8()));
            QCOMPARE(bytes.contains("Earlier"), i == 1);
            const QByteArray body = i == 2 ? QByteArray("{}")
                : QByteArray(R"({"choices":[{"message":{"content":"Earlier"}}]})");
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
            QTRY_COMPARE(answer.size() + failure.size(), i + 1);
            if (i == 1) chat.reset();
        }
        QCOMPARE(answer.size(), 2);
        QCOMPARE(failure.size(), 1);
    }

    void coachingJsonAndProgressiveHints()
    {
        const auto play = MoveLesson::make(opening(), {QStringLiteral("2b3c")});
        QVERIFY(play);

        const QJsonObject eff = CoachingJson::effects(play->effect);
        QCOMPARE(eff.value(QStringLiteral("move")).toString(), QStringLiteral("2b3c"));
        QCOMPARE(eff.value(QStringLiteral("moved_piece")).toString(), QStringLiteral("b"));
        QVERIFY(!eff.contains(QStringLiteral("captured_piece")));
        QCOMPARE(eff.value(QStringLiteral("rook_defense")).toArray().size(), 4);

        // ネタバレ防止: level 1 では駒・移動元・行き先を含めない
        const QJsonObject h1 = CoachingJson::hint(*play, 1);
        QVERIFY(!h1.value(QStringLiteral("hint")).toString().isEmpty());
        QVERIFY(h1.value(QStringLiteral("themes")).toObject().value(QStringLiteral("rook_defense")).toBool());
        QVERIFY(!h1.contains(QStringLiteral("piece")));
        QVERIFY(!h1.contains(QStringLiteral("from_square")));
        QVERIFY(!h1.contains(QStringLiteral("to_square")));
        QVERIFY(!h1.contains(QStringLiteral("move")));

        // level 2 では駒と移動元まで。行き先・指し手は含めない
        const QJsonObject h2 = CoachingJson::hint(*play, 2);
        QCOMPARE(h2.value(QStringLiteral("piece")).toString(), QStringLiteral("b"));
        QCOMPARE(h2.value(QStringLiteral("from_square")).toString(), QStringLiteral("2b"));
        QVERIFY(!h2.contains(QStringLiteral("to_square")));
        QVERIFY(!h2.contains(QStringLiteral("move")));

        // level 3 で行き先・指し手を開示
        const QJsonObject h3 = CoachingJson::hint(*play, 3);
        QCOMPARE(h3.value(QStringLiteral("to_square")).toString(), QStringLiteral("3c"));
        QCOMPARE(h3.value(QStringLiteral("move")).toString(), QStringLiteral("2b3c"));

        // inspectPosition で盤面と合法手・手順適用を検証
        QString err;
        const QJsonObject inspected = CoachingJson::inspectPosition(
            Position::hirate(), {QStringLiteral("7g7f"), QStringLiteral("3c3d")}, true, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(inspected.value(QStringLiteral("turn")).toString(), QStringLiteral("b"));
        QCOMPARE(inspected.value(QStringLiteral("board_rows")).toArray().size(), 9);
        QCOMPARE(inspected.value(QStringLiteral("applied_moves")).toArray().size(), 2);
        QVERIFY(inspected.value(QStringLiteral("legal_moves")).toArray().size() > 30);
    }

    void coachingContextRespectsHintLevelAndPolicy()
    {
        MainWindow window;
        auto* controller = window.composer().match().coach();
        QVERIFY(controller);

        // ダイアログ未表示時は closed
        const QJsonObject closed = CoachingJson::context(controller->coachingSnapshot());
        QCOMPARE(closed.value(QStringLiteral("can_coach")).toBool(), true);
        QCOMPARE(closed.value(QStringLiteral("open")).toBool(), false);
        QCOMPARE(closed.value(QStringLiteral("state")).toString(), QStringLiteral("closed"));

        // 指導盤を開いて解説表示した状態
        const auto first = MoveLesson::make(opening(), {QStringLiteral("2b3c")});
        const auto second = MoveLesson::make(opening(), {QStringLiteral("8c8d"), QStringLiteral("2e2d")});
        QVERIFY(first && second);
        auto* action = window.findChild<QAction*>(QStringLiteral("actionCoach"));
        QVERIFY(action);
        action->trigger();
        auto* dialog = window.findChild<CoachDialog*>();
        QVERIFY(dialog && dialog->isVisible());

        // 初期状態（ヒント未表示）
        QCOMPARE(CoachingJson::context(controller->coachingSnapshot()).value(QStringLiteral("state")).toString(),
                 QStringLiteral("ready"));

        // 解説表示中
        dialog->explain(*first, second);
        const QJsonObject explained = CoachingJson::context(controller->coachingSnapshot());
        QCOMPARE(explained.value(QStringLiteral("open")).toBool(), true);
        QCOMPARE(explained.value(QStringLiteral("state")).toString(), QStringLiteral("explained"));
        QCOMPARE(explained.value(QStringLiteral("mode")).toString(), QStringLiteral("review"));
        QCOMPARE(explained.value(QStringLiteral("candidate")).toObject().value(QStringLiteral("move")).toString(),
                 QStringLiteral("2b3c"));
        QCOMPARE(explained.value(QStringLiteral("alternative")).toObject().value(QStringLiteral("move")).toString(),
                 QStringLiteral("8c8d"));
        QVERIFY(!explained.value(QStringLiteral("defense_comparison")).toString().isEmpty());
        QVERIFY(!explained.value(QStringLiteral("evidence")).toString().isEmpty());

        // 通信対局中は can_coach=false で非開示
        auto lease = window.composer().core().activity().begin(AppActivityState::Activity::DuringCsaConnection, this);
        const QJsonObject unavailable = CoachingJson::context(controller->coachingSnapshot());
        QCOMPARE(unavailable.value(QStringLiteral("can_coach")).toBool(), false);
        QCOMPARE(unavailable.value(QStringLiteral("open")).toBool(), false);
        QCOMPARE(unavailable.value(QStringLiteral("state")).toString(), QStringLiteral("unavailable"));
        QVERIFY(!unavailable.contains(QStringLiteral("candidate")));
    }
};

QTEST_MAIN(TestCoach)
#include "tst_coach.moc"
