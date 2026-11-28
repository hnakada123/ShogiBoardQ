#include <QtTest>
#include <QSignalSpy>
#include "appsettings.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QPushButton>
#include "promotedialog.h"
#include <QAbstractButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QPaintEvent>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QMenu>
#include <QScreen>
#include <QWheelEvent>
#include <QWindow>
#include "tsumesolutionreplay.h"
#include "pvmovestrip.h"
#include "tsumeprogressstore.h"
#include "tsumecollection.h"
#include "tsumeplaydialog.h"
#include "tsumegamesession.h"
#include "tsumeshogisettings.h"
#include "shogiview.h"
#include "shogiboard.h"
#include "boardcoordinates.h"
#include "applicationfonts.h"

class TestTsumePlayGui : public QObject
{
    Q_OBJECT
    QTimer dismissTimer;
    QString lastNotice;
    QElapsedTimer replyTimer;
    qint64 noticeDelay = -1;
    TsumePlayDialog* dialog = nullptr;
    QList<TsumeProblem> problems;
    QString promotionChoice;
    QRect promotionPreviewRect;
    QImage promotionPreview;
    QString promotionSfen;
    QList<QRect> paintedBoardRects;
    /// 盤は操作列と同じ部品（BoardViewerWidget）の中にあるので、ウィンドウの中の位置で比べる
    static QRect boardRectInWindow(const QWidget* view)
    {
        return QRect(view->mapTo(view->window(), QPoint()), view->size());
    }
    bool trackBoardLayout = false;
    bool paintedThinking = false;
    bool trackBoardRepaint = false;
    qint64 largestBoardRepaint = 0;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (trackBoardLayout && event->type() == QEvent::Paint) {
            if (auto* view = qobject_cast<ShogiView*>(watched)) {
                paintedBoardRects.append(boardRectInWindow(view));
                if (dialog->findChild<TsumeGameSession*>()->state() == TsumeGameSession::State::Thinking)
                    paintedThinking = true;
            }
        }
        if (trackBoardRepaint && event->type() == QEvent::Paint && qobject_cast<ShogiView*>(watched)) {
            qint64 area = 0;
            for (const QRect& rect : static_cast<QPaintEvent*>(event)->region())
                area += qint64(rect.width()) * rect.height();
            largestBoardRepaint = qMax(largestBoardRepaint, area);
        }
        return QObject::eventFilter(watched, event);
    }

    // 画面に出ている盤と、盤全体を描き直した盤とで違う画素の数。
    // 部分描画での半透明の合成は丸めが1だけ違うことがあるため、それは数えない。
    static int stalePixels(ShogiView* view)
    {
        const auto grabScreen = [view] {
            QWidget* window = view->window();
            return window->windowHandle()->screen()->grabWindow(window->winId()).toImage()
                .convertToFormat(QImage::Format_ARGB32);
        };
        const QImage partial = grabScreen();
        view->repaint();
        QCoreApplication::processEvents();
        const QImage full = grabScreen();
        if (partial.size() != full.size()) return -1;
        int stale = 0;
        for (int y = 0; y < full.height(); ++y) {
            const auto* a = reinterpret_cast<const QRgb*>(partial.constScanLine(y));
            const auto* b = reinterpret_cast<const QRgb*>(full.constScanLine(y));
            for (int x = 0; x < full.width(); ++x) {
                if (qAbs(qRed(a[x]) - qRed(b[x])) > 1 || qAbs(qGreen(a[x]) - qGreen(b[x])) > 1
                    || qAbs(qBlue(a[x]) - qBlue(b[x])) > 1)
                    ++stale;
            }
        }
        return stale;
    }

    QRect squareRect(ShogiView* view, const QPoint& square) const
    {
        QRect rect;
        for (int y = 0; y < view->height(); y += 4) {
            for (int x = 0; x < view->width(); x += 4) {
                if (view->clickedSquare({x, y}) == square) rect |= QRect(x, y, 1, 1);
            }
        }
        return rect;
    }

    void clickMove(const QString& move)
    {
        auto* view = dialog->findChild<ShogiView*>();
        const auto parsed = UsiMove::parse(move);
        QVERIFY(parsed);
        // 描画のマス矩形は盤の原点相対。入力変換を使って駒台も含む実座標を探す。
        for (const QPoint square : {BoardCoordinates::fromSquare(*parsed, Turn::Black),
                                    BoardCoordinates::toSquare(*parsed)}) {
            QPoint pixel(-1, -1);
            for (int y = 0; y < view->height() && pixel.x() < 0; y += 4) {
                for (int x = 0; x < view->width(); x += 4) {
                    if (view->clickedSquare({x, y}) == square) { pixel = {x, y}; break; }
                }
            }
            QVERIFY(pixel.x() >= 0);
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, pixel);
        }
    }
private slots:
    void initTestCase()
    {
        connect(&dismissTimer, &QTimer::timeout, this, &TestTsumePlayGui::dismissNotice);
        dismissTimer.start(30);
        QFile file(QStringLiteral(REPO "/tests/fixtures/tsume_positions_with_moves.sfen"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        problems = TsumeCollection::parse(QString::fromUtf8(file.readAll())).problems;
        QCOMPARE(problems.size(), 5);
    }
    void init()
    {
        trackBoardLayout = false;
        TsumeshogiSettings::playPreferences.set({});
        TsumeshogiSettings::tsumePlayFontSize.set(10);
        lastNotice.clear();
        replyTimer.invalidate();
        noticeDelay = -1;
        promotionChoice = QStringLiteral("成る");
        promotionPreviewRect = {};
        promotionPreview = {};
        promotionSfen.clear();
    }
private:
    void recordReply(const QString& sfen, const QString& move)
    {
        if (!move.isEmpty() && sfen.section(QLatin1Char(' '), 1, 1) == QStringLiteral("b"))
            replyTimer.start();
    }
    void dismissNotice()
    {
        // 成りの確認は主画面と同じ PromoteDialog（「成る」「成らない」のボタン）
        if (auto* promote = qobject_cast<PromoteDialog*>(QApplication::activeModalWidget())) {
            lastNotice = QStringLiteral("成りますか？");
            if (dialog && !promotionPreviewRect.isEmpty()) {
                auto* view = dialog->findChild<ShogiView*>();
                promotionPreview = view->grab(promotionPreviewRect).toImage();
                promotionSfen = view->board()->position().boardSfen();
                dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-promotion.png"));
            }
            for (auto* button : promote->findChildren<QPushButton*>()) {
                if (button->text() == promotionChoice) { button->click(); return; }
            }
            promote->reject();
            return;
        }
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box) return;
        lastNotice = box->text();
        if (lastNotice.contains(QStringLiteral("応手")) && dialog) {
            if (replyTimer.isValid()) noticeDelay = replyTimer.elapsed();
            dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-refutation.png"));
        }
        for (auto* button : box->buttons()) {
            if (button->text() == promotionChoice) { button->click(); return; }
        }
        box->accept();
    }
private slots:
    void promotionKeepsDraggedPiece_data()
    {
        QTest::addColumn<QString>("choice");
        QTest::addColumn<QString>("move");
        QTest::newRow("promote") << QStringLiteral("成る") << QStringLiteral("3c3d+");
        QTest::newRow("plain") << QStringLiteral("成らない") << QStringLiteral("3c3d");
        QTest::newRow("reject-non-check") << QStringLiteral("成る") << QStringLiteral("3c3b+");
    }
    void promotionKeepsDraggedPiece()
    {
        QFETCH(QString, choice);
        QFETCH(QString, move);
        // 指せるマスの色分けは移動先の確定で消えるため、駒の表示だけを比べる
        AppSettings::legalMovesVisible.set(false);
        TsumePlayDialog window;
        AppSettings::legalMovesVisible.set(true);
        dialog = &window;
        promotionChoice = choice;
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* view = window.findChild<ShogiView*>();
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        const auto parsed = UsiMove::parse(move);
        QVERIFY(parsed);
        const QRect fromRect = squareRect(view, {3, 3});
        const QRect toRect = squareRect(view, BoardCoordinates::toSquare(*parsed));
        QVERIFY(!fromRect.isEmpty() && !toRect.isEmpty());
        promotionPreviewRect = fromRect.united(toRect);
        const QImage initial = view->grab(promotionPreviewRect).toImage();
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, fromRect.center());
        QTest::mouseMove(view, toRect.center());
        QTest::qWait(30);
        const QImage dragged = view->grab(promotionPreviewRect).toImage();
        QVERIFY(dragged != initial);
        QSignalSpy positions(session, &TsumeGameSession::positionChanged);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, toRect.center());
        // 成り選択中も移動先の駒表示を維持し、局面の確定は選択後に行う。
        QVERIFY(!promotionPreview.isNull());
        QCOMPARE(promotionPreview, dragged);
        QCOMPARE(promotionSfen, problems[0].sfen.section(QLatin1Char(' '), 0, 0));
        if (parsed->to.rank == 2) {
            // 王手でない着手を拒否した後は、駒が移動元に戻り選択も解除される。
            QVERIFY(positions.isEmpty());
            QCOMPARE(view->grab(promotionPreviewRect).toImage(), initial);
            QCOMPARE(session->state(), TsumeGameSession::State::Ready);
        } else {
            QVERIFY(!positions.isEmpty());
            QCOMPARE(positions.first().at(1).toString(), move);
            QCOMPARE(view->board()->position().boardSfen(), session->sfen().section(QLatin1Char(' '), 0, 0));
        }
        dialog = nullptr;
    }
    void solveByBoardClicks()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.show();
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        auto* session = window.findChild<TsumeGameSession*>();
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<ShogiView*>();
        const int squareSize = view->squareSize();
        const QString initialSfen = session->sfen();
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeReduceBoard")), Qt::LeftButton);
        QCOMPARE(view->squareSize(), squareSize - 1);
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeEnlargeBoard")), Qt::LeftButton);
        QCOMPARE(view->squareSize(), squareSize);
        for (int delta : {120, -120}) {
            const QPoint pos = view->rect().center();
            QWheelEvent wheel(pos, view->mapToGlobal(pos), {}, QPoint(0, delta), Qt::NoButton,
                              Qt::ControlModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(view, &wheel);
            QCOMPARE(view->squareSize(), squareSize + (delta > 0 ? 1 : 0));
            QVERIFY(wheel.isAccepted());
        }
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeFlipBoard")), Qt::LeftButton);
        QVERIFY(view->flipMode());
        QCOMPARE(session->sfen(), initialSfen);
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-play.png"));
        // 駒音用の通知は、攻め方と玉方の指し手ごとに出す（開始時の局面表示では出さない）。
        QSignalSpy movesPlayed(&window, &TsumePlayDialog::movePlayed);
        // 回転した盤でも同じ座標の着手で最後まで解ける。
        clickMove(QStringLiteral("3c5c+"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->remainingPlies(), 3);
        clickMove(QStringLiteral("1c4c"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->remainingPlies(), 1);
        clickMove(QStringLiteral("4c4d"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Solved);
        QVERIFY(lastNotice.contains(QStringLiteral("正解")));
        QCOMPARE(movesPlayed.count(), 5);
        dialog = nullptr;
    }
    // 自分の着手と玉方の応手で局面が替わっても、盤全体は描き直さず、変わった所だけを描き直す。
    // それでも画面は盤全体を描き直したときと一致する。
    void movesRepaintOnlyChangedSquares()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* view = window.findChild<ShogiView*>();
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        view->installEventFilter(this);
        const qint64 wholeBoard = qint64(view->width()) * view->height();
        for (const QString& move : {QStringLiteral("3c5c+"), QStringLiteral("1c4c")}) {
            largestBoardRepaint = 0;
            trackBoardRepaint = true;
            clickMove(move);
            QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
            QTest::qWait(50);
            trackBoardRepaint = false;
            QVERIFY(largestBoardRepaint > 0);
            QVERIFY2(largestBoardRepaint * 2 < wholeBoard,
                     qPrintable(QStringLiteral("%1: repainted %2 of %3 px at once")
                                    .arg(move).arg(largestBoardRepaint).arg(wholeBoard)));
            QCOMPARE(stalePixels(view), 0);
        }
        QCOMPARE(session->remainingPlies(), 1);
        view->removeEventFilter(this);
        dialog = nullptr;
    }
    void boardLayoutDuringMove_data()
    {
        QTest::addColumn<QSize>("windowSize");
        QTest::addColumn<int>("squareSize");
        QTest::addColumn<int>("fontSize");
        QTest::newRow("normal") << QSize(760, 760) << 42 << 10;
        QTest::newRow("tall") << QSize(950, 1180) << 65 << 12;
        QTest::newRow("large-font") << QSize(950, 1180) << 65 << 16;
    }
    void boardLayoutDuringMove()
    {
        QFETCH(QSize, windowSize);
        QFETCH(int, squareSize);
        QFETCH(int, fontSize);
        TsumeshogiSettings::playDialogSize.set(windowSize);
        auto preferences = TsumeshogiSettings::playPreferences();
        preferences.squareSize = squareSize;
        TsumeshogiSettings::playPreferences.set(preferences);
        TsumeshogiSettings::tsumePlayFontSize.set(fontSize);
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* view = window.findChild<ShogiView*>();
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        const QRect initial = boardRectInWindow(view);
        view->installEventFilter(this);
        paintedBoardRects.clear();
        paintedThinking = false;
        trackBoardLayout = true;
        clickMove(QStringLiteral("3c5c+"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        trackBoardLayout = false;
        QCOMPARE(session->remainingPlies(), 3);
        QVERIFY(paintedThinking);
        QVERIFY(!paintedBoardRects.isEmpty());
        // 完了後だけでなく、着手・探索・応手を描画する全フレームで盤面が動かないこと。
        for (const QRect& rect : std::as_const(paintedBoardRects)) QCOMPARE(rect, initial);
        QCOMPARE(boardRectInWindow(view), initial);
        dialog = nullptr;
    }
    void solutionLayoutDuringToggle_data()
    {
        boardLayoutDuringMove_data();
        QTest::newRow("maximum-font") << QSize(950, 1180) << 65 << 24;
    }
    void solutionLayoutDuringToggle()
    {
        QFETCH(QSize, windowSize);
        QFETCH(int, squareSize);
        QFETCH(int, fontSize);
        TsumeshogiSettings::playDialogSize.set(windowSize);
        auto preferences = TsumeshogiSettings::playPreferences();
        preferences.squareSize = squareSize;
        TsumeshogiSettings::playPreferences.set(preferences);
        TsumeshogiSettings::tsumePlayFontSize.set(fontSize);
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<ShogiView*>();
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeSolutionReplay*>();
        auto* show = window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"));
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        auto* last = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionLast"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        const auto rectInWindow = [&window](QWidget* widget) {
            return QRect(widget->mapTo(&window, QPoint()), widget->size());
        };
        const QStringList fixedWidgets = {
            QStringLiteral("tsumeBoard"), QStringLiteral("tsumePreviousProblem"),
            QStringLiteral("tsumeNextProblem"), QStringLiteral("tsumeTimeLimit"),
            QStringLiteral("tsumeReduceBoard"), QStringLiteral("tsumeEnlargeBoard"),
            QStringLiteral("tsumeFlipBoard"), QStringLiteral("tsumeStatus"),
            QStringLiteral("tsumePlayFontDecrease"), QStringLiteral("tsumePlayFontIncrease"),
            QStringLiteral("tsumeBackToCollection")};
        QMap<QString, QRect> initial;
        for (const auto& name : fixedWidgets) initial.insert(name, rectInWindow(window.findChild<QWidget*>(name)));
        const QRect modeButton = rectInWindow(show);
        const QSize initialSize = window.size();
        view->installEventFilter(this);
        paintedBoardRects.clear();
        trackBoardLayout = true;
        for (int cycle = 0; cycle < 4; ++cycle) {
            QTest::mouseClick(show, Qt::LeftButton);
            QTRY_VERIFY(replay->available());
            QTest::mouseClick(last, Qt::LeftButton);
            QTest::qWait(30);
            QCOMPARE(rectInWindow(resume), modeButton);
            for (const auto& name : fixedWidgets)
                QVERIFY2(rectInWindow(window.findChild<QWidget*>(name)) == initial.value(name), qPrintable(name));
            QCOMPARE(window.size(), initialSize);
            QTest::mouseClick(resume, Qt::LeftButton);
            QTest::qWait(30);
            QCOMPARE(rectInWindow(show), modeButton);
            for (const auto& name : fixedWidgets)
                QVERIFY2(rectInWindow(window.findChild<QWidget*>(name)) == initial.value(name), qPrintable(name));
            QCOMPARE(window.size(), initialSize);
        }
        trackBoardLayout = false;
        QVERIFY(!paintedBoardRects.isEmpty());
        for (const QRect& rect : std::as_const(paintedBoardRects)) QCOMPARE(rect, initial.value(QStringLiteral("tsumeBoard")));
        dialog = nullptr;
    }
    void refutationAndProblemSwitch_data()
    {
        QTest::addColumn<int>("problemIndex");
        QTest::addColumn<QString>("move");
        QTest::addColumn<QString>("notice");
        QTest::newRow("nomate") << 2 << QStringLiteral("R*1i") << QStringLiteral("詰みを防がれ");
        QTest::newRow("too-long") << 3 << QStringLiteral("S*4b") << QStringLiteral("残り3手以内では詰みません");
    }
    void refutationAndProblemSwitch()
    {
        QFETCH(int, problemIndex);
        QFETCH(QString, move);
        QFETCH(QString, notice);
        TsumePlayDialog window;
        dialog = &window;
        window.show();

        auto* session = window.findChild<TsumeGameSession*>();
        connect(session, &TsumeGameSession::positionChanged, this, &TestTsumePlayGui::recordReply);
        window.setProblem(problems[problemIndex], problemIndex + 1, {}, nullptr, 5);
        window.setProblemNavigation(true, true); // 一覧から開いたときと同じ表示で撮影する
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        clickMove(move);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Failed);
        QVERIFY(replyTimer.isValid());
        // 応手後の盤面が反映されても通知はまだ出ず、GUIは操作可能なまま。
        auto* board = window.findChild<ShogiView*>()->board();
        QCOMPARE(board->position().boardSfen(), session->sfen().section(QLatin1Char(' '), 0, 0));
        QVERIFY(lastNotice.isEmpty());
        QTest::qWait(600);
        QVERIFY(lastNotice.isEmpty());
        QTRY_VERIFY(lastNotice.contains(notice));
        QVERIFY(noticeDelay >= 1000);
        session->undo();
        QCOMPARE(session->state(), TsumeGameSession::State::Ready);
        for (int i = 0; i < 20; ++i) window.setProblem(problems[i % 5], i % 5 + 1, {}, nullptr, 5);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->sfen(), problems[4].sfen);
        window.close();
        dialog = nullptr;
    }
    /// 31手詰の第35問で正解以外の初手（４三金-３三）を指すと、以前は判定時間の後に「判定が完了していません」になった。
    /// 玉方が詰みを防ぐ応手を指し、不正解の知らせが出る。一手戻して正解の手を指せば対局を続けられる。
    void longProblemWrongMoveIsRefuted()
    {
        QFile file(QStringLiteral(REPO "/data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeProgressStore store(data.path(), data.path());
        QVERIFY(store.open());
        store.setVerifiedCollection(contents, parsed);
        const auto& problem = parsed.problems[34];

        TsumePlayDialog window;
        dialog = &window;
        window.show();
        auto* session = window.findChild<TsumeGameSession*>();
        connect(session, &TsumeGameSession::positionChanged, this, &TestTsumePlayGui::recordReply);
        window.setProblem(problem, 35, {}, &store, 31);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        QElapsedTimer timer;
        timer.start();
        clickMove(QStringLiteral("4c3c"));
        QTRY_COMPARE_WITH_TIMEOUT(session->state(), TsumeGameSession::State::Failed, 20000);
        // 判定時間（この問題では31秒）を待たずに応手を指す
        QVERIFY2(timer.elapsed() < 4000, qPrintable(QString::number(timer.elapsed())));
        auto* board = window.findChild<ShogiView*>()->board();
        QCOMPARE(board->position().boardSfen(), session->sfen().section(QLatin1Char(' '), 0, 0));
        QVERIFY(session->sfen() != problem.sfen);
        QTRY_VERIFY(lastNotice.contains(QStringLiteral("詰みを防がれ")));
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-long-refutation.png"));

        // 一手戻して正解の ３五と を指すと、玉方が手順の応手を指して続けられる
        session->undo();
        QCOMPARE(session->sfen(), problem.sfen);
        lastNotice.clear();
        clickMove(problem.referenceMoves[0]);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->remainingPlies(), 29);
        QVERIFY(lastNotice.isEmpty());
        window.close();
        dialog = nullptr;
    }
    void pendingNoticeCancelled_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("undo") << QStringLiteral("undo");
        QTest::newRow("switch") << QStringLiteral("switch");
        QTest::newRow("close") << QStringLiteral("close");
        QTest::newRow("solution") << QStringLiteral("solution");
    }
    void pendingNoticeCancelled()
    {
        QFETCH(QString, action);
        TsumePlayDialog window;
        dialog = &window;
        window.show();

        auto* session = window.findChild<TsumeGameSession*>();
        window.setProblem(problems[2], 3, {}, nullptr, 5);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(session->play(QStringLiteral("R*1i")));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Failed);
        QVERIFY(lastNotice.isEmpty());
        if (action == QStringLiteral("undo")) session->undo();
        else if (action == QStringLiteral("switch")) window.setProblem(problems[0], 1, {}, nullptr, 5);
        else if (action == QStringLiteral("solution")) window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"))->click();
        else window.close();
        QTest::qWait(1200);
        QVERIFY(lastNotice.isEmpty());
        dialog = nullptr;
    }
    void solutionPlaybackAndResume()
    {
        QTemporaryDir data;
        TsumeProgressStore store(data.path(), data.path());
        QVERIFY(store.open());
        TsumePlayDialog window;
        dialog = &window;
        auto problem = problems[0];
        problem.referenceMoves.clear(); // 初期局面だけのファイルでも再生する。
        window.setProblem(problem, 1, {}, &store, 5);
        window.setProblemNavigation(true, true); // 一覧から開いたときと同じ表示で撮影する
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeSolutionReplay*>();
        auto* board = window.findChild<ShogiView*>()->board();
        auto* first = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionFirst"));
        auto* previous = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionPrevious"));
        auto* next = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionNext"));
        auto* last = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionLast"));
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        auto* showSolution = window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"));
        auto* restart = window.findChild<QPushButton*>(QStringLiteral("tsumeRestart"));
        auto* undo = window.findChild<QPushButton*>(QStringLiteral("tsumeUndo"));
        auto* stop = window.findChild<QPushButton*>(QStringLiteral("tsumeStop"));
        auto* retry = window.findChild<QPushButton*>(QStringLiteral("tsumeRetry"));
        auto* solutionMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        QVERIFY(solutionMoves);
        // 正解手順の帯の語（0 が開始局面、i が i 手目）
        const auto solutionWord = [solutionMoves](int index) {
            return solutionMoves->findChild<QAbstractButton*>(QStringLiteral("pvMove%1").arg(index));
        };
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(restart->isVisible() && undo->isVisible() && showSolution->isVisible());
        QVERIFY(!stop->isVisible() && !retry->isVisible());
        QVERIFY(!previous->isEnabled());
        QVERIFY(!resume->isEnabled());
        QVERIFY(!first->isVisible() && !next->isVisible() && !last->isVisible() && !resume->isVisible());
        QVERIFY(!solutionMoves->isVisible() && solutionMoves->strip()->positionCount() == 0);
        clickMove(QStringLiteral("3c5c+"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        const QString saved = session->sfen();
        auto* increase = window.findChild<QToolButton*>(QStringLiteral("tsumePlayFontIncrease"));
        auto* decrease = window.findChild<QToolButton*>(QStringLiteral("tsumePlayFontDecrease"));
        QVERIFY(increase && decrease);
        QTest::mouseClick(increase, Qt::LeftButton);
        QTest::mouseClick(increase, Qt::LeftButton);
        QTest::mouseClick(decrease, Qt::LeftButton);
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("tsumeStatus"))->font().pointSize(), 11);
        QCOMPARE(TsumeshogiSettings::tsumePlayFontSize(), 11);
        QCOMPARE(session->sfen(), saved);
        {
            TsumePlayDialog restored;
            QCOMPARE(restored.font().pointSize(), 11);
        }
        lastNotice.clear(); // 実着手時の成り選択は、再生中の通知とは分けて確認する。
        const auto id = TsumeCollection::positionId(problem.sfen);
        QTest::qWait(50); // 文字サイズ変更後のレイアウトで両モードを撮影する。
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-play-before-solution.png"));
        QSignalSpy movesPlayed(&window, &TsumePlayDialog::movePlayed);
        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTRY_VERIFY(replay->available());
        QCOMPARE(replay->currentPly(), 0);
        QVERIFY(!restart->isVisible() && !undo->isVisible() && !showSolution->isVisible());
        QVERIFY(!restart->isEnabled());
        QVERIFY(!stop->isVisible() && !retry->isVisible());
        QVERIFY(first->isVisible() && next->isVisible() && last->isVisible() && resume->isVisible());
        // 手順は1手1語の帯で出し、今の局面の語（始めは開始局面）を塗る
        QVERIFY(solutionMoves->isVisible());
        QCOMPARE(solutionMoves->strip()->positionCount(), 6);
        QCOMPARE(solutionWord(1)->text(), QStringLiteral("▲５三飛成(33)"));
        QVERIFY(solutionWord(0)->isChecked());
        QTRY_VERIFY(solutionWord(5)->isVisible());
        // 手順の文字は、帯（語の上でも）の右クリックのメニューでコピーする
        auto* copySolution = window.findChild<QAction*>(QStringLiteral("tsumeCopySolution"));
        QVERIFY(copySolution && copySolution->isEnabled());
        QApplication::clipboard()->clear();
        bool menuShown = false;
        QTimer::singleShot(300, &window, [&menuShown, copySolution] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            menuShown = menu && menu->actions().contains(copySolution);
            if (!menu) return;
            menu->setActiveAction(copySolution);
            QTest::keyClick(menu, Qt::Key_Return);
        });
        QContextMenuEvent rightClick(QContextMenuEvent::Mouse, QPoint(5, 5), solutionWord(2)->mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(solutionWord(2), &rightClick);   // メニューを閉じるまで戻らない
        QVERIFY(menuShown);
        QCOMPARE(replay->currentPly(), 0);   // 右クリックでは局面を移らない
        const QString copied = QApplication::clipboard()->text();
        QVERIFY2(copied.startsWith(QStringLiteral("▲５三飛成(33)")), qPrintable(copied));
        QCOMPARE(copied.count(QChar(u'▲')) + copied.count(QChar(u'△')), 5);
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 1);
        QVERIFY(solutionWord(1)->isChecked() && !solutionWord(0)->isChecked());
        QCOMPARE(session->sfen(), saved);
        shogi::Position expected;
        QVERIFY(expected.set_sfen(problem.sfen.toStdString(), true));
        QVERIFY(expected.apply_usi_move("3c5c+"));
        QCOMPARE(board->position().boardSfen(), QString::fromStdString(expected.to_sfen()).section(QLatin1Char(' '), 0, 0));
        clickMove(QStringLiteral("1c4c")); // 再生中の盤クリックでは対局も再生位置も進めない。
        QCOMPARE(session->sfen(), saved);
        QCOMPARE(replay->currentPly(), 1);
        QVERIFY(!window.findChild<QPushButton*>(QStringLiteral("tsumeUndo"))->isEnabled());
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 2); // 玉方の応手も1手として再生
        // 帯の手を押すと、その手を指した局面へ移る（対局は進めない）
        QTest::mouseClick(solutionWord(4), Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 4);
        QVERIFY(solutionWord(4)->isChecked() && !solutionWord(2)->isChecked());
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("tsumeSolutionStatus"))->text().contains(QStringLiteral("4 / 5")));
        for (int ply = 2; ply <= 4; ++ply) QVERIFY(expected.apply_usi_move(replay->moves().at(ply - 1).toStdString()));
        QCOMPARE(board->position().boardSfen(), QString::fromStdString(expected.to_sfen()).section(QLatin1Char(' '), 0, 0));
        QCOMPARE(session->sfen(), saved);
        QTest::mouseClick(solutionWord(2), Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 2);
        QVERIFY(solutionWord(2)->isChecked());
        QTest::mouseClick(previous, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 1);
        QTest::mouseClick(first, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 0);
        QVERIFY(solutionWord(0)->isChecked());
        QVERIFY(!first->isEnabled() && !previous->isEnabled());
        QCOMPARE(board->position().boardSfen(), problem.sfen.section(QLatin1Char(' '), 0, 0));
        QTest::mouseClick(last, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 5);
        QVERIFY(solutionWord(5)->isChecked());
        QVERIFY(!next->isEnabled() && !last->isEnabled());
        QVERIFY2(lastNotice.isEmpty(), qPrintable(lastNotice));
        QCOMPARE(movesPlayed.count(), 0); // 正解手順の再生は棋譜の再生と同じく駒音を鳴らさない
        QCOMPARE(store.progress(id).attempts, 1);
        QCOMPARE(store.progress(id).solves, 0);
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-solution.png"));
        QTest::mouseClick(resume, Qt::LeftButton);
        QVERIFY(!solutionMoves->isVisible() && solutionMoves->strip()->positionCount() == 0);
        QVERIFY(!solutionWord(0) && !copySolution->isEnabled());
        QVERIFY(!next->isVisible() && !resume->isVisible());
        QVERIFY(restart->isVisible() && undo->isVisible() && showSolution->isVisible());
        QVERIFY(restart->isEnabled() && showSolution->isEnabled());
        QVERIFY(!stop->isVisible() && !retry->isVisible());
        QCOMPARE(board->position().boardSfen(), saved.section(QLatin1Char(' '), 0, 0));
        QCOMPARE(session->remainingPlies(), 3);
        QVERIFY(window.findChild<QPushButton*>(QStringLiteral("tsumeUndo"))->isEnabled());
        clickMove(QStringLiteral("1c4c"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        clickMove(QStringLiteral("4c4d"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Solved);
        QCOMPARE(store.progress(id).solves, 1);
        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTest::mouseClick(last, Qt::LeftButton);
        QTest::mouseClick(resume, Qt::LeftButton);
        QTest::mouseClick(restart, Qt::LeftButton);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(store.progress(id).attempts, 2);
        QCOMPARE(store.progress(id).solves, 1);
        QVERIFY(!resume->isEnabled());
        QVERIFY(!solutionMoves->isVisible() && !next->isVisible());
        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 1);
        dialog = nullptr;
    }
    void problemNavigationButtons()
    {
        TsumePlayDialog window;
        dialog = &window;
        auto* previous = window.findChild<QPushButton*>(QStringLiteral("tsumePreviousProblem"));
        auto* next = window.findChild<QPushButton*>(QStringLiteral("tsumeNextProblem"));
        QVERIFY(previous && next);
        // 単独で開いた対局画面（一覧なし）では前後の問題へ移動できない。
        QVERIFY(!previous->isEnabled() && !next->isEnabled());
        QSignalSpy previousRequests(&window, &TsumePlayDialog::previousProblemRequested);
        QSignalSpy nextRequests(&window, &TsumePlayDialog::nextProblemRequested);
        window.setProblem(problems[0], 1, {}, nullptr, 5);
        window.setProblemNavigation(false, true);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(!previous->isEnabled() && next->isEnabled());
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(nextRequests.size(), 1);
        QVERIFY(previousRequests.isEmpty());
        // 問題の切替は一覧側が行うので、ボタンを押しただけでは対局は変わらない。
        auto* session = window.findChild<TsumeGameSession*>();
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->sfen(), problems[0].sfen);
        window.setProblemNavigation(true, false);
        QVERIFY(previous->isEnabled() && !next->isEnabled());
        QTest::mouseClick(previous, Qt::LeftButton);
        QCOMPARE(previousRequests.size(), 1);
        QCOMPARE(nextRequests.size(), 1);
        window.findChild<QSpinBox*>(QStringLiteral("tsumeTimeLimit"))->setValue(9);
        QCOMPARE(window.timeoutSec(), 9);
        dialog = nullptr;
    }
    void cancelPendingSolution()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, QStringLiteral(APP_BUILD "/tests/mock_tsume_engine"), nullptr, 5);
        window.show();
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeSolutionReplay*>();
        auto* stop = window.findChild<QPushButton*>(QStringLiteral("tsumeStop"));
        auto* retry = window.findChild<QPushButton*>(QStringLiteral("tsumeRetry"));
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        auto* view = window.findChild<ShogiView*>();
        const QRect initial = boardRectInWindow(view);
        view->installEventFilter(this);
        paintedBoardRects.clear();
        trackBoardLayout = true;
        qputenv("SHOGI_TEST_MATE_MODE", "slow");
        window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"))->click();
        QTest::qWait(100);
        QVERIFY(replay->loading());
        QVERIFY(stop->isVisible() && !retry->isVisible() && resume->isVisible());
        QTest::mouseClick(stop, Qt::LeftButton);
        QVERIFY(!replay->loading());
        QVERIFY(!stop->isVisible() && retry->isVisible() && resume->isVisible());
        QTest::mouseClick(retry, Qt::LeftButton);
        QTest::qWait(100);
        qunsetenv("SHOGI_TEST_MATE_MODE");
        QVERIFY(replay->loading());
        QVERIFY(stop->isVisible() && !retry->isVisible());
        QTest::mouseClick(resume, Qt::LeftButton);
        QVERIFY(!replay->loading());
        QVERIFY(!stop->isVisible() && !retry->isVisible() && !resume->isVisible());
        QTest::qWait(2100);
        auto* board = window.findChild<ShogiView*>()->board();
        QCOMPARE(board->position().boardSfen(), problems[0].sfen.section(QLatin1Char(' '), 0, 0));
        QCOMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(lastNotice.isEmpty());
        auto* solutionMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        QVERIFY(!solutionMoves->isVisible() && solutionMoves->strip()->positionCount() == 0);
        trackBoardLayout = false;
        // 局面は問題の初期局面のままなので、盤は描き直さなくてよい（変わった所だけを描き直す）。
        // 盤が動けば必ず描き直されるので、描き直したときの位置と最後の位置を確かめる。
        for (const QRect& rect : std::as_const(paintedBoardRects)) QCOMPARE(rect, initial);
        QCOMPARE(boardRectInWindow(view), initial);
        dialog = nullptr;
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir settings;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    qputenv("XDG_DATA_HOME", settings.path().toUtf8());
    qputenv("XDG_CACHE_HOME", settings.path().toUtf8());
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("TsumePlayGuiTest"));
    ApplicationFonts::initialize();
    TestTsumePlayGui test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_tsume_play_gui.moc"
