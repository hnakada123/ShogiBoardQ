/// @file tst_dock_drag.cpp
/// @brief 通常リサイズ可能な MainWindow 下でのドック着脱・盤面最小サイズ保護・統一通知キャプチャの回帰テスト

#include <QtTest>
#include <QDockWidget>
#include <QLayout>
#include <QMainWindow>
#include <QProxyStyle>
#include <QScreen>

#include "appnotice.h"
#include "appsettings.h"
#include "dialogutils.h"
#include "dockregistry.h"
#include "mainwindowappearancecontroller.h"
#include "notificationpresenter.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"

namespace {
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

    /// MainWindow は固定幅に縛られず、任意の幅にリサイズでき、盤面最小サイズは保証される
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
        s.appearance->onActionEnlargeBoardTriggered();
        QCoreApplication::processEvents();
        QTRY_COMPARE(s.window.centralWidget()->height(), s.view->sizeHint().height());
        QCOMPARE(s.record->height(), s.view->sizeHint().height());

        s.appearance->onActionShrinkBoardTriggered();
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
        s.appearance->onActionEnlargeBoardTriggered();
        const QSize afterEnlarge = s.window.centralWidget()->minimumSizeHint();
        QVERIFY(afterEnlarge.width() > before.width());
        QCOMPARE(afterEnlarge, s.view->sizeHint());

        s.appearance->onActionShrinkBoardTriggered();
        QCOMPARE(s.window.centralWidget()->minimumSizeHint(), s.view->sizeHint());
    }

    /// ウィンドウを小さくすると、盤はドックを残したまま収まる大きさへ縮み、広げると利用者が決めた大きさへ戻る。
    /// 縮んだ大きさは保存しない
    void boardShrinksToWindowAndComesBack()
    {
        AppSettings::squareSize.set(50);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        s.window.resize(s.window.minimumSizeHint() + QSize(40, 40));
        QTRY_COMPARE(s.view->squareSize(), 50);
        const QSize full = s.window.size();

        s.window.resize(full - QSize(0, 200));
        QTRY_VERIFY(s.view->squareSize() < 50);
        QCOMPARE(s.window.height(), full.height() - 200);
        QCOMPARE(s.window.centralWidget()->minimumSizeHint(), s.view->sizeHint());
        QVERIFY(s.window.centralWidget()->height() >= s.view->sizeHint().height());
        QVERIFY(s.thinking->height() >= s.thinking->minimumSizeHint().height());
        QVERIFY(s.record->width() >= s.record->minimumSizeHint().width());
        QCOMPARE(AppSettings::squareSize(), 50);
        // 1段大きい盤は入らない（空いた場所を使い切っている）
        const int shrunk = s.view->squareSize();
        QVERIFY(s.appearance->minimumWindowSizeFor(shrunk + 1).height() > s.window.height()
                || s.appearance->minimumWindowSizeFor(shrunk + 1).width() > s.window.width());

        s.window.resize(full);
        QTRY_COMPARE(s.view->squareSize(), 50);

        // いちばん小さいウィンドウでも、盤とドックは欠けない
        s.window.resize(1, 1);
        QTRY_COMPARE(s.window.size(), s.window.minimumSize());
        QVERIFY(s.view->squareSize() < 50);
        QVERIFY(s.window.centralWidget()->width() >= s.view->sizeHint().width());
        QVERIFY(s.window.centralWidget()->height() >= s.view->sizeHint().height());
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
        AppSettings::squareSize.set(50);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        s.window.resize(s.window.minimumSizeHint() + QSize(40, 40));
        QTRY_COMPARE(s.view->squareSize(), 50);
        const QSize full = s.window.size();

        // 盤のマスの大きさが変わる幅より細かく動かす（同じ大きさのままの回と、変わる回の両方を通る）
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

    /// 縮んでいる盤の横のドックを切り離しても盤を広げない（同じ場所へ戻せるように）
    void floatingDockKeepsShrunkBoard()
    {
        AppSettings::squareSize.set(50);
        Setup s;
        s.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s.window));
        s.window.resize(s.window.minimumSizeHint().width() - 150, 900);
        QTRY_VERIFY(s.view->squareSize() < 50);
        const int shrunk = s.view->squareSize();
        const QSize window = s.window.size();
        s.record->setFloating(true);
        QTest::qWait(50);
        QCOMPARE(s.view->squareSize(), shrunk);
        s.record->setFloating(false);
        QTest::qWait(50);
        QCOMPARE(s.window.size(), window);
        QCOMPARE(s.view->squareSize(), shrunk);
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
