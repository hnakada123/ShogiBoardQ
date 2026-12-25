/// @file josekitreewindow.cpp
/// @brief 定跡ツリードックのパネル UI 実装

#include "josekitreewindow.h"

#include "apptheme.h"
#include "elidelabel.h"
#include "josekisettings.h"
#include "josekitreepreviewpane.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QSplitter>
#include <QVBoxLayout>

JosekiTreeWindow::JosekiTreeWindow(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("josekiTreeWindow"));
    setupUi();

    m_toolBar->attachTreeView(m_treeView);
    m_previewPane->setVisible(m_toolBar->isPreviewChecked());
    const QByteArray splitterState = JosekiSettings::josekiTreeSplitterState();
    if (splitterState.isEmpty()) m_splitter->setSizes({720, 320});
    else m_splitter->restoreState(splitterState);

    wireParts();
}

JosekiTreeWindow::~JosekiTreeWindow() = default;

void JosekiTreeWindow::setupUi()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 6, 6, 4);
    rootLayout->setSpacing(4);

    m_toolBar = new JosekiTreeToolBar(this);
    rootLayout->addWidget(m_toolBar);
    m_navigationBar = new JosekiTreeNavigationBar(this);
    rootLayout->addWidget(m_navigationBar);
    m_breadcrumbBar = new JosekiTreeBreadcrumbBar(this);
    rootLayout->addWidget(m_breadcrumbBar);

    // メイン領域（左: 定跡ツリー図 / 右: ミニ盤面プレビュー）
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_treeView = new JosekiTreeView(m_splitter);
    m_splitter->addWidget(m_treeView);
    m_previewPane = new JosekiTreePreviewPane(m_splitter);
    m_splitter->addWidget(m_previewPane);
    m_splitter->setStretchFactor(0, 3);
    m_splitter->setStretchFactor(1, 1);
    rootLayout->addWidget(m_splitter, 1);

    // 選択中ノードの詳細1行サマリ
    m_detailLabel = new ElideLabel(this);
    m_detailLabel->setObjectName(QStringLiteral("josekiTreeDetail"));
    AppTheme::setRole(m_detailLabel, AppTheme::Role::MutedText);
    rootLayout->addWidget(m_detailLabel);

    // ステータスバー
    auto *statusFrame = new QFrame(this);
    statusFrame->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
    auto *statusLayout = new QHBoxLayout(statusFrame);
    statusLayout->setContentsMargins(8, 2, 8, 2);
    statusLayout->setSpacing(8);
    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("josekiTreeStatus"));
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_buildingLabel = new QLabel(tr("構築中..."), this);
    AppTheme::setRole(m_buildingLabel, AppTheme::Role::AccentBoldText);
    m_buildingLabel->setVisible(false);
    statusLayout->addWidget(m_statusLabel, 1);
    statusLayout->addWidget(m_buildingLabel);
    rootLayout->addWidget(statusFrame);

    // ショートカットはパネルのどこにいても効くように、操作列でなくここに置く
    m_undoShortcutAction = new QAction(tr("元に戻す"), this);
    m_undoShortcutAction->setShortcuts(QKeySequence::Undo);
    m_undoShortcutAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_undoShortcutAction->setEnabled(false);
    addAction(m_undoShortcutAction);
}

void JosekiTreeWindow::wireParts()
{
    connect(m_toolBar, &JosekiTreeToolBar::filterSettingsChanged, this, &JosekiTreeWindow::filterSettingsChanged);
    connect(m_toolBar, &JosekiTreeToolBar::pinToggled, this, &JosekiTreeWindow::pinToggled);
    connect(m_toolBar, &JosekiTreeToolBar::resetExpansionsRequested, this, &JosekiTreeWindow::resetExpansionsRequested);
    connect(m_toolBar, &JosekiTreeToolBar::undoRequested, this, &JosekiTreeWindow::undoRequested);
    connect(m_toolBar, &JosekiTreeToolBar::previewToggled, this, &JosekiTreeWindow::onPreviewToggled);
    connect(m_undoShortcutAction, &QAction::triggered, this, &JosekiTreeWindow::undoRequested);

    connect(m_navigationBar, &JosekiTreeNavigationBar::firstRequested, this, &JosekiTreeWindow::navigateFirstRequested);
    connect(m_navigationBar, &JosekiTreeNavigationBar::stepRequested, this, &JosekiTreeWindow::navigateStepRequested);
    connect(m_navigationBar, &JosekiTreeNavigationBar::lastRequested, this, &JosekiTreeWindow::navigateLastRequested);
    connect(m_navigationBar, &JosekiTreeNavigationBar::previousBranchRequested, this, &JosekiTreeWindow::navigatePrevBranchRequested);
    connect(m_navigationBar, &JosekiTreeNavigationBar::nextBranchRequested, this, &JosekiTreeWindow::navigateNextBranchRequested);
    connect(m_navigationBar, &JosekiTreeNavigationBar::plyRequested, this, &JosekiTreeWindow::navigateToPlyRequested);

    connect(m_breadcrumbBar, &JosekiTreeBreadcrumbBar::plyRequested, this, &JosekiTreeWindow::breadcrumbPlyRequested);
    connect(m_previewPane, &JosekiTreePreviewPane::flipRequested, this, &JosekiTreeWindow::previewFlipRequested);
    connect(m_previewPane, &JosekiTreePreviewPane::activateRequested, this, &JosekiTreeWindow::activateSelectedRequested);
    connect(m_splitter, &QSplitter::splitterMoved, this, &JosekiTreeWindow::onSplitterMoved);
}

// ------------------------------------------------------------
// 部品への受け渡し
// ------------------------------------------------------------

void JosekiTreeWindow::setPreviewWidget(QWidget *widget) { m_previewPane->setBoardWidget(widget); }

JosekiTreeWindow::FilterSettings JosekiTreeWindow::filterSettings() const { return m_toolBar->filterSettings(); }

void JosekiTreeWindow::setPinned(bool pinned, const QString &pinDescription)
{
    m_toolBar->setPinned(pinned, pinDescription);
}

void JosekiTreeWindow::setBreadcrumbs(const QList<BreadcrumbItem> &items, bool followsKifu)
{
    m_breadcrumbBar->setItems(items, followsKifu);
}

void JosekiTreeWindow::setNavigationEnabled(bool enabled) { m_breadcrumbBar->setKifuNavigationEnabled(enabled); }

void JosekiTreeWindow::setNavigationState(const NavigationState &state) { m_navigationBar->setState(state); }

void JosekiTreeWindow::setUndoState(bool canUndo, const QString &undoText)
{
    m_toolBar->setUndoState(canUndo, undoText);
    m_undoShortcutAction->setEnabled(canUndo);
}

bool JosekiTreeWindow::syncAutoDepth() { return m_toolBar->syncAutoDepth(); }

bool JosekiTreeWindow::isPreviewVisible() const { return m_previewPane->isVisible(); }

void JosekiTreeWindow::setBuilding(bool building)
{
    m_buildingLabel->setVisible(building);
}

void JosekiTreeWindow::setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                                   const QString &statusText, const QString &emptyMessage)
{
    m_buildingLabel->setVisible(false);
    m_treeView->setSnapshot(snapshot, rootLabel, emptyMessage);
    m_statusLabel->setText(statusText);
    m_toolBar->updateSearchCount();
}

void JosekiTreeWindow::setSelectionDetail(const QString &detailText, const QString &previewHeading,
                                          bool canActivateSelected, const QString &activateButtonText)
{
    m_detailLabel->setFullText(detailText);
    m_previewPane->setSelection(previewHeading, canActivateSelected, activateButtonText);
}

void JosekiTreeWindow::onPreviewToggled(bool visible)
{
    m_previewPane->setVisible(visible);
    emit previewVisibilityChanged(visible);
}

void JosekiTreeWindow::onSplitterMoved()
{
    if (!isPreviewVisible()) return;
    JosekiSettings::josekiTreeSplitterState.set(m_splitter->saveState());
}
