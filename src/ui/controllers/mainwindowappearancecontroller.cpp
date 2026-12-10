/// @file mainwindowappearancecontroller.cpp
/// @brief UI外観/ウィンドウ表示制御コントローラの実装

#include "mainwindowappearancecontroller.h"

#include <QMainWindow>
#include <QSizePolicy>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

#include "appsettings.h"
#include "apptooltipfilter.h"
#include "shogiview.h"
#include "timedisplaypresenter.h"

MainWindowAppearanceController::MainWindowAppearanceController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_mainWindow(deps.window)
{
    Q_ASSERT(m_mainWindow && deps.centralWidget && m_deps.shogiView);
    setupCentralWidgetContainer(deps.centralWidget);
    configureToolBar(deps.toolBar);
    // 本体の盤のマスの大きさは保存した値から始める
    m_deps.shogiView->setSquareSize(AppSettings::squareSize());
    setupBoardInCenter();
    // 拡大・縮小（メニュー・Ctrl+ホイール）で盤の大きさが変わったら、最小サイズを合わせて保存する
    connect(m_deps.shogiView, &ShogiView::fieldSizeChanged, this, &MainWindowAppearanceController::onBoardZoomed);
}

void MainWindowAppearanceController::setupCentralWidgetContainer(QWidget* centralWidget)
{
    m_central = centralWidget;
    // 横幅は通常リサイズ可能にしつつ、縦方向は盤の高さ以上に広げない。
    // これによりウィンドウを縦に伸ばしたとき、盤の上下に余白を作らず下段ドック（思考欄など）だけが伸びる。
    // 上下ドックがすべて空のときは QDockAreaLayout が自動的に中央領域を広げて盤を中央配置する。
    m_central->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    m_centralLayout = new QVBoxLayout(centralWidget);
    m_centralLayout->setContentsMargins(0, 0, 0, 0);
    m_centralLayout->setSpacing(0);
}

void MainWindowAppearanceController::configureToolBar(QToolBar* toolBar)
{
    if (!toolBar) return;

    toolBar->setIconSize(QSize(20, 20));
    toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolBar->setStyleSheet(
        "QToolBar { background: #f7f8fa; border: none; border-bottom: 1px solid #d8dee5;"
        " margin: 0px; padding: 3px 6px; spacing: 3px; }"
        "QToolBar::separator { background: #d8dee5; width: 1px; margin: 4px 7px; }"
        "QToolButton { margin: 0px; padding: 4px; border: 1px solid transparent; border-radius: 4px; }"
        "QToolButton:hover { background: #e7edf3; }"
        "QToolButton:pressed, QToolButton:checked { background: #dce7f1; border-color: #a7bbce; }"
        "QToolButton:focus { border-color: #52799c; }"
        );

    // 保存された設定からツールバーの表示状態を復元
    toolBar->setVisible(AppSettings::toolbarVisible());
}

bool MainWindowAppearanceController::isToolBarVisible() const
{
    return m_deps.toolBar && !m_deps.toolBar->isHidden();
}

void MainWindowAppearanceController::installAppToolTips()
{
    auto* tipFilter = new AppToolTipFilter(m_mainWindow);
    tipFilter->setPointSizeF(12.0);
    tipFilter->setCompact(true);

    const auto toolbars = m_mainWindow->findChildren<QToolBar*>();
    for (QToolBar* tb : std::as_const(toolbars)) {
        const auto buttons = tb->findChildren<QToolButton*>();
        for (QToolButton* b : std::as_const(buttons)) {
            b->installEventFilter(tipFilter);
        }
    }
}

void MainWindowAppearanceController::setupBoardInCenter()
{
    ShogiView* view = m_deps.shogiView;
    m_centralLayout->addWidget(view, 0, Qt::AlignCenter);
    fitCentralToBoard();
    view->show();
}

void MainWindowAppearanceController::fitCentralToBoard()
{
    const QSize boardSize = m_deps.shogiView->sizeHint();
    m_central->setMinimumSize(boardSize);
    m_central->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
}

void MainWindowAppearanceController::onBoardZoomed()
{
    fitCentralToBoard();
    AppSettings::squareSize.set(m_deps.shogiView->squareSize());
}

void MainWindowAppearanceController::flipBoard()
{
    ShogiView* view = m_deps.shogiView;
    if (!view) return;

    // 盤の表示向きをトグル（駒の画像も向きを合わせる）
    view->setFlipMode(!view->flipMode());

    // 反転で付け直した手番・緊急度の見た目を、最後に受け取った時計の値で戻す
    if (TimeDisplayPresenter* tp = m_deps.timePresenter) tp->refresh();

    view->update();
}

void MainWindowAppearanceController::ensureBottomSide(Turn side)
{
    ShogiView* view = m_deps.shogiView;
    if (!view) return;
    if (view->flipMode() != (side == Turn::White)) flipBoard();
}

void MainWindowAppearanceController::onActionEnlargeBoardTriggered()
{
    ShogiView* view = m_deps.shogiView;
    if (!view) return;
    view->enlargeBoard();
}

void MainWindowAppearanceController::onActionShrinkBoardTriggered()
{
    ShogiView* view = m_deps.shogiView;
    if (!view) return;
    view->reduceBoard();
}

void MainWindowAppearanceController::onToolBarVisibilityToggled(bool visible)
{
    if (m_deps.toolBar) m_deps.toolBar->setVisible(visible);
    AppSettings::toolbarVisible.set(visible);
}
