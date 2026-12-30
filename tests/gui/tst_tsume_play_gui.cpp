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
#include <QFileDialog>
#include <QFileInfo>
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
#include <QTableView>
#include <QTranslator>
#include "tsumeanalysisservice.h"
#include "tsumelinereplay.h"
#include "kifuloadparser.h"
#include "tsumereplylistwindow.h"
#include "tsumereplysurvey.h"
#include "pvboarddialog.h"
#include "pvmovestrip.h"
#include "tsumeevaluationcache.h"
#include "tsumeprogressrepository.h"
#include "tsumecollection.h"
#include "tsumeplaydialog.h"
#include "tsumegamesession.h"
#include "tsumeshogisettings.h"
#include "shogiview.h"
#include "shogiboard.h"
#include "boardcoordinates.h"
#include "shogiviewhighlighting.h"
#include "applicationfonts.h"

class TestTsumePlayGui : public QObject
{
    Q_OBJECT
    QTimer dismissTimer;
    QString lastNotice;
    QString savePath;            ///< 保存のダイアログで選ぶファイル
    QString suggestedSaveName;   ///< 保存のダイアログが最初に出したファイル名
    int saveDialogTries = 0;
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
        const BoardLocation target = BoardCoordinates::locationFromSquare(square);
        QRect rect;
        for (int y = 0; y < view->height(); y += 4) {
            for (int x = 0; x < view->width(); x += 4) {
                if (view->locationAt({x, y}) == target) rect |= QRect(x, y, 1, 1);
            }
        }
        return rect;
    }

    /// 盤のクリックで手を指す。mover は駒を打つ側（打つ駒は、その側の駒台から取る）
    void clickMove(const QString& move, Turn mover = Turn::Black)
    {
        auto* view = dialog->findChild<ShogiView*>();
        const auto parsed = UsiMove::parse(move);
        QVERIFY(parsed);
        // 描画のマス矩形は盤の原点相対。入力変換を使って駒台も含む実座標を探す。
        for (const BoardLocation& target : {BoardCoordinates::fromLocation(*parsed, mover),
                                            BoardCoordinates::toLocation(*parsed)}) {
            QPoint pixel(-1, -1);
            for (int y = 0; y < view->height() && pixel.x() < 0; y += 4) {
                for (int x = 0; x < view->width(); x += 4) {
                    if (view->locationAt({x, y}) == target) { pixel = {x, y}; break; }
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
        promotionChoice = QStringLiteral("成る");
        promotionPreviewRect = {};
        promotionPreview = {};
        promotionSfen.clear();
    }
private:
    /// 盤の下の案内（正誤もここに出す。ダイアログは出さない）
    static QString statusOf(const TsumePlayDialog& window)
    {
        return window.findChild<QLabel*>(QStringLiteral("tsumeStatus"))->text();
    }
    /// 開いた保存のダイアログ（QFileDialog）で savePath を選ぶ。開くまで少し待つ
    void chooseSaveFile()
    {
        auto* fileDialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!fileDialog) {
            if (++saveDialogTries < 200) QTimer::singleShot(20, this, &TestTsumePlayGui::chooseSaveFile);
            return;
        }
        suggestedSaveName = QFileInfo(fileDialog->selectedFiles().value(0)).fileName();
        fileDialog->selectFile(savePath);
        static_cast<QDialog*>(fileDialog)->accept();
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
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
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
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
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
        // 正解も盤の下に出し、「次の問題」で続けられる（一覧の最後の問題では出さない）
        QVERIFY2(statusOf(window).contains(QStringLiteral("正解")), qPrintable(statusOf(window)));
        QVERIFY(lastNotice.isEmpty() || lastNotice == QStringLiteral("成りますか？"));
        auto* next = window.findChild<QPushButton*>(QStringLiteral("tsumeOutcomeNext"));
        QVERIFY(!next->isVisible());
        window.setProblemNavigation(false, true);
        QVERIFY(next->isVisible() && next->isDefault());
        QSignalSpy nextRequested(&window, &TsumePlayDialog::nextProblemRequested);
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(nextRequested.count(), 1);
        QCOMPARE(movesPlayed.count(), 5);
        dialog = nullptr;
    }
    // 自分の着手と玉方の応手で局面が替わっても、盤全体は描き直さず、変わった所だけを描き直す。
    // それでも画面は盤全体を描き直したときと一致する。
    void movesRepaintOnlyChangedSquares()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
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
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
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
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* view = window.findChild<ShogiView*>();
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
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
        window.setProblem(problems[problemIndex], problemIndex + 1, {}, nullptr, nullptr, 5);
        window.setProblemNavigation(true, true); // 一覧から開いたときと同じ表示で撮影する
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        clickMove(move);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Failed);
        // 玉方の応手を盤に出したまま、盤の下で知らせる（盤を隠すダイアログは出さない）
        auto* board = window.findChild<ShogiView*>()->board();
        QCOMPARE(board->position().boardSfen(), session->sfen().section(QLatin1Char(' '), 0, 0));
        QVERIFY2(statusOf(window).contains(notice), qPrintable(statusOf(window)));
        auto* undo = window.findChild<QPushButton*>(QStringLiteral("tsumeOutcomeUndo"));
        QVERIFY(undo->isVisible() && undo->isEnabled());
        QVERIFY(!window.findChild<QPushButton*>(QStringLiteral("tsumeOutcomeNext"))->isVisible());
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-refutation.png"));
        QVERIFY(lastNotice.isEmpty());
        QTest::mouseClick(undo, Qt::LeftButton);
        QVERIFY(!undo->isVisible());
        QCOMPARE(session->state(), TsumeGameSession::State::Ready);
        for (int i = 0; i < 20; ++i) window.setProblem(problems[i % 5], i % 5 + 1, {}, nullptr, nullptr, 5);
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
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());
        cache.setVerifiedCollection(contents, parsed);
        const auto& problem = parsed.problems[34];

        TsumePlayDialog window;
        dialog = &window;
        window.show();
        auto* session = window.findChild<TsumeGameSession*>();
        window.setProblem(problem, 35, {}, &cache, nullptr, 31);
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
        QVERIFY2(statusOf(window).contains(QStringLiteral("詰みを防がれ")), qPrintable(statusOf(window)));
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
    void outcomeClearedByNextAction_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("undo") << QStringLiteral("undo");
        QTest::newRow("switch") << QStringLiteral("switch");
        QTest::newRow("close") << QStringLiteral("close");
        QTest::newRow("solution") << QStringLiteral("solution");
    }
    void outcomeClearedByNextAction()
    {
        QFETCH(QString, action);
        TsumePlayDialog window;
        dialog = &window;
        window.show();

        auto* session = window.findChild<TsumeGameSession*>();
        window.setProblem(problems[2], 3, {}, nullptr, nullptr, 5);
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(session->play(QStringLiteral("R*1i")));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Failed);
        auto* undo = window.findChild<QPushButton*>(QStringLiteral("tsumeOutcomeUndo"));
        QVERIFY(undo->isVisible());
        if (action == QStringLiteral("undo")) session->undo();
        else if (action == QStringLiteral("switch")) window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
        else if (action == QStringLiteral("solution")) window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"))->click();
        else window.close();
        QVERIFY(!undo->isVisible());
        QVERIFY2(!statusOf(window).contains(QStringLiteral("防がれ")) || action == QStringLiteral("close"),
                 qPrintable(statusOf(window)));
        QVERIFY(lastNotice.isEmpty());
        dialog = nullptr;
    }
    void solutionPlaybackAndResume()
    {
        QTemporaryDir data;
        TsumeProgressRepository store(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(store.open() && cache.open());
        TsumePlayDialog window;
        dialog = &window;
        auto problem = problems[0];
        problem.referenceMoves.clear(); // 初期局面だけのファイルでも再生する。
        window.setProblem(problem, 1, {}, &cache, &store, 5);
        window.setProblemNavigation(true, true); // 一覧から開いたときと同じ表示で撮影する
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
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
        QCOMPARE(store.progress(id).attempts, 1); // 解き直しは、最初の1手を指すまで数えない
        QCOMPARE(store.progress(id).solves, 1);
        QVERIFY(!resume->isEnabled());
        QVERIFY(!solutionMoves->isVisible() && !next->isVisible());
        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 1);
        dialog = nullptr;
    }
    /// 正解手順の再生中に、玉方の手番の局面で別の応手を盤で指すと、その後の詰み手順（変化）を同じ盤と帯に出す。
    /// 31手詰の第34問の15手目 ▲１三成桂 に、正解手順は △同玉（あと15手）。△１五玉 は ▲２六成桂 までの1手詰
    void replyVariationOnSolution()
    {
        QFile file(QStringLiteral(REPO "/data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeProgressRepository store(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(store.open() && cache.open());
        cache.setVerifiedCollection(contents, parsed);
        const auto& problem = parsed.problems[33];
        QCOMPARE(problem.referenceMoves.at(14), QStringLiteral("1b1c"));

        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problem, 34, {}, &cache, &store, 31);
        window.setProblemNavigation(true, true); // 一覧から開いたときと同じ表示で撮影する
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
        auto* view = window.findChild<ShogiView*>();
        auto* board = view->board();
        auto* showSolution = window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"));
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        auto* next = window.findChild<QPushButton*>(QStringLiteral("tsumeSolutionNext"));
        auto* leave = window.findChild<QPushButton*>(QStringLiteral("tsumeLeaveVariation"));
        auto* examine = window.findChild<QPushButton*>(QStringLiteral("tsumeExamineReplies"));
        auto* lineStatus = window.findChild<QLabel*>(QStringLiteral("tsumeSolutionStatus"));
        auto* status = window.findChild<QLabel*>(QStringLiteral("tsumeStatus"));
        auto* lineMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        auto* mateLine = window.findChild<QPushButton*>(QStringLiteral("tsumeShowMateLine"));
        QVERIFY(leave && examine && lineMoves && mateLine);
        const auto mateWindows = [&window] { return window.findChildren<PvBoardDialog*>(QStringLiteral("tsumeMateLineWindow")); };
        const auto word = [lineMoves](int index) {
            return lineMoves->findChild<QAbstractButton*>(QStringLiteral("pvMove%1").arg(index));
        };
        const auto heading = [lineMoves] { return lineMoves->findChild<QLabel*>(QStringLiteral("pvMoveHeading")); };
        const auto boardAfter = [&problem](const QStringList& moves) {
            shogi::Position position;
            position.set_sfen(problem.sfen.toStdString(), true);
            for (const QString& move : moves) position.apply_usi_move(move.toStdString());
            return QString::fromStdString(position.to_sfen()).section(QLatin1Char(' '), 0, 0);
        };
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        const QRect boardRect = boardRectInWindow(view);
        // 手を指していない対局には、調べる応手が無い
        QVERIFY(examine->isVisible() && !examine->isEnabled());
        QVERIFY(!leave->isVisible());
        QSignalSpy movesPlayed(&window, &TsumePlayDialog::movePlayed);

        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTRY_VERIFY(replay->available());
        QVERIFY(leave->isVisible() && !leave->isEnabled());
        QVERIFY(!examine->isVisible());
        QVERIFY(!mateLine->isVisible());   // 別の応手の変化を出すまでは置かない
        // 開始局面は攻め方の手番なので、盤では指せない
        clickMove(problem.referenceMoves.at(0));
        QCOMPARE(replay->currentPly(), 0);
        // 15手目 ▲１三成桂 の局面は玉方の手番。別の応手を指せることを知らせる
        QTest::mouseClick(word(15), Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 15);
        QVERIFY2(status->text().contains(QStringLiteral("玉方の手番")), qPrintable(status->text()));
        QVERIFY(!heading());
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-reply-prompt.png"));

        clickMove(QStringLiteral("1d1e"));
        QTRY_VERIFY(replay->variation().has_value());
        QCOMPARE(movesPlayed.count(), 1);   // 自分で指した応手は駒音を鳴らす
        QCOMPARE(replay->currentPly(), 16);
        const QStringList variation = problem.referenceMoves.mid(0, 15)
                                      + QStringList{QStringLiteral("1d1e"), QStringLiteral("3f2f")};
        QCOMPARE(replay->moves(), variation);
        QCOMPARE(board->position().boardSfen(), boardAfter(variation.mid(0, 16)));
        // 帯は、分かれるまでの手＋「変化」の見出し＋応手＋詰みまでの手順
        QCOMPARE(lineMoves->strip()->positionCount(), 18);
        QVERIFY(heading());
        QCOMPARE(heading()->text(), QStringLiteral("変化"));
        QVERIFY(word(16)->isChecked());
        QVERIFY2(word(16)->text().startsWith(QStringLiteral("△１五玉")), qPrintable(word(16)->text()));
        QVERIFY2(word(17)->text().startsWith(QStringLiteral("▲２六成桂")), qPrintable(word(17)->text()));
        QVERIFY2(lineStatus->text().contains(QStringLiteral("変化")) && lineStatus->text().contains(QStringLiteral("16 / 17")),
                 qPrintable(lineStatus->text()));
        // 応手の後の手数を、正解手順の応手（いちばん長く粘る応手）の残りの手数と並べる
        QVERIFY2(status->text().contains(QStringLiteral("あと1手")) && status->text().contains(QStringLiteral("あと15手")),
                 qPrintable(status->text()));
        QVERIFY(leave->isEnabled());
        QVERIFY(mateLine->isVisible() && mateLine->isEnabled());
        QTest::qWait(50);
        // 「詰み手順を見る」を置いても盤は動かない
        QCOMPARE(boardRectInWindow(view), boardRect);
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-variation.png"));

        // 「詰み手順を見る」で、応手の後の局面から詰みまでを読み筋盤で開く（解いている盤と同じ向きと大きさ）
        QTest::mouseClick(mateLine, Qt::LeftButton);
        QCOMPARE(mateWindows().size(), 1);
        PvBoardDialog* mateWindow = mateWindows().constFirst();
        QVERIFY(QTest::qWaitForWindowExposed(mateWindow));
        QVERIFY2(mateWindow->windowTitle().startsWith(QStringLiteral("△１五玉")) && mateWindow->windowTitle().contains(QStringLiteral("詰み手順")),
                 qPrintable(mateWindow->windowTitle()));
        auto* mateStrip = mateWindow->findChild<PvMoveStrip*>();
        auto* mateView = mateWindow->findChild<ShogiView*>();
        QVERIFY(mateStrip && mateView);
        QCOMPARE(mateStrip->positionCount(), 2);   // 応手の後の局面＋▲２六成桂
        const auto mateWord = [mateStrip](int index) {
            return mateStrip->findChild<QAbstractButton*>(QStringLiteral("pvMove%1").arg(index));
        };
        QVERIFY2(mateWord(1)->text().startsWith(QStringLiteral("▲２六成桂")), qPrintable(mateWord(1)->text()));
        QCOMPARE(mateView->board()->position().boardSfen(), boardAfter(variation.mid(0, 16)));
        QCOMPARE(mateView->flipMode(), view->flipMode());
        QCOMPARE(mateView->squareSize(), view->squareSize());
        mateWindow->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-mate-line.png"));
        QTest::mouseClick(mateWord(1), Qt::LeftButton);
        QCOMPARE(mateView->board()->position().boardSfen(), boardAfter(variation));
        // 読み筋盤で局面を送っても、詰将棋の盤と手順は変わらない
        QCOMPARE(replay->currentPly(), 16);
        QCOMPARE(board->position().boardSfen(), boardAfter(variation.mid(0, 16)));
        QCOMPARE(movesPlayed.count(), 1);
        // 押し直すと、前のウィンドウを閉じて開き直す（開くのは1つだけ）
        QTest::mouseClick(mateLine, Qt::LeftButton);
        QTRY_COMPARE(mateWindows().size(), 1);
        QVERIFY(mateWindows().constFirst() != mateWindow);
        mateWindow = mateWindows().constFirst();
        QVERIFY(mateWindow->isVisible());

        // 変化の中も局面を送れる（駒音は鳴らさない）
        QTest::mouseClick(next, Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 17);
        QVERIFY(!next->isEnabled());
        QCOMPARE(board->position().boardSfen(), boardAfter(variation));
        QCOMPARE(movesPlayed.count(), 1);
        QVERIFY(mateLine->isEnabled());

        // 「元の手順に戻る」で、分かれた局面（15手目の後）に戻る。開いた読み筋盤はそのまま見られる
        QTest::mouseClick(leave, Qt::LeftButton);
        QVERIFY(!replay->variation());
        QVERIFY(!mateLine->isVisible());
        QVERIFY(mateWindow->isVisible());
        QCOMPARE(replay->currentPly(), 15);
        QTRY_VERIFY(!heading());
        QCOMPARE(lineMoves->strip()->positionCount(), 32);
        QVERIFY(word(15)->isChecked());
        QVERIFY(!leave->isEnabled());
        QVERIFY2(lineStatus->text().contains(QStringLiteral("正解手順")) && lineStatus->text().contains(QStringLiteral("15 / 31")),
                 qPrintable(lineStatus->text()));
        QCOMPARE(board->position().boardSfen(), boardAfter(problem.referenceMoves.mid(0, 15)));

        // 手順の応手を盤で指すと、探索せずに1手進む。攻め方の手番では指せない
        clickMove(QStringLiteral("1d1c"));
        QCOMPARE(replay->currentPly(), 16);
        QVERIFY(!replay->variation() && !replay->loading());
        QCOMPARE(movesPlayed.count(), 2);
        clickMove(problem.referenceMoves.at(16));
        QCOMPARE(replay->currentPly(), 16);
        QCOMPARE(movesPlayed.count(), 2);

        // 対局と記録は変えない
        QCOMPARE(session->sfen(), problem.sfen);
        const auto id = TsumeCollection::positionId(problem.sfen);
        QCOMPARE(store.progress(id).attempts, 0);
        QCOMPARE(store.progress(id).solves, 0);
        QVERIFY2(lastNotice.isEmpty(), qPrintable(lastNotice));
        // 対局に戻ると、読み筋盤も閉じる（対局中は手順を見せない）
        QTest::mouseClick(resume, Qt::LeftButton);
        QTRY_VERIFY(mateWindows().isEmpty());
        QCOMPARE(board->position().boardSfen(), problem.sfen.section(QLatin1Char(' '), 0, 0));
        QCOMPARE(lineMoves->strip()->positionCount(), 0);
        QTest::qWait(50);
        QCOMPARE(boardRectInWindow(view), boardRect);
        dialog = nullptr;
    }
    /// 対局中の「応手を調べる」は、正解手順を見せずに、対局で指した手順の上で玉方の別の応手を調べる
    void examineRepliesFromGame()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
        auto* view = window.findChild<ShogiView*>();
        auto* board = view->board();
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        auto* leave = window.findChild<QPushButton*>(QStringLiteral("tsumeLeaveVariation"));
        auto* examine = window.findChild<QPushButton*>(QStringLiteral("tsumeExamineReplies"));
        auto* lineStatus = window.findChild<QLabel*>(QStringLiteral("tsumeSolutionStatus"));
        auto* status = window.findChild<QLabel*>(QStringLiteral("tsumeStatus"));
        auto* lineMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(!examine->isEnabled());
        clickMove(QStringLiteral("3c5c+"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->moves().size(), 2);
        const QString saved = session->sfen();
        const QString savedStatus = status->text();
        QTest::qWait(50);
        const QRect boardRect = boardRectInWindow(view);
        QVERIFY(examine->isEnabled());
        QSignalSpy movesPlayed(&window, &TsumePlayDialog::movePlayed);

        // 対局で指した手順を出し、玉方が応手を選んだ局面（攻め方の1手目の後）から始める
        QTest::mouseClick(examine, Qt::LeftButton);
        QCOMPARE(replay->base(), TsumeLineReplay::Base::Game);
        QVERIFY(replay->available());
        QCOMPARE(replay->moves(), session->moves());
        QCOMPARE(replay->currentPly(), 1);
        QCOMPARE(lineMoves->strip()->positionCount(), 3);   // 正解手順（5手）は出さない
        QVERIFY2(lineStatus->text().contains(QStringLiteral("対局の手順")) && lineStatus->text().contains(QStringLiteral("1 / 2")),
                 qPrintable(lineStatus->text()));
        QVERIFY2(status->text().contains(QStringLiteral("玉方の手番")), qPrintable(status->text()));
        QVERIFY(!examine->isVisible() && resume->isVisible() && leave->isVisible() && !leave->isEnabled());
        shogi::Position expected;
        QVERIFY(expected.set_sfen(problems[0].sfen.toStdString(), true));
        QVERIFY(expected.apply_usi_move("3c5c+"));
        QCOMPARE(board->position().boardSfen(), QString::fromStdString(expected.to_sfen()).section(QLatin1Char(' '), 0, 0));

        // 玉方の △４五玉 の代わりに △３四玉 を指すと、▲４三龍 までの1手詰
        clickMove(QStringLiteral("4d3d"));
        QTRY_VERIFY(replay->variation().has_value());
        QVERIFY(replay->variation()->mate);
        QCOMPARE(replay->variation()->plies, 1);
        QCOMPARE(movesPlayed.count(), 1);
        QCOMPARE(lineMoves->strip()->positionCount(), 4);
        QVERIFY(lineMoves->findChild<QLabel*>(QStringLiteral("pvMoveHeading")));
        QVERIFY2(status->text().contains(QStringLiteral("あと1手")) && !status->text().contains(QStringLiteral("正解手順")),
                 qPrintable(status->text()));
        QVERIFY(leave->isEnabled());
        // 対局の手順から分かれた応手でも、詰み手順を読み筋盤で開ける
        auto* mateLine = window.findChild<QPushButton*>(QStringLiteral("tsumeShowMateLine"));
        QVERIFY(mateLine->isVisible() && mateLine->isEnabled());
        QTest::qWait(50);
        QCOMPARE(boardRectInWindow(view), boardRect);
        window.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-examine-replies.png"));
        QTest::mouseClick(mateLine, Qt::LeftButton);
        auto* mateWindow = window.findChild<PvBoardDialog*>(QStringLiteral("tsumeMateLineWindow"));
        QVERIFY(mateWindow && mateWindow->isVisible());
        QCOMPARE(mateWindow->findChild<PvMoveStrip*>()->positionCount(), 2);   // 応手の後の局面＋▲４三龍
        // 「棋譜をコピー」の本譜は対局の手順で、正解手順は書かない（対局中は正解手順を見せない）
        auto* copyKifu = window.findChild<QPushButton*>(QStringLiteral("tsumeCopyKifu"));
        QVERIFY(copyKifu->isVisible() && copyKifu->isEnabled());
        QTest::mouseClick(copyKifu, Qt::LeftButton);
        const KifuLoadResult copied = KifuLoadParser::parseText(QApplication::clipboard()->text());
        QVERIFY2(copied.success, qPrintable(copied.error));
        QCOMPARE(copied.record.mainline.usiMoves(), session->moves());
        QCOMPARE(copied.record.variations.size(), 1);
        QCOMPARE(copied.record.variations.first().startPly, 2);
        QCOMPARE(copied.record.variations.first().line.usiMoves().first(), QStringLiteral("4d3d"));
        QVERIFY2(status->text().contains(QStringLiteral("調べた変化: 1")), qPrintable(status->text()));

        // 対局に戻ると、調べる前の局面・残り手数・状態表示に戻る
        QTest::mouseClick(resume, Qt::LeftButton);
        QCOMPARE(board->position().boardSfen(), saved.section(QLatin1Char(' '), 0, 0));
        QCOMPARE(session->sfen(), saved);
        QCOMPARE(session->remainingPlies(), 3);
        QCOMPARE(status->text(), savedStatus);
        QCOMPARE(lineMoves->strip()->positionCount(), 0);
        QVERIFY(examine->isVisible() && examine->isEnabled());
        QTest::qWait(50);
        QCOMPARE(boardRectInWindow(view), boardRect);
        // 調べ直すと、対局の手順から始まる（前の変化は残らない）
        QTest::mouseClick(examine, Qt::LeftButton);
        QVERIFY(!replay->variation());
        QCOMPARE(replay->totalPlies(), 2);
        QTest::mouseClick(resume, Qt::LeftButton);
        // 続けて対局できる
        clickMove(QStringLiteral("1c4c"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QCOMPARE(session->remainingPlies(), 1);
        QVERIFY2(lastNotice.isEmpty() || lastNotice.contains(QStringLiteral("成りますか")), qPrintable(lastNotice));
        dialog = nullptr;
    }
    /// 「応手の一覧」: 玉方が指せる応手をすべて並べ、長く粘る順に詰みまでの手数と残る持ち駒を出す。行を押すと変化に入る。
    /// 5手詰の第36問の1手目 ▲９一飛打 の後: 正解手順の △８二玉 はあと3手、△８三玉 と7通りの合駒はあと1手
    void replyListWindow()
    {
        QFile file(QStringLiteral(REPO "/data/tsumeshogi/tsume_5ply_1000_20261001.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());
        cache.setVerifiedCollection(contents, parsed);
        const auto& problem = parsed.problems[35];
        QCOMPARE(problem.referenceMoves.mid(0, 2), (QStringList{QStringLiteral("R*9a"), QStringLiteral("9c8b")}));

        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problem, 36, {}, &cache, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
        auto* survey = window.findChild<TsumeReplySurvey*>();
        auto* view = window.findChild<ShogiView*>();
        auto* showSolution = window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution"));
        auto* resume = window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame"));
        auto* replyList = window.findChild<QPushButton*>(QStringLiteral("tsumeReplyList"));
        auto* mateLine = window.findChild<QPushButton*>(QStringLiteral("tsumeShowMateLine"));
        auto* status = window.findChild<QLabel*>(QStringLiteral("tsumeStatus"));
        auto* lineMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        QVERIFY(survey && replyList && lineMoves);
        const auto word = [lineMoves](int index) {
            return lineMoves->findChild<QAbstractButton*>(QStringLiteral("pvMove%1").arg(index));
        };
        const auto listWindows = [&window] { return window.findChildren<TsumeReplyListWindow*>(QStringLiteral("tsumeReplyListWindow")); };
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::qWait(50);
        const QRect boardRect = boardRectInWindow(view);
        QVERIFY(!replyList->isVisible());   // 対局中は出さない（手順を見せない）
        QSignalSpy movesPlayed(&window, &TsumePlayDialog::movePlayed);

        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTRY_VERIFY(replay->available());
        QVERIFY(replyList->isVisible() && replyList->isEnabled());
        QTest::mouseClick(word(1), Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 1);
        QVERIFY2(status->text().contains(QStringLiteral("応手の一覧")), qPrintable(status->text()));
        QTest::mouseClick(replyList, Qt::LeftButton);
        QCOMPARE(listWindows().size(), 1);
        TsumeReplyListWindow* list = listWindows().constFirst();
        QVERIFY(QTest::qWaitForWindowExposed(list));
        auto* table = list->findChild<QTableView*>(QStringLiteral("tsumeReplyListTable"));
        auto* heading = list->findChild<QLabel*>(QStringLiteral("tsumeReplyListHeading"));
        auto* listStatus = list->findChild<QLabel*>(QStringLiteral("tsumeReplyListStatus"));
        QVERIFY(table && heading && listStatus);
        QAbstractItemModel* model = table->model();
        const auto cell = [model](int row, int column) { return model->index(row, column).data().toString(); };
        const auto rowOf = [model](const QString& prefix) {
            for (int row = 0; row < model->rowCount(); ++row) {
                if (model->index(row, 0).data().toString().startsWith(prefix)) return row;
            }
            return -1;
        };
        QTRY_VERIFY_WITH_TIMEOUT(!survey->checking(), 30000);
        QTRY_COMPARE(model->rowCount(), 9);
        QVERIFY2(heading->text().contains(QStringLiteral("1手目")) && heading->text().contains(QStringLiteral("9通り")),
                 qPrintable(heading->text()));
        QVERIFY2(listStatus->text().contains(QStringLiteral("長く粘る")), qPrintable(listStatus->text()));
        // 正解手順の応手がいちばん長く粘る。同じ手数なら、詰んだときに持ち駒の残らない玉の移動を合駒より先に
        QVERIFY2(cell(0, 0).startsWith(QStringLiteral("△８二玉")), qPrintable(cell(0, 0)));
        QCOMPARE(cell(0, 1), QStringLiteral("あと3手で詰み"));
        QCOMPARE(cell(0, 2), QStringLiteral("なし"));
        QCOMPARE(cell(0, TsumeReplyListModel::Note), QStringLiteral("正解手順"));
        QVERIFY2(cell(1, 0).startsWith(QStringLiteral("△８三玉")), qPrintable(cell(1, 0)));
        QCOMPARE(cell(1, 1), QStringLiteral("あと1手で詰み"));
        QCOMPARE(cell(1, 2), QStringLiteral("なし"));
        for (int row = 2; row < 9; ++row) {
            QVERIFY2(cell(row, 0).startsWith(QStringLiteral("△９二")) && cell(row, 0).endsWith(QStringLiteral("打")), qPrintable(cell(row, 0)));
            QCOMPARE(cell(row, 1), QStringLiteral("あと1手で詰み"));
            QVERIFY2(cell(row, 2) != QStringLiteral("なし") && !cell(row, 2).isEmpty(), qPrintable(cell(row, 2)));
            QVERIFY(cell(row, TsumeReplyListModel::Note).isEmpty());
        }
        const int pawn = rowOf(QStringLiteral("△９二歩打"));
        QVERIFY(pawn >= 2);
        QCOMPARE(cell(pawn, 2), QStringLiteral("歩"));
        // 行のツールチップは詰み手順
        const QString toolTip = model->index(pawn, 0).data(Qt::ToolTipRole).toString();
        QVERIFY2(toolTip.contains(QStringLiteral("詰み手順")) && toolTip.contains(QStringLiteral("同飛")), qPrintable(toolTip));
        // 盤に出している応手（正解手順の △８二玉）の行を選んでおく
        QCOMPARE(table->currentIndex().row(), 0);
        QCOMPARE(boardRectInWindow(view), boardRect);
        list->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/tsume-reply-list.png"));

        // 行を押すと、その応手の変化に入る。一覧で確かめた結果を使うので、確かめ直さない（駒音も鳴らさない）
        const auto clickRow = [table](int row) {
            const QRect rect = table->visualRect(table->model()->index(row, 0));
            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, rect.center());
        };
        clickRow(pawn);
        QVERIFY(!replay->loading());
        QVERIFY(replay->variation() && replay->variation()->mate);
        QCOMPARE(replay->variation()->replyPly, 1);
        QCOMPARE(replay->variation()->plies, 1);
        QCOMPARE(replay->currentPly(), 2);
        QCOMPARE(replay->moves().at(1), QStringLiteral("P*9b"));
        QCOMPARE(movesPlayed.count(), 0);
        QVERIFY2(status->text().contains(QStringLiteral("あと1手")) && status->text().contains(QStringLiteral("あと3手")),
                 qPrintable(status->text()));
        QVERIFY(mateLine->isVisible() && mateLine->isEnabled());
        // 一覧は分かれた局面の応手のまま。押した応手を「表示中」として選ぶ
        QCOMPARE(model->rowCount(), 9);
        const int shownRow = rowOf(QStringLiteral("△９二歩打"));
        QCOMPARE(table->currentIndex().row(), shownRow);
        QCOMPARE(cell(shownRow, TsumeReplyListModel::Note), QStringLiteral("表示中"));
        QCOMPARE(cell(0, TsumeReplyListModel::Note), QStringLiteral("正解手順"));
        // 同じ行をもう一度押しても何も変えない
        clickRow(shownRow);
        QCOMPARE(replay->currentPly(), 2);
        QVERIFY(replay->variation().has_value());
        // どの行にも「盤面」のボタン（盤の印）を出し、押せることを文では知らせない
        for (int row = 0; row < 9; ++row) QCOMPARE(cell(row, TsumeReplyListModel::Board), QStringLiteral("盤面"));
        QVERIFY2(!listStatus->text().contains(QStringLiteral("行を押すと")), qPrintable(listStatus->text()));
        // 正解手順の応手の行の「盤面」のボタンを押すと、元の手順に戻る
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {},
                          table->visualRect(model->index(0, TsumeReplyListModel::Board)).center());
        QVERIFY(!replay->variation());
        QCOMPARE(replay->currentPly(), 2);
        QCOMPARE(replay->moves(), problem.referenceMoves);

        // 攻め方の手番の開始局面では、並べる応手が無い
        QTest::mouseClick(word(0), Qt::LeftButton);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY2(listStatus->text().contains(QStringLiteral("攻め方が指した後")), qPrintable(listStatus->text()));
        // 一覧で確かめた応手は、盤で指しても確かめ直さない（盤で指した応手は駒音を鳴らす）
        QTest::mouseClick(word(1), Qt::LeftButton);
        QCOMPARE(model->rowCount(), 9);
        clickMove(QStringLiteral("9c8c"), Turn::White);
        QVERIFY(!replay->loading());
        QVERIFY(replay->variation() && replay->variation()->mate);
        QCOMPARE(replay->variation()->plies, 1);
        QCOMPARE(movesPlayed.count(), 1);
        QCOMPARE(table->currentIndex().row(), 1);
        QTest::qWait(50);
        QCOMPARE(boardRectInWindow(view), boardRect);

        // 「棋譜をコピー」: 正解手順を本譜に、調べた2つの変化（△９二歩打・△８三玉）を2手目の変化にした KIF。
        // 変化の応手には結果のコメントを付け、詰んだ手順は「詰み」で終える。本体の「棋譜貼り付け」と同じ読み込みで読める
        auto* copyKifu = window.findChild<QPushButton*>(QStringLiteral("tsumeCopyKifu"));
        QVERIFY(copyKifu->isVisible() && copyKifu->isEnabled());
        QTest::mouseClick(copyKifu, Qt::LeftButton);
        const QString kifu = QApplication::clipboard()->text();
        QVERIFY2(kifu.contains(QStringLiteral("表題：詰将棋 第36問（5手詰）")) && kifu.contains(QStringLiteral("先手：攻め方"))
                     && kifu.contains(QStringLiteral("後手：玉方")),
                 qPrintable(kifu));
        const KifuLoadResult copied = KifuLoadParser::parseText(kifu);
        QVERIFY2(copied.success, qPrintable(copied.error));
        QCOMPARE(copied.record.mainline.usiMoves(), problem.referenceMoves);
        QCOMPARE(copied.record.mainline.terminal()->terminal, TerminalType::Checkmate);
        QCOMPARE(copied.record.variations.size(), 2);
        QStringList replies;
        for (const KifVariation& branch : copied.record.variations) {
            QCOMPARE(branch.startPly, 2);
            replies.append(branch.line.usiMoves().first());
            QCOMPARE(branch.line.entries.first().comment.trimmed(), QStringLiteral("この応手の後、あと1手で詰み"));
            QCOMPARE(branch.line.terminal()->terminal, TerminalType::Checkmate);
        }
        QCOMPARE(replies, (QStringList{QStringLiteral("P*9b"), QStringLiteral("9c8c")}));
        QVERIFY2(status->text().contains(QStringLiteral("棋譜をコピーしました")) && status->text().contains(QStringLiteral("調べた変化: 2")),
                 qPrintable(status->text()));
        QCOMPARE(boardRectInWindow(view), boardRect);

        // 「棋譜を保存…」: 同じ棋譜を、本体の「名前を付けて保存」と同じダイアログでファイルに保存する（画面は閉じない）
        auto* saveKifu = window.findChild<QPushButton*>(QStringLiteral("tsumeSaveKifu"));
        QVERIFY(saveKifu->isVisible() && saveKifu->isEnabled());
        QTemporaryDir saveDir;
        savePath = saveDir.filePath(QStringLiteral("examined.kifu"));
        suggestedSaveName.clear();
        saveDialogTries = 0;
        QTimer::singleShot(0, this, &TestTsumePlayGui::chooseSaveFile);
        QTest::mouseClick(saveKifu, Qt::LeftButton);
        QCOMPARE(suggestedSaveName, QStringLiteral("詰将棋_第36問_5手詰.kifu"));
        QVERIFY(QFileInfo::exists(savePath));
        const KifuLoadResult saved = KifuLoadParser::parseFile(savePath);
        QVERIFY2(saved.success, qPrintable(saved.error));
        QCOMPARE(saved.record.mainline.usiMoves(), problem.referenceMoves);
        QCOMPARE(saved.record.variations.size(), 2);
        QCOMPARE(saved.record.variations.first().line.entries.first().comment.trimmed(),
                 QStringLiteral("この応手の後、あと1手で詰み"));
        QVERIFY2(status->text().contains(QStringLiteral("棋譜を保存しました")) && status->text().contains(QStringLiteral("調べた変化: 2"))
                     && status->text().contains(QStringLiteral("examined.kifu")),
                 qPrintable(status->text()));
        QVERIFY(window.isVisible());
        QCOMPARE(boardRectInWindow(view), boardRect);

        // 対局に戻ると閉じる（対局中は手順を見せない）。開き直すと、覚えた結果ですぐに並べる
        QTest::mouseClick(resume, Qt::LeftButton);
        QTRY_VERIFY(listWindows().isEmpty());
        QVERIFY(!survey->checking());
        QVERIFY(!copyKifu->isVisible());   // 対局中は棋譜をコピー・保存できない
        QVERIFY(!saveKifu->isVisible());
        QTest::mouseClick(showSolution, Qt::LeftButton);
        QTRY_VERIFY(replay->available());
        QTest::mouseClick(word(1), Qt::LeftButton);
        QTest::mouseClick(replyList, Qt::LeftButton);
        QCOMPARE(listWindows().size(), 1);
        QVERIFY(!survey->checking());
        QCOMPARE(listWindows().constFirst()->findChild<QTableView*>()->model()->rowCount(), 9);
        // 閉じるボタンで閉じると、確かめるのもやめる
        QTest::mouseClick(listWindows().constFirst()->findChild<QPushButton*>(QStringLiteral("tsumeReplyListClose")), Qt::LeftButton);
        QTRY_VERIFY(listWindows().isEmpty());
        // 対局と記録は変えない
        QCOMPARE(session->sfen(), problem.sfen);
        QVERIFY2(lastNotice.isEmpty(), qPrintable(lastNotice));
        dialog = nullptr;
    }
    void reviewButtonsKeepMinimumWidth_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<int>("fontSize");
        for (const char* language : {"ja_JP", "en", "zh_CN", "zh_TW"}) {
            for (const int fontSize : {10, 24}) QTest::addRow("%s-%d", language, fontSize) << QString::fromLatin1(language) << fontSize;
        }
    }
    /// 「詰み手順を見る」「応手の一覧」（盤の上）・「棋譜をコピー」（最下段）の場所を足しても、画面の最小の幅は4言語とも変わらない
    /// （再生の操作欄に「応手の一覧」を置くと、英語の画面の最小の幅が広がった）
    void reviewButtonsKeepMinimumWidth()
    {
        QFETCH(QString, language);
        QFETCH(int, fontSize);
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(APP_BUILD "/ShogiBoardQ_") + language + ".qm"));
        qApp->installTranslator(&translator);
        TsumeshogiSettings::tsumePlayFontSize.set(fontSize);
        QList<int> widths;
        for (const bool withSlots : {true, false}) {
            TsumePlayDialog window;
            if (!withSlots) {
                // 表示する前にボタンの幅を0にして、ボタンを置く前の配置で測る（置いた行がどこでも、その行が縮む）
                for (const char* name : {"tsumeShowMateLine", "tsumeReplyList", "tsumeCopyKifu", "tsumeSaveKifu",
                                         "tsumeHint", "tsumeHintClear"})
                    window.findChild<QPushButton*>(QLatin1String(name))->setFixedSize(0, 0);
            }
            window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            widths.append(window.minimumSizeHint().width());
        }
        qApp->removeTranslator(&translator);
        QCOMPARE(widths.at(0), widths.at(1));
    }
    /// 正解手順と同じ手数で詰む応手には、詰んだときに攻め方に残る持ち駒を並べて出す
    void equalLengthReplyShowsPiecesLeft()
    {
        QFile file(QStringLiteral(REPO "/data/tsumeshogi/tsume_5ply_1000_20261001.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto parsed = TsumeCollection::parse(QString::fromUtf8(file.readAll()));
        // 5手詰の第1問の3手目 ▲７四馬 の後: 正解手順の △９三玉 も △９五玉 も、あと1手で詰み、持ち駒は残らない
        TsumeProblem same = parsed.problems[0];
        // ▲６三角成 の後: 正解手順の △７一玉 は ▲９一龍 まで（飛・銀が残る）、△８二玉 は ▲８一飛打 まで（銀が残る）
        TsumeProblem different;
        different.sfen = QStringLiteral("1k7/4B4/9/+R8/9/9/9/9/9 b RS 1");
        struct Case { TsumeProblem problem; int ply; QString reply; QString expected; };
        const QList<Case> cases = {
            {same, 3, QStringLiteral("8d9e"), QStringLiteral("持ち駒も同じ（なし）")},
            {different, 1, QStringLiteral("8a8b"), QStringLiteral("この変化が 銀、正解手順が 飛 銀")},
        };
        for (const Case& test : cases) {
            TsumePlayDialog window;
            dialog = &window;
            window.setProblem(test.problem, 1, {}, nullptr, nullptr, 5);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto* session = window.findChild<TsumeGameSession*>();
            auto* replay = window.findChild<TsumeLineReplay*>();
            auto* view = window.findChild<ShogiView*>();
            auto* status = window.findChild<QLabel*>(QStringLiteral("tsumeStatus"));
            QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
            QTest::qWait(50);
            const QRect boardRect = boardRectInWindow(view);
            QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution")), Qt::LeftButton);
            QTRY_VERIFY(replay->available());
            QCOMPARE(replay->totalPlies(), test.ply + 2);
            replay->seek(test.ply);
            clickMove(test.reply, Turn::White);
            QTRY_VERIFY(replay->variation().has_value());
            QCOMPARE(replay->variation()->plies, 1);
            QVERIFY2(status->text().contains(QStringLiteral("と応じても")) && status->text().contains(test.expected),
                     qPrintable(status->text()));
            QTest::qWait(50);
            QCOMPARE(boardRectInWindow(view), boardRect);
            dialog = nullptr;
        }
    }
    /// 「ヒント」: 詰ませるために指す駒を光らせる。「ヒント解除」か、指すと光るのをやめる。手順の再生中は出さない
    void hintGlowsThePieceToMove()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* view = window.findChild<ShogiView*>();
        auto* status = window.findChild<QLabel*>(QStringLiteral("tsumeStatus"));
        auto* hint = window.findChild<QPushButton*>(QStringLiteral("tsumeHint"));
        auto* clear = window.findChild<QPushButton*>(QStringLiteral("tsumeHintClear"));
        const auto glowing = [view] {
            QList<QPoint> result;
            for (const BoardLocation& loc : view->highlighting()->highlights(BoardHighlightLayer::Hint)) {
                result.append(BoardCoordinates::squareFromLocation(loc));
            }
            return result;
        };
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(hint->isVisible() && hint->isEnabled() && !clear->isVisible());
        QTest::qWait(50);
        const QRect boardRect = boardRectInWindow(view);

        // 1手目 ▲５三龍（3c5c+）で動かす３三の龍が光る。光っている間は「ヒント解除」
        QCOMPARE(problems[0].referenceMoves.at(0), QStringLiteral("3c5c+"));
        QTest::mouseClick(hint, Qt::LeftButton);
        QTRY_COMPARE(glowing(), (QList<QPoint>{QPoint(3, 3)}));
        QVERIFY(clear->isVisible() && !hint->isVisible());
        QVERIFY2(status->text().contains(QStringLiteral("ヒント: 光っている駒を動かします")), qPrintable(status->text()));
        // 光っている間は明るさを往復させるが、描き直すのは光っているマスだけ
        view->installEventFilter(this);
        const QRect hintSquare = view->locationRect(BoardLocation::board(3, 3));
        largestBoardRepaint = 0;
        trackBoardRepaint = true;
        QTest::qWait(400);
        QVERIFY(largestBoardRepaint > 0);
        QVERIFY2(largestBoardRepaint <= qint64(hintSquare.width()) * hintSquare.height(),
                 qPrintable(QString::number(largestBoardRepaint)));
        QTest::mouseClick(clear, Qt::LeftButton);
        QVERIFY(glowing().isEmpty());
        // やめたら描き直しも止まる
        QTest::qWait(100);
        largestBoardRepaint = 0;
        QTest::qWait(300);
        trackBoardRepaint = false;
        view->removeEventFilter(this);
        QCOMPARE(largestBoardRepaint, qint64(0));
        QVERIFY(hint->isVisible() && !clear->isVisible());
        QVERIFY(!status->text().contains(QStringLiteral("ヒント")));

        // 指すと、玉方の応手を待たずに光るのをやめる。次の手番でまた使える
        QTest::mouseClick(hint, Qt::LeftButton);
        QTRY_VERIFY(!glowing().isEmpty());
        clickMove(problems[0].referenceMoves.at(0));
        QVERIFY(glowing().isEmpty());
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QVERIFY(glowing().isEmpty() && hint->isVisible());
        const std::optional<UsiMove> third = UsiMove::parse(session->moves().size() == 2 ? problems[0].referenceMoves.at(2) : QString());
        QVERIFY(third);
        QTest::mouseClick(hint, Qt::LeftButton);
        QTRY_COMPARE(glowing(), (QList<QPoint>{BoardCoordinates::fromSquare(*third, Turn::Black)}));

        // 手順の再生ではヒントを出さない（対局に戻っても前のヒントは出さない）。切り替えで盤は動かない
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution")), Qt::LeftButton);
        QVERIFY(glowing().isEmpty());
        QVERIFY(!hint->isVisible() && !clear->isVisible());
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeReturnToGame")), Qt::LeftButton);
        QVERIFY(glowing().isEmpty() && hint->isVisible());
        QTest::qWait(50);
        QCOMPARE(boardRectInWindow(view), boardRect);
        dialog = nullptr;

        // 駒を打つ手は、攻め方の駒台の駒が光る（5手詰の第36問の ▲９一飛打）
        QFile file(QStringLiteral(REPO "/data/tsumeshogi/tsume_5ply_1000_20261001.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const TsumeProblem drop = TsumeCollection::parse(QString::fromUtf8(file.readAll())).problems[35];
        TsumePlayDialog dropWindow;
        dialog = &dropWindow;
        dropWindow.setProblem(drop, 36, {}, nullptr, nullptr, 5);
        dropWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dropWindow));
        auto* dropSession = dropWindow.findChild<TsumeGameSession*>();
        auto* dropView = dropWindow.findChild<ShogiView*>();
        QTRY_COMPARE(dropSession->state(), TsumeGameSession::State::Ready);
        QTest::mouseClick(dropWindow.findChild<QPushButton*>(QStringLiteral("tsumeHint")), Qt::LeftButton);
        const std::optional<UsiMove> rook = UsiMove::parse(QStringLiteral("R*9a"));
        QTRY_COMPARE(dropView->highlighting()->highlights(BoardHighlightLayer::Hint),
                     (QList<BoardLocation>{BoardCoordinates::fromLocation(*rook, Turn::Black)}));
        const QString dropStatus = dropWindow.findChild<QLabel*>(QStringLiteral("tsumeStatus"))->text();
        QVERIFY2(dropStatus.contains(QStringLiteral("ヒント: 光っている持ち駒を打ちます")), qPrintable(dropStatus));
        dialog = nullptr;
    }
    /// 玉方の合駒（持ち駒を打つ応手）も、玉方の駒台から盤で指せる
    void replyByDropFromDefenderStand()
    {
        TsumePlayDialog window;
        dialog = &window;
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
        auto* lineMoves = window.findChild<PvMoveStripArea*>(QStringLiteral("tsumeSolutionMoves"));
        QTRY_COMPARE(session->state(), TsumeGameSession::State::Ready);
        QTest::mouseClick(window.findChild<QPushButton*>(QStringLiteral("tsumeShowSolution")), Qt::LeftButton);
        QTRY_VERIFY(replay->available());
        // 3手目 ▲４三龍 の後は玉方の手番。正解手順の △４四歩打 の代わりに、香を合駒に打つ
        QTest::mouseClick(lineMoves->findChild<QAbstractButton*>(QStringLiteral("pvMove3")), Qt::LeftButton);
        QCOMPARE(replay->currentPly(), 3);
        QCOMPARE(replay->moves().at(3), QStringLiteral("P*4d"));
        QVERIFY(replay->canBranch());
        clickMove(QStringLiteral("L*4d"), Turn::White);
        QTRY_VERIFY(replay->variation().has_value());
        QVERIFY(replay->variation()->mate);
        QCOMPARE(replay->variation()->plies, 1);
        QCOMPARE(replay->moves().at(3), QStringLiteral("L*4d"));
        QCOMPARE(replay->currentPly(), 4);
        QCOMPARE(session->sfen(), problems[0].sfen);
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
        window.setProblem(problems[0], 1, {}, nullptr, nullptr, 5);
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
        window.setProblem(problems[0], 1, QStringLiteral(APP_BUILD "/tests/mock_tsume_engine"), nullptr, nullptr, 5);
        window.show();
        auto* session = window.findChild<TsumeGameSession*>();
        auto* replay = window.findChild<TsumeLineReplay*>();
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
        // 判定エンジンは問題の判定で起動したまま使い回す。模擬エンジンは環境変数を起動のときだけ読むので、
        // 一度終わらせて、正解手順の確認で応答の遅いエンジンを起動させる
        window.findChild<TsumeAnalysisService*>()->cancelAll();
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
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("TsumePlayGuiTest"));
    ApplicationFonts::initialize();
    TestTsumePlayGui test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_tsume_play_gui.moc"
