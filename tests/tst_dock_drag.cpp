/// @file tst_dock_drag.cpp
/// @brief 通常リサイズ可能な MainWindow 下でのドック着脱・盤面最小サイズ保護・統一通知キャプチャの回帰テスト

#include <QStyle>
#include <QtTest>
#include <QDockWidget>
#include <QLayout>
#include <QMainWindow>
#include <QProxyStyle>
#include <QScreen>

#include "appnotice.h"
#include "appsettings.h"
#include "boardresizegrip.h"
#include "dialogutils.h"
#include "dockregistry.h"
#include "mainwindowappearancecontroller.h"
#include "notificationpresenter.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"

namespace {
/// 試験の画面に、ドックと一緒に余裕を持って入るマスの大きさ（拡大も縮小も試せる）
constexpr int kSquare = 40;

/// 部品のアニメーションの長さを決めるスタイル（0 はアニメーションなし。KDE の Breeze や Fusion はあり）。
/// アニメーションのあるスタイルでは、QMainWindow は同じ位置への配置のやり直しを省くので、
/// 配置の外で中央の部品やドックの大きさを変えると元に戻らない
class AnimationStyle : public QProxyStyle
{
public:
    explicit AnimationStyle(int duration) : QProxyStyle(QStringLiteral("fusion")), m_duration(duration) {}
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* returnData) const override
    {
        if (hint == SH_Widget_Animation_Duration) return m_duration;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

private:
    const int m_duration;
};
} // namespace

class TestDockDrag : public QObject
{
    Q_OBJECT

private:
    using Id = DockRegistry::DockId;

    struct Setup {
        ShogiBoard board;
        QMainWindow window;
        ShogiView* view = new ShogiView;
        MainWindowAppearanceController* appearance = placeBoard();
        DockRegistry* registry = createDocks(&window);
        QDockWidget* record = registry->dock(Id::Record);
        QDockWidget* thinking = registry->dock(Id::Thinking);

    private:
        /// 盤を主画面の中央に置く
        MainWindowAppearanceController* placeBoard()
        {
            window.setDockNestingEnabled(true);
            auto* central = new QWidget;
            window.setCentralWidget(central);
            board.setSfen(SfenUtils::hirateSfen());
            view->setBoard(&board);
            MainWindowAppearanceController::Deps ad;
            ad.window = &window;
            ad.centralWidget = central;
            ad.shogiView = view;
            return new MainWindowAppearanceController(ad, &window);
        }

        static DockRegistry* createDocks(QMainWindow* window)
        {
            auto* registry = new DockRegistry(window, nullptr, window);
            DockRegistry::Contents contents{};
            auto* recordContent = new QWidget(window);
            recordContent->setMinimumSize(320, 200);
            auto* thinkingContent = new QWidget(window);
            thinkingContent->setMinimumSize(100, 100);
            contents.at(static_cast<std::size_t>(Id::Record)) = recordContent;
            contents.at(static_cast<std::size_t>(Id::Thinking)) = thinkingContent;
            registry->createAll(contents);
            return registry;
        }
    };

private slots:
    /// 起動したときのウィンドウは画面に収まり、覚えておくマスの大きさは変えない。低い画面でだけドックを詰めて並べる
    void startupLayoutFitsScreen()
    {
        const QSize screen = QGuiApplication::primaryScreen()->availableSize();
        for (const int square : {20, 50, 150}) {
            AppSettings::squareSize.set(square);
            Setup s;
            const auto layout = s.appearance->startupLayout();
            QVERIFY(layout.windowSize.width() <= screen.width());
            QVERIFY(layout.windowSize.height() <= screen.height());
            const int acceptable = qMin(square, 45);
            // 詰めずに開くのは、盤をほぼ標準の大きさで出せるとき
            QVERIFY(layout.compactDocks || s.appearance->minimumWindowSizeFor(acceptable).height() <= screen.height());
            QVERIFY(layout.narrowRecord || !layout.compactDocks);
            s.appearance->openAt(layout);
            QCOMPARE(AppSettings::squareSize(), square);
            s.appearance->saveWindowSize();
            QCOMPARE(AppSettings::mainWindowSize(), s.window.size());
        }
        AppSettings::squareSize.set(50);
    }

    /// 主画面は任意の幅に広げられ、盤の領域は盤の大きさより小さくならない
    void mainWindowIsFreelyResizableWhileProtectingBoardMinimumSize()
    {
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));

        // 固定幅が外れており、最大幅は制限されない
        QCOMPARE(s.window.maximumWidth(), QWIDGETSIZE_MAX);
        QCOMPARE(s.window.centralWidget()->maximumWidth(), QWIDGETSIZE_MAX);
        QCOMPARE(s.window.centralWidget()->minimumSizeHint(), s.view->sizeHint());

        // 広い幅へ自由にリサイズできる
        const int wide = s.window.minimumSizeHint().width() + 260;
        s.window.resize(wide, 900);
        QTRY_COMPARE(s.window.width(), wide);
        QVERIFY(s.window.centralWidget()->width() >= s.view->sizeHint().width());
        QCOMPARE(s.window.centralWidget()->height(), s.view->sizeHint().height());
    }

    /// ウィンドウの高さを伸ばしても盤の上下に余白ができず、下段の思考ドックだけが伸びる
    void verticalResizeExpandsBottomDockWithoutBoardMargins()
    {
        Setup s;
        s.window.resize(1100, 760);
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        QCoreApplication::processEvents();

        const int boardHeight = s.view->sizeHint().height();
        QCOMPARE(s.window.centralWidget()->height(), boardHeight);
        QCOMPARE(s.view->geometry().top(), 0);
        QCOMPARE(s.record->height(), boardHeight);
        const int thinkingHeightBefore = s.thinking->height();

        // ウィンドウ下部を下に広げる → 盤の高さと棋譜ドックの高さは変わらず、思考ドックだけが伸びる
        constexpr int kDelta = 260;
        s.window.resize(s.window.width(), s.window.height() + kDelta);
        QTRY_COMPARE(s.thinking->height(), thinkingHeightBefore + kDelta);
        QCOMPARE(s.window.centralWidget()->height(), boardHeight);
        QCOMPARE(s.view->geometry().top(), 0);
        QCOMPARE(s.view->geometry().bottom() + 1, boardHeight);
        QCOMPARE(s.record->height(), boardHeight);

        // ウィンドウを元に戻す → 盤の高さは維持され、思考ドックだけが縮む
        s.window.resize(s.window.width(), s.window.height() - kDelta);
        QTRY_COMPARE(s.thinking->height(), thinkingHeightBefore);
        QCOMPARE(s.window.centralWidget()->height(), boardHeight);
        QCOMPARE(s.record->height(), boardHeight);

        // 盤を拡大・縮小しても中央の高さは新しい盤の高さに一致し、上下に余白を残さない
        s.view->enlargeBoard();
        QCoreApplication::processEvents();
        QTRY_COMPARE(s.window.centralWidget()->height(), s.view->sizeHint().height());
        QCOMPARE(s.record->height(), s.view->sizeHint().height());

        s.view->reduceBoard();
        QCoreApplication::processEvents();
        QTRY_COMPARE(s.window.centralWidget()->height(), boardHeight);
        QCOMPARE(s.record->height(), boardHeight);

        // 下段ドックを浮動化して再び下段へ戻しても、盤の上下に余白が残らない
        s.thinking->setFloating(true);
        QCoreApplication::processEvents();
        QVERIFY(s.window.centralWidget()->height() >= boardHeight);

        s.thinking->setFloating(false);
        s.window.addDockWidget(Qt::BottomDockWidgetArea, s.thinking);
        QCoreApplication::processEvents();
        QTRY_COMPARE(s.window.centralWidget()->height(), boardHeight);
        QCOMPARE(s.record->height(), boardHeight);
    }

    /// 浮動化したドックを右・下エリアへ再ドッキングしても最小サイズと配置が壊れない
    void floatingDockCanRedockToRightAndBottom()
    {
        Setup s;
        s.window.resize(1280, 900);
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));

        s.record->setFloating(true);
        QVERIFY(s.record->isFloating());

        s.record->setFloating(false);
        s.window.addDockWidget(Qt::RightDockWidgetArea, s.record);
        QVERIFY(!s.record->isFloating());
        QCOMPARE(s.window.dockWidgetArea(s.record), Qt::RightDockWidgetArea);

        s.window.addDockWidget(Qt::BottomDockWidgetArea, s.thinking);
        QCOMPARE(s.window.dockWidgetArea(s.thinking), Qt::BottomDockWidgetArea);
        QCOMPARE(s.window.centralWidget()->minimumSizeHint(), s.view->sizeHint());
    }

    /// 盤面を拡大・縮小するとセントラルの最小サイズも追従する
    void boardZoomUpdatesCentralMinimumSize()
    {
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));

        const QSize before = s.window.centralWidget()->minimumSizeHint();
        s.view->enlargeBoard();
        const QSize afterEnlarge = s.window.centralWidget()->minimumSizeHint();
        QVERIFY(afterEnlarge.width() > before.width());
        QCOMPARE(afterEnlarge, s.view->sizeHint());

        s.view->reduceBoard();
        QCOMPARE(s.window.centralWidget()->minimumSizeHint(), s.view->sizeHint());
    }

    /// ウィンドウの大きさを変えても、盤の大きさは変わらない。盤と最小の大きさのドックが入る大きさより小さくはできない
    void windowResizeKeepsBoardSize()
    {
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        QCOMPARE(s.view->squareSize(), kSquare);
        const QSize board = s.view->size();
        const QSize smallest = s.appearance->minimumWindowSizeFor(kSquare);
        QCOMPARE(s.window.minimumSize(), smallest);

        const QList<QSize> sizes{smallest + QSize(300, 200), smallest + QSize(10, 10), smallest + QSize(0, 400),
                                 smallest + QSize(400, 0), QSize(1, 1)};
        for (const QSize& size : sizes) {
            s.window.resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(s.window.size(), size.expandedTo(smallest));
            QCOMPARE(s.view->size(), board);
            QCOMPARE(s.view->squareSize(), kSquare);
            QVERIFY(s.window.centralWidget()->rect().contains(s.view->geometry()));
            QVERIFY(s.record->width() >= s.record->minimumSizeHint().width());
            QVERIFY(s.thinking->height() >= s.thinking->minimumSizeHint().height());
        }
        QCOMPARE(AppSettings::squareSize(), kSquare);
    }

    /// 盤の右下の角をドラッグすると、角がポインタに付いてくるように盤が拡大・縮小する。大きさは離したときに保存する
    void draggingCornerResizesBoard()
    {
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        // 左右に余白がある（盤が中央の領域の真ん中に浮いている）ときも角が付いてくる
        s.window.resize(s.window.minimumSize() + QSize(200, 60));
        QCoreApplication::processEvents();
        auto* grip = s.view->findChild<BoardResizeGrip*>();
        QVERIFY(grip && grip->isVisible());
        const auto corner = [&s] { return s.view->mapToGlobal(QPoint(s.view->width(), s.view->height())); };
        const auto atCorner = [&s, grip] { return grip->geometry().bottomRight() == s.view->rect().bottomRight(); };
        QVERIFY(atCorner());

        // つかんだだけでは変わらない
        const QPoint start = corner();
        const QPoint grab(5, 5);
        const QPoint offset = start - grip->mapToGlobal(grab);
        const auto dragTo = [&](const QPoint& target) {
            QTest::mouseMove(grip, grip->mapFromGlobal(target - offset));
            QCoreApplication::processEvents();
        };
        QTest::mousePress(grip, Qt::LeftButton, Qt::NoModifier, grab);
        dragTo(start);
        QCOMPARE(s.view->squareSize(), kSquare);

        // 1段の差は、盤の幅・高さで十数ピクセル。角とポインタのずれはそれより小さい
        for (const QPoint& move : {QPoint(-20, -40), QPoint(-60, -100), QPoint(-20, -40), QPoint(25, 45)}) {
            dragTo(start + move);
            const QPoint gap = corner() - (start + move);
            QVERIFY2(gap.manhattanLength() <= 20, qPrintable(QStringLiteral("%1,%2").arg(gap.x()).arg(gap.y())));
            QVERIFY(move.y() < 0 ? s.view->squareSize() < kSquare : s.view->squareSize() > kSquare);
            QVERIFY(atCorner());
            QCOMPARE(AppSettings::squareSize(), kSquare);
        }
        const int enlarged = s.view->squareSize();
        QTest::mouseRelease(grip, Qt::LeftButton, Qt::NoModifier, grab);
        QCOMPARE(s.view->squareSize(), enlarged);
        QCOMPARE(AppSettings::squareSize(), enlarged);

        // 離した後は、ポインタを動かしても変わらない
        QTest::mouseMove(grip, QPoint(-80, -80));
        QCOMPARE(s.view->squareSize(), enlarged);
        AppSettings::squareSize.set(50);
    }

    /// 角を画面の外まで持っていっても、ウィンドウが画面に入る大きさで止まる
    void draggingCornerStopsAtScreen()
    {
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        const QSize screen = s.window.screen()->availableSize();
        auto* grip = s.view->findChild<BoardResizeGrip*>();
        QVERIFY(grip);
        QTest::mousePress(grip, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        for (int i = 0; i < 3; ++i) {
            QTest::mouseMove(grip, QPoint(3000 + i, 3000));
            QCoreApplication::processEvents();
        }
        QTest::mouseRelease(grip, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        const int largest = s.view->squareSize();
        QVERIFY(largest > kSquare);
        QVERIFY(s.window.width() <= screen.width() && s.window.height() <= screen.height());
        // もう1段大きくすると、題名の分（offscreen の枠は 0 なので、アプリは題名の高さを見込む）を足して画面に入らない
        const int title = s.window.style()->pixelMetric(QStyle::PM_TitleBarHeight);
        const QSize next = s.appearance->minimumWindowSizeFor(largest + 1);
        QVERIFY(next.width() > screen.width() || next.height() + title > screen.height());
        QCOMPARE(AppSettings::squareSize(), largest);
        AppSettings::squareSize.set(50);
    }

    /// ドックと合わせて画面に入らない間だけ盤を小さくして出し、入るようになれば利用者が決めた大きさに戻す
    void boardYieldsToDocksOnlyWhenScreenIsFull()
    {
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.appearance->fitBoardToScreen(); // アプリと同じく、表示の前に1回呼ぶ
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        QCOMPARE(s.view->squareSize(), kSquare);
        const QSize screen = s.window.screen()->availableSize();
        QWidget* content = s.thinking->widget();
        const int normal = content->minimumHeight();
        // ドックの最小の高さが伸びて、盤と合わせると画面より 30 高くなる
        content->setMinimumHeight(screen.height() - s.appearance->minimumWindowSizeFor(kSquare).height() + normal + 30);
        QTRY_VERIFY(s.view->squareSize() < kSquare);
        QVERIFY(s.window.height() <= screen.height());
        QCOMPARE(AppSettings::squareSize(), kSquare);

        // 場所を取っていたドックを閉じる
        s.thinking->hide();
        QTRY_COMPARE(s.view->squareSize(), kSquare);
        AppSettings::squareSize.set(50);
    }

    void boardStaysBesideDocksWhileResizing_data()
    {
        QTest::addColumn<int>("animationDuration");
        QTest::newRow("no animation") << 0;
        QTest::newRow("animation") << 200;
    }
    /// ウィンドウの角をドラッグして少しずつ大きさを変えても、盤は棋譜と思考のドックに重ならず、空いた所の真ん中にある
    void boardStaysBesideDocksWhileResizing()
    {
        QFETCH(int, animationDuration);
        // setStyle もスタイルをアプリの持ち物にするが、clang-tidy には分からず、リークと数える。先に親を決めておく
        auto* style = new AnimationStyle(animationDuration);
        style->setParent(qApp);
        QApplication::setStyle(style);
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        s.window.resize(s.window.minimumSize() + QSize(210, 210));
        QCoreApplication::processEvents();
        const QSize full = s.window.size();

        QList<QSize> steps;
        for (int cut = 7; cut <= 210; cut += 7) steps.append(full - QSize(cut, cut));
        for (int cut = 210; cut >= 0; cut -= 7) steps.append(full - QSize(cut, cut));
        steps << full - QSize(200, 200) << full << full - QSize(0, 200) << full - QSize(200, 0) << full;
        for (const QSize& size : std::as_const(steps)) {
            s.window.resize(size);
            QCoreApplication::processEvents();
            const QRect area = s.window.centralWidget()->geometry();
            const QRect board = s.view->geometry().translated(area.topLeft());
            const QString where = QStringLiteral("window %1x%2, area %3x%4, board %5,%6 %7x%8, record x %9, thinking y %10")
                                      .arg(size.width()).arg(size.height()).arg(area.width()).arg(area.height())
                                      .arg(board.x()).arg(board.y()).arg(board.width()).arg(board.height())
                                      .arg(s.record->x()).arg(s.thinking->y());
            QCOMPARE(s.window.size(), size);
            QVERIFY2(board.size() == s.view->sizeHint(), qPrintable(where));
            QVERIFY2(area.contains(board), qPrintable(where));
            QVERIFY2(!area.intersects(s.record->geometry()), qPrintable(where));
            QVERIFY2(!area.intersects(s.thinking->geometry()), qPrintable(where));
            QVERIFY2(qAbs(board.center().x() - area.center().x()) <= 1, qPrintable(where));
            QVERIFY2(qAbs(board.center().y() - area.center().y()) <= 1, qPrintable(where));
        }
    }

    /// 画面に入らずに縮んでいる盤の横のドックを切り離しても盤を広げない（同じ場所へ戻せるように）
    void floatingDockKeepsShrunkBoard()
    {
        AppSettings::squareSize.set(kSquare);
        Setup s;
        s.appearance->fitBoardToScreen();
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        const QSize screen = s.window.screen()->availableSize();
        QWidget* content = s.record->widget();
        content->setMinimumWidth(screen.width() - s.appearance->minimumWindowSizeFor(kSquare).width()
                                 + content->minimumWidth() + 30);
        QTRY_VERIFY(s.view->squareSize() < kSquare);
        const int shrunk = s.view->squareSize();
        const QSize window = s.window.size();
        s.record->setFloating(true);
        QTest::qWait(50);
        QCOMPARE(s.view->squareSize(), shrunk);
        s.record->setFloating(false);
        QTest::qWait(50);
        QCOMPARE(s.window.size(), window);
        QCOMPARE(s.view->squareSize(), shrunk);
        AppSettings::squareSize.set(50);
    }

    /// DialogUtils と NotificationPresenter が共通の AppNotice::ScopedCapture を通る
    void dialogUtilsAndNotificationPresenterShareScopedCapture()
    {
        NotificationPresenter::ScopedCapture capture;
        DialogUtils::information(nullptr, QStringLiteral("Info"), QStringLiteral("dialog-info"));
        DialogUtils::warning(nullptr, QStringLiteral("Warn"), QStringLiteral("dialog-warn"));
        DialogUtils::critical(nullptr, QStringLiteral("Err"), QStringLiteral("dialog-err"));
        QMessageBox* modeless = DialogUtils::createNoticeBox(
            nullptr, QMessageBox::Warning, QStringLiteral("Modeless"), QStringLiteral("dialog-modeless"));
        QCOMPARE(modeless, nullptr);
        NotificationPresenter::information(nullptr, QStringLiteral("NP"), QStringLiteral("np-info"));
        NotificationPresenter::critical(nullptr, QStringLiteral("NP"), QStringLiteral("np-err"));

        QCOMPARE(capture.notices(),
                 QStringList({QStringLiteral("dialog-info"), QStringLiteral("dialog-warn"),
                              QStringLiteral("dialog-modeless"), QStringLiteral("np-info")}));
        QCOMPARE(capture.errors(), QStringList({QStringLiteral("dialog-err"), QStringLiteral("np-err")}));
    }
};

QTEST_MAIN(TestDockDrag)
#include "tst_dock_drag.moc"
