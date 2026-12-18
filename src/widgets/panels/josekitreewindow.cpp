/// @file josekitreewindow.cpp
/// @brief 定跡ツリードックのパネル UI 実装

#include "josekitreewindow.h"

#include "apptheme.h"
#include "elidelabel.h"
#include "flowlayout.h"
#include "josekisettings.h"
#include "panelbutton.h"
#include "plaintooltip.h"
#include "stepbuttons.h"

#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kMaxVisibleBreadcrumbs = 6;

QPushButton *makeCompactButton(const QString &text, const QString &toolTip, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(toolTip);
    AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return button;
}

/// パンくずの1手のボタン。QPushButton は文字が短くてもスタイルが最小の幅（Fusion・Breeze は80px）に広げ、
/// 「開始」の後ろだけ間隔が空くので、文字の幅で決まる平らな QToolButton にする
QToolButton *makeBreadcrumbButton(const QString &text, int ply, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setCursor(Qt::PointingHandCursor);
    button->setProperty("breadcrumbPly", ply);
    return button;
}

QWidget *makeLabeledPair(const QString &labelText, QWidget *control, QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *layout = new QHBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    auto *label = new QLabel(labelText, box);
    layout->addWidget(label);
    layout->addWidget(control);
    return box;
}

} // namespace

JosekiTreeWindow::JosekiTreeWindow(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("josekiTreeWindow"));
    setupUi();
    loadSettings();
}

JosekiTreeWindow::~JosekiTreeWindow() = default;

void JosekiTreeWindow::setupUi()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 6, 6, 4);
    rootLayout->setSpacing(4);

    rootLayout->addWidget(buildToolbar());
    rootLayout->addWidget(buildNavigationBar());

    // パンくずバー（現在局面へ至る棋譜手順・定跡ツリー内探索手順）
    m_breadcrumbBar = new QWidget(this);
    m_breadcrumbLayout = new QHBoxLayout(m_breadcrumbBar);
    m_breadcrumbLayout->setContentsMargins(2, 0, 2, 0);
    m_breadcrumbLayout->setSpacing(2);
    m_breadcrumbBar->setVisible(false);
    rootLayout->addWidget(m_breadcrumbBar);

    // メイン領域（左: 定跡ツリー図 / 右: ミニ盤面プレビュー）
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_treeView = new JosekiTreeView(m_splitter);
    m_splitter->addWidget(m_treeView);
    m_splitter->addWidget(buildPreviewPane());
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

    connect(m_splitter, &QSplitter::splitterMoved, this, &JosekiTreeWindow::onSplitterMoved);
    connect(m_treeView, &JosekiTreeView::fittingMaxDepthChanged, this, &JosekiTreeWindow::onFittingMaxDepthChanged);
    connect(m_treeView, &JosekiTreeView::autoDepthToggled, this, &JosekiTreeWindow::onAutoDepthToggled);
    setNavigationState(NavigationState{});
}

QWidget *JosekiTreeWindow::buildNavigationBar()
{
    auto *bar = new QWidget(this);
    auto *flow = new FlowLayout(bar, 2, 8, 4);

    m_stepButtons = new StepButtons(Qt::Horizontal, QStringLiteral("josekiTreeNav"), bar);
    m_stepButtons->setObjectName(QStringLiteral("josekiTreeNavigation"));
    m_stepButtons->firstButton()->setToolTip(tr("最初に戻る（定跡ツリー内）"));
    m_stepButtons->back10Button()->setToolTip(tr("10手戻る（定跡ツリー内）"));
    m_stepButtons->prevButton()->setToolTip(tr("1手戻る（定跡ツリー内）"));
    m_stepButtons->nextButton()->setToolTip(tr("1手進む（定跡ツリー内）"));
    m_stepButtons->fwd10Button()->setToolTip(tr("10手進む（定跡ツリー内）"));
    m_stepButtons->lastButton()->setToolTip(tr("最後に進む（定跡ツリー内）"));

    auto *branchBox = new QWidget(bar);
    auto *branchLayout = new QHBoxLayout(branchBox);
    branchLayout->setContentsMargins(0, 0, 0, 0);
    branchLayout->setSpacing(3);

    m_prevBranchButton = new QPushButton(tr("◀ 分岐"), branchBox);
    m_prevBranchButton->setObjectName(QStringLiteral("josekiTreeNavPrevBranch"));
    m_prevBranchButton->setToolTip(tr("前の分岐点へ戻る（無ければ最初に戻る・定跡ツリー内）"));
    PanelButton::setup(m_prevBranchButton);

    m_nextBranchButton = new QPushButton(tr("分岐 ▶"), branchBox);
    m_nextBranchButton->setObjectName(QStringLiteral("josekiTreeNavNextBranch"));
    m_nextBranchButton->setToolTip(tr("次の分岐点まで進む（無ければ最後まで進む・定跡ツリー内）"));
    PanelButton::setup(m_nextBranchButton);

    branchLayout->addWidget(m_prevBranchButton);
    branchLayout->addWidget(m_nextBranchButton);

    for (QPushButton *btn : {m_stepButtons->back10Button(), m_stepButtons->prevButton(),
                             m_stepButtons->nextButton(), m_stepButtons->fwd10Button(),
                             m_prevBranchButton, m_nextBranchButton}) {
        btn->setAutoRepeat(true);
        btn->setAutoRepeatDelay(400);
        btn->setAutoRepeatInterval(150);
    }

    auto *plyBox = new QWidget(bar);
    auto *plyLayout = new QHBoxLayout(plyBox);
    plyLayout->setContentsMargins(0, 0, 0, 0);
    plyLayout->setSpacing(4);
    plyLayout->addWidget(new QLabel(tr("手数:"), plyBox));

    m_plySpin = new QSpinBox(plyBox);
    m_plySpin->setObjectName(QStringLiteral("josekiTreePlySpin"));
    m_plySpin->setRange(0, 0);
    m_plySpin->setKeyboardTracking(false);
    m_plySpin->setMinimumWidth(68);
    m_plySpin->setToolTip(tr("移動したい手数を入力して Enter でその手数の局面へ移動します（定跡ツリー内）"));
    plyLayout->addWidget(m_plySpin);

    m_maxPlyLabel = new QLabel(plyBox);
    m_maxPlyLabel->setObjectName(QStringLiteral("josekiTreeMaxPly"));
    m_maxPlyLabel->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_maxPlyLabel, AppTheme::Role::MutedText);
    plyLayout->addWidget(m_maxPlyLabel);

    flow->addWidget(m_stepButtons);
    flow->addWidget(branchBox);
    flow->addWidget(plyBox);

    m_stepButtons->back10Button()->setProperty("stepDelta", -10);
    m_stepButtons->prevButton()->setProperty("stepDelta", -1);
    m_stepButtons->nextButton()->setProperty("stepDelta", 1);
    m_stepButtons->fwd10Button()->setProperty("stepDelta", 10);

    connect(m_stepButtons->firstButton(), &QPushButton::clicked, this, &JosekiTreeWindow::navigateFirstRequested);
    connect(m_stepButtons->back10Button(), &QPushButton::clicked, this, &JosekiTreeWindow::onStepButtonClicked);
    connect(m_stepButtons->prevButton(), &QPushButton::clicked, this, &JosekiTreeWindow::onStepButtonClicked);
    connect(m_stepButtons->nextButton(), &QPushButton::clicked, this, &JosekiTreeWindow::onStepButtonClicked);
    connect(m_stepButtons->fwd10Button(), &QPushButton::clicked, this, &JosekiTreeWindow::onStepButtonClicked);
    connect(m_stepButtons->lastButton(), &QPushButton::clicked, this, &JosekiTreeWindow::navigateLastRequested);
    connect(m_prevBranchButton, &QPushButton::clicked, this, &JosekiTreeWindow::navigatePrevBranchRequested);
    connect(m_nextBranchButton, &QPushButton::clicked, this, &JosekiTreeWindow::navigateNextBranchRequested);
    connect(m_plySpin, &QSpinBox::valueChanged, this, &JosekiTreeWindow::onPlySpinValueChanged);
    return bar;
}

QWidget *JosekiTreeWindow::buildToolbar()
{
    auto *toolbar = new QWidget(this);
    auto *flow = new FlowLayout(toolbar, 0, 8, 4);

    m_rootModeCombo = new QComboBox(toolbar);
    m_rootModeCombo->setObjectName(QStringLiteral("josekiTreeRootMode"));
    m_rootModeCombo->addItem(tr("現在局面から"), static_cast<int>(RootMode::FollowCurrent));
    m_rootModeCombo->addItem(tr("開始局面から"), static_cast<int>(RootMode::StartPosition));
    m_rootModeCombo->setToolTip(tr("定跡ツリーの起点にする局面を選びます"));
    flow->addWidget(m_rootModeCombo);

    m_pinButton = makeCompactButton(tr("起点固定"), tr("現在の起点局面を固定し、棋譜を動かしても起点を変えない"), toolbar);
    m_pinButton->setObjectName(QStringLiteral("josekiTreePin"));
    m_pinButton->setCheckable(true);
    flow->addWidget(m_pinButton);

    addFilterControls(toolbar, flow);
    addDisplayControls(toolbar, flow);

    connect(m_rootModeCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeWindow::onRootModeChanged);
    connect(m_pinButton, &QPushButton::toggled, this, &JosekiTreeWindow::onPinButtonToggled);
    return toolbar;
}

void JosekiTreeWindow::addFilterControls(QWidget *toolbar, QLayout *flow)
{
    m_depthSpin = new QSpinBox(toolbar);
    m_depthSpin->setObjectName(QStringLiteral("josekiTreeDepth"));
    m_depthSpin->setRange(JosekiTree::Options::kMinDepth, JosekiTree::Options::kMaxDepth);
    m_depthSpin->setToolTip(tr("起点局面から何手先まで自動で展開するか"));
    flow->addWidget(makeLabeledPair(tr("深さ:"), m_depthSpin, toolbar));

    m_movesSpin = new QSpinBox(toolbar);
    m_movesSpin->setObjectName(QStringLiteral("josekiTreeMovesPerPos"));
    m_movesSpin->setRange(1, JosekiTree::Options::kMaxMovesPerPosition);
    m_movesSpin->setToolTip(tr("1つの局面から展開する定跡手の最大数"));
    flow->addWidget(makeLabeledPair(tr("分岐:"), m_movesSpin, toolbar));

    m_minRatioSpin = new QDoubleSpinBox(toolbar);
    m_minRatioSpin->setObjectName(QStringLiteral("josekiTreeMinRatio"));
    m_minRatioSpin->setRange(0.0, 100.0);
    m_minRatioSpin->setDecimals(1);
    m_minRatioSpin->setSingleStep(1.0);
    m_minRatioSpin->setSuffix(QStringLiteral("%"));
    m_minRatioSpin->setToolTip(tr("出現比率がこの値未満の手を省略します（出現頻度の無い定跡では絞り込みません）"));
    flow->addWidget(makeLabeledPair(tr("比率:"), m_minRatioSpin, toolbar));

    m_minFreqSpin = new QSpinBox(toolbar);
    m_minFreqSpin->setObjectName(QStringLiteral("josekiTreeMinFreq"));
    m_minFreqSpin->setRange(0, JosekiSettings::josekiTreeMinFrequency.maximum());
    m_minFreqSpin->setSpecialValueText(tr("なし"));
    m_minFreqSpin->setMaximumWidth(80);
    m_minFreqSpin->setToolTip(tr("出現頻度がこの値未満の手を省略します（0で制限なし）"));
    flow->addWidget(makeLabeledPair(tr("頻度:"), m_minFreqSpin, toolbar));

    m_maxNodesSpin = new QSpinBox(toolbar);
    m_maxNodesSpin->setObjectName(QStringLiteral("josekiTreeMaxNodes"));
    m_maxNodesSpin->setRange(JosekiTree::Options::kMinMaxNodes, JosekiTree::Options::kHardMaxNodes);
    m_maxNodesSpin->setSingleStep(50);
    m_maxNodesSpin->setToolTip(tr("同時に表示するノード数の上限（巨大定跡で重くならないための安全上限）"));
    flow->addWidget(makeLabeledPair(tr("上限:"), m_maxNodesSpin, toolbar));

    m_sortCombo = new QComboBox(toolbar);
    m_sortCombo->setObjectName(QStringLiteral("josekiTreeSort"));
    m_sortCombo->addItem(tr("ファイル順"), static_cast<int>(JosekiTree::SortOrder::BookOrder));
    m_sortCombo->addItem(tr("出現頻度順"), static_cast<int>(JosekiTree::SortOrder::Frequency));
    m_sortCombo->addItem(tr("評価値順"), static_cast<int>(JosekiTree::SortOrder::Value));
    m_sortCombo->setToolTip(tr("各局面の定跡手の優先順"));
    flow->addWidget(makeLabeledPair(tr("順:"), m_sortCombo, toolbar));

    connect(m_depthSpin, &QSpinBox::valueChanged, this, &JosekiTreeWindow::onDepthSpinChanged);
    connect(m_movesSpin, &QSpinBox::valueChanged, this, &JosekiTreeWindow::onFilterControlChanged);
    connect(m_minRatioSpin, &QDoubleSpinBox::valueChanged, this, &JosekiTreeWindow::onFilterControlChanged);
    connect(m_minFreqSpin, &QSpinBox::valueChanged, this, &JosekiTreeWindow::onFilterControlChanged);
    connect(m_maxNodesSpin, &QSpinBox::valueChanged, this, &JosekiTreeWindow::onFilterControlChanged);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeWindow::onSortOrderChanged);
}

void JosekiTreeWindow::addDisplayControls(QWidget *toolbar, QLayout *flow)
{
    m_subLabelCombo = new QComboBox(toolbar);
    m_subLabelCombo->setObjectName(QStringLiteral("josekiTreeSubLabel"));
    m_subLabelCombo->addItem(tr("1行（コンパクト）"), static_cast<int>(JosekiTreeView::SubLabelMode::None));
    m_subLabelCombo->addItem(tr("比率・評価値"), static_cast<int>(JosekiTreeView::SubLabelMode::RatioAndValue));
    m_subLabelCombo->addItem(tr("評価値・深さ"), static_cast<int>(JosekiTreeView::SubLabelMode::ValueAndDepth));
    m_subLabelCombo->addItem(tr("出現頻度"), static_cast<int>(JosekiTreeView::SubLabelMode::Frequency));
    m_subLabelCombo->setToolTip(tr("各ノードの2行目に表示する情報"));
    flow->addWidget(makeLabeledPair(tr("表示:"), m_subLabelCombo, toolbar));

    m_searchEdit = new QLineEdit(toolbar);
    m_searchEdit->setObjectName(QStringLiteral("josekiTreeSearch"));
    m_searchEdit->setPlaceholderText(tr("指し手・コメント検索"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(155);
    m_searchEdit->setMaximumWidth(190);
    m_searchCountLabel = new QLabel(toolbar);
    AppTheme::setRole(m_searchCountLabel, AppTheme::Role::MutedText);
    m_searchCountLabel->setVisible(false);
    auto *searchBox = new QWidget(toolbar);
    auto *searchLayout = new QHBoxLayout(searchBox);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    searchLayout->setSpacing(4);
    searchLayout->addWidget(m_searchEdit);
    searchLayout->addWidget(m_searchCountLabel);
    flow->addWidget(searchBox);

    m_previewButton = makeCompactButton(tr("盤面"), tr("選択中ノードのミニ盤面プレビューを表示/非表示"), toolbar);
    m_previewButton->setObjectName(QStringLiteral("josekiTreePreviewToggle"));
    m_previewButton->setCheckable(true);
    flow->addWidget(m_previewButton);

    m_resetButton = makeCompactButton(tr("展開リセット"), tr("個別に追加展開・全表示した枝を初期状態に戻す"), toolbar);
    m_resetButton->setObjectName(QStringLiteral("josekiTreeResetExpansions"));
    flow->addWidget(m_resetButton);

    m_undoButton = makeCompactButton(tr("元に戻す"), tr("直前の定跡の変更を元に戻す"), toolbar);
    m_undoButton->setObjectName(QStringLiteral("josekiTreeUndo"));
    m_undoButton->setIcon(QIcon(QStringLiteral(":/images/actions/editUndo.svg")));
    m_undoButton->setEnabled(false);
    flow->addWidget(m_undoButton);
    m_undoShortcutAction = new QAction(tr("元に戻す"), this);
    m_undoShortcutAction->setShortcuts(QKeySequence::Undo);
    m_undoShortcutAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_undoShortcutAction->setEnabled(false);
    addAction(m_undoShortcutAction);

    connect(m_subLabelCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeWindow::onSubLabelModeChanged);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &JosekiTreeWindow::onSearchTextChanged);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &JosekiTreeWindow::onSearchReturnPressed);
    connect(m_previewButton, &QPushButton::toggled, this, &JosekiTreeWindow::onPreviewToggled);
    connect(m_resetButton, &QPushButton::clicked, this, &JosekiTreeWindow::onResetButtonClicked);
    connect(m_undoButton, &QPushButton::clicked, this, &JosekiTreeWindow::undoRequested);
    connect(m_undoShortcutAction, &QAction::triggered, this, &JosekiTreeWindow::undoRequested);
}

QWidget *JosekiTreeWindow::buildPreviewPane()
{
    m_previewContainer = new QWidget(m_splitter);
    m_previewContainer->setMinimumWidth(200);
    auto *layout = new QVBoxLayout(m_previewContainer);
    layout->setContentsMargins(4, 2, 2, 2);
    layout->setSpacing(4);

    // 見出し・盤面反転・局面移動を1行にまとめ、ミニ盤面の縦スペースを最大化する
    auto *headerLayout = new QHBoxLayout();
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    m_previewHeadingLabel = new ElideLabel(m_previewContainer);
    m_previewHeadingLabel->setFullText(tr("局面プレビュー"));
    AppTheme::setRole(m_previewHeadingLabel, AppTheme::Role::AccentBoldText);
    headerLayout->addWidget(m_previewHeadingLabel, 1);

    m_flipPreviewButton = makeCompactButton(tr("反転"), tr("プレビュー盤面を回転する"), m_previewContainer);
    m_flipPreviewButton->setObjectName(QStringLiteral("josekiTreePreviewFlip"));
    connect(m_flipPreviewButton, &QPushButton::clicked, this, &JosekiTreeWindow::previewFlipRequested);
    headerLayout->addWidget(m_flipPreviewButton);

    m_activateButton = makeCompactButton(tr("この局面へ移動"), tr("選択中の局面へ移動する"), m_previewContainer);
    m_activateButton->setObjectName(QStringLiteral("josekiTreeActivate"));
    m_activateButton->setEnabled(false);
    connect(m_activateButton, &QPushButton::clicked, this, &JosekiTreeWindow::activateSelectedRequested);
    headerLayout->addWidget(m_activateButton);

    layout->addLayout(headerLayout);

    m_previewHostLayout = new QVBoxLayout();
    m_previewHostLayout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(m_previewHostLayout, 1);

    return m_previewContainer;
}

void JosekiTreeWindow::setPreviewWidget(QWidget *widget)
{
    if (!widget || !m_previewHostLayout) return;
    widget->setParent(m_previewContainer);
    m_previewHostLayout->addWidget(widget, 1);
}

void JosekiTreeWindow::loadSettings()
{
    m_loadingSettings = true;

    const int rootIdx = m_rootModeCombo->findData(JosekiSettings::josekiTreeRootMode());
    if (rootIdx >= 0) m_rootModeCombo->setCurrentIndex(rootIdx);

    const bool autoDepth = JosekiSettings::josekiTreeAutoDepth();
    m_treeView->setAutoDepthEnabled(autoDepth);
    m_depthSpin->setValue(autoDepth ? m_treeView->fittingMaxDepth() : JosekiSettings::josekiTreeMaxDepth());
    updateDepthSpinToolTip();
    m_movesSpin->setValue(JosekiSettings::josekiTreeMovesPerPosition());
    m_minRatioSpin->setValue(JosekiSettings::josekiTreeMinRatioPercent());
    m_minFreqSpin->setValue(JosekiSettings::josekiTreeMinFrequency());
    m_maxNodesSpin->setValue(JosekiSettings::josekiTreeMaxNodes());

    const int sortIdx = m_sortCombo->findData(JosekiSettings::josekiTreeSortOrder());
    if (sortIdx >= 0) m_sortCombo->setCurrentIndex(sortIdx);

    const int subIdx = m_subLabelCombo->findData(static_cast<int>(m_treeView->subLabelMode()));
    if (subIdx >= 0) m_subLabelCombo->setCurrentIndex(subIdx);

    const bool previewVisible = JosekiSettings::josekiTreePreviewVisible();
    m_previewButton->setChecked(previewVisible);
    applyPreviewVisibility(previewVisible);

    const QByteArray splitterState = JosekiSettings::josekiTreeSplitterState();
    if (!splitterState.isEmpty()) {
        m_splitter->restoreState(splitterState);
    } else {
        m_splitter->setSizes({720, 320});
    }

    m_loadingSettings = false;
}

void JosekiTreeWindow::saveFilterSettings() const
{
    const bool autoDepth = isAutoDepth();
    JosekiSettings::josekiTreeRootMode.set(m_rootModeCombo->currentData().toInt());
    JosekiSettings::josekiTreeAutoDepth.set(autoDepth);
    if (!autoDepth) JosekiSettings::josekiTreeMaxDepth.set(m_depthSpin->value());
    JosekiSettings::josekiTreeMovesPerPosition.set(m_movesSpin->value());
    JosekiSettings::josekiTreeMinRatioPercent.set(m_minRatioSpin->value());
    JosekiSettings::josekiTreeMinFrequency.set(m_minFreqSpin->value());
    JosekiSettings::josekiTreeMaxNodes.set(m_maxNodesSpin->value());
    JosekiSettings::josekiTreeSortOrder.set(m_sortCombo->currentData().toInt());
}

JosekiTreeWindow::FilterSettings JosekiTreeWindow::filterSettings() const
{
    FilterSettings s;
    s.rootMode = static_cast<RootMode>(m_rootModeCombo->currentData().toInt());
    s.maxDepth = m_depthSpin->value();
    s.maxMovesPerPosition = m_movesSpin->value();
    s.minRatioPercent = m_minRatioSpin->value();
    s.minFrequency = m_minFreqSpin->value();
    s.maxNodes = m_maxNodesSpin->value();
    s.sortOrder = static_cast<JosekiTree::SortOrder>(m_sortCombo->currentData().toInt());
    return s;
}

void JosekiTreeWindow::setPinned(bool pinned, const QString &pinDescription)
{
    m_pinned = pinned;
    const bool prev = m_pinButton->blockSignals(true);
    m_pinButton->setChecked(pinned);
    m_pinButton->blockSignals(prev);
    m_pinButton->setText(pinned ? tr("固定中") : tr("起点固定"));
    m_pinButton->setToolTip(pinned && !pinDescription.isEmpty()
                                ? plainToolTip(tr("固定中の起点: %1（クリックで解除）").arg(pinDescription))
                                : tr("現在の起点局面を固定し、棋譜を動かしても起点を変えない"));
    m_rootModeCombo->setEnabled(!pinned);
}

void JosekiTreeWindow::setBreadcrumbs(const QList<BreadcrumbItem> &items, bool followsKifu)
{
    m_breadcrumbsFollowKifu = followsKifu;
    // 既存のパンくずボタンを破棄（delete を使わず deleteLater で管理）
    const QList<QWidget *> oldWidgets = m_breadcrumbBar->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *w : oldWidgets) {
        m_breadcrumbLayout->removeWidget(w);
        w->deleteLater();
    }

    if (items.size() <= 1) {
        m_breadcrumbBar->setVisible(false);
        return;
    }

    const bool clickable = !m_breadcrumbsFollowKifu || m_navigationEnabled;
    const qsizetype startIdx = (items.size() > kMaxVisibleBreadcrumbs)
        ? (items.size() - kMaxVisibleBreadcrumbs)
        : 0;
    if (startIdx > 0) {
        auto *firstBtn = makeBreadcrumbButton(items.constFirst().label, items.constFirst().ply, m_breadcrumbBar);
        firstBtn->setEnabled(clickable);
        connect(firstBtn, &QToolButton::clicked, this, &JosekiTreeWindow::onBreadcrumbButtonClicked);
        m_breadcrumbLayout->addWidget(firstBtn);
        m_breadcrumbLayout->addWidget(new QLabel(QStringLiteral("› … ›"), m_breadcrumbBar));
    }

    int buttonTextInset = 0; // ボタンの文字の左の余白。見出しも同じだけ空け、前の「›」との間隔をそろえる
    for (qsizetype i = startIdx; i < items.size(); ++i) {
        if (i > startIdx) m_breadcrumbLayout->addWidget(new QLabel(QStringLiteral("›"), m_breadcrumbBar));
        const BreadcrumbItem &item = items.at(i);
        const bool isLast = (i == items.size() - 1);
        if (isLast) {
            auto *cur = new QLabel(item.label, m_breadcrumbBar);
            AppTheme::setRole(cur, AppTheme::Role::AccentBoldText);
            cur->setContentsMargins(buttonTextInset, 0, 0, 0);
            m_breadcrumbLayout->addWidget(cur);
        } else {
            auto *btn = makeBreadcrumbButton(item.label, item.ply, m_breadcrumbBar);
            btn->setEnabled(clickable);
            connect(btn, &QToolButton::clicked, this, &JosekiTreeWindow::onBreadcrumbButtonClicked);
            m_breadcrumbLayout->addWidget(btn);
            buttonTextInset = qMax(0, (btn->sizeHint().width() - btn->fontMetrics().horizontalAdvance(item.label)) / 2);
        }
    }
    auto *spacer = new QWidget(m_breadcrumbBar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_breadcrumbLayout->addWidget(spacer, 1);
    m_breadcrumbBar->setVisible(true);
}

void JosekiTreeWindow::setNavigationEnabled(bool enabled)
{
    if (m_navigationEnabled == enabled) return;
    m_navigationEnabled = enabled;
    updateBreadcrumbEnabledState();
}

void JosekiTreeWindow::updateBreadcrumbEnabledState()
{
    if (!m_breadcrumbBar) return;
    const bool clickable = !m_breadcrumbsFollowKifu || m_navigationEnabled;
    const QList<QToolButton *> buttons =
        m_breadcrumbBar->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly);
    for (QToolButton *btn : buttons) {
        btn->setEnabled(clickable);
    }
}

void JosekiTreeWindow::setNavigationState(const NavigationState &state)
{
    if (!m_stepButtons || !m_plySpin || !m_maxPlyLabel) return;
    m_updatingNavigation = true;

    m_stepButtons->firstButton()->setEnabled(state.canGoBack);
    m_stepButtons->back10Button()->setEnabled(state.canGoBack);
    m_stepButtons->prevButton()->setEnabled(state.canGoBack);
    m_stepButtons->nextButton()->setEnabled(state.canGoForward);
    m_stepButtons->fwd10Button()->setEnabled(state.canGoForward);
    m_stepButtons->lastButton()->setEnabled(state.canGoForward);
    if (m_prevBranchButton) m_prevBranchButton->setEnabled(state.canGoBack);
    if (m_nextBranchButton) m_nextBranchButton->setEnabled(state.canGoForward);

    const int minPly = qMax(0, state.minPly);
    const int maxInput = qMax(minPly, state.inputMaxPly);
    const int curPly = qBound(minPly, state.currentPly, maxInput);
    m_plySpin->setRange(minPly, maxInput);
    m_plySpin->setValue(curPly);
    m_plySpin->setEnabled(state.enabled && minPly < maxInput);

    if (!state.enabled && state.maxPly <= state.minPly) {
        m_maxPlyLabel->setText(state.minPly > 0 ? tr("/ %1手目").arg(state.minPly) : tr("/ —"));
    } else if (state.maxPlyTruncated) {
        m_maxPlyLabel->setText(tr("/ %1+手目").arg(state.maxPly));
    } else {
        m_maxPlyLabel->setText(tr("/ %1手目").arg(state.maxPly));
    }

    m_updatingNavigation = false;
}

void JosekiTreeWindow::setUndoState(bool canUndo, const QString &undoText)
{
    if (!m_undoButton) return;
    m_undoButton->setEnabled(canUndo);
    if (m_undoShortcutAction) m_undoShortcutAction->setEnabled(canUndo);
    const QString shortcut = QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText);
    const QString tip = undoText.isEmpty()
        ? (shortcut.isEmpty() ? tr("直前の定跡の変更を元に戻す") : tr("直前の定跡の変更を元に戻す (%1)").arg(shortcut))
        : (shortcut.isEmpty() ? tr("元に戻す: %1").arg(undoText) : tr("元に戻す: %1 (%2)").arg(undoText, shortcut));
    m_undoButton->setToolTip(plainToolTip(tip));
}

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
    const QString query = m_searchEdit->text().trimmed();
    m_searchCountLabel->setVisible(!query.isEmpty());
    if (!query.isEmpty()) {
        m_searchCountLabel->setText(tr("%1件").arg(m_treeView->searchMatchCount()));
    }
}

void JosekiTreeWindow::setSelectionDetail(const QString &detailText, const QString &previewHeading,
                                          bool canActivateSelected, const QString &activateButtonText)
{
    m_detailLabel->setFullText(detailText);
    m_previewHeadingLabel->setFullText(previewHeading);
    m_activateButton->setEnabled(canActivateSelected);
    m_activateButton->setText(activateButtonText.isEmpty() ? tr("この局面へ移動") : activateButtonText);
}

void JosekiTreeWindow::setAutoDepth(bool enabled)
{
    const bool modeChanged = (isAutoDepth() != enabled);
    if (m_treeView) m_treeView->setAutoDepthEnabled(enabled);
    updateDepthSpinToolTip();
    const bool depthChanged = enabled ? syncAutoDepth() : false;
    if (!m_loadingSettings && (modeChanged || depthChanged)) {
        saveFilterSettings();
        if (depthChanged) emit filterSettingsChanged();
    }
}

bool JosekiTreeWindow::syncAutoDepth()
{
    if (!isAutoDepth() || !m_treeView || !m_depthSpin) return false;
    const int target = m_treeView->fittingMaxDepth();
    if (m_depthSpin->value() == target) return false;
    const bool prev = m_depthSpin->blockSignals(true);
    m_depthSpin->setValue(target);
    m_depthSpin->blockSignals(prev);
    return true;
}

void JosekiTreeWindow::updateDepthSpinToolTip()
{
    if (!m_depthSpin) return;
    m_depthSpin->setToolTip(isAutoDepth()
                                ? tr("起点局面から何手先まで自動で展開するか（横幅に合わせて自動調整中）")
                                : tr("起点局面から何手先まで自動で展開するか"));
}

bool JosekiTreeWindow::isPreviewVisible() const
{
    return m_previewContainer && m_previewContainer->isVisible();
}

void JosekiTreeWindow::applyPreviewVisibility(bool visible)
{
    m_previewContainer->setVisible(visible);
}

void JosekiTreeWindow::onRootModeChanged(int index)
{
    Q_UNUSED(index)
    if (m_loadingSettings) return;
    saveFilterSettings();
    emit filterSettingsChanged();
}

void JosekiTreeWindow::onDepthSpinChanged()
{
    if (m_loadingSettings) return;
    if (m_treeView) m_treeView->setAutoDepthEnabled(false);
    updateDepthSpinToolTip();
    saveFilterSettings();
    emit filterSettingsChanged();
}

void JosekiTreeWindow::onFittingMaxDepthChanged(int maxDepth)
{
    if (m_loadingSettings || !isAutoDepth() || !m_depthSpin) return;
    if (m_depthSpin->value() == maxDepth) return;
    const bool prev = m_depthSpin->blockSignals(true);
    m_depthSpin->setValue(maxDepth);
    m_depthSpin->blockSignals(prev);
    emit filterSettingsChanged();
}

void JosekiTreeWindow::onAutoDepthToggled(bool enabled)
{
    // m_treeView はシグナル送出前に自身の状態を更新済みのため、ツールチップ同期と設定保存を確実に行う
    if (m_treeView) m_treeView->setAutoDepthEnabled(enabled);
    updateDepthSpinToolTip();
    const bool depthChanged = enabled ? syncAutoDepth() : false;
    if (!m_loadingSettings) {
        saveFilterSettings();
        if (depthChanged) emit filterSettingsChanged();
    }
}

void JosekiTreeWindow::onResetButtonClicked()
{
    if (m_treeView) m_treeView->setAutoDepthEnabled(true);
    updateDepthSpinToolTip();
    (void)syncAutoDepth();
    if (!m_loadingSettings) saveFilterSettings();
    emit resetExpansionsRequested();
}

void JosekiTreeWindow::onFilterControlChanged()
{
    if (m_loadingSettings) return;
    saveFilterSettings();
    emit filterSettingsChanged();
}

void JosekiTreeWindow::onSortOrderChanged(int index)
{
    Q_UNUSED(index)
    if (m_loadingSettings) return;
    saveFilterSettings();
    emit filterSettingsChanged();
}

void JosekiTreeWindow::onSubLabelModeChanged(int index)
{
    Q_UNUSED(index)
    if (m_loadingSettings) return;
    const auto mode = static_cast<JosekiTreeView::SubLabelMode>(m_subLabelCombo->currentData().toInt());
    m_treeView->setSubLabelMode(mode);
}

void JosekiTreeWindow::onPinButtonToggled(bool checked)
{
    if (m_loadingSettings) return;
    emit pinToggled(checked);
}

void JosekiTreeWindow::onSearchTextChanged(const QString &text)
{
    m_treeView->setSearchFilter(text);
    const QString trimmed = text.trimmed();
    m_searchCountLabel->setVisible(!trimmed.isEmpty());
    if (!trimmed.isEmpty()) {
        m_searchCountLabel->setText(tr("%1件").arg(m_treeView->searchMatchCount()));
    }
}

void JosekiTreeWindow::onSearchReturnPressed()
{
    m_treeView->jumpToNextSearchMatch();
}

void JosekiTreeWindow::onPreviewToggled(bool checked)
{
    if (m_loadingSettings) return;
    JosekiSettings::josekiTreePreviewVisible.set(checked);
    applyPreviewVisibility(checked);
    emit previewVisibilityChanged(checked);
}

void JosekiTreeWindow::onSplitterMoved(int pos, int index)
{
    Q_UNUSED(pos)
    Q_UNUSED(index)
    if (m_loadingSettings || !isPreviewVisible()) return;
    JosekiSettings::josekiTreeSplitterState.set(m_splitter->saveState());
}

void JosekiTreeWindow::onBreadcrumbButtonClicked()
{
    auto *btn = qobject_cast<QToolButton *>(sender());
    if (!btn) return;
    bool ok = false;
    const int ply = btn->property("breadcrumbPly").toInt(&ok);
    if (ok) emit breadcrumbPlyRequested(ply);
}

void JosekiTreeWindow::onStepButtonClicked()
{
    auto *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;
    bool ok = false;
    const int delta = btn->property("stepDelta").toInt(&ok);
    if (ok && delta != 0) emit navigateStepRequested(delta);
}

void JosekiTreeWindow::onPlySpinValueChanged(int value)
{
    if (m_loadingSettings || m_updatingNavigation) return;
    emit navigateToPlyRequested(value);
}
