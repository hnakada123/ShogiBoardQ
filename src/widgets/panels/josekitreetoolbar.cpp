/// @file josekitreetoolbar.cpp
/// @brief 定跡ツリーの上の操作列の実装

#include "josekitreetoolbar.h"
#include "themeicons.h"

#include "apptheme.h"
#include "flowlayout.h"
#include "josekisettings.h"
#include "josekitreebutton.h"
#include "josekitreeview.h"
#include "plaintooltip.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

namespace {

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

void selectData(QComboBox *combo, int value)
{
    const int index = combo->findData(value);
    if (index >= 0) combo->setCurrentIndex(index);
}

} // namespace

JosekiTreeToolBar::JosekiTreeToolBar(QWidget *parent)
    : QWidget(parent)
    , m_rootModeCombo(new QComboBox(this))
{
    auto *flow = new FlowLayout(this, 0, 8, 4);

    m_rootModeCombo->setObjectName(QStringLiteral("josekiTreeRootMode"));
    m_rootModeCombo->addItem(tr("現在局面から"), static_cast<int>(RootMode::FollowCurrent));
    m_rootModeCombo->addItem(tr("開始局面から"), static_cast<int>(RootMode::StartPosition));
    m_rootModeCombo->setToolTip(tr("定跡ツリーの起点にする局面を選びます"));
    flow->addWidget(m_rootModeCombo);

    m_pinButton = JosekiTreeButton::create(tr("起点固定"), tr("現在の起点局面を固定し、棋譜を動かしても起点を変えない"), this);
    m_pinButton->setObjectName(QStringLiteral("josekiTreePin"));
    m_pinButton->setCheckable(true);
    flow->addWidget(m_pinButton);

    addFilterControls(flow);
    addDisplayControls(flow);
}

void JosekiTreeToolBar::addFilterControls(QLayout *flow)
{
    m_depthSpin = new QSpinBox(this);
    m_depthSpin->setObjectName(QStringLiteral("josekiTreeDepth"));
    m_depthSpin->setRange(JosekiTree::Options::kMinDepth, JosekiTree::Options::kMaxDepth);
    m_depthSpin->setToolTip(tr("起点局面から何手先まで自動で展開するか"));
    flow->addWidget(makeLabeledPair(tr("深さ:"), m_depthSpin, this));

    m_movesSpin = new QSpinBox(this);
    m_movesSpin->setObjectName(QStringLiteral("josekiTreeMovesPerPos"));
    m_movesSpin->setRange(1, JosekiTree::Options::kMaxMovesPerPosition);
    m_movesSpin->setToolTip(tr("1つの局面から展開する定跡手の最大数"));
    flow->addWidget(makeLabeledPair(tr("分岐:"), m_movesSpin, this));

    m_minRatioSpin = new QDoubleSpinBox(this);
    m_minRatioSpin->setObjectName(QStringLiteral("josekiTreeMinRatio"));
    m_minRatioSpin->setRange(0.0, 100.0);
    m_minRatioSpin->setDecimals(1);
    m_minRatioSpin->setSingleStep(1.0);
    m_minRatioSpin->setSuffix(QStringLiteral("%"));
    m_minRatioSpin->setToolTip(tr("出現比率がこの値未満の手を省略します（出現頻度の無い定跡では絞り込みません）"));
    flow->addWidget(makeLabeledPair(tr("比率:"), m_minRatioSpin, this));

    m_minFreqSpin = new QSpinBox(this);
    m_minFreqSpin->setObjectName(QStringLiteral("josekiTreeMinFreq"));
    m_minFreqSpin->setRange(0, JosekiSettings::josekiTreeMinFrequency.maximum());
    m_minFreqSpin->setSpecialValueText(tr("なし"));
    m_minFreqSpin->setMaximumWidth(80);
    m_minFreqSpin->setToolTip(tr("出現頻度がこの値未満の手を省略します（0で制限なし。出現頻度の無い局面では省略しません）"));
    flow->addWidget(makeLabeledPair(tr("頻度:"), m_minFreqSpin, this));

    m_maxNodesSpin = new QSpinBox(this);
    m_maxNodesSpin->setObjectName(QStringLiteral("josekiTreeMaxNodes"));
    m_maxNodesSpin->setRange(JosekiTree::Options::kMinMaxNodes, JosekiTree::Options::kHardMaxNodes);
    m_maxNodesSpin->setSingleStep(50);
    m_maxNodesSpin->setToolTip(tr("同時に表示するノード数の上限（巨大定跡で重くならないための安全上限）"));
    flow->addWidget(makeLabeledPair(tr("上限:"), m_maxNodesSpin, this));

    m_sortCombo = new QComboBox(this);
    m_sortCombo->setObjectName(QStringLiteral("josekiTreeSort"));
    m_sortCombo->addItem(tr("ファイル順"), static_cast<int>(JosekiTree::SortOrder::BookOrder));
    m_sortCombo->addItem(tr("出現頻度順"), static_cast<int>(JosekiTree::SortOrder::Frequency));
    m_sortCombo->addItem(tr("評価値順"), static_cast<int>(JosekiTree::SortOrder::Value));
    m_sortCombo->setToolTip(tr("各局面の定跡手の優先順"));
    flow->addWidget(makeLabeledPair(tr("順:"), m_sortCombo, this));
}

void JosekiTreeToolBar::addDisplayControls(QLayout *flow)
{
    m_subLabelCombo = new QComboBox(this);
    m_subLabelCombo->setObjectName(QStringLiteral("josekiTreeSubLabel"));
    m_subLabelCombo->addItem(tr("1行（コンパクト）"), static_cast<int>(JosekiTreeView::SubLabelMode::None));
    m_subLabelCombo->addItem(tr("比率・評価値"), static_cast<int>(JosekiTreeView::SubLabelMode::RatioAndValue));
    m_subLabelCombo->addItem(tr("評価値・深さ"), static_cast<int>(JosekiTreeView::SubLabelMode::ValueAndDepth));
    m_subLabelCombo->addItem(tr("出現頻度"), static_cast<int>(JosekiTreeView::SubLabelMode::Frequency));
    m_subLabelCombo->setToolTip(tr("各ノードの2行目に表示する情報"));
    flow->addWidget(makeLabeledPair(tr("表示:"), m_subLabelCombo, this));

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName(QStringLiteral("josekiTreeSearch"));
    m_searchEdit->setPlaceholderText(tr("指し手・コメント検索"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(155);
    m_searchEdit->setMaximumWidth(190);
    m_searchCountLabel = new QLabel(this);
    AppTheme::setRole(m_searchCountLabel, AppTheme::Role::MutedText);
    m_searchCountLabel->setVisible(false);
    auto *searchBox = new QWidget(this);
    auto *searchLayout = new QHBoxLayout(searchBox);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    searchLayout->setSpacing(4);
    searchLayout->addWidget(m_searchEdit);
    searchLayout->addWidget(m_searchCountLabel);
    flow->addWidget(searchBox);

    m_previewButton = JosekiTreeButton::create(tr("盤面"), tr("選択中ノードのミニ盤面プレビューを表示/非表示"), this);
    m_previewButton->setObjectName(QStringLiteral("josekiTreePreviewToggle"));
    m_previewButton->setCheckable(true);
    flow->addWidget(m_previewButton);

    m_resetButton = JosekiTreeButton::create(tr("展開リセット"), tr("個別に追加展開・全表示した枝を初期状態に戻す"), this);
    m_resetButton->setObjectName(QStringLiteral("josekiTreeResetExpansions"));
    flow->addWidget(m_resetButton);

    m_undoButton = JosekiTreeButton::create(tr("元に戻す"), tr("直前の定跡の変更を元に戻す"), this);
    m_undoButton->setObjectName(QStringLiteral("josekiTreeUndo"));
    m_undoButton->setIcon(AppTheme::icon(QStringLiteral(":/images/actions/editUndo.svg")));
    m_undoButton->setEnabled(false);
    flow->addWidget(m_undoButton);
}

void JosekiTreeToolBar::attachTreeView(JosekiTreeView *view)
{
    Q_ASSERT(view && !m_view);
    m_view = view;
    // 保存した値を欄に入れてからつなぐ（戻しただけで保存や作り直しをしない）
    loadSettings();

    connect(m_rootModeCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_pinButton, &QPushButton::toggled, this, &JosekiTreeToolBar::pinToggled);
    connect(m_depthSpin, &QSpinBox::valueChanged, this, &JosekiTreeToolBar::onDepthEdited);
    connect(m_movesSpin, &QSpinBox::valueChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_minRatioSpin, &QDoubleSpinBox::valueChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_minFreqSpin, &QSpinBox::valueChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_maxNodesSpin, &QSpinBox::valueChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeToolBar::onFilterChanged);
    connect(m_subLabelCombo, &QComboBox::currentIndexChanged, this, &JosekiTreeToolBar::onSubLabelModeChanged);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &JosekiTreeToolBar::onSearchTextChanged);
    connect(m_searchEdit, &QLineEdit::returnPressed, m_view, &JosekiTreeView::jumpToNextSearchMatch);
    connect(m_previewButton, &QPushButton::toggled, this, &JosekiTreeToolBar::onPreviewToggled);
    connect(m_resetButton, &QPushButton::clicked, this, &JosekiTreeToolBar::onResetClicked);
    connect(m_undoButton, &QPushButton::clicked, this, &JosekiTreeToolBar::undoRequested);
    connect(m_view, &JosekiTreeView::fittingMaxDepthChanged, this, &JosekiTreeToolBar::onFittingMaxDepthChanged);
    connect(m_view, &JosekiTreeView::autoDepthToggled, this, &JosekiTreeToolBar::onAutoDepthToggled);
}

void JosekiTreeToolBar::loadSettings()
{
    const bool autoDepth = JosekiSettings::josekiTreeAutoDepth();
    m_view->setAutoDepthEnabled(autoDepth);
    m_depthSpin->setValue(autoDepth ? m_view->fittingMaxDepth() : JosekiSettings::josekiTreeMaxDepth());
    updateDepthToolTip();

    selectData(m_rootModeCombo, JosekiSettings::josekiTreeRootMode());
    m_movesSpin->setValue(JosekiSettings::josekiTreeMovesPerPosition());
    m_minRatioSpin->setValue(JosekiSettings::josekiTreeMinRatioPercent());
    m_minFreqSpin->setValue(JosekiSettings::josekiTreeMinFrequency());
    m_maxNodesSpin->setValue(JosekiSettings::josekiTreeMaxNodes());
    selectData(m_sortCombo, JosekiSettings::josekiTreeSortOrder());
    selectData(m_subLabelCombo, static_cast<int>(m_view->subLabelMode()));
    m_previewButton->setChecked(JosekiSettings::josekiTreePreviewVisible());
}

void JosekiTreeToolBar::saveFilterSettings() const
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

JosekiTreeToolBar::FilterSettings JosekiTreeToolBar::filterSettings() const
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

void JosekiTreeToolBar::setPinned(bool pinned, const QString &pinDescription)
{
    {
        const QSignalBlocker blocker(m_pinButton);
        m_pinButton->setChecked(pinned);
    }
    m_pinButton->setText(pinned ? tr("固定中") : tr("起点固定"));
    m_pinButton->setToolTip(pinned && !pinDescription.isEmpty()
                                ? plainToolTip(tr("固定中の起点: %1（クリックで解除）").arg(pinDescription))
                                : tr("現在の起点局面を固定し、棋譜を動かしても起点を変えない"));
    m_rootModeCombo->setEnabled(!pinned);
}

void JosekiTreeToolBar::setUndoState(bool canUndo, const QString &undoText)
{
    m_undoButton->setEnabled(canUndo);
    const QString shortcut = QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText);
    const QString tip = undoText.isEmpty()
        ? (shortcut.isEmpty() ? tr("直前の定跡の変更を元に戻す") : tr("直前の定跡の変更を元に戻す (%1)").arg(shortcut))
        : (shortcut.isEmpty() ? tr("元に戻す: %1").arg(undoText) : tr("元に戻す: %1 (%2)").arg(undoText, shortcut));
    m_undoButton->setToolTip(plainToolTip(tip));
}

bool JosekiTreeToolBar::isPreviewChecked() const { return m_previewButton->isChecked(); }

// ------------------------------------------------------------
// 深さ（自動の深さの正本は図）
// ------------------------------------------------------------

bool JosekiTreeToolBar::isAutoDepth() const { return m_view->isAutoDepthEnabled(); }

/// 深さの欄を、利用者の入力として扱わずに変える（変わったら true）
bool JosekiTreeToolBar::showDepth(int depth)
{
    if (m_depthSpin->value() == depth) return false;
    const QSignalBlocker blocker(m_depthSpin);
    m_depthSpin->setValue(depth);
    return true;
}

bool JosekiTreeToolBar::syncAutoDepth()
{
    return isAutoDepth() && showDepth(m_view->fittingMaxDepth());
}

void JosekiTreeToolBar::updateDepthToolTip()
{
    m_depthSpin->setToolTip(isAutoDepth()
                                ? tr("起点局面から何手先まで自動で展開するか（横幅に合わせて自動調整中）")
                                : tr("起点局面から何手先まで自動で展開するか"));
}

void JosekiTreeToolBar::onDepthEdited()
{
    m_view->setAutoDepthEnabled(false);
    updateDepthToolTip();
    onFilterChanged();
}

void JosekiTreeToolBar::onFittingMaxDepthChanged(int maxDepth)
{
    if (isAutoDepth() && showDepth(maxDepth)) emit filterSettingsChanged();
}

/// 図の右クリックで切り替えた（図は知らせる前に自分の状態を変えている）
void JosekiTreeToolBar::onAutoDepthToggled(bool enabled)
{
    updateDepthToolTip();
    const bool depthChanged = enabled && syncAutoDepth();
    saveFilterSettings();
    if (depthChanged) emit filterSettingsChanged();
}

void JosekiTreeToolBar::onResetClicked()
{
    m_view->setAutoDepthEnabled(true);
    updateDepthToolTip();
    (void)syncAutoDepth();
    saveFilterSettings();
    emit resetExpansionsRequested();
}

// ------------------------------------------------------------
// 絞り込み・表示・検索
// ------------------------------------------------------------

void JosekiTreeToolBar::onFilterChanged()
{
    saveFilterSettings();
    emit filterSettingsChanged();
}

void JosekiTreeToolBar::onSubLabelModeChanged()
{
    m_view->setSubLabelMode(static_cast<JosekiTreeView::SubLabelMode>(m_subLabelCombo->currentData().toInt()));
}

void JosekiTreeToolBar::onSearchTextChanged(const QString &text)
{
    m_view->setSearchFilter(text);
    updateSearchCount();
}

void JosekiTreeToolBar::updateSearchCount()
{
    const bool searching = !m_searchEdit->text().trimmed().isEmpty();
    m_searchCountLabel->setVisible(searching);
    if (searching) m_searchCountLabel->setText(tr("%1件").arg(m_view->searchMatchCount()));
}

void JosekiTreeToolBar::onPreviewToggled(bool checked)
{
    JosekiSettings::josekiTreePreviewVisible.set(checked);
    emit previewToggled(checked);
}
