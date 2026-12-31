/// @file mainwindowappearancecontroller.cpp
/// @brief UI外観/ウィンドウ表示制御コントローラの実装

#include "mainwindowappearancecontroller.h"
#include "themecolors.h"

#include <QDockWidget>
#include <QEvent>
#include <QGuiApplication>
#include <QMainWindow>
#include <QScreen>
#include <QSizePolicy>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetItem>
#include <algorithm>
#include <utility>

#include "appsettings.h"
#include "apptooltipfilter.h"
#include "boardsquaresize.h"
#include "shogiview.h"
#include "timedisplaypresenter.h"

namespace {
/// ウィンドウに合わせて盤を縮めるときの、いちばん小さいマスの幅（これより小さい窓にはできない）
constexpr int kSmallestFittedSquare = 30;

bool fitsIn(const QSize& size, const QSize& room)
{
    return size.width() <= room.width() && size.height() <= room.height();
}

/// 起動時のウィンドウの大きさ。保存した大きさ（どの画面にも入らなければ、今の画面の大きさまで）。
/// 初めての起動では、標準の大きさの盤とドックが入る大きさにする
QSize startupWindowSize(const QSize& standard, const QSize& available)
{
    constexpr int kExtraDockHeight = 80; // 下の欄を最小より高く開く分
    if (!AppSettings::mainWindowSize.isSaved()) return (standard + QSize(0, kExtraDockHeight)).boundedTo(available);
    const QSize saved = AppSettings::mainWindowSize();
    const QList<QScreen*> screens = QGuiApplication::screens();
    const bool fitsSomeScreen = std::any_of(screens.cbegin(), screens.cend(), [&saved](const QScreen* screen) {
        return fitsIn(saved, screen->availableSize());
    });
    return fitsSomeScreen ? saved : saved.boundedTo(available);
}
} // namespace

/// 盤を中央の領域の真ん中に置く、配置の要素。中央の領域の最小の大きさは、これが求める盤の大きさだけで決まる。
/// 別の大きさの盤で要るウィンドウの大きさは、求める大きさを一時的に替えて測る。盤や中央の部品の最小の大きさ
/// （setMinimumSize）を替えて測ると、Qt がその場で部品を広げ、QMainWindow の配置のやり直しでも戻らないことがある
/// （アニメーションのあるスタイルでは、直前と同じ位置への配置を省く）
class MainWindowAppearanceController::BoardLayoutItem final : public QWidgetItem
{
public:
    explicit BoardLayoutItem(QWidget* board) : QWidgetItem(board) { setAlignment(Qt::AlignCenter); }

    /// 測る間だけ求める大きさ（無効な QSize なら、今の盤の大きさに戻す）
    void setAssumedSize(const QSize& size) { m_assumed = size; }

    QSize sizeHint() const override { return m_assumed.isValid() ? m_assumed : QWidgetItem::sizeHint(); }
    QSize minimumSize() const override { return m_assumed.isValid() ? m_assumed : QWidgetItem::minimumSize(); }

private:
    QSize m_assumed;
};

MainWindowAppearanceController::MainWindowAppearanceController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_mainWindow(deps.window)
{
    Q_ASSERT(m_mainWindow && deps.centralWidget && m_deps.shogiView);
    setupCentralWidgetContainer(deps.centralWidget);
    configureToolBar(deps.toolBar);
    // 本体の盤のマスの大きさは保存した値から始める
    m_squareSize = AppSettings::squareSize();
    m_deps.shogiView->setSquareSize(m_squareSize);
    setupBoardInCenter();
    m_mainWindow->installEventFilter(this);
    // 利用者の拡大・縮小（メニュー・Ctrl+ホイール）。自動の縮小（setSquareSize）では出ない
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
    toolBar->setStyleSheet(AppTheme::themed(QStringLiteral(
        "QToolBar { background: #f7f8fa; border: none; border-bottom: 1px solid #d8dee5;"
        " margin: 0px; padding: 3px 6px; spacing: 3px; }"
        "QToolBar::separator { background: #d8dee5; width: 1px; margin: 4px 7px; }"
        "QToolButton { margin: 0px; padding: 4px; border: 1px solid transparent; border-radius: 4px; }"
        "QToolButton:hover { background: #e7edf3; }"
        "QToolButton:pressed, QToolButton:checked { background: #dce7f1; border-color: #a7bbce; }"
        "QToolButton:focus { border-color: #52799c; }")));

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
    view->setParent(m_central);
    m_boardItem = new BoardLayoutItem(view); // 配置が所有する
    m_centralLayout->addItem(m_boardItem);
    view->show();
}

void MainWindowAppearanceController::invalidateCentralSize() const
{
    m_centralLayout->invalidate();
    m_central->updateGeometry();
}

MainWindowAppearanceController::FitInput MainWindowAppearanceController::fitInput() const
{
    return {m_mainWindow->size(), m_mainWindow->layout()->totalMinimumSize(), m_squareSize};
}

QSize MainWindowAppearanceController::minimumWindowSizeFor(int squareSize) const
{
    // ドック・メニュー・ツールバーの分は Qt の配置の計算から取る（部品の大きさは変えずに、配置が求める大きさだけを替える）
    m_boardItem->setAssumedSize(m_deps.shogiView->sizeForSquareSize(squareSize));
    invalidateCentralSize();
    const QSize minimum = m_mainWindow->layout()->totalMinimumSize();
    m_boardItem->setAssumedSize(QSize());
    invalidateCentralSize();
    return minimum;
}

MainWindowAppearanceController::StartupLayout MainWindowAppearanceController::startupLayout() const
{
    const QSize available = availableWindowSize();
    const QSize standard = minimumWindowSizeFor(qMin(m_squareSize, int(BoardSquareSize::kDefault)));
    // 下に欄を並べると盤が標準より1割を超えて小さくなる、低い画面か
    const int acceptable = qMin(m_squareSize, BoardSquareSize::kDefault * 9 / 10);
    StartupLayout layout;
    layout.windowSize = startupWindowSize(standard, available);
    layout.compactDocks = minimumWindowSizeFor(acceptable).height() > available.height();
    layout.narrowRecord = layout.compactDocks || standard.width() > available.width();
    return layout;
}

void MainWindowAppearanceController::openAt(const StartupLayout& layout)
{
    // 先に盤を縮められる大きさまでウィンドウの最小を下げてから、大きさを決める
    fitBoardToWindow();
    m_mainWindow->resize(layout.windowSize);
    fitBoardToWindow();
}

void MainWindowAppearanceController::saveWindowSize() const
{
    AppSettings::mainWindowSize.set(m_mainWindow->size());
}

QSize MainWindowAppearanceController::availableWindowSize() const
{
    const QScreen* screen = m_mainWindow->screen();
    if (!screen) return m_mainWindow->size();
    QSize frame = m_mainWindow->frameGeometry().size() - m_mainWindow->size();
    // 表示する前は枠の大きさが分からないので、題名の分だけ見込む
    if (frame.height() <= 0) frame = QSize(0, m_mainWindow->style()->pixelMetric(QStyle::PM_TitleBarHeight));
    return screen->availableSize() - frame;
}

bool MainWindowAppearanceController::hasFloatingDock() const
{
    const auto docks = m_mainWindow->findChildren<QDockWidget*>(Qt::FindDirectChildrenOnly);
    return std::any_of(docks.cbegin(), docks.cend(),
                       [](const QDockWidget* dock) { return dock->isFloating() && !dock->isHidden(); });
}

void MainWindowAppearanceController::fitBoardToWindow()
{
    if (fitInput() == m_fitted) return;
    ShogiView* view = m_deps.shogiView;
    const int smallest = std::min(kSmallestFittedSquare, m_squareSize);
    const QSize windowMinimum = minimumWindowSizeFor(smallest);
    // 利用者が決めた大きさの盤で足りない分だけ、盤を小さくする
    const QSize shortage = (minimumWindowSizeFor(m_squareSize) - m_mainWindow->size()).expandedTo(QSize(0, 0));
    int square = m_squareSize;
    if (!shortage.isNull()) {
        const QSize room = view->sizeForSquareSize(m_squareSize) - shortage;
        while (square > smallest && !fitsIn(view->sizeForSquareSize(square), room)) --square;
    }
    // ドックを切り離して空いた所へ盤を広げると、同じ場所へ戻せなくなる。ウィンドウを広げたときだけ大きくする
    if (hasFloatingDock() && m_mainWindow->size() == m_fitted.window) square = std::min(square, view->squareSize());

    if (square != view->squareSize()) view->setSquareSize(square);
    invalidateCentralSize();
    m_mainWindow->setMinimumSize(windowMinimum);
    // 中央の領域の大きさが変わらなくても、大きさの変わった盤は真ん中に置き直す
    m_mainWindow->layout()->activate();
    m_centralLayout->activate();
    m_fitted = fitInput();
}

bool MainWindowAppearanceController::eventFilter(QObject* watched, QEvent* event)
{
    // Qt の配置（QMainWindowLayout）が済んだ後に届く
    if (watched == m_mainWindow && m_mainWindow->isVisible()
        && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)) {
        // 盤を縮めずに出している間は、棋譜などが広がったらウィンドウを広げる（画面に入る範囲で）。
        // 利用者がウィンドウを小さくして盤が縮んでいる間は、ウィンドウの大きさを変えない
        if (event->type() == QEvent::LayoutRequest && m_deps.shogiView->squareSize() == m_squareSize
            && fitInput() != m_fitted) {
            growWindowForBoard();
        }
        fitBoardToWindow();
    }
    return QObject::eventFilter(watched, event);
}

void MainWindowAppearanceController::growWindowForBoard()
{
    if (m_mainWindow->isMaximized() || m_mainWindow->isFullScreen()) return;
    const QSize needed = minimumWindowSizeFor(m_squareSize).boundedTo(availableWindowSize());
    m_mainWindow->resize(m_mainWindow->size().expandedTo(needed));
}

void MainWindowAppearanceController::onBoardZoomed()
{
    const int previous = m_squareSize;
    const int requested = m_deps.shogiView->squareSize();
    m_squareSize = requested;
    growWindowForBoard();
    fitBoardToWindow();
    if (m_deps.shogiView->squareSize() < requested) {
        // 入らなかった拡大は覚えない（押した回数だけ後で急に大きくならないように）
        m_squareSize = std::max(previous, m_deps.shogiView->squareSize());
        m_fitted = fitInput();
        if (QStatusBar* bar = m_mainWindow->findChild<QStatusBar*>(QString(), Qt::FindDirectChildrenOnly)) {
            bar->showMessage(tr("盤はこれ以上大きくできません。ウィンドウを広げるか、ドックを閉じると大きくできます。"), 5000);
        }
    }
    AppSettings::squareSize.set(m_squareSize);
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
