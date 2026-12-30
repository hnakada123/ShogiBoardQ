/// @file tst_dock_layout.cpp
/// @brief ドックの表（DockRegistry）とレイアウトマネージャーのテスト

#include <QtTest>
#include <QAction>
#include <QCheckBox>
#include <QDropEvent>
#include <QLabel>
#include <QMainWindow>
#include <QDockWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QTabBar>
#include <QToolButton>
#include <QStandardPaths>
#include <QFile>
#include <QWindow>

#include "drag_event_helper.h"
#include "docklayoutmanager.h"
#include "dockregistry.h"
#include "docksettings.h"
#include "settingscommon.h"
#include <QSettings>

class TestDockLayout : public QObject
{
    Q_OBJECT

private:
    using Id = DockRegistry::DockId;

    /// テスト用の QMainWindow と、棋譜・思考・評価値グラフの3つのドック
    struct TestSetup {
        QMainWindow mainWindow;
        DockRegistry* registry = createDocks(&mainWindow);
        QDockWidget* dock1 = registry->dock(Id::Record);     ///< 棋譜（右）
        QDockWidget* dock2 = registry->dock(Id::Thinking);   ///< 思考（下）
        QDockWidget* dock3 = registry->dock(Id::EvalChart);  ///< 評価値グラフ（下。思考のタブに重なる）
        DockLayoutManager* manager = new DockLayoutManager(&mainWindow, registry, nullptr, &mainWindow);

        static DockRegistry* createDocks(QMainWindow* window)
        {
            auto* registry = new DockRegistry(window, nullptr, window);
            DockRegistry::Contents contents{};
            for (Id id : {Id::Record, Id::Thinking, Id::EvalChart})
                contents.at(static_cast<std::size_t>(id)) = new QWidget(window);
            registry->createAll(contents);
            return registry;
        }
    };

    /// すべてのドックを作った QMainWindow
    struct FullSetup {
        QMainWindow window;
        DockRegistry* registry = createDocks(&window);

        static DockRegistry* createDocks(QMainWindow* window)
        {
            window->setCentralWidget(new QWidget(window));
            auto* registry = new DockRegistry(window, nullptr, window);
            DockRegistry::Contents contents{};
            for (auto& content : contents) content = new QWidget(window);
            registry->createAll(contents);
            return registry;
        }

        /// 思考のドックを含む下段のタブの題名（current には前面のタブ）
        QStringList bottomTabs(QString* current = nullptr) const
        {
            QStringList tabs;
            const QString thinking = DockRegistry::title(Id::Thinking);
            const auto bars = window.findChildren<QTabBar*>();
            for (QTabBar* bar : bars) {
                QStringList texts;
                for (int i = 0; i < bar->count(); ++i) texts << bar->tabText(i);
                if (!texts.contains(thinking)) continue;
                tabs = texts;
                if (current) *current = bar->tabText(bar->currentIndex());
            }
            return tabs;
        }
    };

    /// 表の下段のドックの題名（表の順。hidden も含めるなら includeHidden）
    static QStringList bottomTitles(bool includeHidden)
    {
        QStringList titles;
        for (const auto& spec : DockRegistry::specs())
            if (spec.area == Qt::BottomDockWidgetArea && (includeHidden || spec.defaultVisible))
                titles << DockRegistry::title(spec.id);
        return titles;
    }

private slots:
    void initTestCase();
    void cleanupTestCase();
    void cleanup();

    // ドックの作成テスト
    void createAll_createsOnlyGivenDocks();
    void createAll_restoresSavedStateOfEveryDock();
    void createAll_matchesDefaultArrangement();
    void floatingDocks_allowIndependentWindows_data();
    void floatingDocks_allowIndependentWindows();
    void floatingDock_mainWindowCanBeRaised();

    // ロック状態テスト
    void setDocksLocked_true_disablesMovement();
    void setDocksLocked_false_enablesMovement();
    void setDocksLocked_onlyAffectsRegistryDocks();
    void setDocksLocked_floatingDock_movesWithoutRedocking();
    void setDocksLocked_mainWindow_rejectsInternalDockDrag();
    void perDockLock_syncsWithGlobalActionAndPersists();
    void floatingDock_lockToggle_keepsCheckBoxPosition();

    // レイアウト保存・復元テスト
    void restoreLayout_existingName_succeeds();
    void layoutNames_withSeparatorsRoundTrip();
    void restoreStartupLayoutIfSet_restoresLayout();
    void restoreStartupLayoutIfSet_noLayoutSet_noEffect();
    void resetToDefault_restoresInitialState();
    void resetToDefault_resetsAnalysisResults();
    void resetToDefault_matchesStartupArrangement();
    void compactArrangement_movesBottomDocksToRightColumn();
    void setDocksLocked_persistsState();
    void saveDockStates_persistsState();
};

void TestDockLayout::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QString path = SettingsCommon::settingsFilePath();
    QFile::remove(path);
}

void TestDockLayout::cleanupTestCase()
{
    QString path = SettingsCommon::settingsFilePath();
    QFile::remove(path);
}

void TestDockLayout::cleanup()
{
    QSettings& s = SettingsCommon::openSettings();
    s.remove(QStringLiteral("CustomDockLayouts"));
    s.remove(QStringLiteral("DockLayout"));
    s.remove(QStringLiteral("Dock"));
    for (const auto& spec : DockRegistry::specs()) s.remove(QString::fromLatin1(spec.settingsGroup));
    s.sync();
}

// --- ドック登録テスト ---

void TestDockLayout::createAll_createsOnlyGivenDocks()
{
    TestSetup setup;
    QCOMPARE(setup.registry->docks(), QList<QDockWidget*>({setup.dock1, setup.dock2, setup.dock3}));
    QVERIFY(!setup.registry->dock(Id::Menu));
    QCOMPARE(setup.dock1->objectName(), QStringLiteral("RecordPaneDock"));
    QCOMPARE(setup.dock2->windowTitle(), DockRegistry::title(Id::Thinking));
    QCOMPARE(setup.mainWindow.dockWidgetArea(setup.dock1), Qt::RightDockWidgetArea);
    QCOMPARE(setup.mainWindow.dockWidgetArea(setup.dock3), Qt::BottomDockWidgetArea);
    // ドックの中身は直接配置される
    QVERIFY(setup.dock2->widget() != nullptr);
    QVERIFY(setup.dock3->widget() != nullptr);

    // ロック操作は作ったドックすべてに効く
    setup.manager->setDocksLocked(true);
    for (QDockWidget* dock : {setup.dock1, setup.dock2, setup.dock3})
        QCOMPARE(dock->features(), QDockWidget::DockWidgetClosable);
}

/// 浮動・表示・位置は、下段のパネルも含めてすべてのドックで保存して戻す
void TestDockLayout::createAll_restoresSavedStateOfEveryDock()
{
    {
        TestSetup setup;
        setup.mainWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));
        setup.dock2->hide();
        setup.dock3->setFloating(true);
        setup.registry->saveStates();
    }
    const DockSettings::DockState thinking = DockSettings::dockState(QStringLiteral("ThinkingDock"), true);
    QVERIFY(!thinking.visible);
    QVERIFY(DockSettings::dockState(QStringLiteral("EvalChartDock"), true).floating);

    TestSetup restored;
    restored.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&restored.mainWindow));
    QVERIFY(restored.dock2->isHidden());
    QVERIFY(restored.dock3->isFloating());
    QCOMPARE(restored.dock3->windowType(), Qt::Window);
    QVERIFY(!restored.dock3->windowHandle()->transientParent());
    QVERIFY(restored.dock1->isVisible());
}

/// 起動時の配置は「レイアウトを元に戻す」と同じ（どちらも表から作る）
void TestDockLayout::createAll_matchesDefaultArrangement()
{
    FullSetup setup;
    setup.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.window));
    QString current;
    QCOMPARE(setup.bottomTabs(&current), bottomTitles(false));
    QCOMPARE(current, DockRegistry::title(Id::Thinking));
    QVERIFY(setup.registry->dock(Id::Menu)->isHidden());
    QCOMPARE(setup.window.dockWidgetArea(setup.registry->dock(Id::Menu)), Qt::RightDockWidgetArea);
}

void TestDockLayout::floatingDocks_allowIndependentWindows_data()
{
    QTest::addColumn<int>("dockId");
    QTest::addColumn<bool>("initiallyVisible");
    for (const auto& spec : DockRegistry::specs()) {
        QTest::newRow(spec.objectName) << static_cast<int>(spec.id) << true;
        const QByteArray hiddenName = QByteArray(spec.objectName) + "-hidden";
        QTest::newRow(hiddenName.constData()) << static_cast<int>(spec.id) << false;
    }
}

/// 全タブで、切り離し・再表示・再結合後も本体より手前に固定されない。
void TestDockLayout::floatingDocks_allowIndependentWindows()
{
    QFETCH(int, dockId);
    QFETCH(bool, initiallyVisible);
    FullSetup setup;
    setup.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.window));
    QDockWidget* dock = setup.registry->dock(static_cast<Id>(dockId));
    dock->setVisible(initiallyVisible);
    dock->setFloating(true);
    QCOMPARE(dock->isVisible(), initiallyVisible);
    dock->show();

    for (int cycle = 0; cycle < 2; ++cycle) {
        QVERIFY(dock->isFloating());
        QVERIFY(dock->isVisible());
        QCOMPARE(dock->windowType(), Qt::Window);
        QVERIFY(!dock->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QVERIFY(dock->windowHandle());
        QVERIFY(!dock->windowHandle()->transientParent());
        // Qt の所有関係は維持し、ドックを閉じてもアプリの終了条件にしない。
        QCOMPARE(dock->parentWidget(), &setup.window);
        QVERIFY(!dock->testAttribute(Qt::WA_QuitOnClose));
        // 本体の中の部品（盤・ほかのドック）を、OS のウィンドウに作り替えない
        QVERIFY(!dock->testAttribute(Qt::WA_NativeWindow));
        QVERIFY(!setup.window.centralWidget()->testAttribute(Qt::WA_NativeWindow));
        QVERIFY(!setup.window.centralWidget()->internalWinId());
        for (const auto& spec : DockRegistry::specs()) {
            const QDockWidget* other = setup.registry->dock(spec.id);
            if (other == dock || other->isFloating()) continue;
            QVERIFY(!other->testAttribute(Qt::WA_NativeWindow));
            QVERIFY(!other->internalWinId());
        }
        dock->setGeometry(80, 100, 360, 260);
        const QRect geometry = dock->geometry();
        QVERIFY(dock->close());
        QVERIFY(!dock->toggleViewAction()->isChecked());
        dock->toggleViewAction()->trigger();
        QVERIFY(dock->isVisible());
        QCOMPARE(dock->geometry(), geometry);
        QVERIFY(!dock->windowHandle()->transientParent());

        // Qt は浮動状態の再適用でもウィンドウ属性を設定し直す。
        dock->setFloating(true);
        QCOMPARE(dock->windowType(), Qt::Window);
        QVERIFY(!dock->windowHandle()->transientParent());
        dock->setFloating(false);
        QVERIFY(!dock->isFloating());
        QCOMPARE(setup.window.dockWidgetArea(dock), DockRegistry::spec(static_cast<Id>(dockId)).area);
        dock->setFloating(true);
    }
}

/// OS のウィンドウ管理でも、本体と切り離したタブを交互に前面へ出せる。
void TestDockLayout::floatingDock_mainWindowCanBeRaised()
{
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")
        || QGuiApplication::platformName() == QStringLiteral("minimal"))
        QSKIP("Requires a window system with stacking support");

    TestSetup setup;
    setup.mainWindow.resize(640, 480);
    setup.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));
    setup.dock3->setFloating(true);
    setup.dock3->setGeometry(QRect(setup.mainWindow.mapToGlobal(QPoint(100, 100)), QSize(300, 240)));
    QVERIFY(QTest::qWaitForWindowExposed(setup.dock3));
    const QPoint overlap = setup.dock3->mapToGlobal(QPoint(100, 100));
    for (QWidget* window : {static_cast<QWidget*>(setup.dock3), static_cast<QWidget*>(&setup.mainWindow),
                            static_cast<QWidget*>(setup.dock3), static_cast<QWidget*>(&setup.mainWindow)}) {
        window->raise();
        window->activateWindow();
        QTRY_COMPARE(QGuiApplication::topLevelAt(overlap), window->windowHandle());
    }
}

// --- ロック状態テスト ---

void TestDockLayout::setDocksLocked_true_disablesMovement()
{
    TestSetup setup;

    setup.manager->setDocksLocked(true);

    // ロック時: Closable のみ許可
    const auto expectedFeatures = QDockWidget::DockWidgetClosable;
    QCOMPARE(setup.dock1->features(), expectedFeatures);
    QCOMPARE(setup.dock2->features(), expectedFeatures);

    // ロック時: ドッキングエリア禁止
    QCOMPARE(setup.dock1->allowedAreas(), Qt::NoDockWidgetArea);
    QCOMPARE(setup.dock2->allowedAreas(), Qt::NoDockWidgetArea);
}

void TestDockLayout::setDocksLocked_false_enablesMovement()
{
    TestSetup setup;

    // まずロックしてからアンロック
    setup.manager->setDocksLocked(true);
    setup.manager->setDocksLocked(false);

    // アンロック時: Closable + Movable + Floatable
    const auto expectedFeatures = QDockWidget::DockWidgetClosable
                                | QDockWidget::DockWidgetMovable
                                | QDockWidget::DockWidgetFloatable;
    QCOMPARE(setup.dock1->features(), expectedFeatures);
    QCOMPARE(setup.dock2->features(), expectedFeatures);

    // アンロック時: 全エリア許可
    QCOMPARE(setup.dock1->allowedAreas(), Qt::AllDockWidgetAreas);
    QCOMPARE(setup.dock2->allowedAreas(), Qt::AllDockWidgetAreas);
}

void TestDockLayout::setDocksLocked_onlyAffectsRegistryDocks()
{
    TestSetup setup;
    // 表に無いドックは影響を受けない
    auto* other = new QDockWidget(QStringLiteral("Other"), &setup.mainWindow);
    setup.mainWindow.addDockWidget(Qt::LeftDockWidgetArea, other);
    const auto featuresBefore = other->features();
    setup.manager->setDocksLocked(true);

    QCOMPARE(setup.dock1->features(), QDockWidget::DockWidgetClosable);
    QCOMPARE(other->features(), featuresBefore);
}

/// 固定中の浮動ドックは、タイトルバードラッグで通常ウィンドウとして移動でき、本体には再結合しない
void TestDockLayout::setDocksLocked_floatingDock_movesWithoutRedocking()
{
    TestSetup setup;
    setup.mainWindow.resize(800, 600);
    setup.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));

    // ネイティブタイトルバーのダブルクリックでも再結合しない（Qt 6 の NCA ダブルクリック対策）
    setup.dock1->setFloating(true);
    setup.dock1->setGeometry(860, 100, 300, 200);
    setup.dock1->show();
    QCoreApplication::processEvents();
    setup.manager->setDocksLocked(true);

    const QPointF ncaLocal(16.0, -8.0);
    const QPointF ncaGlobal = setup.dock1->mapToGlobal(ncaLocal);
    QMouseEvent ncaDbl(QEvent::NonClientAreaMouseButtonDblClick, ncaLocal, ncaGlobal,
                       Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.dock1, &ncaDbl);
    QCoreApplication::processEvents();
    QVERIFY(setup.dock1->isFloating());

    // 浮動化すると専用の浮動タイトルバー（ドックを固定チェックボックス付き）が装着される
    setup.dock2->setFloating(true);
    setup.dock2->setGeometry(860, 340, 300, 200);
    setup.dock2->show();
    QCoreApplication::processEvents();
    QWidget* titleBar = setup.dock2->titleBarWidget();
    QVERIFY(titleBar != nullptr);
    QVERIFY(titleBar->isVisible());
    auto* lockCheckBox = titleBar->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
    QVERIFY(lockCheckBox != nullptr);
    QVERIFY(lockCheckBox->isChecked());

    const QPoint posBefore = setup.dock2->pos();
    // タイトルバー左端のラベル領域をドラッグ（チェックボックスやボタンを避ける）
    const QPoint pressLocal(16, titleBar->geometry().center().y());
    const QPoint pressGlobal = setup.dock2->mapToGlobal(pressLocal);
    // メインウィンドウ上の領域へドラッグしても移動でき、かつ再結合しない
    const QPoint delta(-200, -40);
    const QPoint moveGlobal = pressGlobal + delta;
    const QPoint moveLocal = setup.dock2->mapFromGlobal(moveGlobal);

    QMouseEvent press(QEvent::MouseButtonPress, pressLocal, pressGlobal,
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, moveLocal, moveGlobal,
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, moveLocal, moveGlobal,
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.dock2, &press);
    QCoreApplication::sendEvent(setup.dock2, &move);
    QCoreApplication::sendEvent(setup.dock2, &release);
    QCoreApplication::processEvents();

    QVERIFY(setup.dock2->isFloating());
    QCOMPARE(setup.dock2->pos(), posBefore + delta);

    // タイトルバー以外（コンテンツ領域）での左ドラッグではウィンドウ移動を開始しない
    const QPoint posAfterTitleDrag = setup.dock2->pos();
    const QPoint contentLocal = setup.dock2->widget()->geometry().center();
    const QPoint contentGlobal = setup.dock2->mapToGlobal(contentLocal);
    const QPoint contentMoveGlobal = contentGlobal + QPoint(50, 50);
    QMouseEvent contentPress(QEvent::MouseButtonPress, contentLocal, contentGlobal,
                             Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent contentMove(QEvent::MouseMove, contentLocal + QPoint(50, 50), contentMoveGlobal,
                            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent contentRelease(QEvent::MouseButtonRelease, contentLocal + QPoint(50, 50), contentMoveGlobal,
                               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.dock2, &contentPress);
    QCoreApplication::sendEvent(setup.dock2, &contentMove);
    QCoreApplication::sendEvent(setup.dock2, &contentRelease);
    QCoreApplication::processEvents();
    QCOMPARE(setup.dock2->pos(), posAfterTitleDrag);

    // クライアントタイトルバーのダブルクリックでも再結合しない
    const QPoint curTitleGlobal = setup.dock2->mapToGlobal(pressLocal);
    QMouseEvent dbl(QEvent::MouseButtonDblClick, pressLocal, curTitleGlobal,
                    Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.dock2, &dbl);
    QCoreApplication::processEvents();
    QVERIFY(setup.dock2->isFloating());

    // 固定中でも閉じる操作は許可されたまま
    QVERIFY(setup.dock2->close());
    QVERIFY(!setup.dock2->isVisible());
    setup.dock2->show();

    // 固定を解除すれば、再び QDockWidget 側のタイトルバードラッグが機能する
    setup.manager->setDocksLocked(false);
    const QPoint posBeforeUnlockDrag = setup.dock2->pos();
    const QPoint unlockPressGlobal = setup.dock2->mapToGlobal(pressLocal);
    const QPoint unlockMoveLocal = pressLocal + QPoint(40, 40);
    const QPoint unlockMoveGlobal = setup.dock2->mapToGlobal(unlockMoveLocal);
    QMouseEvent pressUnlocked(QEvent::MouseButtonPress, pressLocal, unlockPressGlobal,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent moveUnlocked(QEvent::MouseMove, unlockMoveLocal, unlockMoveGlobal,
                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent releaseUnlocked(QEvent::MouseButtonRelease, unlockMoveLocal, unlockMoveGlobal,
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.dock2, &pressUnlocked);
    QCoreApplication::sendEvent(setup.dock2, &moveUnlocked);
    QCoreApplication::sendEvent(setup.dock2, &releaseUnlocked);
    QCoreApplication::processEvents();
    QVERIFY(setup.dock2->pos() != posBeforeUnlockDrag);
}

/// 固定中のメインウィンドウは Qt 内部のドックドラッグ（Wayland の QDrag）を受け入れない
void TestDockLayout::setDocksLocked_mainWindow_rejectsInternalDockDrag()
{
    TestSetup setup;
    setup.mainWindow.resize(800, 600);
    setup.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));

    setup.manager->setDocksLocked(true);

    QMimeData dockMime;
    dockMime.setData(QStringLiteral("application/x-qt-mainwindowdrag-window"), QByteArray("dummy"));
    const QPointF inside(780.0, 300.0);

    // DragEnter は sendEvent 経由でイベントフィルタにより拒否・消費される
    QDragEnterEvent enter = DragEvents::enter(inside, Qt::MoveAction, &dockMime, Qt::LeftButton, Qt::NoModifier);
    enter.accept();
    QCoreApplication::sendEvent(&setup.mainWindow, &enter);
    QVERIFY(!enter.isAccepted());

    // DragMove / Drop もイベントフィルタが直接遮断する（QMainWindow::event() の hover() に到達させない）
    QObject* filterObj = setup.manager;
    QDragMoveEvent move = DragEvents::move(inside, Qt::MoveAction, &dockMime, Qt::LeftButton, Qt::NoModifier);
    move.accept();
    QVERIFY(filterObj->eventFilter(&setup.mainWindow, &move));
    QVERIFY(!move.isAccepted());

    QDropEvent drop(inside, Qt::MoveAction, &dockMime, Qt::LeftButton, Qt::NoModifier);
    drop.accept();
    QVERIFY(filterObj->eventFilter(&setup.mainWindow, &drop));
    QVERIFY(!drop.isAccepted());

    // ドック以外の通常のドラッグ（例: ファイル D&D）は固定中でも遮断しない
    QMimeData otherMime;
    otherMime.setData(QStringLiteral("text/uri-list"), QByteArray("file:///tmp/test.kif"));
    QDragEnterEvent otherEnter = DragEvents::enter(inside, Qt::CopyAction, &otherMime, Qt::LeftButton, Qt::NoModifier);
    QVERIFY(!filterObj->eventFilter(&setup.mainWindow, &otherEnter));

    // 固定解除後は内部ドックドラッグも通常どおり通過する
    setup.manager->setDocksLocked(false);
    QDragMoveEvent unlockedMove = DragEvents::move(inside, Qt::MoveAction, &dockMime, Qt::LeftButton, Qt::NoModifier);
    QVERIFY(!filterObj->eventFilter(&setup.mainWindow, &unlockedMove));
}

/// 浮動ドックごとの「ドックを固定」チェックボックスが個別動作し、一括メニューと双方向同期・永続化される
void TestDockLayout::perDockLock_syncsWithGlobalActionAndPersists()
{
    {
        TestSetup setup;
        QAction lockAction(QStringLiteral("ドックを固定"), &setup.mainWindow);
        lockAction.setCheckable(true);
        setup.manager->bindLockAction(&lockAction);
        QVERIFY(!lockAction.isChecked());

        setup.mainWindow.resize(800, 600);
        setup.mainWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));

        // ドッキング中は標準タイトルバー（titleBarWidget == nullptr）
        QCOMPARE(setup.dock1->titleBarWidget(), nullptr);
        QCOMPARE(setup.dock2->titleBarWidget(), nullptr);

        // dock1 と dock2 を切り離すと、それぞれ浮動専用タイトルバーとチェックボックスが付く
        setup.dock1->setFloating(true);
        setup.dock1->show();
        setup.dock2->setFloating(true);
        setup.dock2->show();
        QCoreApplication::processEvents();

        auto* check1 = setup.dock1->titleBarWidget()->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
        auto* check2 = setup.dock2->titleBarWidget()->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
        auto* floatBtn1 = setup.dock1->titleBarWidget()->findChild<QToolButton*>(QStringLiteral("dockFloatButton"));
        auto* floatBtn2 = setup.dock2->titleBarWidget()->findChild<QToolButton*>(QStringLiteral("dockFloatButton"));
        QVERIFY(check1 && check2 && floatBtn1 && floatBtn2);
        QCOMPARE(check1->text(), DockRegistry::tr("ドックを固定"));
        QVERIFY(!check1->isChecked());
        QVERIFY(!check2->isChecked());
        QVERIFY(floatBtn1->isVisible());
        QVERIFY(floatBtn2->isVisible());

        // dock1 だけ個別に固定する → dock1 のみ固定、dock2/dock3 は解除のまま、一括メニューは OFF
        check1->click();
        QVERIFY(setup.manager->isDockLocked(setup.dock1));
        QVERIFY(!setup.manager->isDockLocked(setup.dock2));
        QVERIFY(!setup.manager->isDockLocked(setup.dock3));
        QCOMPARE(setup.dock1->allowedAreas(), Qt::NoDockWidgetArea);
        QCOMPARE(setup.dock2->allowedAreas(), Qt::AllDockWidgetAreas);
        QVERIFY(!floatBtn1->isVisible());
        QVERIFY(floatBtn2->isVisible());
        QVERIFY(!setup.manager->docksLocked());
        QVERIFY(!lockAction.isChecked());

        // 一括メニュー「ドックを固定」を ON → 全ドックが固定され、個別チェックもすべて ON
        lockAction.trigger();
        QVERIFY(lockAction.isChecked());
        QVERIFY(setup.manager->docksLocked());
        for (QDockWidget* d : {setup.dock1, setup.dock2, setup.dock3}) {
            QVERIFY(setup.manager->isDockLocked(d));
        }
        QVERIFY(check1->isChecked());
        QVERIFY(check2->isChecked());
        QVERIFY(!floatBtn2->isVisible());

        // 一括 ON の状態から dock2 だけ個別チェックを外す → dock2 のみ解除、dock1/dock3 は固定のまま、一括メニューは OFF
        check2->click();
        QVERIFY(setup.manager->isDockLocked(setup.dock1));
        QVERIFY(!setup.manager->isDockLocked(setup.dock2));
        QVERIFY(setup.manager->isDockLocked(setup.dock3));
        QVERIFY(check1->isChecked());
        QVERIFY(!check2->isChecked());
        QVERIFY(floatBtn2->isVisible());
        QVERIFY(!setup.manager->docksLocked());
        QVERIFY(!lockAction.isChecked());

        // 再度 dock2 を個別に固定すると全ドック固定に戻り、一括メニューも自動で ON になる
        check2->click();
        QVERIFY(setup.manager->docksLocked());
        QVERIFY(lockAction.isChecked());

        // 一括メニューを OFF にすると全ドック解除
        lockAction.trigger();
        QVERIFY(!lockAction.isChecked());
        QVERIFY(!setup.manager->docksLocked());
        for (QDockWidget* d : {setup.dock1, setup.dock2, setup.dock3}) {
            QVERIFY(!setup.manager->isDockLocked(d));
        }
        QVERIFY(!check1->isChecked());
        QVERIFY(!check2->isChecked());

        // dock2 の復帰ボタンを押すと本体に戻り、標準タイトルバーへ切り替わる
        floatBtn2->click();
        QCoreApplication::processEvents();
        QVERIFY(!setup.dock2->isFloating());
        QCOMPARE(setup.dock2->titleBarWidget(), nullptr);

        // dock1 だけ個別に固定した状態を保存して終了（再起動時の復元検証用）
        check1->click();
        QVERIFY(setup.manager->isDockLocked(setup.dock1));
        QVERIFY(!setup.manager->isDockLocked(setup.dock2));
        setup.registry->saveStates();
    }

    // 再起動後、dock1 だけ固定・dock2/dock3 は解除の状態で復元される
    TestSetup restored;
    QAction restoredAction(QStringLiteral("ドックを固定"), &restored.mainWindow);
    restoredAction.setCheckable(true);
    restored.manager->bindLockAction(&restoredAction);
    restored.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&restored.mainWindow));

    QVERIFY(restored.dock1->isFloating());
    QVERIFY(restored.manager->isDockLocked(restored.dock1));
    QVERIFY(!restored.manager->isDockLocked(restored.dock2));
    QVERIFY(!restored.manager->isDockLocked(restored.dock3));
    QVERIFY(!restored.manager->docksLocked());
    QVERIFY(!restoredAction.isChecked());
    auto* restoredCheck1 = restored.dock1->titleBarWidget()->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
    QVERIFY(restoredCheck1 != nullptr);
    QVERIFY(restoredCheck1->isChecked());
}

/// 浮動ドックの「ドックを固定」チェックをON/OFFしても、復帰ボタンの表示切替でチェックボックスの位置が左右に揺れない
void TestDockLayout::floatingDock_lockToggle_keepsCheckBoxPosition()
{
    TestSetup setup;
    setup.mainWindow.resize(800, 600);
    setup.mainWindow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.mainWindow));

    // 未固定の浮動ドックを表示し、初期のチェックボックス・閉じるボタン位置を記録
    setup.dock1->setFloating(true);
    setup.dock1->setGeometry(860, 100, 320, 200);
    setup.dock1->show();
    QCoreApplication::processEvents();

    QWidget* titleBar1 = setup.dock1->titleBarWidget();
    QVERIFY(titleBar1 != nullptr);
    auto* check1 = titleBar1->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
    auto* floatBtn1 = titleBar1->findChild<QToolButton*>(QStringLiteral("dockFloatButton"));
    auto* closeBtn1 = titleBar1->findChild<QToolButton*>(QStringLiteral("dockCloseButton"));
    QVERIFY(check1 && floatBtn1 && closeBtn1);
    QVERIFY(!check1->isChecked());
    QVERIFY(floatBtn1->isVisible());

    const QRect initialCheckGeom = check1->geometry();
    const QRect initialCloseGeom = closeBtn1->geometry();
    QVERIFY(!initialCheckGeom.isEmpty());

    // チェックを ON にすると復帰ボタンは非表示になるが、チェックボックスの位置は変わらない
    check1->click();
    QCoreApplication::processEvents();
    QVERIFY(check1->isChecked());
    QVERIFY(!floatBtn1->isVisible());
    QCOMPARE(check1->geometry(), initialCheckGeom);
    QCOMPARE(closeBtn1->geometry(), initialCloseGeom);

    // チェックを OFF に戻しても位置は変わらない
    check1->click();
    QCoreApplication::processEvents();
    QVERIFY(!check1->isChecked());
    QVERIFY(floatBtn1->isVisible());
    QCOMPARE(check1->geometry(), initialCheckGeom);
    QCOMPARE(closeBtn1->geometry(), initialCloseGeom);

    // 最初から固定された状態の浮動ドックでも、解除→再固定でチェックボックスの位置が変わらない
    setup.manager->setDockLocked(setup.dock2, true);
    setup.dock2->setFloating(true);
    setup.dock2->setGeometry(860, 340, 320, 200);
    setup.dock2->show();
    QCoreApplication::processEvents();

    QWidget* titleBar2 = setup.dock2->titleBarWidget();
    QVERIFY(titleBar2 != nullptr);
    auto* check2 = titleBar2->findChild<QCheckBox*>(QStringLiteral("dockLockCheckBox"));
    auto* floatBtn2 = titleBar2->findChild<QToolButton*>(QStringLiteral("dockFloatButton"));
    QVERIFY(check2 && floatBtn2);
    QVERIFY(check2->isChecked());
    QVERIFY(!floatBtn2->isVisible());

    const QRect lockedInitialGeom = check2->geometry();
    QVERIFY(!lockedInitialGeom.isEmpty());

    check2->click();
    QCoreApplication::processEvents();
    QVERIFY(!check2->isChecked());
    QVERIFY(floatBtn2->isVisible());
    QCOMPARE(check2->geometry(), lockedInitialGeom);

    check2->click();
    QCoreApplication::processEvents();
    QVERIFY(check2->isChecked());
    QVERIFY(!floatBtn2->isVisible());
    QCOMPARE(check2->geometry(), lockedInitialGeom);
}

// --- レイアウト保存・復元テスト ---

/// 「/」「\」「%」を含むレイアウト名も一覧に出て、読み込み・削除できる（以前の版の「%」を含むキーも読める）
void TestDockLayout::layoutNames_withSeparatorsRoundTrip()
{
    const QStringList names = {QStringLiteral("対局/検討"), QStringLiteral("a\\b"), QStringLiteral("100%")};
    for (qsizetype i = 0; i < names.size(); ++i)
        DockSettings::saveDockLayout(names.at(i), QByteArray::number(i));
    const QStringList saved = DockSettings::savedDockLayoutNames();
    for (qsizetype i = 0; i < names.size(); ++i) {
        QVERIFY2(saved.contains(names.at(i)), qPrintable(saved.join(QLatin1Char(','))));
        QCOMPARE(DockSettings::loadDockLayout(names.at(i)), QByteArray::number(i));
        DockSettings::deleteDockLayout(names.at(i));
        QVERIFY(!DockSettings::savedDockLayoutNames().contains(names.at(i)));
    }

    // 以前の版が「%」を含む名前をそのままのキーで保存していたもの（保存の形を確かめるので、キーは文字で書く）
    QSettings& settings = SettingsCommon::openSettings();
    settings.setValue(QStringLiteral("CustomDockLayouts/50%"), QByteArray("old"));
    QVERIFY(DockSettings::savedDockLayoutNames().contains(QStringLiteral("50%")));
    QCOMPARE(DockSettings::loadDockLayout(QStringLiteral("50%")), QByteArray("old"));
    DockSettings::deleteDockLayout(QStringLiteral("50%"));
    QVERIFY(!DockSettings::savedDockLayoutNames().contains(QStringLiteral("50%")));
}

void TestDockLayout::restoreLayout_existingName_succeeds()
{
    TestSetup setup;
    setup.mainWindow.show();
    setup.mainWindow.tabifyDockWidget(setup.dock2, setup.dock3);
    setup.dock1->setFloating(true);
    // macOS のメニューバーと通常ウィンドウのタイトルバーより下に置く。
    setup.dock1->setGeometry(40, 120, 320, 240);
    setup.dock3->hide();
    const QRect floatingGeometry = setup.dock1->geometry();

    // 現在の状態を DockSettings 経由で直接保存
    QByteArray state = setup.mainWindow.saveState();
    DockSettings::saveDockLayout(QStringLiteral("TestLayout"), state);

    setup.dock1->setFloating(false);
    setup.mainWindow.addDockWidget(Qt::LeftDockWidgetArea, setup.dock3);
    setup.dock3->show();

    // restoreLayout が正常に完了すること（成功パス: QMessageBox 不表示）
    setup.manager->restoreLayout(QStringLiteral("TestLayout"));

    // 保存されたレイアウトデータが一致すること
    QCOMPARE(DockSettings::loadDockLayout(QStringLiteral("TestLayout")), state);
    QVERIFY(setup.dock1->isFloating());
    QCOMPARE(setup.dock1->windowType(), Qt::Window);
    QVERIFY(!setup.dock1->windowHandle()->transientParent());
    QCOMPARE(setup.dock1->geometry(), floatingGeometry);
    QVERIFY(setup.dock3->isHidden());
    // Qt は閉じたタブを tabifiedDockWidgets() の結果に含めない。
    setup.dock3->show();
    QVERIFY(setup.mainWindow.tabifiedDockWidgets(setup.dock2).contains(setup.dock3));
}

void TestDockLayout::restoreStartupLayoutIfSet_restoresLayout()
{
    TestSetup setup;

    // レイアウトを保存してスタートアップに設定
    setup.mainWindow.show();
    setup.dock1->show();
    setup.dock2->setFloating(true);
    QByteArray state = setup.mainWindow.saveState();
    DockSettings::saveDockLayout(QStringLiteral("Startup"), state);
    DockSettings::startupDockLayoutName.set(QStringLiteral("Startup"));

    // dock1 を非表示にして状態を変更
    setup.dock1->setVisible(false);
    setup.dock2->setFloating(false);

    // スタートアップレイアウトを復元
    setup.manager->restoreStartupLayoutIfSet();

    QVERIFY(setup.dock1->isVisible());
    QVERIFY(setup.dock2->isFloating());
    QCOMPARE(setup.dock2->windowType(), Qt::Window);
    QVERIFY(!setup.dock2->windowHandle()->transientParent());
    QCOMPARE(DockSettings::startupDockLayoutName(), QStringLiteral("Startup"));
}

void TestDockLayout::restoreStartupLayoutIfSet_noLayoutSet_noEffect()
{
    TestSetup setup;

    // スタートアップレイアウトが未設定
    DockSettings::startupDockLayoutName.set(QString());

    QByteArray stateBefore = setup.mainWindow.saveState();

    // 何もせずに戻ることを検証
    setup.manager->restoreStartupLayoutIfSet();

    // 状態が変わっていないこと
    QCOMPARE(setup.mainWindow.saveState(), stateBefore);
}

void TestDockLayout::resetToDefault_restoresInitialState()
{
    TestSetup setup;

    // ドックをフローティングにして状態を変更
    setup.dock1->setFloating(true);

    // デフォルトにリセット
    setup.registry->resetToDefault();

    // リセット後: 全ドックがフローティングではない
    QVERIFY(!setup.dock1->isFloating());
    QVERIFY(!setup.dock2->isFloating());
    QVERIFY(!setup.dock3->isFloating());
}

void TestDockLayout::saveDockStates_persistsState()
{
    TestSetup setup;

    // 状態を保存
    setup.registry->saveStates();

    // 保存された値がドックの実際の状態と一致すること
    const auto record = DockSettings::dockState(QStringLiteral("RecordPaneDock"), false);
    QCOMPARE(record.floating, setup.dock1->isFloating());
    QCOMPARE(record.visible, setup.dock1->isVisible());
    QVERIFY(!record.geometry.isEmpty());

    const auto chart = DockSettings::dockState(QStringLiteral("EvalChartDock"), false);
    QCOMPARE(chart.floating, setup.dock3->isFloating());
    QCOMPARE(chart.visible, setup.dock3->isVisible());
    QVERIFY(!chart.geometry.isEmpty());
}

void TestDockLayout::resetToDefault_resetsAnalysisResults()
{
    FullSetup setup;
    setup.window.show();
    QDockWidget* results = setup.registry->dock(Id::AnalysisResults);
    results->setFloating(true);
    results->show();
    setup.registry->resetToDefault();
    QVERIFY(!results->isFloating());
    QVERIFY(results->isHidden());
    QCOMPARE(setup.window.dockWidgetArea(results), Qt::RightDockWidgetArea);
}

/// リセット後の配置は起動時と同じになる
void TestDockLayout::resetToDefault_matchesStartupArrangement()
{
    FullSetup setup;
    // 起動時とは違う配置にする
    const QList<QDockWidget*> docks = setup.registry->docks();
    for (QDockWidget* dock : docks) {
        setup.window.removeDockWidget(dock);
        setup.window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->show();
    }
    setup.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.window));
    setup.registry->dock(Id::Thinking)->setFloating(true);

    setup.registry->resetToDefault();
    QCoreApplication::processEvents();

    // 右: 棋譜とメニュー（メニューは非表示）
    QDockWidget* record = setup.registry->dock(Id::Record);
    QDockWidget* menu = setup.registry->dock(Id::Menu);
    QCOMPARE(setup.window.dockWidgetArea(record), Qt::RightDockWidgetArea);
    QCOMPARE(setup.window.dockWidgetArea(menu), Qt::RightDockWidgetArea);
    QVERIFY(menu->isHidden());
    // 右: 棋譜解析の結果は、表に高さのある棋譜のタブに重ねて非表示
    QDockWidget* results = setup.registry->dock(Id::AnalysisResults);
    QCOMPARE(setup.window.dockWidgetArea(results), Qt::RightDockWidgetArea);
    QVERIFY(results->isHidden());
    // 下: 定跡・定跡ツリーも同じタブにまとめて非表示
    for (Id id : {Id::Joseki, Id::JosekiTree}) {
        QCOMPARE(setup.window.dockWidgetArea(setup.registry->dock(id)), Qt::BottomDockWidgetArea);
        QVERIFY(setup.registry->dock(id)->isHidden());
    }
    QString current;
    QCOMPARE(setup.bottomTabs(&current), bottomTitles(false));
    QCOMPARE(current, DockRegistry::title(Id::Thinking));

    // 非表示のドックも表示すると起動時と同じタブに戻る（非表示のドックはタブの一覧に含まれない）
    for (Id id : {Id::Menu, Id::Joseki, Id::JosekiTree, Id::AnalysisResults}) setup.registry->dock(id)->show();
    QCoreApplication::processEvents();
    QVERIFY(setup.window.tabifiedDockWidgets(record).contains(menu));
    QCOMPARE(setup.bottomTabs(), bottomTitles(true));
}

/// 画面の低いPC向けの配置: 下のドックを右の列の下へ移し、盤の下を空ける。表示・非表示・固定は変えない。
/// 「ドックレイアウトをリセット」でも同じ配置に戻る
void TestDockLayout::compactArrangement_movesBottomDocksToRightColumn()
{
    FullSetup setup;
    DockLayoutManager manager(&setup.window, setup.registry, nullptr);
    manager.setDocksLocked(true);
    setup.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&setup.window));

    const auto check = [&setup] {
        QCoreApplication::processEvents();
        QDockWidget* record = setup.registry->dock(Id::Record);
        QDockWidget* thinking = setup.registry->dock(Id::Thinking);
        for (const auto& spec : DockRegistry::specs()) {
            QDockWidget* dock = setup.registry->dock(spec.id);
            QCOMPARE(setup.window.dockWidgetArea(dock), Qt::RightDockWidgetArea);
            QCOMPARE(dock->isHidden(), !spec.defaultVisible);
        }
        QCOMPARE(thinking->x(), record->x());
        QVERIFY(thinking->y() > record->geometry().bottom());
        QStringList lower;
        for (const auto& spec : DockRegistry::specs())
            if (!spec.withRecord && spec.defaultVisible) lower << DockRegistry::title(spec.id);
        QStringList tabs = setup.bottomTabs();
        tabs.sort();
        lower.sort();
        QCOMPARE(tabs, lower);
        QVERIFY(setup.window.tabifiedDockWidgets(record).contains(setup.registry->dock(Id::GameInfo)));
    };
    setup.registry->setArrangement(DockRegistry::Arrangement::Compact);
    check();
    QCOMPARE(setup.registry->dock(Id::Record)->features(), QDockWidget::DockWidgetClosable);
    manager.setDocksLocked(false);
    setup.registry->resetToDefault();
    check();
}

void TestDockLayout::setDocksLocked_persistsState()
{
    TestSetup setup;
    setup.manager->setDocksLocked(true);
    QVERIFY(DockSettings::docksLocked());
    setup.manager->setDocksLocked(false);
    QVERIFY(!DockSettings::docksLocked());
}

QTEST_MAIN(TestDockLayout)
#include "tst_dock_layout.moc"
